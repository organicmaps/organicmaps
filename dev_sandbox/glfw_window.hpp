#pragma once

#include "drape/drape_global.hpp"

#include "std/target_os.hpp"

#include <mutex>
#include <optional>
#include <thread>
#include <utility>

struct GLFWwindow;

struct GlfwWindows
{
  GLFWwindow * m_visible = nullptr;
  GLFWwindow * m_upload = nullptr;
#if defined(OMIM_OS_LINUX)
  // GLFW resizes wl_egl_window on the main thread while the draw thread swaps buffers.
  mutable std::mutex m_eglMutex;
#endif
};

// Windows belong to the main thread and outlive the factory and both Drape threads.
class SandboxWindow
{
public:
  SandboxWindow(int width, int height);
  ~SandboxWindow();
  SandboxWindow(SandboxWindow const &) = delete;
  SandboxWindow & operator=(SandboxWindow const &) = delete;

  void Create(dp::ApiVersion api);
  void Destroy();
  void PollEvents();
  void SetSize(int width, int height);
  GlfwWindows const & GetWindows() const { return m_windows; }

private:
  void RememberGeometry();

  GlfwWindows m_windows;
  // Normal window dimensions are independent of the maximized framebuffer.
  int m_width;
  int m_height;
  bool m_maximized = true;
  std::optional<std::pair<int, int>> m_position;
  std::thread::id const m_mainThread = std::this_thread::get_id();
};
