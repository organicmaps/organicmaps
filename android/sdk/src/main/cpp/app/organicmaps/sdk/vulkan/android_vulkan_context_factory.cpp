#include "android_vulkan_context_factory.hpp"

#include "base/assert.hpp"
#include "base/logging.hpp"

#include <android/native_window_jni.h>

namespace android
{
AndroidVulkanContextFactory::~AndroidVulkanContextFactory()
{
  ResetSurface(false /* allowPipelineDump */);
}

void AndroidVulkanContextFactory::SetSurface(JNIEnv * env, jobject jsurface)
{
  ASSERT(!IsValid(), ());
  auto * window = jsurface ? ANativeWindow_fromSurface(env, jsurface) : nullptr;
  if (!window)
  {
    LOG(LWARNING, ("Can't get native window from Java surface."));
    return;
  }

  VkAndroidSurfaceCreateInfoKHR createInfo = {};
  createInfo.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR;
  createInfo.window = window;

  VkSurfaceKHR surface;
  auto status = vkCreateAndroidSurfaceKHR(m_vulkanInstance, &createInfo, nullptr, &surface);
  // A successful Vulkan surface holds its own reference until vkDestroySurfaceKHR.
  ANativeWindow_release(window);
  if (status != VK_SUCCESS)
  {
    LOG(LWARNING, ("vkCreateAndroidSurfaceKHR failed", dp::vulkan::GetVulkanResultString(status)));
    return;
  }

  m_surface = surface;
  m_surfaceWidth = m_surfaceHeight = 0;
  VkBool32 supportsPresent;
  status = vkGetPhysicalDeviceSurfaceSupportKHR(m_gpu, m_drawContext->GetRenderingQueueFamilyIndex(), m_surface,
                                                &supportsPresent);
  bool const canPresent = status == VK_SUCCESS && supportsPresent;
  if (!canPresent || !QuerySurfaceSize() || m_surfaceWidth <= 0 || m_surfaceHeight <= 0)
  {
    LOG(LWARNING, ("Unusable Vulkan surface. Presentation query:", dp::vulkan::GetVulkanResultString(status),
                   "present:", canPresent, "size:", m_surfaceWidth, m_surfaceHeight));
    vkDestroySurfaceKHR(m_vulkanInstance, m_surface, nullptr);
    m_surface = VK_NULL_HANDLE;
    return;
  }

  m_drawContext->SetSurface(m_surface, m_surfaceFormat, m_surfaceCapabilities);
}

void AndroidVulkanContextFactory::ResetSurface(bool allowPipelineDump)
{
  if (!IsValid())
    return;

  m_drawContext->ResetSurface(allowPipelineDump);
  vkDestroySurfaceKHR(m_vulkanInstance, m_surface, nullptr);
  m_surface = VK_NULL_HANDLE;
}
}  // namespace android
