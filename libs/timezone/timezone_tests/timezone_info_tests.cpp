#include <gtest/gtest.h>

#include "base/timegm.hpp"

#include "timezone/timezone.hpp"

using namespace om::tz;

TEST(TimeZoneImport, ShouldApplyDstInBothHemispheres)
{
  auto const offsetSeconds = [](char const * tzName, int const month)
  {
    auto const & tz = TimeZoneDb::Instance().GetTZ(tzName);
    int const year = TimeZone::kGenerationYearStart + tz.generation_year_offset;
    time_t const utc = base::TimeGM(year, month, 15, 12, 0, 0);
    return Convert(utc, tz) - utc;
  };

  EXPECT_EQ(offsetSeconds("Europe/Berlin", 1), 1 * 3600);
  EXPECT_EQ(offsetSeconds("Europe/Berlin", 7), 2 * 3600);
  EXPECT_EQ(offsetSeconds("Australia/Sydney", 1), 11 * 3600);
  EXPECT_EQ(offsetSeconds("Australia/Sydney", 7), 10 * 3600);
}
