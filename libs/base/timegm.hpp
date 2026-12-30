#pragma once

#include <cstdint>
#include <ctime>

namespace base
{

// Returns number of days for specified month and year.
int DaysOfMonth(int year, int month);

// UTC seconds since the Unix epoch, including dates outside 32-bit time_t.
int64_t TimeGM(std::tm const & tm);
int64_t TimeGM(int year, int month, int day, int hour, int min, int sec);
}  // namespace base
