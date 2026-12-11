#pragma once

#include "drape/overlay_handle.hpp"
#include "geometry/screenbase.hpp"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace df
{
// Value objects only: overlay handles and renderer-owned state never leave the render thread.
struct AccessibilityOverlay
{
  dp::OverlayID m_id;
  m2::RectD m_bounds;
  m2::PointD m_position;
  bool m_isArea = false;
  bool m_isLine = false;
  bool m_isBuilding = false;
};

struct AccessibilitySnapshot
{
  ScreenBase m_screen;
  m2::RectD m_viewport;
  std::vector<AccessibilityOverlay> m_overlays;
  std::string m_ruler;
  std::optional<m2::PointD> m_myPosition;
};

using AccessibilityCallback = std::function<void(AccessibilitySnapshot &&)>;
}  // namespace df
