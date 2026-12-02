#include "search/ranker.hpp"

#include "search/address_matcher.hpp"
#include "search/emitter.hpp"
#include "search/geometry_utils.hpp"
#include "search/highlighting.hpp"
#include "search/model.hpp"
#include "search/pre_ranking_info.hpp"
#include "search/ranking_utils.hpp"
#include "search/string_utils.hpp"
#include "search/token_slice.hpp"

#include "indexer/brands_holder.hpp"
#include "indexer/data_source.hpp"
#include "indexer/feature_algo.hpp"
#include "indexer/feature_data.hpp"
#include "indexer/ftypes_matcher.hpp"
#include "indexer/road_shields_parser.hpp"
#include "indexer/search_string_utils.hpp"

#include "platform/localization.hpp"

#include "coding/string_utf8_multilang.hpp"

#include "base/logging.hpp"
#include "base/string_utils.hpp"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>

namespace search
{
namespace
{
template <typename Slice>
void UpdateNameScores(std::string_view name, uint8_t lang, Slice const & slice, NameScores & bestScores)
{
  if (StringUtf8Multilang::IsAltOrOldName(lang))
    strings::Tokenize(name, ";", [&](std::string_view n) { bestScores.UpdateIfBetter(GetNameScores(n, lang, slice)); });
  else
    bestScores.UpdateIfBetter(GetNameScores(name, lang, slice));
}

template <typename Slice>
void UpdateNameScores(TokensVector & tokens, uint8_t lang, Slice const & slice, NameScores & bestScores)
{
  bestScores.UpdateIfBetter(GetNameScores(tokens, lang, slice));
}

std::vector<strings::UniString> RemoveStreetSynonyms(std::vector<strings::UniString> const & tokens)
{
  std::vector<strings::UniString> res;
  for (auto const & e : tokens)
    if (!IsStreetSynonym(e))
      res.push_back(e);
  return res;
}

void RemoveDuplicatingLinear(std::vector<RankerResult> & results)
{
  // "Молодечно первомайская ул"; "Тюрли первомайская ул" should remain both :)
  double constexpr kDistSameStreetMeters = 3000.0;

  /// @todo This kind of filtering doesn't work properly in 2-dimension.
  /// - less makes X, Y, Z by GetLinearModelRank
  /// - equal doesn't recognize X == Z by PointDistance because of middle Y
  /// * Update Result::IsEqualFeature when will be fixed.

  auto const lessCmp = [](RankerResult const & r1, RankerResult const & r2)
  {
    if (r1.GetGeomType() != r2.GetGeomType())
      return r1.GetGeomType() < r2.GetGeomType();

    auto const & ri1 = r1.GetRankingInfo();
    auto const & ri2 = r2.GetRankingInfo();

    if (ri1.m_type != ri2.m_type)
      return ri1.m_type < ri2.m_type;

    if (r1.GetName() != r2.GetName())
      return r1.GetName() < r2.GetName();

    if (ri1.m_type == Model::TYPE_STREET)
    {
      if (ri1.m_classifType.street != ri2.m_classifType.street)
        return ri1.m_classifType.street < ri2.m_classifType.street;
    }
    else
    {
      uint32_t const t1 = r1.GetBestType();
      uint32_t const t2 = r2.GetBestType();
      if (t1 != t2)
        return t1 < t2;
    }

    // After unique, the better feature should be kept.
    return r1.GetLinearModelRank() > r2.GetLinearModelRank();
  };

  auto const equalCmp = [](RankerResult const & r1, RankerResult const & r2)
  {
    if (r1.GetGeomType() != feature::GeomType::Line || !r1.IsEqualBasic(r2))
      return false;

    auto const & ri1 = r1.GetRankingInfo();
    auto const & ri2 = r2.GetRankingInfo();
    if (ri1.m_type == Model::TYPE_STREET)
    {
      if (ri1.m_classifType.street != ri2.m_classifType.street)
        return false;
    }
    else
    {
      if (r1.GetBestType() != r2.GetBestType())
        return false;
    }

    // Note! Do compare for distance when filtering linear objects.
    // Otherwise we will skip the results for different parts of the map.
    return PointDistance(r1.GetCenter(), r2.GetCenter()) < kDistSameStreetMeters;
  };

  base::SortUnique(results, lessCmp, equalCmp);
}

bool IsCountryOrCity(ftypes::LocalityType type)
{
  switch (type)
  {
    using enum ftypes::LocalityType;
  case Country:  // fallthrough
  case City:     // fallthrough
  case Town: return true;
  default: return false;
  }
  UNREACHABLE();
}

}  // namespace

class RankerResultMaker
{
public:
  RankerResultMaker(Ranker & ranker, DataSource const & dataSource, storage::CountryInfoGetter const & infoGetter,
                    ReverseGeocoder const & reverseGeocoder, Geocoder::Params const & params)
    : m_ranker(ranker)
    , m_dataSource(dataSource)
    , m_infoGetter(infoGetter)
    , m_reverseGeocoder(reverseGeocoder)
    , m_params(params)
    , m_isViewportMode(m_params.m_mode == Mode::Viewport)
  {}

