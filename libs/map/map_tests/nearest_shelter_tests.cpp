#include "testing/testing.hpp"

#include "generator/generator_tests_support/test_feature.hpp"
#include "generator/generator_tests_support/test_mwm_builder.hpp"

#include "map/framework.hpp"

#include "drape_frontend/drape_frontend_tests/visual_params_fixture.hpp"

#include "indexer/data_header.hpp"
#include "indexer/mwm_set.hpp"

#include "platform/local_country_file.hpp"
#include "platform/local_country_file_utils.hpp"
#include "platform/platform.hpp"

#include "geometry/point2d.hpp"

namespace nearest_shelter_tests
{
using namespace generator::tests_support;
using df::test_support::VisualParamsFixture;
using platform::LocalCountryFile;

UNIT_CLASS_TEST(VisualParamsFixture, Framework_FindNearestShelter)
{
  Framework frm({} /* params */, false /* loadMaps */);

  LocalCountryFile country(GetPlatform().WritableDir(), platform::CountryFile("ShelterLand"), 0 /* version */);
  platform::CountryIndexes::DeleteFromDisk(country);
  country.DeleteFromDisk(MapFileType::Map);
  {
    TestMwmBuilder builder(country, feature::DataHeader::MapType::Country);

    // 0.001 mercator units are ~110 m at the equator.
    TestPOI weatherShelter({0.001, 0}, "Weather", "en");
    weatherShelter.SetTypes({{"amenity", "shelter"}});
    builder.Add(weatherShelter);

    TestPOI nearShelter({0.005, 0}, "Near", "en");
    nearShelter.SetTypes({{"amenity", "shelter", "bomb_shelter"}});
    builder.Add(nearShelter);

    TestPOI farShelter({0.01, 0}, "Far", "en");
    farShelter.SetTypes({{"amenity", "shelter", "bomb_shelter"}});
    builder.Add(farShelter);

    TestPOI remoteShelter({0.2, 0}, "Remote", "en");
    remoteShelter.SetTypes({{"amenity", "shelter", "bomb_shelter"}});
    builder.Add(remoteShelter);
  }
  TEST_EQUAL(frm.RegisterMap(country).second, MwmSet::RegResult::Success, ());

  auto const nameOf = [&frm](FeatureID const & fid) { return std::string(frm.GetMapObjectByID(fid).GetDefaultName()); };

  FeatureID const fromOrigin = frm.FindNearestShelter({0, 0});
  TEST(fromOrigin.IsValid(), ());
  TEST_EQUAL(nameOf(fromOrigin), "Near", ());

  FeatureID const fromEast = frm.FindNearestShelter({0.012, 0});
  TEST(fromEast.IsValid(), ());
  TEST_EQUAL(nameOf(fromEast), "Far", ());

  // ~11 km from the closest one: beyond the walking radius.
  TEST(!frm.FindNearestShelter({0.1, 0}).IsValid(), ());

  frm.DeregisterAllMaps();
  platform::CountryIndexes::DeleteFromDisk(country);
  country.DeleteFromDisk(MapFileType::Map);
}
}  // namespace nearest_shelter_tests
