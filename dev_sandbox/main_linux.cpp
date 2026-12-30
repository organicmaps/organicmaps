#include "dev_sandbox/context_factory.hpp"
#include "dev_sandbox/glfw.hpp"

#include "drape/gl_functions.hpp"
#include "drape/oglcontext.hpp"
#include "drape/vulkan/vulkan_context_factory.hpp"

#include "std/target_os.hpp"
#if !defined(OMIM_OS_LINUX)
#error Unsupported OS
#endif

#include <atomic>
#include <mutex>

class LinuxVulkanContextFactory : public dp::vulkan::VulkanContextFactory
{
public:
  LinuxVulkanContextFactory() : dp::vulkan::VulkanContextFactory(1, 33, false) {}

  bool SetSurface(GLFWwindow * window, m2::PointU size)
  {
    VkSurfaceKHR surface;
    if (!IsVulkanSupported() || glfwCreateWindowSurface(m_vulkanInstance, window, nullptr, &surface) != VK_SUCCESS)
      return false;
    return InitSurface(surface, size);
  }
};

// Contexts borrow main-thread-owned windows. Drape releases them before joining.
class LinuxGLContext : public dp::OGLContext
{
public:
  LinuxGLContext(GLFWwindow * window, std::mutex * swapMutex) : m_window(window), m_swapMutex(swapMutex)
  {
    CHECK(m_window, ("Missing GLFW OpenGL context"));
  }

  ~LinuxGLContext() override { ASSERT(!m_isCurrent, ("OpenGL worker did not release its context")); }

  dp::FrameStatus BeginRendering() override
  {
    return m_presentAvailable ? dp::FrameStatus::Ready : dp::FrameStatus::Suspended;
  }
  void SetPresentAvailable(bool available) override { m_presentAvailable = available; }

  void Present() override
  {
    ASSERT_EQUAL(glfwGetCurrentContext(), m_window, ());
    if (m_swapMutex)
    {
      std::lock_guard lock(*m_swapMutex);
      glfwSwapBuffers(m_window);
    }
  }

  void MakeCurrent() override
  {
    ASSERT(!m_isCurrent, ("OpenGL context is already current on a worker"));
    ASSERT(!glfwGetCurrentContext(), ());
    glfwMakeContextCurrent(m_window);
    CHECK_EQUAL(glfwGetCurrentContext(), m_window, ("Failed to make GLFW OpenGL context current"));
    // Wayland can withhold frame callbacks for hidden windows, blocking vsynced EGL swaps and teardown.
    if (m_swapMutex)
      glfwSwapInterval(0);
    m_isCurrent = true;
  }

  void DoneCurrent() override
  {
    // Surface destruction and final renderer teardown both release the context.
    ASSERT(glfwGetCurrentContext() == m_window || (!glfwGetCurrentContext() && !m_isCurrent), ());
    glfwMakeContextCurrent(nullptr);
    CHECK(!glfwGetCurrentContext(), ("Failed to release GLFW OpenGL context"));
    m_isCurrent = false;
  }

  void SetFramebuffer(ref_ptr<dp::BaseFramebuffer> framebuffer) override
  {
    ASSERT_EQUAL(glfwGetCurrentContext(), m_window, ());
    if (framebuffer)
      framebuffer->Bind();
    else
      GLFunctions::glBindFramebuffer(0);
  }

private:
  GLFWwindow * const m_window;
  std::mutex * const m_swapMutex;
  bool m_isCurrent = false;
  std::atomic<bool> m_presentAvailable = true;
};

class LinuxContextFactory : public dp::GraphicsContextFactory
{
public:
  explicit LinuxContextFactory(GlfwWindows const & windows)
    : m_drawContext(windows.m_visible, &windows.m_eglMutex)
    , m_uploadContext(windows.m_upload, nullptr)
  {}

  dp::GraphicsContext * GetDrawContext() override { return &m_drawContext; }
  dp::GraphicsContext * GetResourcesUploadContext() override { return &m_uploadContext; }
  bool IsDrawContextCreated() const override { return true; }
  bool IsUploadContextCreated() const override { return true; }
  void SetPresentAvailable(bool available) override { m_drawContext.SetPresentAvailable(available); }

private:
  LinuxGLContext m_drawContext;
  LinuxGLContext m_uploadContext;
};

drape_ptr<dp::GraphicsContextFactory> CreateContextFactory(GlfwWindows const & windows, dp::ApiVersion api,
                                                           m2::PointU size)
{
  if (api == dp::ApiVersion::Vulkan)
  {
    uint32_t count = 0;
    if (!glfwGetRequiredInstanceExtensions(&count))
      return nullptr;
    auto contextFactory = make_unique_dp<LinuxVulkanContextFactory>();
    if (!contextFactory->SetSurface(windows.m_visible, size))
      return nullptr;
    return contextFactory;
  }

  if (api == dp::ApiVersion::OpenGLES3)
    return make_unique_dp<LinuxContextFactory>(windows);

  CHECK(false, ("Unsupported sandbox graphics API", api));
  return nullptr;
}
