#include "drape_frontend/map_data_provider.hpp"

#include "indexer/data_source.hpp"

#include "base/assert.hpp"

namespace df
{
MapDataProvider::MapDataProvider(TReadIDsFn && idsReader, TReadFeaturesFn && featureReader,
                                 DataSource const & dataSource, TIsCountryLoadedByNameFn && isCountryLoadedByNameFn,
                                 TUpdateCurrentCountryFn && updateCurrentCountryFn,
                                 TTileBackgroundReadFn && tileBackgroundReadFn,
                                 TCancelTileBackgroundReadingFn && cancelTileBackgroundReadingFn,
                                 THasTerrainFn && hasTerrainFn, TReadTerrainFn && readTerrainFn)
  : m_isCountryLoadedByName(std::move(isCountryLoadedByNameFn))
  , m_featureReader(std::move(featureReader))
  , m_idsReader(std::move(idsReader))
  , m_dataSource(dataSource)
  , m_updateCurrentCountry(std::move(updateCurrentCountryFn))
  , m_tileBackgroundReader(std::move(tileBackgroundReadFn))
  , m_cancelTileBackgroundReading(std::move(cancelTileBackgroundReadingFn))
  , m_hasTerrain(std::move(hasTerrainFn))
  , m_readTerrain(std::move(readTerrainFn))
{
  CHECK(m_isCountryLoadedByName != nullptr, ());
  CHECK(m_featureReader != nullptr, ());
  CHECK(m_idsReader != nullptr, ());
  CHECK(m_updateCurrentCountry != nullptr, ());
  CHECK(m_tileBackgroundReader != nullptr, ());
  CHECK(m_cancelTileBackgroundReading != nullptr, ());
  CHECK(m_hasTerrain != nullptr, ());
  CHECK(m_readTerrain != nullptr, ());
}

void MapDataProvider::ReadFeaturesID(TReadCallback<FeatureID const> const & fn, m2::RectD const & r, int scale) const
{
  m_idsReader(fn, r, scale);
}

void MapDataProvider::ReadFeatures(TReadCallback<FeatureType> const & fn, std::vector<FeatureID> const & ids) const
{
  m_featureReader(fn, ids);
}

bool MapDataProvider::HasTerrain(m2::RectD const & rect) const
{
  return m_hasTerrain(rect);
}

void MapDataProvider::ReadTerrain(m2::RectD const & rect, int zoom, terrain::TerrainData & data,
                                  base::SharedCancellable const & isCancellable) const
{
  m_readTerrain(rect, zoom, data, isCancellable);
}

MwmSet::MwmHandle MapDataProvider::GetMwmHandle(MwmSet::MwmId const & id) const
{
  return m_dataSource.GetMwmHandleById(id);
}

MapDataProvider::TTileBackgroundReadFn MapDataProvider::ReadTileBackgroundFn() const
{
  return m_tileBackgroundReader;
}

MapDataProvider::TCancelTileBackgroundReadingFn MapDataProvider::CancelTileBackgroundReadingFn() const
{
  return m_cancelTileBackgroundReading;
}

MapDataProvider::TUpdateCurrentCountryFn const & MapDataProvider::UpdateCurrentCountryFn() const
{
  return m_updateCurrentCountry;
}
}  // namespace df
