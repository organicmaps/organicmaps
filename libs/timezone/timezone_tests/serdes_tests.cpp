#include <gtest/gtest.h>

#include "timezone/serdes.hpp"

#include "coding/bit_streams.hpp"
#include "coding/writer.hpp"

using namespace om::tz;

namespace
{
void CheckRoundTrip(TimeZone const & tz, size_t expectedSize)
{
  auto const serialized = Serialize(tz);
  ASSERT_TRUE(serialized.has_value());
  EXPECT_EQ(serialized->size(), expectedSize);

  auto const restored = Deserialize(*serialized);
  ASSERT_TRUE(restored.has_value());
  EXPECT_EQ(*restored, tz);
}
}  // namespace

TEST(TimeZoneSerDes, TransitionCountLimit)
{
  TimeZone tz{.base_offset = 68, .dst_delta = 60};
  tz.transitions.resize(14, {180, 60});
  CheckRoundTrip(tz, 39);  // 28 header bits + 14 × 20 transition bits, rounded up.

  for (size_t const count : {16, 256})
  {
    tz.transitions.resize(count, {180, 60});
    auto const result = Serialize(tz);
    ASSERT_FALSE(result.has_value()) << count;
    EXPECT_EQ(result.error(), SerializationError::IncorrectTransitionsLengthFormat);
  }
}

TEST(TimeZoneSerDes, SerializeRejectsOddTransitions)
{
  TimeZone const tz{.base_offset = 68, .dst_delta = 60, .transitions = {{87, 60}}};
  auto const result = Serialize(tz);
  ASSERT_FALSE(result.has_value());
  EXPECT_EQ(result.error(), SerializationError::IncorrectTransitionsAmount);
}

TEST(TimeZoneSerDes, DeserializeRejectsOddTransitions)
{
  std::string buf;
  {
    MemWriter w(buf);
    BitWriter bw(w);
    bw.WriteAtMost32Bits(0, TimeZone::kTotalSizeInBits - TimeZone::kTransitionsLengthBitSize);
    bw.Write(1, TimeZone::kTransitionsLengthBitSize);
    bw.WriteAtMost32Bits(0, Transition::kTotalSizeInBits);
  }

  auto const result = Deserialize(buf);
  ASSERT_FALSE(result.has_value());
  EXPECT_EQ(result.error(), SerializationError::IncorrectTransitionsAmount);
}

TEST(TimeZoneSerDes, SerDesRealData)
{
  for (auto const & [tzName, tz] : TimeZoneDb::Instance().GetTimeZones())
  {
    SCOPED_TRACE(tzName);
    size_t const bits = TimeZone::kTotalSizeInBits + tz.transitions.size() * Transition::kTotalSizeInBits;
    CheckRoundTrip(tz, (bits + CHAR_BIT - 1) / CHAR_BIT);
  }
}
