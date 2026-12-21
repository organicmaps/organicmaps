#pragma once

#include "search/geocoder.hpp"
#include "search/geocoder_locality.hpp"
#include "search/mode.hpp"
#include "search/search_params.hpp"
#include "search/token_range.hpp"

#include "search-v2/search.hpp"
#include "search-v2/world_places.hpp"

#include "indexer/feature_decl.hpp"
#include "indexer/mwm_set.hpp"

#include "geometry/point2d.hpp"
#include "geometry/rect2d.hpp"

#include "base/cancellable.hpp"
#include "base/thread_pool_delayed.hpp"

#include <atomic>
#include <cstddef>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

class DataSource;

namespace storage
{
class CountryInfoGetter;
}  // namespace storage

namespace search
{
class PreRanker;
class Ranker;
struct PreRankingInfo;

// The tokens of the processor for every token of the v2 tokenizer, which drops its own stop words.
struct TokensMap
{
  TokensMap(v2::Tokenizer const & tokenizer, QueryParams const & params);

  // An abbreviation joined by "&" is several tokens of the processor, "s" and "t" of "s&t", @see
  // SplitUniStringWithAbbreviations. Empty for a token which the processor does not have.
  std::vector<TokenRange> m_processor;
  // The processor tokens which v2 dropped as stop words: not the words after its last token, which a long query
  // has, @see v2::Tokenizer::GetCutTokens.
  std::vector<bool> m_dropped;
};

// The range of the processor tokens which took one of the predicates, with the stop words which v2 dropped
// after them: "Большой проспект В. О." is the whole name of a street.
TokenRange GetRange(v2::SearchResult::Parse const & parse, TokensMap const & tokens,
                    std::initializer_list<v2::PredicateT> predicates);

// The geocoder of the maps with the search v2 index (MwmValue::HasSearchV2Index), the v1 Geocoder
// serves the maps with the v1 one. The v2 search of a map gives the candidates of a query to the
// pre-ranker with what the ranker needs to know about their matches, and follows the v1 geocoder where
// the ranking depends on it: the order and the batches of the maps, the complete interpretations
// before the partial ones, the categories of a categorial request, the street filtering parameters.
//
// World goes first, on the thread of the query, and the other maps are searched in parallel. The complete
// interpretations of the first batch (World, the maps of the viewport, of the position and of the named
// cities) are emitted when its maps are searched, then the ones of the other maps, and the partial ones
// after the last map: they stand in for nothing complete. The order of search v2 emits the results of all the
// maps at once, and the ones of the near maps before the far maps are searched: the results of all the maps go in
// place of them, in their order. The workers which the maps of a pass leave free search them by more lanes, up to
// kMapLanes, @see v2::Search: the only map of a pass goes by the thread of the query and a worker, each of two maps by
// two of four workers.
//
// World has only the nodes of the places, so it finds the places which a query names
// and tells where to search: the maps around a named city or town and the maps of a named state or
// country. The maps around the viewport and around the position are searched for any query, and the other
// maps when these have fewer than three exact results (World does not count), before the deadline of the query.
// A map checks its features against a place by the address links and the boundary which it has: by the rect of
// the boundary for a query, by the boundary itself for the address of a result.
//
// The maps with the v1 search index stay with the v1 geocoder. World with the v2 index has no v1 one to
// find their localities, so the search of World tells them: the places which any part of the query names.
class GeocoderV2
{
public:
  GeocoderV2(DataSource const & dataSource, storage::CountryInfoGetter const & infoGetter, PreRanker & preRanker,
             Ranker & ranker, base::Cancellable const & cancellable);
  ~GeocoderV2();

  /// Emits the candidates of the maps with the search v2 index.
  /// @param[in] deviceLocale  The locale of the result names, taken before the input one.
  void Go(SearchParams const & params, Geocoder::Params const & geocoderParams, std::string const & deviceLocale);

  void ClearCaches();

  /// The localities of World which the last Go() has found for the tokens of the query, the best first:
  /// the v1 geocoder takes them for the maps with the v1 search index, @see Geocoder::SetWorldLocalities.
  std::vector<WorldLocality> const & GetWorldLocalities() const { return m_worldLocalities; }

