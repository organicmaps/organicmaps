#pragma once

#include <string>
#include <utility>
#include <vector>

namespace osm
{
using AllCuisines = std::vector<std::pair<std::string, std::string>>;

/// OSM keys and localized labels in the current UI locale’s display order.
AllCuisines GetCuisines();
}  // namespace osm
