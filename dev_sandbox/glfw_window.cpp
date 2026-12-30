#include "dev_sandbox/glfw_window.hpp"

#include "dev_sandbox/glfw.hpp"

#include "base/assert.hpp"

#include "std/target_os.hpp"

#if defined(OMIM_OS_LINUX)
extern "C" void EnableWaylandViewport(GLFWwindow * window);
#endif

SandboxWindow::SandboxWindow(int width, int height) : m_width(width), m_height(height) {}

SandboxWindow::~SandboxWindow()
{
  Destroy();
}

void SandboxWindow::Create(dp::ApiVersion api)
{
  ASSERT_EQUAL(m_mainThread, std::this_thread::get_id(), ());
  CHECK(!m_windows.m_visible && !m_windows.m_upload, ());
  glfwDefaultWindowHints();
  glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
  // The first configure must establish the dimensions before graphics initialization.
  glfwWindowHint(GLFW_MAXIMIZED, m_maximized ? GLFW_TRUE : GLFW_FALSE);
#if defined(OMIM_OS_LINUX)
  if (api == dp::ApiVersion::OpenGLES3)
  {
    glfwWindowHint(GLFW_CLIENT_API, GLFW_OPENGL_API);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
  }
#endif
#if defined(OMIM_OS_WINDOWS)
  glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
#endif
  // Place the normal frame before GLFW maximizes it.
  if (m_position)
  {
    glfwWindowHint(GLFW_POSITION_X, m_position->first);
    glfwWindowHint(GLFW_POSITION_Y, m_position->second);
  }
  m_windows.m_visible = glfwCreateWindow(m_width, m_height, "Organic Maps: Developer Sandbox", nullptr, nullptr);
  CHECK(m_windows.m_visible, ("Failed to create sandbox window", api));
#if defined(OMIM_OS_LINUX)
  EnableWaylandViewport(m_windows.m_visible);
#endif
  glfwSetWindowUserPointer(m_windows.m_visible, this);
  glfwSetWindowSizeCallback(m_windows.m_visible, [](GLFWwindow * window, int, int)
  {
    auto * owner = static_cast<SandboxWindow *>(glfwGetWindowUserPointer(window));
    owner->RememberGeometry();
  });
#if !defined(OMIM_OS_LINUX)
  glfwSetWindowPosCallback(m_windows.m_visible, [](GLFWwindow * window, int, int)
  {
    auto * owner = static_cast<SandboxWindow *>(glfwGetWindowUserPointer(window));
    owner->RememberGeometry();
  });
#endif
#if defined(OMIM_OS_LINUX)
  if (api == dp::ApiVersion::OpenGLES3)
  {
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_MAXIMIZED, GLFW_FALSE);
    m_windows.m_upload = glfwCreateWindow(1, 1, "Sandbox upload", nullptr, m_windows.m_visible);
    CHECK(m_windows.m_upload, ("Failed to create shared OpenGL upload context"));
  }
#endif
}

void SandboxWindow::PollEvents()
{
  ASSERT_EQUAL(m_mainThread, std::this_thread::get_id(), ());
  CHECK(m_windows.m_visible, ());
#if defined(OMIM_OS_LINUX)
  std::lock_guard lock(m_windows.m_eglMutex);
#endif
  glfwPollEvents();
  bool const maximized = glfwGetWindowAttrib(m_windows.m_visible, GLFW_MAXIMIZED) == GLFW_TRUE;
#if defined(OMIM_OS_LINUX)
  // Only Wayland needs help carrying the normal size across replacement windows.
  if (m_maximized && !maximized)
    glfwSetWindowSize(m_windows.m_visible, m_width, m_height);
#endif
  m_maximized = maximized;
  // Programmatic Wayland resizing can update dimensions without a window-size callback.
  RememberGeometry();
}

void SandboxWindow::SetSize(int width, int height)
{
  ASSERT_EQUAL(m_mainThread, std::this_thread::get_id(), ());
#if defined(OMIM_OS_LINUX)
  std::lock_guard lock(m_windows.m_eglMutex);
#endif
  glfwSetWindowSize(m_windows.m_visible, width, height);
}

void SandboxWindow::RememberGeometry()
{
  if (m_maximized || glfwGetWindowAttrib(m_windows.m_visible, GLFW_MAXIMIZED) ||
      glfwGetWindowAttrib(m_windows.m_visible, GLFW_ICONIFIED))
    return;

  int width, height;
  glfwGetWindowSize(m_windows.m_visible, &width, &height);
  if (width > 0 && height > 0)
  {
    m_width = width;
    m_height = height;
  }
#if !defined(OMIM_OS_LINUX)
  std::pair<int, int> position;
  glfwGetWindowPos(m_windows.m_visible, &position.first, &position.second);
  m_position = position;
#endif
}

void SandboxWindow::Destroy()
{
  ASSERT_EQUAL(m_mainThread, std::this_thread::get_id(), ());
  if (!m_windows.m_visible)
    return;

  RememberGeometry();
  m_maximized = glfwGetWindowAttrib(m_windows.m_visible, GLFW_MAXIMIZED) == GLFW_TRUE;
  if (m_windows.m_upload)
    glfwDestroyWindow(m_windows.m_upload);
  glfwDestroyWindow(m_windows.m_visible);
  m_windows.m_upload = nullptr;
  m_windows.m_visible = nullptr;
}
