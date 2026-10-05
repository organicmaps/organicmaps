#include "testing/testing.hpp"

#include "indexer/data_header.hpp"

#include "platform/mwm_version.hpp"
#include "platform/platform.hpp"

#include "coding/file_writer.hpp"
#include "coding/files_container.hpp"
#include "coding/varint.hpp"
#include "coding/writer.hpp"

#include "base/scope_guard.hpp"

#include "defines.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace data_header_tests
{
using feature::DataHeader;
using Range = std::pair<uint32_t, uint32_t>;

// The version section of a map of the format, like version::WriteVersion writes the latest one.
std::vector<uint8_t> MakeVersion(version::Format format)
{
  std::vector<uint8_t> buffer;
  MemWriter writer(buffer);
  writer.Write("MWM", 4);
  WriteVarUint(writer, static_cast<uint32_t>(format));
  WriteVarUint(writer, uint32_t{0} /* secondsSinceEpoch */);
  return buffer;
}

UNIT_TEST(DataHeader_FeatureOffsetsByFormat)
{
  DataHeader header;
  header.SetType(DataHeader::MapType::Country);
  int constexpr kScales[] = {10, 12, 14, 17};
  header.SetScales(kScales);
  header.SetFeatureOffsets({3, 5, 8, 13});

  auto const path = GetPlatform().WritablePathForFile("data_header_tests" DATA_FILE_EXTENSION);
  SCOPE_GUARD(removeFile, [&path] { FileWriter::DeleteFileX(path); });
  {
    FilesContainerW cont(path);
    cont.Write(MakeVersion(version::Format::v12), VERSION_FILE_TAG);
    header.Save(*cont.GetWriter(HEADER_FILE_TAG));
  }

  std::string bytes;
  {
    FilesContainerR const cont(path);
    TEST_EQUAL(version::MwmVersion::Read(cont).GetFormat(), version::Format::v12, ());
    DataHeader const loaded(cont);
    TEST_EQUAL(loaded.GetFeatureRange(DataHeader::FeatureGroup::Streets), Range(0, 3), ());
    TEST_EQUAL(loaded.GetFeatureRange(DataHeader::FeatureGroup::Pois), Range(3, 5), ());
    TEST_EQUAL(loaded.GetFeatureRange(DataHeader::FeatureGroup::Places), Range(5, 8), ());
    TEST_EQUAL(loaded.GetFeatureRange(DataHeader::FeatureGroup::Other), Range(8, 13), ());
    TEST_EQUAL(loaded.GetFeatureCount(), 13, ());
    cont.GetReader(HEADER_FILE_TAG).ReadAsString(bytes);
  }

  // The header of a v11 map ends before the offsets: a varint byte for each of them.
  {
    FilesContainerW cont(path);
    cont.Write(MakeVersion(version::Format::v11), VERSION_FILE_TAG);
    cont.Write(bytes.data(), bytes.size() - static_cast<size_t>(DataHeader::FeatureGroup::Count), HEADER_FILE_TAG);
  }
  {
    FilesContainerR const cont(path);
    TEST_EQUAL(version::MwmVersion::Read(cont).GetFormat(), version::Format::v11, ());
    DataHeader const old(cont);
    TEST_EQUAL(old.GetType(), DataHeader::MapType::Country, ());
    TEST_EQUAL(old.GetLastScale(), 17, ());
    for (auto const group : {DataHeader::FeatureGroup::Streets, DataHeader::FeatureGroup::Pois,
                             DataHeader::FeatureGroup::Places, DataHeader::FeatureGroup::Other})
      TEST_EQUAL(old.GetFeatureRange(group), Range(0, 0), ());
    TEST_EQUAL(old.GetFeatureCount(), 0, ());
  }
}
}  // namespace data_header_tests
