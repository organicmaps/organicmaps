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
    // The roles of the query tokens in the reading of the result: its category, the street of its address. The share
    // of the name tokens counts with what they name, @see full_name.
    {"category_tokens", [](Signals const & s) { return GetShare(s.m_categoryTokens, s); }, true},
    {"street_tokens", [](Signals const & s) { return GetShare(s.m_streetTokens, s); }, true},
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
    // The name tokens are a whole name. It counts by the share of the query which it takes: "bad" of "bad neustadt"
    // names the neighbourhood "Bad" of its place Neustadt by a half of the query, while the whole query begins the name
    // of the town "Bad Neustadt an der Saale" (query_in_name).
    {"full_name", [](Signals const & s) { return s.m_fullName != FullName::No ? GetShare(s.m_nameTokens, s) : 0.0; }},
    // The whole query in a longer name, when no name is the whole query: the alias "Carrefour" of the fuel station
    // "Estación de Servicio Carrefour" is its full name. Category words in a name tell its kind, @see name_category:
    // "hotel" is in the name of every "Hotel ...".
    {"query_in_name", [](Signals const & s) -> double
{ return s.m_queryInName && s.m_fullName != FullName::OfQuery && s.m_nameCategoryTokens == 0; }},
    // The words of the name tokens begin a name, or are it word for word.
    {"name_start", [](Signals const & s) -> double { return s.m_nameStart != NameStart::No; }},
    // The names above by an alt name.
    {"alt_name", [](Signals const & s) -> double { return s.m_altName; }},
    // The names above by a name of a language which the user does not ask in.
    {"foreign_name", [](Signals const & s) -> double { return s.m_foreignName; }},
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
    // The national capital (admin level 2) is the most important. The capital of a unit tells about it near: from far
    // only its fame does (far_fame), the city Carrefour (capital=3) of Haiti is no answer to "carrefour" in Madrid,
    // while Los Angeles from Zurich is.
    {"capital",
     [](Signals const & s) { return s.m_capital == 0 ? 0.0 : std::max(0, 10 - s.m_capital) / 8.0 * GetNearness(s); }},
    {"auxiliary", [](Signals const & s) -> double { return s.m_auxiliary; }},
    // The parts of the names of the reading which the query has not: "park" is a third of "Heide Park Resort".
    {"name_part", [](Signals const & s) { return s.m_namePart.GetMissing(); }},
    {"category_part", [](Signals const & s) { return s.m_categoryPart.GetMissing(); }},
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
  {"nearby", -0.456155},
  {"structural", -0.177274},
  {"unconsumed", -0.532903},
  {"category_tokens", 0.965626},
  {"street_tokens", -0.295705},
  {"sample_rank", 1.082741},
  {"house_by_street", 0.334986},
  {"name_category", -1.358393},
  {"kind", 0.263541},
  {"distance_log", -1.448774},
  {"distance_lin", 0.309546},
  {"in_viewport", 0.120903},
  {"far_fame", 0.524331},
  {"full_name", 1.004123},
  {"query_in_name", 0.385592},
  {"name_start", 0.351375},
  {"alt_name", -0.141838},
  {"foreign_name", -0.085872},
  {"matched_tokens", 0.639229},
  {"place_full", 0.466744},
  {"street_full", 0.554053},
  {"street_without_type", 0.100508},
  {"house_number_exact", 0.127541},
  {"address_full", 0.741210},
  {"category_place", 0.329269},
  {"population", 0.996188},
  {"popularity", 0.571718},
  {"place_population", 0.526353},
  {"capital", 0.424513},
  {"auxiliary", -0.473931},
  {"name_part", -0.631871},
  {"category_part", -0.242349},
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

constexpr double GetWeight(std::string_view feature)
{
  for (auto const & w : kWeights)
    if (w.m_feature == feature)
      return w.m_weight;
  return 0;
}
constexpr double kFullNameWeight = GetWeight("full_name");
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
  return fullName != FullName::No ? kFullNameWeight : 0.0;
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
