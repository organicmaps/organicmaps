#pragma once

#include "search-v2/poi_name_set.hpp"

#include "indexer/categories_holder.hpp"
#include "indexer/classificator.hpp"
#include "indexer/ftypes_matcher.hpp"

#include "geometry/distance_on_sphere.hpp"
#include "geometry/mercator.hpp"
#include "geometry/point2d.hpp"

#include "base/assert.hpp"
#include "base/buffer_vector.hpp"
#include "base/stl_helpers.hpp"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <limits>
#include <utility>
#include <vector>

namespace search::v2
{

/// The places of a map by their class: the states with the countries, and the other places. They do not depend
/// on a query, and a caller which makes a context of the map for every query keeps them between the contexts.
struct MapPlaces
{
  enum class Kind : uint8_t
  {
    // Not a place of a search: a deleted one.
    None,
    Place,
    State,
    Country
  };

  static uint16_t constexpr kNoCategory = std::numeric_limits<uint16_t>::max();

  /// What the searches of a map and of the other maps ask of a place, @see WorldPlaces.
  struct Place
  {
    // [lon, lat]: a float is within 2 m of the place.
    m2::PointF m_center;
    uint32_t m_population = 0;
    uint8_t m_rank = 0;
    Kind m_kind = Kind::None;
    // The index of the category type of a named place, @see CategoryContext::GetSearchTypes: a category word qualifies
    // a place of a name, "Santa Fe city". A place has one category, the one of its place type.
    uint16_t m_category = kNoCategory;
  };
  static_assert(sizeof(Place) == 16);

  MapPlaces() = default;
  /// Reads every place of the map.
  explicit MapPlaces(SearchContextFull const & ctx) : m_places(ctx.GetFeatureCount(Type::PLACE))
  {
    auto const & isCountry = ftypes::IsCountryChecker::Instance();
    auto const & isState = ftypes::IsStateChecker::Instance();
    auto const & isPlace = ftypes::IsPlaceChecker::Instance();
    auto const & categories = GetDefaultCategories();
    auto const & cl = classif();
    ctx.ForEachFeatureId(Type::PLACE, [&](uint32_t id)
    {
      auto & place = m_places[id];
      place.m_kind = Kind::Place;
      // A place without a name has no category, like in the v1 index: TypesSkipper::SkipEmptyNameTypes.
      bool const named = ctx.HasName(Type::PLACE, id);
      for (uint32_t const type : ctx.GetFeatureTypes(Type::PLACE, id))
      {
        if (isCountry(type))
          place.m_kind = Kind::Country;
        else if (isState(type))
          place.m_kind = Kind::State;
        // The category of place=* goes before the one of a suburb by landuse=residential.
        auto const category = categories.GetCategoryType(type);
        if (named && category != Classificator::INVALID_TYPE && (place.m_category == kNoCategory || isPlace(type)))
          place.m_category = static_cast<uint16_t>(cl.GetIndexForType(category));
      }
      ++m_counts[IsState(id)];

      auto const center = ctx.GetCenter(Type::PLACE, id);
      place.m_center = m2::PointF(static_cast<float>(center.x), static_cast<float>(center.y));
      // The radius of a population and a rank have their limits far below.
      place.m_population =
          static_cast<uint32_t>(std::min<uint64_t>(ctx.GetPopulation(id), std::numeric_limits<uint32_t>::max()));
      place.m_rank =
          static_cast<uint8_t>(std::min<uint32_t>(ctx.GetRank(Type::PLACE, id), std::numeric_limits<uint8_t>::max()));
    });
  }

  Place const & Get(PlaceID id) const
  {
    ASSERT_LESS(id, m_places.size(), ());
    return m_places[id];
  }

  /// The class of the states and the countries.
  bool IsState(PlaceID id) const { return Get(id).m_kind == Kind::State || Get(id).m_kind == Kind::Country; }
  bool IsCountry(PlaceID id) const { return Get(id).m_kind == Kind::Country; }
  uint32_t GetCount(bool states) const { return m_counts[states]; }

  /// @param[in] categories  The indexes of the category types, @see CategoryContext::GetSearchTypes.
  template <class Categories>
  bool HasCategory(PlaceID id, Categories const & categories) const
  {
    return base::IsExist(categories, Get(id).m_category);
  }

  /// Leaves the places of a class among the ids.
  template <class TCont>
  void Filter(bool states, TCont & ids) const
  {
    TCont res;
    for (auto const id : ids)
      if (Get(id.Get()).m_kind != Kind::None && IsState(id.Get()) == states)
        res(id);
    res.CheckNormalized();
    ids.swap(res);
  }

