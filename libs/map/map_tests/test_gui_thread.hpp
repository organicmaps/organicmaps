#pragma once

#include "testing/testing.hpp"

#include "platform/gui_thread.hpp"
#include "platform/platform.hpp"

#include "base/macros.hpp"
#include "base/task_loop.hpp"
#include "base/thread_safe_queue.hpp"
#include "base/waiter.hpp"

#include <chrono>
#include <memory>
#include <utility>

namespace map_tests
{
// Pump only this fixture's tasks, not callbacks left by earlier Framework instances.
class TestGuiThread final : public base::TaskLoop
{
public:
  PushResult Push(Task && task) override
  {
    m_tasks.Push(std::move(task));
    m_tasksReady.Notify();
    return {true, kNoId};
  }
  PushResult Push(Task const & task) override { return Push(Task(task)); }

  // Drain queued callbacks before checking pred; wait up to timeout for more.
  template <class Pred>
  bool PumpUntil(Pred const & pred, std::chrono::steady_clock::duration timeout)
  {
    auto const deadline = std::chrono::steady_clock::now() + timeout;
    while (true)
    {
      Task task;
      while (!m_tasks.TryPop(task))
      {
        if (pred())
          return true;
        if (m_tasksReady.Wait(deadline - std::chrono::steady_clock::now()) == base::Waiter::Result::Timeout)
          return false;
        m_tasksReady.Reset();
      }
      task();
    }
  }

  template <typename Predicate>
  void RunUntil(Predicate && done)
  {
    TEST(PumpUntil(done, std::chrono::seconds(30)), ("GUI callback timed out"));
  }

  // Executes everything queued so far (e.g. before the owning framework is destroyed).
  void Drain()
  {
    PumpUntil([]() { return true; }, {});
  }

private:
  threads::ThreadSafeQueue<Task> m_tasks;
  base::Waiter m_tasksReady;
};

// Declare before Framework so the test loop outlives its workers.
struct ScopedTestGuiThread
{
  ScopedTestGuiThread()
  {
    auto loop = std::make_unique<TestGuiThread>();
    m_loop = loop.get();
    GetPlatform().SetGuiThread(std::move(loop));
  }
  ~ScopedTestGuiThread() { GetPlatform().SetGuiThread(std::make_unique<platform::GuiThread>()); }

  TestGuiThread * m_loop;
  DISALLOW_COPY_AND_MOVE(ScopedTestGuiThread);
};
}  // namespace map_tests
