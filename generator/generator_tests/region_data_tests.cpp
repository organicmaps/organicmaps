#include "testing/testing.hpp"

#include "generator/region_meta.hpp"

#include "coding/reader.hpp"
#include "coding/writer.hpp"

#include "timezone/timezone.hpp"

#include <vector>

using namespace feature;
using SpeedLimitSignType = RegionData::SpeedLimitSignType;

namespace
{
RegionData RoundTripRegionData(RegionData const & original)
{
  std::vector<char> buffer;
  MemWriter writer(buffer);
  original.Serialize(writer);

  RegionData restored;
  MemReader reader(buffer.data(), buffer.size());
  ReaderSource source(reader);
  restored.Deserialize(source);
  return restored;
}

RegionData RoundTripRegionData(char const * region)
{
  RegionData original;
  ReadRegionData(region, original);
  return RoundTripRegionData(original);
}
}  // namespace

UNIT_TEST(RegionData_Languages)
{
  LangsBufferT langs;
  RoundTripRegionData("Canada_Ontario_Toronto").GetLanguages(langs);
  TEST(!langs.empty(), ());
  TEST_EQUAL(langs.front(), StringUtf8Multilang::GetLangIndex("en"), ());

  auto const quebec = RoundTripRegionData("Canada_Quebec_Quebec");
  TEST(quebec.IsSingleLanguage(StringUtf8Multilang::GetLangIndex("fr")), ());
}

UNIT_TEST(RegionData_SpeedLimitSignType)
{
  for (auto const region :
       {"Belize", "Canada_Quebec_Quebec", "US_Guam", "US_Puerto Rico", "US_Florida_Gainesville",
        "United States Virgin Islands", "Liberia", "Federated States of Micronesia", "Marshall Islands", "Palau"})
  {
    auto const data = RoundTripRegionData(region);
    TEST_EQUAL(data.Get(RegionData::RD_SPEED_LIMIT_SIGN_TYPE).size(), 1, (region));
    TEST(data.GetSpeedLimitSignType() == SpeedLimitSignType::MUTCD, (region));
  }

  for (auto const region : {"Germany_Berlin", "UK_Wales", "The Bahamas"})
  {
    auto const data = RoundTripRegionData(region);
    TEST(data.Get(RegionData::RD_SPEED_LIMIT_SIGN_TYPE).empty(), (region));
    TEST(data.GetSpeedLimitSignType() == SpeedLimitSignType::Vienna, (region));
  }

  // An explicit Vienna override is different from an absent value.
  RegionData parent;
  ReadRegionData("Canada", parent);
  RegionData child;
  child.SetSpeedLimitSignType(SpeedLimitSignType::Vienna);
  child.MergeFrom(parent);
  auto const restored = RoundTripRegionData(child);
  TEST_EQUAL(restored.Get(RegionData::RD_SPEED_LIMIT_SIGN_TYPE).size(), 1, ());
  TEST(restored.GetSpeedLimitSignType() == SpeedLimitSignType::Vienna, ());
}

UNIT_TEST(RegionData_TimeZone)
{
  auto const checkTimeZone = [](char const * region, char const * zone)
  {
    auto const restored = RoundTripRegionData(region);
    TEST(restored.GetTimeZone() == om::tz::TimeZoneDb::Instance().GetTZ(zone), (region, zone));
    return restored;
  };

  checkTimeZone("Australia_Sydney", "Australia/Sydney");
  checkTimeZone("Canada_Ontario_Toronto", "America/Toronto");

  for (auto uk : {"UK_England_Greater London", "UK_Wales"})
  {
    auto const data = checkTimeZone(uk, "Europe/London");
    TEST_EQUAL(data.Get(RegionData::RD_DRIVING), "l", (uk));
  }
}
