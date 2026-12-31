#include "base/thread_pool.hpp"

#include "base/thread.hpp"
#include "base/threaded_list.hpp"

#include <memory>
#include <vector>

namespace base
{
namespace
{
using TaskList = ThreadedList<threads::IRoutine *>;

class PoolRoutine : public threads::IRoutine
{
public:
  PoolRoutine(TaskList & tasks, ThreadPool::TFinishRoutineFn const & finishFn) : m_tasks(tasks), m_finishFn(finishFn) {}

  void Do() override
  {
    while (!IsCancelled())
    {
      IRoutine * task = m_tasks.PopFront();
      if (!task)
        return;

      if (!task->IsCancelled())
        task->Do();
      m_finishFn(task);
    }
  }

private:
  TaskList & m_tasks;
  ThreadPool::TFinishRoutineFn m_finishFn;
};
}  // namespace

class ThreadPool::Impl
{
public:
  Impl(size_t size, TFinishRoutineFn const & finishFn) : m_finishFn(finishFn), m_threads(size)
  {
    ASSERT_GREATER(size, 0, ());
    for (auto & thread : m_threads)
    {
      thread = std::make_unique<threads::Thread>();
      thread->Create(std::make_unique<PoolRoutine>(m_tasks, m_finishFn));
    }
  }

  ~Impl() { Stop(); }

  void PushBack(threads::IRoutine * routine)
  {
    ASSERT(!IsStopped(), ());
    m_tasks.PushBack(routine);
  }

  void PushFront(threads::IRoutine * routine)
  {
    ASSERT(!IsStopped(), ());
    m_tasks.PushFront(routine);
  }

  void Stop()
  {
    m_tasks.Cancel();

    for (auto & thread : m_threads)
      thread->Cancel();
    m_threads.clear();

    m_tasks.ProcessList([this](std::list<threads::IRoutine *> const & tasks)
    {
      for (auto * t : tasks)
      {
        t->Cancel();
        m_finishFn(t);
      }
    });
    m_tasks.Clear();
  }

  bool IsStopped() const { return m_threads.empty(); }

private:
  TaskList m_tasks;
  TFinishRoutineFn m_finishFn;

  std::vector<std::unique_ptr<threads::Thread>> m_threads;
};

ThreadPool::ThreadPool(size_t size, TFinishRoutineFn const & finishFn) : m_impl(new Impl(size, finishFn)) {}

ThreadPool::~ThreadPool()
{
  delete m_impl;
}

void ThreadPool::PushBack(threads::IRoutine * routine)
{
  m_impl->PushBack(routine);
}

void ThreadPool::PushFront(threads::IRoutine * routine)
{
  m_impl->PushFront(routine);
}

void ThreadPool::Stop()
{
  m_impl->Stop();
}

}  // namespace base
