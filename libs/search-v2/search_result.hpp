#pragma once

#include "search-v2/decl.hpp"
#include "search-v2/ids_set.hpp"
#include "search-v2/ranking_signals.hpp"
#include "search-v2/types.hpp"

#include "geometry/point2d.hpp"

#include <array>
#include <limits>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

namespace search::v2
{

class SearchContext;
class Tokens;

/** \brief %Search result class.
 */
struct SearchResult
{
  using PointT = m2::PointD;
  using CommonID = uint32_t;

  using FullName = v2::FullName;

  /** \brief Intermediate result class.
   *
   * Defines a result before filtering and ranking.
   */
  struct PreResult
  {
    /// Main object ID, local to the result's type and persistent in this data snapshot.
    CommonID m_id;

    /// Distance to the nearest ranking anchor in meters, @see Search::DistanceCalculator::GetFastDistance.
    uint32_t m_cellDistance;

    static uint32_t constexpr kNoParse = std::numeric_limits<uint32_t>::max();

    /// A sample which gave the result: one reading of the query. The final rank reads the signals of one reading,
    /// never the errors of a sample with the names of another.
    struct Match
    {
      /// Index in SearchResult::m_parses.
      uint32_t m_parse = kNoParse;
      /// The errors which the matched tokens made, without the unconsumed query chars, by their kinds: the
      /// typos, the places nearby and the structural ones.
      idset::Errors m_errors;
      /// The errors with the unconsumed chars, @see RankingSignals::m_unconsumed: for the core.
      uint8_t m_errorsCount = 0;
      /// House-number token index in the input query, or -1.
      int8_t m_hnIndex = -1;
      /// The gap of a house which stands in for a missing number, @see RankingSignals::m_houseGap; 0 for the other
      /// matches.
      uint8_t m_houseGap = 0;
      /// The final rank which the signals known before the names give, @see RankingSignals::GetPreScore.
      float m_preScore = 0;
    };

    /// The distinct readings of the result with the best pre-scores, the best one first: the final rank scores
    /// each of them, and the result takes the best one.
    static size_t constexpr kMaxMatches = 4;
    std::array<Match, kMaxMatches> m_matches;
    uint8_t m_matchesCount = 0;
    /// The full name by the reading which names the result the most, when the cut of the candidates has asked for
    /// it: reading the names of every candidate costs too much, @see PreResultAggregator. The volcano "Эльбрус" of
    /// "гора эльбрус" is a mountain of "Эльбрусский район" too, a reading without a name of the same pre-score.
    std::optional<FullName> m_fullName;

    Match const & GetBest() const { return m_matches[0]; }
    /// The score of the cut: the best pre-score, with the full name when it is read. The most which the final rank
    /// of a reading gets of both.
    double GetCutScore() const;
    /// Takes the readings of another candidate of the same id.
    void Merge(PreResult const & rhs);

    /// @name Used to filter duplicating results.
    /// @{
    bool operator<(PreResult const & rhs) const { return m_id < rhs.m_id; }
    bool operator==(PreResult const & rhs) const { return (m_id == rhs.m_id); }
    /// @}

    /// Compare by the score of the cut. Less is better.
    bool Compare(PreResult const & rhs) const;
  };

  /** \brief Base result item class.
   */
  struct Item
  {
    /// Main object ID, local to the result's type and persistent in this data snapshot.
    CommonID m_id;

    /// Result's [lon, lat] coordinates.
    PointT m_center;
    /// Result's name (may be empty).
    std::string m_name;

    /// Distance to the viewport center in meters.
    double m_distance;

    /// The final rank of the result among the results of any map: the score of its signals, @see
    /// RankingSignals::GetScore (greater is better).
    double m_relevance;
    /// The errors of the reading of the final rank with its unconsumed tokens (less is better).
    uint8_t m_errorsCount = 0;
    /// The match which gives the final rank, @see PreResult::Match: its errors and its index in
    /// SearchResult::m_parses.
    idset::Errors m_matchErrors;
    uint32_t m_parse = 0;
    /// The signals of the final rank.
    RankingSignals m_signals;

