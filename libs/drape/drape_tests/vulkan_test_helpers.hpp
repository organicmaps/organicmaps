#pragma once

#include <cstdint>
#include <type_traits>

namespace vulkan_tests
{
template <typename T>
T Handle(uintptr_t value)
{
  if constexpr (std::is_pointer_v<T>)
    return reinterpret_cast<T>(value);
  else
    return static_cast<T>(value);
}

template <typename Function>
class ScopedEntryPoint
{
public:
  ScopedEntryPoint(Function & entryPoint, Function replacement) : m_entryPoint(entryPoint), m_original(entryPoint)
  {
    m_entryPoint = replacement;
  }
  ScopedEntryPoint(ScopedEntryPoint const &) = delete;
  ScopedEntryPoint & operator=(ScopedEntryPoint const &) = delete;
  ~ScopedEntryPoint() { m_entryPoint = m_original; }

private:
  Function & m_entryPoint;
  Function const m_original;
};
}  // namespace vulkan_tests
