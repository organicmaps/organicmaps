#include "drape/vulkan/vulkan_context_factory.hpp"

#include "drape/support_manager.hpp"
#include "drape/vulkan/vulkan_pipeline.hpp"
#include "drape/vulkan/vulkan_utils.hpp"

#include "base/assert.hpp"
#include "base/logging.hpp"
#include "base/macros.hpp"
#include "base/scope_guard.hpp"

#include <algorithm>
#include <vector>

namespace dp
{
namespace vulkan
{
namespace
{
uint64_t constexpr kImageAcquireTimeoutNanoseconds = 250'000'000;

// Android implemented finite vkAcquireNextImageKHR timeouts in API 30.
constexpr uint64_t AndroidImageAcquireTimeoutNanoseconds(int sdkVersion)
{
  return sdkVersion >= 30 ? kImageAcquireTimeoutNanoseconds : UINT64_MAX;
}
static_assert(AndroidImageAcquireTimeoutNanoseconds(29) == UINT64_MAX);
static_assert(AndroidImageAcquireTimeoutNanoseconds(30) == kImageAcquireTimeoutNanoseconds);

class DrawVulkanContext : public dp::vulkan::VulkanBaseContext
{
public:
  DrawVulkanContext(VkInstance vulkanInstance, VkPhysicalDevice gpu, VkPhysicalDeviceProperties const & gpuProperties,
                    VkDevice device, uint32_t renderingQueueFamilyIndex,
                    ref_ptr<dp::vulkan::VulkanObjectManager> objectManager, uint32_t appVersionCode,
                    bool hasPartialTextureUpdates, uint64_t imageAcquireTimeoutNanoseconds,
                    bool swapchainMaintenanceEnabled)
    : dp::vulkan::VulkanBaseContext(
          vulkanInstance, gpu, gpuProperties, device, renderingQueueFamilyIndex, objectManager,
          make_unique_dp<dp::vulkan::VulkanPipeline>(device, gpuProperties, appVersionCode), hasPartialTextureUpdates,
          imageAcquireTimeoutNanoseconds, swapchainMaintenanceEnabled)
  {
    VkQueue queue;
    vkGetDeviceQueue(device, renderingQueueFamilyIndex, 0, &queue);
    SetRenderingQueue(queue);
    CreateCommandPool();
  }

  void MakeCurrent() override { m_objectManager->RegisterThread(dp::vulkan::VulkanObjectManager::Frontend); }
};

class UploadVulkanContext : public dp::vulkan::VulkanBaseContext
{
public:
  UploadVulkanContext(VkInstance vulkanInstance, VkPhysicalDevice gpu, VkPhysicalDeviceProperties const & gpuProperties,
                      VkDevice device, uint32_t renderingQueueFamilyIndex,
                      ref_ptr<dp::vulkan::VulkanObjectManager> objectManager, bool hasPartialTextureUpdates)
    : dp::vulkan::VulkanBaseContext(vulkanInstance, gpu, gpuProperties, device, renderingQueueFamilyIndex,
                                    objectManager, nullptr /* pipeline */, hasPartialTextureUpdates)
  {}

  void MakeCurrent() override { m_objectManager->RegisterThread(dp::vulkan::VulkanObjectManager::Backend); }

  void Present() override {}

  void Resize(uint32_t w, uint32_t h) override {}
  void SetFramebuffer(ref_ptr<dp::BaseFramebuffer> framebuffer) override {}
  void Init(dp::ApiVersion apiVersion) override { CHECK_EQUAL(apiVersion, dp::ApiVersion::Vulkan, ()); }

