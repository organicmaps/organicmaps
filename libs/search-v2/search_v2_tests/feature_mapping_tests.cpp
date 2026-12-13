#include "testing/testing.hpp"

#include "search-v2/feature_mapping.hpp"
#include "search-v2/types.hpp"

#include "coding/file_reader.hpp"
#include "coding/file_writer.hpp"
#include "coding/reader.hpp"
#include "coding/writer.hpp"

#include "platform/platform.hpp"

#include "base/scope_guard.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace search_v2_feature_mapping_tests
{
using namespace search::v2;
using MemoryMapping = index::FeatureMappingT<MemReader>;

std::vector<uint8_t> Serialize(index::FeatureMapping::BuilderT & builder)
{
  std::vector<uint8_t> bytes;
  MemWriter writer(bytes);
  builder.Flush(writer);
  return bytes;
}

UNIT_TEST(SearchV2_FeatureMappingNativeIds)
{
  index::FeatureMapping::BuilderT builder(7);
  builder.Add(1, 0);
  builder.Add(3, (1U << 29) + 17);
  builder.Add(6, kInvalidFeatureID - 1);
  auto const bytes = Serialize(builder);
  MemoryMapping mapping(MemReader(bytes.data(), bytes.size()));
  TEST_EQUAL(mapping.Get(0), kInvalidFeatureID, ());
  TEST_EQUAL(mapping.Get(1), 0, ());
  TEST_EQUAL(mapping.Get(2), kInvalidFeatureID, ());
  TEST_EQUAL(mapping.Get(3), (1U << 29) + 17, ());
  TEST_EQUAL(mapping.Get(4), kInvalidFeatureID, ());
  TEST_EQUAL(mapping.Get(5), kInvalidFeatureID, ());
  TEST_EQUAL(mapping.Get(6), kInvalidFeatureID - 1, ());
}

// Few links among many features take presence bits and the linked values, not a slot per feature.
UNIT_TEST(SearchV2_FeatureMappingSparse)
{
  uint32_t constexpr kCount = 100000;
  std::map<uint32_t, search::v2::FeatureID> const links = {{0, 5}, {63, 0}, {64, 1000}, {4097, 77}, {kCount - 1, 2046}};
  index::FeatureMapping::BuilderT builder(kCount);
  for (auto const & [key, value] : links)
    builder.Add(key, value);

  auto const bytes = Serialize(builder);
  // The slots would take 11 bits each.
  TEST_LESS(bytes.size(), kCount * 11 / 8 / 5, ());

  MemoryMapping mapping(MemReader(bytes.data(), bytes.size()));
  for (uint32_t key = 0; key < kCount; ++key)
  {
    auto const it = links.find(key);
    TEST_EQUAL(mapping.Get(key), it == links.end() ? kInvalidFeatureID : it->second, (key));
  }
}

// Links of nearly all features keep a slot per feature.
UNIT_TEST(SearchV2_FeatureMappingDense)
{
  uint32_t constexpr kCount = 1000;
  auto const hasLink = [](uint32_t key) { return key % 50 != 7; };
  index::FeatureMapping::BuilderT builder(kCount);
  for (uint32_t key = 0; key < kCount; ++key)
    if (hasLink(key))
      builder.Add(key, key % 127);

  auto const bytes = Serialize(builder);
  // No presence bits, the vector header and 7 bits per slot.
  TEST_EQUAL(bytes.size(), 8 + 5 + (kCount * 7 + 7) / 8, ());

  MemoryMapping mapping(MemReader(bytes.data(), bytes.size()));
  for (uint32_t key = 0; key < kCount; ++key)
    TEST_EQUAL(mapping.Get(key), hasLink(key) ? key % 127 : kInvalidFeatureID, (key));
}

// The links of few features to several ones each: a link takes the bits of the biggest key and of the count of
// the features which the values are of.
UNIT_TEST(SearchV2_FeatureLinks)
{
  using MemoryLinks = index::FeatureLinksT<MemReader>;
  using ValueT = search::v2::FeatureID;
  uint32_t constexpr kValuesCount = 100000;
  std::map<uint32_t, std::vector<ValueT>> const links = {
      {0, {5}}, {7, {0, 1, kValuesCount - 1}}, {4097, {77, 78}}, {1U << 24, {42}}};

  index::FeatureLinks::BuilderT builder(kValuesCount);
  for (auto const & [key, values] : links)
    for (auto const value : values)
      builder.Add(key, value);
  std::vector<uint8_t> bytes;
  MemWriter writer(bytes);
  builder.Flush(writer);
  // The header of the vector and 25 + 17 bits of a link.
  TEST_EQUAL(bytes.size(), 5 + (7 * (25 + 17) + 7) / 8, ());

  MemoryLinks const reader(MemReader(bytes.data(), bytes.size()), kValuesCount);
  for (uint32_t const key : {0U, 1U, 6U, 7U, 8U, 4097U, 1U << 24, (1U << 24) + 1})
  {
    std::vector<ValueT> values;
    reader.ForEach(key, [&values](ValueT value) { values.push_back(value); });
    auto const it = links.find(key);
    TEST_EQUAL(values, it == links.end() ? std::vector<ValueT>() : it->second, (key));
  }

  // A map without such links.
  index::FeatureLinks::BuilderT noLinks(kValuesCount);
  bytes.clear();
  MemWriter emptyWriter(bytes);
  noLinks.Flush(emptyWriter);
  MemoryLinks const empty(MemReader(bytes.data(), bytes.size()), kValuesCount);
  empty.ForEach(7, [](ValueT value) { TEST(false, (value)); });
}

// Both layouts of the vector under the mapping, read from memory and from a file as an index does.
UNIT_TEST(SearchV2_SparseBitsDDVector)
{
  using BuilderT = cont::SparseBitsDDVectorBuilder<uint32_t, uint32_t>;
  uint32_t constexpr kCount = 50000;
  std::string const path = GetPlatform().TmpPathForFile("search_v2_sparse_bits", ".bin");
  SCOPE_GUARD(removeFile, [&path] { FileWriter::DeleteFileX(path); });

  for (uint32_t const step : {1, 1000})
  {
    BuilderT builder(kCount);
    for (uint32_t i = 0; i < kCount; i += step)
      builder.Add(i, i % 1000 + 1);

    std::vector<uint8_t> bytes;
    MemWriter writer(bytes);
    builder.Flush(writer);
    {
      FileWriter file(path);
      file.Write(bytes.data(), bytes.size());
    }

    auto const check = [&](auto const & vector)
    {
      TEST_EQUAL(vector.size(), kCount, ());
      for (uint32_t i = 0; i < kCount; ++i)
        TEST_EQUAL(vector.get(i), i % step == 0 ? i % 1000 + 1 : 0, (step, i));
    };
    check(cont::MemoryAdapter<BuilderT::ContainerT>(MemReader(bytes.data(), bytes.size())));
    check(cont::FileAdapter<BuilderT::ContainerT>(std::make_unique<FileReader>(path)));
  }
}

}  // namespace search_v2_feature_mapping_tests
