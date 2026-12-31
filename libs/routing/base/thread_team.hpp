#pragma once

#include "base/assert.hpp"
#include "base/thread.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <mutex>
#include <utility>
#include <vector>

namespace routing
{
/// Keeps threads to run a function in all of them at the same time, many times.
class ThreadTeam
{
public:
  /// @param[in] size The number of threads with the calling one.
  explicit ThreadTeam(size_t size)
  {
    CHECK_GREATER(size, 0, ());
    m_threads.reserve(size - 1);
    for (size_t i = 1; i < size; ++i)
      m_threads.emplace_back([this, i] { Work(i); });
  }

  ~ThreadTeam()
  {
    m_task = nullptr;
    Start();
    for (auto & thread : m_threads)
      thread.join();
  }

  size_t Size() const { return m_threads.size() + 1; }

  /// Calls |fn| with the indexes [0, Size()) of the threads, 0 is the calling one. Returns when all calls are finished.
  /// An exception of a call goes to the caller.
  template <typename Fn>
  void Run(Fn && fn)
  {
    if (m_threads.empty())
    {
      fn(size_t(0));
      return;
    }

    m_task = std::ref(fn);
    m_running.store(static_cast<uint32_t>(m_threads.size()), std::memory_order_relaxed);
    Start();
    RunTask(0);

    for (uint32_t running = m_running.load(std::memory_order_acquire); running != 0;
         running = m_running.load(std::memory_order_acquire))
    {
      m_running.wait(running, std::memory_order_acquire);
    }

    if (m_exception)
      std::rethrow_exception(std::exchange(m_exception, nullptr));
  }

private:
  void Start()
  {
    m_started.fetch_add(1, std::memory_order_release);
    m_started.notify_all();
  }

  void RunTask(size_t idx)
  {
    try
    {
      m_task(idx);
    }
    catch (...)
    {
      std::lock_guard lock(m_exceptionMutex);
      if (!m_exception)
        m_exception = std::current_exception();
    }
  }

  void Work(size_t idx)
  {
    for (uint32_t run = 0;; ++run)
    {
      m_started.wait(run, std::memory_order_acquire);
      if (!m_task)
        return;

      RunTask(idx);
      if (m_running.fetch_sub(1, std::memory_order_acq_rel) == 1)
        m_running.notify_one();
    }
  }

  // The counters publish the fields below between the threads.
  std::atomic<uint32_t> m_started = 0;
  std::atomic<uint32_t> m_running = 0;
  std::function<void(size_t)> m_task;

  std::mutex m_exceptionMutex;
  std::exception_ptr m_exception;

  std::vector<threads::SimpleThread> m_threads;
};
}  // namespace routing