    /// A kept reading of the result: its index in SearchResult::m_parses, the chars of the query which it leaves
    /// out, @see RankingSignals::m_unconsumed, and if it takes the others as they are: no typos, and no house without
    /// the building part numbers of the query, @see hn::kPartMatch, "33" of "33 50670".
    struct Reading
    {
      uint32_t m_parse;
      uint16_t m_unconsumed;
      bool m_exact;
    };
    /// Every kept reading, the one of the final rank too: the others tell which parts of the query the result takes,
    /// not its rank.
    std::array<Reading, PreResult::kMaxMatches> m_readings;
    uint8_t m_readingsCount = 0;
    /// A house which the reading of the final rank finds by its number while it leaves out a postcode only, @see
    /// IsWithoutPostcode; not a house which stands in for a missing number.
    bool m_withoutPostcode = false;
    /// The house without the building of the query, next to the other buildings of it: "16" of "16 к2" when there are
    /// "16 к1" and "16 к3", @see hn::kPartMatch.
    bool m_withoutBuilding = false;

    void SetDistanceTo(PointT const & pt);

    /** Compare this result with rhs by the final rank. Less is better.
     *  @return {-1, 0, 1} <--> {less, equal, greater}
     */
    int Compare(Item const & rhs) const;
  };

  /** \brief %POI result class (including addresses).
   */
  struct Poi : public Item
  {
    /// Result's house number (may be empty).
    std::string m_houseNum;
    /// Result's street name (may be empty) and its id (kInvalidStreetID if none).
    std::string m_streetName;
    StreetID m_streetID = kInvalidStreetID;

    std::string GetNameAsAddress() const
    {
      if (m_houseNum.empty())
        return m_streetName;
      if (m_streetName.empty())
        return m_houseNum;
      return m_houseNum + " " + m_streetName;
    }

    /// The signals which the names give to a match of the result, @see PreResult::Match.
    void Calc(PreResult::Match const & match, std::vector<PredicateT> const & parse, SearchContext const & ctx);
  };

  /** \brief %Street result class.
   */
  struct Street : public Item
  {
    /// The signals which the names give to a match of the result, @see PreResult::Match.
    void Calc(PreResult::Match const & match, std::vector<PredicateT> const & parse, SearchContext const & ctx);
  };

  /** \brief %Place (city, village, state, etc) result class.
   */
  struct Place : public Item
  {
    /// The signals which the names give to a match of the result, @see PreResult::Match.
    void Calc(PreResult::Match const & match, std::vector<PredicateT> const & parse, SearchContext const & ctx);
  };

  /** Results tuple.
   *  Entries should be declared in the same order as in Type enum.
   *  @see Type
   */
  using ResultTupleT = std::tuple<std::vector<Poi>, std::vector<Street>, std::vector<Place>>;
  static constexpr size_t COUNT = std::tuple_size<ResultTupleT>::value;

  /// Results object instance.
  ResultTupleT m_results;

  /** \brief Results iterator adapter class to iterate through results tuple.
   *
   * Iteration goes from best to worse relevance, similar as a priority_queue.
   *
   * @see Item::m_relevance @see m_results
   */
  class Iterator
  {
    SearchResult const & m_parent;
    size_t m_ind[COUNT] = {};

  public:
    Type m_type = Type::POI;

    /// Initialize iterator with results.
    explicit Iterator(SearchResult const & parent) : m_parent(parent) {}

    /// @return true if iterator reached the end.
    bool IsEnd() const;
    /// @return current item and moves to the next item.
    Item const & Next();
  };

  /// The predicate of every query token in the sample which gave a result;
  /// PredicateT::COUNT for a token which the sample left out.
  using Parse = std::vector<PredicateT>;
  std::vector<Parse> m_parses;

