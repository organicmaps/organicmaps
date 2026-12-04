#include "search-v2/search_full.hpp"

#include "search-v2/category_set.hpp"
#include "search-v2/house_set.hpp"
#include "search-v2/poi_name_set.hpp"
#include "search-v2/postcode_set.hpp"
#include "search-v2/set_op.hpp"
#include "search-v2/utils.hpp"

#include "geometry/distance_on_sphere.hpp"

#include "base/assert.hpp"
#include "base/stl_helpers.hpp"

#include <algorithm>

namespace search::v2
{
namespace
{

class FeatureDistanceCalculator : public Search::DistanceCalculator
{
  SearchContext const & m_ctx;
  std::vector<m2::PointD> m_anchors[SearchResult::COUNT];

public:
  explicit FeatureDistanceCalculator(SearchContext const & ctx) : m_ctx(ctx) {}

  void SetViewport(m2::RectD const & viewport, m2::PointD const & pivot,
                   std::optional<m2::PointD> const & position) override
  {
    Search::DistanceCalculator::SetViewport(viewport, pivot, position);
    StartSample();
  }

  void StartSample() override
  {
    for (auto & anchors : m_anchors)
      anchors.assign(1, m_pivot);
  }

  void SetBeforeIsect(SearchSetPtr const &) override {}

  void SetAfterIsect(SearchSetPtr const & ptr) override
  {
    auto const place = CastTo<PlaceSet>(ptr);
    if (!place)
      return;

    m_anchors[Type::POI].clear();
    m_anchors[Type::STREET].clear();
    place->ForEachPoint([&](m2::PointD const & point)
    {
      m_anchors[Type::POI].push_back(point);
      m_anchors[Type::STREET].push_back(point);
    });
  }

