#pragma once

#include "search-v2/poi_name_set.hpp"
#include "search-v2/world_places.hpp"

#include "indexer/ftypes_matcher.hpp"

#include "geometry/distance_on_sphere.hpp"
#include "geometry/mercator.hpp"

#include "base/assert.hpp"

#include <optional>
#include <unordered_map>

namespace search::v2
{

/// The places of a class of a map for the sets of a search: the states with the countries, or the other places.
/// It holds what the sets ask of World too, when the search borrows its places.
class BasePlaceContext
{
public:
  /// @param[in] places  The places of the map, which outlive the context.
  /// @param[in] matches  Shared by the contexts of one search, may be null.
  /// @param[in] world  The places of the World map which the sets borrow, may be null.
  BasePlaceContext(MapPlaces const & places, bool states, PlaceNameMatches * matches, WorldPlaces const * world)
    : m_mapPlaces(places)
    , m_nameMatches(matches)
    , m_world(world)
    , m_states(states)
  {}

  /// Leaves the places of the class.
  template <class TCont>
  void Intersect(TCont & cont) const
  {
    GetPlaces().Filter(m_states, cont);
  }

  uint32_t GetPlacesCount() const { return GetPlaces().GetCount(m_states); }
  template <class Categories>
  bool HasCategory(PlaceID id, Categories const & categories) const
  {
    return GetPlaces().HasCategory(id, categories);
  }
  bool IsCountry(PlaceID id) const { return GetPlaces().IsCountry(id); }

  PlaceNameMatches * GetNameMatches() const { return m_nameMatches; }
  WorldPlaces const * GetWorld() const { return m_world; }
  bool IsStates() const { return m_states; }

protected:
  MapPlaces const & GetPlaces() const { return m_mapPlaces; }

  MapPlaces const & m_mapPlaces;
  PlaceNameMatches * m_nameMatches;
  WorldPlaces const * m_world;
  bool m_states;
};

class BasePlaceSet : public PoiNameSet
{
public:
  BasePlaceSet(size_t tokenIdx, SearchContext const & ctx, BasePlaceContext const & places)
    : PoiNameSet(tokenIdx, ctx)
    , m_places(places)
  {}

  void Load() override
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

  /// The places of the World map which the token names too, by their ids in the World context: the borrowed
  /// places. They qualify the features of the map and are not results of it.
  Data const & GetWorld() const { return m_worldIDs; }

  /// The places which this set and another one both name: of the map, and the borrowed ones.
  void IntersectNamed(BasePlaceSet const & other, Data & ids, Data & world) const
  {
    idset::ForEachIntersection(m_IDs, other.m_IDs, ids);
    idset::ForEachIntersection(m_worldIDs, other.m_worldIDs, world);
  }

  /// The places of the set of one of the categories, of the map and borrowed: a category word qualifies a place
  /// of a name, "Santa Fe city". Null when no place has them.
  template <class Categories>
  SearchSetPtr CopyOfCategories(Categories const & categories) const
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

  /// A copy of the set with these places of the map and these borrowed ones; MakeCopy() alone leaves the
  /// borrowed places out.
  SearchSetPtr CopyWith(Data & ids, Data & world) const
  {
    auto * copy = static_cast<BasePlaceSet *>(MakeCopy(ids));
    world.CheckNormalized();
    copy->m_worldIDs.swap(world);
    return SearchSetPtr(copy);
  }

  uint64_t EstimateComplexity() override
  {
    Load();
    return m_IDs.size() + m_worldIDs.size();
  }

  bool NeedToProcess() const override { return !m_IDs.empty() || !m_worldIDs.empty(); }

  bool HasOwnCandidates() override
  {
    Load();
    return !m_IDs.empty();
  }

  Type GetResultType() const override { return Type::PLACE; }

  /// The area of a place of the set, for the features which the place qualifies.
  struct Area
  {
    /// @param[in] point  [lon, lat].
    bool Holds(m2::PointD const & point) const
    {
      return m_rect.IsPointInside(point) && (!m_place || m_set->IsInside(*m_place, point));
    }

