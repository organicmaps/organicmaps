#include "search-v2/search_context_full.hpp"

#include "search-v2/category_set.hpp"
#include "search-v2/feature_id.hpp"
#include "search-v2/ids_set.hpp"
#include "search-v2/multilang.hpp"
#include "search-v2/postcode_set.hpp"
#include "search-v2/world_places.hpp"

#include "indexer/classificator.hpp"
#include "indexer/feature_algo.hpp"
#include "indexer/feature_data.hpp"
#include "indexer/feature_impl.hpp"
#include "indexer/feature_utils.hpp"
#include "indexer/ftypes_matcher.hpp"
#include "indexer/search_feature_names.hpp"

#include "coding/string_utf8_multilang.hpp"

#include "geometry/mercator.hpp"

#include "base/assert.hpp"
#include "base/buffer_vector.hpp"
#include "base/stl_helpers.hpp"
#include "base/string_utils.hpp"

#include <algorithm>
#include <limits>
#include <tuple>

namespace search::v2
{
namespace
{
// By Type.
char const * const kTypeTags[] = {SEARCH_V2_POI_FILE_TAG, SEARCH_V2_STREET_FILE_TAG, SEARCH_V2_PLACE_FILE_TAG};

template <class ContT>
std::array<index::NamesSearchIndex, 3> OpenIndexes(ContT & cont, std::string const & suffix)
{
  return {index::NamesSearchIndex(cont, kTypeTags[Type::POI] + suffix),
          index::NamesSearchIndex(cont, kTypeTags[Type::STREET] + suffix),
          index::NamesSearchIndex(cont, kTypeTags[Type::PLACE] + suffix)};
}

class IsAuxiliaryPoiChecker : public ftypes::BaseCheckerEx
{
  IsAuxiliaryPoiChecker()
    : ftypes::BaseCheckerEx({{"amenity", "atm"},
                             {"amenity", "bicycle_parking"},
                             {"amenity", "motorcycle_parking"},
                             {"amenity", "parcel_locker"},
                             {"amenity", "parking"},
                             {"amenity", "parking_entrance"},
                             {"amenity", "parking_space"},
                             {"amenity", "post_box"},
                             {"amenity", "recycling"},
                             {"amenity", "taxi"},
                             {"amenity", "vending_machine"},
                             {"highway", "bus_stop"},
                             {"power", "substation"},
                             {"public_transport", "platform"},
                             {"railway", "platform"},
                             {"railway", "subway_entrance"},
                             {"railway", "tram_stop"},
                             {"tourism", "information", "board"},
                             {"tourism", "information", "map"},
                             // The minor ways of a site take its name: the steps and the paths of a park.
                             {"highway", "bridleway"},
                             {"highway", "cycleway"},
                             {"highway", "footway"},
                             {"highway", "path"},
                             {"highway", "platform"},
                             {"highway", "service"},
                             {"highway", "steps"},
                             {"highway", "track"}})
    , m_building(classif().GetTypeByPath({"building"}))
    , m_address(classif().GetTypeByPath({"building", "address"}))
  {}

  // A building which has no type of its own but its name: the house "Día %" of the supermarket "Dia".
  uint32_t const m_building, m_address;

public:
  DECLARE_CHECKER_INSTANCE(IsAuxiliaryPoiChecker);

