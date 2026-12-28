#pragma once

#include "drape/graphics_context.hpp"
#include "drape/pointers.hpp"

#include "base/macros.hpp"

#include <array>
#include <cstdint>
#include <mutex>
#include <string>

namespace dp
{
class SupportManager
{
public:
  // This singleton must be available only from rendering threads.
  static SupportManager & Instance();

  // Initialization must be called only when graphics context is created.
  // Initialization happens once per application launch, so SupportManager
  // must not contain any properties which can be changed in the case of contexts
  // reinitialization.
  void Init(ref_ptr<GraphicsContext> context);

  float GetMaxLineWidth() const { return m_maxLineWidth; }
  uint32_t GetMaxTextureSize() const { return m_maxTextureSize; }
  uint32_t GetMaxTextureArrayLayers() const { return m_maxTextureArrayLayers; }

  // These functions can be used without manager initialization.
  static void ForbidVulkan();

  using Version = std::array<uint32_t, 3>;
  static bool IsVulkanForbidden();
  static bool IsVulkanForbidden(std::string const & deviceName, Version apiVersion, Version driverVersion,
                                bool isCustomROM, int sdkVersion);
  static bool IsVulkanTexturePartialUpdateBuggy(int sdkVersion, std::string const & deviceName, Version apiVersion,
                                                Version driverVersion);

private:
  struct Configuration;

  SupportManager() = default;

  float m_maxLineWidth = 1;
  uint32_t m_maxTextureSize = 1024;
  uint32_t m_maxTextureArrayLayers = 1;

  bool m_isInitialized = false;
  std::mutex m_mutex;

  DISALLOW_COPY_AND_MOVE(SupportManager);
};
}  // namespace dp
