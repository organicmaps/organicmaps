#include "drape/vulkan/vulkan_base_context.hpp"

#include "drape/framebuffer.hpp"

#include "base/assert.hpp"

#include "std/target_os.hpp"

#include <algorithm>
#include <limits>
#include <sstream>

namespace dp
{
namespace vulkan
{
namespace
{
uint32_t constexpr kDefaultStagingBufferSizeInBytes = 3 * 1024 * 1024;
uint64_t constexpr kFenceTimeoutNanoseconds = 2'000'000'000;

uint16_t PackAttachmentsOperations(VulkanBaseContext::AttachmentsOperations const & operations)
{
  uint16_t result = 0;
  result |= operations.m_color.m_loadOp;
  result |= (operations.m_color.m_storeOp << 2);
  result |= operations.m_depth.m_loadOp << 4;
  result |= (operations.m_depth.m_storeOp << 6);
  result |= operations.m_stencil.m_loadOp << 8;
  result |= (operations.m_stencil.m_storeOp << 10);
  return result;
}
}  // namespace

VulkanBaseContext::VulkanBaseContext(VkInstance vulkanInstance, VkPhysicalDevice gpu,
                                     VkPhysicalDeviceProperties const & gpuProperties, VkDevice device,
                                     uint32_t renderingQueueFamilyIndex, ref_ptr<VulkanObjectManager> objectManager,
                                     drape_ptr<VulkanPipeline> && pipeline, bool hasPartialTextureUpdates,
                                     uint64_t imageAcquireTimeoutNanoseconds, bool swapchainMaintenanceEnabled)
  : m_vulkanInstance(vulkanInstance)
  , m_gpu(gpu)
  , m_gpuProperties(gpuProperties)
  , m_device(device)
  , m_renderingQueueFamilyIndex(renderingQueueFamilyIndex)
  , m_hasPartialTextureUpdates(hasPartialTextureUpdates)
  , m_imageAcquireTimeoutNanoseconds(imageAcquireTimeoutNanoseconds)
  , m_swapchainMaintenanceEnabled(swapchainMaintenanceEnabled)
  , m_objectManager(std::move(objectManager))
  , m_pipeline(std::move(pipeline))
  , m_presentAvailable(true)
{}

VulkanBaseContext::~VulkanBaseContext()
{
  if (m_pipeline)
  {
    m_pipeline->Destroy(m_device);
    m_pipeline.reset();
  }

  for (auto & b : m_defaultStagingBuffers)
    b.reset();

  ResetSwapchainAndDependencies();
  DestroySyncPrimitives();
  DestroyCommandPool();
}

std::string VulkanBaseContext::GetRendererName() const
{
  return m_gpuProperties.deviceName;
}

std::string VulkanBaseContext::GetRendererVersion() const
{
  std::ostringstream ss;
  ss << "API:" << VK_VERSION_MAJOR(m_gpuProperties.apiVersion) << "." << VK_VERSION_MINOR(m_gpuProperties.apiVersion)
     << "." << VK_VERSION_PATCH(m_gpuProperties.apiVersion)
     << "/Driver:" << VK_VERSION_MAJOR(m_gpuProperties.driverVersion) << "."
     << VK_VERSION_MINOR(m_gpuProperties.driverVersion) << "." << VK_VERSION_PATCH(m_gpuProperties.driverVersion);
  return ss.str();
}

bool VulkanBaseContext::HasPartialTextureUpdates() const
{
  return m_hasPartialTextureUpdates;
}

void VulkanBaseContext::Init(ApiVersion apiVersion)
{
  UNUSED_VALUE(apiVersion);
  for (auto & b : m_defaultStagingBuffers)
    b = make_unique_dp<VulkanStagingBuffer>(m_objectManager, kDefaultStagingBufferSizeInBytes);
}

void VulkanBaseContext::SetPresentAvailable(bool available)
{
  m_presentAvailable = available;
}

void VulkanBaseContext::DoneCurrent()
{
  // Context recreation can retain the Vulkan context while replacing framebuffer textures.
  if (!m_framebuffersData.empty())
    DestroyRenderPassAndFramebuffers();
  m_currentFramebuffer = nullptr;
}

bool VulkanBaseContext::SetSurface(VkSurfaceKHR surface, VkSurfaceFormatKHR surfaceFormat, m2::PointU & framebufferSize)
{
  ASSERT(m_surface == VK_NULL_HANDLE && surface != VK_NULL_HANDLE, ());
  m_surface = surface;
  m_surfaceFormat = surfaceFormat;
  m_framebufferSize = framebufferSize;
  // A zero extent defers allocation. A lost surface requires a new platform attachment.
  if (CreateSwapchainAndDependencies())
    framebufferSize = {m_surfaceCapabilities.currentExtent.width, m_surfaceCapabilities.currentExtent.height};
  else if (!HasSurface())
    return false;

  CreateSyncPrimitives();
  return true;
}

void VulkanBaseContext::ResetSurface(bool allowPipelineDump)
{
  ResetSwapchainAndDependencies();
  DestroySyncPrimitives();
  m_surface = VK_NULL_HANDLE;

  if (m_pipeline && allowPipelineDump)
    m_pipeline->Dump(m_device);
}

bool VulkanBaseContext::HandleSurfaceLoss(VkResult result)
{
  if (result != VK_ERROR_SURFACE_LOST_KHR)
    return false;

  // The factory retains ownership until the platform resets the surface.
  m_surface = VK_NULL_HANDLE;
  return true;
}

bool VulkanBaseContext::CreateSwapchainAndDependencies()
{
  auto const res = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_gpu, m_surface, &m_surfaceCapabilities);
  if (HandleSurfaceLoss(res))
    return false;
  CHECK_RESULT_VK_CALL(vkGetPhysicalDeviceSurfaceCapabilitiesKHR, res);
  m_surfaceCapabilities.currentExtent =
      ChooseSurfaceExtent(m_surfaceCapabilities, {m_framebufferSize.x, m_framebufferSize.y});
  if (m_surfaceCapabilities.currentExtent.width == 0 || m_surfaceCapabilities.currentExtent.height == 0)
    return false;

