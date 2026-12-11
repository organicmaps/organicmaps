#include "testing/testing.hpp"

#include "search-v2/compress.hpp"

namespace search_v2_compress_tests
{
UNIT_TEST(SearchV2_StreetLookupRadius)
{
  for (auto const * region : {"US_Alaska", "US_California_LA", "US_New York_New York"})
  {
    search::v2::data::CompressMetaInfo const meta("", region);
    TEST_EQUAL(meta.GetStreetLookupRadiusM(), 100, (region));
  }

  // Region names are the case-sensitive MWM identifiers, not ISO country codes.
  for (auto const * region :
       {"Germany_Berlin", "Georgia", "Australia", "Russia_Moscow", "us_california", "us-california"})
  {
    search::v2::data::CompressMetaInfo const meta("", region);
    TEST_EQUAL(meta.GetStreetLookupRadiusM(), 200, (region));
  }
}
}  // namespace search_v2_compress_tests
