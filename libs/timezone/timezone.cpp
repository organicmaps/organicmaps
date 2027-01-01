#include "timezone.hpp"

#include "platform/platform.hpp"

#include "base/assert.hpp"

#include "defines.hpp"

#include <glaze/json.hpp>

#include <chrono>
#include <ranges>

// The format and generation year are shared by all zones in the JSON file.
template <>
struct glz::meta<om::tz::TimeZone>
{
  using T = om::tz::TimeZone;
  static constexpr auto value = glz::object(&T::base_offset, &T::dst_delta, &T::transitions);
};

namespace om::tz
{
OffsetInfo GetOffsetInfo(int64_t const utc, TimeZone const & tz)
{
  using namespace std::chrono;
  auto const base = tz.GetBaseOffset() * 60;
  auto offset = base;
  sys_days date{year{TimeZone::kGenerationYearStart + tz.generation_year_offset} / January / 1};
  for (auto const & [dayDelta, minuteOfDay] : tz.transitions)
  {
    date += days{dayDelta};
    sys_seconds const transition = date + minutes{minuteOfDay};
    auto const timestamp = transition.time_since_epoch().count();
    if (timestamp > utc)
      return {offset, timestamp};
    offset = offset == base ? base + tz.dst_delta * 60 : base;
  }
  return {offset, std::nullopt};
}

TimeZoneDb::TimeZoneDb()
{
  std::string buffer;
  GetPlatform().GetReader(TIMEZONE_INFO_FILE)->ReadAsString(buffer);
  auto const error = glz::read<glz::opts{.error_on_missing_keys = true}>(m_impl, buffer);
  CHECK(!error, (TIMEZONE_INFO_FILE, glz::format_error(error, buffer)));

  for (auto & tz : m_impl.timezones | std::views::values)
  {
    tz.format_version = static_cast<TimeZoneFormatVersion>(m_impl.tzdb_format_version);
    tz.generation_year_offset = m_impl.tzdb_generation_year_offset;
  }
}

TimeZoneDb const & TimeZoneDb::Instance()
{
  static TimeZoneDb inst;
  return inst;
}

TimeZone const & TimeZoneDb::GetTZ(std::string const & tzName) const
{
  auto it = m_impl.timezones.find(tzName);
  CHECK(it != m_impl.timezones.end(), (tzName));
  return it->second;
}

}  // namespace om::tz
