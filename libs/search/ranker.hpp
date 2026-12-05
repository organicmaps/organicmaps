#pragma once

#include "search/address_matcher.hpp"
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

#include "geometry/point2d.hpp"
#include "geometry/rect2d.hpp"

#include "base/string_utils.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <map>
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
  virtual ~Ranker() = default;

  void Init(Params const & params, Geocoder::Params const & geocoderParams);

  void Finish(bool cancelled);

  bool IsFull() const { return m_emitter.GetResults().GetCount() >= m_params.m_limit; }

  // Makes the final result that is shown to the user from a ranker's result.
  // |needAddress| and |needHighlighting| enable filling of optional fields
  // that may take a considerable amount of time to compute.
  Result MakeResult(RankerResult const & rankerResult, bool needAddress, bool needHighlighting) const;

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

  struct NearbyStreet;

  void MakeRankerResults();
  void CollectNearbyAddress(Result && result, AddressMatchRank const & match, double distanceToPivot);
  void AddAddressAlternatives();
  void AddNearbyAddressFallback(NearbyStreet & street);
  void InsertAddressAlternative(Result && result);
  std::string ResolveAddress(RankerResult const & res, Result::AddressIdentity & identity) const;

  void GetBestMatchName(FeatureType & f, std::string & name) const;
  void MatchForSuggestions(strings::UniString const & token, int8_t locale, std::string const & prolog);
  void ProcessSuggestions(std::vector<RankerResult> const & vec);

  Params m_params;
  Geocoder::Params m_geocoderParams;
  ReverseGeocoder m_reverseGeocoder;
  base::Cancellable const & m_cancellable;
  KeywordLangMatcher & m_keywordsScorer;

  mutable LocalityFinder m_localities;
  RegionInfoGetter m_regionInfoGetter;

  ResultTypeResolver m_typeResolver;

  DataSource const & m_dataSource;
  storage::CountryInfoGetter const & m_infoGetter;
  Emitter & m_emitter;
  CategoriesHolder const & m_categories;
  std::vector<Suggest> const & m_suggests;

  std::vector<PreRankerResult> m_preRankerResults;
  std::vector<RankerResult> m_tentativeResults;
  std::optional<AddressQuery> m_addressQuery;
  struct NearbyAddress
  {
    Result m_result;
    uint64_t m_numberDistance;
    double m_distanceToPivot;
  };
  struct NearbyStreet
  {
    double m_distanceToPivot;
    std::array<std::vector<NearbyAddress>, 2> m_addresses;
  };
  std::map<std::pair<FeatureID, std::string>, NearbyStreet> m_nearbyStreets;
  struct StreetVariant
  {
    Result m_result;
    double m_distanceToPivot;
  };
  std::map<FeatureID, std::vector<StreetVariant>> m_streetVariants;
  FeatureID m_fallbackLocality;
  size_t m_fallbackPosition = 0;
  bool m_hasExactAddress = false;
  bool m_noSuggests = false;
};
}  // namespace search