  NameScores GetNameScores(FeatureType & ft, TokenRange const & range, Model::Type type) const
  {
    NameScores bestScores;

    TokenSlice const slice(m_params, range);
    TokenSliceNoCategories const sliceNoCategories(m_params, range);

    for (auto const lang : m_params.GetLangs())
    {
      std::string_view const name = ft.GetName(lang);
      if (name.empty())
        continue;

      auto const updateScore = [&](std::string_view name)
      {
        TokensVector vec(name);
        // Name consists of stop words only.
        if (vec.Size() == 0)
          return;

        UpdateNameScores(vec, lang, slice, bestScores);
        UpdateNameScores(vec, lang, sliceNoCategories, bestScores);

        /// @todo
        /// 1. Make sure that this conversion also happens for Address and POI results,
        /// where street is only one component.
        /// 2. Make an optimization: If there are no synonyms or "strasse", skip this step.
        /// 3. Short street synonym should be scored like full synonym ("AV.SAENZ 459" -> "Avenida SAENZ 459")
        if (type == Model::TYPE_STREET)
        {
          // Searching for "Santa Fe" should rank "Avenida Santa Fe" like FULL_MATCH or FULL_PREFIX, but not SUBSTRING.
          {
            TokensVector cleaned(RemoveStreetSynonyms(vec.GetTokens()));
            UpdateNameScores(cleaned, lang, slice, bestScores);
            UpdateNameScores(cleaned, lang, sliceNoCategories, bestScores);
          }

          for (auto & variant : ModifyDACHStreet(vec.GetTokens()))
          {
            TokensVector modified(std::move(variant));
            UpdateNameScores(modified, lang, slice, bestScores);
            UpdateNameScores(modified, lang, sliceNoCategories, bestScores);
          }
        }
      };

      if (StringUtf8Multilang::IsAltOrOldName(lang))
        strings::Tokenize(name, ";", [&updateScore](std::string_view n) { updateScore(n); });
      else
        updateScore(name);
    }

    if (type == Model::TYPE_BUILDING)
    {
      if (ft.GetGeomType() == feature::GeomType::Line)
      {
        // Sometimes we can get linear matches with postcode (instead of house number) here.
        // Because of _fake_ TYPE_BUILDING layer in MatchPOIsAndBuildings.
        if (m_ranker.m_reverseGeocoder.m_isAddressInterpol(ft))
        {
          // Separate case for addr:interpolation (Building + Line).
          ASSERT(!ft.GetRef().empty(), ());
          // Just assign SUBSTRING with no errors (was checked in HouseNumbersMatch).
          bestScores.UpdateIfBetter(NameScores(NameScore::SUBSTRING, ErrorsMade(0), false, 4));
        }
      }
      else
        UpdateNameScores(ft.GetHouseNumber(), StringUtf8Multilang::kDefaultCode, sliceNoCategories, bestScores);
    }

    if (m_ranker.m_typeResolver.m_isAirport(ft))
    {
      auto const iata = ft.GetMetadata(feature::Metadata::FMD_AIRPORT_IATA);
      if (!iata.empty())
        UpdateNameScores(iata, StringUtf8Multilang::kDefaultCode, sliceNoCategories, bestScores);
    }

    auto const op = ft.GetMetadata(feature::Metadata::FMD_OPERATOR);
    if (!op.empty())
      UpdateNameScores(op, StringUtf8Multilang::kDefaultCode, sliceNoCategories, bestScores);

    auto const brand = ft.GetMetadata(feature::Metadata::FMD_BRAND);
    if (!brand.empty())
    {
      indexer::ForEachLocalizedBrands(brand, [&](indexer::BrandsHolder::Brand::Name const & name)
      { UpdateNameScores(name.m_name, name.m_locale, sliceNoCategories, bestScores); });
    }

    if (type == Model::TYPE_STREET)
      for (auto const & shield : ftypes::GetRoadShieldsNames(ft))
        UpdateNameScores(shield, StringUtf8Multilang::kDefaultCode, sliceNoCategories, bestScores);

    return bestScores;
  }

  std::optional<RankerResult> operator()(PreRankerResult const & preResult)
  {
    m2::PointD center;
    std::string name;
    std::string country;

    auto ft = LoadFeature(preResult.GetId(), center, name, country);
    if (!ft)
      return {};

    RankerResult res(*ft, center, std::move(name), country);
    auto const & preInfo = preResult.GetInfo();
    if (preInfo.m_exactMatch)
      for (int type = Model::TYPE_VILLAGE; type <= Model::TYPE_COUNTRY; ++type)
        for (size_t token : preInfo.m_tokenRanges[type])
          res.m_matchedLocalityTokens.push_back(strings::ToUtf8(m_params.GetToken(token).GetOriginal()));
    res.FillDetails(*ft, m_ranker.m_typeResolver.m_isBuilding(res.GetTypes()),
                    m_ranker.m_typeResolver.m_isHotel(res.GetTypes()));

    RankingInfo info;
    InitRankingInfo(*ft, center, preResult, info);

    if (info.m_type == Model::TYPE_STREET)
    {
      uint32_t const bestType = res.GetBestType(&m_params.m_preferredTypes);
      info.m_classifType.street = m_reverseGeocoder.m_isStreetOrSquare.GetSearchRank(bestType);

      /// @see Arbat_Address test.
      // "2" is a NameScore::FULL_PREFIX for "2-й Обыденский переулок", which is *very* high,
      // and suppresses building's rank, matched by house number.
      if (info.m_nameScore > NameScore::SUBSTRING)
      {
        auto const & range = info.m_tokenRanges[info.m_type];
        if (range.Size() == 1 && m_params.IsNumberTokens(range))
          info.m_nameScore = NameScore::SUBSTRING;
      }
    }
    else if (Model::IsPoiOrBuilding(info.m_type))
    {
      if (m_params.IsCategorialRequest())
      {
        // Update info.m_classifType.poi with the _best preferred_ type. Important for categorial request,
        // when the Feature maybe a restaurant and a toilet simultaneously.
        uint32_t const bestType = res.GetBestType(&m_params.m_preferredTypes);
        feature::TypesHolder typesHolder;
        typesHolder.Assign(bestType);
        info.m_classifType.poi = m_ranker.m_typeResolver.GetPoiType(typesHolder);

        // We do not compare result name and request for categorial requests, but we prefer named features
        // for Eat, Hotel or Shop categories. Toilets, stops, defibrillators, ... are equal w/wo names.

        if (info.m_classifType.poi != PoiType::Eat && info.m_classifType.poi != PoiType::Hotel &&
            info.m_classifType.poi != PoiType::ShopOrAmenity)
        {
          info.m_hasName = false;
        }
      }
      else
      {
        auto const & range = info.m_tokenRanges[Model::TYPE_BUILDING];
        if (m_params.IsRangeWithPrefix(range))
          res.SetHNPrefixMatch();
      }
    }

    info.m_rank = NormalizeRank(info.m_rank, info.m_type, center, country, m_ranker.m_typeResolver.m_isCapital(*ft),
                                !info.m_allTokensUsed);

    if (preResult.GetInfo().m_isCommonMatchOnly)
    {
      // Count tokens in Feature's name.
      auto normalized = NormalizeAndSimplifyString(res.GetName());
      PreprocessBeforeTokenization(normalized);
      int count = 0;
      SplitUniString(normalized, [&count](strings::UniString const &) { ++count; }, Delimiters());

      // Factor is a number of the rest, not common matched tokens in Feature' name. Bigger is worse.
      // Example when count == 0: UTH airport has empty name, but "ut" is a _common_ token.
      info.m_commonTokensFactor = std::min(3, std::max(0, count - int(info.m_tokenRanges[info.m_type].Size())));
    }

    res.SetRankingInfo(info, m_isViewportMode);
    if (m_params.m_useDebugInfo)
      res.m_dbgInfo = std::make_shared<RankingInfo>(std::move(info));

#ifdef SEARCH_USE_PROVENANCE
    res.m_provenance = preResult.GetProvenance();
#endif

    return res;
  }

private:
  bool IsSameLoader(FeatureID const & id) const { return (m_loader && m_loader->GetId() == id.m_mwmId); }

