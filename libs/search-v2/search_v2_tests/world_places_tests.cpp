#include "testing/testing.hpp"

#include "search-v2/settings.hpp"
#include "search-v2/tokenizer.hpp"
#include "search-v2/world_places.hpp"

#include "base/string_utils.hpp"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace world_places_tests
{
using namespace search::v2;

// The states by their rects.
class TestStates : public StateAreas
{
public:
  m2::RectD GetRect(PlaceID state) const override { return m_rects.at(state); }
  bool Holds(PlaceID state, m2::PointD const & point) const override { return m_rects.at(state).IsPointInside(point); }
  bool Covers(PlaceID state, MwmSet::MwmId const &) const override { return m_covering.count(state) != 0; }

  std::map<PlaceID, m2::RectD> m_rects;
  std::set<PlaceID> m_covering;
};

MapPlaces::Place MakePlace(double lon, double lat, uint32_t population, uint8_t rank, MapPlaces::Kind kind)
{
  MapPlaces::Place place;
  place.m_center = m2::PointF(static_cast<float>(lon), static_cast<float>(lat));
  place.m_population = population;
  place.m_rank = rank;
  place.m_kind = kind;
  return place;
}

PlaceNameMatches::Data MakeIds(std::vector<PlaceID> const & ids)
{
  PlaceNameMatches::Data data;
  for (auto const id : ids)
    data(idset::IdValue<PlaceID>(id, 0 /* typos */));
  data.CheckNormalized();
  return data;
}

PlaceID constexpr kSpringfield = 0;
PlaceID constexpr kIllinois = 1;
PlaceID constexpr kShelbyville = 2;
PlaceID constexpr kOgdenville = 3;
PlaceID constexpr kFreedonia = 4;

// The places of World: two cities of 100,000 people, whose circles are 13 km, a town which is not among the best
// places of the query, a state and a country.
struct World
{
  World()
  {
    using Kind = MapPlaces::Kind;
    m_places.m_places = {MakePlace(10.0, 50.0, 100000, 150, Kind::Place), MakePlace(0.0, 0.0, 0, 200, Kind::State),
                         MakePlace(30.0, 50.0, 100000, 140, Kind::Place), MakePlace(10.0, 50.0, 5000, 90, Kind::Place),
                         MakePlace(0.0, 0.0, 0, 250, Kind::Country)};
    m_states.m_rects = {{kIllinois, {0.0, 40.0, 20.0, 60.0}}, {kFreedonia, {-50.0, 0.0, 50.0, 80.0}}};
    m_states.m_covering = {kFreedonia};

    auto const add = [this](char const * token, std::vector<PlaceID> const & ids)
    { m_matches.Set(strings::MakeUniString(token), true /* isToken */, MakeIds(ids)); };
    add("springfield", {kSpringfield});
    add("illinois", {kIllinois});
    add("shelbyville", {kShelbyville});
    add("ogdenville", {kOgdenville});
    add("freedonia", {kFreedonia});
    add("cafe", {});
  }

  WorldPlaces Make(std::string const & query)
  {
    TEST(m_query.Set(query), (query));
    std::vector<PlaceID> best = {kSpringfield, kIllinois, kShelbyville, kFreedonia};
    std::vector<WorldPlaces::Borrowed> borrowed = {
        {{"Springfield"}, 10}, {{"Illinois", "IL"}, 20}, {{"Shelbyville"}, 30}, {{"Freedonia"}, 40}};
    return WorldPlaces(m_query, m_matches, m_places, &m_states, std::move(best), std::move(borrowed));
  }

  // The names of the borrowed places which hold a point, with their ranks and popularities.
  std::vector<std::string> GetHolding(WorldPlaces const & places, m2::PointD const & point,
                                      std::vector<PlaceID> const & own = {})
  {
    std::vector<std::string> res;
    places.ForEachHolding(point, own, [&res](std::vector<std::string> const & names, uint32_t rank, uint8_t popularity)
    { res.push_back(names.front() + " " + std::to_string(rank) + " " + std::to_string(popularity)); });
    return res;
  }

  MapPlaces m_places;
  TestStates m_states;
  PlaceNameMatches m_matches;
  Tokenizer m_query{SettingsHandle(GetBuiltinSettings())};
};

using Names = std::vector<std::string>;

// A place which a token of the query names holds a point by the circle of its population, a state by its area.
UNIT_TEST(SearchV2_WorldPlaces_Holding)
{
  World world;
  auto const places = world.Make("springfield illinois cafe ");

  // Next to the city, in the state; in the state far from the city; out of both.
  TEST_EQUAL(world.GetHolding(places, {10.05, 50.0}), Names({"Springfield 150 10", "Illinois 200 20"}), ());
  TEST_EQUAL(world.GetHolding(places, {5.0, 45.0}), Names({"Illinois 200 20"}), ());
  TEST_EQUAL(world.GetHolding(places, {25.0, 50.0}), Names(), ());
  // The circle of a place which the map of the point has itself with its boundary holds nothing.
  TEST_EQUAL(world.GetHolding(places, {10.05, 50.0}, {kSpringfield}), Names({"Illinois 200 20"}), ());

  // A place which no token names holds nothing: Shelbyville and the country are not in this query.
  TEST_EQUAL(world.GetHolding(places, {30.0, 50.0}), Names(), ());
  auto const other = world.Make("shelbyville freedonia ");
  TEST_EQUAL(world.GetHolding(other, {30.0, 50.0}), Names({"Shelbyville 140 30", "Freedonia 250 40"}), ());
  // A place of the token which is not among the best ones of the query is not borrowed.
  auto const town = world.Make("ogdenville ");
  TEST_EQUAL(world.GetHolding(town, {10.0, 50.0}), Names(), ());
}

// The best places of a token by their class.
UNIT_TEST(SearchV2_WorldPlaces_Load)
{
  World world;
  auto const places = world.Make("springfield illinois ");
  auto const load = [&places](char const * token, bool states)
  {
    FinalSet::Data ids;
    places.Load(strings::MakeUniString(token), true /* isToken */, states, ids);
    std::vector<PlaceID> res;
    for (auto const id : ids)
      res.push_back(id.Get());
    return res;
  };
  TEST_EQUAL(load("springfield", false), std::vector<PlaceID>({kSpringfield}), ());
  TEST_EQUAL(load("springfield", true), std::vector<PlaceID>(), ());
  TEST_EQUAL(load("illinois", true), std::vector<PlaceID>({kIllinois}), ());
  TEST_EQUAL(load("illinois", false), std::vector<PlaceID>(), ());
  TEST_EQUAL(load("ogdenville", false), std::vector<PlaceID>(), ());

  TEST(places.IsCountry(kFreedonia), ());
  TEST(!places.IsCountry(kIllinois), ());
  TEST(places.Covers(kFreedonia, {}), ());
  TEST(!places.Covers(kIllinois, {}), ());
  TEST_EQUAL(places.GetRank(kSpringfield), 150, ());
  TEST(places.GetPopulationRect(kSpringfield).IsPointInside({10.1, 50.0}), ());
  TEST(!places.GetPopulationRect(kSpringfield).IsPointInside({10.3, 50.0}), ());
}

// A place of a map is a best place of World when it has its population at its point, and a boundary in the map.
UNIT_TEST(SearchV2_WorldPlaces_Own)
{
  World world;
  auto const places = world.Make("springfield ");

  using Kind = MapPlaces::Kind;
  MapPlaces map;
  // The city itself, a place at its point of another population, the other city without a boundary.
  map.m_places = {MakePlace(10.001, 50.001, 100000, 150, Kind::Place), MakePlace(10.0, 50.0, 700, 60, Kind::Place),
                  MakePlace(30.0, 50.0, 100000, 140, Kind::Place)};
  auto const hasBoundary = [](PlaceID id) { return id != 2; };
  TEST_EQUAL(places.GetOwn(map, hasBoundary), std::vector<PlaceID>({kSpringfield}), ());

  // The same city 5 km away is another place.
  map.m_places[0] = MakePlace(10.07, 50.0, 100000, 150, Kind::Place);
  TEST_EQUAL(places.GetOwn(map, hasBoundary), std::vector<PlaceID>(), ());
}

// The words of a query after its tokens name the places which hold a point too.
UNIT_TEST(SearchV2_WorldPlaces_CutTokens)
{
  World world;
  auto places = world.Make("cafe ");
  places.SetCutPlaces({{kSpringfield}, {kIllinois}, {kShelbyville}, {kFreedonia}});

  MwmSet::MwmId const map;
  // The bits of the words: the city, its state, and the country which holds the whole map.
  TEST_EQUAL(places.GetHoldingCutTokens({10.05, 50.0}, map, {}), 0b1011, ());
  TEST_EQUAL(places.GetHoldingCutTokens({30.0, 50.0}, map, {}), 0b1100, ());
  // Not the circle of a place which the map has itself.
  TEST_EQUAL(places.GetHoldingCutTokens({10.05, 50.0}, map, {kSpringfield}), 0b1010, ());
}
}  // namespace world_places_tests
