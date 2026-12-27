#pragma once

#include "base/threaded_container.hpp"

#include <list>

template <typename T>
class ThreadedList : public ThreadedContainer
{
private:
  std::list<T> m_list;

public:
  template <typename Fn>
  void ProcessList(Fn const & fn)
  {
    std::unique_lock lock(m_condLock);

    bool const hadElements = !m_list.empty();

    fn(m_list);

    bool const hasElements = !m_list.empty();

    if (!hadElements && hasElements)
      m_Cond.notify_all();
  }

  void PushBack(T const & t)
  {
    std::unique_lock lock(m_condLock);

    bool const doSignal = m_list.empty();

    m_list.push_back(t);

    if (doSignal)
      m_Cond.notify_all();
  }

  void PushFront(T const & t)
  {
    std::unique_lock lock(m_condLock);

    bool const doSignal = m_list.empty();

    m_list.push_front(t);

    if (doSignal)
      m_Cond.notify_all();
  }

  T PopFront()
  {
    std::unique_lock lock(m_condLock);
    m_Cond.wait(lock, [this] { return !m_list.empty() || IsCancelled(); });
    if (IsCancelled())
      return {};

    T res = m_list.front();
    m_list.pop_front();
    return res;
  }

  void Clear()
  {
    std::unique_lock lock(m_condLock);
    m_list.clear();
  }
};
