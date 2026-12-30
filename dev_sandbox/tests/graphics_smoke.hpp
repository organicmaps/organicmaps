#pragma once

#include "drape/drape_global.hpp"

#include "geometry/rect2d.hpp"

#include <atomic>
#include <chrono>
#include <functional>
#include <vector>

class Framework;
class SandboxWindow;

class GraphicsSmokeTest
{
public:
  GraphicsSmokeTest(Framework & framework, SandboxWindow & window, dp::ApiVersion & selectedApi);

  void Advance();
  bool Finished() const { return m_step == m_steps.size(); }

private:
  struct Step
  {
    std::function<void()> m_action;
    bool m_needsFrames = true;
  };

  Framework & m_framework;
  std::vector<Step> m_steps;
  size_t m_step = 0;
  bool m_waiting = false;
  std::atomic<bool> m_ready = false;
  m2::RectD m_viewport;
  std::chrono::steady_clock::time_point m_nextStep = std::chrono::steady_clock::now();
};
