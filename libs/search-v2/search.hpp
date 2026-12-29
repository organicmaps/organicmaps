#pragma once

#include "search-v2/category_set.hpp"
#include "search-v2/decl.hpp"
#include "search-v2/results_aggregator.hpp"
#include "search-v2/samples_generator.hpp"
#include "search-v2/search_result.hpp"
#include "search-v2/search_set.hpp"

#include "geometry/distance_on_sphere.hpp"
#include "geometry/rect2d.hpp"

#include "coding/string_utf8_multilang.hpp"

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace search::v2
{

class SearchContextFile;

/// @return Device, then input display language codes for subtags like "en", skipping unknown languages.
LangsBufferT MakeLangs(std::string const & language, std::string const & deviceLanguage = {});

/** \brief Main search algorithm query processing class.
 */
class Search : public PredicateGen
{
public:
  using PointT = SearchResult::PointT;

  /// The candidates of a type which the cut of a map keeps for the final rank while fewer results are asked, @see
  /// PreResultAggregator.
  static constexpr size_t kMaxCandidates = 256;

  /// The tokens of a query which make whole category names, and the ones of them which name the categories of the
  /// streets, @see SearchContext::m_categoryTokens: they depend on the query and its languages, not on a map.
  struct CategoryTokens
  {
    Tokenizer::TokensMask m_all = 0;
    Tokenizer::TokensMask m_streets = 0;
  };

  /** \brief Input search query parameters set.
   */
  struct Parameters
  {
    /// Current viewport rect [min lon, min lat, max lon, max lat].
    m2::RectD m_rect;
    /// [lon, lat] The point of the proximity and of the distances, the center of m_rect when none: the position
    /// of the user in the viewport, @see search::Processor::GetPivotPoint.
    std::optional<m2::PointD> m_pivot;
    /// [lon, lat] The position of the user, if any: its distance is a signal apart from the one of the viewport.
    std::optional<m2::PointD> m_position;
    /// Input search query string.
    std::string m_query;
    /// Input locale for category matching and name ranking (OSM subtag like "en", "de"). Feature names in all languages
    /// remain searchable. Empty languages mean default names.
    std::string m_language;
    /// Max number of final results of each type (@see SearchResult::m_results),
    /// calculated from intermediate results. Trade-off between speed and response quality.
    /// kMaxCandidates gives every candidate which the cut of the map keeps.
    size_t m_maxResultsNum = 100;
    /// Device display language, preferred before m_language when supplied.
    std::string m_deviceLanguage;
    /// Takes the results whose centers are in m_rect only, like the search of the visible map: the best
    /// m_maxResultsNum are chosen among them.
    bool m_inRectOnly = false;
    /// Takes the POIs of these classifier types and of the types under them only, all of them when empty: a request of
    /// a category. The best m_maxResultsNum are chosen among them, not among the POIs with the category in the name.
    /// All the POIs are taken when the index has none of the types.
    std::vector<uint32_t> m_poiTypes;
    /// The category tokens of the query, when a search of another map has told them, @see GetCategoryTokens: a
    /// caller which searches several maps computes them once.
    std::optional<CategoryTokens> m_categoryTokens;
  };

  /// Construct with search context.
  explicit Search(SearchContextFile & ctx);

  /// Perform search with input parameters.
  SearchResult const & operator()(Parameters const & params);

  /// Runs fn(lane) for the lanes [0, count) at once, the lane 0 on the thread of the caller, and returns when all of
  /// them are done.
  using RunLanesFn = std::function<void(size_t count, std::function<void(size_t)> const & fn)>;
  /// The same search by several lanes at once: this search and its helpers, the searches of the same map with their
  /// own contexts, a thread each. Every lane reads the query for itself, since the sets of the tokens belong to a
  /// context and a context serves one thread. Then the lanes share the samples of the query, by the families of the
  /// samples with common work, and the scoring of the results. The result is the one of this search alone: it takes
  /// the candidates of the lanes in the order of the samples.
  SearchResult const & operator()(Parameters const & params, std::vector<Search *> const & helpers,
                                  RunLanesFn const & runLanes);

  /// @return Display languages set by the last SetLanguage/operator() call.
  LangsBufferT const & GetLanguages() const { return m_langs; }
  /// @return The categories of the locales of the last SetLanguage/operator() call.
  CategoryContext const & GetCategoryContext() const { return m_categoryCtx; }
  /// The tokens of the last query which make whole category names, by their bits, @see
  /// CategoryContext::GetWholeTokens.
  CategoryTokens GetCategoryTokens() const;
  /// Fills the signals of a reading which its parse tells: the tokens, the unconsumed chars, the roles of the tokens,
  /// the kind of the result. A feature which no index has gets them like an indexed one, @see GeocoderV2::AddEdited.
  void SetReadingSignals(Type type, SearchResult::Parse const & parse, RankingSignals & signals) const;

  /** \brief Lets the caller cancel the processing of a query.
   *
   * The cancellable is cancelled asynchronously from a waiting thread and outlives the queries;
   * operator() returns as quick as possible then.
   *
   * @see SearchResult::m_isTerminated.
   */
  void SetCancellable(base::Cancellable const * cancellable) { m_cancellable = cancellable; }

  class DistanceCalculator
  {
  public:
    virtual ~DistanceCalculator() = default;

    virtual void SetViewport(m2::RectD const & viewport, m2::PointD const & pivot,
                             std::optional<m2::PointD> const & position)
    {
      m_viewport = viewport;
      m_viewportRadius = static_cast<float>(
          ms::DistanceOnEarth(viewport.minY(), viewport.minX(), viewport.maxY(), viewport.maxX()) / 2);
      m_pivot = pivot;
      m_position = position;
    }
    /// Restore the viewport distance anchors. Called before every sample:
    /// place-bearing samples re-anchor distances to their matched places
    /// (@see SetAfterIsect), and the anchors must never leak
    /// into the following samples' rankings.
    virtual void StartSample() {}
    virtual void SetAfterIsect(SearchSetPtr const & place) = 0;

    virtual uint32_t GetFastDistance(Type type, idset::IdValue<uint32_t> id) const = 0;

  public:
    m2::RectD m_viewport;
    /// @see RankingSignals::m_viewportRadius.
    float m_viewportRadius = 0;
    /// @see Parameters::m_pivot.
    m2::PointD m_pivot;
    /// @see Parameters::m_position.
    std::optional<m2::PointD> m_position;
  };

  /// The features which the tokens of one predicate of a parse name together: the places with the borrowed ones of
  /// the World map among them, or the streets.
  struct ParseIds
  {
    FinalSet::Data m_ids;
    FinalSet::Data m_world;
  };

protected:
  std::unique_ptr<DistanceCalculator> m_distanceCalc;
  SearchContextFile & m_ctx;

  /// @name Cache of the features of the parses of the last query by the predicate and its tokens: the results of
  /// the query ask for them again and again. Reset with the query.
  /// @{
  std::map<std::pair<PredicateT, Tokenizer::TokensMask>, ParseIds> m_parseIds;
  /// @}

  /// @return The loaded set of a predicate of a token of the last query, @see SamplesGenerator::GetTokenSet.
  SearchSetPtr GetTokenSet(size_t tokenIdx, PredicateT predicate) const
  {
    return m_samplesGenerator.GetTokenSet(tokenIdx, predicate);
  }

  SearchSetPtr Intersect(SearchSetPtr const & a, SearchSetPtr const & b) const;
  virtual SearchSetPtr IntersectImpl(SearchSetPtr const & a, SearchSetPtr const & b) const = 0;
  virtual void FilterImpl(SearchSetPtr & ptr) = 0;
  /// The POIs which the index has of Parameters::m_poiTypes, sorted.
  virtual FinalSet::Data GetTypePois(std::vector<uint32_t> const & types) const = 0;
  /// The street of the parse by which a match takes a house without a street as the house of a street nearby, @see
  /// StreetsAround: the name signals of the house need it.
  virtual StreetID GetNearbyStreet(SearchResult::PreResult::Match const & /* match */,
                                   SearchResult::Parse const & /* parse */, PoiID /* id */)
  {
    return kInvalidStreetID;
  }

private:
  /// The set which a join of a and b makes in the samples of a query, b is null for a refined a. The samples share
  /// the sets of their tokens, so the same join repeats in many of them. A join keeps its sets: their addresses are
  /// its key and must not be reused by other sets during the query.
  struct Join
  {
    SearchSetPtr m_a, m_b, m_result;
  };
  using JoinKey = std::pair<SearchSet const *, SearchSet const *>;
  struct JoinKeyHash
  {
    size_t operator()(JoinKey const & key) const
    {
      std::hash<SearchSet const *> const hash;
      return hash(key.first) * 31 + hash(key.second);
    }
  };
  using Joins = std::unordered_map<JoinKey, Join, JoinKeyHash>;

  template <class FnT>
  static SearchSetPtr const & GetJoin(Joins & joins, SearchSetPtr const & a, SearchSetPtr const & b, FnT && join);

  /// A candidate which a sample gives to the cut of the results, @see SearchResult::PreResult.
  struct SampleCandidate
  {
    SearchResult::CommonID m_id;
    uint32_t m_cellDistance;
    float m_preScore;
    idset::Errors m_errors;
    uint8_t m_errorsCount;
    uint8_t m_houseGap;
    Type m_type;
  };
  /// A sample which gave candidates in a lane: the ones of m_laneCandidates from m_begin to the next sample.
  struct LaneSample
  {
    /// The index of the sample in the order of the query.
    size_t m_index;
    size_t m_begin;
    int8_t m_hnIndex;
    SearchResult::Parse m_parse;
  };
  /// The candidate of the cut with the reading of its sample.
  static SearchResult::PreResult MakePreResult(SampleCandidate const & candidate, uint32_t parseIdx, int8_t hnIndex);
  /// The samples of a query by their families, the heaviest family first, @see SamplesGenerator::GetFamily: a lane
  /// takes a family whole, so its context and its joins keep what the samples of the family share.
  using SampleFamilies = std::vector<std::vector<size_t>>;

  void Clear();
  /// Reads the query: its tokens, their sets and its samples.
  /// @return false when there is nothing to process: the query has no tokens, or the search is cancelled.
  bool Prepare(Parameters const & params);
  SampleFamilies GetSampleFamilies() const;
  /// Processes the families which the lane takes of the next ones, one at a time.
  /// @return false If search was cancelled.
  bool ProcessSamples(SampleFamilies const & families, std::atomic<size_t> & next);
  /// Gives the candidates of the lanes to the cut in the order of the samples, like one search does.
  void AddLaneCandidates(std::vector<Search *> const & lanes);
  /// Fills the signals of the final rank of a result by one match of it, @see RankingSignals.
  /// @param[in] parse  The reading of the match, @see SearchResult::GetPlaceReading.
  /// @param[in] cutSize  The size of the words after the tokens which the address of the result has.
  void SetSignals(Type type, SearchResult::PreResult::Match const & match, SearchResult::Parse const & parse,
                  size_t cutSize, SearchResult::Item & item) const;

  /// @param[in] index  The index of the sample in the order of the query.
  /// @return false If search was cancelled.
  template <class TFilter>
  bool ProcessSample(size_t index, std::vector<SearchSetPtr> const & sample, TFilter && filter, int8_t hnIndex,
                     SearchResult::Parse const & parse);

  /// Finalizes and ranks the aggregated candidates, keeping the best \a maxCount of each type. The lanes make the
  /// results of the candidates together.
  void MakeResults(size_t maxCount, std::vector<Search *> const & lanes, RunLanesFn const & runLanes);
  /// Makes the results of the candidates of a search which the lane takes of the next ones, one at a time: by the
  /// context of the lane, into the result of that search.
  void MakeItems(PreResultAggregator const & candidates, std::atomic<size_t> & next, SearchResult & result);
  template <class Item>
  void MakeItem(Type type, SearchResult::PreResult const & pre, SearchResult const & result, Item & data);

  void SetLanguage(std::string const & language, std::string const & deviceLanguage);

  /// The joins of the query: the merges of the sets of one predicate, the refined sets, the joins of a sample
  /// after the filter, and the joins of the holders of a postcode with the named set of their type and with the
  /// street of a POI.
  Joins m_merges, m_refines, m_steps, m_postcodeJoins;

  SearchResult m_result;
  SamplesGenerator m_samplesGenerator;
  PreResultAggregator m_resultsAgg;

  /// The POIs of Parameters::m_poiTypes, none when all of them are taken.
  std::optional<FinalSet::Data> m_typePois;

  /// The candidates of the samples which the search has processed as a lane, @see AddLaneCandidates. A search
  /// without lanes gives its candidates to the cut right away.
  bool m_isLane = false;
  std::vector<LaneSample> m_laneSamples;
  std::vector<SampleCandidate> m_laneCandidates;

  /// Display languages priority, resolved from the device and input languages.
  LangsBufferT m_langs;
  CategoryContext m_categoryCtx;
  bool m_inRectOnly = false;
};

}  // namespace search::v2
