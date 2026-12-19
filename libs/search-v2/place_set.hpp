#pragma once

#include "search-v2/poi_name_set.hpp"
#include "search-v2/world_places.hpp"

#include "indexer/ftypes_matcher.hpp"

#include "geometry/mercator.hpp"

#include "base/buffer_vector.hpp"

#include <algorithm>
#include <optional>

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

  void Load() override;

  /// The places of the World map which the token names too, by their ids in the World context: the borrowed
  /// places. They qualify the features of the map and are not results of it.
  Data const & GetWorld() const { return m_worldIDs; }

  /// The places which this set and another one both name: of the map, and the borrowed ones.
  void IntersectNamed(BasePlaceSet const & other, Data & ids, Data & world) const;

  /// The places of the set of one of the categories, of the map and borrowed: a category word qualifies a place
  /// of a name, "Santa Fe city". Null when no place has them.
  SearchSetPtr CopyOfCategories(buffer_vector<uint32_t, 16> const & categories) const;

  /// A copy of the set with these places of the map and these borrowed ones; MakeCopy() alone leaves the
  /// borrowed places out.
  SearchSetPtr CopyWith(Data & ids, Data & world) const;

  uint64_t EstimateComplexity() override;
  bool NeedToProcess() const override { return !m_IDs.empty() || !m_worldIDs.empty(); }

  bool HasOwnCandidates() override;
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
  std::optional<idset::Errors> GetCoveringErrors() const;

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

  index::NamesSearchIndex const & GetIndex() const override { return GetContext().m_nameIndexes[Type::PLACE]; }

  BasePlaceContext const & m_places;
  Data m_worldIDs;

private:
  /// @return false if a point inside the rect of a place of the map is known to be out of the place: a state holds a
  /// point by its boundary or by the regions of its maps, exactly.
  bool IsInside(PlaceID id, m2::PointD const & point) const;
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

  PlaceSet * MakeCopy(Data & placeIDs) const override;
  bool NeedToFilter() const override;
  bool NeedToProcess() const override;

  /// A copy with an oversized candidate set cut to kSuitableCount by (errors, rank, distance
  /// to \a center): the target place must survive while the user types a short
  /// city prefix, so errors and rank beat pure viewport proximity.
  SearchSetPtr CutByViewport(m2::PointD const & center) const;

  SearchSetPtr Refine(m2::PointD const & pivot) override { return CutByViewport(pivot); }

  uint64_t GetPopulation(PlaceID id) const { return GetContext().GetPopulation(id); }

  static double GetRadiusByPopulation(uint64_t population) { return ftypes::GetRadiusByPopulation(population); }

protected:
  double GetRadius(PlaceID id) const override { return GetRadiusByPopulation(GetPopulation(id)); }
};

}  // namespace search::v2
