#include "search-v2/search_context_full.hpp"

#include "search-v2/feature_id.hpp"
#include "search-v2/ids_set.hpp"
#include "search-v2/multilang.hpp"

#include "indexer/feature_algo.hpp"
#include "indexer/feature_data.hpp"
#include "indexer/feature_impl.hpp"
#include "indexer/feature_utils.hpp"
#include "indexer/ftypes_matcher.hpp"
#include "indexer/search_feature_names.hpp"

#include "geometry/mercator.hpp"

#include "base/assert.hpp"
#include "base/buffer_vector.hpp"
#include "base/stl_helpers.hpp"

#include <algorithm>
#include <tuple>

namespace search::v2
{
namespace
{
m2::PointD ToLonLat(m2::PointD const & point)
{
  auto const ll = mercator::ToLatLon(point);
  return {ll.m_lon, ll.m_lat};
}
}  // namespace

SearchContextFull::SearchContextFull(DataSource const & dataSource, MwmSet::MwmId const & mwmId)
  : SearchContextFull(nullptr, dataSource, mwmId)
{}

SearchContextFull::SearchContextFull(ModelReaderPtr const & index, DataSource const & dataSource,
                                     MwmSet::MwmId const & mwmId)
  : SearchContextFull(&index, dataSource, mwmId)
{}

SearchContextFull::SearchContextFull(ModelReaderPtr const * index, DataSource const & dataSource,
                                     MwmSet::MwmId const & mwmId)
  : MapFeaturesHolder(dataSource, mwmId)
  , SearchContextFile(index ? *index : m_features.GetContainer().GetReader(SEARCH_V2_FILE_TAG))
  , m_poiNameIndex(m_cont, std::string(SEARCH_V2_POI_FILE_TAG) + SEARCH_V2_NAMES_SUFFIX)
  , m_placeNameIndex(m_cont, std::string(SEARCH_V2_PLACE_FILE_TAG) + SEARCH_V2_NAMES_SUFFIX)
  , m_categoryIndex(m_cont, std::string(SEARCH_V2_POI_FILE_TAG) + SEARCH_V2_TYPES_SUFFIX)
  , m_poiPostcodeIndex(m_cont, std::string(SEARCH_V2_POI_FILE_TAG) + SEARCH_V2_POSTCODES_SUFFIX)
  , m_streetPostcodeIndex(m_cont, std::string(SEARCH_V2_STREET_FILE_TAG) + SEARCH_V2_POSTCODES_SUFFIX)
  , m_placePostcodeIndex(m_cont, std::string(SEARCH_V2_PLACE_FILE_TAG) + SEARCH_V2_POSTCODES_SUFFIX)
  , m_streetNameIndex(m_cont, std::string(SEARCH_V2_STREET_FILE_TAG) + SEARCH_V2_NAMES_SUFFIX)
  , m_streetPoiSearch(*this, m_streetNameIndex)
  , m_adminBounds(m_cont, m_meta)
  , m_streetLookupRadiusM(m_meta.GetStreetLookupRadiusM())
  , m_waysWithNameCount(m_meta.m_wayFeatureNumWithName)
  , m_dataSource(dataSource)
  , m_hasEdits(m_features.HasEdits())
  , m_localityChecker(ftypes::IsLocalityChecker::Instance())
  , m_regionChecker(ftypes::IsRegionChecker::Instance())
  , m_poi2street(m_cont.GetReader(SEARCH_V2_POI_STREET_FID_FILE_TAG))
  , m_regionIds(m_cont.GetReader(SEARCH_V2_PLACE_BOUNDS_FILE_TAG))
  , m_outerPlaces(m_cont.GetReader(SEARCH_V2_PLACE_OUTER_FILE_TAG))
  , m_seatPlaces(m_cont.GetReader(SEARCH_V2_PLACE_SEAT_FILE_TAG))
  , m_street2place(m_cont.GetReader(SEARCH_V2_STREET_PLACE_MAP_FILE_TAG))
  , m_place2place(m_cont.GetReader(SEARCH_V2_PLACE_PLACE_MAP_FILE_TAG))
  , m_poi2place(m_cont.GetReader(SEARCH_V2_POI_PLACE_MAP_FILE_TAG))
{
  CHECK_EQUAL(m_meta.m_mwmFeatureCount, m_features.GetNumFeatures(), ());
  auto const & header = m_features.GetHandle().GetValue()->GetHeader();
  CHECK_EQUAL(header.GetFeatureCount(), m_features.GetNumFeatures(), ());
  CHECK_EQUAL(m_regionIds.size(), GetFeatureCount(Type::PLACE), ());
  CHECK_EQUAL(m_outerPlaces.size(), GetFeatureCount(Type::PLACE), ());
  CHECK_EQUAL(m_seatPlaces.size(), GetFeatureCount(Type::PLACE), ());

  char const * const prefixes[] = {SEARCH_V2_POI_FILE_TAG, SEARCH_V2_STREET_FILE_TAG, SEARCH_V2_PLACE_FILE_TAG};
  for (auto const type : {Type::POI, Type::STREET, Type::PLACE})
  {
    CHECK_LESS_OR_EQUAL(GetFeatureCount(type), idset::kMaxId, (type));

    auto const tag = std::string(prefixes[type]) + SEARCH_V2_PREDICTION_SUFFIX;
    if (m_cont.IsExist(tag))
    {
      m_predictions[type].emplace(m_cont.GetReader(tag), header.GetBounds());
      CHECK_EQUAL(m_predictions[type]->GetFeatureCount(), GetFeatureCount(type), (type));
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

double SearchContextFull::GetPredictedDistance(Type type, CommonID id, m2::PointD const & mercatorPoint) const
{
  // Edited features may have moved since the prediction metadata was generated.
  auto const & prediction = m_predictions[type];
  if (!prediction || IsEdited(type, id))
    return 0.0;
  return prediction->GetSquaredDistance(id, mercatorPoint);
}

bool SearchContextFull::MayIntersect(Type type, CommonID id, m2::RectD const & rect) const
{
  // Edited features may have moved since the prediction metadata was generated.
  auto const & prediction = m_predictions[type];
  return !prediction || m_features.GetFeatureStatus(GetNativeFeatureId(type, id)) != FeatureStatus::Untouched ||
         prediction->MayIntersect(id, mercator::FromLatLon(rect));
}

index::NamesSearchIndex const & SearchContextFull::GetPostcodeIndex(Type type) const
{
  switch (type)
  {
  case Type::POI: return m_poiPostcodeIndex;
  case Type::STREET: return m_streetPostcodeIndex;
  case Type::PLACE: return m_placePostcodeIndex;
  }
  UNREACHABLE();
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
  m_dataSource.ForEachFeatureIndexInCoveringForMWM([&](uint32_t index) { fn(index - range.first); }, covering, scale,
                                                   m_features.GetId(), range, &m_checkUnique);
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
  if (names.IsEmpty() && aliasNames.empty())
    fn({});  // Unnamed addresses still need house-number and street matching.
  else
  {
    names.ForEach([&](int8_t, std::string_view name) { fn(std::string(name)); });
    for (auto const & alias : aliasNames)
      fn(alias);
  }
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
  auto & feature = GetFeature(Type::PLACE, id);
  if (auto const population = ftypes::GetPopulation(feature); population != 0)
    return population;
  // A subdivision without a population tag has no default one: the radius of a place needs it.
  switch (ftypes::IsSuburbChecker::Instance().GetType(feature))
  {
  case ftypes::SuburbType::Suburb: return 2000;
  case ftypes::SuburbType::Neighbourhood:
  case ftypes::SuburbType::Quarter: return 500;
  default: return 100;
  }
}

uint32_t SearchContextFull::GetRank(Type type, CommonID id) const
{
  auto const rank = GetFeature(type, id).GetRank();
  if (rank == 0 && type == Type::PLACE)
    return feature::PopulationToRank(GetPopulation(id));
  return rank;
}

SearchContext::PlaceKind SearchContextFull::GetPlaceKind(PlaceID id) const
{
  feature::TypesHolder const types(GetFeature(Type::PLACE, id));
  switch (m_localityChecker.GetType(types))
  {
  case ftypes::LocalityType::City: return PlaceKind::City;
  case ftypes::LocalityType::State: return PlaceKind::State;
  default: return m_regionChecker(types) ? PlaceKind::State : PlaceKind::Other;
  }
}

std::string SearchContextFull::GetPoiHN(PoiID id, std::string const * /* hint */) const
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
    return query.Match(m_settings, strings::ToUtf8(NormalizeAndSimplifyString(feature.GetHouseNumber())));

  uint64_t number;
  if (!query.IsValid() || !strings::to_uint(strings::ToUtf8(query.m_anchor), number))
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
  points.clear();
  auto & street = GetFeature(Type::STREET, id);
  street.ForEachPoint([&](m2::PointD const & point) { points.push_back(ToLonLat(point)); }, FeatureType::BEST_GEOMETRY);
  // An area has its triangles only: the diagonal of its rect.
  if (points.empty())
  {
    auto const rect = street.GetLimitRect(FeatureType::BEST_GEOMETRY);
    points.push_back(ToLonLat(rect.LeftBottom()));
    points.push_back(ToLonLat(rect.RightTop()));
  }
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
  return feature::GetMinDistanceMeters(GetFeature(Type::STREET, id), mercator::FromLatLon(point.y, point.x));
}

PlaceID SearchContextFull::GetPlace(Type type, CommonID id) const
{
  PlaceID parent = kInvalidPlaceID;
  switch (type)
  {
  case Type::POI:
  {
    parent = m_poi2place.Get(id);
    if (parent == kInvalidPlaceID)
    {
      auto const street = GetPoiStreet(id);
      if (street != kInvalidStreetID)
        parent = m_street2place.Get(street);
    }
    break;
  }
  case Type::STREET: parent = m_street2place.Get(id); break;
  case Type::PLACE: parent = m_place2place.Get(id); break;
  }
  // An edited-away place must not hide the remaining ancestors or be loaded as a feature.
  while (parent != kInvalidPlaceID && !IsFeatureAvailable(Type::PLACE, parent))
    parent = m_place2place.Get(parent);
  return parent;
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

std::vector<PlaceID> SearchContextFull::GetParentPlaces(Type type, CommonID id) const
{
  // The links go on to the places which the map does not hold whole, for the joins of a query. The region of the
  // map names them. A unit right after its seat names the seat again.
  std::vector<PlaceID> result;
  PlaceID previous = type == Type::PLACE ? id : kInvalidPlaceID;
  auto const isAfterSeat = [&](PlaceID place)
  { return previous != kInvalidPlaceID && IsSeatOfParent(previous) && GetPlace(Type::PLACE, previous) == place; };
  for (auto parent = GetAddressPlace(type, id); parent != kInvalidPlaceID; parent = GetPlace(Type::PLACE, parent))
  {
    if (!isAfterSeat(parent) && !IsOuterPlace(parent))
      result.push_back(parent);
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
      if ((type != Type::PLACE || (place != id && area >= ownArea)) && !IsOuterPlace(place) &&
          IsFeatureAvailable(Type::PLACE, place))
      {
        enclosing.emplace_back(area, place);
      }
    });
    base::SortUnique(enclosing);
    previous = type == Type::PLACE ? id : kInvalidPlaceID;
    for (auto const & [area, place] : enclosing)
    {
      if (!isAfterSeat(place))
        result.push_back(place);
      previous = place;
    }
  }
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