  std::unique_ptr<FeatureType> LoadFeature(FeatureID const & id)
  {
    if (!IsSameLoader(id))
      m_loader = std::make_unique<FeaturesLoaderGuard>(m_dataSource, id.m_mwmId);
    return LoadFeatureImpl(id, *m_loader);
  }

  static std::unique_ptr<FeatureType> LoadFeatureImpl(FeatureID const & id, FeaturesLoaderGuard & loader)
  {
    auto ft = loader.GetFeatureByIndex(id.m_index);
    if (ft)
    {
      ASSERT(id.IsValid(), ());
      ft->SetID(id);
    }
    return ft;
  }

  // For the best performance, incoming ids should be sorted by id.first (mwm file id).
  std::unique_ptr<FeatureType> LoadFeature(FeatureID const & id, m2::PointD & center, std::string & name,
                                           std::string & country)
  {
    auto ft = LoadFeature(id);
    if (!ft)
      return ft;

    // Country (region) name is a file name if feature isn't from World.mwm.
    ASSERT(m_loader && m_loader->GetId() == id.m_mwmId, ());
    if (m_loader->IsWorld())
      country.clear();
    else
      country = m_loader->GetCountryFileName();

    center = feature::GetCenter(*ft);
    m_ranker.GetBestMatchName(*ft, name);

    // Use brand instead of empty result name. If no brand try to use operator.
    if (!m_isViewportMode && name.empty())
    {
      if (auto const brand = ft->GetMetadata(feature::Metadata::FMD_BRAND); !brand.empty())
        name = platform::GetLocalizedBrandName(std::string{brand});
      else if (auto const op = ft->GetMetadata(feature::Metadata::FMD_OPERATOR); !op.empty())
        name = op;
    }

    /// @todo Ensure that we actually need to get and assign address here? Needed for the ranking?
    /// Why not to prolong until MakeResult? If yes, avoid reading street's FeatureType,
    /// since we already have addr.m_street.m_multilangName

    // Address resolution needs street/house-number names even for viewport searches.
    if ((!m_isViewportMode || m_ranker.m_params.m_needAddress) && name.empty())
    {
      feature::TypesHolder featureTypes(*ft);
      featureTypes.SortBySpec();

      if (!m_ranker.m_typeResolver.m_isAddress(featureTypes.GetBestType()))
        return ft;

      ReverseGeocoder::Address addr;
      if (m_reverseGeocoder.GetFeatureAddress(*ft, addr))
      {
        std::unique_ptr<FeatureType> streetFeature;

        // We can't change m_loader here, because of the following RankerResult. So do this trick:
        if (IsSameLoader(addr.m_street.m_id))
        {
          streetFeature = LoadFeatureImpl(addr.m_street.m_id, *m_loader);
        }
        else
        {
          auto loader = std::make_unique<FeaturesLoaderGuard>(m_dataSource, addr.m_street.m_id.m_mwmId);
          streetFeature = LoadFeatureImpl(addr.m_street.m_id, *loader);
        }

        if (streetFeature)
        {
          std::string streetName;
          m_ranker.GetBestMatchName(*streetFeature, streetName);
          name = addr.FormatStreetHN(streetName);
        }
      }
    }

    return ft;
  }

