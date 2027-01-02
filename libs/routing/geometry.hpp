#pragma once

#include "routing/latlon_with_altitude.hpp"
#include "routing/road_point.hpp"
#include "routing/routing_options.hpp"

#include "routing_common/vehicle_model.hpp"

#include "indexer/mwm_set.hpp"

#include "geometry/latlon.hpp"

#include "base/fifo_cache.hpp"

#include <memory>
#include <optional>
#include <string>

#include "3party/skarupke/bytell_hash_map.hpp"

class DataSource;

namespace routing
{
// @TODO(bykoianko) Consider setting cache size based on available memory.
// Maximum road geometry cache size in items.
size_t constexpr kRoadsCacheSize = 10000;

class RoadAttrsGetter;

class RoadGeometry final
{
public:
  RoadGeometry() : m_isOneWay(false), m_valid(false), m_inCity(false) {}

  /// Used in tests.
  using Points = std::vector<m2::PointD>;
  RoadGeometry(bool oneWay, Maxspeed const & maxspeed, Points const & points);

  /// @param[in] altitudes Empty when altitude loading is disabled.
  void Load(VehicleModelInterface const & vehicleModel, FeatureType & feature, geometry::Altitudes const & altitudes,
            bool hasAltitude, RoadAttrsGetter & attrs, RoutingOptionsClassifier const & optionsClassifier);

  SpeedKMpH GetSpeed(bool forward, time_t time = 0) const;
  /// Returns the road's posted or country-default speed limit in km/h (falling back to weight speed).
  double GetMaxSpeedKmPH(bool forward, time_t time = 0) const;
  std::optional<HighwayType> GetHighwayType() const { return m_highwayType; }
  bool IsOneWay() const { return m_isOneWay; }
  bool IsInCity() const { return m_inCity; }

  LatLonWithAltitude const & GetJunction(uint32_t junctionId) const
  {
    ASSERT_LESS(junctionId, m_junctions.size(), ());
    return m_junctions[junctionId];
  }

  double GetDistance(uint32_t segmendIdx) const;
  double GetRoadLengthM() const;

  ms::LatLon const & GetPoint(uint32_t pointId) const { return GetJunction(pointId).GetLatLon(); }

  uint32_t GetPointsCount() const { return static_cast<uint32_t>(m_junctions.size()); }

  // Note. It's possible that car_model was changed after the map was built.
  // For example, the map from 12.2016 contained highway=pedestrian
  // in car_model but this type of highways is removed as of 01.2017.
  // In such cases RoadGeometry is not valid.
  bool IsValid() const { return m_valid; }

  bool IsEndPointId(uint32_t pointId) const
  {
    ASSERT_LESS(pointId, m_junctions.size(), ());
    return pointId == 0 || pointId + 1 == GetPointsCount();
  }

  bool SuitableForOptions(RoutingOptions avoidRoutingOptions) const
  {
    return (avoidRoutingOptions.GetOptions() & m_routingOptions.GetOptions()) == 0;
  }

  RoutingOptions GetRoutingOptions() const { return m_routingOptions; }

  void SetHighwayTypeForTests(HighwayType type) { m_highwayType = type; }

private:
  std::vector<LatLonWithAltitude> m_junctions;
  mutable std::vector<double> m_distances;  ///< as cache, @see GetDistance()

  SpeedKMpH m_forwardS, m_backwardS, m_condS;
  MaxspeedType m_forwardMaxSpeedKmPH = kInvalidSpeed;
  MaxspeedType m_backwardMaxSpeedKmPH = kInvalidSpeed;
  MaxspeedType m_condMaxSpeedKmPH = kInvalidSpeed;
  osmoh::OpeningHours m_condition;

  std::optional<HighwayType> m_highwayType;
  RoutingOptions m_routingOptions;
  bool m_isOneWay : 1;
  bool m_valid : 1;
  bool m_inCity : 1;
};

class GeometryLoader
{
public:
  virtual ~GeometryLoader() = default;

  virtual void Load(uint32_t featureId, RoadGeometry & road) = 0;

  /// Used in client-app only for the final route preparation.
  virtual Maxspeed GetSavedMaxspeed(uint32_t featureId);

  using VehicleModelPtrT = std::shared_ptr<VehicleModelInterface>;

  /// @param[in] handle Must be alive. It is stored by reference, so this exact object must outlive the loader.
  static std::unique_ptr<GeometryLoader> Create(MwmSet::MwmHandle const & handle, VehicleType vehicleType,
                                                VehicleModelPtrT const & vehicleModel, bool loadAltitudes);

  /// Loads standalone car routing geometry for generator and track tools.
  static std::unique_ptr<GeometryLoader> CreateFromFile(std::string const & filePath,
                                                        VehicleModelPtrT const & vehicleModel);
};

/// \brief This class supports loading geometry of roads for routing.
/// \note Loaded information about road geometry is kept in a fixed-size cache |m_featureIdToRoad|.
/// On the other hand method GetRoad() returns geometry information by reference.
/// The reference may be invalid after the next call of GetRoad() or GetPoint() because the cache
/// item which is referred by returned reference may be evicted. It's done for performance reasons.
/// \note The cache |m_featureIdToRoad| is used for road geometry for single-directional
/// and bidirectional A*. According to tests it's faster to use one cache for both directions
/// in bidirectional A* case than two separate caches, one for each direction (one for each A* wave).
class Geometry final
{
public:
  Geometry() = default;
  /// \brief Geometry constructor
  /// \param roadsCacheSize in-memory geometry elements count limit
  Geometry(std::unique_ptr<GeometryLoader> loader, size_t roadsCacheSize = kRoadsCacheSize);

  /// \note The reference returned by the method is valid until the next call of GetRoad()
  /// of GetPoint() methods.
  RoadGeometry const & GetRoad(uint32_t featureId);

  /// \note Returns by value, because the next call can evict the road from the cache.
  ms::LatLon GetPoint(RoadPoint const & rp) { return GetRoad(rp.GetFeatureId()).GetPoint(rp.GetPointId()); }

  Maxspeed GetSavedMaxspeed(uint32_t featureId) { return m_loader->GetSavedMaxspeed(featureId); }

private:
  /// @todo Use LRU cache?
  using RoutingCacheT = FifoCache<uint32_t, RoadGeometry, ska::bytell_hash_map<uint32_t, RoadGeometry>>;

  std::unique_ptr<GeometryLoader> m_loader;
  std::unique_ptr<RoutingCacheT> m_featureIdToRoad;
};
}  // namespace routing
