#include "relations_draw_info.hpp"

#include "indexer/feature.hpp"

#include "platform/settings.hpp"

#include <algorithm>

namespace df
{
void RelationsDrawSettings::Load(MapStyle style)
{
  hiking = settings::IsEnabled(kHikingEnabledKey);
  cycling = settings::IsEnabled(kCyclingEnabledKey);
  dark = MapStyleIsDark(style);
}

bool RelationsDrawSettings::MatchHikingOrCycling(feature::RouteRelationBase::Type type) const
{
  using RR = feature::RouteRelationBase;
  return ((hiking && (type == RR::Type::Foot || type == RR::Type::Hiking)) ||
          (cycling && (type == RR::Type::Bicycle || type == RR::Type::MTB)));
}

dp::Color constexpr kDefaultRouteColor = dp::Color::Purple();

bool RelationsDrawInfo::HasHikingOrCycling(FeatureType & ft) const
{
  for (uint32_t relID : ft.GetRelations())
    if (m_sett.MatchHikingOrCycling(ft.ReadRelation(relID).GetType()))
      return true;
  return false;
}

void RelationsDrawInfo::Init(FeatureType & ft)
{
  if (m_sett.IsEmpty())
    return;

  for (uint32_t relID : ft.GetRelations())
  {
    auto rel = ft.ReadRelation(relID);
    if (!m_sett.MatchHikingOrCycling(rel.GetType()))
      continue;

    auto color = rel.GetColor();
    if (color == kEmptyColor)
      color = kDefaultRouteColor;

    auto const it = std::ranges::find(m_colors, color, &std::pair<dp::Color, int>::first);
    if (it == m_colors.end())
      m_colors.emplace_back(color, 1);
    else
      ++it->second;
  }

  if (m_colors.empty())
    return;

  // Keep relation colors readable in the tile's captured theme.
  bool const isLightTheme = !m_sett.dark;
  for (auto & [c, _] : m_colors)
  {
    dp::HSL hsl = dp::Color2HSL(c);
    if (hsl.AdjustLightness(isLightTheme))
      c = dp::HSL2Color(hsl);
  }

  // Most used color first.
  // Use stable sort to keep equal Relations order (less relID).
  /// @todo For the nice order (consistent with the neighbor Ways) they should be sorted somehow by geom criteria
  /// (say from North/West to South/East), independently from the actual Way's direction.
  std::stable_sort(m_colors.begin(), m_colors.end(),
                   [](auto const & r1, auto const & r2) { return r1.second > r2.second; });
}

}  // namespace df