  /// @return false when the last Go() has left nothing to the geocoder of the maps with the v1 index: there is no
  /// such map, or none of them takes part in the query, @see m_hasV1Maps, and the maps with the v2 index have
  /// enough exact results. They are far maps then, and they are searched like the far maps with the v2 index. The
  /// search of the visible map has no far maps: only a map with the v1 index in the viewport takes part.
  bool NeedV1Geocoder() const { return m_needV1Geocoder; }

private:
  // The cancellation of the query for its thread and for the worker threads which search its maps.
  // Processor::IsCancelled is for the query thread only: for its soft deadline it reads the pre-ranker, which that
  // thread fills while the workers search. Here is the locked status of the query, and the query thread tells if the
  // pre-ranker has results, @see UpdateHasResults, or the order of search v2 has shown some, @see Emit: the same
  // answer on any thread.
  class SearchCancellable : public base::Cancellable
  {
  public:
    explicit SearchCancellable(base::Cancellable const & query) : m_query(query) {}

    void SetHasResults(bool hasResults) { m_hasResults = hasResults; }

    bool IsCancelled() const override
    {
      auto const status = m_query.CancellationStatus();
      return status == Status::CancelCalled || (status == Status::DeadlineExceeded && m_hasResults);
    }
    Status CancellationStatus() const override { return m_query.CancellationStatus(); }

  private:
    base::Cancellable const & m_query;
    std::atomic<bool> m_hasResults = false;
  };

  struct Context;
  struct Candidate;
  struct WorldPlace;
  struct EditedQuery;
  class StateRegions;

  using Maps = std::set<MwmSet::MwmId>;
  using PlacesByMap = std::map<MwmSet::MwmId, v2::MapPlaces>;

  void PrepareMaps(Mode mode);
  void OrderMaps(m2::PointD const & pivot);
  /// The candidates of World, which goes before the other maps: it tells where to search, and from here the
  /// other maps borrow its places, @see v2::WorldPlaces.
  /// @param[out] named  The places of World which a part of the query names.
  std::vector<Candidate> SearchWorld(v2::Search::Parameters const & query, SearchParams const & params,
                                     Geocoder::Params const & geocoderParams, Maps & cityMaps, Maps & regionMaps,
                                     std::vector<WorldPlace> & named);
  /// The maps which the World places among the candidates point at: the maps around a city or a town,
  /// the maps of a state or a country.
  /// @param[out] named  The places of World which a part of the query names.
  /// @return The best places of World, sorted: they point at the maps, and the other maps borrow them only.
  std::vector<v2::PlaceID> FindPlaceMaps(QueryParams const & params, std::vector<Candidate> const & places,
                                         Maps & cityMaps, Maps & regionMaps, std::vector<WorldPlace> & named) const;
  /// Tells the localities among the candidates of World to the v1 geocoder, @see GetWorldLocalities.
  void FindWorldLocalities(std::vector<Candidate> const & world);
  /// Adds the maps of the postcode points which a part of the query names, @see FindPlaceMaps.
  void AddPostcodeMaps(QueryParams const & params, Maps & maps) const;
  /// The results of a search of a map with their types.
  using Items = std::vector<std::pair<v2::Type, v2::SearchResult::Item const *>>;
  /// The candidates of the results of the search of a map, by their final rank.
  /// @param[in] helpers  The other lanes of the search, @see SearchMap.
  std::vector<Candidate> Collect(Context & context, std::vector<v2::Search *> const & helpers,
                                 v2::Search::Parameters const & query, SearchParams const & params,
                                 Geocoder::Params const & geocoderParams);
  /// The candidates of the given results of a search of a map, in their order.
  std::vector<Candidate> Collect(Context & context, v2::SearchResult const & found, Items const & items,
                                 SearchParams const & params, Geocoder::Params const & geocoderParams);
  /// @return The center of the city which the info takes, if it takes one, @see Candidate::m_cityCenter.
  std::optional<m2::PointD> SetPlace(Context & context, v2::SearchResult::Item const & item,
                                     v2::SearchResult::Parse const & parse, TokenRange const & range,
                                     PreRankingInfo & info);
  void FilterStreets(std::vector<Candidate> & candidates, m2::PointD const & pivot,
                     RecommendedFilteringParams const & filtering);
  /// The candidates of a map which is not World: the map is searched with its own handle, context and sets, so
  /// the maps of a query are searched in parallel.
  /// @param[in] lanes  The searches of the map which process the query together on the worker threads, @see
  /// v2::Search: while the workers are free, @see Go.
  std::vector<Candidate> SearchMap(MwmSet::MwmId const & id, v2::Search::Parameters const & query,
                                   SearchParams const & params, Geocoder::Params const & geocoderParams,
                                   EditedQuery const & edited, size_t lanes);
  /// Runs fn(lane) for the lanes at once, the first one on this thread and the others on the workers, @see
  /// v2::Search::RunLanesFn.
  void RunLanes(size_t count, std::function<void(size_t)> const & fn);
  void MakeWorkers();
  static size_t GetWorkersCount();
  /// Adds the features of the editor which the query finds to the candidates of their map, and drops the
  /// candidates which the index gives by the names and the types of a feature before its edit.
  void AddEdited(Context const & context, EditedQuery const & edited, SearchParams const & params,
                 Geocoder::Params const & geocoderParams, std::vector<Candidate> & candidates);
  using MapCandidates = std::vector<std::vector<Candidate>>;
  /// Emits the candidates of the maps which pass the filter: by the final rank of search v2 (@see
  /// v2::RankingSignals::GetScore), else to the pre-ranker in the order of the maps.
  /// @param[in] maps  The indexes of the maps in m_maps and in the candidates.
  void Emit(MapCandidates const & candidates, std::vector<size_t> const & maps,
            std::function<bool(Candidate const &)> const & filter, bool coreOrder);
  /// Tells the searches if the query has found something, like the soft deadline of Processor::IsCancelled: on the
  /// query thread, which fills the pre-ranker.
  void UpdateHasResults();