  // A native window can disappear between the capabilities query and creation.
  if (!CreateSwapchain())
    return false;
  CreateCommandBuffers();
  RecreateDepthTexture();
  return true;
}

void VulkanBaseContext::ResetSwapchainAndDependencies()
{
  if (m_swapchain == VK_NULL_HANDLE)
    return;

  DestroyRenderPassAndFramebuffers();
  m_depthTexture.reset();

  DestroyCommandBuffers();
  DestroySwapchain();
}

void VulkanBaseContext::SetRenderingQueue(VkQueue queue)
{
  m_queue = queue;
}

void VulkanBaseContext::Resize(uint32_t w, uint32_t h)
{
  m_framebufferSize = {w, h};
  // The platform can report a different extent on recreation. Defer allocation until presentation resumes.
  auto const & extent = m_surfaceCapabilities.currentExtent;
  if (m_swapchain != VK_NULL_HANDLE && (extent.width != w || extent.height != h))
    ResetSwapchainAndDependencies();
}

FrameStatus VulkanBaseContext::BeginRendering()
{
  if (!m_presentAvailable || !HasSurface())
    return FrameStatus::Suspended;

  if (m_swapchain == VK_NULL_HANDLE && !CreateSwapchainAndDependencies())
    return FrameStatus::Suspended;

  // Let the renderer service surface transitions even if the frame has not finished.
  auto res = vkWaitForFences(m_device, 1, &m_fences[m_inflightFrameIndex], VK_TRUE, kFenceTimeoutNanoseconds);
  if (res == VK_TIMEOUT)
    return FrameStatus::RetryLater;

  CHECK_RESULT_VK_CALL(vkWaitForFences, res);

  // The surface can become unavailable while vkWaitForFences is blocked.
  if (!m_presentAvailable)
    return FrameStatus::Suspended;

  res = vkAcquireNextImageKHR(m_device, m_swapchain, m_imageAcquireTimeoutNanoseconds,
                              m_acquireSemaphores[m_inflightFrameIndex], VK_NULL_HANDLE, &m_imageIndex);
  if (HandleSurfaceLoss(res))
    return FrameStatus::Suspended;
  if (res == VK_TIMEOUT)
    return FrameStatus::RetryLater;
  if (res == VK_ERROR_OUT_OF_DATE_KHR)
  {
    ResetSwapchainAndDependencies();
    return FrameStatus::RetryLater;
  }
  // SUBOPTIMAL delivers a usable image and signals the acquisition semaphore.
  if (res != VK_SUBOPTIMAL_KHR)
    CHECK_RESULT_VK_CALL(vkAcquireNextImageKHR, res);

  // Only a successful acquisition guarantees a submission that will signal this fence.
  CHECK_VK_CALL(vkResetFences(m_device, 1, &m_fences[m_inflightFrameIndex]));

  // Clear resources for the finished inflight frame.
  {
    for (auto const & h : m_handlers[static_cast<uint32_t>(HandlerType::PostPresent)])
      h.second(m_inflightFrameIndex);

    // Resetting of the default staging buffer is only after the finishing of current
    // inflight frame rendering. It prevents data collisions.
    m_defaultStagingBuffers[m_inflightFrameIndex]->Reset();

    // Descriptors can be used only on the thread which renders.
    m_objectManager->CollectDescriptorSetGroups(m_inflightFrameIndex);

    CollectMemory();
  }

  m_frameCounter++;

  m_objectManager->SetCurrentInflightFrameIndex(m_inflightFrameIndex);
  for (auto const & h : m_handlers[static_cast<uint32_t>(HandlerType::UpdateInflightFrame)])
    h.second(m_inflightFrameIndex);

  VkCommandBufferBeginInfo commandBufferBeginInfo = {};
  commandBufferBeginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  commandBufferBeginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

  CHECK_VK_CALL(vkBeginCommandBuffer(m_memoryCommandBuffers[m_inflightFrameIndex], &commandBufferBeginInfo));
  CHECK_VK_CALL(vkBeginCommandBuffer(m_renderingCommandBuffers[m_inflightFrameIndex], &commandBufferBeginInfo));

  return FrameStatus::Ready;
}

void VulkanBaseContext::EndRendering()
{
  // Flushing of the default staging buffer must be before submitting the queue.
  // It guarantees the graphics data coherence.
  m_defaultStagingBuffers[m_inflightFrameIndex]->Flush();

  for (auto const & h : m_handlers[static_cast<uint32_t>(HandlerType::PrePresent)])
    h.second(m_inflightFrameIndex);

  CHECK(m_isActiveRenderPass, ());
  m_isActiveRenderPass = false;
  vkCmdEndRenderPass(m_renderingCommandBuffers[m_inflightFrameIndex]);

  CHECK_VK_CALL(vkEndCommandBuffer(m_memoryCommandBuffers[m_inflightFrameIndex]));
  CHECK_VK_CALL(vkEndCommandBuffer(m_renderingCommandBuffers[m_inflightFrameIndex]));

  VkSubmitInfo submitInfo = {};
  VkPipelineStageFlags const waitStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  VkCommandBuffer commandBuffers[] = {m_memoryCommandBuffers[m_inflightFrameIndex],
                                      m_renderingCommandBuffers[m_inflightFrameIndex]};
  submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submitInfo.pWaitDstStageMask = &waitStageMask;
  submitInfo.pWaitSemaphores = &m_acquireSemaphores[m_inflightFrameIndex];
  submitInfo.waitSemaphoreCount = 1;
  ASSERT_LESS(m_imageIndex, m_renderSemaphores.size(), ());
  submitInfo.pSignalSemaphores = &m_renderSemaphores[m_imageIndex];
  submitInfo.signalSemaphoreCount = 1;
  submitInfo.commandBufferCount = 2;
  submitInfo.pCommandBuffers = commandBuffers;

  CHECK_VK_CALL(vkQueueSubmit(m_queue, 1, &submitInfo, m_fences[m_inflightFrameIndex]));
}

void VulkanBaseContext::SetFramebuffer(ref_ptr<dp::BaseFramebuffer> framebuffer)
{
  if (m_isActiveRenderPass)
  {
    vkCmdEndRenderPass(m_renderingCommandBuffers[m_inflightFrameIndex]);
    m_isActiveRenderPass = false;

    if (m_currentFramebuffer != nullptr)
    {
      ref_ptr<Framebuffer> fb = m_currentFramebuffer;
      ref_ptr<VulkanTexture> tex = fb->GetTexture()->GetHardwareTexture();

      // Allow to use framebuffer in the fragment shader in the next pass.
      tex->MakeImageLayoutTransition(
          m_renderingCommandBuffers[m_inflightFrameIndex], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
          VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    }
  }

  m_currentFramebuffer = framebuffer;
}

void VulkanBaseContext::ForgetFramebuffer(ref_ptr<dp::BaseFramebuffer> framebuffer)
{
  if (m_framebuffersData.count(framebuffer) == 0)
    return;
  vkDeviceWaitIdle(m_device);
  DestroyRenderPassAndFramebuffer(framebuffer);
}

void VulkanBaseContext::ApplyFramebuffer(std::string const & framebufferLabel)
{
  vkCmdSetStencilReference(m_renderingCommandBuffers[m_inflightFrameIndex], VK_STENCIL_FRONT_AND_BACK,
                           m_stencilReferenceValue);

  // Resizing a texture releases its cached framebuffer, so resolve the extent before consulting the cache.
  if (m_currentFramebuffer)
  {
    ref_ptr<dp::Framebuffer> framebuffer = m_currentFramebuffer;
    auto const & extent = m_surfaceCapabilities.currentExtent;
    framebuffer->SetSize(this, extent.width, extent.height);
  }

  // Calculate attachment operations.
  auto attachmentsOp = GetAttachmensOperations();
  if (m_currentFramebuffer == nullptr)
  {
    attachmentsOp.m_color.m_loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachmentsOp.m_depth.m_loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachmentsOp.m_stencil.m_loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachmentsOp.m_stencil.m_storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  }
  auto const packedAttachmentOperations = PackAttachmentsOperations(attachmentsOp);

  // Only an existing render pass can have incompatible attachment operations.
  if (auto const it = m_framebuffersData.find(m_currentFramebuffer);
      it != m_framebuffersData.end() && it->second.m_packedAttachmentOperations != packedAttachmentOperations)
  {
    vkDeviceWaitIdle(m_device);
    DestroyRenderPassAndFramebuffer(m_currentFramebuffer);
  }

  // Initialize render pass.
  auto & fbData = m_framebuffersData[m_currentFramebuffer];
  if (fbData.m_renderPass == VK_NULL_HANDLE)
  {
    VkFormat colorFormat = {};
    VkFormat depthFormat = {};

    if (m_currentFramebuffer == nullptr)
    {
      colorFormat = m_surfaceFormat.format;
      depthFormat = VulkanFormatUnpacker::Unpack(TextureFormat::Depth);

      fbData.m_packedAttachmentOperations = packedAttachmentOperations;
      fbData.m_renderPass =
          CreateRenderPass(2 /* attachmentsCount */, attachmentsOp, colorFormat, VK_IMAGE_LAYOUT_UNDEFINED,
                           VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, depthFormat, VK_IMAGE_LAYOUT_UNDEFINED,
                           VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    }
    else
    {
      ref_ptr<dp::Framebuffer> framebuffer = m_currentFramebuffer;
      auto const depthStencilRef = framebuffer->GetDepthStencilRef();
      auto const attachmentsCount = (depthStencilRef != nullptr) ? 2 : 1;
      colorFormat = VulkanFormatUnpacker::Unpack(framebuffer->GetTexture()->GetFormat());
      VkImageLayout initialDepthStencilLayout = VK_IMAGE_LAYOUT_UNDEFINED;
      if (depthStencilRef != nullptr)
      {
        depthFormat = VulkanFormatUnpacker::Unpack(depthStencilRef->GetTexture()->GetFormat());
        ref_ptr<VulkanTexture> depthStencilAttachment = depthStencilRef->GetTexture()->GetHardwareTexture();
        initialDepthStencilLayout = depthStencilAttachment->GetCurrentLayout();
      }

      fbData.m_packedAttachmentOperations = packedAttachmentOperations;
      fbData.m_renderPass =
          CreateRenderPass(attachmentsCount, attachmentsOp, colorFormat, VK_IMAGE_LAYOUT_UNDEFINED,
                           VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, depthFormat, initialDepthStencilLayout,
                           VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    }

    SET_DEBUG_NAME_VK(VK_OBJECT_TYPE_RENDER_PASS, fbData.m_renderPass, ("RP: " + framebufferLabel).c_str());
  }

  // Initialize framebuffers.
  if (fbData.m_framebuffers.empty())
  {
    if (m_currentFramebuffer == nullptr)
    {
      std::array<VkImageView, 2> attachmentViews = {};

      // Depth/Stencil attachment is the same for all swapchain-bound frame buffers.
      attachmentViews[1] = m_depthTexture->GetTextureView();

      VkFramebufferCreateInfo frameBufferCreateInfo = {};
      frameBufferCreateInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
      frameBufferCreateInfo.pNext = nullptr;
      frameBufferCreateInfo.renderPass = fbData.m_renderPass;
      frameBufferCreateInfo.attachmentCount = 2;
      frameBufferCreateInfo.pAttachments = attachmentViews.data();
      frameBufferCreateInfo.width = m_surfaceCapabilities.currentExtent.width;
      frameBufferCreateInfo.height = m_surfaceCapabilities.currentExtent.height;
      frameBufferCreateInfo.layers = 1;

      // Create frame buffers for every swap chain image.
      fbData.m_framebuffers.resize(m_swapchainImageViews.size());
      for (size_t i = 0; i < fbData.m_framebuffers.size(); ++i)
      {
        attachmentViews[0] = m_swapchainImageViews[i];
        CHECK_VK_CALL(vkCreateFramebuffer(m_device, &frameBufferCreateInfo, nullptr, &fbData.m_framebuffers[i]));
        SET_DEBUG_NAME_VK(VK_OBJECT_TYPE_FRAMEBUFFER, fbData.m_framebuffers[i],
                          ("FB: " + framebufferLabel + std::to_string(i)).c_str());
      }
    }
    else
    {
      ref_ptr<dp::Framebuffer> framebuffer = m_currentFramebuffer;
      auto const depthStencilRef = framebuffer->GetDepthStencilRef();
      auto const attachmentsCount = (depthStencilRef != nullptr) ? 2 : 1;
      std::vector<VkImageView> attachmentsViews(attachmentsCount);

      ref_ptr<VulkanTexture> colorAttachment = framebuffer->GetTexture()->GetHardwareTexture();

      attachmentsViews[0] = colorAttachment->GetTextureView();

      if (depthStencilRef != nullptr)
      {
        ref_ptr<VulkanTexture> depthStencilAttachment = depthStencilRef->GetTexture()->GetHardwareTexture();
        attachmentsViews[1] = depthStencilAttachment->GetTextureView();
      }

      VkFramebufferCreateInfo frameBufferCreateInfo = {};
      frameBufferCreateInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
      frameBufferCreateInfo.pNext = nullptr;
      frameBufferCreateInfo.renderPass = fbData.m_renderPass;
      frameBufferCreateInfo.attachmentCount = attachmentsCount;
      frameBufferCreateInfo.pAttachments = attachmentsViews.data();
      frameBufferCreateInfo.width = m_surfaceCapabilities.currentExtent.width;
      frameBufferCreateInfo.height = m_surfaceCapabilities.currentExtent.height;
      frameBufferCreateInfo.layers = 1;

      fbData.m_framebuffers.resize(1);
      CHECK_VK_CALL(vkCreateFramebuffer(m_device, &frameBufferCreateInfo, nullptr, &fbData.m_framebuffers[0]));
      SET_DEBUG_NAME_VK(VK_OBJECT_TYPE_FRAMEBUFFER, fbData.m_framebuffers[0], ("FB: " + framebufferLabel).c_str());
    }
  }

  // Make transitions for the current color and depth-stencil attachments.
  if (m_currentFramebuffer != nullptr)
  {
    ref_ptr<dp::Framebuffer> framebuffer = m_currentFramebuffer;
    ref_ptr<VulkanTexture> tex = framebuffer->GetTexture()->GetHardwareTexture();
    tex->MakeImageLayoutTransition(
        m_renderingCommandBuffers[m_inflightFrameIndex], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    if (auto ds = framebuffer->GetDepthStencilRef())
    {
      ref_ptr<VulkanTexture> dsTex = ds->GetTexture()->GetHardwareTexture();
      dsTex->MakeImageLayoutTransition(
          m_renderingCommandBuffers[m_inflightFrameIndex], VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
          VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,
          VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT);
    }
  }
  else
  {
    VkImageMemoryBarrier imageMemoryBarrier = {};
    imageMemoryBarrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    imageMemoryBarrier.pNext = nullptr;
    imageMemoryBarrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    imageMemoryBarrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_INPUT_ATTACHMENT_READ_BIT;
    imageMemoryBarrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    imageMemoryBarrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    imageMemoryBarrier.image = m_swapchainImages[m_imageIndex];
    imageMemoryBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    imageMemoryBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    imageMemoryBarrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    imageMemoryBarrier.subresourceRange.baseMipLevel = 0;
    imageMemoryBarrier.subresourceRange.levelCount = VK_REMAINING_MIP_LEVELS;
    imageMemoryBarrier.subresourceRange.baseArrayLayer = 0;
    imageMemoryBarrier.subresourceRange.layerCount = VK_REMAINING_ARRAY_LAYERS;
    vkCmdPipelineBarrier(m_renderingCommandBuffers[m_inflightFrameIndex], VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &imageMemoryBarrier);

    m_depthTexture->MakeImageLayoutTransition(
        m_renderingCommandBuffers[m_inflightFrameIndex], VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,
        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT);
  }

  m_pipelineKey.m_renderPass = fbData.m_renderPass;

  VkClearValue clearValues[2];
  clearValues[0].color = {
      {m_clearColor.GetRedF(), m_clearColor.GetGreenF(), m_clearColor.GetBlueF(), m_clearColor.GetAlphaF()}};
  clearValues[1].depthStencil = {1.0f, 0};

  VkRenderPassBeginInfo renderPassBeginInfo = {};
  renderPassBeginInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
  renderPassBeginInfo.renderPass = fbData.m_renderPass;
  renderPassBeginInfo.renderArea.offset.x = 0;
  renderPassBeginInfo.renderArea.offset.y = 0;
  renderPassBeginInfo.renderArea.extent = m_surfaceCapabilities.currentExtent;
  renderPassBeginInfo.clearValueCount = 2;
  renderPassBeginInfo.pClearValues = clearValues;
  renderPassBeginInfo.framebuffer = fbData.m_framebuffers[m_currentFramebuffer == nullptr ? m_imageIndex : 0];

  m_isActiveRenderPass = true;
  vkCmdBeginRenderPass(m_renderingCommandBuffers[m_inflightFrameIndex], &renderPassBeginInfo,
                       VK_SUBPASS_CONTENTS_INLINE);
}

void VulkanBaseContext::Present()
{
  VkPresentInfoKHR presentInfo = {};
  presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
  presentInfo.pNext = nullptr;
  presentInfo.swapchainCount = 1;
  presentInfo.pSwapchains = &m_swapchain;
  presentInfo.pImageIndices = &m_imageIndex;
  presentInfo.pWaitSemaphores = &m_renderSemaphores[m_imageIndex];
  presentInfo.waitSemaphoreCount = 1;

  VkFence presentFence = VK_NULL_HANDLE;
  VkSwapchainPresentFenceInfoKHR fenceInfo = {};
  if (m_swapchainMaintenanceEnabled)
  {
    presentFence = GetPresentFence();
    fenceInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_KHR;
    fenceInfo.swapchainCount = 1;
    fenceInfo.pFences = &presentFence;
    presentInfo.pNext = &fenceInfo;
  }

  auto const res = vkQueuePresentKHR(m_queue, &presentInfo);
  if (res != VK_SUBOPTIMAL_KHR && res != VK_ERROR_OUT_OF_DATE_KHR && !HandleSurfaceLoss(res))
    CHECK_RESULT_VK_CALL(vkQueuePresentKHR, res);

  m_inflightFrameIndex = (m_inflightFrameIndex + 1) % kMaxInflightFrames;

  m_pipelineKey = {};
  m_stencilReferenceValue = 1;
  ClearParamDescriptors();
}

void VulkanBaseContext::CollectMemory()
{
  m_objectManager->CollectObjects(m_inflightFrameIndex);
}

uint32_t VulkanBaseContext::RegisterHandler(HandlerType handlerType, ContextHandler && handler)
{
  static uint32_t counter = 0;
  CHECK_LESS(counter, std::numeric_limits<uint32_t>::max(), ());
  ASSERT(handler != nullptr, ());
  uint32_t const id = ++counter;
  m_handlers[static_cast<uint32_t>(handlerType)].emplace_back(std::make_pair(id, std::move(handler)));
  return id;
}

void VulkanBaseContext::UnregisterHandler(uint32_t id)
{
  for (auto & handlers : m_handlers)
    std::erase_if(handlers, [id](auto const & handler) { return handler.first == id; });
}

void VulkanBaseContext::ResetPipelineCache()
{
  vkDeviceWaitIdle(m_device);
  if (m_pipeline)
    m_pipeline->ResetCache(m_device);
}

void VulkanBaseContext::SetClearColor(Color const & color)
{
  m_clearColor = color;
}

void VulkanBaseContext::Clear(uint32_t clearBits, uint32_t storeBits)
{
  if (m_isActiveRenderPass)
  {
    VkClearRect clearRect = {};
    clearRect.baseArrayLayer = 0;
    clearRect.layerCount = 1;
    clearRect.rect.extent = m_surfaceCapabilities.currentExtent;
    clearRect.rect.offset.x = 0;
    clearRect.rect.offset.y = 0;

    uint32_t constexpr kMaxClearAttachment = 2;
    std::array<VkClearAttachment, kMaxClearAttachment> attachments = {};
    uint32_t attachmentsCount = 0;
    {
      if (clearBits & ClearBits::ColorBit)
      {
        VkClearAttachment attachment = {};
        attachment.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        attachment.colorAttachment = 0;
        attachment.clearValue.color = {
            {m_clearColor.GetRedF(), m_clearColor.GetGreenF(), m_clearColor.GetBlueF(), m_clearColor.GetAlphaF()}};
        CHECK_LESS(attachmentsCount, kMaxClearAttachment, ());
        attachments[attachmentsCount++] = std::move(attachment);
      }
      if (clearBits & ClearBits::DepthBit || clearBits & ClearBits::StencilBit)
      {
        VkClearAttachment attachment = {};
        if (clearBits & ClearBits::DepthBit)
          attachment.aspectMask |= VK_IMAGE_ASPECT_DEPTH_BIT;
        if (clearBits & ClearBits::StencilBit)
          attachment.aspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;
        attachment.clearValue.depthStencil = {1.0f, 0};
        CHECK_LESS(attachmentsCount, kMaxClearAttachment, ());
        attachments[attachmentsCount++] = std::move(attachment);
      }
    }

    vkCmdClearAttachments(m_renderingCommandBuffers[m_inflightFrameIndex], attachmentsCount, attachments.data(),
                          1 /* rectCount */, &clearRect);
  }
  else
  {
    m_clearBits |= clearBits;
    m_storeBits |= storeBits;
  }
}

VulkanBaseContext::AttachmentsOperations VulkanBaseContext::GetAttachmensOperations()
{
  AttachmentsOperations operations;

  // Here, if we do not clear attachments, we load data ONLY if we store it afterwards,
  // otherwise we use 'DontCare' option to improve performance.
  if (m_clearBits & ClearBits::ColorBit)
    operations.m_color.m_loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  else
    operations.m_color.m_loadOp =
        (m_storeBits & ClearBits::ColorBit) ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE;

  if (m_clearBits & ClearBits::DepthBit)
    operations.m_depth.m_loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  else
    operations.m_depth.m_loadOp =
        (m_storeBits & ClearBits::DepthBit) ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE;

  if (m_clearBits & ClearBits::StencilBit)
    operations.m_stencil.m_loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  else
    operations.m_stencil.m_loadOp =
        (m_storeBits & ClearBits::StencilBit) ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE;

  // Apply storing mode.
  if (m_storeBits & ClearBits::ColorBit)
    operations.m_color.m_storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  else
    operations.m_color.m_storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;

  if (m_storeBits & ClearBits::DepthBit)
    operations.m_depth.m_storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  else
    operations.m_depth.m_storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;

  if (m_storeBits & ClearBits::StencilBit)
    operations.m_stencil.m_storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  else
    operations.m_stencil.m_storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;

  m_clearBits = 0;
  m_storeBits = 0;

  return operations;
}

void VulkanBaseContext::SetViewport(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
  VkViewport viewport = {};
  viewport.x = x;
  viewport.y = y;
  viewport.width = w;
  viewport.height = h;
  viewport.minDepth = 0.0f;
  viewport.maxDepth = 1.0f;
  vkCmdSetViewport(m_renderingCommandBuffers[m_inflightFrameIndex], 0, 1, &viewport);

  SetScissor(x, y, w, h);
}

void VulkanBaseContext::SetScissor(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
  VkRect2D scissor = {};
  scissor.extent = {w, h};
  scissor.offset.x = x;
  scissor.offset.y = y;
  vkCmdSetScissor(m_renderingCommandBuffers[m_inflightFrameIndex], 0, 1, &scissor);
}

void VulkanBaseContext::SetDepthTestEnabled(bool enabled)
{
  m_pipelineKey.m_depthStencil.SetDepthTestEnabled(enabled);
}

void VulkanBaseContext::SetDepthTestFunction(TestFunction depthFunction)
{
  m_pipelineKey.m_depthStencil.SetDepthTestFunction(depthFunction);
}

void VulkanBaseContext::SetStencilTestEnabled(bool enabled)
{
  m_pipelineKey.m_depthStencil.SetStencilTestEnabled(enabled);
}

void VulkanBaseContext::SetStencilFunction(StencilFace face, TestFunction stencilFunction)
{
  m_pipelineKey.m_depthStencil.SetStencilFunction(face, stencilFunction);
}

void VulkanBaseContext::SetStencilActions(StencilFace face, StencilAction stencilFailAction,
                                          StencilAction depthFailAction, StencilAction passAction)
{
  m_pipelineKey.m_depthStencil.SetStencilActions(face, stencilFailAction, depthFailAction, passAction);
}

void VulkanBaseContext::SetStencilReferenceValue(uint32_t stencilReferenceValue)
{
  m_stencilReferenceValue = stencilReferenceValue;
}

void VulkanBaseContext::SetCullingEnabled(bool enabled)
{
  m_pipelineKey.m_cullingEnabled = enabled;
}

void VulkanBaseContext::SetPrimitiveTopology(VkPrimitiveTopology topology)
{
  m_pipelineKey.m_primitiveTopology = topology;
}

void VulkanBaseContext::SetBindingInfo(BindingInfoArray const & bindingInfo, uint8_t bindingInfoCount)
{
  if (bindingInfoCount != 0)
    std::copy(bindingInfo.begin(), bindingInfo.begin() + bindingInfoCount, m_pipelineKey.m_bindingInfo.begin());
  m_pipelineKey.m_bindingInfoCount = bindingInfoCount;
}

void VulkanBaseContext::SetProgram(ref_ptr<VulkanGpuProgram> program)
{
  m_pipelineKey.m_program = program;
}

void VulkanBaseContext::SetBlendingEnabled(bool blendingEnabled)
{
  m_pipelineKey.m_blendingEnabled = blendingEnabled;
}

void VulkanBaseContext::ApplyParamDescriptor(ParamDescriptor && descriptor)
{
  if (descriptor.m_type == ParamDescriptor::Type::DynamicUniformBuffer ||
      descriptor.m_type == ParamDescriptor::Type::DynamicStorageBuffer)
  {
    for (auto & param : m_paramDescriptors)
    {
      if (param.m_type == descriptor.m_type)
      {
        param = std::move(descriptor);
        return;
      }
    }
  }
  m_paramDescriptors.push_back(std::move(descriptor));
}

void VulkanBaseContext::ClearParamDescriptors()
{
  m_paramDescriptors.clear();
}

VkPipeline VulkanBaseContext::GetCurrentPipeline()
{
  return m_pipeline->GetPipeline(m_device, m_pipelineKey);
}

std::vector<ParamDescriptor> const & VulkanBaseContext::GetCurrentParamDescriptors() const
{
  CHECK(m_pipelineKey.m_program != nullptr, ());
  CHECK(!m_paramDescriptors.empty(), ("Shaders parameters are not set."));
  return m_paramDescriptors;
}

VkPipelineLayout VulkanBaseContext::GetCurrentPipelineLayout() const
{
  CHECK(m_pipelineKey.m_program != nullptr, ());
  return m_pipelineKey.m_program->GetPipelineLayout();
}

uint32_t VulkanBaseContext::GetCurrentDynamicBufferOffset() const
{
  for (auto const & p : m_paramDescriptors)
  {
    if (p.m_type == ParamDescriptor::Type::DynamicUniformBuffer)
      return p.m_bufferDynamicOffset;
    if (p.m_type == ParamDescriptor::Type::DynamicStorageBuffer)
      return p.m_bufferDynamicOffset;
  }
  CHECK(false, ("Shaders parameters are not set."));
  return 0;
}

VkSampler VulkanBaseContext::GetSampler(SamplerKey const & key)
{
  return m_objectManager->GetSampler(key);
}

VkCommandBuffer VulkanBaseContext::GetCurrentMemoryCommandBuffer() const
{
  return m_memoryCommandBuffers[m_inflightFrameIndex];
}

VkCommandBuffer VulkanBaseContext::GetCurrentRenderingCommandBuffer() const
{
  return m_renderingCommandBuffers[m_inflightFrameIndex];
}

ref_ptr<VulkanStagingBuffer> VulkanBaseContext::GetDefaultStagingBuffer() const
{
  return make_ref(m_defaultStagingBuffers[m_inflightFrameIndex]);
}

bool VulkanBaseContext::CreateSwapchain()
{
  ASSERT(m_surface != VK_NULL_HANDLE && m_swapchain == VK_NULL_HANDLE, ());

  VkSwapchainCreateInfoKHR swapchainCI = {};
  swapchainCI.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
  swapchainCI.pNext = nullptr;
  swapchainCI.surface = m_surface;
  // maxImageCount may be 0, that means there is no limit.
  // https://registry.khronos.org/vulkan/specs/latest/man/html/VkSurfaceCapabilitiesKHR.html
  uint32_t minImagesCount = m_surfaceCapabilities.minImageCount + 1;
  if (m_surfaceCapabilities.maxImageCount != 0)
    minImagesCount = std::min(minImagesCount, m_surfaceCapabilities.maxImageCount);
  swapchainCI.minImageCount = minImagesCount;
  swapchainCI.imageFormat = m_surfaceFormat.format;
  swapchainCI.imageColorSpace = m_surfaceFormat.colorSpace;
  swapchainCI.imageExtent = m_surfaceCapabilities.currentExtent;

  swapchainCI.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  if (m_surfaceCapabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT)
    swapchainCI.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  if (m_surfaceCapabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)
    swapchainCI.imageUsage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;

  CHECK(m_surfaceCapabilities.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR, ());
  swapchainCI.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;

  swapchainCI.imageArrayLayers = 1;
  swapchainCI.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
  swapchainCI.queueFamilyIndexCount = 0;
  swapchainCI.pQueueFamilyIndices = nullptr;

  swapchainCI.compositeAlpha = ChooseCompositeAlpha(m_surfaceCapabilities.supportedCompositeAlpha);
#if defined(OMIM_OS_LINUX) && defined(OMIM_OS_DESKTOP)
  // Wayland guarantees MAILBOX. FIFO can block on a hidden window's frame callback.
  swapchainCI.presentMode = VK_PRESENT_MODE_MAILBOX_KHR;
#else
  swapchainCI.presentMode = VK_PRESENT_MODE_FIFO_KHR;
#endif
  swapchainCI.oldSwapchain = VK_NULL_HANDLE;
  swapchainCI.clipped = VK_TRUE;

  VkSwapchainKHR swapchain;
  auto const result = vkCreateSwapchainKHR(m_device, &swapchainCI, nullptr, &swapchain);
  if (HandleSurfaceLoss(result))
    return false;
  CHECK_RESULT_VK_CALL(vkCreateSwapchainKHR, result);
  m_swapchain = swapchain;

  // Create swapchain image views.
  uint32_t swapchainImageCount = 0;
  CHECK_VK_CALL(vkGetSwapchainImagesKHR(m_device, m_swapchain, &swapchainImageCount, nullptr));

  m_swapchainImages.resize(swapchainImageCount);
  CHECK_VK_CALL(vkGetSwapchainImagesKHR(m_device, m_swapchain, &swapchainImageCount, m_swapchainImages.data()));

  m_swapchainImageViews.resize(swapchainImageCount);
  m_renderSemaphores.resize(swapchainImageCount);
  VkSemaphoreCreateInfo semaphoreCI = {};
  semaphoreCI.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
  for (auto & semaphore : m_renderSemaphores)
    CHECK_VK_CALL(vkCreateSemaphore(m_device, &semaphoreCI, nullptr, &semaphore));

  for (size_t i = 0; i < m_swapchainImageViews.size(); ++i)
  {
    VkImageViewCreateInfo swapchainImageViewCI = {};
    swapchainImageViewCI.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    swapchainImageViewCI.image = m_swapchainImages[i];
    swapchainImageViewCI.viewType = VK_IMAGE_VIEW_TYPE_2D;
    swapchainImageViewCI.format = m_surfaceFormat.format;
    swapchainImageViewCI.components = {VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_G, VK_COMPONENT_SWIZZLE_B,
                                       VK_COMPONENT_SWIZZLE_A};
    swapchainImageViewCI.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    swapchainImageViewCI.subresourceRange.baseMipLevel = 0;
    swapchainImageViewCI.subresourceRange.levelCount = 1;
    swapchainImageViewCI.subresourceRange.baseArrayLayer = 0;
    swapchainImageViewCI.subresourceRange.layerCount = 1;
    CHECK_VK_CALL(vkCreateImageView(m_device, &swapchainImageViewCI, nullptr, &m_swapchainImageViews[i]));
  }
  return true;
}

void VulkanBaseContext::DestroySwapchain()
{
  // ResetPipelineCache has drained the device. Presentation can still own images
  // and wait semaphores, so also wait for present fences when supported.
  DestroyPresentFences();
  for (auto const & imageView : m_swapchainImageViews)
    vkDestroyImageView(m_device, imageView, nullptr);
  m_swapchainImageViews.clear();
  m_swapchainImages.clear();
  for (auto const semaphore : m_renderSemaphores)
    vkDestroySemaphore(m_device, semaphore, nullptr);
  m_renderSemaphores.clear();
  vkDestroySwapchainKHR(m_device, m_swapchain, nullptr);
  m_swapchain = VK_NULL_HANDLE;
}

void VulkanBaseContext::DestroyRenderPassAndFramebuffers()
{
  ResetPipelineCache();

  for (auto & fbData : m_framebuffersData)
  {
    for (auto & framebuffer : fbData.second.m_framebuffers)
      vkDestroyFramebuffer(m_device, framebuffer, nullptr);
    vkDestroyRenderPass(m_device, fbData.second.m_renderPass, nullptr);
  }
  m_framebuffersData.clear();
}

void VulkanBaseContext::DestroyRenderPassAndFramebuffer(ref_ptr<BaseFramebuffer> framebuffer)
{
  auto const & fbData = m_framebuffersData[framebuffer];
  if (m_pipeline && fbData.m_renderPass != VK_NULL_HANDLE)
    m_pipeline->ResetCache(m_device, fbData.m_renderPass);

  for (auto & fb : fbData.m_framebuffers)
    vkDestroyFramebuffer(m_device, fb, nullptr);

  if (fbData.m_renderPass != VK_NULL_HANDLE)
    vkDestroyRenderPass(m_device, fbData.m_renderPass, nullptr);

  m_framebuffersData.erase(framebuffer);
}

void VulkanBaseContext::CreateCommandPool()
{
  VkCommandPoolCreateInfo commandPoolCI = {};
  commandPoolCI.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  // This flag will implicitly reset command buffers from this pool when calling vkBeginCommandBuffer.
  commandPoolCI.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  commandPoolCI.queueFamilyIndex = m_renderingQueueFamilyIndex;
  CHECK_VK_CALL(vkCreateCommandPool(m_device, &commandPoolCI, nullptr, &m_commandPool));
}

void VulkanBaseContext::DestroyCommandPool()
{
  if (m_commandPool != VK_NULL_HANDLE)
  {
    vkDestroyCommandPool(m_device, m_commandPool, nullptr);
    m_commandPool = VK_NULL_HANDLE;
  }
}

void VulkanBaseContext::CreateCommandBuffers()
{
  CHECK(m_commandPool != VK_NULL_HANDLE, ());
  VkCommandBufferAllocateInfo cmdBufAllocateInfo = {};
  cmdBufAllocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmdBufAllocateInfo.commandPool = m_commandPool;
  cmdBufAllocateInfo.commandBufferCount = 1;
  cmdBufAllocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;

  for (auto & cb : m_memoryCommandBuffers)
    CHECK_VK_CALL(vkAllocateCommandBuffers(m_device, &cmdBufAllocateInfo, &cb));

  for (auto & cb : m_renderingCommandBuffers)
    CHECK_VK_CALL(vkAllocateCommandBuffers(m_device, &cmdBufAllocateInfo, &cb));
}

void VulkanBaseContext::DestroyCommandBuffers()
{
  for (auto & cb : m_memoryCommandBuffers)
  {
    if (cb == VK_NULL_HANDLE)
      continue;

    vkFreeCommandBuffers(m_device, m_commandPool, 1, &cb);
    cb = VK_NULL_HANDLE;
  }

  for (auto & cb : m_renderingCommandBuffers)
  {
    if (cb == VK_NULL_HANDLE)
      continue;

    vkFreeCommandBuffers(m_device, m_commandPool, 1, &cb);
    cb = VK_NULL_HANDLE;
  }
}

void VulkanBaseContext::CreateSyncPrimitives()
{
  VkFenceCreateInfo fenceCI = {};
  fenceCI.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
  fenceCI.flags = VK_FENCE_CREATE_SIGNALED_BIT;
  for (auto & f : m_fences)
    CHECK_VK_CALL(vkCreateFence(m_device, &fenceCI, nullptr, &f));

  VkSemaphoreCreateInfo semaphoreCI = {};
  semaphoreCI.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

  for (auto & s : m_acquireSemaphores)
    CHECK_VK_CALL(vkCreateSemaphore(m_device, &semaphoreCI, nullptr, &s));
}

void VulkanBaseContext::DestroySyncPrimitives()
{
  for (auto & f : m_fences)
  {
    if (f == VK_NULL_HANDLE)
      continue;

    vkDestroyFence(m_device, f, nullptr);
    f = VK_NULL_HANDLE;
  }

  for (auto & s : m_acquireSemaphores)
  {
    if (s == VK_NULL_HANDLE)
      continue;

    vkDestroySemaphore(m_device, s, nullptr);
    s = VK_NULL_HANDLE;
  }
}

VkFence VulkanBaseContext::GetPresentFence()
{
  for (auto const fence : m_presentFences)
  {
    auto const status = vkGetFenceStatus(m_device, fence);
    if (status == VK_NOT_READY)
      continue;
    CHECK_RESULT_VK_CALL(vkGetFenceStatus, status);
    CHECK_VK_CALL(vkResetFences(m_device, 1, &fence));
    return fence;
  }

  VkFenceCreateInfo info = {};
  info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
  VkFence fence = VK_NULL_HANDLE;
  CHECK_VK_CALL(vkCreateFence(m_device, &info, nullptr, &fence));
  m_presentFences.push_back(fence);
  return fence;
}

void VulkanBaseContext::DestroyPresentFences()
{
  if (m_presentFences.empty())
    return;
  CHECK_VK_CALL(vkWaitForFences(m_device, static_cast<uint32_t>(m_presentFences.size()), m_presentFences.data(),
                                VK_TRUE, kFenceTimeoutNanoseconds));
  for (auto const fence : m_presentFences)
    vkDestroyFence(m_device, fence, nullptr);
  m_presentFences.clear();
}

void VulkanBaseContext::RecreateDepthTexture()
{
  Texture::Params params;
  params.m_width = m_surfaceCapabilities.currentExtent.width;
  params.m_height = m_surfaceCapabilities.currentExtent.height;
  params.m_format = TextureFormat::Depth;
  params.m_allocator = GetDefaultAllocator(this);
  params.m_isRenderTarget = true;

  m_depthTexture = make_unique_dp<VulkanTexture>(params.m_allocator);
  m_depthTexture->Create(this, params, nullptr);
}

VkRenderPass VulkanBaseContext::CreateRenderPass(uint32_t attachmentsCount, AttachmentsOperations const & attachmentsOp,
                                                 VkFormat colorFormat, VkImageLayout initLayout,
                                                 VkImageLayout finalLayout, VkFormat depthFormat,
                                                 VkImageLayout depthInitLayout, VkImageLayout depthFinalLayout)
{
  std::vector<VkAttachmentDescription> attachments(attachmentsCount);

  attachments[0].format = colorFormat;
  attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
  attachments[0].loadOp = attachmentsOp.m_color.m_loadOp;
  attachments[0].storeOp = attachmentsOp.m_color.m_storeOp;
  attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  attachments[0].initialLayout = initLayout;
  attachments[0].finalLayout = finalLayout;

  if (attachmentsCount == 2)
  {
    attachments[1].format = depthFormat;
    attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[1].loadOp = attachmentsOp.m_depth.m_loadOp;
    attachments[1].storeOp = attachmentsOp.m_depth.m_storeOp;
    attachments[1].stencilLoadOp = attachmentsOp.m_stencil.m_loadOp;
    attachments[1].stencilStoreOp = attachmentsOp.m_stencil.m_storeOp;
    attachments[1].initialLayout = depthInitLayout;
    attachments[1].finalLayout = depthFinalLayout;
  }

  VkAttachmentReference colorReference = {};
  colorReference.attachment = 0;
  colorReference.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

  VkAttachmentReference depthReference = {};
  depthReference.attachment = 1;
  depthReference.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

  VkSubpassDescription subpassDescription = {};
  subpassDescription.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpassDescription.colorAttachmentCount = 1;
  subpassDescription.pColorAttachments = &colorReference;
  subpassDescription.pDepthStencilAttachment = attachmentsCount == 2 ? &depthReference : nullptr;
  subpassDescription.inputAttachmentCount = 0;
  subpassDescription.pInputAttachments = nullptr;
  subpassDescription.preserveAttachmentCount = 0;
  subpassDescription.pPreserveAttachments = nullptr;
  subpassDescription.pResolveAttachments = nullptr;

  std::array<VkSubpassDependency, 4> dependencies = {};

  // Write-after-write for depth/stencil attachment (begin render pass).
  dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
  dependencies[0].dstSubpass = 0;
  dependencies[0].srcStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
  dependencies[0].dstStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
  dependencies[0].srcAccessMask = 0;
  dependencies[0].dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
  dependencies[0].dependencyFlags = 0;

  // Write-after-write for color attachment (begin render pass).
  dependencies[1].srcSubpass = VK_SUBPASS_EXTERNAL;
  dependencies[1].dstSubpass = 0;
  dependencies[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dependencies[1].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dependencies[1].srcAccessMask = 0;
  dependencies[1].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  dependencies[1].dependencyFlags = 0;

  // Read-after-write and write-after-write for color attachment (end render pass).
  dependencies[2].srcSubpass = 0;
  dependencies[2].dstSubpass = VK_SUBPASS_EXTERNAL;
  dependencies[2].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dependencies[2].dstStageMask = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
  dependencies[2].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  dependencies[2].dstAccessMask = VK_ACCESS_MEMORY_READ_BIT;
  dependencies[2].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;

  // Write-after-write for depth attachment (end render pass).
  // Write-after-write happens because of layout transition to the final layout.
  dependencies[3].srcSubpass = 0;
  dependencies[3].dstSubpass = VK_SUBPASS_EXTERNAL;
  dependencies[3].srcStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
  dependencies[3].dstStageMask = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
  dependencies[3].srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
  dependencies[3].dstAccessMask = 0;
  dependencies[3].dependencyFlags = 0;

  VkRenderPassCreateInfo renderPassInfo = {};
  renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
  renderPassInfo.attachmentCount = attachmentsCount;
  renderPassInfo.pAttachments = attachments.data();
  renderPassInfo.subpassCount = 1;
  renderPassInfo.pSubpasses = &subpassDescription;
  renderPassInfo.dependencyCount = static_cast<uint32_t>(dependencies.size());
  renderPassInfo.pDependencies = dependencies.data();

  VkRenderPass renderPass = {};
  CHECK_VK_CALL(vkCreateRenderPass(m_device, &renderPassInfo, nullptr, &renderPass));

  return renderPass;
}
}  // namespace vulkan
}  // namespace dp
