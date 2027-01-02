#include "testing/testing.hpp"

#include "map/speed_limit_signs.hpp"
#include "platform/measurement_utils.hpp"
#include "platform/platform_tests_support/helpers.hpp"
#include "routing/route.hpp"
#include "routing_common/maxspeed_conversion.hpp"

#include <ctime>
#include <vector>

namespace speed_limit_signs_tests
{
namespace
{
using measurement_utils::Units;
using platform::tests_support::GetUnixtimeByWeekday;
using platform::tests_support::Month;
using platform::tests_support::Weekday;
using routing::kInvalidSpeed;
using routing::kNoneMaxSpeed;
using routing::Maxspeed;
using routing::MaxspeedType;
using speed_limit_signs::CollectSpeedLimitChanges;
using speed_limit_signs::SpeedLimitChange;

routing::RouteSegment MakeSegment(uint32_t index, double x, double y, Maxspeed const & maxspeed, bool forward = true)
{
  routing::RouteSegment seg(routing::Segment(0, 0, index, forward), routing::turns::TurnItem(),
                            geometry::PointWithAltitude({x, y}, 0), routing::RouteSegment::RoadNameInfo());
  seg.SetSpeedLimit(maxspeed);
  return seg;
}

Maxspeed MakeNumericMaxspeed(Units units, MaxspeedType speed)
{
  return Maxspeed(units, speed, speed);
}

Maxspeed MakeDirectionalMaxspeed(Units units, MaxspeedType fwd, MaxspeedType bwd)
{
  return Maxspeed(units, fwd, bwd);
}
}  // namespace

UNIT_TEST(SpeedLimitSigns_SameSpeed)
{
  std::vector<routing::RouteSegment> segments;
  segments.push_back(MakeSegment(0, 0.0, 0.0, MakeNumericMaxspeed(Units::Metric, 50)));
  segments.push_back(MakeSegment(1, 1.0, 0.0, MakeNumericMaxspeed(Units::Metric, 50)));
  segments.push_back(MakeSegment(2, 2.0, 0.0, MakeNumericMaxspeed(Units::Metric, 50)));

  auto const changes = CollectSpeedLimitChanges(segments, 1000, Units::Metric);
  TEST(changes.empty(), ());
}

UNIT_TEST(SpeedLimitSigns_SingleChange)
{
  std::vector<routing::RouteSegment> segments;
  segments.push_back(MakeSegment(0, 0.0, 0.0, MakeNumericMaxspeed(Units::Metric, 50)));
  segments.push_back(MakeSegment(1, 1.0, 0.0, MakeNumericMaxspeed(Units::Metric, 70)));

  auto const changes = CollectSpeedLimitChanges(segments, 1000, Units::Metric);
  TEST_EQUAL(changes.size(), 1, ());
  TEST_EQUAL(changes[0].m_title, "70", ());
  TEST_EQUAL(changes[0].m_point, segments[0].GetJunction().GetPoint(), ());
}

UNIT_TEST(SpeedLimitSigns_MultipleChanges)
{
  std::vector<routing::RouteSegment> segments;
  segments.push_back(MakeSegment(0, 0.0, 0.0, MakeNumericMaxspeed(Units::Metric, 50)));
  segments.push_back(MakeSegment(1, 1.0, 0.0, MakeNumericMaxspeed(Units::Metric, 70)));
  segments.push_back(MakeSegment(2, 2.0, 0.0, MakeNumericMaxspeed(Units::Metric, 30)));

  auto const changes = CollectSpeedLimitChanges(segments, 1000, Units::Metric);
  TEST_EQUAL(changes.size(), 2, ());
  TEST_EQUAL(changes[0].m_title, "70", ());
  TEST_EQUAL(changes[0].m_point, segments[0].GetJunction().GetPoint(), ());
  TEST_EQUAL(changes[1].m_title, "30", ());
  TEST_EQUAL(changes[1].m_point, segments[1].GetJunction().GetPoint(), ());
}

UNIT_TEST(SpeedLimitSigns_Unlimited)
{
  std::vector<routing::RouteSegment> segments;
  segments.push_back(MakeSegment(0, 0.0, 0.0, MakeNumericMaxspeed(Units::Metric, 120)));
  segments.push_back(MakeSegment(1, 1.0, 0.0, Maxspeed(Units::Metric, kNoneMaxSpeed, kNoneMaxSpeed)));
  segments.push_back(MakeSegment(2, 2.0, 0.0, MakeNumericMaxspeed(Units::Metric, 120)));

  auto const changes = CollectSpeedLimitChanges(segments, 1000, Units::Metric);
  TEST_EQUAL(changes.size(), 2, ());
  TEST_EQUAL(changes[0].m_title, "—", ());
  TEST_EQUAL(changes[0].m_point, segments[0].GetJunction().GetPoint(), ());
  TEST_EQUAL(changes[1].m_title, "120", ());
  TEST_EQUAL(changes[1].m_point, segments[1].GetJunction().GetPoint(), ());
}

UNIT_TEST(SpeedLimitSigns_UnknownSpeed)
{
  std::vector<routing::RouteSegment> segments;
  segments.push_back(MakeSegment(0, 0.0, 0.0, MakeNumericMaxspeed(Units::Metric, 50)));
  segments.push_back(MakeSegment(1, 1.0, 0.0, MakeNumericMaxspeed(Units::Metric, kInvalidSpeed)));
  segments.push_back(MakeSegment(2, 2.0, 0.0, MakeNumericMaxspeed(Units::Metric, 50)));

  auto const changes = CollectSpeedLimitChanges(segments, 1000, Units::Metric);
  TEST(changes.empty(), ());
}

UNIT_TEST(SpeedLimitSigns_UnknownToKnown)
{
  std::vector<routing::RouteSegment> segments;
  segments.push_back(MakeSegment(0, 0.0, 0.0, MakeNumericMaxspeed(Units::Metric, 50)));
  segments.push_back(MakeSegment(1, 1.0, 0.0, MakeNumericMaxspeed(Units::Metric, kInvalidSpeed)));
  segments.push_back(MakeSegment(2, 2.0, 0.0, MakeNumericMaxspeed(Units::Metric, 70)));

  auto const changes = CollectSpeedLimitChanges(segments, 1000, Units::Metric);
  TEST_EQUAL(changes.size(), 1, ());
  TEST_EQUAL(changes[0].m_title, "70", ());
  TEST_EQUAL(changes[0].m_point, segments[1].GetJunction().GetPoint(), ());
}

UNIT_TEST(SpeedLimitSigns_StartsUnknown)
{
  std::vector<routing::RouteSegment> segments;
  segments.push_back(MakeSegment(0, 0.0, 0.0, MakeNumericMaxspeed(Units::Metric, kInvalidSpeed)));
  segments.push_back(MakeSegment(1, 1.0, 0.0, MakeNumericMaxspeed(Units::Metric, 50)));

  auto const changes = CollectSpeedLimitChanges(segments, 1000, Units::Metric);
  TEST(changes.empty(), ());
}

UNIT_TEST(SpeedLimitSigns_ImperialUnits)
{
  std::vector<routing::RouteSegment> segments;
  segments.push_back(MakeSegment(0, 0.0, 0.0, MakeNumericMaxspeed(Units::Imperial, 30)));
  segments.push_back(MakeSegment(1, 1.0, 0.0, MakeNumericMaxspeed(Units::Imperial, 40)));

  auto const changesImperial = CollectSpeedLimitChanges(segments, 1000, Units::Imperial);
  TEST_EQUAL(changesImperial.size(), 1, ());
  TEST_EQUAL(changesImperial[0].m_title, "40", ());
  TEST_EQUAL(changesImperial[0].m_point, segments[0].GetJunction().GetPoint(), ());

  auto const changesMetric = CollectSpeedLimitChanges(segments, 1000, Units::Metric);
  TEST_EQUAL(changesMetric.size(), 1, ());
  TEST_EQUAL(changesMetric[0].m_title, "64", ());
  TEST_EQUAL(changesMetric[0].m_point, segments[0].GetJunction().GetPoint(), ());
}

UNIT_TEST(SpeedLimitSigns_Directional)
{
  std::vector<routing::RouteSegment> segmentsFwd;
  segmentsFwd.push_back(MakeSegment(0, 0.0, 0.0, MakeNumericMaxspeed(Units::Metric, 50), true));
  segmentsFwd.push_back(MakeSegment(1, 1.0, 0.0, MakeDirectionalMaxspeed(Units::Metric, 70, 80), true));

  auto const changesFwd = CollectSpeedLimitChanges(segmentsFwd, 1000, Units::Metric);
  TEST_EQUAL(changesFwd.size(), 1, ());
  TEST_EQUAL(changesFwd[0].m_title, "70", ());
  TEST_EQUAL(changesFwd[0].m_point, segmentsFwd[0].GetJunction().GetPoint(), ());

  std::vector<routing::RouteSegment> segmentsBwd;
  segmentsBwd.push_back(MakeSegment(0, 0.0, 0.0, MakeNumericMaxspeed(Units::Metric, 50), false));
  segmentsBwd.push_back(MakeSegment(1, 1.0, 0.0, MakeDirectionalMaxspeed(Units::Metric, 70, 80), false));

  auto const changesBwd = CollectSpeedLimitChanges(segmentsBwd, 1000, Units::Metric);
  TEST_EQUAL(changesBwd.size(), 1, ());
  TEST_EQUAL(changesBwd[0].m_title, "80", ());
  TEST_EQUAL(changesBwd[0].m_point, segmentsBwd[0].GetJunction().GetPoint(), ());
}

UNIT_TEST(SpeedLimitSigns_ConditionalTime)
{
  Maxspeed maxspeed(Units::Metric, 50, 50);
  osmoh::OpeningHours oh("Mo-Su 08:00-18:00");
  maxspeed.SetConditional(30, oh);

  std::vector<routing::RouteSegment> segments;
  segments.push_back(MakeSegment(0, 0.0, 0.0, MakeNumericMaxspeed(Units::Metric, 50)));
  segments.push_back(MakeSegment(1, 1.0, 0.0, maxspeed));

  time_t const timeInside = GetUnixtimeByWeekday(2026, Month::Apr, Weekday::Monday, 12, 0);
  auto const changesInside = CollectSpeedLimitChanges(segments, timeInside, Units::Metric);
  TEST_EQUAL(changesInside.size(), 1, ());
  TEST_EQUAL(changesInside[0].m_title, "30", ());
  TEST_EQUAL(changesInside[0].m_point, segments[0].GetJunction().GetPoint(), ());

  time_t const timeOutside = GetUnixtimeByWeekday(2026, Month::Apr, Weekday::Monday, 20, 0);
  auto const changesOutside = CollectSpeedLimitChanges(segments, timeOutside, Units::Metric);
  TEST(changesOutside.empty(), ());
}

UNIT_TEST(SpeedLimitSigns_EdgeCases)
{
  std::vector<routing::RouteSegment> emptySegments;
  TEST(CollectSpeedLimitChanges(emptySegments, 1000, Units::Metric).empty(), ());

  std::vector<routing::RouteSegment> singleSegment;
  singleSegment.push_back(MakeSegment(0, 0.0, 0.0, MakeNumericMaxspeed(Units::Metric, 50)));
  TEST(CollectSpeedLimitChanges(singleSegment, 1000, Units::Metric).empty(), ());
}
}  // namespace speed_limit_signs_tests
