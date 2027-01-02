#include "search/ranking_info.hpp"

#include "search/utils.hpp"

#include "indexer/classificator.hpp"
#include "indexer/search_string_utils.hpp"

#include "base/assert.hpp"
#include "base/stl_helpers.hpp"

#include <array>
#include <limits>
#include <sstream>

namespace search
{
namespace
{
// See search/search_quality/scoring_model.py for details. In short,
// these coeffs correspond to coeffs in a linear model.
double constexpr kCategoriesHasName = 0.25;
// Check Category_Rank test. Probably, should make even smaller.
double constexpr kCategoriesPopularity = 0.01;
double constexpr kCategoriesDistanceToPivot = -0.6874177;
double constexpr kCategoriesRank = 1.0000000;
double constexpr kCategoriesFalseCats = -1.0000000;

double constexpr kDistanceToPivot = -0.48;
double constexpr kWalkingDistanceM = 5000.0;
// Match the population contribution of a village with no population tag.
double constexpr kExactNameProximity = 0.017;

// These constants are very important and checked in Famous_Cities_Rank test.
double constexpr kRank = 0.23;
double constexpr kPopularity = 0.42;

double constexpr kErrorsMade = -0.4;
double constexpr kMatchedFraction = 0.1876736;
double constexpr kAllTokensUsed = 0.3;
double constexpr kCommonTokens = -0.05;
double constexpr kAltOldName = -0.3;  // Some reasonable penalty like kErrorsMade.

// Some thoughts about reasonable diff here:
// - should be a bit less than fabs(kAltOldName) to filter non-obvious matching
// - should be greater than fabs(kErrorsMade) / 2
// - shoulbe be comparable with kRank to keep cities/towns
double constexpr kViewportDiffThreshold = 0.29;
// clang-format off
// See https://github.com/llvm/llvm-project/issues/187936
static_assert(kViewportDiffThreshold < -kAltOldName && kViewportDiffThreshold > - kErrorsMade / 2);
// clang-format on
static_assert(kViewportDiffThreshold < kAllTokensUsed);

double constexpr kNameScore[] = {
    -0.05,  // Zero
    0,      // Substring
    0.01,   // Prefix
    0.012,  // First Match
    0.018,  // Full Prefix
    0.02,   // Full Match
};
static_assert(std::size(kNameScore) == base::E2I(NameScore::COUNT));

// 0-based factors from POIs, Streets, Buildings, since we don't have ratings or popularities now.
double constexpr kType[] = {
    0,          // POI
    0,          // Complex POI
    0.007,      // Building, to compensate max(kStreetType), see Arbat_Address test.
    0,          // Street
    0,          // Suburb
    -0.025,     // Unclassified
    0,          // Village
    0.01,       // City
    0.0233254,  // State
    0.1679389,  // Country
};
static_assert(std::size(kType) == Model::TYPE_COUNT);

// 0-based factors from General.
double constexpr kPoiType[] = {
    0.03,   // TransportMajor
    0.003,  // TransportLocal (0 < it < Residential st)
    0.01,   // Eat
    0.01,   // Hotel
    0.01,   // Shop or Amenity
    0.01,   // Attraction
    0.008,  // CarInfra
    0.005,  // PureCategory
    0,      // General
    -0.01,  // Service
};
static_assert(std::size(kPoiType) == base::E2I(PoiType::Count));

// - When search for "eat", we'd prefer category types, rather than "eat" name.
// - To _equalize_ "subway" search: Metro category should be equal with "Subway" fast food.
// - See NY_Subway test.
double constexpr kFalseCats = kNameScore[base::E2I(NameScore::FULL_PREFIX)] -
                              kNameScore[base::E2I(NameScore::FULL_MATCH)] +
                              kPoiType[base::E2I(PoiType::PureCategory)] - kPoiType[base::E2I(PoiType::Eat)];
static_assert(kFalseCats < 0.0);

double constexpr kStreetType[] = {
    0,      // Default
    0,      // Pedestrian
    0,      // Cycleway
    0,      // Outdoor
    0.004,  // Minors
    0.004,  // Residential
    0.005,  // Regular
    0.005,  // Square
    0.006,  // Motorway
};
static_assert(std::size(kStreetType) == base::Underlying(StreetType::Count));

static_assert(kType[Model::TYPE_BUILDING] > kStreetType[StreetType::Motorway]);

// Coeffs sanity checks.
static_assert(kCategoriesHasName >= 0 && kCategoriesHasName < kViewportDiffThreshold);
static_assert(kCategoriesPopularity >= 0, "");
static_assert(kDistanceToPivot <= 0, "");
static_assert(kRank >= 0, "");
static_assert(kPopularity >= 0, "");
static_assert(kErrorsMade <= 0, "");

double TransformDistance(double distance)
{
  return std::min(distance, RankingInfo::kMaxDistMeters) / RankingInfo::kMaxDistMeters;
}

void PrintParse(std::ostringstream & oss, std::array<TokenRange, Model::TYPE_COUNT> const & ranges, size_t numTokens)
{
  std::vector<Model::Type> types(numTokens, Model::TYPE_COUNT);
  for (size_t i = 0; i < ranges.size(); ++i)
  {
    for (size_t pos : ranges[i])
    {
      ASSERT_LESS(pos, numTokens, ());
      ASSERT_EQUAL(types[pos], Model::TYPE_COUNT, ());
      types[pos] = static_cast<Model::Type>(i);
    }
  }

  oss << "Parse [";
  for (size_t i = 0; i < numTokens; ++i)
  {
    if (i > 0)
      oss << " ";
    oss << DebugPrint(types[i]);
  }
  oss << "]";
}
}  // namespace

ResultTypeResolver::IsAttractionChecker::IsAttractionChecker()
{
  // We have several lists for attractions: short list in search categories for @tourism and long
  // list in ftypes::AttractionsChecker. We have highway-pedestrian, place-square, historic-tomb,
  // landuse-cemetery, amenity-townhall etc in long list and logic of long list is "if this object
  // has high popularity and/or wiki description probably it is attraction". It's better to use
  // short list here.
  m_types = search::GetCategoryTypes("sights", "en", GetDefaultCategories());

  // Add _attraction_ leisures too!
  base::StringIL const types[] = {
      {"leisure", "beach_resort"},   {"leisure", "garden"}, {"leisure", "marina"},
      {"leisure", "nature_reserve"}, {"leisure", "park"},
  };

  Classificator const & c = classif();
  for (auto const & e : types)
    m_types.push_back(c.GetTypeByPath(e));
}

ResultTypeResolver::IsShopOrAmenityChecker::IsShopOrAmenityChecker()
  : ftypes::BaseCheckerEx({
        {"shop"},

        // Amenity types are very fragmented, so take only most _interesting_ here.
        {"amenity", "bank"},
        {"amenity", "brothel"},
        {"amenity", "casino"},
        {"amenity", "cinema"},
        {"amenity", "clinic"},
        {"amenity", "hospital"},
        {"amenity", "ice_cream"},
        {"amenity", "library"},
        {"amenity", "marketplace"},
        {"amenity", "nightclub"},
        {"amenity", "pharmacy"},
        {"amenity", "police"},
        {"amenity", "post_office"},
        {"amenity", "stripclub"},
        {"amenity", "theatre"},
    })
{}

ResultTypeResolver::IsCarInfraChecker::IsCarInfraChecker()
  : ftypes::BaseCheckerEx({
        {"amenity", "car_rental"},
        {"amenity", "car_sharing"},
        {"amenity", "car_wash"},
        {"amenity", "charging_station"},
        {"amenity", "fuel"},
        // Do not add parking here, no need to rank them by name.
        //{"amenity", "parking"},

        {"highway", "rest_area"},
        {"highway", "services"},
    })
{}

ResultTypeResolver::IsServiceTypeChecker::IsServiceTypeChecker()
  : ftypes::BaseCheckerEx({{"barrier"}, {"power"}, {"traffic_calming"}})
{}

ResultTypeResolver::IsSkipRegionInfo::IsSkipRegionInfo()
  : ftypes::BaseCheckerEx({{"place", "continent"}, {"place", "country"}})
{}

// static
void RankingInfo::PrintCSVHeader(std::ostream & os)
{
  os << "DistanceToPivot"
     << ",Rank"
     << ",Popularity"
     << ",Rating"
     << ",NameScore"
     << ",ErrorsMade"
     << ",MatchedFraction"
     << ",SearchType"
     << ",ResultType"
     << ",PureCats"
     << ",FalseCats"
     << ",AllTokensUsed"
     << ",ExactCountryOrCapital"
     << ",IsCategorialRequest"
     << ",HasName";
}

std::string DebugPrint(StoredRankingInfo const & info)
{
  std::ostringstream os;
  os << "StoredRankingInfo "
     << "{ m_distanceToPivot: " << info.m_distanceToPivot << ", m_type: " << DebugPrint(info.m_type)
     << ", m_errorsMade: " << DebugPrint(info.m_errorsMade) << ", m_classifType: ";

  if (Model::IsPoi(info.m_type))
    os << DebugPrint(info.m_classifType.poi);
  else if (info.m_type == Model::TYPE_STREET)
    os << DebugPrint(info.m_classifType.street);

  os << " }";
  return os.str();
}

std::string DebugPrint(RankingInfo const & info)
{
  std::ostringstream os;
  os << std::boolalpha << "RankingInfo { " << DebugPrint(static_cast<StoredRankingInfo const &>(info)) << ", ";

  PrintParse(os, info.m_tokenRanges, info.m_numTokens);

  os << ", " << DebugPrint(info.m_geoParts);

  os << ", m_rank: " << static_cast<int>(info.m_rank) << ", m_popularity: " << static_cast<int>(info.m_popularity)
     << ", m_nameScore: " << DebugPrint(info.m_nameScore) << ", m_isAltOrOldName: " << info.m_isAltOrOldName
     << ", m_numTokens: " << info.m_numTokens << ", m_commonTokensFactor: " << info.m_commonTokensFactor
     << ", m_matchedFraction: " << info.m_matchedFraction << ", m_pureCats: " << info.m_pureCats
     << ", m_falseCats: " << info.m_falseCats << ", m_allTokensUsed: " << info.m_allTokensUsed
     << ", m_categorialRequest: " << info.m_categorialRequest << ", m_hasName: " << info.m_hasName
     << ", m_nearbyMatch: " << info.m_nearbyMatch << " }";

  return os.str();
}

void RankingInfo::ToCSV(std::ostream & os) const
{
  os << std::fixed;
  os << m_distanceToPivot << ",";
  os << static_cast<int>(m_rank) << ",";
  os << static_cast<int>(m_popularity) << ",";
  os << DebugPrint(m_nameScore) << ",";
  os << GetErrorsMadePerToken() << ",";
  os << m_matchedFraction << ",";
  os << DebugPrint(m_type) << ",";

  if (Model::IsPoi(m_type))
    os << DebugPrint(m_classifType.poi) << ",";
  else if (m_type == Model::TYPE_STREET)
    os << DebugPrint(m_classifType.street) << ",";

  os << m_pureCats << ",";
  os << m_falseCats << ",";
  os << (m_allTokensUsed ? 1 : 0) << ",";
  os << (m_categorialRequest ? 1 : 0) << ",";
  os << (m_hasName ? 1 : 0);
}

double RankingInfo::GetLinearRankViewportThreshold()
{
  return kViewportDiffThreshold;
}

bool RankingInfo::IsExactNameMatch() const
{
  return m_nameScore == NameScore::FULL_MATCH && m_errorsMade.IsZero() && !m_isAltOrOldName &&
         m_tokenRanges[m_type].Size() == m_numTokens;
}

double RankingInfo::GetLinearModelRank(bool viewportMode /* = false */) const
{
  double const distanceToPivot = TransformDistance(m_distanceToPivot);
  double const rank = static_cast<double>(m_rank) / std::numeric_limits<uint8_t>::max();
  double const popularity = static_cast<double>(m_popularity) / std::numeric_limits<uint8_t>::max();

  double result = 0.0;
  if (!m_categorialRequest)
  {
    if (!viewportMode)
    {
      result += kDistanceToPivot * distanceToPivot;
      // A stop often shares a name with its street or village. Favor close matches and
      // taper the bonus to zero at walking distance without reordering shops in the same chain.
      bool const isStop = Model::IsPoi(m_type) && GetPoiTypeScore() == PoiType::TransportLocal;
      if ((m_type == Model::TYPE_VILLAGE || m_type == Model::TYPE_STREET || isStop) &&
          m_distanceToPivot < kWalkingDistanceM && !m_falseCats && IsExactNameMatch())
      {
        double const proximity = 1.0 - m_distanceToPivot / kWalkingDistanceM;
        result += kExactNameProximity * proximity * proximity;
      }
    }

    result += kRank * rank;
    if (m_falseCats)
      result += kFalseCats;

    /// @todo Make also for POIs?
    if (Model::IsLocalityType(m_type))
      result += kPopularity * popularity;

    result += kType[GetTypeScore()];

    if (Model::IsPoi(m_type))
      result += kPoiType[base::Underlying(GetPoiTypeScore())];
    else if (m_type == Model::TYPE_STREET)
    {
      ASSERT(m_classifType.street < StreetType::Count, ());
      result += kStreetType[base::Underlying(m_classifType.street)];
    }

    if (m_allTokensUsed)
      result += kAllTokensUsed;

    auto const nameRank = kNameScore[static_cast<size_t>(GetNameScore())] + kErrorsMade * GetErrorsMadePerToken() +
                          kMatchedFraction * m_matchedFraction;
    result += nameRank;

    result += kCommonTokens * m_commonTokensFactor;

    if (m_isAltOrOldName)
      result += kAltOldName;
  }
  else
  {
    if (!viewportMode)
      result += kCategoriesDistanceToPivot * distanceToPivot;

    result += kCategoriesRank * rank;
    result += kCategoriesPopularity * popularity;
    if (m_falseCats)
      result += kCategoriesFalseCats;
    if (m_hasName)
      result += kCategoriesHasName;
  }

  // Trying to fix https://github.com/organicmaps/organicmaps/issues/5251.
  if (m_nearbyMatch)
    result += kAltOldName;

  return result;
}

// We build LevensteinDFA based on feature tokens to match query.
// Feature tokens can be longer than query tokens that's why every query token can be
// matched to feature token with maximal supported errors number.
// As maximal errors number depends only on tokens number (not tokens length),
// errorsMade per token is supposed to be a good metric.
double RankingInfo::GetErrorsMadePerToken() const
{
  if (!m_errorsMade.IsValid())
    return GetMaxErrorsForTokenLength(std::numeric_limits<size_t>::max());

  ASSERT_GREATER(m_numTokens, 0, ());
  return m_errorsMade.m_errorsMade / static_cast<double>(m_numTokens);
}

NameScore RankingInfo::GetNameScore() const
{
  // See Pois_Rank test.
  if (!m_pureCats && Model::IsPoi(m_type) && m_classifType.poi <= PoiType::Attraction)
  {
    // Promote POI's name rank if all tokens were matched with TYPE_SUBPOI/TYPE_COMPLEXPOI only.
    for (int i = Model::TYPE_BUILDING; i < Model::TYPE_COUNT; ++i)
      if (!m_tokenRanges[i].Empty())
        return m_nameScore;

    // It's better for ranking when POIs would be equal by name score in the next cases:

    if (m_nameScore == NameScore::FULL_PREFIX)
    {
      // query = "rewe", pois = ["REWE", "REWE City", "REWE to Go"]
      // query = "carrefour", pois = ["Carrefour", "Carrefour Mini", "Carrefour Gurme"]

      // The reason behind that is that user usually does search for _any_ shop within some commercial network.
      // But cities or streets geocoding should distinguish this cases.
      return NameScore::FULL_MATCH;
    }

    if (m_nameScore != NameScore::ZERO && m_distanceToPivot < kWalkingDistanceM)
    {
      // query = "rimi", pois = ["Rimi", "Mini Rimi"]

      // Equal name score for POIs within some reasonable walking distance.
      return NameScore::FULL_MATCH;
    }
  }

  return m_nameScore;
}

Model::Type RankingInfo::GetTypeScore() const
{
  ASSERT(m_type < Model::TYPE_COUNT, ());
  return (m_pureCats && m_type == Model::TYPE_BUILDING ? Model::TYPE_UNCLASSIFIED : m_type);
}

PoiType RankingInfo::GetPoiTypeScore() const
{
  ASSERT(m_classifType.poi < PoiType::Count, ());
  // Equalize all *pure category* results to not distinguish different toilets (see ToiletAirport test).
  return (m_pureCats ? PoiType::PureCategory : m_classifType.poi);
}

PoiType ResultTypeResolver::GetPoiType(feature::TypesHolder const & th) const
{
  if (m_isEat(th))
    return PoiType::Eat;
  if (m_isHotel(th))
    return PoiType::Hotel;

  if (m_isRwStation(th) || m_isSbStation(th) || m_isAirport(th))
    return PoiType::TransportMajor;

  if (m_isPtStop(th) || m_isTaxi(th))
    return PoiType::TransportLocal;

  if (m_isAttraction(th))
    return PoiType::Attraction;

  if (m_isShopOrAmenity(th))
    return PoiType::ShopOrAmenity;

  if (m_isCarInfra(th))
    return PoiType::CarInfra;

  if (m_isServiceType(th))
    return PoiType::Service;

  return PoiType::General;
}

std::string DebugPrint(PoiType type)
{
  switch (type)
  {
  case PoiType::TransportMajor: return "TransportMajor";
  case PoiType::TransportLocal: return "TransportLocal";
  case PoiType::Eat: return "Eat";
  case PoiType::Hotel: return "Hotel";
  case PoiType::ShopOrAmenity: return "ShopOrAmenity";
  case PoiType::Attraction: return "Attraction";
  case PoiType::CarInfra: return "CarInfra";
  case PoiType::PureCategory: return "PureCategory";
  case PoiType::General: return "General";
  case PoiType::Service: return "Service";
  case PoiType::Count: return "Count";
  }
  UNREACHABLE();
}

std::string DebugPrint(StreetType type)
{
  switch (type)
  {
  case StreetType::Default: return "Default";
  case StreetType::Pedestrian: return "Pedestrian";
  case StreetType::Cycleway: return "Cycleway";
  case StreetType::Outdoor: return "Outdoor";
  case StreetType::Minors: return "Minors";
  case StreetType::Residential: return "Residential";
  case StreetType::Regular: return "Regular";
  case StreetType::Square: return "Square";
  case StreetType::Motorway: return "Motorway";
  case StreetType::Count: return "Count";
  }
  UNREACHABLE();
}

}  // namespace search
