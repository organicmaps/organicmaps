#pragma once

#include "search/cancel_exception.hpp"
#include "search/emitter.hpp"
#include "search/geocoder.hpp"
#include "search/intermediate_result.hpp"
#include "search/keyword_lang_matcher.hpp"
#include "search/locality_finder.hpp"
#include "search/region_info_getter.hpp"
#include "search/result.hpp"
#include "search/reverse_geocoder.hpp"
#include "search/suggest.hpp"

#include "search-v2/ranking_signals.hpp"

#include "geometry/point2d.hpp"
#include "geometry/rect2d.hpp"

#include "base/string_utils.hpp"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class CategoriesHolder;
class DataSource;

namespace storage
{
class CountryInfoGetter;
}  // namespace storage

namespace search
{
class CitiesBoundariesTable;
class RankerResultMaker;
class VillagesCache;

namespace v2
{
struct SearchContextFull;
}  // namespace v2

class Ranker
{
public:
  struct Params
  {
    m2::RectD m_viewport;
    m2::PointD m_pivot;
    std::string m_pivotRegion;
    std::vector<uint32_t> m_preferredTypes;
    bool m_suggestsEnabled = false;
    bool m_needAddress = false;
    bool m_needHighlighting = false;
    bool m_viewportSearch = false;
    bool m_categorialRequest = false;

    QueryString m_query;

    Locales m_categoryLocales;

    // The maximum number of results in a single emit.
    size_t m_batchSize = 0;

    // The maximum total number of results to be emitted in all batches.
    size_t m_limit = 0;
  };

  Ranker(DataSource const & dataSource, CitiesBoundariesTable const & boundariesTable,
         storage::CountryInfoGetter const & infoGetter, KeywordLangMatcher & keywordsScorer, Emitter & emitter,
         CategoriesHolder const & categories, std::vector<Suggest> const & suggests, VillagesCache & villagesCache,
         base::Cancellable const & cancellable);
  virtual ~Ranker();

  void Init(Params const & params, Geocoder::Params const & geocoderParams);

  void Finish(bool cancelled);

  bool IsFull() const { return m_emitter.GetResults().GetCount() >= m_params.m_limit; }

  // Makes the final result that is shown to the user from a ranker's result.
  // |needAddress| and |needHighlighting| enable filling of optional fields
  // that may take a considerable amount of time to compute.
  Result MakeResult(RankerResult const & rankerResult, bool needAddress, bool needHighlighting) const;

  /// A result which search v2 has ranked, with the signals of its rank: they go to the debug info of the result.
  struct OrderedResult
  {
    PreRankerResult m_result;
    v2::RankingSignals m_signals;
  };
  /// Emits the results in the given order, without the ranking of this ranker: the results of the maps
  /// with the search v2 index ranked by search v2. The segments of a street go once, the first of them.
  /// A query emits its results in batches: a batch has all the results of the query so far and goes in place of the
  /// previous one, in its order. The results which the query has before its first batch stay before them.
  void EmitInOrder(std::vector<OrderedResult> const & results);

  void SuggestStrings();

  virtual void AddPreRankerResults(std::vector<PreRankerResult> && preRankerResults)
  {
    std::move(preRankerResults.begin(), preRankerResults.end(), std::back_inserter(m_preRankerResults));
  }

  virtual void UpdateResults(bool lastUpdate);

  void ClearCaches();

  void BailIfCancelled() { ::search::BailIfCancelled(m_cancellable); }

  void SetLocale(std::string const & locale);

  void LoadCountriesTree();

private:
  friend class RankerResultMaker;

  void MakeRankerResults();
  std::string ResolveAddress(RankerResult const & res) const;
  /// The places of a feature from the nearest one, when its map has the search v2 index: the map tells
  /// them by the address links of the feature, else by the boundaries which enclose it.
  /// @return false for a feature of a map with the v1 index.
  bool GetPlaceHierarchy(FeatureID const & id, std::vector<FeatureID> & places) const;

  void GetBestMatchName(FeatureType & f, std::string & name) const;
  void MatchForSuggestions(strings::UniString const & token, int8_t locale, std::string const & prolog);
  void ProcessSuggestions(std::vector<RankerResult> const & vec);

  Params m_params;
  Geocoder::Params m_geocoderParams;
  ReverseGeocoder m_reverseGeocoder;
  base::Cancellable const & m_cancellable;
  KeywordLangMatcher & m_keywordsScorer;

  mutable LocalityFinder m_localities;
  // The maps with the search v2 index of the results of the query in process, open to tell the places of
  // their features; null for a map with the v1 index.
  mutable std::map<MwmSet::MwmId, std::unique_ptr<v2::SearchContextFull>> m_placeContexts;
  RegionInfoGetter m_regionInfoGetter;

  ResultTypeResolver m_typeResolver;

  DataSource const & m_dataSource;
  storage::CountryInfoGetter const & m_infoGetter;
  Emitter & m_emitter;
  CategoriesHolder const & m_categories;
  std::vector<Suggest> const & m_suggests;

  std::vector<PreRankerResult> m_preRankerResults;
  std::vector<RankerResult> m_tentativeResults;
  // The results of a query before its first EmitInOrder(), which every batch keeps: a coordinate, a postcode.
  std::optional<Results> m_resultsBeforeInOrder;
  bool m_noSuggests = false;
};
}  // namespace search
