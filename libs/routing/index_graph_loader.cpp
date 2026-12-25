#include "routing/index_graph_loader.hpp"

#include "routing/data_source.hpp"
#include "routing/index_graph_serialization.hpp"
#include "routing/restriction_loader.hpp"
#include "routing/road_access.hpp"
#include "routing/road_access_serialization.hpp"
#include "routing/route.hpp"
#include "routing/speed_camera_ser_des.hpp"

#include "coding/files_container.hpp"

#include "base/assert.hpp"
#include "base/timer.hpp"

#include <algorithm>
#include <map>
#include <unordered_map>

namespace routing
{
IndexGraph::Data const & SharedIndexGraphData::Get(NumMwmId numMwmId, LoadFn const & load)
{
  Item & item = GetItem(numMwmId);
  // Other threads wait only if they need the same map.
  std::lock_guard lock(item.m_mutex);
  if (!item.m_data)
    item.m_data = load();
  return *item.m_data;
}

SharedIndexGraphData::Item & SharedIndexGraphData::GetItem(NumMwmId numMwmId)
{
  std::lock_guard lock(m_mutex);
  return m_items[numMwmId];
}

namespace
{
class IndexGraphLoaderImpl final : public IndexGraphLoader
{
public:
  IndexGraphLoaderImpl(VehicleType vehicleType, bool loadAltitudes,
                       std::shared_ptr<VehicleModelFactoryInterface> vehicleModelFactory,
                       EdgeEstimator const & estimator, MwmDataSource & dataSource, RoutingOptions routingOptions,
                       TimeGetterT timeGetter, SharedIndexGraphData * sharedData)
    : m_vehicleType(vehicleType)
    , m_loadAltitudes(loadAltitudes)
    , m_dataSource(dataSource)
    , m_vehicleModelFactory(std::move(vehicleModelFactory))
    , m_estimator(estimator)
    , m_sharedData(sharedData)
    , m_avoidRoutingOptions(routingOptions)
  {
    CHECK(m_vehicleModelFactory, ());

    if (timeGetter)
      m_currentTimeGetter = std::move(timeGetter);
    else
      m_currentTimeGetter = [time = sharedData ? sharedData->GetTime() : GetCurrentTimestamp()]() { return time; };
  }

  // IndexGraphLoader overrides:
  IndexGraph & GetIndexGraph(NumMwmId numMwmId) override;
  Geometry & GetGeometry(NumMwmId numMwmId) override;
  std::vector<RouteSegment::SpeedCamera> GetSpeedCameraInfo(Segment const & segment) override;
  void Clear() override;

private:
  using GeometryPtrT = std::unique_ptr<Geometry>;
  GeometryPtrT CreateGeometry(MwmSet::MwmHandle const & handle);
  using GraphPtrT = std::unique_ptr<IndexGraph>;
  /// @param[in]  geometry  It is created here if it's nullptr.
  GraphPtrT CreateIndexGraph(NumMwmId numMwmId, GeometryPtrT geometry);

  VehicleType m_vehicleType;
  bool m_loadAltitudes;
  MwmDataSource & m_dataSource;
  std::shared_ptr<VehicleModelFactoryInterface> m_vehicleModelFactory;
  EdgeEstimator const & m_estimator;

  struct GraphAttrs
  {
    // Only until |m_graph| is loaded, the graph owns it then.
    GeometryPtrT m_geometry;
    // May be nullptr, because it has "lazy" loading.
    GraphPtrT m_graph;
  };
  std::unordered_map<NumMwmId, GraphAttrs> m_graphs;
  // May be nullptr if the graphs are used in one thread.
  SharedIndexGraphData * m_sharedData;

  std::unordered_map<NumMwmId, SpeedCamerasMapT> m_cachedCameras;
  SpeedCamerasMapT const & ReceiveSpeedCamsFromMwm(NumMwmId numMwmId);

