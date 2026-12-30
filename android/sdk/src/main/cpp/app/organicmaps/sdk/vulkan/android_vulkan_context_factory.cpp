#include "android_vulkan_context_factory.hpp"

#include "base/assert.hpp"
#include "base/scope_guard.hpp"

#include <android/native_window_jni.h>

namespace android
{
void AndroidVulkanContextFactory::SetSurface(JNIEnv * env, jobject jsurface)
{
  ASSERT(!IsValid(), ());
  auto * window = jsurface ? ANativeWindow_fromSurface(env, jsurface) : nullptr;
  if (!window)
  {
    LOG(LWARNING, ("Cannot get native window from Java surface"));
    return;
  }

  // Vulkan acquires its own reference when surface creation succeeds.
  SCOPE_GUARD(releaseWindow, [window] { ANativeWindow_release(window); });
  auto const width = ANativeWindow_getWidth(window);
  auto const height = ANativeWindow_getHeight(window);
  if (width <= 0 || height <= 0)
  {
    LOG(LWARNING, ("Invalid native window size", width, height));
    return;
  }

  VkAndroidSurfaceCreateInfoKHR createInfo = {};
  createInfo.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR;
  createInfo.window = window;

  VkSurfaceKHR surface;
  auto const status = vkCreateAndroidSurfaceKHR(m_vulkanInstance, &createInfo, nullptr, &surface);
  if (status != VK_SUCCESS)
  {
    LOG(LWARNING, ("Cannot create Android Vulkan surface", dp::vulkan::GetVulkanResultString(status)));
    return;
  }

  InitSurface(surface, {static_cast<uint32_t>(width), static_cast<uint32_t>(height)});
}
}  // namespace android
