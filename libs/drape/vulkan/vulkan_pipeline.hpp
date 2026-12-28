#pragma once

#include "drape/binding_info.hpp"
#include "drape/depth_stencil_key.hpp"
#include "drape/pointers.hpp"
#include "drape/texture_types.hpp"
#include "drape/vulkan/vulkan_gpu_program.hpp"

#include <cstdint>
#include <map>

namespace dp
{
namespace vulkan
{
class VulkanPipeline
{
public:
  struct PipelineKey
  {
    bool operator<(PipelineKey const & rhs) const;

    VkRenderPass m_renderPass = {};
    ref_ptr<VulkanGpuProgram> m_program;
    DepthStencilKey m_depthStencil;
    BindingInfoArray m_bindingInfo;
    uint8_t m_bindingInfoCount = 0;
    VkPrimitiveTopology m_primitiveTopology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    bool m_blendingEnabled = false;
    bool m_cullingEnabled = true;
  };

  VulkanPipeline(VkDevice device, VkPhysicalDeviceProperties const & gpuProperties, uint32_t appVersionCode);
  void Dump(VkDevice device);
  void Destroy(VkDevice device);
  void ResetCache(VkDevice device);
  void ResetCache(VkDevice device, VkRenderPass renderPass);

  VkPipeline GetPipeline(VkDevice device, PipelineKey const & key);

private:
  uint32_t const m_appVersionCode;
  VkPipelineCache m_vulkanPipelineCache;

  using PipelineCache = std::map<PipelineKey, VkPipeline>;
  PipelineCache m_pipelineCache;
  bool m_isChanged = false;
};
}  // namespace vulkan
}  // namespace dp
