#include "testing/testing.hpp"

#include "base/gmtime.hpp"
#include "base/scope_guard.hpp"
#include "base/timer.hpp"

#include "std/target_os.hpp"

#include <cstdlib>
#include <ctime>
#include <limits>
#include <string>

UNIT_TEST(Timer_Seconds)
{
  base::Timer timer;

  double t1 = timer.ElapsedSeconds();
  double s = 0.0;
  for (int i = 0; i < 10000000; ++i)
    s += i * 0.01;
  double t2 = timer.ElapsedSeconds();

  TEST_NOT_EQUAL(s, 0.0, ("Fictive, to prevent loop optimization"));
  TEST_NOT_EQUAL(t1, t2, ("Timer values should not be equal"));
}

#ifndef OMIM_OS_WINDOWS
UNIT_TEST(Timer_LocalTime_ZoneChange)
{
  // The time zone of a phone changes while the app runs.
  char const * tz = getenv("TZ");
  std::string const oldTz = tz ? tz : "";
  SCOPE_GUARD(restoreZone, [&]()
  {
    if (tz)
      setenv("TZ", oldTz.c_str(), 1 /* overwrite */);
    else
      unsetenv("TZ");
    tzset();
  });

  // 2017-07-14 02:40:00 UTC. The sign of a POSIX zone is reversed: UTC-3 is 3 hours ahead of UTC.
  time_t const time = 1500000000;
  setenv("TZ", "UTC", 1 /* overwrite */);
  TEST_EQUAL(base::LocalTime(time).tm_hour, 2, ());
  setenv("TZ", "UTC-3", 1 /* overwrite */);
  TEST_EQUAL(base::LocalTime(time).tm_hour, 5, ());
}
#endif

UNIT_TEST(Timer_TimestampConversion)
{
  using namespace base;

  TEST_EQUAL(TimestampToString(0), "1970-01-01T00:00:00Z", ());
  TEST_EQUAL(TimestampToString(1354482514), "2012-12-02T21:08:34Z", ());
  // Before 1970.
  TEST_EQUAL(TimestampToString(-60), "1969-12-31T23:59:00Z", ());
  TEST_EQUAL(StringToTimestamp(TimestampToString(-60)), -60, ());
  TEST_EQUAL(TimestampToString(-86401), "1969-12-30T23:59:59Z", ());
  TEST_EQUAL(TimestampToString(INVALID_TIME_STAMP), "INVALID_TIME_STAMP", ());
  if (sizeof(time_t) > 4)
  {
    // Only the years of 4 digits.
    auto const begin = static_cast<time_t>(-62135596800LL);
    auto const end = static_cast<time_t>(253402300800LL);
    TEST_EQUAL(TimestampToString(begin), "0001-01-01T00:00:00Z", ());
    TEST_EQUAL(TimestampToString(begin - 1), "INVALID_TIME_STAMP", ());
    TEST_EQUAL(TimestampToString(end - 1), "9999-12-31T23:59:59Z", ());
    TEST_EQUAL(TimestampToString(end), "INVALID_TIME_STAMP", ());
    TEST_EQUAL(TimestampToString(std::numeric_limits<time_t>::max()), "INVALID_TIME_STAMP", ());
    TEST_EQUAL(TimestampToString(std::numeric_limits<time_t>::min()), "INVALID_TIME_STAMP", ());
  }

  TEST_EQUAL(StringToTimestamp("1970-01-01T00:00:00Z"), 0, ());
  TEST_EQUAL(StringToTimestamp("1970-01-01T00:00:00.1Z"), 0, ());
  TEST_EQUAL(StringToTimestamp("1970-01-01T00:00:00.12Z"), 0, ());
  TEST_EQUAL(StringToTimestamp("1970-01-01T00:00:00.123Z"), 0, ());
  TEST_EQUAL(StringToTimestamp("1970-01-01T00:00:00.000009Z"), 0, ());
  TEST_EQUAL(StringToTimestamp("2012-12-02T21:08:34"), 1354482514, ());
  TEST_EQUAL(StringToTimestamp("2012-12-02T21:08:34Z"), 1354482514, ());
  TEST_EQUAL(StringToTimestamp("2012-12-03T00:38:34+03:30"), 1354482514, ());
  TEST_EQUAL(StringToTimestamp("2012-12-02T11:08:34-10:00"), 1354482514, ());
  TEST_EQUAL(StringToTimestamp("2014-09-30T23:59:59+23:59"), 1412035259, ());
  // ISO 8601 basic format timezone offset (no colon).
  TEST_EQUAL(StringToTimestamp("2012-12-03T00:38:34+0330"), 1354482514, ());
  TEST_EQUAL(StringToTimestamp("2012-12-02T11:08:34-1000"), 1354482514, ());
  TEST_EQUAL(StringToTimestamp("2017-01-01T10:00:00-0700"), StringToTimestamp("2017-01-01T10:00:00-07:00"), ());

  TEST_EQUAL(INVALID_TIME_STAMP, StringToTimestamp("asd23423adsfbhj657"), ());

  TEST_EQUAL(INVALID_TIME_STAMP, StringToTimestamp("2012-aa-02T21:08:34Z"), ());
  TEST_EQUAL(INVALID_TIME_STAMP, StringToTimestamp("2012-12-0ZT21:08:34Z"), ());
  TEST_EQUAL(INVALID_TIME_STAMP, StringToTimestamp("2012:12:02T21-08-34Z"), ());

  TEST_EQUAL(INVALID_TIME_STAMP, StringToTimestamp("2012-"), ());
  TEST_EQUAL(INVALID_TIME_STAMP, StringToTimestamp("2012-12-02"), ());
  TEST_EQUAL(INVALID_TIME_STAMP, StringToTimestamp("1970-01-01T"), ());
  TEST_EQUAL(INVALID_TIME_STAMP, StringToTimestamp("1970-01-01T21:"), ());

  TEST_EQUAL(INVALID_TIME_STAMP, StringToTimestamp("2000-00-02T11:08:34-10:00"), ());
  TEST_EQUAL(INVALID_TIME_STAMP, StringToTimestamp("2000-13-02T11:08:34-10:00"), ());
  TEST_EQUAL(INVALID_TIME_STAMP, StringToTimestamp("2000-01-00T11:08:34-10:00"), ());
  TEST_EQUAL(INVALID_TIME_STAMP, StringToTimestamp("2000-01-32T11:08:34-10:00"), ());
  TEST_EQUAL(INVALID_TIME_STAMP, StringToTimestamp("2100-01--1T11:08:34-10:00"), ());
  TEST_EQUAL(INVALID_TIME_STAMP, StringToTimestamp("2100--1-02T11:08:34-10:00"), ());
  TEST_EQUAL(INVALID_TIME_STAMP, StringToTimestamp("2012-12-02T11:08:34-25:88"), ());
  TEST_EQUAL(INVALID_TIME_STAMP, StringToTimestamp("2012-12-02T11:08:34-2588"), ());
}

UNIT_TEST(Timer_GenerateYYMMDD)
{
  TEST_EQUAL(base::GenerateYYMMDD(116, 0, 26), 160126, ());
}

UNIT_TEST(Timer_TimeTConversion)
{
  auto const now = ::time(nullptr);
  TEST_EQUAL(base::SecondsSinceEpochToTimeT(base::TimeTToSecondsSinceEpoch(now)), now, ());
}
