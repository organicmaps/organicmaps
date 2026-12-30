#include "testing/testing.hpp"

#include "dev_sandbox/glfw.hpp"
#include "dev_sandbox/glfw_window.hpp"

#include "base/scope_guard.hpp"

#include <array>

namespace window_geometry_tests
{
std::array<int, 4> WindowFrame(SandboxWindow & owner)
{
  owner.PollEvents();
  auto * window = owner.GetWindows().m_visible;
  std::array<int, 4> frame{};
  glfwGetWindowPos(window, &frame[0], &frame[1]);
  glfwGetWindowSize(window, &frame[2], &frame[3]);
  return frame;
}

UNIT_TEST(SandboxWindow_MaximizedApiSwitchPreservesNormalFrame)
{
  TEST(glfwInit(), ());
  SCOPE_GUARD(terminate, [] { glfwTerminate(); });
  SandboxWindow owner(800, 600);
  owner.Create(dp::ApiVersion::Metal);
  owner.PollEvents();
  auto * window = owner.GetWindows().m_visible;
  glfwRestoreWindow(window);
  owner.PollEvents();
  glfwSetWindowSize(window, 650, 470);
  glfwSetWindowPos(window, 95, 115);
  auto const normal = WindowFrame(owner);
  glfwMaximizeWindow(window);
  auto const maximized = WindowFrame(owner);
  TEST(glfwGetWindowAttrib(window, GLFW_MAXIMIZED), ());

  owner.Destroy();
  owner.Create(dp::ApiVersion::Vulkan);
  TEST_EQUAL(WindowFrame(owner), maximized, ());
  TEST(glfwGetWindowAttrib(owner.GetWindows().m_visible, GLFW_MAXIMIZED), ());
  glfwRestoreWindow(owner.GetWindows().m_visible);
  TEST_EQUAL(WindowFrame(owner), normal, ());
}
}  // namespace window_geometry_tests
