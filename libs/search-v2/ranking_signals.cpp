#include "search-v2/ranking_signals.hpp"

#include "base/assert.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>

namespace search::v2
{
namespace
{
using Signals = RankingSignals;

struct Feature
{
  std::string_view m_name;
  double (*m_get)(Signals const &);
  /// Known before the names of the result are read, @see RankingSignals::GetPreScore.
  bool m_pre = false;
};

double GetShare(uint8_t count, Signals const & s)
{
  return std::min(1.0, count / static_cast<double>(std::max<uint8_t>(s.m_tokens, 1)));
}

double GetLog(float meters)
{
  return std::log10(1 + meters / 1000.0) / std::log10(20001.0);
}

// The linear distance stops at 2000 km.
double GetLin(float meters)
{
  return std::min(meters / 1000.0, 2000.0) / 2000.0;
}

// The distance to the viewport and the one to the position of the user share one fitted factor: the sets have no
// position apart from the viewport.
double constexpr kViewportShare = 0.7;
double GetDistance(Signals const & s, double (*get)(float))
{
  if (!s.m_hasPosition)
    return get(s.m_viewportDistance);
  return kViewportShare * get(s.m_viewportDistance) + (1 - kViewportShare) * get(s.m_positionDistance);
}

// 1 for a result at the viewport, 0 at the other side of the Earth, @see GetLog.
double GetNearness(Signals const & s)
{
  return 1 - GetDistance(s, GetLog);
}

// Every feature which the signals give: a new one is a line here, and a weight below to take it into the model.
Feature constexpr kFeatures[] = {
    {"typos", [](Signals const & s) -> double { return s.m_errors.GetTypos(); }, true},
    {"nearby", [](Signals const & s) -> double { return s.m_errors.GetNearby(); }, true},
    {"structural", [](Signals const & s) -> double { return s.m_errors.GetStructural(); }, true},
    {"unconsumed", [](Signals const & s) -> double { return std::log1p(s.m_unconsumed); }, true},
    // The roles of the query tokens in the reading of the result: its name, its category, its places, its address.
    {"name_tokens", [](Signals const & s) { return GetShare(s.m_nameTokens, s); }, true},
    {"category_tokens", [](Signals const & s) { return GetShare(s.m_categoryTokens, s); }, true},
    {"place_tokens", [](Signals const & s) { return GetShare(s.m_placeTokens, s); }, true},
    {"street_tokens", [](Signals const & s) { return GetShare(s.m_streetTokens, s); }, true},
    {"house_tokens", [](Signals const & s) { return GetShare(s.m_houseTokens, s); }, true},
    {"postcode_tokens", [](Signals const & s) { return GetShare(s.m_postcodeTokens, s); }, true},
    // Fewer parts of the reading in a row: the squares of their tokens over the square of the query tokens.
    {"sample_rank", [](Signals const & s) -> double
{ return s.m_sampleRank / static_cast<double>(std::max(1, s.m_tokens * s.m_tokens)); }, true},
    {"house_by_street", [](Signals const & s) -> double { return s.m_houseByStreet; }, true},
    // The share of the query tokens which name the result by a category name only.
    {"name_category", [](Signals const & s) { return GetShare(s.m_nameCategoryTokens, s); }, true},
    // A place, a street, a POI.
    {"kind", [](Signals const & s) -> double { return s.m_type / 2.0; }, true},
    {"distance_log", [](Signals const & s) { return GetDistance(s, GetLog); }, true},
    {"distance_lin", [](Signals const & s) { return GetDistance(s, GetLin); }, true},
    {"in_viewport", [](Signals const & s) -> double { return s.m_inViewport; }},
    // A far result is wanted for its fame: Los Angeles from Zurich, not the city Carrefour of Haiti from Madrid, where
    // the query names the supermarkets.
    {"far_fame", [](Signals const & s) { return GetDistance(s, GetLog) * s.m_popularity / 255.0; }},
    // The name tokens are a whole name, the name of the whole query too. A whole name counts by the share of the query
    // which it takes: "bad" of "bad neustadt" names the neighbourhood "Bad" of its place Neustadt by a half of the
    // query, while the whole query begins the name of the town "Bad Neustadt an der Saale" (query_in_name).
    {"full_name", [](Signals const & s) { return s.m_fullName != FullName::No ? GetShare(s.m_nameTokens, s) : 0.0; }},
    {"full_query", [](Signals const & s) -> double { return s.m_fullName == FullName::OfQuery; }},
    // The whole query in a longer name, when no name is the whole query: the alias "Carrefour" of the fuel station
    // "Estación de Servicio Carrefour" is its full name. Category words in a name tell its kind, @see name_category:
    // "hotel" is in the name of every "Hotel ...".
    {"query_in_name", [](Signals const & s) -> double
{ return s.m_queryInName && s.m_fullName != FullName::OfQuery && s.m_nameCategoryTokens == 0; }},
    // The words of the name tokens are a name word for word; such a name starts with them too.
    {"exact_name",
     [](Signals const & s) { return s.m_nameStart == NameStart::Whole ? GetShare(s.m_nameTokens, s) : 0.0; }},
    {"name_start", [](Signals const & s) -> double { return s.m_nameStart != NameStart::No; }},
    // The names above by an alt name.
    {"alt_name", [](Signals const & s) -> double { return s.m_altName; }},
    {"matched_tokens", [](Signals const & s) { return GetShare(s.m_matchedTokens, s); }},
    {"place_full", [](Signals const & s) { return GetShare(s.m_placeFull, s); }},
    // A street type which the query has not is no part of the name: "santa fe 1176" names "Avenida Santa Fe" in full
    // like the street "Santa Fe".
    {"street_full", [](Signals const & s) -> double { return s.m_streetFull || s.m_streetWithoutType; }},
    {"street_without_type", [](Signals const & s) -> double { return s.m_streetWithoutType; }},
    {"house_number_exact", [](Signals const & s) -> double { return s.m_exactHouseNumber; }},
    {"address_full", [](Signals const & s) -> double { return s.m_addressFull; }},
    // A kind of reading: the category in its places named in full.
    {"category_place", [](Signals const & s) -> double { return s.m_categoryPlace; }},
    // The size of a place tells about it everywhere: the biggest Springfield of "springfield" from far away.
    {"population", [](Signals const & s) -> double { return s.m_population / 255.0; }},
    {"popularity", [](Signals const & s) -> double { return s.m_popularity / 255.0; }},
    {"place_population", [](Signals const & s) -> double { return s.m_placePopulation / 255.0; }},
    {"place_popularity", [](Signals const & s) -> double { return s.m_placePopularity / 255.0; }},
    // The national capital (admin level 2) is the most important. The capital of a unit tells about it near: from far
    // only its fame does (far_fame), the city Carrefour (capital=3) of Haiti is no answer to "carrefour" in Madrid,
    // while Los Angeles from Zurich is.
    {"capital",
     [](Signals const & s) { return s.m_capital == 0 ? 0.0 : std::max(0, 10 - s.m_capital) / 8.0 * GetNearness(s); }},
    {"auxiliary", [](Signals const & s) -> double { return s.m_auxiliary; }},
    // The parts of the names of the reading which the query has not: "oblast" is a half of "Bryansk Oblast".
    {"name_part", [](Signals const & s) { return s.m_namePart.GetMissing(); }},
    {"category_part", [](Signals const & s) { return s.m_categoryPart.GetMissing(); }},
    {"place_part", [](Signals const & s) { return s.m_placePart.GetMissing(); }},
    {"street_part", [](Signals const & s) { return s.m_streetPart.GetMissing(); }},
    {"place_split", [](Signals const & s) -> double { return s.m_placeSplit; }},
};

struct Weight
{
  std::string_view m_feature;
  double m_weight;
};

// clang-format off
// Generated by search_quality/scoring_model_v2.py --cpp: the features of the model and their weights, one typo = -1.
Weight constexpr kWeights[] = {
  {"typos", -1.000000},
  {"nearby", -0.521557},
  {"structural", -0.203861},
  {"unconsumed", -0.585788},
  {"name_tokens", -0.066465},
  {"category_tokens", 1.025497},
  {"place_tokens", -0.078287},
  {"street_tokens", -0.309232},
  {"house_tokens", -0.167695},
  {"postcode_tokens", 0.022608},
  {"sample_rank", 1.248288},
  {"house_by_street", 0.374931},
  {"name_category", -1.525057},
  {"kind", 0.282585},
  {"distance_log", -1.660824},
  {"distance_lin", 0.379122},
  {"in_viewport", 0.159368},
  {"far_fame", 0.568696},
  {"full_name", 1.045150},
  {"full_query", -0.330758},
  {"query_in_name", 0.416040},
  {"exact_name", 0.554293},
  {"name_start", 0.264461},
  {"alt_name", -0.133782},
  {"matched_tokens", 0.732190},
  {"place_full", 0.528795},
  {"street_full", 0.573284},
  {"street_without_type", 0.108973},
  {"house_number_exact", 0.168526},
  {"address_full", 0.827020},
  {"category_place", 0.471228},
  {"population", 1.205960},
  {"popularity", 0.626734},
  {"place_population", 0.518011},
  {"place_popularity", 0.219753},
  {"capital", 0.467071},
  {"auxiliary", -0.529914},
  {"name_part", -0.700330},
  {"category_part", -0.283522},
  {"place_part", -0.012503},
  {"street_part", -0.262915},
  {"place_split", 0.284058},
};
// clang-format on

constexpr size_t FindFeature(std::string_view name)
{
  return std::find_if(std::begin(kFeatures), std::end(kFeatures), [name](Feature const & f) {
    return f.m_name == name;
  }) - std::begin(kFeatures);
}

// The model: the weighted features only.
struct Term
{
  double (*m_get)(Signals const &);
  double m_weight;
  bool m_pre;
};
constexpr auto kModel = []
{
  std::array<Term, std::size(kWeights)> model{};
  for (size_t i = 0; i < model.size(); ++i)
  {
    auto const & feature = kFeatures[FindFeature(kWeights[i].m_feature)];
    model[i] = {feature.m_get, kWeights[i].m_weight, feature.m_pre};
  }
  return model;
}();
static_assert(std::all_of(std::begin(kWeights), std::end(kWeights),
                          [](Weight const & w) { return FindFeature(w.m_feature) < std::size(kFeatures); }),
              "A weight of an unknown feature");

double GetWeight(std::string_view feature)
{
  for (auto const & w : kWeights)
    if (w.m_feature == feature)
      return w.m_weight;
  return 0;
}
}  // namespace

// static
size_t RankingSignals::GetFeaturesCount()
{
  return std::size(kFeatures);
}

// static
std::string_view RankingSignals::GetFeatureName(size_t feature)
{
  ASSERT_LESS(feature, std::size(kFeatures), ());
  return kFeatures[feature].m_name;
}

double RankingSignals::GetFeature(size_t feature) const
{
  ASSERT_LESS(feature, std::size(kFeatures), ());
  return kFeatures[feature].m_get(*this);
}

void RankingSignals::Part::Add(size_t matched, size_t words)
{
  ASSERT_LESS_OR_EQUAL(matched, words, ());
  // The bits of a part hold 15 words: a longer name keeps the share which the query has.
  words += m_words;
  matched += m_matched;
  if (words > 15)
  {
    matched = matched * 15 / words;
    words = 15;
  }
  m_matched = static_cast<uint8_t>(matched);
  m_words = static_cast<uint8_t>(words);
}

double RankingSignals::Part::GetMissing() const
{
  return m_words == 0 ? 0.0 : 1.0 - m_matched / static_cast<double>(m_words);
}

double RankingSignals::GetScore() const
{
  double score = 0;
  for (auto const & term : kModel)
    score += term.m_weight * term.m_get(*this);
  return score;
}

double RankingSignals::GetPreScore() const
{
  double score = 0;
  for (auto const & term : kModel)
    if (term.m_pre)
      score += term.m_weight * term.m_get(*this);
  return score;
}

// static
double RankingSignals::GetFullNameScore(FullName fullName)
{
  static double const fullNameWeight = GetWeight("full_name");
  static double const fullQueryWeight = GetWeight("full_query");
  return (fullName != FullName::No ? fullNameWeight : 0.0) + (fullName == FullName::OfQuery ? fullQueryWeight : 0.0);
}

std::string DebugPrint(FullName fullName)
{
  switch (fullName)
  {
  case FullName::No: return "No";
  case FullName::OfParse: return "OfParse";
  case FullName::OfQuery: return "OfQuery";
  }
  UNREACHABLE();
}

std::string DebugPrint(RankingSignals const & signals)
{
  std::ostringstream os;
  os << "RankingSignals [";
  for (auto const & feature : kFeatures)
    if (auto const value = feature.m_get(signals); value != 0)
      os << feature.m_name << ": " << value << ", ";
  os << "score: " << signals.GetScore() << "]";
  return os.str();
}
}  // namespace search::v2
