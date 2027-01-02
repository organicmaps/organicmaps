#pragma once

#include "drape/vulkan/vulkan_context_factory.hpp"

#include <jni.h>

namespace android
{
class AndroidVulkanContextFactory : public dp::vulkan::VulkanContextFactory
{
public:
  using VulkanContextFactory::VulkanContextFactory;

  bool IsValid() const { return HasSurface(); }

  void SetSurface(JNIEnv * env, jobject jsurface);
};
}  // namespace android
