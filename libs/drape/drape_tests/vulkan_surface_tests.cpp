#include "testing/testing.hpp"

#include "drape/vulkan/vulkan_utils.hpp"

#include <limits>

namespace vulkan_surface_tests
{
using dp::vulkan::ChooseSurfaceExtent;

VkSurfaceCapabilitiesKHR Capabilities()
{
  VkSurfaceCapabilitiesKHR capabilities = {};
  capabilities.currentExtent = {640, 480};
  capabilities.minImageExtent = {100, 100};
  capabilities.maxImageExtent = {1024, 1024};
  return capabilities;
}

void CheckExtent(VkSurfaceCapabilitiesKHR const & capabilities, VkExtent2D framebufferSize, VkExtent2D expected)
{
  auto const extent = ChooseSurfaceExtent(capabilities, framebufferSize);
  TEST_EQUAL(extent.width, expected.width, ());
  TEST_EQUAL(extent.height, expected.height, ());
}

UNIT_TEST(VulkanSurface_FixedExtent)
{
  CheckExtent(Capabilities(), {800, 600}, {640, 480});
}

UNIT_TEST(VulkanSurface_CompositeAlphaUsesSupportedModes)
{
  for (auto const mode : {VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
                          VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR})
    TEST(dp::vulkan::ChooseCompositeAlpha(mode) == mode, ());
  TEST(dp::vulkan::ChooseCompositeAlpha(VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR | VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR) ==
           VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
       ());
}

UNIT_TEST(VulkanSurface_UnspecifiedExtent)
{
  auto capabilities = Capabilities();
  auto const unspecified = std::numeric_limits<uint32_t>::max();
  capabilities.currentExtent = {unspecified, unspecified};
  CheckExtent(capabilities, {800, 600}, {800, 600});
  CheckExtent(capabilities, {50, 2000}, {100, 1024});
}

UNIT_TEST(VulkanSurface_ZeroExtentDefersAllocation)
{
  auto capabilities = Capabilities();
  CheckExtent(capabilities, {0, 480}, {});
  CheckExtent(capabilities, {640, 0}, {});
  capabilities.currentExtent = {};
  CheckExtent(capabilities, {640, 480}, {});
  auto const unspecified = std::numeric_limits<uint32_t>::max();
  capabilities.currentExtent = {unspecified, unspecified};
  capabilities.minImageExtent = capabilities.maxImageExtent = {};
  CheckExtent(capabilities, {640, 480}, {});
}
}  // namespace vulkan_surface_tests
