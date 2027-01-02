#pragma once

#include <ctime>

namespace base
{
/// A cross-platform replacement of gmtime_r
std::tm GmTime(time_t time);
/// A cross-platform replacement of localtime_r
std::tm LocalTime(time_t time);
}  // namespace base
