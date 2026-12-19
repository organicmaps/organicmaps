#pragma once

#include "search-v2/settings.hpp"

#include "coding/point_coding.hpp"
#include "coding/reader.hpp"

#include "geometry/rect2d.hpp"

#include "base/assert.hpp"

#include <string>
#include <string_view>

class FilesContainerR;

namespace search::v2
{
namespace data
{

double constexpr const kLonLatEps = 0.0001;             // epsilon in degrees
double constexpr const kCoordCompressPrecisionM = 1.0;  // meters

class CompressMetaInfo
{
  std::string m_filePath;

  std::string m_region;

  template <typename FunctorT>
  void ForEachMember(FunctorT && functor);
  template <class TReader>
  void Load(TReader const & reader);

public:
  double m_minLat = 0, m_minLon = 0;
  double m_maxLat = 0, m_maxLon = 0;

  uint32_t m_precisionX = 0;
  uint32_t m_precisionY = 0;

  uint32_t m_mwmFeatureCount = 0;

  uint32_t m_wayFeatureNumWithName = 0;

  void Save();

  void GeneratePrecision(double compressPrecision);

  explicit CompressMetaInfo(FilesContainerR const & cont);

  /// For the generation: the meta info of a new container, saved to filePath + SEARCH_V2_META_FILE_TAG.
  CompressMetaInfo(std::string const & filePath, std::string region);

  void Init(m2::RectD const & boundsRect);

  static SettingsHandle GetRegionSettings();

  std::string const & GetRegion() const { return m_region; }

  m2::RectD GetBoundRect() const { return {m_minLon, m_minLat, m_maxLon, m_maxLat}; }
  PointQuantizer GetCodingParams() const
  {
    ASSERT_GREATER(m_precisionX, 0, ());
    ASSERT_LESS(m_precisionX, 32, ());
    ASSERT_GREATER(m_precisionY, 0, ());
    ASSERT_LESS(m_precisionY, 32, ());
    return {GetBoundRect(), {uint32_t{1} << m_precisionX, uint32_t{1} << m_precisionY}};
  }

  /// @name Dependent from m_region.
  /// @{
  uint32_t GetStreetLookupRadiusM() const;
  /// The radius of the lookup of the POIs around a street in the map of a region, @see StreetPoiSearch::ForEachPoi.
  static uint32_t GetStreetLookupRadiusM(std::string_view region);
  /// @}
};

}  // namespace data
}  // namespace search::v2
