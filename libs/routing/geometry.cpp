#include "routing/geometry.hpp"

#include "routing/city_roads.hpp"
#include "routing/maxspeeds.hpp"

#include "indexer/altitude_loader.hpp"
#include "indexer/feature.hpp"
#include "indexer/feature_source.hpp"

#include "geometry/distance_on_sphere.hpp"
#include "geometry/mercator.hpp"

#include "base/assert.hpp"
#include "base/string_utils.hpp"

#include <string>

namespace routing
{
double CalcFerryDurationHours(std::string_view durationHours, double roadLenKm)
{
  // Look for more info: https://confluence.mail.ru/display/MAPSME/Ferries
  // Shortly: the coefs were received from statistic about ferries with durations in OSM.
  double constexpr kIntercept = 0.2490726747447476;
  /// @todo This constant means that average ferry speed is 1/0.02 = 50km/h OMG!
  double constexpr kSlope = 0.02078913;

  if (durationHours.empty())
    return kIntercept + kSlope * roadLenKm;

  double durationH = 0.0;
  CHECK(strings::to_double(durationHours, durationH), (durationHours));

  // See: https://confluence.mail.ru/download/attachments/249123157/image2019-8-22_16-15-53.png
  // Shortly: we drop some points: (x: lengthKm, y: durationH), that are upper or lower these two lines.
  double constexpr kUpperBoundIntercept = 4.0;
  double constexpr kUpperBoundSlope = 0.037;
  if (kUpperBoundIntercept + kUpperBoundSlope * roadLenKm - durationH < 0)
    return kIntercept + kSlope * roadLenKm;

  double constexpr kLowerBoundIntercept = -2.0;
  double constexpr kLowerBoundSlope = 0.015;
  if (kLowerBoundIntercept + kLowerBoundSlope * roadLenKm - durationH > 0)
    return kIntercept + kSlope * roadLenKm;

  return durationH;
}

class RoadAttrsGetter
{
public:
  void Load(FilesContainerR const & cont)
  {
    if (cont.IsExist(CITY_ROADS_FILE_TAG))
      m_cityRoads.Load(cont.GetReader(CITY_ROADS_FILE_TAG));

    if (cont.IsExist(MAXSPEEDS_FILE_TAG))
      m_maxSpeeds.Load(cont.GetReader(MAXSPEEDS_FILE_TAG));
  }

public:
  Maxspeeds m_maxSpeeds;
  CityRoads m_cityRoads;
};

namespace
{
class RoadGeometryLoader : public GeometryLoader
{
protected:
  RoadGeometryLoader(VehicleType vehicleType, VehicleModelPtrT const & vehicleModel)
    : m_vehicleModel(vehicleModel)
    , m_optionsClassifier(RoutingOptionsClassifier::Instance(vehicleType))
  {}

  void LoadRoad(FeatureType & feature, geometry::Altitudes const & altitudes, bool hasAltitude, RoadGeometry & road)
  {
    road.Load(*m_vehicleModel, feature, altitudes, hasAltitude, m_attrsGetter, m_optionsClassifier);
  }

  RoadAttrsGetter m_attrsGetter;

private:
  VehicleModelPtrT m_vehicleModel;
  RoutingOptionsClassifier const & m_optionsClassifier;
};

class MwmHandleGeometryLoader final : public RoadGeometryLoader
{
public:
  MwmHandleGeometryLoader(MwmSet::MwmHandle const & handle, VehicleType vehicleType,
                          VehicleModelPtrT const & vehicleModel, bool loadAltitudes)
    : RoadGeometryLoader(vehicleType, vehicleModel)
    , m_source(handle)
    , m_altitudeLoader(*handle.GetValue())
    , m_loadAltitudes(loadAltitudes)
  {
    m_attrsGetter.Load(handle.GetValue()->m_cont);
  }

  void Load(uint32_t featureId, RoadGeometry & road) override
  {
    auto feature = m_source.GetOriginalFeature(featureId);
    feature->ParseGeometry(FeatureType::BEST_GEOMETRY);

    auto const [altitudes, available] = m_loadAltitudes
                                          ? m_altitudeLoader.GetAltitudes(featureId, feature->GetPointsCount())
                                          : feature::AltitudeLoaderBase::Result{};
    LoadRoad(*feature, altitudes, available, road);
  }

  Maxspeed GetSavedMaxspeed(uint32_t featureId) override { return m_attrsGetter.m_maxSpeeds.GetMaxspeed(featureId); }

private:
  FeatureSource m_source;
  feature::AltitudeLoaderBase m_altitudeLoader;
  bool const m_loadAltitudes;
};

class FileGeometryLoader final : public RoadGeometryLoader
{
public:
  FileGeometryLoader(std::string const & fileName, VehicleModelPtrT const & vehicleModel)
    : RoadGeometryLoader(VehicleType::Car, vehicleModel)
    , m_featuresVector(fileName)
  {
    m_attrsGetter.Load(m_featuresVector.GetContainer());
  }

