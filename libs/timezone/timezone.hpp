#pragma once

#include <climits>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace om::tz
{
enum class TimeZoneFormatVersion : uint8_t
{
  V1 = 0
};

struct Transition
{
  static constexpr size_t kDayDeltaBitSize = 9;
  static constexpr size_t kMinuteOfDayBitSize = 11;
  static constexpr size_t kTotalSizeInBits = kDayDeltaBitSize + kMinuteOfDayBitSize;

  uint16_t day_delta{};
  uint16_t minute_of_day{};

  constexpr auto operator<=>(Transition const & rhs) const = default;
};

struct TimeZone
{
  static constexpr uint16_t kGenerationYearStart = 2026;

  static constexpr size_t kFormatVersionBitSize = 3;
  static constexpr size_t kGenerationYearBitSize = 6;
  static constexpr size_t kBaseOffsetBitSize = 7;
  static constexpr size_t kDstDeltaBitSize = 8;
  static constexpr size_t kTransitionsLengthBitSize = 4;
  static constexpr size_t kTotalSizeInBits = kFormatVersionBitSize + kGenerationYearBitSize + kBaseOffsetBitSize +
                                             kDstDeltaBitSize + kTransitionsLengthBitSize;
  static constexpr size_t kTotalSizeInBytes = (kTotalSizeInBits + CHAR_BIT - 1) / CHAR_BIT;

  TimeZoneFormatVersion format_version = TimeZoneFormatVersion::V1;
  uint16_t generation_year_offset{};
  uint8_t base_offset{};
  uint8_t dst_delta{};
  std::vector<Transition> transitions{};

  int32_t GetBaseOffset() const { return (static_cast<int32_t>(base_offset) - 64) * 15; }

  constexpr auto operator<=>(TimeZone const & rhs) const = default;
};

/// @warning Only for generator and testing.
class TimeZoneDb
{
public:
  static TimeZoneDb const & Instance();

  TimeZone const & GetTZ(std::string const & tzName) const;

  std::unordered_map<std::string, TimeZone> const & GetTimeZones() const { return m_impl.timezones; }

private:
  TimeZoneDb();

  struct Impl
  {
    std::string tzdb_version;
    uint8_t tzdb_format_version;
    uint16_t tzdb_generation_year_offset;
    std::unordered_map<std::string, TimeZone> timezones;
  } m_impl;
};

struct OffsetInfo
{
  int64_t seconds;                        // Add to UTC to obtain local wall-clock seconds.
  std::optional<int64_t> nextTransition;  // First UTC offset change strictly after the input time.
};

OffsetInfo GetOffsetInfo(int64_t utc, TimeZone const & timeZone);
}  // namespace om::tz
