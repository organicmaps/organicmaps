#pragma once

#include "drape/graphics_context_factory.hpp"
#include "drape/pointers.hpp"
#include "drape/vulkan/vulkan_base_context.hpp"
#include "drape/vulkan/vulkan_layers.hpp"
#include "drape/vulkan/vulkan_object_manager.hpp"

namespace dp
{
namespace vulkan
{
class VulkanContextFactory : public dp::GraphicsContextFactory
{
public:
  VulkanContextFactory(uint32_t appVersionCode, int sdkVersion, bool isCustomROM);
  ~VulkanContextFactory() override;

  bool IsVulkanSupported() const;

  dp::GraphicsContext * GetDrawContext() override;
  dp::GraphicsContext * GetResourcesUploadContext() override;
  bool IsDrawContextCreated() const override;
  bool IsUploadContextCreated() const override;
  void SetPresentAvailable(bool available) override;
  bool HasSurface() const { return m_surface != VK_NULL_HANDLE; }
  void ResetSurface(bool allowPipelineDump);

  int GetWidth() const { return static_cast<int>(m_surfaceSize.x); }
  int GetHeight() const { return static_cast<int>(m_surfaceSize.y); }

protected:
  // Takes ownership of the platform surface, including on failure.
  bool InitSurface(VkSurfaceKHR surface, m2::PointU const & framebufferSize,
                   VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR);

  VkInstance m_vulkanInstance = nullptr;

private:
  drape_ptr<dp::vulkan::Layers> m_layers;
  VkPhysicalDevice m_gpu = nullptr;
  VkDevice m_device = nullptr;
  drape_ptr<dp::vulkan::VulkanObjectManager> m_objectManager;
  drape_ptr<dp::vulkan::VulkanBaseContext> m_drawContext;
  drape_ptr<dp::vulkan::VulkanBaseContext> m_uploadContext;
  VkSurfaceKHR m_surface = VK_NULL_HANDLE;
  m2::PointU m_surfaceSize = {};
};
}  // namespace vulkan
}  // namespace dp
