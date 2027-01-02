#include "testing/testing.hpp"

#include "map/framework.hpp"
#include "map/place_page_info.hpp"

#include "indexer/classificator.hpp"

#include "platform/local_country_file.hpp"

#include "coding/string_utf8_multilang.hpp"

#include "geometry/mercator.hpp"

#include <algorithm>
#include <vector>

UNIT_TEST(Framework_RefreshSelectedPlaceAfterMapUpdate)
{
  Framework frm({}, false /* loadMaps */);
  auto const map = platform::LocalCountryFile::MakeForTesting("minsk-pass");
  frm.RegisterMap(map);
  auto const point = mercator::FromLatLon(53.89395, 27.567365);
  auto const original = frm.GetFeatureAtPoint(point);
  TEST(original.IsValid(), ());
  frm.ShowFeature(original);
  auto const title = frm.GetCurrentPlacePageInfo().GetTitle();

  // The old feature index cannot identify the restaurant in the replacement map.
  frm.DeregisterAllMaps();
  frm.RegisterMap(map);
  auto const replacement = frm.GetFeatureAtPoint(point);
  TEST(replacement.IsValid(), ());
  TEST_NOT_EQUAL(original, replacement, ());
  frm.RefreshPlacePageAfterMapUpdate();
  auto const & info = frm.GetCurrentPlacePageInfo();
  TEST_EQUAL(info.GetID(), replacement, ());
  TEST_EQUAL(info.GetTitle(), title, ());

  auto const location = info.GetMercator();
  frm.DeregisterAllMaps();
  frm.RefreshPlacePageAfterMapUpdate();
  auto const & pin = frm.GetCurrentPlacePageInfo();
  TEST(!pin.IsFeature(), ());
  TEST_EQUAL(pin.GetMercator(), location, ());
  TEST(pin.NeedsMapForEditing(), ());
  TEST(!pin.CanEditPlace(), ());
}

UNIT_TEST(Framework_ForEachFeatureAtPoint_And_Others)
{
  using namespace std;

  Framework frm({} /* params */, false /* loadMaps */);
  frm.RegisterMap(platform::LocalCountryFile::MakeForTesting("minsk-pass"));

  // May vary according to the new minsk-pass data. The point is on the lift gate node, so that
  // all three ForEachFeatureAtPoint branches (Point, Line, Area) are covered.
  vector<char const *> types = {
      "highway|footway|",
      "psurface|paved_good|",

      "highway|service|parking_aisle|",
      "psurface|paved_good|",

      "landuse|retail|",

      "amenity|parking|private|",

      "barrier|lift_gate|",
  };
  frm.ForEachFeatureAtPoint([&](FeatureType & ft)
  {
    ft.ForEachType([&types](uint32_t type)
    {
      string const strType = classif().GetFullObjectName(type);
      auto found = find(types.begin(), types.end(), strType);
      TEST(found != types.end(), (strType));
      types.erase(found);
    });
  }, mercator::FromLatLon(53.8826401, 27.5378486), scales::GetUpperScale());
  TEST_EQUAL(0, types.size(), (types));

  ftypes::IsBuildingChecker const & isBuilding = ftypes::IsBuildingChecker::Instance();
  {
    // Restaurant in the building.
    auto const id = frm.GetFeatureAtPoint(mercator::FromLatLon(53.89395, 27.567365));
    TEST(id.IsValid(), ());
    frm.GetDataSource().ReadFeature([&](FeatureType & ft)
    {
      TEST_EQUAL("Родны Кут", ft.GetDefaultName(), ());
      TEST(!isBuilding(ft), ());
    }, id);
  }

  {
    // Same building as above, very close to the restaurant.
    auto const id = frm.GetFeatureAtPoint(mercator::FromLatLon(53.893603, 27.567032));
    TEST(id.IsValid(), ());
    frm.GetDataSource().ReadFeature([&](FeatureType & ft) { TEST(isBuilding(ft), ()); }, id);
  }
}