    m2::RectD m_rect;
    idset::Errors m_errors;
    // A place of the map, whose links tell its features too. A borrowed place has no id here.
    std::optional<PlaceID> m_place;
    BasePlaceSet const * m_set = nullptr;
    // The area tells a place nearby only: the circle of the population of a borrowed place which the map has itself
    // with its boundary. The boundary holds the features of the place, the circle the ones around it: the town
    // Valentín Alsina is not a half of Buenos Aires. Such a feature is not named by the place either, @see
    // WorldPlaces::ForEachHolding.
    bool m_nearby = false;
  };

  enum class Areas
  {
    // Of the places of the map and of the borrowed ones.
    All,
    // Of the borrowed places only: the map has no links to them.
    Borrowed
  };

  /// Calls fn(Area) for the places of the set. A place of the map is the rect of its boundary, else the circle of
  /// its population; a state of World, which has no boundary, is the rect of its regions. A borrowed city or town
  /// is the circle of its population: World has the nodes of its places only. The circle of a place which the map
  /// has itself with its boundary tells a place nearby, @see Area::m_nearby. A borrowed state has no area here,
  /// @see GetCoveringErrors.
  template <class FnT>
  void ForEachArea(FnT && fn, Areas areas = Areas::All) const
  {
    auto const & ctx = GetContext();
    if (areas == Areas::All)
    {
      for (auto const id : m_IDs)
      {
        m2::RectD rect;
        if (auto const region = ctx.GetPlaceRegion(id.Get()); region != kInvalidRegionID)
        {
          // Get honest rect from admin bounds.
          rect = ctx.m_adminBounds.GetRegion(region).CalculateRect();
        }
        else if (m_places.IsStates() && ctx.m_stateAreas)
        {
          // The rect of its regions: IsInside() tells the points of the state.
          rect = ctx.m_stateAreas->GetRect(id.Get());
        }
        else
        {
          double const r = GetRadius(id.Get());
          auto const pt = ctx.GetCenter(Type::PLACE, id.Get());
          rect = mercator::MetersToLatLon(pt.x, pt.y, r, r);
        }
        fn(Area{rect, id.GetErrorKinds(), id.Get(), this});
      }
    }

    if (auto const * world = m_places.GetWorld(); world && !m_places.IsStates())
    {
      auto const & own = ctx.m_ownWorldPlaces;
      for (auto const id : m_worldIDs)
      {
        fn(Area{world->GetPopulationRect(id.Get()),
                id.GetErrorKinds(),
                {},
                this,
                std::binary_search(own.begin(), own.end(), id.Get())});
      }
    }
  }

  /// @return The errors of the borrowed state or country which holds the whole map, if there is one: it qualifies
  /// every feature of the map.
  std::optional<idset::Errors> GetCoveringErrors() const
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

  template <class FnT>
  void ForEachPoint(FnT && fn) const
  {
    for (auto const id : m_IDs)
      fn(m_ctx.GetCenter(Type::PLACE, id.Get()));
    if (auto const * world = m_places.GetWorld(); world && !m_places.IsStates())
      for (auto const id : m_worldIDs)
        fn(world->GetCenter(id.Get()));
  }

protected:
  virtual double GetRadius(PlaceID id) const = 0;

  index::NamesSearchIndex const & GetIndex() const override { return GetContext().m_placeNameIndex; }

  BasePlaceContext const & m_places;
  Data m_worldIDs;

private:
  /// @return false if a point inside the rect of a place of the map is known to be out of the place: a state holds a
  /// point by its boundary or by the regions of its maps, exactly.
  bool IsInside(PlaceID id, m2::PointD const & point) const
  {
    if (!m_places.IsStates())
      return true;
    auto const & ctx = GetContext();
    if (auto const region = ctx.GetPlaceRegion(id); region != kInvalidRegionID)
      return ctx.m_adminBounds.GetRegion(region).Contains(point);
    return !ctx.m_stateAreas || ctx.m_stateAreas->Holds(id, point);
  }
};

class PlacesContext : public BasePlaceContext
{
public:
  explicit PlacesContext(MapPlaces const & places, PlaceNameMatches * matches = nullptr,
                         WorldPlaces const * world = nullptr)
    : BasePlaceContext(places, false /* states */, matches, world)
  {}
};

class PlaceSet : public BasePlaceSet
{
public:
  // The viewport filter cuts an oversized set to this count by (errors, rank,
  // viewport distance) BEFORE the set filters streets/POIs via place chains. Keep it
  // wide enough for short city prefixes: while typing "Ά..." the target suburb must
  // survive the cut among ALL "α*" places, otherwise the typed house vanishes until
  // the city name is nearly complete.
  static constexpr size_t kSuitableCount = 25;

