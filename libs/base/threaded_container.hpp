#pragma once

#include "base/cancellable.hpp"

#include <condition_variable>
#include <mutex>

struct ThreadedContainer : public base::Cancellable
{
protected:
  std::mutex m_condLock;
  std::condition_variable m_Cond;

public:
  /// Cancellable overrides:
  void Cancel() override;
};
