#pragma once

#include "drape/graphics_context.hpp"

#include <compare>

namespace dp
{
struct DepthStencilKey
{
  bool m_depthEnabled = false;
  bool m_stencilEnabled = false;
  TestFunction m_depthFunction = TestFunction::Always;
  StencilState m_stencil;

  auto operator<=>(DepthStencilKey const &) const = default;
};
}  // namespace dp
