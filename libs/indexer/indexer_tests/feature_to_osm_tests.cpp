#include "testing/testing.hpp"

#include "generator/generator_tests_support/test_feature.hpp"
#include "generator/generator_tests_support/test_with_custom_mwms.hpp"

#include "indexer/feature_decl.hpp"
#include "indexer/feature_to_osm.hpp"

#include "coding/file_writer.hpp"
#include "coding/files_container.hpp"
#include "coding/reader.hpp"

#include "base/geo_object_id.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include "defines.hpp"

namespace feature_to_osm_tests
{
using namespace indexer;
using namespace generator::tests_support;

using Entries = std::vector<std::pair<uint32_t, base::GeoObjectId>>;

Entries GetEntries(FeatureIdToGeoObjectIdTwoWay const & map)
{
  Entries res;
  map.ForEachEntry([&res](uint32_t fid, base::GeoObjectId gid) { res.emplace_back(fid, gid); });
  std::sort(res.begin(), res.end());
  return res;
}

using FeatureIdToGeoObjectIdTest = TestWithCustomMwms;

UNIT_TEST(FeatureIdToGeoObjectId_BadHeader)
{
  using SerDes = FeatureIdToGeoObjectIdSerDes;

  auto const deserialize = [](std::vector<uint8_t> const & buf)
  {
    FeatureIdToGeoObjectIdBimapMem map;
    MemReader reader(buf.data(), buf.size());
    return SerDes::Deserialize(reader, map);
  };

  // Too short to hold the header.
  TEST(!deserialize(std::vector<uint8_t>(SerDes::kHeaderOffset - 1, 0)), ());

  // Long enough, but the magic does not match.
  TEST(!deserialize(std::vector<uint8_t>(2 * SerDes::kHeaderOffset, 0)), ());

  // Valid magic, unknown version.
  std::vector<uint8_t> buf(2 * SerDes::kHeaderOffset, 0);
  std::copy(SerDes::kHeaderMagic.begin(), SerDes::kHeaderMagic.end(), buf.begin());
  buf[SerDes::kHeaderMagic.size()] = 0xFF;
  TEST(!deserialize(buf), ());
}

UNIT_CLASS_TEST(FeatureIdToGeoObjectIdTest, Smoke)
{
  Entries const kEntries = {
      {0, base::MakeOsmNode(123)},
      {1, base::MakeOsmWay(456)},
      {2, base::MakeOsmRelation(789)},
  };

  FeatureIdToGeoObjectIdBimapMem origM;
  for (auto const & e : kEntries)
    origM.Add(e.first, e.second);

  FeatureIdToGeoObjectIdTwoWay map(m_dataSource);
  TEST(!map.Load(), ());

  // Replace the empty section created by TestMwmBuilder.
  auto const testWorldId = BuildWorld([](TestMwmBuilder &) {});
  auto const & testWorld = testWorldId.GetInfo()->GetLocalFile();

  {
    FilesContainerW container(testWorld.GetPath(MapFileType::Map), FileWriter::OP_WRITE_EXISTING);
    auto writer = container.GetWriter(FEATURE_TO_OSM_FILE_TAG);
    FeatureIdToGeoObjectIdSerDes::Serialize(*writer, origM);
  }

  TEST(map.Load(), ());
  TEST_EQUAL(GetEntries(map), kEntries, ());

  for (auto const & [index, id] : kEntries)
  {
    FeatureID const fid(testWorldId, index);
    base::GeoObjectId gid;
    TEST(map.GetGeoObjectId(fid, gid), ());
    TEST_EQUAL(id, gid, ());

    FeatureID reverse;
    TEST(map.GetFeatureID(id, reverse), ());
    TEST_EQUAL(reverse, fid, ());
  }

  TEST(m_dataSource.DeregisterMap(testWorld.GetCountryFile()), ());
  TestCity const city(m2::PointD(0, 0), "Paris", "fr", 100 /* rank */);
  BuildMwm("replacementWorld", feature::DataHeader::MapType::World,
           [&](TestMwmBuilder & builder) { builder.Add(city); });
  TEST(map.Load(), ());
  Entries const replacement{{0, base::MakeOsmNode(city.GetId())}};
  TEST_EQUAL(GetEntries(map), replacement, ());
}

UNIT_CLASS_TEST(FeatureIdToGeoObjectIdTest, MissingSection)
{
  auto const id = BuildWorld([](TestMwmBuilder &) {});
  auto const path = id.GetInfo()->GetLocalFile().GetPath(MapFileType::Map);
  FilesContainerW(path, FileWriter::OP_WRITE_EXISTING).DeleteSection(FEATURE_TO_OSM_FILE_TAG);
  TEST(!FeatureIdToGeoObjectIdTwoWay(m_dataSource).Load(), ());
}
}  // namespace feature_to_osm_tests
