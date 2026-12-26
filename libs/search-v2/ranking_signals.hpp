#pragma once

#include "search-v2/decl.hpp"
#include "search-v2/ids_set.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace search::v2
{
/// How the query names a result with a whole name of it: by the tokens which the parse of the
/// result takes for its name, and these may be all the tokens of the query.
enum class FullName : uint8_t
{
  No,
  OfParse,
  OfQuery
};

/// How the whole query is in a longer name of a result: its one token is a word of the name, or its tokens, two or
/// more, are a run of the words of the name.
enum class QueryInName : uint8_t
{
  No,
  Word,
  Run
};

/// The signals of a result, taken where the result is matched (@see Search::MakeResults), and its final rank:
/// a linear model of the features which the signals give, with the weights fitted by
/// search_quality/scoring_model_v2.py on the lists of search_benchmark_tool --signals.
struct RankingSignals
{
  /// The features of the signals by their names: the model takes the ones with a weight, the fit may try the others.
  static size_t GetFeaturesCount();
  static std::string_view GetFeatureName(size_t feature);
  double GetFeature(size_t feature) const;

  /// @return The final rank: greater is better.
  double GetScore() const;
  /// @return The part of the final rank which the signals known before the names of the result are read give: the
  /// errors, the left out chars, the roles of the tokens, the kind and the distances, @see PreResult::m_preScore.
  double GetPreScore() const;
  /// @return The part of the final rank which a full name gives at most, of the whole query: the cut of the candidates
  /// reads it for the ones which it is going to drop, @see PreResultAggregator.
  static double GetFullNameScore(FullName fullName);

  /// The distances to the center of the viewport and to the position of the user, in meters: the distance features
  /// share them, @see kViewportShare.
  float m_viewportDistance = 0;
  float m_positionDistance = 0;
  /// The half of the diagonal of the viewport, in meters: the scale of the nearness by the zoom, @see GetNearness.
  float m_viewportRadius = 0;
  bool m_hasPosition : 1 = false;
  /// The query chars which the parse leaves out, @see SearchResult::GetUnconsumedSize: not of an article, a house word
  /// or a street type, which the parse may go without.
  uint16_t m_unconsumed = 0;
  /// The chars of the tokens of the query and of the words after them, @see Tokenizer::GetSize: of the articles, the
  /// house words and the street types too, @see GetReadShare. Set with m_unconsumed, @see Search::SetReadingSignals.
  uint16_t m_querySize = 0;
  /// The errors of the match by their kinds: the typos, the places nearby and the structural ones.
  idset::Errors m_errors;
  /// The query tokens and the ones which match a name or the address of the result. A whole category word of the
  /// query matches a name only when the reading takes it for the name with another word: "hotel" of "hotel malher" in
  /// "Grand Hôtel Malher", @see m_nameCategoryTokens.
  uint8_t m_tokens = 0;
  uint8_t m_matchedTokens = 0;
  /// The query tokens by their roles in the reading of the result, @see SearchResult::GetRoles: its name, its
  /// category, the street of its address. The tokens of its places, its house number and its postcode tell the rank
  /// by what they name, @see m_placeFull, m_exactHouseNumber, and by the rank of the sample.
  uint8_t m_nameTokens : 4 = 0;
  uint8_t m_categoryTokens : 4 = 0;
  uint8_t m_streetTokens : 4 = 0;
  /// The rank of the sample of the reading, @see SearchResult::Roles::m_runs, and a house number next to its street.
  uint8_t m_sampleRank = 0;
  bool m_houseByStreet : 1 = false;
  /// The name tokens of the reading when all of them make whole category names: "hotel" names the cafe "Hotel" and
  /// asks for hotels, while "place" is a part of "Place of Worship" only and "western province" is a name, @see
  /// SearchResult::GetNameCategoryTokens.
  uint8_t m_nameCategoryTokens : 4 = 0;
  /// The population of the feature by its rank, @see feature::PopulationToRank, and its popularity.
  uint8_t m_population = 0;
  uint8_t m_popularity = 0;
  /// The admin level of a capital, 0 for the other results.
  uint8_t m_capital = 0;
  /// A POI, a street or a place.
  uint8_t m_type : 2 = POI;
  /// How the name tokens of the reading name the result: a whole name, @see FullName, and how their words begin a
  /// name, @see NameStart.
  FullName m_fullName : 2 = FullName::No;
  NameStart m_nameStart : 2 = NameStart::No;
  /// The whole query of two tokens or more is a run of the words of a longer name, word for word, at its start or
  /// inside it: "bad neustadt" of the town "Bad Neustadt an der Saale", "notre dame de paris" of "Cathédrale Notre-Dame
  /// de Paris", while the reading of "Bad" in its place Neustadt splits it. The words of the run are the name tokens
  /// of the reading and its place tokens which name places of the result in full: "bodyhit paris" begins "Bodyhit Paris
  /// 5 Jussieu" in the reading of a "Bodyhit" of the city Paris too, which a branch named "Bodyhit" there has. One
  /// token is no run, "ut" begins a word of every "Korea Utara": it is a word of the name, which counts for a POI
  /// within a walk only, "depot" of the post office "Mail Depot" and "malabia" of the subway station "Malabia -
  /// Osvaldo Pugliese" around the corner. A whole name is FullName::OfQuery, and the features take the results
  /// without it.
  QueryInName m_queryInName : 2 = QueryInName::No;
  /// The full name or the start of a name is an alt name of the result, a name of today too: "Notre-Dame de Paris" of
  /// the cathedral "Cathédrale Notre-Dame de Paris".
  bool m_altName : 1 = false;
  /// A name of another language than the ones of the user (and not the default, the international or the English
  /// one) names the result more than its other names do: by more tokens of the query, or as a full name or a start of
  /// one. The names are matched in every language, so "ut" finds "Korea Utara", the Indonesian name of North Korea,
  /// which a user of another language hardly means.
  bool m_foreignName : 1 = false;
  /// The full name or the start of a name is the name of a street without its street type, which the query has not:
  /// "santa fe" of "Avenida Santa Fe", "red lion" of "Red Lion Street".
  bool m_nameWithoutType : 1 = false;
  /// The house number is the one of the query ("14", not "14 литА").
  bool m_exactHouseNumber : 1 = false;
  /// The place tokens which name places of the result in full, and the most of the populations of the places which
  /// they name: the airports of Istanbul.
  uint8_t m_placeFull : 4 = 0;
  uint8_t m_placePopulation = 0;
  /// And the most of the popularities of the places which they name, @see m_popularity.
  uint8_t m_placePopularity = 0;
  /// The street tokens name the street of the result in full, and without its street type ("ленина" of "улица
  /// Ленина").
  bool m_streetFull : 1 = false;
  bool m_streetWithoutType : 1 = false;
  /// The address of a house in full: its street, or its nearest place when it has no street, and its number.
  bool m_addressFull : 1 = false;
  /// The gap between the house number of the query and the one of a house which stands in for it, @see hn::Gap, 0 for
  /// the other results and for a street which the query does not name in full. The reading of such a house leaves the
  /// number out, @see m_unconsumed.
  uint8_t m_houseGap = 0;
  /// The reading is the category of a POI in its places which the query names in full: "Istanbul airport", "cafe
  /// лермонтов" of the cafes of the town Лермонтов.
  bool m_categoryPlace : 1 = false;
  /// A POI which serves another feature, and the query names no category, @see SearchContext::IsAuxiliaryPoi.
  bool m_auxiliary : 1 = false;
  /// The words of the result have every word of the query, like the string of the result which the user sees: its
  /// names, its address and the names of the places which hold it, @see SearchResult::Poi::Calc. A place which holds
  /// it by the geometry only is no word of it: "moreno" of the neighbourhood "Barrio Mariano Moreno" around the house
  /// 800 of "Avenida Belgrano" in Avellaneda.
  bool m_queryInResult : 1 = false;
  /// The words of the names of a kind which the reading matches, the ones which the query has and all of them, @see
  /// SearchResult::GetNamePart: "park" has a third of "Heide Park Resort", "tap" a half of "Water Tap".
  struct Part
  {
    void Add(size_t matched, size_t words);
    /// @return The share of the words which the query has not, 0 without a name.
    double GetMissing() const;

    uint8_t m_matched : 4 = 0;
    uint8_t m_words : 4 = 0;
  };
  /// Of the name of the result and of its category: "b y" of the POI "A B" of the category "X Y" has a half of both
  /// names.
  Part m_namePart;
  Part m_categoryPart;
};

std::string DebugPrint(FullName fullName);
std::string DebugPrint(QueryInName queryInName);
std::string DebugPrint(RankingSignals const & signals);
}  // namespace search::v2
