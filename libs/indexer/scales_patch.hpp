#pragma once

#include "indexer/scales.hpp"

#include <algorithm>
#include <cstdint>

namespace scales
{
// Keep extra geometry for previewing visibility changes without regenerating the map.
uint8_t constexpr kPatchScaleShift = 3;

inline uint32_t PatchMinDrawableScale(uint32_t s, bool designerMode)
{
  if (!designerMode)
    return s;
  return s < kPatchScaleShift ? 0 : s - kPatchScaleShift;
}

inline uint32_t PatchMaxDrawableScale(uint32_t s, bool designerMode)
{
  if (designerMode)
    return std::min(s + kPatchScaleShift, static_cast<uint32_t>(GetUpperStyleScale()));

  // Some features can start drawing after indexer's GetUpperScale(),
  // so extend upper bound for valid IsDrawableInRange check.
  return s == GetUpperScale() ? GetUpperStyleScale() : s;
}
}  // namespace scales