  bool IsAuxiliary(uint32_t bestType) const
  {
    return (*this)(bestType) || bestType == m_building || bestType == m_address;
  }
};

m2::PointD ToLonLat(m2::PointD const & point)
{
  auto const ll = mercator::ToLatLon(point);
  return {ll.m_lon, ll.m_lat};
}

// The points of a street feature, @see SearchContext::GetStreetGeometry.
void GetStreetGeometry(FeatureType & street, SearchContext::StreetPointsT & points)
{
  points.clear();
  street.ForEachPoint([&](m2::PointD const & point) { points.push_back(ToLonLat(point)); }, FeatureType::BEST_GEOMETRY);
  // An area has its triangles only: the diagonal of its rect.
  if (points.empty())
  {
    auto const rect = street.GetLimitRect(FeatureType::BEST_GEOMETRY);
    points.push_back(ToLonLat(rect.LeftBottom()));
    points.push_back(ToLonLat(rect.RightTop()));
  }
}
}  // namespace

std::vector<m2::RectD> StreetPoiSearch::GetRects(FeatureType & street, double lookupRadius)
{
  SearchContext::StreetPointsT points;
  GetStreetGeometry(street, points);
  std::vector<m2::RectD> rects;
  AddRects(points, lookupRadius, rects);
  return rects;
}

uint64_t GetPlacePopulation(FeatureType & place)
{
  if (auto const population = ftypes::GetPopulation(place); population != 0)
    return population;
  // A subdivision without a population tag has no default one: the radius of a place needs it.
  switch (ftypes::IsSuburbChecker::Instance().GetType(place))
  {
  case ftypes::SuburbType::Suburb: return 2000;
  case ftypes::SuburbType::Neighbourhood:
  case ftypes::SuburbType::Quarter: return 500;
  default: return 100;
  }
}

SearchContextFull::SearchContextFull(DataSource const & dataSource, MwmSet::MwmId const & mwmId)
  : SearchContextFull(nullptr, dataSource, dataSource.GetMwmHandleById(mwmId))
{}

SearchContextFull::SearchContextFull(ModelReaderPtr const & index, DataSource const & dataSource,
                                     MwmSet::MwmId const & mwmId)
  : SearchContextFull(&index, dataSource, dataSource.GetMwmHandleById(mwmId))
{}

SearchContextFull::SearchContextFull(DataSource const & dataSource, MwmSet::MwmHandle && handle)
  : SearchContextFull(nullptr, dataSource, std::move(handle))
{}

SearchContextFull::SearchContextFull(ModelReaderPtr const * index, DataSource const & dataSource,
                                     MwmSet::MwmHandle && handle)
  : MapFeaturesHolder(dataSource, std::move(handle))
  , SearchContextFile(index ? *index : m_features.GetContainer().GetReader(SEARCH_V2_FILE_TAG))
  , m_nameIndexes(OpenIndexes(m_cont, SEARCH_V2_NAMES_SUFFIX))
  , m_postcodeIndexes(OpenIndexes(m_cont, SEARCH_V2_POSTCODES_SUFFIX))
  , m_categoryIndex(m_cont, std::string(SEARCH_V2_POI_FILE_TAG) + SEARCH_V2_TYPES_SUFFIX)
  , m_streetPoiSearch(*this, m_nameIndexes[Type::STREET])
  , m_adminBounds(m_cont, m_meta)
  , m_streetLookupRadiusM(m_meta.GetStreetLookupRadiusM())
  , m_waysWithNameCount(m_meta.m_wayFeatureNumWithName)
  , m_dataSource(dataSource)
  , m_hasEdits(m_features.HasEdits())
  , m_poi2street(m_cont.GetReader(SEARCH_V2_POI_STREET_FID_FILE_TAG))
  , m_regionIds(m_cont.GetReader(SEARCH_V2_PLACE_BOUNDS_FILE_TAG))
  , m_outerPlaces(m_cont.GetReader(SEARCH_V2_PLACE_OUTER_FILE_TAG))
  , m_seatPlaces(m_cont.GetReader(SEARCH_V2_PLACE_SEAT_FILE_TAG))
  , m_feature2place{index::FeatureMapping(m_cont.GetReader(SEARCH_V2_POI_PLACE_MAP_FILE_TAG)),
                    index::FeatureMapping(m_cont.GetReader(SEARCH_V2_STREET_PLACE_MAP_FILE_TAG)),
                    index::FeatureMapping(m_cont.GetReader(SEARCH_V2_PLACE_PLACE_MAP_FILE_TAG))}
{
  // The maps of 261206 have no far links, @see ForEachFarPoi.
  uint32_t const poisCount = GetFeatureCount(Type::POI);
  if (m_cont.IsExist(SEARCH_V2_STREET_FAR_POI_FILE_TAG))
    m_street2farPois.emplace(m_cont.GetReader(SEARCH_V2_STREET_FAR_POI_FILE_TAG), poisCount);
  if (m_cont.IsExist(SEARCH_V2_PLACE_FAR_POI_FILE_TAG))
    m_place2farPois.emplace(m_cont.GetReader(SEARCH_V2_PLACE_FAR_POI_FILE_TAG), poisCount);

  // Use ASSERT, since all these constrains are checked on the generator side.

  ASSERT_EQUAL(m_meta.m_mwmFeatureCount, m_features.GetNumFeatures(), ());
  auto const & header = m_features.GetHandle().GetValue()->GetHeader();
  ASSERT_EQUAL(header.GetFeatureCount(), m_features.GetNumFeatures(), ());

  uint32_t const placesCount = GetFeatureCount(Type::PLACE);
  ASSERT_EQUAL(m_regionIds.size(), placesCount, ());
  ASSERT_EQUAL(m_outerPlaces.size(), placesCount, ());
  ASSERT_EQUAL(m_seatPlaces.size(), placesCount, ());

  for (auto const type : {Type::POI, Type::STREET, Type::PLACE})
  {
    ASSERT_LESS_OR_EQUAL(GetFeatureCount(type), idset::kMaxId, (type));

    auto const tag = std::string(kTypeTags[type]) + SEARCH_V2_PREDICTION_SUFFIX;
    if (m_cont.IsExist(tag))
    {
      m_predictions[type].emplace(m_cont.GetReader(tag), header.GetBounds());
      ASSERT_EQUAL(m_predictions[type]->GetFeatureCount(), GetFeatureCount(type), (type));
    }
  }
}

geom::PredictionIndex::Bounds SearchContextFull::GetPredictedBounds(Type type, CommonID id) const
{
  // Edited features may have moved since the prediction metadata was generated.
  auto const & prediction = m_predictions[type];
  if (!prediction || IsEdited(type, id))
    return geom::PredictionIndex::kAnywhere;
  return prediction->GetBounds(id);
}

geom::PredictionIndex::Bounds SearchContextFull::EncodePredictedBounds(Type type, m2::RectD const & rect) const
{
  auto const & prediction = m_predictions[type];
  return prediction ? prediction->EncodeBounds(mercator::FromLatLon(rect)) : geom::PredictionIndex::kAnywhere;
}

geom::PredictionIndex::Margin SearchContextFull::GetPredictedMargin(Type type, double meters) const
{
  auto const & prediction = m_predictions[type];
  return prediction ? prediction->GetMargin(meters) : geom::PredictionIndex::Margin();
}

double SearchContextFull::GetPredictedDistance(Type type, CommonID id, m2::PointD const & mercatorPoint) const
{
  // Edited features may have moved since the prediction metadata was generated.
  auto const & prediction = m_predictions[type];
  if (!prediction || IsEdited(type, id))
    return 0.0;
  return prediction->GetSquaredDistance(id, mercatorPoint);
}

index::NamesSearchIndex const & SearchContextFull::GetPostcodeIndex(Type type) const
{
  return m_postcodeIndexes[type];
}

uint32_t SearchContextFull::GetFeatureCount(Type type) const
{
  return search::v2::GetFeatureCount(m_features.GetHandle().GetValue()->GetHeader(), type);
}

uint32_t SearchContextFull::GetNativeFeatureId(Type type, CommonID id) const
{
  return search::v2::GetNativeFeatureId(m_features.GetHandle().GetValue()->GetHeader(), type, id);
}

SearchContextFull::CommonID SearchContextFull::GetLocalFeatureId(Type type, uint32_t nativeId) const
{
  return search::v2::GetLocalFeatureId(m_features.GetHandle().GetValue()->GetHeader(), type, nativeId);
}

std::optional<std::pair<Type, SearchContextFull::CommonID>> SearchContextFull::FindLocalFeature(uint32_t nativeId) const
{
  auto const & header = m_features.GetHandle().GetValue()->GetHeader();
  for (auto const type : {Type::POI, Type::STREET, Type::PLACE})
    if (auto const [begin, end] = GetFeatureRange(header, type); nativeId >= begin && nativeId < end)
      return std::pair{type, nativeId - begin};
  return {};
}

bool SearchContextFull::IsValidID(Type type, CommonID id) const
{
  return id < GetFeatureCount(type) && IsFeatureAvailable(type, id);
}

bool SearchContextFull::IsFeatureAvailable(Type type, CommonID id) const
{
  if (!m_hasEdits)
    return true;
  auto const status = m_features.GetFeatureStatus(GetNativeFeatureId(type, id));
  return status != FeatureStatus::Deleted && status != FeatureStatus::Obsolete;
}

bool SearchContextFull::IsEdited(Type type, CommonID id) const
{
  return m_hasEdits && m_features.GetFeatureStatus(GetNativeFeatureId(type, id)) != FeatureStatus::Untouched;
}

FeatureType & SearchContextFull::GetFeature(Type type, CommonID id) const
{
  auto const nativeId = GetNativeFeatureId(type, id);
  bool found;
  auto & feature = m_featureCache.Find(nativeId, found);
  // A map without edits has no modified feature to ask the editor for.
  if (!found)
    feature = m_hasEdits ? m_features.GetFeatureByIndex(nativeId) : m_features.GetOriginalFeatureByIndex(nativeId);
  ASSERT(feature, (type, id, nativeId));
  return *feature;
}

void SearchContextFull::ForEachImpl(Type type, m2::RectD const & rect, IdFnT && fn) const
{
  ForEachInRectsImpl(type, {rect}, std::move(fn));
}

void SearchContextFull::ForEachInRectsImpl(Type type, std::vector<m2::RectD> const & rects, IdFnT && fn) const
{
  auto const scale = m_features.GetHandle().GetValue()->GetHeader().GetLastScale();
  covering::AggCovering covering(scale);
  for (auto const & rect : rects)
  {
    // Around a point or the area of a place.
    ASSERT(rect.IsValid(), (rect));
    covering.Add(mercator::FromLatLon(rect));
  }

  // The index has the features of all kinds: the other ones are dropped while it is read.
  auto const range = GetFeatureRange(m_features.GetHandle().GetValue()->GetHeader(), type);
  // By the handle of the context: a lookup with a handle of its own would lock one more value of the map.
  m_dataSource.ForEachFeatureIndexInCoveringForMWM([&](uint32_t index) { fn(index - range.first); }, covering, scale,
                                                   m_features.GetHandle(), range, &m_checkUnique);
}

m2::PointD SearchContextFull::GetCenter(Type type, CommonID id) const
{
  bool found;
  auto & center = m_centerCache.Find(GetNativeFeatureId(type, id), found);
  if (!found)
    center = ToLonLat(feature::GetCenter(GetFeature(type, id)));
  return center;
}

std::string SearchContextFull::GetName(Type type, CommonID id) const
{
  return GetName(type, id, {});
}

std::string SearchContextFull::GetName(Type type, CommonID id, LangsT const & langs) const
{
  return std::string(
      util::GetBestName(GetFeature(type, id).GetNames(), m_features.GetId().GetInfo()->GetRegionData(), langs));
}

void SearchContextFull::ForEachName(Type type, CommonID id, NameFnT const & fn, bool aliases) const
{
  // A callback can access another feature and evict this one from the cache.
  auto & feature = GetFeature(type, id);
  auto const names = feature.GetNames();
  // The aliases are in the metadata of the feature, which is read for them.
  std::vector<std::string> aliasNames;
  if (aliases)
    indexer::ForEachSearchAlias(feature, [&](int8_t, std::string_view alias) { aliasNames.emplace_back(alias); });
  // A road of the route of the query has the name which the query gives the route, the one of its address too: a
  // nameless road "NJ 31" is the street of "state highway 31 77".
  if (type == Type::STREET && m_tokenizer.GetRoute() && idset::Find(GetRouteStreets(), id))
    aliasNames.insert(aliasNames.end(), m_tokenizer.GetRoute()->m_names.begin(), m_tokenizer.GetRoute()->m_names.end());
  if (names.IsEmpty() && aliasNames.empty())
    fn({}, NameKind::Name);  // Unnamed addresses still need house-number and street matching.
  else
  {
    // The names which a user of any language asks by, like the v1 search takes them.
    auto const isUserLang = [this](int8_t lang)
    {
      return m_userLangs.empty() || lang == StringUtf8Multilang::kDefaultCode ||
             lang == StringUtf8Multilang::kInternationalCode || lang == StringUtf8Multilang::kEnglishCode ||
             base::IsExist(m_userLangs, lang);
    };
    names.ForEach([&](int8_t lang, std::string_view name)
    {
      auto const kind = lang == StringUtf8Multilang::kAltNameCode ? NameKind::Alt
                      : lang == StringUtf8Multilang::kOldNameCode ? NameKind::Old
                      : isUserLang(lang)                          ? NameKind::Name
                                                                  : NameKind::Foreign;
      fn(std::string(name), kind);
    });
    for (auto const & alias : aliasNames)
      fn(alias, NameKind::Name);
  }
}

idset::VectorWithErrors<SearchContextFull::CommonID> const & SearchContextFull::GetRouteStreets() const
{
  auto const & route = m_tokenizer.GetRoute();
  auto const key = route ? route->m_key : std::string();
  if (m_routeKey == key)
    return m_routeStreets;

  m_routeKey = key;
  m_routeStreets.clear();
  if (!key.empty())
  {
    auto const & index = m_nameIndexes[Type::STREET];
    index.ForEachData(index.TokenSearch(key).m_range, [this](auto const & ids)
    {
      for (CommonID const id : ids)
        if (IsFeatureAvailable(Type::STREET, id))
          m_routeStreets(idset::IdValue<CommonID>(id, 0));
    });
    m_routeStreets.Normalize();
  }
  return m_routeStreets;
}

feature::TypesHolder SearchContextFull::GetFeatureTypes(Type type, CommonID id) const
{
  return feature::TypesHolder(GetFeature(type, id));
}

bool SearchContextFull::HasName(Type type, CommonID id) const
{
  return GetFeature(type, id).HasName();
}

uint64_t SearchContextFull::GetPopulation(PlaceID id) const
{
  return GetPlacePopulation(GetFeature(Type::PLACE, id));
}

uint32_t SearchContextFull::GetRank(Type type, CommonID id) const
{
  auto const rank = GetFeature(type, id).GetRank();
  if (rank == 0 && type == Type::PLACE)
    return feature::PopulationToRank(GetPopulation(id));
  return rank;
}

uint8_t SearchContextFull::GetCapitalLevel(PlaceID id) const
{
  uint8_t level = 0;
  GetFeature(Type::PLACE, id)
      .ForEachType([&level](uint32_t type)
  {
    if (level != 0 || ftype::GetLevel(type) != 4 || !ftypes::IsCapitalChecker::Instance()(type))
      return;
    // The level is the last part of the type: "place-city-capital-4".
    auto const name = classif().GetReadableObjectName(type);
    uint32_t value = 0;
    if (strings::to_uint(name.substr(name.rfind('-') + 1), value))
      level = static_cast<uint8_t>(std::min<uint32_t>(value, std::numeric_limits<uint8_t>::max()));
  });
  return level;
}

uint8_t SearchContextFull::GetPopularity(Type type, CommonID id) const
{
  if (!m_popularityLoaded)
  {
    m_popularity = RankTable::Load(m_features.GetHandle().GetValue()->m_cont, POPULARITY_RANKS_FILE_TAG);
    m_popularityLoaded = true;
  }
  return m_popularity ? m_popularity->Get(GetNativeFeatureId(type, id)) : 0;
}

bool IsAuxiliaryPoi(feature::TypesHolder types)
{
  types.SortBySpec();
  return IsAuxiliaryPoiChecker::Instance().IsAuxiliary(types.GetBestType());
}

bool SearchContextFull::IsAuxiliary(Type type, CommonID id) const
{
  return type != Type::PLACE && v2::IsAuxiliaryPoi(GetFeatureTypes(type, id));
}

CategoryNameMatch SearchContextFull::GetCategoryNameMatch(PoiID id, Tokenizer::TokensMask tokens,
                                                          CategoryContext const & categoryCtx) const
{
  return categoryCtx.GetNameMatch(GetFeatureTypes(Type::POI, id), m_tokenizer, tokens, m_settings);
}

std::string SearchContextFull::GetPoiHN(PoiID id) const
{
  auto & feature = GetFeature(Type::POI, id);
  auto const & houseNumber = feature.GetHouseNumber();
  if (houseNumber.empty() && ftypes::IsAddressInterpolChecker::Instance()(feature))
    return feature.GetRef();
  return houseNumber;
}

bool SearchContextFull::IsAddressInterpolation(PoiID id) const
{
  return ftypes::IsAddressInterpolChecker::Instance()(GetFeature(Type::POI, id));
}

uint8_t SearchContextFull::MatchHouseNumber(PoiID id, hn::QueryParse const & query) const
{
  auto & feature = GetFeature(Type::POI, id);
  auto const interpol = ftypes::IsAddressInterpolChecker::Instance().GetInterpolType(feature);
  if (interpol == feature::InterpolType::None)
    return MatchHN(id, query, strings::ToUtf8(NormalizeAndSimplifyString(feature.GetHouseNumber())));

  // A line holds a plain number, like a range of numbers: not "10-02".
  uint64_t number;
  if (!query.IsValid() || !query.CanBeInRange() || !strings::to_uint(strings::ToUtf8(query.m_anchor), number))
    return hn::kNoMatch;

  // As in native search, interpolation is weaker evidence than a mapped address.
  return feature::HouseNumberMatchesInterpolation(feature.GetRef(), number, interpol) ? 1 : hn::kNoMatch;
}

StreetID SearchContextFull::GetPoiStreet(PoiID id) const
{
  auto const street = m_poi2street.Get(id);
  return street != kInvalidStreetID && IsFeatureAvailable(Type::STREET, street) ? street : kInvalidStreetID;
}

void SearchContextFull::GetStreetGeometry(StreetID id, StreetPointsT & points) const
{
  v2::GetStreetGeometry(GetFeature(Type::STREET, id), points);
}

RegionID SearchContextFull::GetPlaceRegion(PlaceID id) const
{
  ASSERT_LESS(id, GetFeatureCount(Type::PLACE), ());
  return m_regionIds[id] ? m_regionIds.rank(id) : kInvalidRegionID;
}

m2::RectD SearchContextFull::GetPoiBounds(PoiID id) const
{
  return mercator::ToLatLon(GetFeature(Type::POI, id).GetLimitRect(FeatureType::BEST_GEOMETRY));
}

uint32_t SearchContextFull::GetPoiBestType(PoiID id) const
{
  feature::TypesHolder types(GetFeature(Type::POI, id));
  types.SortBySpec();
  return types.GetBestType();
}

double SearchContextFull::GetStreetDistance(StreetID id, m2::PointD const & point) const
{
  return GetDistanceEx(Type::STREET, id, point).second;
}

std::pair<m2::PointD, double> SearchContextFull::GetStreetDistanceEx(StreetID id, m2::PointD const & point) const
{
  return GetDistanceEx(Type::STREET, id, point);
}

std::pair<m2::PointD, double> SearchContextFull::GetPoiDistanceEx(PoiID id, m2::PointD const & point) const
{
  return GetDistanceEx(Type::POI, id, point);
}

std::pair<m2::PointD, double> SearchContextFull::GetDistanceEx(Type type, CommonID id, m2::PointD const & point) const
{
  auto const [nearest, distance] =
      feature::GetMinDistanceMetersEx(GetFeature(type, id), mercator::FromLatLon(point.y, point.x));
  return {{nearest.m_lon, nearest.m_lat}, distance};
}

PlaceID SearchContextFull::GetPlace(Type type, CommonID id) const
{
  PlaceID parent = m_feature2place[type].Get(id);
  if (type == Type::POI && parent == kInvalidPlaceID)
  {
    auto const street = GetPoiStreet(id);
    if (street != kInvalidStreetID)
      parent = m_feature2place[Type::STREET].Get(street);
  }
  return GetAvailablePlace(parent);
}

PlaceID SearchContextFull::GetPoiPlace(PoiID id) const
{
  return GetAvailablePlace(m_feature2place[Type::POI].Get(id));
}

PlaceID SearchContextFull::GetAvailablePlace(PlaceID place) const
{
  // An edited-away place must not hide the remaining ancestors or be loaded as a feature.
  while (place != kInvalidPlaceID && !IsFeatureAvailable(Type::PLACE, place))
    place = m_feature2place[Type::PLACE].Get(place);
  return place;
}

PlaceID SearchContextFull::GetBoundaryPlace(m2::PointD const & point) const
{
  // The generator takes the same one, @see generator::search_v2::GetStreetPlaceExceptions. The boundaries go from
  // the smallest one: the polygon of a boundary is read only for a cell of its border, and not after the first
  // boundary which holds the point.
  struct Boundary
  {
    uint64_t m_area;
    PlaceID m_place;
    bool m_checkRegion;
  };
  buffer_vector<Boundary, 8> boundaries;
  m_adminBounds.ForEachWeak(point, [&](bool checkRegion, PlaceID place)
  {
    if (IsFeatureAvailable(Type::PLACE, place))
      boundaries.push_back({m_adminBounds.GetAdminBound(GetPlaceRegion(place)).m_area, place, checkRegion});
  });
  std::sort(boundaries.begin(), boundaries.end(), [](Boundary const & a, Boundary const & b)
  { return std::tie(a.m_area, a.m_place) < std::tie(b.m_area, b.m_place); });

  for (auto const & boundary : boundaries)
    if (!boundary.m_checkRegion || m_adminBounds.GetRegion(GetPlaceRegion(boundary.m_place)).Contains(point))
      return boundary.m_place;
  return kInvalidPlaceID;
}

PlaceID SearchContextFull::GetAddressPlace(Type type, CommonID id) const
{
  auto const place = GetPlace(type, id);
  if (place != kInvalidPlaceID || type == Type::PLACE)
    return place;

  StreetID const street = type == Type::STREET ? id : GetPoiStreet(id);
  if (street == kInvalidStreetID)
    return kInvalidPlaceID;
  bool found;
  auto & boundaryPlace = m_boundaryPlaceCache.Find(street, found);
  if (!found)
    boundaryPlace = GetBoundaryPlace(GetCenter(Type::STREET, street));
  return boundaryPlace;
}

void SearchContextFull::ForEachQueryPlace(Type type, CommonID id, PlaceNamesFn const & fn) const
{
  auto const center = GetCenter(type, id);
  if (m_worldPlaces)
    m_worldPlaces->ForEachHolding(center, m_ownWorldPlaces, fn);
  if (!m_stateAreas || !m_places || !m_placeNameMatches)
    return;
  buffer_vector<PlaceID, 8> states;
  for (size_t i = 0; i < m_tokenizer.GetCount(); ++i)
  {
    auto const * ids = m_placeNameMatches->Find(m_tokenizer.GetToken(i), !m_tokenizer.IsPrefix(i));
    if (!ids)
      continue;
    for (auto const & value : *ids)
    {
      auto const state = value.Get();
      if ((type != Type::PLACE || state != id) && m_places->IsState(state) &&
          m_stateAreas->GetRect(state).IsPointInside(center) && m_stateAreas->Holds(state, center))
      {
        states.push_back(state);
      }
    }
  }
  base::SortUnique(states);
  for (auto const state : states)
  {
    std::vector<std::string> names;
    ForEachName(Type::PLACE, state, [&names](std::string const & name, NameKind kind)
    {
      if (kind != NameKind::Old)
        names.push_back(name);
    }, false /* aliases */);
    fn(names, GetRank(Type::PLACE, state), GetPopularity(Type::PLACE, state));
  }
}

SearchContextFull::CutMatches const & SearchContextFull::GetCutMatches() const
{
  auto const & words = m_tokenizer.GetCutTokens();
  bool const prefix = !words.empty() && m_tokenizer.IsCutPrefix(words.size() - 1);
  auto & cut = m_cutMatches;
  if (cut.m_words == words && cut.m_prefix == prefix)
    return cut;

  cut = {};
  cut.m_words = words;
  cut.m_prefix = prefix;
  cut.m_places.resize(words.size());
  cut.m_postcodes.resize(words.size());
  for (size_t i = 0; i < words.size(); ++i)
  {
    bool const isToken = !m_tokenizer.IsCutPrefix(i);
    // The names of the places like a place set reads them, the exact ones only: a word out of the samples has no
    // errors to count.
    CutMatches::Data ids;
    PoiNameSet::LoadNames(m_nameIndexes[Type::PLACE], *this, words[i], isToken, ids);
    for (auto const id : ids)
      if (id.GetErrors() == 0 && IsFeatureAvailable(Type::PLACE, id.Get()))
        cut.m_places[i](idset::IdValue<CommonID>(id.Get(), 0 /* typos */));
    cut.m_places[i].CheckNormalized();

    // The postcodes of some words in a row, joined like the index has them: "KT1 2AB".
    std::string key;
    for (size_t n = 0; n < CutMatches::kMaxPostcodeWords && i + n < words.size(); ++n)
    {
      key += strings::ToUtf8(words[i + n]);
      bool const last = m_tokenizer.IsCutPrefix(i + n);
      PostcodeSet::LoadHolders(*this, key, !last || words[i + n].size() < PostcodeSet::kMinPrefixLength,
                               cut.m_postcodes[i][n]);
    }
  }
  return cut;
}

uint32_t SearchContextFull::GetAddressCutTokens(Type type, CommonID id) const
{
  auto const & cut = GetCutMatches();
  size_t const count = cut.m_words.size();
  if (count == 0)
    return 0;

  auto holders = GetHolderPlaces(type, id);
  std::sort(holders.begin(), holders.end());
  auto const center = GetCenter(type, id);
  auto const has = [](CutMatches::Data const & ids, CommonID id)
  { return std::binary_search(ids.begin(), ids.end(), id, idset::LessIdValue()); };
  auto const street = type == Type::POI ? GetPoiStreet(id) : kInvalidStreetID;

  uint32_t res = 0;
  for (size_t i = 0; i < count; ++i)
  {
    // A place which holds the feature by the links of the map, or a state of the map by its area: the World map.
    for (auto const value : cut.m_places[i])
    {
      auto const place = value.Get();
      if (type == Type::PLACE && place == id)
        continue;
      if (std::binary_search(holders.begin(), holders.end(), place) ||
          (m_stateAreas && m_places && m_places->IsState(place) && m_stateAreas->GetRect(place).IsPointInside(center) &&
           m_stateAreas->Holds(place, center)))
      {
        res |= uint32_t{1} << i;
        break;
      }
    }

    // The postcode of the feature, of its street or of a place which holds it.
    for (size_t n = 0; n < CutMatches::kMaxPostcodeWords && i + n < count; ++n)
    {
      auto const & ids = cut.m_postcodes[i][n];
      bool found = has(ids[type], id) || (street != kInvalidStreetID && has(ids[Type::STREET], street));
      for (auto const place : holders)
        found = found || has(ids[Type::PLACE], place);
      if (found)
        for (size_t k = 0; k <= n; ++k)
          res |= uint32_t{1} << (i + k);
    }
  }
  if (m_worldPlaces)
    res |= m_worldPlaces->GetHoldingCutTokens(center, GetMwmId(), m_ownWorldPlaces);
  return res;
}

bool SearchContextFull::MayNamePlace(Tokenizer::TokensMask tokens, PlaceID place) const
{
  if (!m_placeNameMatches)
    return true;
  for (size_t i = 0; i < m_tokenizer.GetCount(); ++i)
  {
    if ((tokens >> i & 1) == 0)
      continue;
    auto const * ids = m_placeNameMatches->Find(m_tokenizer.GetToken(i), !m_tokenizer.IsPrefix(i));
    if (!ids || std::binary_search(ids->begin(), ids->end(), place, idset::LessIdValue()))
      return true;
  }
  return false;
}

bool SearchContextFull::IsOuterLocality(PlaceID id) const
{
  return IsOuterPlace(id) && IsSettlement(id);
}

bool SearchContextFull::IsSettlement(PlaceID id) const
{
  auto const locality = ftypes::IsLocalityChecker::Instance().GetType(GetFeature(Type::PLACE, id));
  return locality == ftypes::LocalityType::City || locality == ftypes::LocalityType::Town ||
         locality == ftypes::LocalityType::Village;
}

SearchContextFull::PlacesT SearchContextFull::GetParentPlaces(Type type, CommonID id) const
{
  return GetParentPlaces(type, id, false /* seatUnits */);
}

SearchContextFull::PlacesT SearchContextFull::GetHolderPlaces(Type type, CommonID id) const
{
  return GetParentPlaces(type, id, true /* seatUnits */);
}

SearchContextFull::PlacesT SearchContextFull::GetParentPlaces(Type type, CommonID id, bool seatUnits) const
{
  // The links go on to the places which the map does not hold whole, for the joins of a query. The region of the map
  // names an outer state, but maybe not the city of a city map: an address names an outer locality after the places
  // of the map, "Chiyoda, Tokyo, Kantō Region, Japan" of the Japan_Kanto_Tokyo map, and the caller drops the one which
  // the region names. The holders take an outer locality too: World has it as a place of the map and does not hold
  // the features of the map by it, @see WorldPlaces::GetOwn. A unit right after its seat names the seat again: an
  // address leaves it out.
  PlacesT result;
  PlacesT outer;
  PlaceID previous = type == Type::PLACE ? id : kInvalidPlaceID;
  auto const isAfterSeat = [&](PlaceID place)
  {
    return !seatUnits && previous != kInvalidPlaceID && IsSeatOfParent(previous) &&
           GetPlace(Type::PLACE, previous) == place;
  };
  auto const add = [&](PlaceID place)
  {
    if (isAfterSeat(place))
      return;
    if (!IsOuterPlace(place))
      result.push_back(place);
    else if (IsOuterLocality(place) && !base::IsExist(outer, place))
      outer.push_back(place);
  };
  for (auto parent = GetAddressPlace(type, id); parent != kInvalidPlaceID; parent = GetPlace(Type::PLACE, parent))
  {
    add(parent);
    previous = parent;
  }

  // A place with a link has no other parents: when the map names none of them, like the unit of a seat inside a
  // state which the map cuts, the region of the map names the rest. The boundaries around the point of a town are
  // its own quarters.
  if (result.empty() && (type != Type::PLACE || GetPlace(Type::PLACE, id) == kInvalidPlaceID))
  {
    // No address links: use the enclosing boundaries, the smallest first like the chain above. A place lies
    // inside its own boundary, and a smaller one around its point is not its parent (areas in km^2): the point of a
    // county is in one of its towns.
    uint64_t ownArea = 0;
    if (type == Type::PLACE)
      if (auto const region = GetPlaceRegion(id); region != kInvalidRegionID)
        ownArea = m_adminBounds.GetAdminBound(region).m_area;
    buffer_vector<std::pair<uint64_t, PlaceID>, 8> enclosing;
    m_adminBounds.ForEachStrong(GetCenter(type, id), [&](PlaceID place) { return GetPlaceRegion(place); },
                                [&](PlaceID place)
    {
      auto const area = m_adminBounds.GetAdminBound(GetPlaceRegion(place)).m_area;
      if ((type != Type::PLACE || (place != id && area >= ownArea)) && IsFeatureAvailable(Type::PLACE, place) &&
          (!IsOuterPlace(place) || IsOuterLocality(place)))
      {
        enclosing.emplace_back(area, place);
      }
    });
    base::SortUnique(enclosing);
    previous = type == Type::PLACE ? id : kInvalidPlaceID;
    for (auto const & [area, place] : enclosing)
    {
      add(place);
      previous = place;
    }
  }
  result.append(outer);
  return result;
}

SearchContextFull::ParentsVectorT SearchContextFull::GetParents(Type type, ItemT const & item,
                                                                LangsT const & langs) const
{
  ParentsVectorT result;
  for (auto const place : GetParentPlaces(type, item.m_id))
    result.emplace_back(0, GetName(Type::PLACE, place, langs));
  return result;
}
}  // namespace search::v2