  PlaceSet(size_t tokenIdx, SearchContext const & ctx, PlacesContext const & places)
    : BasePlaceSet(tokenIdx, ctx, places)
  {
    m_predicateId = PredicateT::PLACE;
  }

  PlaceSet * MakeCopy(Data & placeIDs) const override
  {
    PlaceSet * copy = new PlaceSet(m_tokenIdx, m_ctx, static_cast<PlacesContext const &>(m_places));

    placeIDs.CheckNormalized();
    copy->m_IDs.swap(placeIDs);
    copy->m_loaded = true;

    return copy;
  }

  bool NeedToFilter() const override
  {
    ASSERT(m_loaded, ());

    // The own and the borrowed places are cut apart, @see CutByViewport.
    return std::max(m_IDs.size(), m_worldIDs.size()) > kSuitableCount;
  }

  bool NeedToProcess() const override
  {
    return ShouldProcessCandidates(m_IDs.size(), kSuitableCount, m_places.GetPlacesCount()) ||
           (!m_worldIDs.empty() && m_worldIDs.size() <= kSuitableCount);
  }

  /// A copy with an oversized candidate set cut to kSuitableCount by (errors, rank, distance
  /// to \a center): the target place must survive while the user types a short
  /// city prefix, so errors and rank beat pure viewport proximity.
  SearchSetPtr CutByViewport(m2::PointD const & center) const
  {
    auto const & ctx = GetContext();
    Data ids = m_IDs;
    CutByViewport(center, ids, [&ctx](PlaceID id) { return ctx.GetCenter(Type::PLACE, id); },
                  [&ctx](PlaceID id) { return ctx.GetRank(Type::PLACE, id); });
    Data world = m_worldIDs;
    if (auto const * places = m_places.GetWorld())
    {
      CutByViewport(center, world, [places](PlaceID id) { return places->GetCenter(id); },
                    [places](PlaceID id) { return places->GetRank(id); });
    }
    return CopyWith(ids, world);
  }

  SearchSetPtr Refine(m2::PointD const & pivot) override { return CutByViewport(pivot); }

  uint64_t GetPopulation(PlaceID id) const { return GetContext().GetPopulation(id); }

  static double GetRadiusByPopulation(uint64_t population) { return ftypes::GetRadiusByPopulation(population); }

protected:
  double GetRadius(PlaceID id) const override { return GetRadiusByPopulation(GetPopulation(id)); }

private:
  /// The places of the map tell their centers and ranks by the context, the borrowed ones by the World places.
  template <class CenterFnT, class RankFnT>
  static void CutByViewport(m2::PointD const & center, Data & ids, CenterFnT && getCenter, RankFnT && getRank)
  {
    if (ids.size() <= kSuitableCount)
      return;

    // Read each feature once before sorting by rank and proximity.
    std::unordered_map<PlaceID, std::pair<uint32_t, double>> scores;
    scores.reserve(ids.size());
    for (auto const id : ids)
    {
      m2::PointD const point = getCenter(id.Get());
      scores.emplace(id.Get(), std::make_pair(static_cast<uint32_t>(getRank(id.Get())),
                                              ms::DistanceOnEarth(center.y, center.x, point.y, point.x)));
    }

    ids.CutTail(kSuitableCount, [&](auto const v1, auto const v2)
    {
      // check errors first
      uint8_t const err1 = v1.GetErrors();
      uint8_t const err2 = v2.GetErrors();
      if (err1 != err2)
        return (err1 < err2);

      auto const & score1 = scores.at(v1.Get());
      auto const & score2 = scores.at(v2.Get());
      if (score1.first != score2.first)
        return score1.first > score2.first;
      if (score1.second != score2.second)
        return score1.second < score2.second;
      return v1.Get() < v2.Get();
    });

    ids.Normalize();
  }
};

}  // namespace search::v2