  void SetClearColor(dp::Color const & color) override {}
  void Clear(uint32_t clearBits, uint32_t storeBits) override {}
  void Flush() override {}
  void SetDepthTestEnabled(bool enabled) override {}
  void SetDepthTestFunction(dp::TestFunction depthFunction) override {}
  void SetStencilTestEnabled(bool enabled) override {}
  void SetStencilFunction(dp::StencilFace face, dp::TestFunction stencilFunction) override {}
  void SetStencilActions(dp::StencilFace face, dp::StencilAction stencilFailAction, dp::StencilAction depthFailAction,
                         dp::StencilAction passAction) override
  {}
};
}  // namespace

VulkanContextFactory::VulkanContextFactory(uint32_t appVersionCode, int sdkVersion, bool isCustomROM)
{
  if (InitVulkan() == 0)
  {
    LOG_ERROR_VK("Could not initialize Vulkan library.");
    return;
  }

  VkApplicationInfo appInfo = {};
  appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
  appInfo.pNext = nullptr;
  appInfo.apiVersion = VK_MAKE_VERSION(1, 0, 0);
  appInfo.applicationVersion = appVersionCode;
  appInfo.engineVersion = appVersionCode;
  appInfo.pApplicationName = "Organic Maps";
  appInfo.pEngineName = "Drape Engine";

  bool enableDiagnostics = false;
#ifdef ENABLE_VULKAN_DIAGNOSTICS
  enableDiagnostics = true;
#endif
  m_layers = make_unique_dp<dp::vulkan::Layers>(enableDiagnostics);

  VkInstanceCreateInfo instanceCreateInfo = {};
  instanceCreateInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
  instanceCreateInfo.pNext = nullptr;
  instanceCreateInfo.pApplicationInfo = &appInfo;
  instanceCreateInfo.enabledExtensionCount = m_layers->GetInstanceExtensionsCount();
  instanceCreateInfo.ppEnabledExtensionNames = m_layers->GetInstanceExtensions();
  instanceCreateInfo.enabledLayerCount = m_layers->GetInstanceLayersCount();
  instanceCreateInfo.ppEnabledLayerNames = m_layers->GetInstanceLayers();
#if defined(OMIM_OS_MAC)
  instanceCreateInfo.flags = VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
#endif

  // Enable extra validation features.
  VkValidationFeaturesEXT validationFeatures = {};
  VkValidationFeatureEnableEXT const validationFeaturesEnabled[] = {
      VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT};
  if (m_layers->IsValidationFeaturesEnabled())
  {
    validationFeatures.sType = VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT;
    validationFeatures.pNext = nullptr;
    validationFeatures.enabledValidationFeatureCount = ARRAY_SIZE(validationFeaturesEnabled),
    validationFeatures.pEnabledValidationFeatures = validationFeaturesEnabled;

    instanceCreateInfo.pNext = &validationFeatures;
  }

  VkInstance instance;
  auto statusCode = vkCreateInstance(&instanceCreateInfo, nullptr, &instance);
  if (statusCode != VK_SUCCESS)
  {
    LOG_ERROR_VK_CALL(vkCreateInstance, statusCode);
    return;
  }
  m_vulkanInstance = instance;

  uint32_t gpuCount = 0;
  statusCode = vkEnumeratePhysicalDevices(m_vulkanInstance, &gpuCount, nullptr);
  if (statusCode != VK_SUCCESS || gpuCount == 0)
  {
    LOG_ERROR_VK_CALL(vkEnumeratePhysicalDevices, statusCode);
    return;
  }

  std::vector<VkPhysicalDevice> tmpGpus(gpuCount);
  statusCode = vkEnumeratePhysicalDevices(m_vulkanInstance, &gpuCount, tmpGpus.data());
  if (statusCode != VK_SUCCESS)
  {
    LOG_ERROR_VK_CALL(vkEnumeratePhysicalDevices, statusCode);
    return;
  }
  m_gpu = tmpGpus[0];

  VkPhysicalDeviceProperties gpuProperties;
  vkGetPhysicalDeviceProperties(m_gpu, &gpuProperties);
  dp::SupportManager::Version apiVersion{VK_VERSION_MAJOR(gpuProperties.apiVersion),
                                         VK_VERSION_MINOR(gpuProperties.apiVersion),
                                         VK_VERSION_PATCH(gpuProperties.apiVersion)};
  dp::SupportManager::Version driverVersion{VK_VERSION_MAJOR(gpuProperties.driverVersion),
                                            VK_VERSION_MINOR(gpuProperties.driverVersion),
                                            VK_VERSION_PATCH(gpuProperties.driverVersion)};
  if (dp::SupportManager::Instance().IsVulkanForbidden(gpuProperties.deviceName, apiVersion, driverVersion, isCustomROM,
                                                       sdkVersion))
  {
    LOG_ERROR_VK("GPU/Driver configuration is not supported.");
    return;
  }

  uint32_t queueFamilyCount;
  vkGetPhysicalDeviceQueueFamilyProperties(m_gpu, &queueFamilyCount, nullptr);
  if (queueFamilyCount == 0)
  {
    LOG_ERROR_VK("Any queue family wasn't found.");
    return;
  }

  std::vector<VkQueueFamilyProperties> queueFamilyProperties(queueFamilyCount);
  vkGetPhysicalDeviceQueueFamilyProperties(m_gpu, &queueFamilyCount, queueFamilyProperties.data());

  uint32_t renderingQueueFamilyIndex = 0;
  for (; renderingQueueFamilyIndex < queueFamilyCount; ++renderingQueueFamilyIndex)
    if (queueFamilyProperties[renderingQueueFamilyIndex].queueFlags & VK_QUEUE_GRAPHICS_BIT)
      break;
  if (renderingQueueFamilyIndex == queueFamilyCount)
  {
    LOG_ERROR_VK("Any queue family with VK_QUEUE_GRAPHICS_BIT wasn't found.");
    return;
  }

  if (!dp::vulkan::VulkanFormatUnpacker::Init(m_gpu))
    return;

  if (!m_layers->Initialize(m_vulkanInstance, m_gpu))
    return;

  float priorities[] = {1.0f};
  VkDeviceQueueCreateInfo queueCreateInfo = {};
  queueCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
  queueCreateInfo.pNext = nullptr;
  queueCreateInfo.flags = 0;
  queueCreateInfo.queueCount = 1;
  queueCreateInfo.queueFamilyIndex = renderingQueueFamilyIndex;
  queueCreateInfo.pQueuePriorities = priorities;

  VkPhysicalDeviceFeatures availableFeatures;
  vkGetPhysicalDeviceFeatures(m_gpu, &availableFeatures);
  // SupportManager exposes this range to line builders. Without wideLines only width 1 is legal.
  if (!availableFeatures.wideLines)
    gpuProperties.limits.lineWidthRange[0] = gpuProperties.limits.lineWidthRange[1] = 1.0f;

  VkPhysicalDeviceFeatures enabledFeatures = {};
  enabledFeatures.wideLines = availableFeatures.wideLines;
  enabledFeatures.robustBufferAccess = enableDiagnostics;

  VkDeviceCreateInfo deviceCreateInfo = {};
  deviceCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
  deviceCreateInfo.pNext = nullptr;
  deviceCreateInfo.queueCreateInfoCount = 1;
  deviceCreateInfo.pQueueCreateInfos = &queueCreateInfo;
  deviceCreateInfo.enabledLayerCount = m_layers->GetDeviceLayersCount();
  deviceCreateInfo.ppEnabledLayerNames = m_layers->GetDeviceLayers();
  deviceCreateInfo.enabledExtensionCount = m_layers->GetDeviceExtensionsCount();
  deviceCreateInfo.ppEnabledExtensionNames = m_layers->GetDeviceExtensions();
  deviceCreateInfo.pEnabledFeatures = &enabledFeatures;

  VkPhysicalDeviceSwapchainMaintenance1FeaturesKHR maintenanceFeatures = {};
  if (m_layers->IsSwapchainMaintenanceEnabled())
  {
    maintenanceFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_KHR;
    maintenanceFeatures.swapchainMaintenance1 = VK_TRUE;
    deviceCreateInfo.pNext = &maintenanceFeatures;
  }

  VkDevice device;
  statusCode = vkCreateDevice(m_gpu, &deviceCreateInfo, nullptr, &device);
  if (statusCode != VK_SUCCESS)
  {
    LOG_ERROR_VK_CALL(vkCreateDevice, statusCode);
    return;
  }
  m_device = device;

  INIT_DEBUG_NAME_VK(m_vulkanInstance, m_device);

  VkPhysicalDeviceMemoryProperties memoryProperties;
  vkGetPhysicalDeviceMemoryProperties(m_gpu, &memoryProperties);
  m_objectManager = make_unique_dp<dp::vulkan::VulkanObjectManager>(m_device, gpuProperties.limits, memoryProperties,
                                                                    renderingQueueFamilyIndex);

  bool const hasPartialTextureUpdates = !dp::SupportManager::Instance().IsVulkanTexturePartialUpdateBuggy(
      sdkVersion, gpuProperties.deviceName, apiVersion, driverVersion);
#if defined(OMIM_OS_ANDROID)
  auto const imageAcquireTimeoutNanoseconds = AndroidImageAcquireTimeoutNanoseconds(sdkVersion);
#else
  auto constexpr imageAcquireTimeoutNanoseconds = kImageAcquireTimeoutNanoseconds;
#endif

  m_drawContext =
      make_unique_dp<DrawVulkanContext>(m_vulkanInstance, m_gpu, gpuProperties, m_device, renderingQueueFamilyIndex,
                                        make_ref(m_objectManager), appVersionCode, hasPartialTextureUpdates,
                                        imageAcquireTimeoutNanoseconds, m_layers->IsSwapchainMaintenanceEnabled());
  m_uploadContext =
      make_unique_dp<UploadVulkanContext>(m_vulkanInstance, m_gpu, gpuProperties, m_device, renderingQueueFamilyIndex,
                                          make_ref(m_objectManager), hasPartialTextureUpdates);
}

VulkanContextFactory::~VulkanContextFactory()
{
  ResetSurface(false /* allowPipelineDump */);
  m_drawContext.reset();
  m_uploadContext.reset();
  m_objectManager.reset();

  if (m_device != nullptr)
    vkDestroyDevice(m_device, nullptr);

  if (m_vulkanInstance != nullptr)
  {
    m_layers->Uninitialize(m_vulkanInstance);
    vkDestroyInstance(m_vulkanInstance, nullptr);
  }
}

bool VulkanContextFactory::IsVulkanSupported() const
{
  return m_vulkanInstance != nullptr && m_gpu != nullptr && m_device != nullptr;
}

dp::GraphicsContext * VulkanContextFactory::GetDrawContext()
{
  return m_drawContext.get();
}

dp::GraphicsContext * VulkanContextFactory::GetResourcesUploadContext()
{
  return m_uploadContext.get();
}

bool VulkanContextFactory::IsDrawContextCreated() const
{
  return m_drawContext != nullptr;
}

bool VulkanContextFactory::IsUploadContextCreated() const
{
  return m_uploadContext != nullptr;
}

void VulkanContextFactory::SetPresentAvailable(bool available)
{
  if (m_drawContext)
    m_drawContext->SetPresentAvailable(available);
}

void VulkanContextFactory::ResetSurface(bool allowPipelineDump)
{
  if (!HasSurface())
    return;

  m_drawContext->ResetSurface(allowPipelineDump);
  vkDestroySurfaceKHR(m_vulkanInstance, m_surface, nullptr);
  m_surface = VK_NULL_HANDLE;
  m_surfaceSize = {};
}

bool VulkanContextFactory::InitSurface(VkSurfaceKHR surface, m2::PointU const & framebufferSize,
                                       VkPresentModeKHR presentMode)
{
  ASSERT(IsVulkanSupported() && !HasSurface() && surface != VK_NULL_HANDLE, ());
  SCOPE_GUARD(destroySurface, [&] { vkDestroySurfaceKHR(m_vulkanInstance, surface, nullptr); });

  VkBool32 supportsPresent;
  auto const queue = m_drawContext->GetRenderingQueueFamilyIndex();
  auto statusCode = vkGetPhysicalDeviceSurfaceSupportKHR(m_gpu, queue, surface, &supportsPresent);
  if (statusCode != VK_SUCCESS)
  {
    LOG_ERROR_VK_CALL(vkGetPhysicalDeviceSurfaceSupportKHR, statusCode);
    return false;
  }
  if (!supportsPresent)
  {
    LOG_ERROR_VK("Graphics queue cannot present to this surface.");
    return false;
  }

  uint32_t formatCount = 0;
  statusCode = vkGetPhysicalDeviceSurfaceFormatsKHR(m_gpu, surface, &formatCount, nullptr);
  if (statusCode != VK_SUCCESS)
  {
    LOG_ERROR_VK_CALL(vkGetPhysicalDeviceSurfaceFormatsKHR, statusCode);
    return false;
  }

  std::vector<VkSurfaceFormatKHR> formats(formatCount);
  statusCode = vkGetPhysicalDeviceSurfaceFormatsKHR(m_gpu, surface, &formatCount, formats.data());
  if (statusCode != VK_SUCCESS)
  {
    LOG_ERROR_VK_CALL(vkGetPhysicalDeviceSurfaceFormatsKHR, statusCode);
    return false;
  }

#if defined(OMIM_OS_MAC) || defined(OMIM_OS_LINUX) || defined(OMIM_OS_WINDOWS)
  auto constexpr kFormat = VK_FORMAT_B8G8R8A8_UNORM;
#else
  auto constexpr kFormat = VK_FORMAT_R8G8B8A8_UNORM;
#endif
  auto const format = std::ranges::find(formats, kFormat, &VkSurfaceFormatKHR::format);
  if (format == formats.end())
  {
    LOG_ERROR_VK("No supported surface format.");
    return false;
  }

  destroySurface.release();
  m_surface = surface;
  m_surfaceSize = m_drawContext->SetSurface(surface, *format, framebufferSize, presentMode);
  return true;
}
}  // namespace vulkan
}  // namespace dp
