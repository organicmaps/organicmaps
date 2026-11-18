#include "search-v2/admin_boundaries.hpp"

#include "defines.hpp"

namespace search::v2::index
{

AdminBoundaries::AdminBoundaries(FilesContainerR const & cont, data::CompressMetaInfo const & meta)
  : BaseBoundaries(cont, SEARCH_V2_ADM_POLYGONS_FILE_TAG, meta)
  , m_areas(cont.GetReader(std::string(SEARCH_V2_ADM_POLYGONS_FILE_TAG) + SEARCH_V2_AREA_SUFFIX))
{}

AdminBoundaries::AdminBoundItem AdminBoundaries::GetAdminBound(RegionID const & id) const
{
  return {m_areas.get(id)};
}

}  // namespace search::v2::index