  uint32_t GetFastDistance(Type type, idset::IdValue<uint32_t> id) const override
  {
    auto const point = m_ctx.GetCenter(type, id.Get());
    uint32_t distance = std::numeric_limits<uint32_t>::max();
    for (auto const & anchor : m_anchors[type])
      distance = std::min(distance, static_cast<uint32_t>(ms::DistanceOnEarth(point.y, point.x, anchor.y, anchor.x)));
    return distance;
  }
};

}  // namespace

SearchFull::SearchFull(SearchContextFull & ctx, WorldPlaces const * world, MapPlaces const * places)
  : Search(ctx)
  , m_streetsCtx(ctx)
  , m_ownPlaces(places ? MapPlaces() : MapPlaces(ctx))
  , m_mapPlaces(places ? places : &m_ownPlaces)
  , m_placesCtx(*m_mapPlaces, &m_placeNameMatches, world)
  , m_statesCtx(*m_mapPlaces, &m_placeNameMatches, world)
  , m_editsRevision(ctx.RefreshEdits())
{
  m_distanceCalc = std::make_unique<FeatureDistanceCalculator>(ctx);
  ctx.m_places = m_mapPlaces;
  ctx.m_placeNameMatches = &m_placeNameMatches;
  ctx.m_worldPlaces = world;
  if (world)
  {
    ctx.m_ownWorldPlaces =
        world->GetOwn(*m_mapPlaces, [&ctx](PlaceID id) { return ctx.GetPlaceRegion(id) != kInvalidRegionID; });
  }
}

template <class MakeSet>
SearchSetPtr SearchFull::GetParseSet(SearchResult::Parse const & parse, PredicateT predicate, MakeSet && makeSet)
{
  SearchSetPtr result;
  for (size_t i = 0; i < parse.size(); ++i)
  {
    if (parse[i] != predicate)
      continue;

    SearchSetPtr token = makeSet(i);
    GetOrUpdateCache(token);
    result = result ? Intersect(result, token) : token;
    if (!result)
      return nullptr;
  }
  return result;
}

FinalSet::Data SearchFull::GetParsePlaces(SearchResult::Parse const & parse, FinalSet::Data * world)
{
  auto const & ctx = static_cast<SearchContextFull const &>(m_ctx);
  auto const places =
      GetParseSet(parse, PredicateT::PLACE, [&](size_t i) { return std::make_shared<PlaceSet>(i, ctx, m_placesCtx); });
  if (!places)
    return {};
  auto const * set = CastTo<PlaceSet>(places);
  if (world)
    *world = set->GetWorld();
  return set->Get();
}

FinalSet::Data SearchFull::GetParseStreets(SearchResult::Parse const & parse)
{
  auto const streets =
      GetParseSet(parse, PredicateT::STREET, [&](size_t i) { return std::make_shared<StreetSet>(i, m_streetsCtx); });
  return streets ? CastTo<FinalSet>(streets)->Get() : FinalSet::Data();
}

StreetID SearchFull::GetNearbyStreet(SearchResult::PreResult::Match const & match, SearchResult::Parse const & parse,
                                     PoiID id)
{
  // A nearby match of a house number with a street in the parse, of a house whose address tells no street, @see
  // Intersect(StreetSet, HouseSet).
  auto const & ctx = static_cast<SearchContextFull const &>(m_ctx);
  if (match.m_hnIndex < 0 || match.m_errors.GetNearby() == 0 || !base::IsExist(parse, PredicateT::STREET) ||
      ctx.GetPoiStreet(id) != kInvalidStreetID)
    return kInvalidStreetID;

  // The matcher takes the house by the streets of its sample, which a place of the sample filters and the viewport
  // cuts. Here are all the streets of the parse, so the street may be another one near the house: it has the street
  // tokens of the parse as well.
  auto const streets = GetParseStreets(parse);
  auto const street = StreetsAround(ctx, streets, StreetsAround::kHouseRadiusM).Get(id);
  return street ? street->Get() : kInvalidStreetID;
}

void SearchFull::Init()
{
  auto & ctx = static_cast<SearchContextFull &>(m_ctx);
  auto const revision = ctx.RefreshEdits();
  if (revision != m_editsRevision)
  {
    m_editsRevision = revision;
    ClearPredicatesCache();
    m_streetsCtx.ClearCache();
    m_placeNameMatches.Clear();
    // The places of the map are read again unless the caller keeps them.
    if (m_mapPlaces == &m_ownPlaces)
      m_ownPlaces = MapPlaces(ctx);
  }
}

std::vector<SearchSetPtr> SearchFull::ProcessToken(size_t tokenIdx)
{
  std::vector<SearchSetPtr> parsed;

  auto const & ctx = dynamic_cast<SearchContextFull const &>(m_ctx);

  parsed.emplace_back(SearchSetPtr(new PoiNameSet(tokenIdx, ctx)));
  parsed.emplace_back(SearchSetPtr(new StreetSet(tokenIdx, m_streetsCtx)));
  parsed.emplace_back(SearchSetPtr(new CategorySet(tokenIdx, ctx, GetCategoryLocales())));
  parsed.emplace_back(SearchSetPtr(new PlaceSet(tokenIdx, ctx, m_placesCtx)));
  parsed.emplace_back(SearchSetPtr(new StateSet(tokenIdx, ctx, m_statesCtx)));
  if (!ctx.m_tokenizer.IsStreetOrdinal(tokenIdx))
    parsed.emplace_back(SearchSetPtr(new HouseSet(tokenIdx, ctx)));
  parsed.emplace_back(SearchSetPtr(new PostcodeSet(tokenIdx, m_streetsCtx, m_placesCtx)));
  return parsed;
}

uint8_t SearchFull::GetIntersectPriority(PredicateT predicateId) const
{
  switch (predicateId)
  {
  case PredicateT::STATE: return 0;
  case PredicateT::PLACE: return 1;
  case PredicateT::POSTCODE: return 2;
  case PredicateT::STREET: return 3;
  case PredicateT::POI: return 4;
  case PredicateT::CATEGORY: return 5;
  case PredicateT::HOUSE: return 6;

  default: ASSERT(false, ()); return 7;
  }
}

uint8_t SearchFull::GetRankPriority(PredicateT predicateId) const
{
  // Higher index means higher priority in ranking.
  // A NAME match must outrank a CATEGORY match - the aggregator cut is per result
  // type, so category interpretations ("tower" -> man_made-tower) compete with
  // name interpretations inside the POI bucket and must not push out the POI
  // literally named "Tower". Streets stay above plain name matches.
  switch (predicateId)
  {
  case PredicateT::CATEGORY: return 0;
  case PredicateT::POI: return 1;
  case PredicateT::STREET: return 2;
  case PredicateT::PLACE: return 3;
  case PredicateT::STATE: return 4;
  case PredicateT::HOUSE: return 5;
  case PredicateT::POSTCODE: return 6;

  default: ASSERT(false, ()); return 0;
  }
}

uint64_t SearchFull::GetIntersectionComplexity(PredicateT predA, uint64_t cmplA, PredicateT predB, uint64_t cmplB) const
{
  /// @todo reconsider.
  if (predA == predB)
    return (cmplA + cmplB);  // Intersection by linear time.

  // We have to read some poi along fid, we suppose cmpl increases by some factor.
  if (predA == PredicateT::STREET)
    cmplA *= 50;
  if (predB == PredicateT::STREET)
    cmplB *= 50;

  return (cmplA + cmplB) * 10;
}

SearchSetPtr SearchFull::IntersectImpl(SearchSetPtr const & a, SearchSetPtr const & b) const
{
  return v2::Intersect(a, b, m_ctx);
}

void SearchFull::FilterImpl(SearchSetPtr & ptr)
{
  if (ptr && ptr->NeedToFilter())
    ptr = CutByViewport(ptr, m_distanceCalc->m_pivot, m_ctx);
}

}  // namespace search::v2
