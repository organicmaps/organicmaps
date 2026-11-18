#pragma once

#include "search-v2/search_set.hpp"

#include "geometry/point2d.hpp"

namespace search::v2
{

class PoiNameSet;
class StreetSet;

SearchSetPtr IntersectPostcodePoi(PoiNameSet const & pois, StreetSet const & streets, SearchContext const & ctx);

// a <= b in PredicateGen::GetIntersectPriority order.
SearchSetPtr Intersect(SearchSetPtr const & a, SearchSetPtr const & b, SearchContext const & ctx);
// The candidates of a set which has too many of them (SearchSet::NeedToFilter): the ones nearest to the center
// of the viewport, a [lon, lat] point. Null for a set of a kind which is not cut.
SearchSetPtr CutByViewport(SearchSetPtr const & a, m2::PointD const & center, SearchContext const & ctx);

}  // namespace search::v2
