#include "dev_sandbox/tests/graphics_smoke.hpp"

#include "dev_sandbox/glfw.hpp"
#include "dev_sandbox/glfw_window.hpp"

#include "map/framework.hpp"

#include "base/assert.hpp"
#include "base/logging.hpp"

#include <imgui/imgui.h>

GraphicsSmokeTest::GraphicsSmokeTest(Framework & framework, SandboxWindow & window, dp::ApiVersion & selectedApi)
  : m_framework(framework)
{
  auto const useGL = [&] { selectedApi = dp::ApiVersion::OpenGLES3; };
  auto const useVulkan = [&] { selectedApi = dp::ApiVersion::Vulkan; };
  auto const restore = [&] { glfwRestoreWindow(window.GetWindows().m_visible); };
  auto const maximize = [&] { glfwMaximizeWindow(window.GetWindows().m_visible); };
  auto const hide = [&] { glfwIconifyWindow(window.GetWindows().m_visible); };

  auto const checkViewport = [this, &framework]
  {
    auto const viewport = framework.GetCurrentViewport();
    CHECK(m2::AlmostEqualAbs(m_viewport, viewport, 1e-5), (m_viewport, viewport));
    CHECK_EQUAL(framework.GetDrawScale(), 8, ());
    auto const scale = ImGui::GetIO().DisplayFramebufferScale;
    LOG(LINFO, ("Restored viewport", framework.GetDrapeEngine()->GetApiVersion(), "ImGui scale", scale.x, scale.y));
  };

  // Switch before restoring to exercise a maximized EGL window on a small output.
  m_steps.emplace_back(useGL);
  m_steps.emplace_back(useVulkan);
  m_steps.emplace_back(restore);
  m_steps.emplace_back([&] { window.SetSize(900, 600); });
  m_steps.emplace_back(maximize);
  m_steps.emplace_back(restore);
  m_steps.emplace_back([&] { window.SetSize(800, 600); });
  m_steps.emplace_back(maximize);
  m_steps.emplace_back([&, useGL]
  {
    CHECK(glfwGetWindowAttrib(window.GetWindows().m_visible, GLFW_MAXIMIZED), ());
    useGL();
  });
  m_steps.emplace_back([&, restore]
  {
    CHECK(glfwGetWindowAttrib(window.GetWindows().m_visible, GLFW_MAXIMIZED), ());
    restore();
  });
  m_steps.emplace_back([&]
  {
    int w, h;
    glfwGetWindowSize(window.GetWindows().m_visible, &w, &h);
    CHECK_EQUAL(w, 800, ());
    CHECK_EQUAL(h, 600, ());
    framework.SetViewportCenter({22, 0}, 8, false);
  });
  m_steps.emplace_back([&, this, useVulkan]
  {
    CHECK_EQUAL(framework.GetDrawScale(), 8, ());
    m_viewport = framework.GetCurrentViewport();
    useVulkan();
  });
  m_steps.emplace_back([&, checkViewport]
  {
    checkViewport();
    framework.SetViewportCenter({179.99, 0}, 8, false);
  });
  m_steps.emplace_back([&, this, useGL]
  {
    m_viewport = framework.GetCurrentViewport();
    CHECK_GREATER(m_viewport.maxX(), 180.0, ());
    useGL();
  });
  m_steps.emplace_back(checkViewport);
  // A compositor can withhold frame callbacks after minimization.
  m_steps.emplace_back(hide);
  m_steps.emplace_back(useVulkan, false);
  m_steps.emplace_back(hide);
  m_steps.emplace_back([&] { glfwSetWindowShouldClose(window.GetWindows().m_visible, GLFW_TRUE); }, false);
}

void GraphicsSmokeTest::Advance()
{
  using namespace std::chrono_literals;
  auto const & step = m_steps[m_step];
  auto const now = std::chrono::steady_clock::now();
  if (now < m_nextStep)
    return;

  // A frame can finish before a queued resize or camera change reaches Drape.
  if (step.m_needsFrames)
  {
    if (!m_waiting)
    {
      m_waiting = true;
      m_framework.NotifyGraphicsReady([this] { m_ready = true; }, false /* needInvalidate */);
    }
    if (!m_ready)
      return;
    m_ready = false;
    m_waiting = false;
  }

  LOG(LINFO, ("Sandbox smoke step", m_step, "API", m_framework.GetDrapeEngine()->GetApiVersion()));
  step.m_action();
  ++m_step;
  m_nextStep = now + 100ms;
}
