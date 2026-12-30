#include "serdes.hpp"

#include "base/stl_helpers.hpp"
#include "coding/bit_streams.hpp"
#include "coding/reader.hpp"
#include "coding/writer.hpp"

namespace om::tz
{
namespace
{
constexpr bool FitsInBits(size_t value, size_t bits)
{
  return value < (size_t{1} << bits);
}
}  // namespace

std::expected<std::string, SerializationError> Serialize(TimeZone const & timeZone)
{
  std::string buf;
  {
    MemWriter w(buf);
    BitWriter bw(w);

    if (timeZone.format_version != TimeZoneFormatVersion::V1)
      return std::unexpected{SerializationError::UnsupportedTimeZoneFormat};
    bw.Write(base::E2I(timeZone.format_version), TimeZone::kFormatVersionBitSize);

    if (!FitsInBits(timeZone.generation_year_offset, TimeZone::kGenerationYearBitSize))
      return std::unexpected{SerializationError::IncorrectGenerationYearOffsetFormat};
    bw.Write(timeZone.generation_year_offset, TimeZone::kGenerationYearBitSize);

    if (!FitsInBits(timeZone.base_offset, TimeZone::kBaseOffsetBitSize))
      return std::unexpected{SerializationError::IncorrectBaseOffsetFormat};
    bw.Write(timeZone.base_offset, TimeZone::kBaseOffsetBitSize);

    bw.Write(timeZone.dst_delta, TimeZone::kDstDeltaBitSize);

    if (!FitsInBits(timeZone.transitions.size(), TimeZone::kTransitionsLengthBitSize))
      return std::unexpected{SerializationError::IncorrectTransitionsLengthFormat};

    // Each pair restores the base offset after the higher offset ends.
    if (timeZone.transitions.size() % 2 != 0)
      return std::unexpected{SerializationError::IncorrectTransitionsAmount};

    bw.Write(timeZone.transitions.size(), TimeZone::kTransitionsLengthBitSize);

    for (auto const [dayDelta, minuteOfDay] : timeZone.transitions)
    {
      if (!FitsInBits(dayDelta, Transition::kDayDeltaBitSize))
        return std::unexpected{SerializationError::IncorrectDayDeltaFormat};
      bw.WriteAtMost32Bits(dayDelta, Transition::kDayDeltaBitSize);

      if (!FitsInBits(minuteOfDay, Transition::kMinuteOfDayBitSize))
        return std::unexpected{SerializationError::IncorrectMinuteOfDayFormat};
      bw.WriteAtMost32Bits(minuteOfDay, Transition::kMinuteOfDayBitSize);
    }
  }

  return buf;
}

std::expected<TimeZone, SerializationError> Deserialize(std::string_view const data)
{
  if (data.size() < TimeZone::kTotalSizeInBytes)
    return std::unexpected{SerializationError::IncorrectHeader};

  MemReader const buf(data);
  ReaderSource src(buf);
  BitReader br{src};
  TimeZone tz;

  tz.format_version = static_cast<TimeZoneFormatVersion>(br.Read(TimeZone::kFormatVersionBitSize));
  if (tz.format_version != TimeZoneFormatVersion::V1)
    return std::unexpected{SerializationError::UnsupportedTimeZoneFormat};

  tz.generation_year_offset = br.Read(TimeZone::kGenerationYearBitSize);
  tz.base_offset = br.Read(TimeZone::kBaseOffsetBitSize);
  tz.dst_delta = br.Read(TimeZone::kDstDeltaBitSize);
  tz.transitions.resize(br.Read(TimeZone::kTransitionsLengthBitSize));

  if (tz.transitions.size() % 2 != 0)
    return std::unexpected{SerializationError::IncorrectTransitionsAmount};

  size_t const expectedTimeZoneSizeInBytes =
      (TimeZone::kTotalSizeInBits + tz.transitions.size() * Transition::kTotalSizeInBits + CHAR_BIT - 1) / CHAR_BIT;
  if (data.size() < expectedTimeZoneSizeInBytes)
    return std::unexpected{SerializationError::IncorrectTransitionsFormat};

  for (auto & [dayDelta, minuteOfDay] : tz.transitions)
  {
    dayDelta = static_cast<uint16_t>(br.ReadAtMost32Bits(Transition::kDayDeltaBitSize));
    minuteOfDay = static_cast<uint16_t>(br.ReadAtMost32Bits(Transition::kMinuteOfDayBitSize));
  }

  return tz;
}

std::string DebugPrint(SerializationError const error)
{
  switch (error)
  {
    using enum SerializationError;
  case IncorrectHeader: return "IncorrectHeader";
  case IncorrectTransitionsFormat: return "IncorrectTransitionsFormat";
  case UnsupportedTimeZoneFormat: return "UnsupportedTimeZoneFormat";
  case IncorrectGenerationYearOffsetFormat: return "IncorrectGenerationYearOffsetFormat";
  case IncorrectBaseOffsetFormat: return "IncorrectBaseOffsetFormat";
  case IncorrectTransitionsLengthFormat: return "IncorrectTransitionsLengthFormat";
  case IncorrectTransitionsAmount: return "IncorrectTransitionsAmount";
  case IncorrectDayDeltaFormat: return "IncorrectDayDeltaFormat";
  case IncorrectMinuteOfDayFormat: return "IncorrectMinuteOfDayFormat";
  default: UNREACHABLE();
  }
}
}  // namespace om::tz