  /// @return The parse of the match which gives the final rank of the result.
  Parse const & GetParse(Item const & item) const { return m_parses[item.m_parse]; }
  /// The query tokens by their roles in a reading of a result: its name (@see GetNameTokens), its category, its
  /// places, its street, its house number, its postcode.
  struct Roles
  {
    uint8_t m_name = 0;
    uint8_t m_category = 0;
    uint8_t m_place = 0;
    uint8_t m_street = 0;
    uint8_t m_house = 0;
    uint8_t m_postcode = 0;
    /// The rank of the sample: the squares of the runs of the tokens of one role, summed: the name, the places,
    /// the street and so on. A reading of fewer parts in a row ranks more: "name name name" more than "house street
    /// place", "street street name" more than "street name street".
    uint8_t m_runs = 0;
    /// A house number next to a token of the street.
    bool m_houseByStreet = false;
  };
  static Roles GetRoles(Parse const & parse, Type type);
  /// @return A bit for every token which the parse takes for a name of a result of the type, not for its
  /// category, its house number or the state of a place.
  static uint32_t GetNameTokens(Parse const & parse, Type type);
  /// @return The name tokens of the reading when all of them make whole category names, else 0: the cafe "Hotel" of
  /// "hotel" is named by a category, "Western Province" and "Al Rawda School" by names with category words. An article
  /// is a word of a name here: "la boucherie" names the butcher "La Boucherie du Jour", "hotel le" the "Hotel Le
  /// Jolie", while it matches no word of the name with the category words (@see GetCategoryWordsOfName).
  /// @param[in] categoryTokens  The tokens which make whole category names, @see CategoryContext::GetWholeTokens.
  static uint8_t GetNameCategoryTokens(Parse const & parse, Type type, uint32_t categoryTokens);
  /// @return The reading of a place by its names: the tokens of a run of places which no name of the place has name
  /// a place which holds it, they are the tokens of its holder like the state ones, @see GetNameTokens. "kuzey
  /// lefkoşa" of the capital Lefkoşa is its name and a part of the name of Kuzey Lefkoşa, which holds it.
  static Parse GetPlaceReading(SearchContext const & ctx, CommonID id, Parse parse);
  /// @return true if the parse takes equal tokens of the query for a name of a result of the type.
  static bool HasRepeatedNameTokens(SearchContext const & ctx, Parse const & parse, Type type);
  /// @return true if a name of the feature has every name token of the parse, each of them in a token of its
  /// own: "New York" has not the four of "new york new york". Reads the names.
  static bool HasNameTokens(SearchContext const & ctx, Type type, CommonID id, Parse const & nameParse);
  /// @return How the name tokens of the parse cover a name of the feature. Reads its names, and not the
  /// aliases which the relevance takes too, like an operator: they cost a read of the metadata.
  /// @param[in] withoutTypes  The name of a street goes without its street type too, like the name of a street result,
  /// @see RankingSignals::m_nameWithoutType; the street of an address has a signal of it apart.
  static FullName GetFullName(SearchContext const & ctx, Type type, CommonID id, Parse const & nameParse,
                              bool withoutTypes = false);
  /// The same for one name: the one of a feature which the index has not, like an edited one.
  static FullName GetFullName(SearchContext const & ctx, Type type, Parse const & nameParse, std::string const & name);
  /// @return How the name tokens of the parse, which are the whole query, are in the name, which has more words: a
  /// run of its words or one word of it, @see RankingSignals::m_queryInName.
  static QueryInName GetQueryInName(SearchContext const & ctx, Type type, Parse const & nameParse,
                                    std::string const & name);
  /// @return true if the sample of the result took all the query tokens.
  bool IsComplete(Item const & item) const;
  /// @return The chars of the query tokens which the parse leaves out. A left out token which is not a word of the
  /// query does not count: a stop word, an article, a street type next to a name, a letter after a hyphen or an
  /// apostrophe ("пр-т", "МакДональд'с"). The words after the first Tokenizer::kMaxTokens are left out by every parse.
  static size_t GetUnconsumedSize(SearchContext const & ctx, Parse const & parse);
  /// @return true if the parse leaves out something of the query, @see GetUnconsumedSize, and that is a postcode only:
  /// a wrong one or one which the map does not have. A number right before the house number is no postcode but a part
  /// of it: "184" of "184-08".
  /// @param[in] cutTokens  The words after the tokens which the result takes, @see SearchContext::GetAddressCutTokens.
  static bool IsWithoutPostcode(SearchContext const & ctx, Parse const & parse, uint32_t cutTokens);

  /// The words of a name which the tokens of the mask match, with typos, and all its words but the stop words and the
  /// street types of a street: "ленина" has the whole "улица Ленина", @see RankingSignals::Part. A name which the
  /// tokens begin word for word while its word is typed has all its words: the others are still to come.
  struct NamePart
  {
    size_t m_matched = 0;
    size_t m_words = 0;

    /// @return true if the query has a bigger share of the name.
    bool IsBetter(NamePart const & rhs) const { return m_matched * rhs.m_words > rhs.m_matched * m_words; }
  };
  /// @param[in] mask  The query tokens by their bits, @see Tokenizer::TokensMask.
  static NamePart GetNamePart(SearchContext const & ctx, Type type, std::string const & name, uint32_t mask);
  /// The same with the tokens of the name, for a caller which has them.
  static NamePart GetNamePart(SearchContext const & ctx, Type type, std::string const & name, Tokens const & tokens,
                              uint32_t mask);

  /// The point of the distances, @see Search::Parameters::m_pivot.
  PointT m_pivot;

  /// true, if current search query was terminated.
  bool m_isTerminated = false;

  void Clear();
};

}  // namespace search::v2
