#include "search-v2/place_set.hpp"

#include "geometry/distance_on_sphere.hpp"

#include "base/assert.hpp"

#include <tuple>
#include <utility>
#include <vector>

namespace search::v2
{
namespace
{
/// Cuts the ids to PlaceSet::kSuitableCount by (errors, rank, distance to the center). The places of the map tell
/// their centers and ranks by the context, the borrowed ones by the World places.
template <class CenterFnT, class RankFnT>
void CutToSuitable(m2::PointD const & center, PlaceSet::Data & ids, CenterFnT && getCenter, RankFnT && getRank)
{
  size_t constexpr kSuitableCount = PlaceSet::kSuitableCount;
  if (ids.size() <= kSuitableCount)
    return;

  // Read each feature once: the errors first, then a bigger rank, the proximity and the id.
  using Score = std::tuple<uint8_t, int64_t, double, PlaceID>;
  std::vector<std::pair<Score, PlaceSet::Data::value_type>> scored;
  scored.reserve(ids.size());
  for (auto const id : ids)
  {
    m2::PointD const point = getCenter(id.Get());
    scored.push_back({{id.GetErrors(), -static_cast<int64_t>(getRank(id.Get())),
                       ms::DistanceOnEarth(center.y, center.x, point.y, point.x), id.Get()},
                      id});
  }
  // The kept ones are sorted by their ids below: only the cut is needed.
  std::nth_element(scored.begin(), scored.begin() + kSuitableCount, scored.end(),
                   [](auto const & l, auto const & r) { return l.first < r.first; });

  PlaceSet::Data cut;
  for (size_t i = 0; i < kSuitableCount; ++i)
    cut(scored[i].second);
  cut.Normalize();
  ids.swap(cut);
}
}  // namespace

void BasePlaceSet::Load()
{
  if (m_loaded)
    return;

  auto * matches = m_places.GetNameMatches();
  if (auto const * ids = matches ? matches->Find(GetToken(), IsToken()) : nullptr)
  {
    m_IDs = *ids;
    m_loaded = true;
  }
  else
  {
    PoiNameSet::Load();
    if (matches)
      matches->Set(GetToken(), IsToken(), m_IDs);
  }
  ASSERT(m_loaded, ());

  m_places.Intersect(m_IDs);

  if (auto const * world = m_places.GetWorld())
    world->Load(GetToken(), IsToken(), m_places.IsStates(), m_worldIDs);
}

void BasePlaceSet::IntersectNamed(BasePlaceSet const & other, Data & ids, Data & world) const
{
  idset::ForEachIntersection(m_IDs, other.m_IDs, ids);
  idset::ForEachIntersection(m_worldIDs, other.m_worldIDs, world);
}

SearchSetPtr BasePlaceSet::CopyOfCategories(buffer_vector<uint32_t, 16> const & categories) const
{
  Data ids, world;
  for (auto const id : m_IDs)
    if (m_places.HasCategory(id.Get(), categories))
      ids(id);
  if (auto const * places = m_places.GetWorld())
    for (auto const id : m_worldIDs)
      if (places->HasCategory(id.Get(), categories))
        world(id);
  if (ids.empty() && world.empty())
    return nullptr;
  return CopyWith(ids, world);
}

SearchSetPtr BasePlaceSet::CopyWith(Data & ids, Data & world) const
{
  auto * copy = static_cast<BasePlaceSet *>(MakeCopy(ids));
  world.CheckNormalized();
  copy->m_worldIDs.swap(world);
  return SearchSetPtr(copy);
}

uint64_t BasePlaceSet::EstimateComplexity()
{
  Load();
  return m_IDs.size() + m_worldIDs.size();
}

bool BasePlaceSet::HasOwnCandidates()
{
  Load();
  return !m_IDs.empty();
}

std::optional<idset::Errors> BasePlaceSet::GetCoveringErrors() const
{
  std::optional<idset::Errors> errors;
  auto const * world = m_places.GetWorld();
  if (world && m_places.IsStates())
  {
    auto const & map = GetContext().GetMwmId();
    for (auto const id : m_worldIDs)
      if ((!errors || id.GetErrorKinds() < *errors) && world->Covers(id.Get(), map))
        errors = id.GetErrorKinds();
  }
  return errors;
}

bool BasePlaceSet::IsInside(PlaceID id, m2::PointD const & point) const
{
  if (!m_places.IsStates())
    return true;
  auto const & ctx = GetContext();
  if (auto const region = ctx.GetPlaceRegion(id); region != kInvalidRegionID)
    return ctx.m_adminBounds.GetRegion(region).Contains(point);
  return !ctx.m_stateAreas || ctx.m_stateAreas->Holds(id, point);
}

PlaceSet * PlaceSet::MakeCopy(Data & placeIDs) const
{
  PlaceSet * copy = new PlaceSet(m_tokenIdx, m_ctx, static_cast<PlacesContext const &>(m_places));

  placeIDs.CheckNormalized();
  copy->m_IDs.swap(placeIDs);
  copy->m_loaded = true;

  return copy;
}

bool PlaceSet::NeedToFilter() const
{
  ASSERT(m_loaded, ());

  // The own and the borrowed places are cut apart, @see CutByViewport.
  return std::max(m_IDs.size(), m_worldIDs.size()) > kSuitableCount;
}

bool PlaceSet::NeedToProcess() const
{
  return ShouldProcessCandidates(m_IDs.size(), kSuitableCount, m_places.GetPlacesCount()) ||
         (!m_worldIDs.empty() && m_worldIDs.size() <= kSuitableCount);
}

SearchSetPtr PlaceSet::CutByViewport(m2::PointD const & center) const
{
  auto const & ctx = GetContext();
  Data ids = m_IDs;
  CutToSuitable(center, ids, [&ctx](PlaceID id) { return ctx.GetCenter(Type::PLACE, id); },
                [&ctx](PlaceID id) { return ctx.GetRank(Type::PLACE, id); });
  Data world = m_worldIDs;
  if (auto const * places = m_places.GetWorld())
  {
    CutToSuitable(center, world, [places](PlaceID id) { return places->GetCenter(id); },
                  [places](PlaceID id) { return places->GetRank(id); });
  }
  return CopyWith(ids, world);
}
}  // namespace search::v2
