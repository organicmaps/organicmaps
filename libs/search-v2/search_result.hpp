#pragma once

#include "search-v2/decl.hpp"
#include "search-v2/ids_set.hpp"
#include "search-v2/types.hpp"

#include "geometry/point2d.hpp"

#include <limits>
#include <optional>
#include <tuple>
#include <vector>

namespace search::v2
{

class SearchContext;

/** \brief %Search result class.
 */
struct SearchResult
{
  using PointT = m2::PointD;
  using CommonID = uint32_t;

  /// How the query names a result with a whole name of it: by the tokens which the parse of the
  /// result takes for its name, and these may be all the tokens of the query.
  enum class FullName : uint8_t
  {
    No,
    OfParse,
    OfQuery
  };
  /// A full name is above any rank of a sample: a result named in full goes before the results of as many
  /// errors which are not, and a name of the whole query before a name of a part of it,
  /// @see Item::UpdateRelevance.
  static constexpr uint64_t kFullNameBonus = uint64_t{1} << 33;
  static uint64_t GetFullNameBonus(FullName fullName) { return kFullNameBonus * static_cast<uint64_t>(fullName); }

  /** \brief Intermediate result class.
   *
   * Defines a result before filtering and ranking.
   */
  struct PreResult
  {
    /// Main object ID, local to the result's type and persistent in this data snapshot.
    CommonID m_id;

    /// Sample's score, @see SamplesGenerator::GetSampleRank.
    uint32_t m_relevance;
    /// Distance to the nearest ranking anchor in meters, @see Search::DistanceCalculator::GetFastDistance.
    uint32_t m_cellDistance;

    uint8_t m_errorsCount;

    /// House-number token index in the input query, or -1; used for matched-token scoring.
    int8_t m_hnIndex;

    /// The part of m_errorsCount which the matched tokens made, without the unconsumed query chars, by the
    /// kinds of the errors: the typos, the places nearby and the structural ones.
    idset::Errors m_matchErrors;
    /// Index in SearchResult::m_parses.
    uint32_t m_parse = 0;
    /// The parse with the same errors which gives the most tokens to the result itself, with their number:
    /// "golden gate bridge" is the name of a POI rather than a POI "bridge" near the street.
    uint32_t m_nameParse = 0;
    uint8_t m_ownTokens = 0;
    /// The parse which takes every query token, with the fewest errors and then the most own tokens, if there
    /// is one: a structural penalty of a complete parse may equal a left out token of another,
    /// "feynman street 1 unit 1".
    uint32_t m_fullParse = kNoParse;
    idset::Errors m_fullMatchErrors;
    uint8_t m_fullOwnTokens = 0;
    /// The query is a category and the result is of it: every token of the sample is a word of a category
    /// name of the query locales. Such results go by the distance, whatever their names are: "ice cream" is
    /// the nearest ice cream shop, not the far one named "Ice Cream". The sample of the category stands for
    /// the result among the samples of the same errors, @see operator<.
    bool m_pureCategory = false;
    /// The full name by m_nameParse, when the cut of the candidates has asked for it: reading the names
    /// of every candidate costs too much.
    std::optional<FullName> m_fullName;

    static uint32_t constexpr kNoParse = std::numeric_limits<uint32_t>::max();

    /// @name Used to filter duplicating results.
    /// @{
    bool operator<(PreResult const & rhs) const;
    bool operator==(PreResult const & rhs) const { return (m_id == rhs.m_id); }
    /// @}

    /// Compare by relevance. Less is better. The relevance is the one of the sample with the full name,
    /// if it is known, as in the final relevance: a candidate named in full is not cut by its distance.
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

