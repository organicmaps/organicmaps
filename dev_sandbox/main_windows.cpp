#include "dev_sandbox/context_factory.hpp"
#include "dev_sandbox/glfw.hpp"

#include "std/target_os.hpp"
#if !defined(OMIM_OS_WINDOWS)
#error Unsupported OS
#endif

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

#include "drape/vulkan/vulkan_context_factory.hpp"

class WindowsVulkanContextFactory : public dp::vulkan::VulkanContextFactory
{
public:
  WindowsVulkanContextFactory() : dp::vulkan::VulkanContextFactory(1, 33, false) {}

  bool SetSurface(HWND hwnd, m2::PointU const & size)
  {
    VkWin32SurfaceCreateInfoKHR const createInfo = {
        .sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR,
        .pNext = nullptr,
        .flags = 0,
        .hinstance = GetModuleHandleW(nullptr),
        .hwnd = hwnd,
    };

    VkSurfaceKHR surface;
    if (!IsVulkanSupported() || !vkCreateWin32SurfaceKHR)
      return false;
    return vkCreateWin32SurfaceKHR(m_vulkanInstance, &createInfo, nullptr, &surface) == VK_SUCCESS &&
           InitSurface(surface, size);
  }
};

drape_ptr<dp::GraphicsContextFactory> CreateContextFactory(GlfwWindows const & windows, dp::ApiVersion api,
                                                           m2::PointU size)
{
  ASSERT_EQUAL(api, dp::ApiVersion::Vulkan, ());
  auto contextFactory = make_unique_dp<WindowsVulkanContextFactory>();
  if (!contextFactory->SetSurface(glfwGetWin32Window(windows.m_visible), size))
    return nullptr;
  return contextFactory;
}
