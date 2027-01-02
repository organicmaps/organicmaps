#include "base/gmtime.hpp"

#include "std/target_os.hpp"

namespace base
{
std::tm GmTime(time_t time)
{
  std::tm result{};
#ifndef OMIM_OS_WINDOWS
  gmtime_r(&time, &result);
#else
  gmtime_s(&result, &time);
#endif
  return result;
}

std::tm LocalTime(time_t time)
{
  std::tm result{};
#ifndef OMIM_OS_WINDOWS
  // localtime_r doesn't have to notice a change of the time zone, unlike localtime.
  tzset();
  localtime_r(&time, &result);
#else
  localtime_s(&result, &time);
#endif
  return result;
}
}  // namespace base
