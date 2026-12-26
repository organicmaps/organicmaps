#include "search-v2/compress.hpp"

#include "coding/file_reader.hpp"
#include "coding/files_container.hpp"
#include "coding/read_write_utils.hpp"

#include "geometry/distance_on_sphere.hpp"

#include "base/assert.hpp"

#include "defines.hpp"

namespace search::v2
{
namespace data
{
namespace
{

uint32_t constexpr kFormatVersion = 1;

struct FunctorWrite
{
  explicit FunctorWrite(FileWriter & out) : file(out)
  {
    uint8_t prolog[3] = {'O', 'M', 'S'};
    file.Write(prolog, sizeof(prolog));
    (*this)(kFormatVersion);
  }

  template <typename T>
  void operator()(T const & value)
  {
    file.Write(&value, sizeof(T));
  }

  void operator()(std::string const & value) { rw::Write(file, value); }

  FileWriter & file;
};

template <class TReader>
struct FunctorRead
{
  explicit FunctorRead(TReader const & reader) : m_source(reader)
  {
    uint8_t prolog[3];
    m_source.Read(prolog, sizeof(prolog));
    CHECK(prolog[0] == 'O' && prolog[1] == 'M' && prolog[2] == 'S', ("Unsupported search index format"));
    uint32_t format;
    (*this)(format);
    CHECK_EQUAL(format, kFormatVersion, ("Unsupported search index format"));
  }

  template <typename T>
  void operator()(T & value)
  {
    m_source.Read(&value, sizeof(T));
  }

  void operator()(std::string & value) { rw::Read(m_source, value); }

  ReaderSource<TReader const &> m_source;
};
}  // namespace

template <typename FunctorT>
void CompressMetaInfo::ForEachMember(FunctorT && functor)
{
  functor(m_minLat);
  functor(m_minLon);
  functor(m_maxLat);
  functor(m_maxLon);

  functor(m_precisionX);
  functor(m_precisionY);

  functor(m_mwmFeatureCount);

  functor(m_wayFeatureNumWithName);

  functor(m_region);
}

void CompressMetaInfo::Save()
{
  FileWriter writer(m_filePath);
  ForEachMember(FunctorWrite(writer));
}

template <class TReader>
void CompressMetaInfo::Load(TReader const & reader)
{
  FunctorRead<TReader> fn(reader);

  ForEachMember(fn);
  // The bits of a coordinate, @see GetCodingParams.
  CHECK(m_precisionX > 0 && m_precisionX < 32, (m_precisionX));
  CHECK(m_precisionY > 0 && m_precisionY < 32, (m_precisionY));
}

void CompressMetaInfo::GeneratePrecision(double compressPrecision)
{
  using ms::DistanceOnEarth;

  // Distances along longitude are equal.
  double const distLat = DistanceOnEarth(m_minLat, m_minLon, m_maxLat, m_minLon);

  double lat = 0;  // Max distance is along 0 latitude.
  if (m_minLat * m_maxLat > 0)
    lat = fabs(m_minLat) < fabs(m_maxLat) ? m_minLat : m_maxLat;

  double distLon;
  if (m_minLon * m_maxLon > 0)
  {
    distLon = DistanceOnEarth(lat, m_minLon, lat, m_maxLon);
  }
  else
  {
    // DistanceOnEarth returns shortest distance on circle (e.g. dist(-180 -> 180) == 0).
    // That's why do split distance calculation on 0 longitude (e.g. dist(-180 -> 180) == 4e7 m).
    distLon = DistanceOnEarth(lat, m_minLon, lat, 0) + DistanceOnEarth(lat, 0, lat, m_maxLon);
  }

  m_precisionX = static_cast<uint32_t>(std::max(1.0, std::floor(std::log2(distLon / compressPrecision)) + 1.0));
  m_precisionY = static_cast<uint32_t>(std::max(1.0, std::floor(std::log2(distLat / compressPrecision)) + 1.0));
}

CompressMetaInfo::CompressMetaInfo(FilesContainerR const & cont)
{
  Load(cont.GetReader(SEARCH_V2_META_FILE_TAG));
}

CompressMetaInfo::CompressMetaInfo(std::string const & filePath, std::string region)
  : m_filePath(filePath + SEARCH_V2_META_FILE_TAG)
  , m_region(std::move(region))
{}

void CompressMetaInfo::Init(m2::RectD const & boundsRect)
{
  m_minLon = boundsRect.minX();
  m_minLat = boundsRect.minY();
  m_maxLon = boundsRect.maxX();
  m_maxLat = boundsRect.maxY();

  GeneratePrecision(kCoordCompressPrecisionM);
}

SettingsHandle CompressMetaInfo::GetRegionSettings()
{
  return SettingsHandle(GetBuiltinSettings());
}

uint32_t CompressMetaInfo::GetStreetLookupRadiusM() const
{
  return GetStreetLookupRadiusM(m_region);
}

uint32_t CompressMetaInfo::GetStreetLookupRadiusM(std::string_view region)
{
  if (region.starts_with("US_"))
    return 100;
  else
    return 200;
}

}  // namespace data
}  // namespace search::v2
