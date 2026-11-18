#include "testing/testing.hpp"

#include "search-v2/feature_id.hpp"
#include "search-v2/ids_set.hpp"

#include <cstdint>

namespace search_v2_feature_id_tests
{
using namespace search::v2;

UNIT_TEST(SearchV2_FeatureIds_LocalDomains)
{
  feature::DataHeader header;
  header.SetFeatureOffsets({3, 8, 10, 14});
  TEST_EQUAL(GetFeatureCount(header, Type::STREET), 3, ());
  TEST_EQUAL(GetFeatureCount(header, Type::POI), 5, ());
  TEST_EQUAL(GetFeatureCount(header, Type::PLACE), 2, ());

  // Local zero identifies three different native features.
  TEST_EQUAL(GetNativeFeatureId(header, Type::STREET, 0), 0, ());
  TEST_EQUAL(GetNativeFeatureId(header, Type::POI, 0), 3, ());
  TEST_EQUAL(GetNativeFeatureId(header, Type::PLACE, 0), 8, ());
  for (auto const type : {Type::STREET, Type::POI, Type::PLACE})
  {
    auto const [begin, end] = GetFeatureRange(header, type);
    TEST_EQUAL(GetLocalFeatureId(header, type, begin), 0, (type));
    TEST_EQUAL(GetNativeFeatureId(header, type, end - begin - 1), end - 1, (type));
    for (uint32_t nativeId = begin; nativeId < end; ++nativeId)
      TEST_EQUAL(GetNativeFeatureId(header, type, GetLocalFeatureId(header, type, nativeId)), nativeId, (type));
  }
}

UNIT_TEST(SearchV2_FeatureIds_EmptyGroups)
{
  feature::DataHeader header;
  header.SetFeatureOffsets({0, 2, 2, 3});
  TEST_EQUAL(GetFeatureCount(header, Type::STREET), 0, ());
  TEST_EQUAL(GetFeatureCount(header, Type::POI), 2, ());
  TEST_EQUAL(GetFeatureCount(header, Type::PLACE), 0, ());
  TEST_EQUAL(GetNativeFeatureId(header, Type::POI, 0), 0, ());
  TEST_EQUAL(GetNativeFeatureId(header, Type::POI, 1), 1, ());
  TEST_EQUAL(GetLocalFeatureId(header, Type::POI, 0), 0, ());
  TEST_EQUAL(GetLocalFeatureId(header, Type::POI, 1), 1, ());
}

UNIT_TEST(SearchV2_FeatureIds_LargeNativeOffsets)
{
  // The streets take all the ids which an index can have.
  uint32_t constexpr kEnd = idset::kMaxId + 3;
  feature::DataHeader header;
  header.SetFeatureOffsets({kEnd - 3, kEnd - 2, kEnd - 1, kEnd});
  TEST_EQUAL(GetFeatureCount(header, Type::POI), 1, ());
  TEST_EQUAL(GetFeatureCount(header, Type::PLACE), 1, ());
  TEST_EQUAL(GetNativeFeatureId(header, Type::POI, 0), kEnd - 3, ());
  TEST_EQUAL(GetNativeFeatureId(header, Type::PLACE, 0), kEnd - 2, ());
  TEST_EQUAL(GetLocalFeatureId(header, Type::POI, kEnd - 3), 0, ());
  TEST_EQUAL(GetLocalFeatureId(header, Type::PLACE, kEnd - 2), 0, ());
}
}  // namespace search_v2_feature_id_tests
