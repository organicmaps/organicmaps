#include "testing/testing.hpp"

#include "search-v2/house_number_parts.hpp"
#include "search-v2/ranking_signals.hpp"

#include <cmath>
#include <map>
#include <optional>
#include <string_view>

namespace ranking_signals_tests
{
using namespace search::v2;

// "Main Street": a street of the two tokens of the query, 1 km away.
RankingSignals MakeStreet()
{
  RankingSignals s;
  s.m_tokens = 2;
  s.m_matchedTokens = 2;
  s.m_nameTokens = 2;
  s.m_sampleRank = 4;
  s.m_fullName = FullName::OfQuery;
  s.m_type = STREET;
  s.m_viewportDistance = 1000;
  return s;
}

std::map<std::string_view, double> GetFeatures(RankingSignals const & s)
{
  std::map<std::string_view, double> features;
  for (size_t i = 0; i < RankingSignals::GetFeaturesCount(); ++i)
    features.emplace(RankingSignals::GetFeatureName(i), s.GetFeature(i));
  return features;
}

UNIT_TEST(SearchV2_RankingSignals_Features)
{
  // "main 5 springfield": the house 5 of the street, the place, 2500 km from the viewport, 10 km from the user.
  RankingSignals s;
  s.m_tokens = 4;
  s.m_streetTokens = 1;
  // main | 5 | springfield springfield: 1 + 1 + 4.
  s.m_sampleRank = 6;
  s.m_houseByStreet = true;
  s.m_capital = 2;
  s.m_viewportDistance = 2.5E6;
  s.m_hasPosition = true;
  s.m_positionDistance = 10000;
  s.m_errors = idset::Errors(1);
  s.m_errors.AddNearby(1);

  auto const f = GetFeatures(s);
  TEST_EQUAL(f.size(), RankingSignals::GetFeaturesCount(), ("The names of the features are unique"));
  TEST_EQUAL(f.at("typos"), 1, ());
  TEST_EQUAL(f.at("nearby"), 1, ());
  TEST_EQUAL(f.at("structural"), 0, ());
  TEST_EQUAL(f.at("street_tokens"), 0.25, ());
  TEST_EQUAL(f.at("category_tokens"), 0, ());
  TEST_EQUAL(f.at("sample_rank"), 6.0 / 16, ());
  TEST_EQUAL(f.at("house_by_street"), 1, ());
  TEST_EQUAL(f.at("kind"), 0, ());
  // The importance of a capital by its nearness: 2500 km away (log) of the viewport and 10 km of the position.
  double const near = 1 - (0.7 * std::log10(1 + 2500.0) + 0.3 * std::log10(1 + 10.0)) / std::log10(20001.0);
  TEST_ALMOST_EQUAL_ABS(f.at("capital"), near, 1e-6, ());
  TEST_EQUAL(f.at("unconsumed"), 0, ());

  auto const street = GetFeatures(MakeStreet());
  // A name of the whole query is a name of the tokens of its parse.
  TEST_EQUAL(street.at("full_name"), 1, ());
  TEST_EQUAL(street.at("matched_tokens"), 1, ());
  TEST_EQUAL(street.at("sample_rank"), 1, ());
  TEST_EQUAL(street.at("kind"), 0.5, ());

  // A whole name counts by the share of the query which it takes, and the whole query in a longer name goes to a result
  // without a name of the whole query.
  RankingSignals part = MakeStreet();
  part.m_nameTokens = 1;
  part.m_fullName = FullName::OfParse;
  TEST_EQUAL(GetFeatures(part).at("full_name"), 0.5, ());
  // The words of the name tokens begin a name, or are it word for word.
  TEST_EQUAL(GetFeatures(part).at("name_start"), 0, ());
  part.m_nameStart = NameStart::Start;
  TEST_EQUAL(GetFeatures(part).at("name_start"), 1, ());
  part.m_nameStart = NameStart::Whole;
  TEST_EQUAL(GetFeatures(part).at("name_start"), 1, ());
  RankingSignals alias = MakeStreet();
  alias.m_queryInName = QueryInName::Run;
  TEST_EQUAL(GetFeatures(alias).at("query_in_name"), 0, ());
  alias.m_fullName = FullName::No;
  TEST_EQUAL(GetFeatures(alias).at("query_in_name"), 1, ());
  TEST_EQUAL(GetFeatures(alias).at("word_in_name"), 0, ());
  // Category words in a name tell its kind.
  alias.m_nameCategoryTokens = 2;
  TEST_EQUAL(GetFeatures(alias).at("query_in_name"), 0, ());
  // A street type which the query has not is no part of the name.
  RankingSignals withoutType = MakeStreet();
  withoutType.m_streetWithoutType = true;
  TEST_EQUAL(GetFeatures(withoutType).at("street_full"), 1, ());

  // The fame of a far result: its popularity by its distance, none of a result without a popularity.
  TEST_EQUAL(street.at("far_fame"), 0, ());
  RankingSignals famous = MakeStreet();
  famous.m_popularity = 255;
  famous.m_viewportDistance = 2E7;
  TEST_ALMOST_EQUAL_ABS(GetFeatures(famous).at("far_fame"), 1.0, 1e-6, ());
  famous.m_viewportDistance = 0;
  TEST_EQUAL(GetFeatures(famous).at("far_fame"), 0, ());
}

// A house which stands in for a missing number goes by the gap between the numbers: a near one before the street
// without the number, and the house with the number before both.
UNIT_TEST(SearchV2_RankingSignals_HouseNeighbour)
{
  // "main street 1234".
  RankingSignals house;
  house.m_tokens = 3;
  house.m_streetTokens = 2;
  house.m_sampleRank = 5;
  house.m_houseByStreet = true;
  house.m_streetFull = true;
  house.m_querySize = 14;
  TEST_EQUAL(GetFeatures(house).at("house_near"), 0, ());

  auto const neighbour = [&house](uint8_t gap)
  {
    auto res = house;
    res.m_matchedTokens = 2;
    res.m_unconsumed = 4;
    res.m_errors.AddStructural(hn::kNeighbour);
    res.m_houseGap = gap;
    return res;
  };
  TEST(neighbour(2).m_errors.IsHouseNeighbour(), ());
  TEST_EQUAL(neighbour(2).m_errors.GetTypos(), 0, ());
  TEST_ALMOST_EQUAL_ABS(GetFeatures(neighbour(32)).at("house_near"), 0.5, 1e-6, ());
  TEST_ALMOST_EQUAL_ABS(GetFeatures(neighbour(64)).at("house_near"), 0.25, 1e-6, ());

  auto exact = house;
  exact.m_matchedTokens = 3;
  exact.m_exactHouseNumber = exact.m_addressFull = exact.m_queryInResult = true;
  RankingSignals street;
  street.m_type = STREET;
  street.m_tokens = 3;
  street.m_nameTokens = street.m_matchedTokens = 2;
  street.m_sampleRank = 4;
  street.m_fullName = FullName::OfParse;
  street.m_nameStart = NameStart::Whole;
  street.m_unconsumed = 4;
  street.m_querySize = 14;

  TEST_GREATER(exact.GetScore(), neighbour(1).GetScore(), ());
  TEST_GREATER(neighbour(2).GetScore(), neighbour(5).GetScore(), ());
  TEST_GREATER(neighbour(5).GetScore(), street.GetScore(), ());
  TEST_GREATER(street.GetScore(), neighbour(hn::Gap::kMax).GetScore(), ());
}

// Close is better, exponentially, like the location bias of Photon: halved every radius of the viewport, 8 km at
// least, and a far result as far as any other: the cafe "Зерно" of Minsk, 12808 km from Buenos Aires, and the plaque
// "Зернов" of Grodno, 12584 km from it.
UNIT_TEST(SearchV2_RankingSignals_Nearness)
{
  auto const nearness = [](float radius, float viewport, std::optional<float> position = {})
  {
    RankingSignals s = MakeStreet();
    s.m_viewportRadius = radius;
    s.m_viewportDistance = viewport;
    if (position)
    {
      s.m_hasPosition = true;
      s.m_positionDistance = *position;
    }
    return GetFeatures(s).at("nearness");
  };

  // A city viewport: the scale is 8 km.
  TEST_EQUAL(nearness(2000, 0), 1, ());
  TEST_ALMOST_EQUAL_ABS(nearness(2000, 8000), 0.5, 1e-9, ());
  TEST_ALMOST_EQUAL_ABS(nearness(2000, 16000), 0.25, 1e-9, ());
  TEST_LESS(nearness(2000, 400000), 1e-9, ());
  TEST_ALMOST_EQUAL_ABS(nearness(2000, 12808000), nearness(2000, 12584000), 1e-12, ());
  // A viewport of a region: its radius.
  TEST_ALMOST_EQUAL_ABS(nearness(50000, 50000), 0.5, 1e-9, ());

  // The viewport and the position share it.
  TEST_ALMOST_EQUAL_ABS(nearness(2000, 0, 8000), 0.7 + 0.3 * 0.5, 1e-9, ());
  TEST_ALMOST_EQUAL_ABS(nearness(2000, 12808000, 0), 0.3, 1e-9, ());
}

// The one word of the query in a longer name counts within a walk, by the inverse square of the distance with the
// scale of 5 km: the post office "Mail Depot" 500 m away, not the streets "Depot Street" of the towns around.
UNIT_TEST(SearchV2_RankingSignals_WordInName)
{
  auto const wordInName = [](float viewport, std::optional<float> position = {})
  {
    RankingSignals s;
    s.m_tokens = s.m_nameTokens = 1;
    s.m_queryInName = QueryInName::Word;
    s.m_viewportRadius = 2000;
    s.m_viewportDistance = viewport;
    if (position)
    {
      s.m_hasPosition = true;
      s.m_positionDistance = *position;
    }
    return s;
  };
  auto const feature = [](RankingSignals const & s) { return GetFeatures(s).at("word_in_name"); };

  TEST_EQUAL(feature(wordInName(0)), 1, ());
  TEST_ALMOST_EQUAL_ABS(feature(wordInName(500)), 1 / 1.01, 1e-9, ());
  TEST_ALMOST_EQUAL_ABS(feature(wordInName(5000)), 0.5, 1e-9, ());
  TEST_ALMOST_EQUAL_ABS(feature(wordInName(15000)), 0.1, 1e-9, ());
  TEST_LESS(feature(wordInName(100000)), 0.003, ());
  // The viewport and the position share it.
  TEST_ALMOST_EQUAL_ABS(feature(wordInName(100000, 0)), 0.7 / 401 + 0.3, 1e-9, ());
  // It is no run of the words of a name.
  TEST_EQUAL(GetFeatures(wordInName(0)).at("query_in_name"), 0, ());

  // A result without the word has none, and neither has a street or a place, a result which another name of it names
  // in full, nor one whose word is the name of a category.
  RankingSignals s = wordInName(0);
  s.m_queryInName = QueryInName::No;
  TEST_EQUAL(feature(s), 0, ());
  s = wordInName(0);
  s.m_type = STREET;
  TEST_EQUAL(feature(s), 0, ());
  s.m_type = PLACE;
  TEST_EQUAL(feature(s), 0, ());
  s = wordInName(0);
  s.m_fullName = FullName::OfQuery;
  TEST_EQUAL(feature(s), 0, ());
  s = wordInName(0);
  s.m_nameCategoryTokens = 1;
  TEST_EQUAL(feature(s), 0, ());
}

// What a result is apart from the query, its nearness and its fame, counts by the share of the query chars which its
// reading takes: the road with the ref "36" takes a quarter of "маркса 36".
UNIT_TEST(SearchV2_RankingSignals_ReadShare)
{
  RankingSignals s = MakeStreet();
  s.m_viewportRadius = 2000;
  s.m_viewportDistance = 8000;
  s.m_population = 255;
  s.m_popularity = 255;
  s.m_capital = 2;
  s.m_querySize = 8;
  auto const whole = GetFeatures(s);
  TEST_ALMOST_EQUAL_ABS(whole.at("nearness"), 0.5, 1e-9, ());
  TEST_EQUAL(whole.at("population"), 1, ());
  TEST_EQUAL(whole.at("popularity"), 1, ());
  TEST_GREATER(whole.at("far_fame"), 0, ());
  TEST_GREATER(whole.at("capital"), 0, ());

  s.m_unconsumed = 6;
  auto const part = GetFeatures(s);
  for (auto const * name : {"nearness", "far_fame", "population", "popularity", "capital"})
    TEST_ALMOST_EQUAL_ABS(part.at(name), 0.25 * whole.at(name), 1e-9, (name));
  // What the reading tells does not.
  for (auto const * name : {"kind", "full_name", "matched_tokens", "sample_rank"})
    TEST_EQUAL(part.at(name), whole.at(name), (name));
  TEST_LESS(s.GetScore(), MakeStreet().GetScore(), ());
}

// The parts of the names of a kind which the query has not, each a feature: "b y" of the POI "A B" of the category "X
// Y" has a half of both names.
UNIT_TEST(SearchV2_RankingSignals_NameParts)
{
  RankingSignals s;
  s.m_tokens = 2;
  s.m_namePart.Add(1, 2);
  s.m_categoryPart.Add(1, 2);
  auto features = GetFeatures(s);
  TEST_ALMOST_EQUAL_ABS(features["name_part"], 0.5, 1e-9, ());
  TEST_ALMOST_EQUAL_ABS(features["category_part"], 0.5, 1e-9, ());

  // The names of a kind add up: "Water" in full and a half of "Water Tap".
  s.m_categoryPart.Add(1, 1);
  TEST_ALMOST_EQUAL_ABS(GetFeatures(s)["category_part"], 1.0 / 3, 1e-9, ());

  // A part keeps its share in 15 words.
  RankingSignals::Part part;
  part.Add(10, 20);
  TEST_EQUAL(part.m_words, 15, ());
  TEST_EQUAL(part.m_matched, 7, ());
}

UNIT_TEST(SearchV2_RankingSignals_Score)
{
  auto const street = MakeStreet();

  // The weights are fitted with one typo = -1.
  auto typo = street;
  typo.m_errors = idset::Errors(1);
  TEST_ALMOST_EQUAL_ABS(street.GetScore() - typo.GetScore(), 1.0, 1e-9, ());

  // The pre-score has the signals which the names do not give, the full name gives its part of the score.
  auto named = street;
  named.m_fullName = FullName::No;
  TEST_ALMOST_EQUAL_ABS(named.GetPreScore(), street.GetPreScore(), 1e-9, ());
  TEST_ALMOST_EQUAL_ABS(street.GetScore() - named.GetScore(), RankingSignals::GetFullNameScore(FullName::OfQuery), 1e-9,
                        ());
  auto far = street;
  far.m_viewportDistance = 100000;
  TEST_ALMOST_EQUAL_ABS(street.GetPreScore() - far.GetPreScore(), street.GetScore() - far.GetScore(), 1e-9, ());

  // A name token which makes a whole category name is a signal of the reading, which the cut knows: the cafe
  // "Hotel" of "hotel". The parts of the names need the names.
  auto category = street;
  category.m_nameCategoryTokens = 1;
  TEST_NOT_EQUAL(street.GetPreScore(), category.GetPreScore(), ());
  TEST_ALMOST_EQUAL_ABS(street.GetPreScore() - category.GetPreScore(), street.GetScore() - category.GetScore(), 1e-9,
                        ());
  auto parts = street;
  parts.m_namePart.Add(1, 2);
  TEST_ALMOST_EQUAL_ABS(street.GetPreScore(), parts.GetPreScore(), 1e-9, ());
  TEST_NOT_EQUAL(street.GetScore(), parts.GetScore(), ());
}

// The reading signals by their shares of the query tokens.
UNIT_TEST(SearchV2_RankingSignals_ReadingFeatures)
{
  // "hotel paris": the cafe "Hotel" in Paris, "hotel" is a whole category name too.
  RankingSignals s;
  s.m_tokens = 2;
  s.m_nameTokens = 1;
  s.m_nameCategoryTokens = 1;
  auto features = GetFeatures(s);
  TEST_EQUAL(features["name_category"], 0.5, ());

  // "paris hotel": the hotels of Paris.
  s.m_nameTokens = 0;
  s.m_nameCategoryTokens = 0;
  s.m_categoryTokens = 1;
  features = GetFeatures(s);
  TEST_EQUAL(features["name_category"], 0, ());
  TEST_EQUAL(features["category_tokens"], 0.5, ());
}
}  // namespace ranking_signals_tests
