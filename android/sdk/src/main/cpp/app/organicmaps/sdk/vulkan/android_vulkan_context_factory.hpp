#pragma once

#include "drape/vulkan/vulkan_context_factory.hpp"

#include <jni.h>

namespace android
{
class AndroidVulkanContextFactory : public dp::vulkan::VulkanContextFactory
{
public:
  using VulkanContextFactory::VulkanContextFactory;
  ~AndroidVulkanContextFactory() override;

  bool IsValid() const { return m_surface != VK_NULL_HANDLE; }

  void SetSurface(JNIEnv * env, jobject jsurface);
  void ResetSurface(bool allowPipelineDump);
};
}  // namespace android