  void InitRankingInfo(FeatureType & ft, m2::PointD const & center, PreRankerResult const & res, RankingInfo & info)
  {
    auto const & preInfo = res.GetInfo();
    auto const & pivot = m_ranker.m_params.m_pivot;

    feature::TypesHolder featureTypes(ft);

    info.m_distanceToPivot = mercator::DistanceOnEarth(center, pivot);
    info.m_rank = preInfo.m_rank;
    info.m_popularity = preInfo.m_popularity;
    info.m_type = preInfo.m_type;
    if (Model::IsPoi(info.m_type))
      info.m_classifType.poi = m_ranker.m_typeResolver.GetPoiType(featureTypes);
    info.m_allTokensUsed = preInfo.m_allTokensUsed;
    info.m_numTokens = m_params.GetNumTokens();
    info.m_exactMatch = preInfo.m_exactMatch;
    info.m_categorialRequest = m_params.IsCategorialRequest();
    info.m_tokenRanges = preInfo.m_tokenRanges;

    size_t totalLength = 0;
    for (size_t i = 0; i < m_params.GetNumTokens(); ++i)
      totalLength += m_params.GetToken(i).GetOriginal().size();
    // Avoid division by zero.
    if (totalLength == 0)
      totalLength = 1;

    if (m_params.IsCategorialRequest())
    {
      info.m_hasName = ft.HasName();
      if (!info.m_hasName)
      {
        info.m_hasName =
            ft.HasMetadata(feature::Metadata::FMD_OPERATOR) || ft.HasMetadata(feature::Metadata::FMD_BRAND);
      }
    }
    else
    {
      auto const scores = GetNameScores(ft, preInfo.InnermostTokenRange(), info.m_type);

      auto nameScore = scores.m_nameScore;
      auto errorsMade = scores.m_errorsMade;
      bool isAltOrOldName = scores.m_isAltOrOldName;
      auto matchedLength = scores.m_matchedLength;

      // Check if the feature's postcode matches the postcode tokens in the query.
      // This distinguishes "Nero with postcode G4 9HS" from "Nero near postcode G4 9HS area".
      if (!preInfo.m_postcodeRange.Empty())
      {
        auto const & innerRange = preInfo.InnermostTokenRange();
        bool const postcodeOverlapsInnerRange =
            innerRange.Begin() < preInfo.m_postcodeRange.End() && preInfo.m_postcodeRange.Begin() < innerRange.End();

        if (!postcodeOverlapsInnerRange)
        {
          auto const postcode = ft.GetMetadata(feature::Metadata::FMD_POSTCODE);
          if (!postcode.empty())
          {
            TokenSlice const slice(m_params, preInfo.m_postcodeRange);
            NameScores pcScores;
            UpdateNameScores(postcode, StringUtf8Multilang::kDefaultCode, slice, pcScores);

            /// @todo Still not sure, put min (like for matched Streets/Cities below) or max (like LLM advises) here :)
            // nameScore = std::max(pcScores.m_nameScore, nameScore);
            errorsMade += pcScores.m_errorsMade;
            matchedLength += pcScores.m_matchedLength;
          }
        }
      }

      /// @note! All calls to ft.GetMetadata() or similar getters is UB after this moment.
      /// updateDependScore -> LoadFeature calls inside, which may replace m_loader and invalidate ft
      /// loader state (like m_loadInfo->m_metaDeserializer).

      auto const updateScoreForFeature = [&](FeatureType & ft, Model::Type type)
      {
        auto const & range = preInfo.m_tokenRanges[type];
        ASSERT(!range.Empty(), ());
        auto const scores = GetNameScores(ft, range, type);

        nameScore = std::min(nameScore, scores.m_nameScore);
        errorsMade += scores.m_errorsMade;
        if (scores.m_isAltOrOldName)
          isAltOrOldName = true;
        matchedLength += scores.m_matchedLength;
        return scores.m_nameScore;
      };

      auto const updateDependScore = [&](Model::Type type, uint32_t dependID)
      {
        if (info.m_type != type && dependID != IntersectionResult::kInvalidId)
        {
          if (auto p = LoadFeature({ft.GetID().m_mwmId, dependID}))
            updateScoreForFeature(*p, type);
        }
      };

      updateDependScore(Model::TYPE_STREET, preInfo.m_geoParts.m_street);
      updateDependScore(Model::TYPE_SUBURB, preInfo.m_geoParts.m_suburb);
      updateDependScore(Model::TYPE_COMPLEX_POI, preInfo.m_geoParts.m_complexPoi);

      if (preInfo.m_cityId.IsValid())
      {
        if (auto city = LoadFeature(preInfo.m_cityId))
        {
          auto type = Model::TYPE_CITY;
          if (preInfo.m_tokenRanges[type].Empty())
            type = Model::TYPE_VILLAGE;
          else
          {
            /// @todo Possible match by city AND village? What will be in preInfo.m_cityId?
            ASSERT(preInfo.m_tokenRanges[Model::TYPE_VILLAGE].Empty(), ());
          }

          NameScore cityNameScore = NameScore::ZERO;
          if (Model::IsLocalityType(info.m_type))
          {
            // Hack to promote results like "Nice France".
            // Otherwise, POIs with "France" token in name around the "Nice" city will be always on top.
            if (preInfo.m_allTokensUsed && preInfo.m_cityId == res.GetId() &&
                !(preInfo.m_tokenRanges[Model::TYPE_STATE].Empty() &&
                  preInfo.m_tokenRanges[Model::TYPE_COUNTRY].Empty()))
            {
              cityNameScore = GetNameScores(ft, preInfo.m_tokenRanges[type], type).m_nameScore;
            }
          }
          else
            cityNameScore = updateScoreForFeature(*city, type);

          // Update distance with matched city pivot if we have a _good_ city name score.
          // A bit controversial distance score reset, but lets try.
          // Other option is to combine old pivot distance and city distance.
          // See 'Barcelona_Carrers' test.
          // "San Francisco" query should not update rank for "Francisco XXX" street in "San YYY" village.
          if (cityNameScore == NameScore::FULL_MATCH)
            info.m_distanceToPivot = mercator::DistanceOnEarth(center, city->GetCenter());
        }
      }

      info.m_geoParts = preInfo.m_geoParts;

      info.m_nameScore = nameScore;
      info.m_errorsMade = errorsMade;
      info.m_isAltOrOldName = isAltOrOldName;
      info.m_matchedFraction = matchedLength / static_cast<float>(totalLength);

      /// @todo Also should add POI + nearby Street/Suburb/City.
      info.m_nearbyMatch = preInfo.m_geoParts.IsPoiAndComplexPoi();
    }

    CategoriesInfo const categoriesInfo(featureTypes, TokenSlice(m_params, preInfo.InnermostTokenRange()),
                                        m_ranker.m_params.m_categoryLocales, m_ranker.m_categories);

    info.m_pureCats = categoriesInfo.IsPureCategories();
    if (info.m_pureCats)
    {
      // Compare with previous values, in case if was assigned by street or locality.

      info.m_nameScore = NameScore::SUBSTRING;
      if (m_params.GetNumTokens() == preInfo.InnermostTokenRange().Size())
        info.m_nameScore = NameScore::FULL_PREFIX;

      ASSERT_LESS_OR_EQUAL(categoriesInfo.GetMatchedLength(), totalLength, (featureTypes));
      info.m_matchedFraction =
          std::max(info.m_matchedFraction, categoriesInfo.GetMatchedLength() / static_cast<float>(totalLength));
      if (!info.m_errorsMade.IsValid())
        info.m_errorsMade = ErrorsMade(0);
    }
    info.m_falseCats = categoriesInfo.IsFalseCategories();
  }

