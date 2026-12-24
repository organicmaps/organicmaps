#pragma once

#include "routing/edge_estimator.hpp"
#include "routing/index_graph.hpp"
#include "routing/route.hpp"
#include "routing/speed_camera_ser_des.hpp"
#include "routing/vehicle_mask.hpp"

#include "routing_common/num_mwm_id.hpp"
#include "routing_common/vehicle_model.hpp"

#include <functional>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

class MwmValue;

namespace routing
{
class MwmDataSource;

/// Owns the loaded data of the graphs for the loaders which work in different threads: a map is loaded once.
/// It must outlive these loaders.
class SharedIndexGraphData
{
public:
  using LoadFn = std::function<std::unique_ptr<IndexGraph::Data const>()>;
  /// @param[in]  load  It's called if |numMwmId| is not loaded yet.
  IndexGraph::Data const & Get(NumMwmId numMwmId, LoadFn const & load);

  /// The current time for conditional access and speeds is the same in all threads.
  time_t GetTime() const { return m_time; }

private:
  time_t const m_time = GetCurrentTimestamp();

  struct Item
  {
    std::mutex m_mutex;
    std::unique_ptr<IndexGraph::Data const> m_data;
  };

  Item & GetItem(NumMwmId numMwmId);

  std::mutex m_mutex;
  // References to the items stay valid.
  std::unordered_map<NumMwmId, Item> m_items;
};

class IndexGraphLoader
{
public:
  virtual ~IndexGraphLoader() = default;

  virtual IndexGraph & GetIndexGraph(NumMwmId mwmId) = 0;
  virtual Geometry & GetGeometry(NumMwmId numMwmId) = 0;

  // Because several cameras can lie on one segment we return vector of them.
  virtual std::vector<RouteSegment::SpeedCamera> GetSpeedCameraInfo(Segment const & segment) = 0;
  virtual void Clear() = 0;

  static std::unique_ptr<IndexGraphLoader> Create(VehicleType vehicleType, bool loadAltitudes,
                                                  std::shared_ptr<VehicleModelFactoryInterface> vehicleModelFactory,
                                                  std::shared_ptr<EdgeEstimator> estimator, MwmDataSource & dataSource,
                                                  RoutingOptions routingOptions = {}, TimeGetterT timeGetter = {},
                                                  SharedIndexGraphData * sharedData = nullptr);
};

void DeserializeIndexGraph(MwmValue const & mwmValue, VehicleType vehicleType, IndexGraph & graph);

uint32_t DeserializeIndexGraphNumRoads(MwmValue const & mwmValue, VehicleType vehicleType);

bool ReadRoadAccessFromMwm(MwmValue const & mwmValue, VehicleType vehicleType, RoadAccess & roadAccess);
bool ReadSpeedCamsFromMwm(MwmValue const & mwmValue, SpeedCamerasMapT & camerasMap);
}  // namespace routing
