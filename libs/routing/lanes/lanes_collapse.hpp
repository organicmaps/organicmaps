#pragma once

#include "routing/lanes/lane_info.hpp"

#include <cstddef>
#include <string>

namespace routing::turns::lanes
{
/// How many lane entries a UI renders at most; toll plazas in OSM have many more lanes.
size_t constexpr kMaxLanesToDisplay = 8;

struct CollapsedLanes
{
  LanesInfo lanes;
  /// Entries were dropped past that physical road side (lane order never mirrors with the UI
  /// direction), so the UI should hint at more lanes.
  bool trimmedLeft = false;
  bool trimmedRight = false;

  bool operator==(CollapsedLanes const & rhs) const = default;
};

/// Prepares parsed lanes for display. Lanes that fit kMaxLanesToDisplay are passed through. Otherwise:
/// 1. Runs of identical non-recommended lanes merge into one entry with similarLanesCount.
///    Recommended lanes never merge: the driver picks between them.
/// 2. While more than kMaxLanesToDisplay entries remain, non-recommended ones are dropped: from the
///    edge that has more of them outside the recommended lanes (flagged), then interior ones.
///    Recommended entries are dropped from the right only when nothing else is left.
CollapsedLanes CollapseLanes(LanesInfo lanes);

std::string DebugPrint(CollapsedLanes const & collapsedLanes);
}  // namespace routing::turns::lanes