  uint16_t NormalizeRank(uint16_t rank, Model::Type type, m2::PointD const & center, std::string const & country,
                         bool isCapital, bool isRelaxed)
  {
    // Do not prioritize objects with population < 800. Same as RankToPopulation(rank) < 800, but faster.
    if (rank <= 70)
      return 0;

    if (isRelaxed)
      rank /= 5.0;

    switch (type)
    {
    case Model::TYPE_VILLAGE: return rank / 2.5;
    case Model::TYPE_CITY:
    {
      /// @todo Tried to reduce more (1.5), but important Famous_Cities_Rank test fails.
      if (isCapital || m_ranker.m_params.m_viewport.IsPointInside(center))
        return rank * 1.8;

      storage::CountryInfo info;
      if (country.empty())
        m_infoGetter.GetRegionInfo(center, info);
      else
        m_infoGetter.GetRegionInfo(country, info);
      if (!info.m_name.empty() && info.m_name == m_ranker.m_params.m_pivotRegion)
        return rank * 1.7;

      // Fallthrough like "STATE" for cities without info.
    }
      [[fallthrough]];
    case Model::TYPE_STATE: return rank / 1.5;
    case Model::TYPE_COUNTRY: return rank;

    default: return rank;
    }
  }

  Ranker & m_ranker;
  DataSource const & m_dataSource;
  storage::CountryInfoGetter const & m_infoGetter;
  ReverseGeocoder const & m_reverseGeocoder;
  Geocoder::Params const & m_params;
  bool m_isViewportMode;