  // By the id of a place: 16 bytes of a place, 2 MB of the 136 thousand places of World.
  std::vector<Place> m_places;
  // The places which are not states, and the states with the countries.
  uint32_t m_counts[2] = {0, 0};
};

/// The states and the countries of a map without their boundaries, the World map: the caller tells their areas,
/// like the regions of their affiliations. It is asked by the searches of the maps in parallel.
class StateAreas
{
public:
  virtual ~StateAreas() = default;

  /// The [lon, lat] rect around the points of a state.
  virtual m2::RectD GetRect(PlaceID state) const = 0;
  /// @param[in] point  [lon, lat].
  virtual bool Holds(PlaceID state, m2::PointD const & point) const = 0;
  /// Tells if the state holds the whole map.
  virtual bool Covers(PlaceID state, MwmSet::MwmId const & map) const = 0;
};

/// The features that the place names of a map have for the tokens of a query. The place and the state sets of a
/// token search the same names, and so do the other maps which borrow the places of World: the first search keeps
/// its matches for the others.
class PlaceNameMatches
{
public:
  using Data = FinalSet::Data;

  Data const * Find(strings::UniString const & token, bool isToken) const
  {
    for (auto const & match : m_matches)
      if (match.m_isToken == isToken && match.m_token == token)
        return &match.m_ids;
    return nullptr;
  }

  Data const & Set(strings::UniString const & token, bool isToken, Data const & ids)
  {
    ASSERT(!Find(token, isToken), (token));
    m_matches.push_back({token, ids, isToken});
    return m_matches.back().m_ids;
  }

private:
  struct Match
  {
    strings::UniString m_token;
    Data m_ids;
    bool m_isToken;
  };
  // A query has a few tokens; a deque keeps the found matches in place.
  std::deque<Match> m_matches;
};

/// The places of the World map which the search of another map borrows: a query names the country,
/// the state or a city which that map does not have. They stay places of the World context;
/// a set of the other map keeps their ids apart from its own, @see BasePlaceSet.
///
/// The maps of a query are searched in parallel and borrow from one World, so nothing here changes after the
/// search of World, which this object is made after: its name matches have every token of the query, and the
/// kinds, the centers, the populations and the ranks of all its places are read once (MapPlaces, 2 MB of the
/// 136 thousand places of World) and kept between the queries. A search asks about a borrowed place here only,
/// so the places may be got another way, like the last asked ones with the features read for the others.
class WorldPlaces
{
public:
  /// A place which the other maps borrow: its names but the old ones, and its popularity, which the signals of the
  /// places which hold a result read, @see ForEachHolding.
  struct Borrowed
  {
    std::vector<std::string> m_names;
    uint8_t m_popularity = 0;
  };

  /// @param[in] query  The tokens of the query: every map has the ones of the World search.
  /// @param[in] matches  The name matches of the World search of the query.
  /// @param[in] places  The kept places of World.
  /// @param[in] states  The areas of the states and the countries of World; may be null.
  /// @param[in] best  The places of the World search which the other maps borrow, sorted.
  /// @param[in] borrowed  Their names, in their order.
  /// The matches, the places and the states outlive this object.
  WorldPlaces(Tokenizer const & query, PlaceNameMatches const & matches, MapPlaces const & places,
              StateAreas const * states, std::vector<PlaceID> best, std::vector<Borrowed> borrowed)
    : m_matches(matches)
    , m_places(places)
    , m_states(states)
    , m_best(std::move(best))
    , m_borrowed(std::move(borrowed))
  {
    ASSERT(std::is_sorted(m_best.begin(), m_best.end()), ());
    ASSERT_EQUAL(m_best.size(), m_borrowed.size(), ());

    for (size_t i = 0; i < query.GetCount(); ++i)
      if (auto const * ids = m_matches.Find(query.GetToken(i), !query.IsPrefix(i)))
        for (auto const id : *ids)
          if (std::binary_search(m_best.begin(), m_best.end(), id.Get()))
            m_named.push_back(id.Get());
    base::SortUnique(m_named);
  }

  /// @return The places which a map has itself with their boundaries, sorted: the place of the same population
  /// around the same point. The boundary tells the features of such a place, and the circle of its population the
  /// ones around it: they are nearby, @see BasePlaceSet::Area::m_nearby, and the place does not hold them, @see
  /// ForEachHolding. A place without a boundary has that circle only, and a state holds the maps of its affiliation.
  /// @param[in] hasBoundary  Tells if a place of the map has a boundary.
  template <class FnT>
  std::vector<PlaceID> GetOwn(MapPlaces const & map, FnT && hasBoundary) const
  {
    std::vector<PlaceID> own;
    for (auto const id : m_best)
    {
      if (m_places.IsState(id))
        continue;
      auto const & place = m_places.Get(id);
      for (PlaceID other = 0; other < map.m_places.size(); ++other)
      {
        auto const & candidate = map.m_places[other];
        if (candidate.m_kind == MapPlaces::Kind::Place && candidate.m_population == place.m_population &&
            ms::DistanceOnEarth(place.m_center.y, place.m_center.x, candidate.m_center.y, candidate.m_center.x) <
                kSamePlaceM &&
            hasBoundary(other))
        {
          own.push_back(id);
          break;
        }
      }
    }
    return own;
  }

