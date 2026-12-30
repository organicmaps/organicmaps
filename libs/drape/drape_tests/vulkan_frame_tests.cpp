#include "testing/testing.hpp"

#include "drape/drape_tests/vulkan_test_helpers.hpp"

#include "drape/vulkan/vulkan_base_context.hpp"
#include "drape/vulkan/vulkan_object_manager.hpp"

#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace vulkan_frame_tests
{
using dp::FrameStatus;
using vulkan_tests::Handle;
using vulkan_tests::ScopedEntryPoint;

struct Calls
{
  uintptr_t m_nextHandle = 100;
  uint32_t m_imageCount = 3;
  VkSurfaceCapabilitiesKHR m_capabilities = {};
  VkResult m_capabilitiesResult = VK_SUCCESS;
  VkResult m_createResult = VK_SUCCESS;
  VkExtent2D m_createSize = {};
  VkResult m_acquireResult = VK_TIMEOUT;
  VkResult m_fenceResult = VK_SUCCESS;
  VkResult m_submitResult = VK_SUCCESS;
  VkResult m_presentResult = VK_SUCCESS;
  uint64_t m_acquireTimeout = 0;
  uint64_t m_fenceTimeout = 0;
  dp::GraphicsContext * m_pauseDuringFenceWait = nullptr;
  unsigned m_acquires = 0;
  unsigned m_idleWaits = 0;
  unsigned m_fenceResets = 0;
  unsigned m_commandBegins = 0;
  VkFence m_resetFence = VK_NULL_HANDLE;
  VkSemaphore m_acquireSemaphore = VK_NULL_HANDLE;
  VkSemaphore m_submitWaitSemaphore = VK_NULL_HANDLE;
  VkSemaphore m_submitSignalSemaphore = VK_NULL_HANDLE;
  VkSemaphore m_presentWaitSemaphore = VK_NULL_HANDLE;
  uint32_t m_presentImage = 0;
  VkFence m_presentFence = VK_NULL_HANDLE;
  std::vector<VkFence> m_createdFences;
  std::map<VkFence, VkResult> m_fenceStatus;
  std::vector<std::string> m_retirement;
  std::vector<VkSemaphore> m_createdSemaphores;
  std::vector<VkSemaphore> m_destroyedSemaphores;
} g_calls;

VKAPI_ATTR VkResult VKAPI_CALL DeviceWaitIdle(VkDevice)
{
  ++g_calls.m_idleWaits;
  return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL WaitForFences(VkDevice, uint32_t count, VkFence const * fences, VkBool32,
                                             uint64_t timeout)
{
  g_calls.m_fenceTimeout = timeout;
  if (g_calls.m_pauseDuringFenceWait)
    g_calls.m_pauseDuringFenceWait->SetPresentAvailable(false);
  if (g_calls.m_fenceStatus.contains(fences[0]))
  {
    g_calls.m_retirement.push_back("fences waited");
    for (uint32_t i = 0; i < count; ++i)
      g_calls.m_fenceStatus[fences[i]] = VK_SUCCESS;
  }
  return g_calls.m_fenceResult;
}

VKAPI_ATTR VkResult VKAPI_CALL AcquireNextImage(VkDevice, VkSwapchainKHR, uint64_t timeout, VkSemaphore semaphore,
                                                VkFence, uint32_t * image)
{
  ++g_calls.m_acquires;
  g_calls.m_acquireTimeout = timeout;
  g_calls.m_acquireSemaphore = semaphore;
  if (g_calls.m_acquireResult == VK_SUCCESS || g_calls.m_acquireResult == VK_SUBOPTIMAL_KHR)
    *image = 2;  // Deliberately different from the initial in-flight frame index, zero.
  return g_calls.m_acquireResult;
}

VKAPI_ATTR VkResult VKAPI_CALL ResetFences(VkDevice, uint32_t count, VkFence const * fences)
{
  TEST_EQUAL(count, 1, ());
  ++g_calls.m_fenceResets;
  g_calls.m_resetFence = fences[0];
  if (g_calls.m_fenceStatus.contains(fences[0]))
    g_calls.m_fenceStatus[fences[0]] = VK_NOT_READY;
  return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL BeginCommandBuffer(VkCommandBuffer, VkCommandBufferBeginInfo const *)
{
  ++g_calls.m_commandBegins;
  return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL EndCommandBuffer(VkCommandBuffer)
{
  return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL EndRenderPass(VkCommandBuffer) {}

VKAPI_ATTR VkResult VKAPI_CALL QueueSubmit(VkQueue, uint32_t count, VkSubmitInfo const * info, VkFence)
{
  TEST_EQUAL(count, 1, ());
  TEST_EQUAL(info->waitSemaphoreCount, 1, ());
  TEST_EQUAL(info->signalSemaphoreCount, 1, ());
  g_calls.m_submitWaitSemaphore = info->pWaitSemaphores[0];
  g_calls.m_submitSignalSemaphore = info->pSignalSemaphores[0];
  return g_calls.m_submitResult;
}

VKAPI_ATTR VkResult VKAPI_CALL QueuePresent(VkQueue, VkPresentInfoKHR const * info)
{
  TEST_EQUAL(info->waitSemaphoreCount, 1, ());
  TEST_EQUAL(info->swapchainCount, 1, ());
  g_calls.m_presentWaitSemaphore = info->pWaitSemaphores[0];
  g_calls.m_presentImage = info->pImageIndices[0];
  g_calls.m_presentFence = VK_NULL_HANDLE;
  if (info->pNext)
  {
    auto const * fences = static_cast<VkSwapchainPresentFenceInfoKHR const *>(info->pNext);
    TEST_EQUAL(fences->sType, VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_KHR, ());
    TEST_EQUAL(fences->swapchainCount, 1, ());
    g_calls.m_presentFence = fences->pFences[0];
  }
  return g_calls.m_presentResult;
}

VKAPI_ATTR VkResult VKAPI_CALL CreateSemaphore(VkDevice, VkSemaphoreCreateInfo const *, VkAllocationCallbacks const *,
                                               VkSemaphore * semaphore)
{
  *semaphore = Handle<VkSemaphore>(g_calls.m_nextHandle++);
  g_calls.m_createdSemaphores.push_back(*semaphore);
  return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL DestroySemaphore(VkDevice, VkSemaphore semaphore, VkAllocationCallbacks const *)
{
  g_calls.m_destroyedSemaphores.push_back(semaphore);
  g_calls.m_retirement.push_back("semaphore destroyed");
}

VKAPI_ATTR void VKAPI_CALL FreeCommandBuffers(VkDevice, VkCommandPool, uint32_t, VkCommandBuffer const *) {}

VKAPI_ATTR VkResult VKAPI_CALL GetSurfaceCapabilities(VkPhysicalDevice, VkSurfaceKHR, VkSurfaceCapabilitiesKHR * caps)
{
  *caps = g_calls.m_capabilities;
  return g_calls.m_capabilitiesResult;
}

VKAPI_ATTR VkResult VKAPI_CALL CreateSwapchain(VkDevice, VkSwapchainCreateInfoKHR const * info,
                                               VkAllocationCallbacks const *, VkSwapchainKHR * swapchain)
{
  g_calls.m_createSize = info->imageExtent;
  if (g_calls.m_createResult == VK_SUCCESS)
    *swapchain = Handle<VkSwapchainKHR>(g_calls.m_nextHandle++);
  return g_calls.m_createResult;
}

VKAPI_ATTR void VKAPI_CALL DestroySwapchain(VkDevice, VkSwapchainKHR, VkAllocationCallbacks const *)
{
  g_calls.m_retirement.push_back("swapchain destroyed");
}

VKAPI_ATTR VkResult VKAPI_CALL GetSwapchainImages(VkDevice, VkSwapchainKHR, uint32_t * count, VkImage * images)
{
  if (images)
    for (uint32_t i = 0; i < g_calls.m_imageCount; ++i)
      images[i] = Handle<VkImage>(g_calls.m_nextHandle++);
  *count = g_calls.m_imageCount;
  return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL CreateImageView(VkDevice, VkImageViewCreateInfo const *, VkAllocationCallbacks const *,
                                               VkImageView * view)
{
  *view = Handle<VkImageView>(g_calls.m_nextHandle++);
  return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL DestroyImageView(VkDevice, VkImageView, VkAllocationCallbacks const *) {}

VKAPI_ATTR VkResult VKAPI_CALL CreateFence(VkDevice, VkFenceCreateInfo const *, VkAllocationCallbacks const *,
                                           VkFence * fence)
{
  *fence = Handle<VkFence>(g_calls.m_nextHandle++);
  g_calls.m_createdFences.push_back(*fence);
  g_calls.m_fenceStatus[*fence] = VK_NOT_READY;
  return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL DestroyFence(VkDevice, VkFence fence, VkAllocationCallbacks const *)
{
  g_calls.m_fenceStatus.erase(fence);
}

VKAPI_ATTR VkResult VKAPI_CALL FenceStatus(VkDevice, VkFence fence)
{
  return g_calls.m_fenceStatus.at(fence);
}

VKAPI_ATTR VkResult VKAPI_CALL CreateBuffer(VkDevice, VkBufferCreateInfo const *, VkAllocationCallbacks const *,
                                            VkBuffer * buffer)
{
  *buffer = Handle<VkBuffer>(g_calls.m_nextHandle++);
  return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL DestroyBuffer(VkDevice, VkBuffer, VkAllocationCallbacks const *) {}

VKAPI_ATTR void VKAPI_CALL GetBufferRequirements(VkDevice, VkBuffer, VkMemoryRequirements * requirements)
{
  *requirements = {.size = 3 * 1024 * 1024, .alignment = 64, .memoryTypeBits = 1};
}

VKAPI_ATTR VkResult VKAPI_CALL AllocateMemory(VkDevice, VkMemoryAllocateInfo const *, VkAllocationCallbacks const *,
                                              VkDeviceMemory * memory)
{
  *memory = Handle<VkDeviceMemory>(g_calls.m_nextHandle++);
  return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL FreeMemory(VkDevice, VkDeviceMemory, VkAllocationCallbacks const *) {}
VKAPI_ATTR VkResult VKAPI_CALL BindBufferMemory(VkDevice, VkBuffer, VkDeviceMemory, VkDeviceSize)
{
  return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL MapMemory(VkDevice, VkDeviceMemory, VkDeviceSize, VkDeviceSize, VkMemoryMapFlags,
                                         void ** pointer)
{
  // These frames do not upload payloads; the real staging buffers only reset their reservation metadata.
  static uint8_t byte;
  *pointer = &byte;
  return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL UnmapMemory(VkDevice, VkDeviceMemory) {}

class VulkanCalls
{
public:
  VulkanCalls()
  {
    g_calls = {};
    auto & caps = g_calls.m_capabilities;
    caps.minImageCount = 1;
    caps.currentExtent = {640, 480};
    caps.supportedTransforms = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    caps.supportedCompositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
  }

private:
  ScopedEntryPoint<PFN_vkDeviceWaitIdle> m_idle{vkDeviceWaitIdle, &DeviceWaitIdle};
  ScopedEntryPoint<PFN_vkWaitForFences> m_wait{vkWaitForFences, &WaitForFences};
  ScopedEntryPoint<PFN_vkAcquireNextImageKHR> m_acquire{vkAcquireNextImageKHR, &AcquireNextImage};
  ScopedEntryPoint<PFN_vkResetFences> m_reset{vkResetFences, &ResetFences};
  ScopedEntryPoint<PFN_vkBeginCommandBuffer> m_begin{vkBeginCommandBuffer, &BeginCommandBuffer};
  ScopedEntryPoint<PFN_vkEndCommandBuffer> m_end{vkEndCommandBuffer, &EndCommandBuffer};
  ScopedEntryPoint<PFN_vkCmdEndRenderPass> m_endPass{vkCmdEndRenderPass, &EndRenderPass};
  ScopedEntryPoint<PFN_vkQueueSubmit> m_submit{vkQueueSubmit, &QueueSubmit};
  ScopedEntryPoint<PFN_vkQueuePresentKHR> m_present{vkQueuePresentKHR, &QueuePresent};
  ScopedEntryPoint<PFN_vkCreateSemaphore> m_createSemaphore{vkCreateSemaphore, &CreateSemaphore};
  ScopedEntryPoint<PFN_vkDestroySemaphore> m_destroySemaphore{vkDestroySemaphore, &DestroySemaphore};
  ScopedEntryPoint<PFN_vkFreeCommandBuffers> m_freeCommands{vkFreeCommandBuffers, &FreeCommandBuffers};
  ScopedEntryPoint<PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR> m_caps{vkGetPhysicalDeviceSurfaceCapabilitiesKHR,
                                                                         &GetSurfaceCapabilities};
  ScopedEntryPoint<PFN_vkCreateSwapchainKHR> m_createSwapchain{vkCreateSwapchainKHR, &CreateSwapchain};
  ScopedEntryPoint<PFN_vkDestroySwapchainKHR> m_destroySwapchain{vkDestroySwapchainKHR, &DestroySwapchain};
  ScopedEntryPoint<PFN_vkGetSwapchainImagesKHR> m_images{vkGetSwapchainImagesKHR, &GetSwapchainImages};
  ScopedEntryPoint<PFN_vkCreateImageView> m_createView{vkCreateImageView, &CreateImageView};
  ScopedEntryPoint<PFN_vkDestroyImageView> m_destroyView{vkDestroyImageView, &DestroyImageView};
  ScopedEntryPoint<PFN_vkCreateFence> m_createFence{vkCreateFence, &CreateFence};
  ScopedEntryPoint<PFN_vkDestroyFence> m_destroyFence{vkDestroyFence, &DestroyFence};
  ScopedEntryPoint<PFN_vkGetFenceStatus> m_fenceStatus{vkGetFenceStatus, &FenceStatus};
  ScopedEntryPoint<PFN_vkCreateBuffer> m_createBuffer{vkCreateBuffer, &CreateBuffer};
  ScopedEntryPoint<PFN_vkDestroyBuffer> m_destroyBuffer{vkDestroyBuffer, &DestroyBuffer};
  ScopedEntryPoint<PFN_vkGetBufferMemoryRequirements> m_requirements{vkGetBufferMemoryRequirements,
                                                                     &GetBufferRequirements};
  ScopedEntryPoint<PFN_vkAllocateMemory> m_allocate{vkAllocateMemory, &AllocateMemory};
  ScopedEntryPoint<PFN_vkFreeMemory> m_free{vkFreeMemory, &FreeMemory};
  ScopedEntryPoint<PFN_vkBindBufferMemory> m_bind{vkBindBufferMemory, &BindBufferMemory};
  ScopedEntryPoint<PFN_vkMapMemory> m_map{vkMapMemory, &MapMemory};
  ScopedEntryPoint<PFN_vkUnmapMemory> m_unmap{vkUnmapMemory, &UnmapMemory};
};

struct CheckFailure
{
  std::string m_message;
};

bool CaptureCheck(base::SrcPoint const &, std::string const & message)
{
  throw CheckFailure{message};
}

void ExpectCheck(auto && action, char const * method)
{
  std::string message;
  {
    ScopedEntryPoint<base::AssertFailedFn> check(base::OnAssertFailed, &CaptureCheck);
    try
    {
      action();
    }
    catch (CheckFailure const & failure)
    {
      message = failure.m_message;
    }
  }
  TEST(!message.empty(), (method));
  TEST(message.find(method) != std::string::npos, (message));
}

VkPhysicalDeviceLimits Limits()
{
  VkPhysicalDeviceLimits limits = {};
  limits.minMemoryMapAlignment = 64;
  limits.nonCoherentAtomSize = 64;
  limits.minUniformBufferOffsetAlignment = 64;
  limits.minStorageBufferOffsetAlignment = 64;
  limits.maxMemoryAllocationCount = 1024;
  return limits;
}

VkPhysicalDeviceMemoryProperties MemoryProperties()
{
  VkPhysicalDeviceMemoryProperties properties = {};
  properties.memoryTypeCount = 1;
  properties.memoryTypes[0].propertyFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
  properties.memoryHeapCount = 1;
  return properties;
}

class Context : public dp::vulkan::VulkanBaseContext
{
public:
  Context(ref_ptr<dp::vulkan::VulkanObjectManager> manager, bool maintenance)
    : VulkanBaseContext(VK_NULL_HANDLE, VK_NULL_HANDLE, {}, VK_NULL_HANDLE, 0, manager, nullptr, false, 250'000'000,
                        maintenance)
  {
    m_surface = Handle<VkSurfaceKHR>(1);
    m_surfaceFormat = {VK_FORMAT_R8G8B8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
    m_framebufferSize = {640, 480};
    m_surfaceCapabilities = g_calls.m_capabilities;
    for (uint32_t i = 0; i < dp::vulkan::kMaxInflightFrames; ++i)
    {
      m_fences[i] = Handle<VkFence>(10 + i);
      m_acquireSemaphores[i] = Handle<VkSemaphore>(20 + i);
      m_memoryCommandBuffers[i] = Handle<VkCommandBuffer>(30 + i);
      m_renderingCommandBuffers[i] = Handle<VkCommandBuffer>(40 + i);
    }
    TEST(CreateSwapchain(), ());
  }

  void MakeCurrent() override {}
  void StartRenderPass() { m_isActiveRenderPass = true; }
  VkFence FrameFence() const { return m_fences[m_inflightFrameIndex]; }
  VkSemaphore AcquireSemaphore() const { return m_acquireSemaphores[m_inflightFrameIndex]; }

  void ReplaceSwapchain(uint32_t imageCount)
  {
    DestroySwapchain();
    g_calls.m_imageCount = imageCount;
    TEST(CreateSwapchain(), ());
  }
};

struct Frame
{
  explicit Frame(bool maintenance = false) : m_context(make_ref(&m_manager), maintenance)
  {
    m_manager.RegisterThread(dp::vulkan::VulkanObjectManager::Frontend);
    m_context.Init(dp::ApiVersion::Vulkan);
  }

  VulkanCalls m_calls;
  dp::vulkan::VulkanObjectManager m_manager{VK_NULL_HANDLE, Limits(), MemoryProperties(), 0};
  Context m_context;
};

UNIT_TEST(VulkanFrame_PauseDuringFenceWaitSkipsAcquisition)
{
  Frame frame;
  g_calls.m_pauseDuringFenceWait = &frame.m_context;
  TEST(frame.m_context.BeginRendering() == FrameStatus::Suspended, ());
  TEST_EQUAL(g_calls.m_acquires, 0, ());
}

UNIT_TEST(VulkanFrame_FenceTimeoutRemainsRetryable)
{
  Frame frame;
  g_calls.m_fenceResult = VK_TIMEOUT;
  TEST(frame.m_context.BeginRendering() == FrameStatus::RetryLater, ());
  TEST(g_calls.m_fenceTimeout > 0 && g_calls.m_fenceTimeout < UINT64_MAX, ());
  TEST_EQUAL(g_calls.m_acquires, 0, ());
}

UNIT_TEST(VulkanFrame_ResizeSurvivesSuspensionAndSurfaceLoss)
{
  Frame frame;
  auto & context = frame.m_context;
  auto const fence = context.FrameFence();
  auto const semaphore = context.AcquireSemaphore();
  g_calls.m_acquireResult = VK_ERROR_OUT_OF_DATE_KHR;
  g_calls.m_capabilities.currentExtent = {};
  TEST(context.BeginRendering() == FrameStatus::Suspended, ());
  TEST_EQUAL(g_calls.m_idleWaits, 1, ());
  TEST(context.FrameFence() == fence, ());
  TEST(context.AcquireSemaphore() == semaphore, ());

  // The pending framebuffer size must survive a temporarily lost surface.
  g_calls.m_capabilitiesResult = VK_ERROR_SURFACE_LOST_KHR;
  context.SetPresentAvailable(false);
  TEST(context.BeginRendering() == FrameStatus::Suspended, ());
  context.SetPresentAvailable(true);
  context.Resize(800, 600);
  TEST(context.BeginRendering() == FrameStatus::RetryLater, ());
  g_calls.m_capabilitiesResult = VK_SUCCESS;
  g_calls.m_capabilities.currentExtent = {UINT32_MAX, UINT32_MAX};
  g_calls.m_capabilities.minImageExtent = {1, 1};
  g_calls.m_capabilities.maxImageExtent = {1024, 1024};
  g_calls.m_createResult = VK_ERROR_SURFACE_LOST_KHR;
  TEST(context.BeginRendering() == FrameStatus::RetryLater, ());
  TEST_EQUAL(g_calls.m_createSize.width, 800, ());
  TEST_EQUAL(g_calls.m_createSize.height, 600, ());
  TEST_EQUAL(g_calls.m_acquires, 1, ());
  TEST_EQUAL(g_calls.m_idleWaits, 1, ());
}

UNIT_TEST(VulkanFrame_AcquisitionTimeoutPreservesFrameAndSynchronization)
{
  Frame frame;
  auto & context = frame.m_context;
  auto const createdSemaphores = g_calls.m_createdSemaphores.size();
  unsigned completedFrames = 0;
  context.RegisterHandler(dp::vulkan::VulkanBaseContext::HandlerType::PostPresent,
                          [&completedFrames](uint32_t) { ++completedFrames; });

  for (unsigned attempt = 0; attempt < 3; ++attempt)
    TEST(context.BeginRendering() == FrameStatus::RetryLater, ());

  TEST_EQUAL(g_calls.m_acquires, 3, ());
  TEST_EQUAL(g_calls.m_acquireTimeout, 250'000'000, ());
  TEST_EQUAL(g_calls.m_idleWaits, 0, ());
  TEST_EQUAL(g_calls.m_fenceResets, 0, ());
  TEST_EQUAL(g_calls.m_commandBegins, 0, ());
  TEST_EQUAL(context.GetCurrentFrameIndex(), 0, ());
  TEST_EQUAL(context.GetCurrentInflightFrameIndex(), 0, ());
  TEST_EQUAL(completedFrames, 0, ());
  TEST_EQUAL(g_calls.m_createdSemaphores.size(), createdSemaphores, ());
  TEST(g_calls.m_destroyedSemaphores.empty(), ());
}

UNIT_TEST(VulkanFrame_SurfaceLossPreservesSynchronization)
{
  Frame frame;
  auto & context = frame.m_context;
  auto const frameFence = context.FrameFence();
  auto const acquireSemaphore = context.AcquireSemaphore();
  auto const semaphores = g_calls.m_createdSemaphores;
  g_calls.m_acquireResult = VK_ERROR_SURFACE_LOST_KHR;

  for (unsigned attempt = 0; attempt < 3; ++attempt)
    TEST(context.BeginRendering() == FrameStatus::RetryLater, ());

  TEST_EQUAL(g_calls.m_idleWaits, 0, ());
  TEST_EQUAL(g_calls.m_fenceResets, 0, ());
  TEST(context.FrameFence() == frameFence, ());
  TEST(context.AcquireSemaphore() == acquireSemaphore, ());
  TEST(g_calls.m_createdSemaphores == semaphores, ());
  TEST(g_calls.m_destroyedSemaphores.empty(), ());
}

UNIT_TEST(VulkanFrame_TimeoutThenSuboptimalAcquisitionPresentsTheImage)
{
  Frame frame;
  auto & context = frame.m_context;
  auto const frameFence = context.FrameFence();
  auto const acquireSemaphore = context.AcquireSemaphore();
  auto const presentSemaphore = g_calls.m_createdSemaphores[2];

  TEST(context.BeginRendering() == FrameStatus::RetryLater, ());
  g_calls.m_acquireResult = VK_SUBOPTIMAL_KHR;
  TEST(context.BeginRendering() == FrameStatus::Ready, ());
  TEST_EQUAL(g_calls.m_fenceResets, 1, ());
  TEST(g_calls.m_resetFence == frameFence, ());
  TEST_EQUAL(g_calls.m_commandBegins, 2, ());
  TEST_EQUAL(context.GetCurrentFrameIndex(), 1, ());

  context.StartRenderPass();
  context.EndRendering();
  context.Present();
  TEST(g_calls.m_acquireSemaphore == acquireSemaphore, ());
  TEST(g_calls.m_submitWaitSemaphore == acquireSemaphore, ());
  TEST(g_calls.m_submitSignalSemaphore == presentSemaphore, ());
  TEST(g_calls.m_presentWaitSemaphore == presentSemaphore, ());
  TEST(g_calls.m_presentFence == VK_NULL_HANDLE, ());
  TEST(g_calls.m_createdFences.empty(), ());
  TEST_EQUAL(g_calls.m_presentImage, 2, ());
  TEST_EQUAL(context.GetCurrentInflightFrameIndex(), 1, ());
}

UNIT_TEST(VulkanFrame_PresentationSemaphoresFollowImageCount)
{
  Frame frame;
  auto & context = frame.m_context;
  auto const previous = g_calls.m_createdSemaphores;
  TEST_EQUAL(previous.size(), 3, ());
  context.ReplaceSwapchain(4);
  TEST(g_calls.m_destroyedSemaphores == previous, ());
  TEST_EQUAL(g_calls.m_createdSemaphores.size(), 7, ());
}

UNIT_TEST(VulkanFrame_PresentationSurfaceLossCompletesFrameAndRemainsRetryable)
{
  Frame frame;
  auto & context = frame.m_context;
  g_calls.m_acquireResult = VK_SUCCESS;
  TEST(context.BeginRendering() == FrameStatus::Ready, ());
  context.StartRenderPass();
  context.EndRendering();
  g_calls.m_presentResult = VK_ERROR_SURFACE_LOST_KHR;
  context.Present();
  TEST_EQUAL(g_calls.m_presentImage, 2, ());
  TEST_EQUAL(context.GetCurrentInflightFrameIndex(), 1, ());

  g_calls.m_acquireResult = VK_ERROR_SURFACE_LOST_KHR;
  TEST(context.BeginRendering() == FrameStatus::RetryLater, ());
  TEST_EQUAL(g_calls.m_idleWaits, 0, ());
}

UNIT_TEST(VulkanFrame_DeviceLossReportedAtFenceWait)
{
  Frame frame;
  auto & context = frame.m_context;
  g_calls.m_fenceResult = VK_ERROR_DEVICE_LOST;
  ExpectCheck([&context] { context.BeginRendering(); }, "vkWaitForFences");
  TEST_EQUAL(g_calls.m_acquires, 0, ());
}

UNIT_TEST(VulkanFrame_DeviceLossReportedAtSubmissionAndPresentation)
{
  for (bool const submission : {true, false})
  {
    Frame frame;
    auto & context = frame.m_context;
    g_calls.m_acquireResult = VK_SUCCESS;
    TEST(context.BeginRendering() == FrameStatus::Ready, ());
    context.StartRenderPass();
    if (submission)
    {
      g_calls.m_submitResult = VK_ERROR_DEVICE_LOST;
      ExpectCheck([&context] { context.EndRendering(); }, "vkQueueSubmit");
    }
    else
    {
      context.EndRendering();
      g_calls.m_presentResult = VK_ERROR_DEVICE_LOST;
      ExpectCheck([&context] { context.Present(); }, "vkQueuePresentKHR");
    }
  }
}

UNIT_TEST(VulkanFrame_PresentationFencesReuseOnlyCompletedOperationsAndRetireResources)
{
  Frame frame(true /* maintenance */);
  auto & context = frame.m_context;
  auto draw = [&context]
  {
    g_calls.m_acquireResult = VK_SUCCESS;
    TEST(context.BeginRendering() == FrameStatus::Ready, ());
    context.StartRenderPass();
    context.EndRendering();
    context.Present();
    TEST(g_calls.m_presentFence != VK_NULL_HANDLE, ());
  };
  draw();
  auto const first = g_calls.m_presentFence;
  draw();
  TEST(g_calls.m_presentFence != first, ());
  TEST_EQUAL(g_calls.m_createdFences.size(), 2, ());
  g_calls.m_fenceStatus[first] = VK_SUCCESS;
  draw();
  TEST(g_calls.m_presentFence == first, ());
  TEST_EQUAL(g_calls.m_createdFences.size(), 2, ());

  g_calls.m_retirement.clear();
  context.ResetSurface(false /* allowPipelineDump */);
  TEST_EQUAL(g_calls.m_idleWaits, 1, ());
  auto const waited = std::find(g_calls.m_retirement.begin(), g_calls.m_retirement.end(), "fences waited");
  auto const semaphore = std::find(g_calls.m_retirement.begin(), g_calls.m_retirement.end(), "semaphore destroyed");
  auto const swapchain = std::find(g_calls.m_retirement.begin(), g_calls.m_retirement.end(), "swapchain destroyed");
  TEST(waited != g_calls.m_retirement.end(), ());
  TEST(semaphore != g_calls.m_retirement.end(), ());
  TEST(swapchain != g_calls.m_retirement.end(), ());
  TEST(waited < semaphore, ());
  TEST(waited < swapchain, ());
  TEST(g_calls.m_fenceStatus.empty(), ());
}
}  // namespace vulkan_frame_tests