  void Load(uint32_t featureId, RoadGeometry & road) override
  {
    auto feature = m_featuresVector.GetVector().GetByIndex(featureId);
    CHECK(feature, ());
    feature->SetID({{}, featureId});
    feature->ParseGeometry(FeatureType::BEST_GEOMETRY);

    // Standalone car tools do not need altitudes.
    LoadRoad(*feature, {}, false /* hasAltitude */, road);
  }

private:
  FeaturesVectorTest m_featuresVector;
};
}  // namespace

// RoadGeometry ------------------------------------------------------------------------------------
RoadGeometry::RoadGeometry(bool oneWay, Maxspeed const & maxspeed, Points const & points)
  : m_isOneWay(oneWay)
  , m_valid(true)
  , m_inCity(false)
{
  {
    ASSERT(maxspeed.IsValid(), ());

    m_forwardMaxSpeedKmPH = maxspeed.GetForwardKmPH();
    m_forwardS = m_forwardMaxSpeedKmPH;
    ASSERT(m_forwardS.IsValid(), ());

    m_backwardMaxSpeedKmPH = maxspeed.GetBackwardKmPH();
    if (m_backwardMaxSpeedKmPH == kInvalidSpeed)
      m_backwardMaxSpeedKmPH = m_forwardMaxSpeedKmPH;
    m_backwardS = m_backwardMaxSpeedKmPH;

    m_condMaxSpeedKmPH = maxspeed.GetConditionalKmPH();
    m_condS = m_condMaxSpeedKmPH;
    m_condition = maxspeed.GetConditionalTime();
  }

  size_t const count = points.size();
  ASSERT_GREATER(count, 1, ());

  m_junctions.reserve(count);
  for (auto const & point : points)
    m_junctions.emplace_back(mercator::ToLatLon(point));

  m_distances.resize(count - 1, -1);
}

void RoadGeometry::Load(VehicleModelInterface const & vehicleModel, FeatureType & feature,
                        geometry::Altitudes const & altitudes, bool hasAltitude, RoadAttrsGetter & attrs,
                        RoutingOptionsClassifier const & optionsClassifier)
{
  size_t const count = feature.GetPointsCount();
  CHECK_GREATER(count, 1, ());
  CHECK(altitudes.empty() || altitudes.size() == count, ());

  feature::TypesHolder types(feature);
  m_highwayType = vehicleModel.GetHighwayType(types);

  m_valid = vehicleModel.IsRoad(types);
  m_isOneWay = vehicleModel.IsOneWay(types);

  uint32_t const fID = feature.GetID().m_index;
  m_inCity = attrs.m_cityRoads.IsCityRoad(fID);

  {
    Maxspeed maxspeed = attrs.m_maxSpeeds.GetMaxspeed(fID);
    MaxspeedType const defSpeed =
        m_highwayType ? attrs.m_maxSpeeds.GetDefaultSpeed(m_inCity, *m_highwayType) : kInvalidSpeed;
    SpeedParams params(kInvalidSpeed, defSpeed, m_inCity);

    params.m_maxSpeedKmPH = maxspeed.GetForwardKmPH();
    m_forwardS = vehicleModel.GetSpeed(types, params);
    m_forwardMaxSpeedKmPH = params.m_maxSpeedKmPH != kInvalidSpeed ? params.m_maxSpeedKmPH : defSpeed;

    params.m_maxSpeedKmPH = maxspeed.GetBackwardKmPH();
    if (params.m_maxSpeedKmPH != kInvalidSpeed)
    {
      m_backwardS = vehicleModel.GetSpeed(types, params);
      m_backwardMaxSpeedKmPH = params.m_maxSpeedKmPH;
    }
    else
    {
      m_backwardS = m_forwardS;
      m_backwardMaxSpeedKmPH = m_forwardMaxSpeedKmPH;
    }

    params.m_maxSpeedKmPH = maxspeed.GetConditionalKmPH();
    if (params.m_maxSpeedKmPH != kInvalidSpeed)
    {
      m_condS = vehicleModel.GetSpeed(types, params);
      m_condMaxSpeedKmPH = params.m_maxSpeedKmPH;
      m_condition = maxspeed.GetConditionalTime();
    }
    else
    {
      m_condMaxSpeedKmPH = kInvalidSpeed;
    }
  }

  for (uint32_t type : types)
    if (auto const it = optionsClassifier.Get(type))
      m_routingOptions.Add(*it);

  m_junctions.clear();
  m_junctions.reserve(count);
  for (size_t i = 0; i < count; ++i)
  {
    auto const ll = mercator::ToLatLon(feature.GetPoint(i));
    m_junctions.emplace_back(ll, altitudes.empty() ? geometry::kDefaultAltitudeMeters : altitudes[i], hasAltitude);

#ifdef DEBUG
    // I'd like to check these big jumps manually, if any.
    if (hasAltitude && i > 0)
    {
      // Since we store integer altitudes, 1 is a possible error for 2 points.
      geometry::Altitude constexpr kError = 1;

      auto const altDiff = altitudes[i] - altitudes[i - 1];
      auto const absDiff = std::abs(altDiff) - kError;
      if (absDiff > 0)
      {
        double const dist = ms::DistanceOnEarth(m_junctions[i - 1].GetLatLon(), m_junctions[i].GetLatLon());
        if (absDiff / dist >= 1.0)
          LOG(LWARNING, ("Altitudes jump:", altDiff, "/", dist, m_junctions[i - 1], m_junctions[i]));
      }
    }
#endif
  }
  m_distances.assign(count - 1, -1);

  bool const isFerry = m_routingOptions.Has(RoutingOptions::Road::Ferry);
  /// @todo Add RouteShuttleTrain into RoutingOptions?
  if (isFerry || (m_highwayType && *m_highwayType == HighwayType::RouteShuttleTrain))
  {
    // Skip shuttle train calculation without duration.
    auto const durationMeta = feature.GetMetadata(feature::Metadata::FMD_DURATION);
    if (isFerry || !durationMeta.empty())
    {
      /// @todo Also process "interval" OSM tag (without additional boarding penalties).
      // https://github.com/organicmaps/organicmaps/issues/3695

      auto const roadLenKm = GetRoadLengthM() / 1000.0;
      double const durationH = CalcFerryDurationHours(durationMeta, roadLenKm);
      CHECK(!AlmostEqualAbs(durationH, 0.0, 1e-5), (durationH));

      if (roadLenKm != 0.0)
      {
        double const speed = roadLenKm / durationH;
        ASSERT_LESS_OR_EQUAL(speed, vehicleModel.GetMaxWeightSpeed(), (roadLenKm, durationH, fID));

        // rewrite speed
        m_forwardS = m_backwardS = SpeedKMpH(speed);
        m_condS = {};
        m_condition = {};
      }
    }
  }

  if (m_valid)
    ASSERT(m_forwardS.IsValid() && m_backwardS.IsValid(), (feature.DebugString()));
}

double RoadGeometry::GetDistance(uint32_t idx) const
{
  if (m_distances[idx] < 0)
    m_distances[idx] = ms::DistanceOnEarth(m_junctions[idx].GetLatLon(), m_junctions[idx + 1].GetLatLon());
  return m_distances[idx];
}

SpeedKMpH RoadGeometry::GetSpeed(bool forward, time_t time) const
{
  if (time != 0 && m_condS.IsValid() && m_condition.IsOpen(time))
    return m_condS;

  return forward ? m_forwardS : m_backwardS;
}

double RoadGeometry::GetMaxSpeedKmPH(bool forward, time_t time) const
{
  MaxspeedType limit = forward ? m_forwardMaxSpeedKmPH : m_backwardMaxSpeedKmPH;
  if (time != 0 && m_condMaxSpeedKmPH != kInvalidSpeed && m_condition.IsOpen(time))
    limit = m_condMaxSpeedKmPH;

  if (limit != kInvalidSpeed)
    return static_cast<double>(limit);

  return GetSpeed(forward, time).m_weight;
}

double RoadGeometry::GetRoadLengthM() const
{
  uint32_t const count = GetPointsCount();
  double lenM = 0.0;

  if (count > 0)
    for (uint32_t i = 0; i < count - 1; ++i)
      lenM += GetDistance(i);

  return lenM;
}

// Geometry ----------------------------------------------------------------------------------------
Geometry::Geometry(std::unique_ptr<GeometryLoader> loader, size_t roadsCacheSize) : m_loader(std::move(loader))
{
  CHECK(m_loader, ());

  m_featureIdToRoad = std::make_unique<RoutingCacheT>(
      roadsCacheSize, [this](uint32_t featureId, RoadGeometry & road) { m_loader->Load(featureId, road); });
}

RoadGeometry const & Geometry::GetRoad(uint32_t featureId)
{
  ASSERT(m_featureIdToRoad, ());
  ASSERT(m_loader, ());

  return m_featureIdToRoad->GetValue(featureId);
}

Maxspeed GeometryLoader::GetSavedMaxspeed(uint32_t featureId)
{
  UNREACHABLE();
}

// static
std::unique_ptr<GeometryLoader> GeometryLoader::Create(MwmSet::MwmHandle const & handle, VehicleType vehicleType,
                                                       VehicleModelPtrT const & vehicleModel, bool loadAltitudes)
{
  CHECK(handle.IsAlive(), ());
  CHECK(vehicleModel, ());
  return std::make_unique<MwmHandleGeometryLoader>(handle, vehicleType, vehicleModel, loadAltitudes);
}

// static
std::unique_ptr<GeometryLoader> GeometryLoader::CreateFromFile(std::string const & fileName,
                                                               VehicleModelPtrT const & vehicleModel)
{
  CHECK(vehicleModel, ());
  return std::make_unique<FileGeometryLoader>(fileName, vehicleModel);
}
}  // namespace routing
