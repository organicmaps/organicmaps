#include "indexer/feature_to_osm.hpp"

#include "indexer/data_source.hpp"
#include "indexer/mwm_set.hpp"
#include "indexer/utils.hpp"

#include "coding/reader.hpp"

#include "defines.hpp"

#include <utility>

namespace indexer
{
namespace
{
template <typename LoadFn>
bool LoadWorldIds(DataSource const & dataSource, MwmSet::MwmId & loadedId, LoadFn && load)
{
  auto const handle = FindWorld(dataSource);
  if (!handle.IsAlive())
  {
    LOG(LWARNING, ("Can't find World map file."));
    return false;
  }

  if (handle.GetId() == loadedId)
    return true;

  auto const & cont = handle.GetValue()->m_cont;

  if (!cont.IsExist(FEATURE_TO_OSM_FILE_TAG))
  {
    LOG(LWARNING, ("No cities fid bimap in the world map."));
    return false;
  }

  try
  {
    if (!load(cont.GetReader(FEATURE_TO_OSM_FILE_TAG)))
      return false;
  }
  catch (Reader::Exception const & e)
  {
    LOG(LERROR, ("Can't read cities fid bimap from the world map:", e.Msg()));
    return false;
  }

  loadedId = handle.GetId();
  return true;
}
}  // namespace

// FeatureIdToGeoObjectIdOneWay --------------------------------------------------------------------
FeatureIdToGeoObjectIdOneWay::FeatureIdToGeoObjectIdOneWay(DataSource const & dataSource)
  : m_dataSource(dataSource)
  , m_reader(std::unique_ptr<ModelReader>())
{}

bool FeatureIdToGeoObjectIdOneWay::Load()
{
  return LoadWorldIds(m_dataSource, m_mwmId, [this](FilesContainerR::TReader reader)
  {
    m_reader = std::move(reader);
    return FeatureIdToGeoObjectIdSerDes::Deserialize(*m_reader.GetPtr(), *this);
  });
}

bool FeatureIdToGeoObjectIdOneWay::GetGeoObjectId(FeatureID const & fid, base::GeoObjectId & id)
{
  if (fid.m_mwmId != m_mwmId)
  {
    LOG(LERROR, ("Wrong mwm: feature has", fid.m_mwmId, "expected:", m_mwmId));
    return false;
  }

  if (m_mapNodes == nullptr || m_mapWays == nullptr || m_mapRelations == nullptr)
    return false;

  uint64_t serialId;
  if (m_mapNodes->Get(fid.m_index, serialId))
  {
    id = base::MakeOsmNode(serialId);
    return true;
  }

  if (m_mapWays->Get(fid.m_index, serialId))
  {
    id = base::MakeOsmWay(serialId);
    return true;
  }

  if (m_mapRelations->Get(fid.m_index, serialId))
  {
    id = base::MakeOsmRelation(serialId);
    return true;
  }

  return false;
}

// FeatureIdToGeoObjectIdTwoWay --------------------------------------------------------------------
FeatureIdToGeoObjectIdTwoWay::FeatureIdToGeoObjectIdTwoWay(DataSource const & dataSource) : m_dataSource(dataSource) {}

bool FeatureIdToGeoObjectIdTwoWay::Load()
{
  return LoadWorldIds(m_dataSource, m_mwmId, [this](FilesContainerR::TReader const & reader)
  { return FeatureIdToGeoObjectIdSerDes::Deserialize(*reader.GetPtr(), m_map); });
}

bool FeatureIdToGeoObjectIdTwoWay::GetGeoObjectId(FeatureID const & fid, base::GeoObjectId & id)
{
  if (fid.m_mwmId != m_mwmId)
  {
    LOG(LERROR, ("Wrong mwm: feature has", fid.m_mwmId, "expected:", m_mwmId));
    return false;
  }

  return m_map.GetValue(fid.m_index, id);
}

bool FeatureIdToGeoObjectIdTwoWay::GetFeatureID(base::GeoObjectId const & id, FeatureID & fid)
{
  uint32_t index;
  if (!m_map.GetKey(id, index))
    return false;
  fid = FeatureID(m_mwmId, index);
  return true;
}
}  // namespace indexer
