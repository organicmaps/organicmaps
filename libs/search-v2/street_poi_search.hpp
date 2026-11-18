#pragma once

#include "search-v2/name_search_index.hpp"
#include "search-v2/search_context.hpp"

#include "geometry/mercator.hpp"

#include "base/string_utils.hpp"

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
    for (StreetID const fid : streets)
      AddRects(fid, lookupRadius, rects);
    m_context.ForEachInRects(Type::POI, rects, std::forward<TFunctor>(fn));
  }

  template <typename TContainer>
  void FillFidsContainer(strings::UniString const & street, bool isToken, TContainer & cont) const
  {
    m_wayStreetSearch.CorrectionsSearch(street, isToken, true, m_context.GetDFACache(),
                                        [&cont](auto const & ids, uint8_t errors)
    { cont.AddRangeWithErrors(ids, errors); });
  }

private:
  // The rects around the segments of the street.
  void AddRects(StreetID fid, double lookupRadius, std::vector<m2::RectD> & rects) const
  {
    auto const geometry = m_context.GetStreetGeometry(fid);
    // Native squares can be areas or points, rather than line features.
    if (geometry.size() < 2)
    {
      auto const bounds = m_context.GetStreetBounds(fid);
      if (bounds.IsValid())
      {
        auto rect = mercator::MetersToLatLon(bounds.minX(), bounds.minY(), lookupRadius, lookupRadius);
        rect.Add(mercator::MetersToLatLon(bounds.maxX(), bounds.maxY(), lookupRadius, lookupRadius));
        rects.push_back(rect);
      }
    }
    for (size_t i = 1; i < geometry.size(); ++i)
    {
      auto rect = mercator::MetersToLatLon(geometry[i - 1].x, geometry[i - 1].y, lookupRadius, lookupRadius);
      rect.Add(mercator::MetersToLatLon(geometry[i].x, geometry[i].y, lookupRadius, lookupRadius));
      rects.push_back(rect);
    }
  }

  SearchContext const & m_context;
  index::NamesSearchIndex const & m_wayStreetSearch;
};

}  // namespace search::v2
