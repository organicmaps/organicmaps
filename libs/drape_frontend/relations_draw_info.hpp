#pragma once
#include "drape/rainbow_colors.hpp"

#include "indexer/map_style.hpp"
#include "indexer/route_relation.hpp"

#include <string_view>

class FeatureType;

namespace df
{
struct RelationsDrawSettings
{
  static std::string_view constexpr kHikingEnabledKey = "HikingEnabled";
  static std::string_view constexpr kCyclingEnabledKey = "CyclingEnabled";

  bool hiking : 1 = false;
  bool cycling : 1 = false;
  bool PT : 1 = false;
  bool dark : 1 = false;

  void Load(MapStyle style);

  bool IsEmpty() const { return !hiking && !cycling && !PT; }
  bool MatchHikingOrCycling(feature::RouteRelationBase::Type type) const;
};

class RelationsDrawInfo
{
  // color + freq
  buffer_vector<std::pair<dp::Color, int>, 4> m_colors;

  RelationsDrawSettings m_sett;

public:
  static dp::Color constexpr kEmptyColor = feature::RouteRelation::kEmptyColor;

  explicit RelationsDrawInfo(RelationsDrawSettings const & sett) : m_sett(sett) {}

  bool HasHikingOrCycling(FeatureType & ft) const;
  void Init(FeatureType & ft);

  bool HasColors() const { return !m_colors.empty(); }

  dp::RainbowColors GetColors() const
  {
    dp::RainbowColors result;
    result.reserve(m_colors.size());
    for (auto const & [color, freq] : m_colors)
      result.push_back(color);
    return result;
  }
};
}  // namespace df
