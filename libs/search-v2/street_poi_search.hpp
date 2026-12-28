#pragma once

#include "search-v2/name_search_index.hpp"
#include "search-v2/search_context.hpp"

#include "geometry/mercator.hpp"

#include "base/string_utils.hpp"

#include <vector>

class FeatureType;

namespace search::v2
{

class StreetPoiSearch
{
public:
  StreetPoiSearch(SearchContext const & context, index::NamesSearchIndex const & wayStreetSearch)
    : m_context(context)
    , m_wayStreetSearch(wayStreetSearch)
  {}

  // Calls fn once for every POI within lookupRadius of any of the streets: one spatial lookup
  // serves all the streets.
  template <typename TStreets, typename TFunctor>
  void ForEachPoi(TStreets const & streets, double lookupRadius, TFunctor && fn) const
  {
    std::vector<m2::RectD> rects;
    SearchContext::StreetPointsT points;
    for (StreetID const fid : streets)
    {
      m_context.GetStreetGeometry(fid, points);
      AddRects(points, lookupRadius, rects);
    }
    m_context.ForEachInRects(Type::POI, rects, std::forward<TFunctor>(fn));
  }

  template <typename TContainer>
  void FillFidsContainer(strings::UniString const & street, bool isToken, TContainer & cont) const
  {
    m_wayStreetSearch.CorrectionsSearch(street, isToken, true, m_context.GetDFACache(),
                                        [&cont](auto const & ids, uint8_t errors)
    { cont.AddRangeWithErrors(ids, errors); });
  }

  /// The rects of ForEachPoi around a street feature, [lon, lat]: the generator tells by them which POIs which state
  /// the street the lookup misses.
  static std::vector<m2::RectD> GetRects(FeatureType & street, double lookupRadius);

private:
  /// The rects around the segments of a street, around its point for a square mapped as a node, [lon, lat], @see
  /// SearchContext::GetStreetGeometry.
  static void AddRects(SearchContext::StreetPointsT const & points, double lookupRadius, std::vector<m2::RectD> & rects)
  {
    if (points.empty())
      return;
    auto const around = [lookupRadius](m2::PointD const & point)
    { return mercator::MetersToLatLon(point.x, point.y, lookupRadius, lookupRadius); };
    auto prev = around(points[0]);
    if (points.size() == 1)
      rects.push_back(prev);
    for (size_t i = 1; i < points.size(); ++i)
    {
      auto const next = around(points[i]);
      rects.push_back(prev);
      rects.back().Add(next);
      prev = next;
    }
  }

  SearchContext const & m_context;
  index::NamesSearchIndex const & m_wayStreetSearch;
};

}  // namespace search::v2
