#pragma once

#include "coding/string_utf8_multilang.hpp"

#include <cstdint>
#include <string_view>

namespace feature
{
class RegionData;
}

namespace search::v2::util
{
// Resolve a language tag against the shared language table: an OSM language variant ("zh-Hans") or a locale of a
// device with its region ("en-US", "zh-Hans-CN").
int8_t GetLangCode(std::string_view subtag);

// Explicit requested languages, then OM's region-aware default/similar/international fallback.
// Empty priority prefers the default name. Alternative and old names are only used when requested.
std::string_view GetBestName(StringUtf8Multilang const & names, feature::RegionData const & regionData,
                             LangsBufferT const & priority);
}  // namespace search::v2::util