  /// Calls fn(names, rank, popularity) for the borrowed places which a token of the query names and which hold a
  /// point, [lon, lat]: a state by its regions, another place by the circle of its population, like the areas of the
  /// joins, @see BasePlaceSet::ForEachArea.
  /// @param[in] own  The places which the map of the point has itself with their boundaries, @see GetOwn: the
  /// links and the boundaries of the map tell which features they hold, their circles hold none.
  template <class FnT>
  void ForEachHolding(m2::PointD const & point, std::vector<PlaceID> const & own, FnT && fn) const
  {
    for (auto const id : m_named)
    {
      if (std::binary_search(own.begin(), own.end(), id))
        continue;
      if (m_places.IsState(id) ? !Holds(id, point) : !GetPopulationRect(id).IsPointInside(point))
        continue;
      auto const & borrowed = m_borrowed[std::lower_bound(m_best.begin(), m_best.end(), id) - m_best.begin()];
      fn(borrowed.m_names, GetRank(id), borrowed.m_popularity);
    }
  }

  /// The places of World which the words of the query after its tokens name, by a word, @see
  /// SearchContextFull::GetCutMatches. Set before the searches of the other maps, like the rest.
  void SetCutPlaces(std::vector<std::vector<PlaceID>> places) { m_cutPlaces = std::move(places); }

  /// @return The words of the query after its tokens which name a place of World that holds a point of a map, by
  /// their bits: a state by its regions, another place by the circle of its population, @see ForEachHolding.
  uint32_t GetHoldingCutTokens(m2::PointD const & point, MwmSet::MwmId const & map,
                               std::vector<PlaceID> const & own) const
  {
    uint32_t res = 0;
    for (size_t i = 0; i < m_cutPlaces.size(); ++i)
    {
      for (auto const id : m_cutPlaces[i])
      {
        if (std::binary_search(own.begin(), own.end(), id))
          continue;
        if (m_places.IsState(id) ? Covers(id, map) || Holds(id, point) : GetPopulationRect(id).IsPointInside(point))
        {
          res |= uint32_t{1} << i;
          break;
        }
      }
    }
    return res;
  }

  /// The best places of a class which have the token in a name.
  void Load(strings::UniString const & token, bool isToken, bool states, FinalSet::Data & ids) const
  {
    // Every map has the tokenizer of World, whose search goes first and loads the place names of every token.
    auto const * matches = m_matches.Find(token, isToken);
    CHECK(matches, (token, isToken));

    FinalSet::Data best;
    for (auto const id : *matches)
      if (std::binary_search(m_best.begin(), m_best.end(), id.Get()))
        best(id);
    best.CheckNormalized();
    ids.swap(best);
    m_places.Filter(states, ids);
  }

  template <class Categories>
  bool HasCategory(PlaceID id, Categories const & categories) const
  {
    return m_places.HasCategory(id, categories);
  }

  /// A state or a country.
  /// @{
  bool IsCountry(PlaceID id) const { return m_places.IsCountry(id); }
  bool Covers(PlaceID state, MwmSet::MwmId const & map) const { return m_states && m_states->Covers(state, map); }
  bool Holds(PlaceID state, m2::PointD const & point) const { return m_states && m_states->Holds(state, point); }
  /// @}

  /// [lon, lat].
  m2::PointD GetCenter(PlaceID id) const { return m2::PointD(m_places.Get(id).m_center); }
  uint32_t GetRank(PlaceID id) const { return m_places.Get(id).m_rank; }

  /// The circle of the population of a place as a rect.
  m2::RectD GetPopulationRect(PlaceID id) const
  {
    auto const & place = m_places.Get(id);
    double const r = ftypes::GetRadiusByPopulation(place.m_population);
    return mercator::MetersToLatLon(place.m_center.x, place.m_center.y, r, r);
  }

private:
  // The node of a place is the same point in World and in its map, but for the precision of their coordinates.
  static double constexpr kSamePlaceM = 1000;

  PlaceNameMatches const & m_matches;
  MapPlaces const & m_places;
  StateAreas const * m_states;
  std::vector<PlaceID> m_best;
  std::vector<Borrowed> m_borrowed;
  // The best places which a token of the query names, sorted, @see ForEachHolding.
  std::vector<PlaceID> m_named;
  std::vector<std::vector<PlaceID>> m_cutPlaces;
};

}  // namespace search::v2