  std::unique_ptr<FeaturesLoaderGuard> m_loader;
};

Ranker::Ranker(DataSource const & dataSource, CitiesBoundariesTable const & boundariesTable,
               storage::CountryInfoGetter const & infoGetter, KeywordLangMatcher & keywordsScorer, Emitter & emitter,
               CategoriesHolder const & categories, std::vector<Suggest> const & suggests,
               VillagesCache & villagesCache, base::Cancellable const & cancellable)
  : m_reverseGeocoder(dataSource)
  , m_cancellable(cancellable)
  , m_keywordsScorer(keywordsScorer)
  , m_localities(dataSource, boundariesTable, villagesCache)
  , m_dataSource(dataSource)
  , m_infoGetter(infoGetter)
  , m_emitter(emitter)
  , m_categories(categories)
  , m_suggests(suggests)
{}

void Ranker::Init(Params const & params, Geocoder::Params const & geocoderParams)
{
  m_params = params;
  m_geocoderParams = geocoderParams;
  m_preRankerResults.clear();
  m_tentativeResults.clear();
  m_nearbyStreets.clear();
  m_streetVariants.clear();
  m_fallbackLocality = {};
  m_fallbackPosition = 0;
  m_hasExactAddress = false;
  m_addressQuery = !params.m_viewportSearch && (geocoderParams.m_isAddressQuery || geocoderParams.m_requireCompleteResults)
                       ? ParseAddressQuery(params.m_query.m_query)
                       : std::nullopt;
  m_noSuggests = false;
}

void Ranker::Finish(bool cancelled)
{
  // Collect fallbacks across batches so a later exact hit takes precedence.
  if (!cancelled && !m_hasExactAddress)
    AddAddressAlternatives();
  m_emitter.Finish(cancelled);
}

void Ranker::CollectNearbyAddress(Result && result, AddressMatchRank const & match, double distanceToPivot)
{
  auto const & identity = *result.GetAddressIdentity();
  // A city can contain many segments of one street. Without a locality match, only pair results
  // tied to the same mapped segment.
  bool const hasLocality = identity.m_localityId.IsValid();
  auto const key = std::make_pair(hasLocality ? identity.m_localityId : identity.m_streetId,
                                 hasLocality ? identity.m_street : std::string{});
  if (!key.first.IsValid())
    return;

  auto & street = m_nearbyStreets.try_emplace(key, NearbyStreet{distanceToPivot, {}}).first->second;
  street.m_distanceToPivot = std::min(street.m_distanceToPivot, distanceToPivot);
  auto & candidates = street.m_addresses[match.m_isLower ? 0 : 1];
  auto const sameNumber = std::find_if(candidates.begin(), candidates.end(), [&](NearbyAddress const & candidate)
  { return candidate.m_numberDistance == match.m_numberDistance; });
  if (sameNumber != candidates.end())
  {
    if (distanceToPivot < sameNumber->m_distanceToPivot)
      *sameNumber = {std::move(result), match.m_numberDistance, distanceToPivot};
    return;
  }

  if (candidates.size() == 2 && candidates.back().m_numberDistance < match.m_numberDistance)
    return;

  candidates.push_back({std::move(result), match.m_numberDistance, distanceToPivot});
  std::sort(candidates.begin(), candidates.end(), base::LessBy(&NearbyAddress::m_numberDistance));
  if (candidates.size() > 2)
    candidates.pop_back();
}

void Ranker::InsertAddressAlternative(Result && result)
{
  if (m_params.m_needHighlighting)
    HighlightResult(m_params.m_query.m_tokens, m_params.m_query.m_prefix, result);
  m_emitter.InsertFeature(std::move(result), m_fallbackPosition++, m_params.m_limit);
}

void Ranker::AddAddressAlternatives()
{
  if (!m_nearbyStreets.empty())
  {
    auto const best = std::min_element(m_nearbyStreets.begin(), m_nearbyStreets.end(), [](auto const & a, auto const & b)
    { return a.second.m_distanceToPivot < b.second.m_distanceToPivot; });
    if (!best->first.second.empty())
      m_fallbackLocality = best->first.first;
    AddNearbyAddressFallback(best->second);
  }

  if (m_streetVariants.empty())
    return;

  auto group = m_streetVariants.find(m_fallbackLocality);
  if (!m_fallbackLocality.IsValid())
    group = std::min_element(m_streetVariants.begin(), m_streetVariants.end(), [](auto const & a, auto const & b)
    { return a.second.front().m_distanceToPivot < b.second.front().m_distanceToPivot; });
  if (group == m_streetVariants.end())
    return;

  for (auto & variant : group->second)
    InsertAddressAlternative(std::move(variant.m_result));
}

void Ranker::AddNearbyAddressFallback(NearbyStreet & street)
{
  auto & [lower, higher] = street.m_addresses;
  if (lower.empty() || higher.empty())
  {
    for (auto & candidate : lower.empty() ? higher : lower)
      InsertAddressAlternative(std::move(candidate.m_result));
    return;
  }

  if (lower.front().m_numberDistance <= higher.front().m_numberDistance)
  {
    InsertAddressAlternative(std::move(lower.front().m_result));
    InsertAddressAlternative(std::move(higher.front().m_result));
  }
  else
  {
    InsertAddressAlternative(std::move(higher.front().m_result));
    InsertAddressAlternative(std::move(lower.front().m_result));
  }
}

std::string Ranker::ResolveAddress(RankerResult const & res, Result::AddressIdentity & identity) const
{
  std::string region, st_hn_post;

  storage::CountryId countryID;
  if (!m_typeResolver.IsSkipRegionInfo(res.GetBestType()) && res.GetCountryId(m_infoGetter, countryID))
    region = m_regionInfoGetter.GetLocalizedFullName(countryID);

  // Format full address only for suitable results.
  if (m_typeResolver.m_isAddressObject(res.GetTypes()))
  {
    ReverseGeocoder::Address addr;
    if (res.GetID().IsValid() && m_reverseGeocoder.GetExactAddress(res.GetID(), addr))
    {
      identity = {addr.m_building.m_name, addr.m_street.m_name};
      addr.m_street.m_multilangName.ForEach([&](int8_t, std::string_view name)
      { identity.m_streetNames.emplace_back(name); });
      identity.m_matchedLocalityTokens = res.m_matchedLocalityTokens;
      identity.m_streetId = addr.m_street.m_id;
    }
    else
      m_reverseGeocoder.GetNearbyAddress(res.GetCenter(), addr);

    /// @todo Print "near" for not exact addresses.
    /// Add some threshold for addr:interpolation or refactor ReverseGeocoder?
    if (addr.GetDistance() == 0)
      st_hn_post = addr.FormatAddress();
  }

  if (LocalityItem const * pLoc = m_localities.GetBestLocality(res.GetCenter()); pLoc)
  {
    identity.m_localityId = pLoc->m_id;
    /// @todo https://github.com/organicmaps/organicmaps/issues/2613
    std::string_view cityDefName;
    if (countryID.starts_with("China_") && pLoc->GetName(StringUtf8Multilang::kDefaultCode, cityDefName) &&
        (cityDefName.contains("Macau") || cityDefName.contains("Hong Kong")))
      region.clear();

    if (m_reverseGeocoder.m_isLocality.GetType(res.GetTypes()) == ftypes::LocalityType::None)
    {
      std::string city;
      if (pLoc->GetReadableName(city))
      {
        if (!region.empty())
          city += ", ";
        if (!region.starts_with(city))
          region = city + region;
      }
    }
  }

  return ReverseGeocoder::Join(st_hn_post, region);
}

Result Ranker::MakeResult(RankerResult const & rankerResult, bool needAddress, bool needHighlighting) const
{
  Result res(rankerResult.GetCenter(), rankerResult.m_str);

  if (needAddress)
  {
    Result::AddressIdentity identity;
    res.SetAddress(ResolveAddress(rankerResult, identity));
    res.SetAddressIdentity(std::move(identity));
  }

  switch (rankerResult.GetResultType())
  {
  case RankerResult::Type::Feature:
  case RankerResult::Type::Building:
    res.FromFeature(rankerResult.GetID(), rankerResult.GetBestType(),
                    rankerResult.GetBestType(&m_params.m_preferredTypes), rankerResult.m_details);
    break;
  case RankerResult::Type::LatLon: res.SetType(Result::Type::LatLon); break;
  case RankerResult::Type::Postcode: res.SetType(Result::Type::Postcode); break;
  }

  // Coordinates and postcodes are parsed from the query as is.
  bool const isFeature = res.GetResultType() == Result::Type::Feature;
  res.SetErrorsMade(isFeature ? rankerResult.GetRankingInfo().m_errorsMade : ErrorsMade(0));

  if (needHighlighting)
    HighlightResult(m_params.m_query.m_tokens, m_params.m_query.m_prefix, res);

  res.SetRankingInfo(rankerResult.m_dbgInfo);

#ifdef SEARCH_USE_PROVENANCE
  res.SetProvenance(std::move(rankerResult.m_provenance));
#endif

  return res;
}

void Ranker::SuggestStrings()
{
  // Prefix is only empty when tokens exceeds the max allowed. No point in giving suggestions then.
  if (m_params.m_query.m_prefix.empty() || !m_params.m_suggestsEnabled)
    return;

  std::string const prologue = DropLastToken(m_params.m_query.m_query);

  for (auto const locale : m_params.m_categoryLocales)
    MatchForSuggestions(m_params.m_query.m_prefix, locale, prologue);
}

void Ranker::UpdateResults(bool lastUpdate)
{
  /// @todo Looks strange to throw cancel exception here, because Search loop is quite simple (return is enough).
  /// Ranker->PreRanker->Geocoder->Processor.
  if (!lastUpdate)
    BailIfCancelled();

  /// @todo Unroll this function into loop here with Cancelled check.
  MakeRankerResults();
  RemoveDuplicatingLinear(m_tentativeResults);

  if (m_tentativeResults.empty())
    return;

  if (m_params.m_viewportSearch)
  {
    // https://github.com/organicmaps/organicmaps/issues/5566
    /// @todo https://github.com/organicmaps/organicmaps/issues/5251 Should review later
    // https://github.com/organicmaps/organicmaps/issues/4325
    // https://github.com/organicmaps/organicmaps/issues/4190
    // https://github.com/organicmaps/organicmaps/issues/3677

    auto & resV = m_tentativeResults;
    auto it = std::max_element(resV.begin(), resV.end(), base::LessBy(&RankerResult::GetLinearModelRank));
    double const lowestAllowed = it->GetLinearModelRank() - RankingInfo::GetLinearRankViewportThreshold();

    it = std::partition(resV.begin(), resV.end(),
                        [lowestAllowed](RankerResult const & r) { return r.GetLinearModelRank() >= lowestAllowed; });
    if (it != resV.end())
    {
      LOG(LDEBUG, ("Removed", std::distance(it, resV.end()), "viewport results."));
      resV.erase(it, resV.end());
    }
  }
  else
  {
    // Can get same Town features (from World) when searching in many MWMs.
    base::SortUnique(m_tentativeResults, [](RankerResult const & r1, RankerResult const & r2)
    {
      // Expect that linear rank is equal for the same features.
      return r1.GetLinearModelRank() > r2.GetLinearModelRank();
    }, base::EqualsBy(&RankerResult::GetID));

    ProcessSuggestions(m_tentativeResults);
  }

  if (m_addressQuery)
  {
    // Apply address ordering within each batch.
    std::stable_sort(m_tentativeResults.begin(), m_tentativeResults.end(), [](auto const & first, auto const & second)
    {
      auto const & a = first.m_addressMatch;
      auto const & b = second.m_addressMatch;
      return a.m_match == b.m_match ? a.m_numberDistance < b.m_numberDistance : a.m_match > b.m_match;
    });
  }

  // Emit feature results.
  size_t count = m_emitter.GetResults().GetCount();
  size_t i = 0;
  for (; i < m_tentativeResults.size(); ++i)
  {
    // Do not let a nearby/fuzzy batch consume the quota before other downloaded maps are searched.
    if (!lastUpdate && m_geocoderParams.m_requireCompleteResults && m_addressQuery &&
        m_tentativeResults[i].m_addressMatch.m_match != AddressResultMatch::Exact)
      break;
    if (!lastUpdate && count >= m_params.m_batchSize && !m_params.m_viewportSearch && !m_params.m_categorialRequest)
      break;

    if (!lastUpdate)
    {
      BailIfCancelled();

      // For categorial requests, it is usual that several batches arrive
      // in the first call to UpdateResults(). Emit them as soon as they are available
      // to improve responsiveness.
      if (count != 0 && count % m_params.m_batchSize == 0)
        m_emitter.Emit();
    }

    if (count >= m_params.m_limit)
      break;

    auto const & rankerResult = m_tentativeResults[i];

    /// @DebugNote
    // Uncomment for extended ranking print.
    // if (!m_params.m_viewportSearch)
    //  LOG(LDEBUG, (rankerResult));

    // Don't make move here in case of BailIfCancelled() throw. Objects in m_tentativeResults should remain valid.
    Result result = MakeResult(rankerResult, m_params.m_needAddress, m_params.m_needHighlighting);

    if (m_params.m_viewportSearch)
    {
      m_emitter.AddResultNoChecks(std::move(result));
      ++count;
    }
    else
    {
      if (m_emitter.AddResult(std::move(result)))
      {
        ++count;
        if (rankerResult.m_addressMatch.m_match == AddressResultMatch::Interpolated)
        {
          m_fallbackPosition = count;
          auto const & address = m_emitter.GetResults()[count - 1].GetAddressIdentity();
          if (address)
            m_fallbackLocality = address->m_localityId;
        }
      }
    }
  }

  /// @todo Use deque for m_tentativeResults?
  m_tentativeResults.erase(m_tentativeResults.begin(), m_tentativeResults.begin() + i);

  // The last update must be handled by a call to Finish().
  if (!lastUpdate)
  {
    BailIfCancelled();
    m_emitter.Emit();
  }
}

void Ranker::ClearCaches()
{
  m_localities.ClearCache();
}

void Ranker::SetLocale(std::string const & locale)
{
  m_regionInfoGetter.SetLocale(locale);
}

void Ranker::LoadCountriesTree()
{
  m_regionInfoGetter.LoadCountriesTree();
}

void Ranker::MakeRankerResults()
{
  LOG(LDEBUG, ("PreRankerResults number =", m_preRankerResults.size()));

  RankerResultMaker maker(*this, m_dataSource, m_infoGetter, m_reverseGeocoder, m_geocoderParams);
  bool const useNearbyFallback = m_geocoderParams.m_allowNearbyHouseNumbers && !m_geocoderParams.m_requireCompleteResults;
  for (auto const & r : m_preRankerResults)
  {
    auto p = maker(r);
    if (!p)
      continue;

    ASSERT(m_geocoderParams.m_mode != Mode::Viewport || m_geocoderParams.m_pivot.IsPointInside(p->GetCenter()), (r));

    if (m_addressQuery)
    {
      auto result = MakeResult(*p, true, false);
      p->m_addressMatch = GetAddressMatchRank(*m_addressQuery, result, useNearbyFallback);
      auto const match = p->m_addressMatch.m_match;
      if (useNearbyFallback)
      {
        if (match == AddressResultMatch::Exact)
          m_hasExactAddress = true;
        else if (match == AddressResultMatch::Nearby)
        {
          if (!m_hasExactAddress)
            CollectNearbyAddress(std::move(result), p->m_addressMatch, p->GetDistanceToPivot());
          continue;
        }
        else if (match == AddressResultMatch::StreetVariant)
        {
          if (!m_hasExactAddress)
          {
            auto const & address = *result.GetAddressIdentity();
            auto & variants = m_streetVariants[address.m_localityId];
            auto const duplicate = std::find_if(variants.begin(), variants.end(), [&](StreetVariant const & variant)
            { return variant.m_result.GetAddressIdentity()->m_street == address.m_street; });
            auto const distance = p->GetDistanceToPivot();
            if (duplicate == variants.end() || distance < duplicate->m_distanceToPivot)
            {
              result.SetStreetVariant();
              if (duplicate == variants.end())
                variants.push_back({std::move(result), distance});
              else
                *duplicate = {std::move(result), distance};
              std::stable_sort(variants.begin(), variants.end(), base::LessBy(&StreetVariant::m_distanceToPivot));
              if (variants.size() > 2)
                variants.pop_back();
            }
          }
          continue;
        }
        else if (match == AddressResultMatch::None)
        {
          auto const & address = result.GetAddressIdentity();
          if (address && !address->m_street.empty() && !address->m_houseNumber.empty())
            continue;
        }
      }
      if (m_geocoderParams.m_requireCompleteResults && match != AddressResultMatch::Exact &&
          match != AddressResultMatch::Interpolated)
        continue;
    }

    // Do not filter any _duplicates_ here. Leave it for high level Results class.
    m_tentativeResults.push_back(std::move(*p));
  };

  m_preRankerResults.clear();
}

void Ranker::GetBestMatchName(FeatureType & f, std::string & name) const
{
  int8_t bestLang = StringUtf8Multilang::kUnsupportedLanguageCode;
  KeywordLangMatcher::Score bestScore;
  auto updateScore = [&](int8_t lang, std::string_view s, bool force)
  {
    // Ignore name for categorial requests.
    auto const score = m_keywordsScorer.CalcScore(lang, m_params.m_categorialRequest ? "" : s);
    if (force ? bestScore <= score : bestScore < score)
    {
      bestScore = score;
      name = s;
      bestLang = lang;
    }
  };

  auto bestNameFinder = [&](int8_t lang, std::string_view s)
  {
    if (StringUtf8Multilang::IsAltOrOldName(lang))
      strings::Tokenize(s, ";", [lang, &updateScore](std::string_view n) { updateScore(lang, n, true /* force */); });
    else
      updateScore(lang, s, true /* force */);

    // Default name should be written in the regional language.
    if (lang == StringUtf8Multilang::kDefaultCode)
    {
      auto const mwmInfo = f.GetID().m_mwmId.GetInfo();
      LangsBufferT mwmLangCodes;
      mwmInfo->GetRegionData().GetLanguages(mwmLangCodes);
      for (auto const l : mwmLangCodes)
        updateScore(l, s, false /* force */);
    }
  };
  UNUSED_VALUE(f.ForEachName(bestNameFinder));

  if (StringUtf8Multilang::IsAltOrOldName(bestLang))
  {
    std::string_view const readableName = f.GetReadableName();
    // Do nothing if alt/old name is the only name we have.
    if (readableName != name && !readableName.empty())
      name = std::string(readableName) + " (" + name + ")";
  }
}

void Ranker::MatchForSuggestions(strings::UniString const & token, int8_t locale, std::string const & prologue)
{
  for (auto const & suggest : m_suggests)
  {
    strings::UniString const & s = suggest.m_normalizedName;
    if (suggest.m_prefixLength <= token.size() && token != s  // do not push suggestion if it already equals to token
        && suggest.m_locale == locale                         // push suggestions only for needed language
        && strings::StartsWith(s, token))
    {
      Result r(suggest.m_name, prologue + suggest.m_name + " ");
      HighlightResult(m_params.m_query.m_tokens, m_params.m_query.m_prefix, r);
      m_emitter.AddResult(std::move(r));
    }
  }
}

void Ranker::ProcessSuggestions(std::vector<RankerResult> const & vec)
{
  if (m_noSuggests || m_params.m_query.m_prefix.empty() || !m_params.m_suggestsEnabled)
    return;

  if (!m_params.m_query.m_tokens.empty() && strings::IsASCIINumeric(m_params.m_query.m_prefix))
  {
    // Don't show numeric suggests when we have at least one result with HN prefix match.
    if (std::find_if(vec.begin(), vec.end(), [](RankerResult const & r) { return r.IsHNPrefixMatch(); }) != vec.end())
    {
      m_noSuggests = true;
      return;
    }
  }

  size_t added = 0;
  for (RankerResult const & r : vec)
  {
    if (added >= kMaxNumSuggests)
      break;

    /// @todo Add suburb to suggestions?
    auto const types = r.GetTypes();
    if (IsCountryOrCity(m_reverseGeocoder.m_isLocality.GetType(types)) || m_reverseGeocoder.m_isStreetOrSquare(types))
    {
      std::string suggestion = GetSuggestion(r.GetName(), m_params.m_query);
      if (!suggestion.empty())
      {
        // todo(@m) RankingInfo is lost here. Should it be?
        if (m_emitter.AddResult(
                Result(MakeResult(r, false /* needAddress */, true /* needHighlighting */), std::move(suggestion))))
        {
          ++added;
        }
      }
    }
  }
}

}  // namespace search
