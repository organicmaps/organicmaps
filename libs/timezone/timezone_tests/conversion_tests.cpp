#include <gtest/gtest.h>

#include "timezone/timezone.hpp"

#include "base/timegm.hpp"

using namespace om::tz;

TEST(TimeZoneOffset, FixedOffsetAcrossMidnight)
{
  TimeZone const zone{.base_offset = 54};  // UTC−02:30
  auto const utc = base::TimeGM(2027, 1, 1, 1, 15, 30);
  auto const offset = GetOffsetInfo(utc, zone);
  EXPECT_EQ(utc + offset.seconds, base::TimeGM(2026, 12, 31, 22, 45, 30));
  EXPECT_FALSE(offset.nextTransition);
}

TEST(TimeZoneOffset, OffsetAtTransition)
{
  // Berlin's 2038 transitions exceed the range of 32-bit time_t.
  TimeZone const zone{
      .generation_year_offset = 12, .base_offset = 68, .dst_delta = 60, .transitions = {{86, 60}, {217, 60}}};
  auto const spring = base::TimeGM(2038, 3, 28, 1, 0, 0);
  auto const autumn = base::TimeGM(2038, 10, 31, 1, 0, 0);
  auto const beforeSpring = GetOffsetInfo(spring - 1, zone);
  EXPECT_EQ(beforeSpring.seconds, 3600);
  EXPECT_EQ(beforeSpring.nextTransition, spring);

  auto const summer = GetOffsetInfo(spring, zone);
  EXPECT_EQ(summer.seconds, 7200);
  EXPECT_EQ(summer.nextTransition, autumn);
  EXPECT_EQ(GetOffsetInfo(autumn - 1, zone).seconds, 7200);

  auto const winter = GetOffsetInfo(autumn, zone);
  EXPECT_EQ(winter.seconds, 3600);
  EXPECT_FALSE(winter.nextTransition);
}
