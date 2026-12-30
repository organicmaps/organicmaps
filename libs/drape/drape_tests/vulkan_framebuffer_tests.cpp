#include "testing/testing.hpp"

#include "drape/drape_tests/vulkan_test_helpers.hpp"

#include "drape/vulkan/vulkan_base_context.hpp"

namespace vulkan_framebuffer_tests
{
using dp::vulkan::VulkanBaseContext;
using vulkan_tests::Handle;
using vulkan_tests::ScopedEntryPoint;

VKAPI_ATTR VkResult VKAPI_CALL DeviceWaitIdle(VkDevice)
{
  return VK_SUCCESS;
}

class Context : public VulkanBaseContext
{
public:
  Context() : VulkanBaseContext(VK_NULL_HANDLE, VK_NULL_HANDLE, {}, VK_NULL_HANDLE, 0, nullptr, nullptr, false) {}

  void MakeCurrent() override {}

  void CacheFramebuffer(dp::BaseFramebuffer & framebuffer)
  {
    m_currentFramebuffer = make_ref(&framebuffer);
    auto & data = m_framebuffersData[m_currentFramebuffer];
    data.m_renderPass = Handle<VkRenderPass>(1);
    data.m_framebuffers = {Handle<VkFramebuffer>(2)};
  }

  bool HasFramebufferCache() const { return m_currentFramebuffer != nullptr || !m_framebuffersData.empty(); }
};

uint32_t g_destroyedFramebuffers = 0;
uint32_t g_destroyedRenderPasses = 0;

VKAPI_ATTR void VKAPI_CALL DestroyFramebuffer(VkDevice, VkFramebuffer, VkAllocationCallbacks const *)
{
  ++g_destroyedFramebuffers;
}

VKAPI_ATTR void VKAPI_CALL DestroyRenderPass(VkDevice, VkRenderPass, VkAllocationCallbacks const *)
{
  ++g_destroyedRenderPasses;
}

UNIT_TEST(VulkanContext_ReleaseClearsFramebufferCacheBeforeAddressReuse)
{
  class Framebuffer : public dp::BaseFramebuffer
  {
  public:
    void Bind() override {}
  } framebuffer;

  ScopedEntryPoint idle(vkDeviceWaitIdle, &DeviceWaitIdle);
  ScopedEntryPoint framebufferGuard(vkDestroyFramebuffer, &DestroyFramebuffer);
  ScopedEntryPoint renderPassGuard(vkDestroyRenderPass, &DestroyRenderPass);
  g_destroyedFramebuffers = g_destroyedRenderPasses = 0;
  {
    Context context;
    for (uint32_t release = 1; release <= 2; ++release)
    {
      context.CacheFramebuffer(framebuffer);
      context.DoneCurrent();
      TEST(!context.HasFramebufferCache(), ("Released textures must not leave cached framebuffer attachments"));
      TEST_EQUAL(g_destroyedFramebuffers, release, ());
      TEST_EQUAL(g_destroyedRenderPasses, release, ());
    }
  }
}
}  // namespace vulkan_framebuffer_tests