  RoutingOptions m_avoidRoutingOptions;
  std::function<time_t()> m_currentTimeGetter;
};

IndexGraph & IndexGraphLoaderImpl::GetIndexGraph(NumMwmId numMwmId)
{
  auto res = m_graphs.try_emplace(numMwmId, GraphAttrs());
  if (res.second || res.first->second.m_graph == nullptr)
  {
    // Create graph using (or initializing) existing geometry.
    res.first->second.m_graph = CreateIndexGraph(numMwmId, std::move(res.first->second.m_geometry));
  }
  return *(res.first->second.m_graph);
}

Geometry & IndexGraphLoaderImpl::GetGeometry(NumMwmId numMwmId)
{
  auto & attrs = m_graphs[numMwmId];
  if (attrs.m_graph)
    return attrs.m_graph->GetGeometry();

  // Create geometry only, graph stays nullptr.
  if (!attrs.m_geometry)
    attrs.m_geometry = CreateGeometry(m_dataSource.GetHandle(numMwmId));
  return *attrs.m_geometry;
}

SpeedCamerasMapT const & IndexGraphLoaderImpl::ReceiveSpeedCamsFromMwm(NumMwmId numMwmId)
{
  auto res = m_cachedCameras.try_emplace(numMwmId, SpeedCamerasMapT{});
  if (res.second)
    (void)ReadSpeedCamsFromMwm(m_dataSource.GetMwmValue(numMwmId), res.first->second);
  return res.first->second;
}

std::vector<RouteSegment::SpeedCamera> IndexGraphLoaderImpl::GetSpeedCameraInfo(Segment const & segment)
{
  SpeedCamerasMapT const & camerasMap = ReceiveSpeedCamsFromMwm(segment.GetMwmId());
  auto it = camerasMap.find({segment.GetFeatureId(), segment.GetSegmentIdx()});
  if (it == camerasMap.end())
    return {};

  auto cameras = it->second;
  base::SortUnique(cameras, std::less<RouteSegment::SpeedCamera>(),
                   [](auto const & l, auto const & r) { return l.EqualCoef(r); });

  // Cameras stored from beginning to ending of segment. So if we go at segment in backward direction,
  // we should read cameras in reverse sequence too.
  if (!segment.IsForward())
    std::reverse(cameras.begin(), cameras.end());

  return cameras;
}

IndexGraphLoaderImpl::GraphPtrT IndexGraphLoaderImpl::CreateIndexGraph(NumMwmId numMwmId, GeometryPtrT geometry)
{
  MwmSet::MwmHandle const & handle = m_dataSource.GetHandle(numMwmId);
  MwmValue const * value = handle.GetValue();

  try
  {
    base::Timer timer;

    if (!geometry)
      geometry = CreateGeometry(handle);

    auto const load = [&]
    {
      LOG(LINFO, ("Loading route graph for", value->GetCountryFileName()));

      auto graph = std::make_unique<IndexGraph>(std::move(geometry), m_estimator, m_avoidRoutingOptions);
      graph->SetCurrentTimeGetter(m_currentTimeGetter);
      DeserializeIndexGraph(*value, m_vehicleType, *graph);

      LOG(LINFO, ("Graph loaded in", timer.ElapsedSeconds(), "seconds"));
      return graph;
    };

    if (!m_sharedData)
      return load();

    GraphPtrT graph;
    auto const & data = m_sharedData->Get(numMwmId, [&]
    {
      graph = load();
      return graph->ReleaseData();
    });
    if (!graph)
    {
      graph = std::make_unique<IndexGraph>(data, std::move(geometry), m_estimator, m_avoidRoutingOptions);
      graph->SetCurrentTimeGetter(m_currentTimeGetter);
    }
    return graph;
  }
  catch (RootException const & ex)
  {
    LOG(LERROR, ("Error reading graph for", value->m_file));
    throw;
  }
}

IndexGraphLoaderImpl::GeometryPtrT IndexGraphLoaderImpl::CreateGeometry(MwmSet::MwmHandle const & handle)
{
  MwmValue const * value = handle.GetValue();

  auto vehicleModel = m_vehicleModelFactory->GetVehicleModelForCountry(value->GetCountryFileName());
  return std::make_unique<Geometry>(GeometryLoader::Create(handle, m_vehicleType, vehicleModel, m_loadAltitudes));
}

void IndexGraphLoaderImpl::Clear()
{
  m_graphs.clear();
}

}  // namespace

bool ReadSpeedCamsFromMwm(MwmValue const & mwmValue, SpeedCamerasMapT & camerasMap)
{
  try
  {
    auto reader = mwmValue.m_cont.GetReader(CAMERAS_INFO_FILE_TAG);
    ReaderSource src(reader);
    DeserializeSpeedCamsFromMwm(src, camerasMap);
    return true;
  }
  catch (Reader::OpenException const &)
  {
    LOG(LWARNING, (CAMERAS_INFO_FILE_TAG "section not found"));
  }
  catch (Reader::Exception const & e)
  {
    LOG(LERROR, ("Error while reading", CAMERAS_INFO_FILE_TAG, "section.", e.Msg()));
  }
  return false;
}

bool ReadRoadAccessFromMwm(MwmValue const & mwmValue, VehicleType vehicleType, RoadAccess & roadAccess)
{
  try
  {
    auto const reader = mwmValue.m_cont.GetReader(ROAD_ACCESS_FILE_TAG);
    ReaderSource src(reader);
    RoadAccessSerializer::Deserialize(src, vehicleType, roadAccess);
    return true;
  }
  catch (Reader::OpenException const &)
  {
    LOG(LWARNING, (ROAD_ACCESS_FILE_TAG, "section not found"));
  }
  catch (Reader::Exception const & e)
  {
    LOG(LERROR, ("Error while reading", ROAD_ACCESS_FILE_TAG, "section.", e.Msg()));
  }
  return false;
}

// static
std::unique_ptr<IndexGraphLoader> IndexGraphLoader::Create(
    VehicleType vehicleType, bool loadAltitudes, std::shared_ptr<VehicleModelFactoryInterface> vehicleModelFactory,
    EdgeEstimator const & estimator, MwmDataSource & dataSource, RoutingOptions routingOptions, TimeGetterT timeGetter,
    SharedIndexGraphData * sharedData)
{
  return std::make_unique<IndexGraphLoaderImpl>(vehicleType, loadAltitudes, vehicleModelFactory, estimator, dataSource,
                                                routingOptions, std::move(timeGetter), sharedData);
}

void DeserializeIndexGraph(MwmValue const & mwmValue, VehicleType vehicleType, IndexGraph & graph)
{
  FilesContainerR::TReader reader(mwmValue.m_cont.GetReader(ROUTING_FILE_TAG));
  ReaderSource<FilesContainerR::TReader> src(reader);

  IndexGraphSerializer::Deserialize(graph, src, GetVehicleMask(vehicleType));

  // Do not load restrictions (relation type = restriction) for pedestrian routing.
  // https://wiki.openstreetmap.org/wiki/Relation:restriction
  /// @todo OSM has 49 (April 2022) restriction:foot relations. We should use them someday,
  /// starting from generator and saving like access, according to the vehicleType.
  ASSERT(vehicleType != VehicleType::Transit, ());
  if (vehicleType != VehicleType::Pedestrian)
  {
    RestrictionLoader restrictionLoader(mwmValue, graph);
    graph.SetRestrictions(restrictionLoader.StealRestrictions());
    graph.SetUTurnRestrictions(restrictionLoader.StealNoUTurnRestrictions());
  }

  RoadAccess roadAccess;
  if (ReadRoadAccessFromMwm(mwmValue, vehicleType, roadAccess))
    graph.SetRoadAccess(std::move(roadAccess));
}

uint32_t DeserializeIndexGraphNumRoads(MwmValue const & mwmValue, VehicleType vehicleType)
{
  FilesContainerR::TReader reader(mwmValue.m_cont.GetReader(ROUTING_FILE_TAG));
  ReaderSource<FilesContainerR::TReader> src(reader);
  return IndexGraphSerializer::DeserializeNumRoads(src, GetVehicleMask(vehicleType));
}
}  // namespace routing