    /// Final integrated score (greater is better).
    double m_relevance;
    /// Accumulated number of errors during matching (less is better).
    uint8_t m_errorsCount = 0;
    /// The part of m_errorsCount which the matched tokens made, without the unconsumed query chars, by the
    /// kinds of the errors, @see PreResult.
    idset::Errors m_matchErrors;
    /// Indexes in SearchResult::m_parses, @see PreResult.
    uint32_t m_parse = 0;
    uint32_t m_nameParse = 0;
    uint32_t m_fullParse = PreResult::kNoParse;
    idset::Errors m_fullMatchErrors;

    void SetDistanceTo(PointT const & pt);

    void UpdateRelevance(uint8_t matchedCount, uint32_t rank, FullName fullName = FullName::No);

    /** Compare this result with rhs. Less is better.
     *  @return {-1, 0, 1} <--> {less, equal, greater}
     */
    int Compare(Item const & rhs) const;

    /** Score function to rank results from different regions (greater is better).
     *  @todo Ranking should be refactored.
     *  @see Compare
     */
    double GetFinalScore() const { return m_relevance - 1.0E8 * m_errorsCount; }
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

    /// @param[in] nameParse  The parse which names the result best, @see PreResult::m_nameParse.
    void Calc(PreResult const & pre, std::vector<PredicateT> const & nameParse, SearchContext const & ctx);
  };

  /** \brief %Street result class.
   */
  struct Street : public Item
  {
    /// @param[in] nameParse  The parse which names the result best, @see PreResult::m_nameParse.
    void Calc(PreResult const & pre, std::vector<PredicateT> const & nameParse, SearchContext const & ctx);
  };

  /** \brief %Place (city, village, state, etc) result class.
   */
  struct Place : public Item
  {
    /// @param[in] nameParse  The parse which names the result best, @see PreResult::m_nameParse.
    void Calc(PreResult const & pre, std::vector<PredicateT> const & nameParse, SearchContext const & ctx);

    FullName m_fullName = FullName::No;
  };

  /// Of a city and a state which the query names alike, in full and with as many errors, the city goes first:
  /// "Istanbul", "Moscow" and "Tehran" are the cities, not their states of about as many people. Only the best
  /// city of the name goes up, right before the best state of the name.
  static void PutCitiesBeforeStates(std::vector<Place> & places, SearchContext const & ctx);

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

  Parse const & GetParse(Item const & item) const { return m_parses[item.m_parse]; }
  Parse const & GetNameParse(Item const & item) const { return m_parses[item.m_nameParse]; }
  /// @return The parse which takes every query token, @see PreResult::m_fullParse.
  Parse const * GetFullParse(Item const & item) const
  {
    return item.m_fullParse == PreResult::kNoParse ? nullptr : &m_parses[item.m_fullParse];
  }
  /// @return The number of the tokens which name a result of the type itself: a place by its places, else by
  /// its states, @see GetNameTokens.
  static uint8_t GetOwnTokens(Parse const & parse, Type type);
  /// @return A bit for every token which the parse takes for a name of a result of the type, not for its
  /// category, its house number or the state of a place.
  static uint32_t GetNameTokens(Parse const & parse, Type type);
  /// @return true if the parse takes equal tokens of the query for a name of a result of the type.
  static bool HasRepeatedNameTokens(SearchContext const & ctx, Parse const & parse, Type type);
  /// @return true if a name of the feature has every name token of the parse, each of them in a token of its
  /// own: "New York" has not the four of "new york new york". Reads the names.
  static bool HasNameTokens(SearchContext const & ctx, Type type, CommonID id, Parse const & nameParse);
  /// @return How the name tokens of the parse cover a name of the feature. Reads its names, and not the
  /// aliases which the relevance takes too, like an operator: they cost a read of the metadata.
  static FullName GetFullName(SearchContext const & ctx, Type type, CommonID id, Parse const & nameParse);
  /// @return true if the sample of the result took all the query tokens.
  bool IsComplete(Item const & item) const;

  /// The point of the distances, @see Search::Parameters::m_pivot.
  PointT m_pivot;

  /// true, if current search query was terminated.
  bool m_isTerminated = false;

  void Clear();
};

}  // namespace search::v2
