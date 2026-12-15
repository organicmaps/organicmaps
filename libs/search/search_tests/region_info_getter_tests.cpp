#include "testing/testing.hpp"

#include "search/region_info_getter.hpp"

#include "storage/country_tree.hpp"

#include "geometry/mercator.hpp"

#include "defines.hpp"

#include <string>

using namespace search;

namespace
{
class RegionInfoGetterTest
{
public:
  RegionInfoGetterTest()
  {
    m_regionInfoGetter.LoadCountriesTree();
    SetLocale("default");
  }

  void SetLocale(std::string const & locale) { m_regionInfoGetter.SetLocale(locale); }

  std::string GetLocalizedFullName(storage::CountryId const & id) const
  {
    return m_regionInfoGetter.GetLocalizedFullName(id);
  }

  std::string GetLocalizedCountryName(storage::CountryId const & id) const
  {
    return m_regionInfoGetter.GetLocalizedCountryName(id);
  }

protected:
  RegionInfoGetter m_regionInfoGetter;
};

UNIT_CLASS_TEST(RegionInfoGetterTest, CountryName)
{
  SetLocale("en");
  TEST_EQUAL(GetLocalizedCountryName("Russia_Moscow Oblast_East"), "Moscow Oblast", ());
  TEST_EQUAL(GetLocalizedCountryName("Russia_Moscow"), "Moscow", ());
  TEST_EQUAL(GetLocalizedCountryName("United States of America"), "USA", ());

  SetLocale("ru");
  TEST_EQUAL(GetLocalizedCountryName("Russia_Moscow Oblast_East"), "Московская область", ());
  TEST_EQUAL(GetLocalizedCountryName("Russia_Moscow"), "Москва", ());
  TEST_EQUAL(GetLocalizedCountryName("United States of America"), "США", ());
  TEST_EQUAL(GetLocalizedCountryName("Crimea"), "Крым", ());

  // En locale should be actually used.
  SetLocale("broken locale");
  TEST_EQUAL(GetLocalizedCountryName("Russia_Moscow Oblast_East"), "Moscow Oblast", ());
  TEST_EQUAL(GetLocalizedCountryName("Russia_Moscow"), "Moscow", ());
  TEST_EQUAL(GetLocalizedCountryName("United States of America"), "USA", ());

  SetLocale("zh-Hans");
  TEST_EQUAL(GetLocalizedCountryName("Russia_Moscow Oblast_East"), "莫斯科州", ());
  TEST_EQUAL(GetLocalizedCountryName("Russia_Moscow"), "莫斯科", ());
  TEST_EQUAL(GetLocalizedCountryName("United States of America"), "美国", ());
}

UNIT_CLASS_TEST(RegionInfoGetterTest, FullName)
{
  SetLocale("ru");
  TEST_EQUAL(GetLocalizedFullName("Russia_Moscow Oblast_East"), "Московская область, Россия", ());
  TEST_EQUAL(GetLocalizedFullName("Crimea"), "Крым", ());

  // The map and its group have one name.
  TEST_EQUAL(GetLocalizedFullName("Georgia"), "Грузия", ());
  // A map which is a part of its country by a direction has the short name of the country.
  TEST_EQUAL(GetLocalizedFullName("Mexico_East"), "Мексика", ());
  SetLocale("en");
  TEST_EQUAL(GetLocalizedFullName("Georgia"), "Georgia", ());
  TEST_EQUAL(GetLocalizedFullName("Brazil_Goias_Brasilia"), "Brazil", ());
  TEST_EQUAL(GetLocalizedFullName("Brazil_Goias_North"), "Goiás, Brazil", ());
  TEST_EQUAL(GetLocalizedFullName("Mexico_East"), "Mexico", ());
  TEST_EQUAL(GetLocalizedFullName("Congo-Kinshasa_West"), "DR Congo", ());
  TEST_EQUAL(GetLocalizedFullName("Bolivia_North"), "Bolivia", ());
  TEST_EQUAL(GetLocalizedFullName("Bolivia_South"), "Bolivia", ());
  TEST_EQUAL(GetLocalizedFullName("New Zealand North_Auckland"), "New Zealand", ());
}

// The name of a map which splits a bigger one, "Mexico — East", is for the list of the maps: an address has the short
// name of the map.
UNIT_CLASS_TEST(RegionInfoGetterTest, NoSplitNamesInAddress)
{
  storage::CountryTree countries;
  storage::CountriesInfo info;
  storage::LoadCountriesFromFile(COUNTRIES_FILE, countries, info);

  SetLocale("en");
  size_t maps = 0;
  countries.GetRoot().ForEachDescendant([&](storage::CountryTree::Node const & node)
  {
    if (!node.IsLeaf())
      return;
    ++maps;
    auto const & id = node.Value().Name();
    auto const name = GetLocalizedFullName(id);
    TEST(name.find(" — ") == std::string::npos, (id, name));
  });
  TEST_GREATER(maps, 1000, ());
}

// The map of the west of Maryland holds the District of Columbia: a point of the district has its region.
UNIT_CLASS_TEST(RegionInfoGetterTest, DistrictOfColumbia)
{
  auto const getName = [this](storage::CountryId const & id, ms::LatLon const & point)
  { return m_regionInfoGetter.GetLocalizedFullName(id, mercator::FromLatLon(point)); };

  // The White House, Anacostia, Chevy Chase by the north-west side, Deanwood by the east corner.
  ms::LatLon const whiteHouse(38.8977, -77.0365);
  for (auto const & point : {whiteHouse, ms::LatLon(38.8620, -76.9850), {38.9650, -77.0750}, {38.8930, -76.9250}})
  {
    TEST_EQUAL(RegionInfoGetter::GetRegionId("US_Maryland_and_DC", mercator::FromLatLon(point)),
               "US_District of Columbia", (point));
  }
  SetLocale("en");
  TEST_EQUAL(getName("US_Maryland_and_DC", whiteHouse), "District of Columbia, USA", ());
  SetLocale("ru");
  TEST_EQUAL(getName("US_Maryland_and_DC", whiteHouse), "Округ Колумбия, США", ());

  // Bethesda, 5404 Wisconsin Avenue by the north-west side, Takoma Park by the north-east one, Oxon Hill Road by the
  // south corner.
  SetLocale("en");
  for (auto const & point :
       {ms::LatLon(38.9807, -77.0947), {38.96128, -77.08666}, {38.9779, -77.0075}, {38.8050, -77.0190}})
    TEST_EQUAL(getName("US_Maryland_and_DC", point), "Maryland, USA", (point));
  // Another map keeps its region in the district: the nearest address may be in another map.
  TEST_EQUAL(RegionInfoGetter::GetRegionId("US_Virginia_Alexandria", mercator::FromLatLon(whiteHouse)),
             "US_Virginia_Alexandria", ());
}
}  // namespace
