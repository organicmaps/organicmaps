#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "base/timegm.hpp"

#include "timezone/timezone.hpp"

using namespace om::tz;

TEST(TimeZoneImport, ShouldSuccessfullyImportTimeZoneDb)
{
  TimeZoneDb const & db = TimeZoneDb::Instance();
  EXPECT_FALSE(db.IsEmpty());
}

TEST(TimeZoneImport, ShouldApplyDstInBothHemispheres)
{
  auto const offsetHours = [](char const * tzName, int month)
  {
    time_t const utc = base::TimeGM(2027, month, 15, 12, 0, 0);
    return (Convert(utc, TimeZoneDb::Instance().GetTZ(tzName)) - utc) / 3600;
  };

  EXPECT_EQ(offsetHours("Europe/Berlin", 1), 1);
  EXPECT_EQ(offsetHours("Europe/Berlin", 7), 2);
  EXPECT_EQ(offsetHours("Australia/Sydney", 1), 11);
  EXPECT_EQ(offsetHours("Australia/Sydney", 7), 10);
}