  DataSource const & m_dataSource;
  storage::CountryInfoGetter const & m_infoGetter;
  PreRanker & m_preRanker;
  Ranker & m_ranker;
  SearchCancellable m_cancellable;

  // The places of the maps, kept between the queries: a context is made for a query. The searches of the maps
  // add their entries under the mutex. The other maps borrow the ones of World.
  PlacesByMap m_places;
  std::mutex m_placesMutex;
  // The regions of the states and the countries of World which the queries have named.
  std::unique_ptr<StateRegions> m_stateRegions;
  // The automata of the query tokens, kept between the maps and the queries.
  v2::LevenshteinDFACache m_dfaCache;

  // The maps of the query in process. Only World stays open for the search, with its places which
  // the other maps borrow: any other map is open while it is searched.
  std::vector<MwmSet::MwmId> m_maps;
  // The country maps with the v1 search index, which the v1 geocoder searches. One of them takes part in the query
  // when it is around the viewport or the position (in the viewport for the search of the visible map), or a place
  // of World which the query names points at it and the maps with the v2 index have no exact result: the v1 ranker
  // orders the results of both indexes together then. The results keep the order of search v2 while all the maps
  // of the query have its index: an old map far away does not change the results around the user.
  std::vector<MwmSet::MwmId> m_v1Maps;
  // World with the v1 index: the v1 geocoder searches it for any query.
  bool m_v1World = false;
  bool m_hasV1Maps = false;
  bool m_needV1Geocoder = true;
  std::unique_ptr<Context> m_world;
  std::unique_ptr<v2::WorldPlaces> m_worldPlaces;
  // The types and the centers of the places of World which the other maps borrow, by their ids, sorted: the searches
  // of the other maps read no feature of World, so they lock no handle of it.
  struct BorrowedPlace
  {
    v2::PlaceID m_id;
    Model::Type m_type;
    m2::PointD m_center;
  };
  std::vector<BorrowedPlace> m_borrowed;
  std::vector<WorldLocality> m_worldLocalities;

  // The threads which search the maps of a query in parallel, made when a query needs them. The last member: no
  // search outlives the others.
  static constexpr size_t kMaxWorkers = 4;
  // The lanes of the search of a map while the workers are free, @see Go.
  static constexpr size_t kMapLanes = 2;
  std::unique_ptr<base::DelayedThreadPool> m_workers;
};
}  // namespace search
