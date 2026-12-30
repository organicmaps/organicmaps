#include "base/timegm.hpp"

#include "base/assert.hpp"

#include <chrono>

namespace base
{

int DaysOfMonth(int year, int month)
{
  ASSERT_GREATER_OR_EQUAL(month, 1, ());
  ASSERT_LESS_OR_EQUAL(month, 12, ());

  auto const end = std::chrono::year{year} / month / std::chrono::last;
  return static_cast<unsigned>(end.day());
}

int64_t TimeGM(std::tm const & tm)
{
  using namespace std::chrono;
  sys_days const date{year{tm.tm_year + 1900} / (tm.tm_mon + 1) / tm.tm_mday};
  sys_seconds const time = date + hours{tm.tm_hour} + minutes{tm.tm_min} + seconds{tm.tm_sec};
  return time.time_since_epoch().count();
}

int64_t TimeGM(int year, int month, int day, int hour, int min, int sec)
{
  ASSERT_GREATER_OR_EQUAL(month, 1, ());
  ASSERT_LESS_OR_EQUAL(month, 12, ());
  ASSERT_GREATER_OR_EQUAL(day, 1, ());
  ASSERT_LESS_OR_EQUAL(day, DaysOfMonth(year, month), ());

  tm t = {};
  t.tm_year = year - 1900;
  t.tm_mon = month - 1;
  t.tm_mday = day;
  t.tm_hour = hour;
  t.tm_min = min;
  t.tm_sec = sec;
  return TimeGM(t);
}
}  // namespace base
