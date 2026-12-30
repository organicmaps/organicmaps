#include "android_vulkan_context_factory.hpp"

#include "base/assert.hpp"

#include <android/native_window_jni.h>

namespace android
{
void AndroidVulkanContextFactory::SetSurface(JNIEnv * env, jobject jsurface)
{
  ASSERT(!IsValid(), ());
  auto * window = jsurface ? ANativeWindow_fromSurface(env, jsurface) : nullptr;
  if (!window)
  {
    LOG_ERROR_VK("Can't get native window from Java surface.");
    return;
  }

  auto const width = ANativeWindow_getWidth(window);
  auto const height = ANativeWindow_getHeight(window);
  if (width <= 0 || height <= 0)
  {
    ANativeWindow_release(window);
    return;
  }

  VkAndroidSurfaceCreateInfoKHR createInfo = {};
  createInfo.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR;
  createInfo.window = window;

  VkSurfaceKHR surface;
  auto const status = vkCreateAndroidSurfaceKHR(m_vulkanInstance, &createInfo, nullptr, &surface);
  // A successful Vulkan surface holds its own reference until vkDestroySurfaceKHR.
  ANativeWindow_release(window);
  if (status != VK_SUCCESS)
  {
    LOG_ERROR_VK_CALL(vkCreateAndroidSurfaceKHR, status);
    return;
  }

  InitSurface(surface, {static_cast<uint32_t>(width), static_cast<uint32_t>(height)});
}
}  // namespace android
