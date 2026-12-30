#include "testing/testing.hpp"

#include "generator/generator_tests_support/test_feature.hpp"
#include "generator/generator_tests_support/test_mwm_builder.hpp"
#include "generator/generator_tests_support/test_with_classificator.hpp"

#include "search/region_address_getter.hpp"

#include "storage/country_info_getter.hpp"

#include "indexer/data_source.hpp"

#include "platform/local_country_file.hpp"
#include "platform/platform.hpp"
#include "platform/settings.hpp"

#include "geometry/mercator.hpp"

#include "base/scope_guard.hpp"

#include <string>

namespace region_address_getter_tests
{
using generator::tests_support::TestMwmBuilder;
using generator::tests_support::TestPOI;
using generator::tests_support::TestVillage;
using generator::tests_support::TestWithClassificator;

UNIT_CLASS_TEST(TestWithClassificator, RegionAddressGetter_Format)
{
  std::string originalLanguage;
  bool const hadLanguage = settings::Get(settings::kMapLanguageCode, originalLanguage);
  SCOPE_GUARD(restoreLanguage, [&]
  {
    if (hadLanguage)
      settings::Set(settings::kMapLanguageCode, originalLanguage);
    else
      settings::Delete(settings::kMapLanguageCode);
  });
  settings::Set(settings::kMapLanguageCode, std::string("en"));

  auto const infoGetter = storage::CountryInfoReader::CreateCountryInfoGetter(GetPlatform());
  auto const chicago = mercator::FromLatLon(41.875, -87.624367);
  auto const worldFile = platform::LocalCountryFile::MakeForTesting("World");
  FrozenDataSource worldSource;
  TEST_EQUAL(search::RegionAddressGetter(worldSource, *infoGetter).GetLocalizedRegionAddress(chicago), "Illinois, USA",
             ());
  TEST_EQUAL(worldSource.Register(worldFile).second, MwmSet::RegResult::Success, ());
  search::RegionAddressGetter worldGetter(worldSource, *infoGetter);
  auto const chicagoAddress = worldGetter.GetNearbyRegionAddress(chicago);
  TEST_EQUAL(worldGetter.GetLocalizedRegionAddress(chicagoAddress), "Chicago, Illinois, USA", ());
  // Berlin is both the locality name and a region name.
  TEST_EQUAL(worldGetter.GetLocalizedRegionAddress(mercator::FromLatLon(52.5038994, 13.3982282)), "Berlin, Germany",
             ());
  TEST_EQUAL(worldGetter.GetLocalizedRegionAddress(mercator::FromLatLon(62.730205, -46.939619)), "Greenland", ());
  TEST_EQUAL(worldGetter.GetLocalizedRegionAddress(m2::PointD(0, 0)), "", ());
  TEST(worldSource.Deregister(worldFile.GetCountryFile()), ());
  TEST_EQUAL(worldGetter.GetLocalizedRegionAddress(chicagoAddress), "Illinois, USA", ());

  auto const countryDir = GetPlatform().TmpPathForFile();
  TEST_EQUAL(Platform::MkDir(countryDir), Platform::ERR_OK, (countryDir));
  SCOPE_GUARD(removeCountry, [&] { Platform::RmDirRecursively(countryDir); });
  platform::LocalCountryFile countryFile(countryDir, platform::CountryFile("Germany"), 0);
  auto const villageCenter = mercator::FromLatLon(52, 13.3);
  {
    TestMwmBuilder builder(countryFile, feature::DataHeader::MapType::Country);
    builder.Add(TestVillage(villageCenter, "Test Village", "en", 10));
    // Put the query inside the map bounds even after coordinate quantization.
    auto const bounds = mercator::RectByCenterXYAndSizeInMeters(villageCenter, 1000);
    builder.Add(TestPOI(bounds.LeftBottom(), "West Station", "en"));
    builder.Add(TestPOI(bounds.RightTop(), "East Station", "en"));
  }
  FrozenDataSource countrySource;
  TEST_EQUAL(countrySource.Register(countryFile).second, MwmSet::RegResult::Success, ());
  search::RegionAddressGetter countryGetter(countrySource, *infoGetter);
  TEST_EQUAL(countryGetter.GetLocalizedRegionAddress(villageCenter), "Test Village, Germany", ());
}
}  // namespace region_address_getter_tests
