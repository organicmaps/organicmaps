#include "testing/testing.hpp"

#include "search-v2/ranking_signals.hpp"

#include <cmath>
#include <map>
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
  s.m_houseTokens = 1;
  s.m_placeTokens = 2;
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
  TEST_EQUAL(f.at("name_tokens"), 0, ());
  TEST_EQUAL(f.at("street_tokens"), 0.25, ());
  TEST_EQUAL(f.at("house_tokens"), 0.25, ());
  TEST_EQUAL(f.at("place_tokens"), 0.5, ());
  TEST_EQUAL(f.at("sample_rank"), 6.0 / 16, ());
  TEST_EQUAL(f.at("house_by_street"), 1, ());
  TEST_EQUAL(f.at("kind"), 0, ());
  // The importance of a capital by its nearness: 2500 km away (log) of the viewport and 10 km of the position.
  double const near = 1 - (0.7 * std::log10(1 + 2500.0) + 0.3 * std::log10(1 + 10.0)) / std::log10(20001.0);
  TEST_ALMOST_EQUAL_ABS(f.at("capital"), near, 1e-6, ());
  // The linear distance stops at 2000 km; the viewport and the position share it.
  TEST_ALMOST_EQUAL_ABS(f.at("distance_lin"), 0.7 * 1 + 0.3 * 10.0 / 2000, 1e-9, ());
  TEST_EQUAL(f.at("unconsumed"), 0, ());

  auto const street = GetFeatures(MakeStreet());
  // A name of the whole query is a name of the tokens of its parse too.
  TEST_EQUAL(street.at("full_query"), 1, ());
  TEST_EQUAL(street.at("full_name"), 1, ());
  TEST_EQUAL(street.at("matched_tokens"), 1, ());
  TEST_EQUAL(street.at("name_tokens"), 1, ());
  TEST_EQUAL(street.at("sample_rank"), 1, ());
  TEST_EQUAL(street.at("kind"), 0.5, ());
  // Without a position the distance is the one to the viewport.
  TEST_ALMOST_EQUAL_ABS(street.at("distance_lin"), 1.0 / 2000, 1e-9, ());

  // A whole name counts by the share of the query which it takes, and the whole query in a longer name goes to a result
  // without a name of the whole query.
  RankingSignals part = MakeStreet();
  part.m_nameTokens = 1;
  part.m_placeTokens = 1;
  part.m_fullName = FullName::OfParse;
  part.m_nameStart = NameStart::Whole;
  TEST_EQUAL(GetFeatures(part).at("full_name"), 0.5, ());
  TEST_EQUAL(GetFeatures(part).at("exact_name"), 0.5, ());
  RankingSignals alias = MakeStreet();
  alias.m_queryInName = true;
  TEST_EQUAL(GetFeatures(alias).at("query_in_name"), 0, ());
  alias.m_fullName = FullName::No;
  TEST_EQUAL(GetFeatures(alias).at("query_in_name"), 1, ());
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
  TEST_EQUAL(features["place_part"], 0, ());
  TEST_EQUAL(features["street_part"], 0, ());

  // The places of a reading add up: "Szank" in full and a half of "Szank Puszta".
  s.m_placePart.Add(1, 1);
  s.m_placePart.Add(1, 2);
  TEST_ALMOST_EQUAL_ABS(GetFeatures(s)["place_part"], 1.0 / 3, 1e-9, ());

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
  // "Hotel" of "hotel". The parts of the names and a split of a name of the query need the names.
  auto category = street;
  category.m_nameCategoryTokens = 1;
  TEST_NOT_EQUAL(street.GetPreScore(), category.GetPreScore(), ());
  TEST_ALMOST_EQUAL_ABS(street.GetPreScore() - category.GetPreScore(), street.GetScore() - category.GetScore(), 1e-9,
                        ());
  auto parts = street;
  parts.m_namePart.Add(1, 2);
  parts.m_placePart.Add(1, 2);
  parts.m_placeSplit = true;
  TEST_ALMOST_EQUAL_ABS(street.GetPreScore(), parts.GetPreScore(), 1e-9, ());
  TEST_NOT_EQUAL(street.GetScore(), parts.GetScore(), ());
}

// The reading signals by their shares of the query tokens, and a split of a name of the query.
UNIT_TEST(SearchV2_RankingSignals_ReadingFeatures)
{
  // "hotel paris": the cafe "Hotel" in Paris, "hotel" is a whole category name too.
  RankingSignals s;
  s.m_tokens = 2;
  s.m_nameTokens = 1;
  s.m_placeTokens = 1;
  s.m_nameCategoryTokens = 1;
  auto features = GetFeatures(s);
  TEST_EQUAL(features["name_tokens"], 0.5, ());
  TEST_EQUAL(features["place_tokens"], 0.5, ());
  TEST_EQUAL(features["name_category"], 0.5, ());
  TEST_EQUAL(features["place_split"], 0, ());

  // "bryansk oblast": the city of the state, whose name the reading splits.
  s.m_nameCategoryTokens = 0;
  s.m_placeSplit = true;
  features = GetFeatures(s);
  TEST_EQUAL(features["name_category"], 0, ());
  TEST_EQUAL(features["place_split"], 1, ());
}
}  // namespace ranking_signals_tests
