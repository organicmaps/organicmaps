#pragma once

namespace platform
{
/// Class that is used to allow or disallow remote calls.
class NetworkPolicy
{
  friend NetworkPolicy GetCurrentNetworkPolicy();

public:
  bool CanUse() const { return m_canUse; }

private:
  NetworkPolicy(bool const canUseNetwork) : m_canUse(canUseNetwork) {}

  bool m_canUse = false;
};

extern NetworkPolicy GetCurrentNetworkPolicy();
}  // namespace platform
