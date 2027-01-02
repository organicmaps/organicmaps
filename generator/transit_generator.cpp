#include "generator/transit_generator.hpp"

#include "generator/borders.hpp"
#include "generator/utils.hpp"

#include "routing/index_router.hpp"
#include "routing/road_graph.hpp"
#include "routing/vehicle_mask.hpp"
#include "routing/world_graph.hpp"

#include "storage/country_info_getter.hpp"
#include "storage/routing_helpers.hpp"

#include "traffic/traffic_cache.hpp"

#include "transit/transit_types.hpp"

#include "indexer/mwm_set.hpp"

#include "geometry/point2d.hpp"
#include "geometry/region2d.hpp"

#include "coding/file_writer.hpp"

#include "platform/platform.hpp"

#include "base/assert.hpp"
#include "base/exception.hpp"
#include "base/file_name_utils.hpp"
#include "base/logging.hpp"

#include <algorithm>
#include <vector>

#include "defines.hpp"

using namespace generator;
using namespace routing::transit;
using namespace storage;

namespace
{
void LoadBorders(std::string const & dir, CountryId const & countryId, std::vector<m2::RegionD> & borders)
{
  std::string const polyFile = base::JoinPath(dir, BORDERS_DIR, countryId + BORDERS_EXTENSION);
  borders.clear();
  borders::LoadBorders(polyFile, borders);
}

void FillOsmIdToFeatureIdsMap(std::string const & osmIdToFeatureIdsPath, OsmIdToFeatureIdsMap & mapping)
{
  CHECK(ForEachOsmId2FeatureId(osmIdToFeatureIdsPath, [&mapping](auto const & compositeId, auto featureId)
  { mapping[compositeId.m_mainId].push_back(featureId); }),
        (osmIdToFeatureIdsPath));
}

std::string GetMwmPath(std::string const & mwmDir, CountryId const & countryId)
{
  return base::JoinPath(mwmDir, countryId + DATA_FILE_EXTENSION);
}
}  // namespace

namespace routing::transit
{
void CalculateBestPedestrianSegments(std::string const & mwmPath, storage::CountryInfoGetter const & infoGetter,
                                     GraphData & data)
{
  SingleMwmDataSource dataSource(mwmPath);
  CHECK_EQUAL(dataSource.GetMwmId().GetInfo()->GetType(), MwmInfo::COUNTRY, ());
  auto const & countryFile = dataSource.GetLocalCountryFile().GetCountryFile();
  auto const & countryId = countryFile.GetName();
  auto numMwmIds = std::make_shared<NumMwmIds>();
  numMwmIds->RegisterFile(countryFile);

  auto const countryFileGetter = [&infoGetter](m2::PointD const & pt) { return infoGetter.GetRegionCountryId(pt); };
  auto const getMwmRectByName = [&](std::string const & name)
  {
    CHECK_EQUAL(countryId, name, ());
    return infoGetter.GetLimitRectForLeaf(name);
  };

  traffic::TrafficCache trafficCache;
  IndexRouter indexRouter(VehicleType::Pedestrian, false /* loadAltitudes */, {} /* countryParentNameGetterFn */,
                          countryFileGetter, getMwmRectByName, numMwmIds, MakeNumMwmTree(*numMwmIds, infoGetter),
                          trafficCache, dataSource.GetDataSource());
  // All users share the same gate connections, regardless of the build host's walking preferences.
  auto worldGraph = indexRouter.MakeSingleMwmWorldGraph({} /* routingOptions */);

  std::vector<routing::Edge> bestEdges;
  auto const & gates = data.GetGates();
  for (size_t i = 0; i < gates.size(); ++i)
  {
    auto const & gate = gates[i];
    auto const & point = gate.GetPoint();
    if (countryFileGetter(point) != countryId)
      continue;

    try
    {
      // Pedestrian edges are bidirectional, so the same segment serves entrances and exits.
      if (!indexRouter.GetBestOutgoingEdges(point, *worldGraph, bestEdges))
        continue;

      IndexRouter::BestEdgeComparator const comparator(point, {} /* direction */);
      auto const & edge = *std::ranges::min_element(
          bestEdges, [&](auto const & lhs, auto const & rhs) { return comparator.Compare(lhs, rhs) < 0; });
      data.SetGateBestPedestrianSegment(i, {edge.GetFeatureId().m_index, edge.GetSegId(), edge.IsForward()});
    }
    catch (RootException const & e)
    {
      LOG(LCRITICAL,
          ("Exception while looking for the best segment of a gate. CountryId:", countryId, ". Gate:", gate, e.what()));
    }
  }
}

void DeserializeFromJson(OsmIdToFeatureIdsMap const & mapping, std::string const & transitJsonPath, GraphData & data)
{
  Platform::EFileType fileType;
  Platform::EError const errCode = Platform::GetFileType(transitJsonPath, fileType);
  CHECK_EQUAL(errCode, Platform::EError::ERR_OK, ("Transit graph was not found:", transitJsonPath));
  CHECK_EQUAL(fileType, Platform::EFileType::Regular, ("Transit graph was not found:", transitJsonPath));

  std::string jsonBuffer;
  try
  {
    GetPlatform().GetReader(transitJsonPath)->ReadAsString(jsonBuffer);
  }
  catch (RootException const & e)
  {
    LOG(LCRITICAL, ("Can't open", transitJsonPath, e.what()));
  }

  data.Clear();
  try
  {
    data.DeserializeFromJson(jsonBuffer, mapping);
  }
  catch (RootException const & e)
  {
    LOG(LCRITICAL, ("Exception while parsing transit graph json. Json file path:", transitJsonPath, e.what()));
  }
}

void BuildTransit(std::string const & mwmDir, CountryId const & countryId, std::string const & osmIdToFeatureIdsPath,
                  std::string const & transitDir)
{
  std::string const mwmPath = GetMwmPath(mwmDir, countryId);
  LOG(LINFO, ("Building transit section for", mwmPath));

  OsmIdToFeatureIdsMap mapping;
  FillOsmIdToFeatureIdsMap(osmIdToFeatureIdsPath, mapping);
  std::vector<m2::RegionD> mwmBorders;
  LoadBorders(mwmDir, countryId, mwmBorders);

  Platform::FilesList graphFiles;
  Platform::GetFilesByExt(base::AddSlashIfNeeded(transitDir), TRANSIT_FILE_EXTENSION, graphFiles);

  GraphData jointData;
  for (auto const & fileName : graphFiles)
  {
    auto const filePath = base::JoinPath(transitDir, fileName);
    GraphData data;
    DeserializeFromJson(mapping, filePath, data);
    // @todo(bykoianko) Json should be clipped on feature generation step. It's much more efficient.
    data.ClipGraph(mwmBorders);
    jointData.AppendTo(data);
  }

  if (jointData.IsEmpty())
    return;  // Empty transit section.

  auto infoGetter = storage::CountryInfoReader::CreateCountryInfoGetter(GetPlatform());
  CHECK(infoGetter, ());
  CalculateBestPedestrianSegments(mwmPath, *infoGetter, jointData);
  jointData.Sort();
  jointData.CheckValidSortedUnique();

  FilesContainerW cont(mwmPath, FileWriter::OP_WRITE_EXISTING);
  auto writer = cont.GetWriter(TRANSIT_FILE_TAG);
  jointData.Serialize(*writer);
}
}  // namespace routing::transit
