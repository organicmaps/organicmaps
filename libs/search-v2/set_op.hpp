#pragma once

#include "search-v2/prediction_index.hpp"
#include "search-v2/search_set.hpp"

#include "geometry/point2d.hpp"

#include <optional>
#include <vector>

namespace search::v2
{

class PoiNameSet;
class StreetSet;
struct SearchContextFull;

/// The streets of a set around a POI whose address tells none of them, @see Intersect(StreetSet, PoiNameSet) and
/// Intersect(StreetSet, HouseSet): an approximate check by the bounds which the prediction index keeps of the streets,
/// read at the first POI, then the distance to the street. The geometry index of the map is not read.
class StreetsAround
{
public:
  /// The radius for a house: FeaturesLayerMatcher takes the nearest street of a house without one this near.
  static constexpr double kHouseRadiusM = 100.0;

  StreetsAround(SearchContextFull const & ctx, FinalSet::Data const & streets, double radiusM)
    : m_ctx(ctx)
    , m_streets(streets)
    , m_radiusM(radiusM)
  {}

  /// @return The street with the fewest errors within the radius of the POI, the first of such streets.
  std::optional<idset::IdValue<StreetID>> Get(PoiID poi);

private:
  SearchContextFull const & m_ctx;
  FinalSet::Data const & m_streets;
  double m_radiusM;
  std::vector<geom::PredictionIndex::Bounds> m_bounds;
};

SearchSetPtr IntersectPostcodePoi(PoiNameSet const & pois, StreetSet const & streets, SearchContext const & ctx);

// a <= b in PredicateGen::GetIntersectPriority order. The sets are the ones of SearchFull: a set is of the class of
// its predicate.
SearchSetPtr Intersect(SearchSetPtr const & a, SearchSetPtr const & b, SearchContextFull const & ctx);
// The candidates of a set which has too many of them (SearchSet::NeedToFilter): the ones nearest to the center
// of the viewport, a [lon, lat] point. Null for a set of a kind which is not cut.
SearchSetPtr CutByViewport(SearchSetPtr const & a, m2::PointD const & center, SearchContextFull const & ctx);

}  // namespace search::v2
