#include "testing/testing.hpp"

#include "routing/routing_helpers.hpp"
#include "routing/routing_tests/tools.hpp"
#include "routing/speed_camera_manager.hpp"
#include "routing/speed_camera_ser_des.hpp"

#include "platform/measurement_utils.hpp"
#include "platform/platform_tests_support/scoped_dir.hpp"
#include "platform/platform_tests_support/scoped_file.hpp"
#include "platform/settings.hpp"

#include "coding/file_reader.hpp"
#include "coding/file_writer.hpp"
#include "coding/files_container.hpp"

#include "base/assert.hpp"
#include "base/file_name_utils.hpp"
#include "base/math.hpp"
#include "base/scope_guard.hpp"

#include <cstdint>
#include <string>
#include <vector>

using namespace platform::tests_support;
using namespace platform;
using namespace routing;

namespace
{
static auto const kTestDir = "ser_des_test_camera";
static auto const kTestFileForCamera = "ser_des_test_camera.bin";
static auto const kErrorMessageOneWay = "Serialize method works only with cameras with one way";

UNIT_TEST(SegmentCoord_LessOperator)
{
  {
    SegmentCoord a(10, 5);
    SegmentCoord b(11, 0);

    TEST_LESS(a, b, ());
  }

  {
    SegmentCoord a(10, 0);
    SegmentCoord b(11, 5);

    TEST_LESS(a, b, ());
  }

  {
    SegmentCoord a(5, 0);
    SegmentCoord b(11, 5);

    TEST_LESS(a, b, ());
  }

  {
    SegmentCoord a(5, 0);
    SegmentCoord b(0, 5);

    TEST_LESS(b, a, ());
  }

  {
    SegmentCoord a(5, 0);
    SegmentCoord b(5, 5);

    TEST_LESS(a, b, ());
  }

  {
    SegmentCoord a(5, 6);
    SegmentCoord b(5, 5);

    TEST_LESS(b, a, ());
  }

  {
    SegmentCoord a(4, 6);
    SegmentCoord b(5, 6);

    TEST_LESS(a, b, ());
  }
}

// Test for serialize/deserialize of speed cameras.

bool TestSerDesSpeedCamera(std::vector<SpeedCameraMetadata> const & speedCamerasMetadata)
{
  if (speedCamerasMetadata.empty())
    return true;

  CHECK_EQUAL(speedCamerasMetadata[0].m_ways.size(), 1, (kErrorMessageOneWay));
  for (size_t i = 1; i < speedCamerasMetadata.size(); ++i)
  {
    CHECK_EQUAL(speedCamerasMetadata[i].m_ways.size(), 1, (kErrorMessageOneWay));
    CHECK_LESS_OR_EQUAL(speedCamerasMetadata[i - 1].m_ways.back().m_featureId,
                        speedCamerasMetadata[i].m_ways.back().m_featureId,
                        ("Ways of cameras should be sorted by featureId for delta coding"));
  }

  ScopedDir scopedDir(kTestDir);
  auto const testFile = base::JoinPath(kTestDir, kTestFileForCamera);
  ScopedFile scopedFile(testFile, "");
  auto const & writableDir = GetPlatform().WritableDir();
  auto const & filePath = base::JoinPath(writableDir, testFile);

  {
    FileWriter writer(filePath);
    uint32_t prevFeatureId = 0;
    for (auto const & metadata : speedCamerasMetadata)
      SerializeSpeedCamera(writer, metadata, prevFeatureId);
  }

  {
    FileReader reader(filePath);
    ReaderSource<FileReader> src(reader);
    uint32_t prevFeatureId = 0;
    for (auto const & metadata : speedCamerasMetadata)
    {
      auto const & way = metadata.m_ways.back();
      auto const res = DeserializeSpeedCamera(src, prevFeatureId);
      TEST_EQUAL(res.first, SegmentCoord(way.m_featureId, way.m_segmentId), ());
      TEST(AlmostEqualAbs(res.second.m_coef, way.m_coef, 1e-5), ());
      TEST_EQUAL(res.second.m_maxSpeedKmPH, metadata.m_maxSpeedKmPH, ());
    }
  }

  return true;
}

UNIT_TEST(SpeedCamera_SerDes_1)
{
  std::vector<routing::SpeedCameraMwmPosition> ways = {{1 /* featureId */, 1 /* segmentId */, 0 /* coef */}};
  SpeedCameraMetadata metadata({10, 10} /* m_center */, 60 /* m_maxSpeedKmPH */, std::move(ways));

  TEST(TestSerDesSpeedCamera({metadata}), ());
}

UNIT_TEST(SpeedCamera_SerDes_2)
{
  std::vector<SpeedCameraMetadata> speedCamerasMetadata;
  {
    std::vector<routing::SpeedCameraMwmPosition> ways = {{1 /* featureId */, 1 /* segmentId */, 0 /* coef */}};
    SpeedCameraMetadata metadata({10, 10} /* m_center */, 60 /* m_maxSpeedKmPH */, std::move(ways));
    speedCamerasMetadata.emplace_back(metadata);
  }
  {
    std::vector<routing::SpeedCameraMwmPosition> ways = {{2 /* featureId */, 1 /* segmentId */, 0.5 /* coef */}};
    SpeedCameraMetadata metadata({15, 10} /* m_center */, 90 /* m_maxSpeedKmPH */, std::move(ways));
    speedCamerasMetadata.emplace_back(metadata);
  }

  TEST(TestSerDesSpeedCamera(speedCamerasMetadata), ());
}

UNIT_TEST(SpeedCamera_SerDes_3)
{
  std::vector<SpeedCameraMetadata> speedCamerasMetadata;
  {
    std::vector<routing::SpeedCameraMwmPosition> ways = {{1 /* featureId */, 1 /* segmentId */, 0 /* coef */}};
    SpeedCameraMetadata metadata({10, 10} /* m_center */, 60 /* m_maxSpeedKmPH */, std::move(ways));
    speedCamerasMetadata.emplace_back(metadata);
  }
  {
    std::vector<routing::SpeedCameraMwmPosition> ways = {{1 /* featureId */, 1 /* segmentId */, 0.5 /* coef */}};
    SpeedCameraMetadata metadata({10, 10} /* m_center */, 90 /* m_maxSpeedKmPH */, std::move(ways));
    speedCamerasMetadata.emplace_back(metadata);
  }
  {
    std::vector<routing::SpeedCameraMwmPosition> ways = {{10 /* featureId */, 1 /* segmentId */, 1 /* coef */}};
    SpeedCameraMetadata metadata({20, 20} /* m_center */, 40 /* m_maxSpeedKmPH */, std::move(ways));
    speedCamerasMetadata.emplace_back(metadata);
  }

  TEST(TestSerDesSpeedCamera(speedCamerasMetadata), ());
}

auto ResetCameraStateModeSetting()
{
  std::string value;
  bool const stored = settings::Get("speed_cam_mode", value);
  settings::Delete("speed_cam_mode");
  return base::make_scope_guard([stored, value]
  {
    if (stored)
      settings::Set("speed_cam_mode", value);
    else
      settings::Delete("speed_cam_mode");
  });
}

/// A fake segment of zero length, then the road segments between |points|, then a fake one again.
Route MakeCameraRoute(std::vector<m2::PointD> points, size_t cameraSegment,
                      std::vector<RouteSegment::SpeedCamera> cameras, bool forward = true)
{
  std::vector<Segment> roadSegments{Segment{}};
  for (uint32_t i = 0; i + 1 < points.size(); ++i)
    roadSegments.emplace_back(0, 0, i, forward);
  roadSegments.emplace_back();
  points.insert(points.begin(), points.front());
  points.push_back(points.back());

  std::vector<RouteSegment> segments;
  RouteSegmentsFrom(roadSegments, points, {}, {}, segments);
  FillSegmentInfo(std::vector<double>(segments.size(), 0.0), segments);
  segments[cameraSegment].SetSpeedCameraInfo(std::move(cameras));

  size_t const segmentsCount = segments.size();
  Route route;
  route.SetGeometry(points.begin(), points.end());
  route.SetRouteSegments(std::move(segments));
  route.SetSubroutes(
      std::vector<Route::SubrouteAttrs>{{geometry::PointWithAltitude(points.front(), 0),
                                         geometry::PointWithAltitude(points.back(), 0), 0, segmentsCount}});
  return route;
}

Route MakeCameraStateRoute(std::vector<RouteSegment::SpeedCamera> cameras)
{
  return MakeCameraRoute({{0, 0}, {0.001, 0}, {0.02, 0}}, 2 /* cameraSegment */, std::move(cameras));
}

Route MakeCameraSignalRoute(bool voice)
{
  // Cameras are about 492 m (beep) or 745 m (voice) ahead. At 180 km/h the beep zone is
  // [kInfluenceZoneMeters, kInfluenceZoneMeters + kBeepSignalTime * speed), i.e. [450 m, 550 m).
  return MakeCameraStateRoute({{voice ? 0.3 : 0.18, 30}});
}

UNIT_TEST(SpeedCamera_DeliversUnconsumedSignals)
{
  auto const restoreMode = ResetCameraStateModeSetting();
  for (auto const mode : {SpeedCameraManagerMode::Auto, SpeedCameraManagerMode::Always})
  {
    for (bool const voice : {false, true})
    {
      turns::sound::NotificationManager notifications;
      notifications.SetLocaleWithJsonForTesting(R"({"unknown_camera":"camera"})", "en");
      SpeedCameraManager manager(notifications);
      manager.SetMode(mode);
      auto route = MakeCameraSignalRoute(voice);
      location::GpsInfo gps;
      gps.m_speed = measurement_utils::KmphToMps(180);
      manager.OnLocationPositionChanged(route, gps);
      auto const & camera = manager.GetClosestCamForTests();
      TEST(camera.IsValid(), (mode, voice));
      TEST_EQUAL(
          SpeedCameraManager::GetIntervalByDistToCam(camera.m_distFromBeginMeters, gps.m_speed),
          voice ? SpeedCameraManager::Interval::VoiceNotificationZone : SpeedCameraManager::Interval::BeepSignalZone,
          (mode, voice));

      std::vector<std::string> texts;
      manager.GenerateNotifications(texts);
      TEST_EQUAL(texts, (voice ? std::vector<std::string>{"camera"} : std::vector<std::string>{}), (mode, voice));
      bool const beep = manager.ShouldPlayBeepSignal();
      TEST_EQUAL(beep, !voice, (mode, voice));
      texts.clear();
      manager.OnLocationPositionChanged(route, gps);
      manager.GenerateNotifications(texts);
      TEST(texts.empty(), (mode, voice));
      TEST(!manager.ShouldPlayBeepSignal(), (mode, voice));
    }
  }
}

UNIT_TEST(SpeedCamera_ExpiresUnconsumedSignals)
{
  auto const restoreMode = ResetCameraStateModeSetting();
  for (auto const mode : {SpeedCameraManagerMode::Auto, SpeedCameraManagerMode::Always})
  {
    for (bool const voice : {false, true})
    {
      turns::sound::NotificationManager notifications;
      notifications.SetLocaleWithJsonForTesting(R"({"unknown_camera":"camera"})", "en");
      SpeedCameraManager manager(notifications);
      manager.SetMode(mode);
      auto route = MakeCameraSignalRoute(voice);
      location::GpsInfo gps;
      gps.m_speed = measurement_utils::KmphToMps(180);
      manager.OnLocationPositionChanged(route, gps);
      TEST(manager.GetClosestCamForTests().IsValid(), (mode, voice));
      TEST(manager.IsSpeedLimitExceeded(), (mode, voice));

      // Defer consumption until about 2000 m along the route, beyond both cameras' rear influence zones (450 m).
      gps.m_longitude = 0.018;
      TEST(route.MoveIterator(gps), ());
      manager.OnLocationPositionChanged(route, gps);
      TEST(!manager.GetClosestCamForTests().IsValid(), (mode, voice));
      TEST(!manager.IsSpeedLimitExceeded(), (mode, voice));

      std::vector<std::string> texts;
      manager.GenerateNotifications(texts);
      TEST(texts.empty(), (mode, voice));
      TEST(!manager.ShouldPlayBeepSignal(), (mode, voice));
      manager.OnLocationPositionChanged(route, gps);
      manager.GenerateNotifications(texts);
      TEST(texts.empty(), (mode, voice));
      TEST(!manager.ShouldPlayBeepSignal(), (mode, voice));
    }
  }
}

UNIT_TEST(SpeedCamera_UpdatesSpeedLimitOnSelection)
{
  auto const restoreMode = ResetCameraStateModeSetting();
  for (auto const mode : {SpeedCameraManagerMode::Auto, SpeedCameraManagerMode::Always, SpeedCameraManagerMode::Never})
  {
    for (auto const limit : {uint8_t{50}, SpeedCameraOnRoute::kNoSpeedInfo})
    {
      for (double const speedKmH : {20.0, 90.0})
      {
        turns::sound::NotificationManager notifications;
        SpeedCameraManager manager(notifications);
        TEST(!manager.IsSpeedLimitExceeded(), (mode, limit, speedKmH));
        manager.SetMode(mode);
        auto route = MakeCameraStateRoute({{0.1, limit}});
        location::GpsInfo gps;
        gps.m_speed = measurement_utils::KmphToMps(speedKmH);
        manager.OnLocationPositionChanged(route, gps);
        TEST(manager.GetClosestCamForTests().IsValid(), ());
        bool const expected = limit == 50 && speedKmH > 50;
        TEST_EQUAL(manager.IsSpeedLimitExceeded(), expected, (mode, limit, speedKmH));
        manager.OnLocationPositionChanged(route, gps);
        TEST_EQUAL(manager.IsSpeedLimitExceeded(), expected, (mode, limit, speedKmH));
        manager.Reset();
        TEST(!manager.IsSpeedLimitExceeded(), (mode, limit, speedKmH));
      }
    }
  }
}

UNIT_TEST(SpeedCamera_UpdatesSpeedLimitAndRearmsBeepOnPromotion)
{
  auto const restoreMode = ResetCameraStateModeSetting();
  for (auto const mode : {SpeedCameraManagerMode::Auto, SpeedCameraManagerMode::Always})
  {
    turns::sound::NotificationManager notifications;
    SpeedCameraManager manager(notifications);
    manager.SetMode(mode);
    auto route = MakeCameraStateRoute({{0.1, 50}, {0.3, 30}});
    location::GpsInfo gps;
    gps.m_speed = measurement_utils::KmphToMps(90);
    manager.OnLocationPositionChanged(route, gps);
    TEST_EQUAL(manager.GetClosestCamForTests().m_maxSpeedKmH, 50, ());
    TEST(manager.ShouldPlayBeepSignal(), (mode));

    // Slow below the first camera's limit, but remain above the next camera's limit.
    gps.m_speed = measurement_utils::KmphToMps(40);
    manager.OnLocationPositionChanged(route, gps);
    TEST(!manager.IsSpeedLimitExceeded(), (mode));
    TEST(!manager.ShouldPlayBeepSignal(), (mode));

    gps.m_longitude = 0.004;
    TEST(route.MoveIterator(gps), ());
    manager.OnLocationPositionChanged(route, gps);
    TEST_EQUAL(manager.GetClosestCamForTests().m_maxSpeedKmH, 30, ());
    TEST(manager.IsSpeedLimitExceeded(), (mode));
    TEST(manager.ShouldPlayBeepSignal(), (mode));
    manager.OnLocationPositionChanged(route, gps);
    TEST(manager.IsSpeedLimitExceeded(), (mode));
    TEST(!manager.ShouldPlayBeepSignal(), (mode));
  }
}

UNIT_TEST(SpeedCamera_DistanceOnResumedScan)
{
  auto const restoreMode = ResetCameraStateModeSetting();
  turns::sound::NotificationManager notifications;
  SpeedCameraManager manager(notifications);
  // The camera is at the start of the last road segment, 2015 m from the start of the route. It is
  // farther than the look ahead distance of 2 km, so the first update stops at this segment.
  auto route = MakeCameraRoute({{0, 0}, {0.001, 0}, {0.0181, 0}, {0.033, 0}}, 3 /* cameraSegment */, {{0.0, 50}});
  double const expectedMeters = route.GetRouteSegments()[2].GetDistFromBeginningMeters();
  TEST_ALMOST_EQUAL_ABS(expectedMeters, 2015.0, 1.0, ());

  location::GpsInfo gps;
  gps.m_speed = measurement_utils::KmphToMps(90);
  manager.OnLocationPositionChanged(route, gps);
  TEST(!manager.GetClosestCamForTests().IsValid(), ());

  // 1536 m are passed: the camera is 479 m ahead, in the beep zone, and the end of its segment is 2137 m ahead.
  gps.m_longitude = 0.0138;
  TEST(route.MoveIterator(gps), ());
  manager.OnLocationPositionChanged(route, gps);
  TEST(manager.GetClosestCamForTests().IsValid(), ());
  TEST_ALMOST_EQUAL_ABS(manager.GetClosestCamForTests().m_distFromBeginMeters, expectedMeters, 1e-6, ());
  TEST(manager.ShouldPlayBeepSignal(), ());
}

UNIT_TEST(SpeedCamera_BackwardSegment)
{
  auto const restoreMode = ResetCameraStateModeSetting();
  turns::sound::NotificationManager notifications;
  SpeedCameraManager manager(notifications);
  // The route follows the road of the camera backward: 0.25 of the road from its start is 0.75 of the route
  // segment. The loader keeps the coefficients of such a segment and reverses the order of its cameras.
  auto route = MakeCameraRoute({{0, 0}, {0.001, 0}, {0.005, 0}}, 2 /* cameraSegment */, {{0.75, 30}, {0.25, 50}},
                               false /* forward */);
  auto const & segments = route.GetRouteSegments();
  double const startMeters = segments[1].GetDistFromBeginningMeters();
  double const lengthMeters = segments[2].GetDistFromBeginningMeters() - startMeters;

  location::GpsInfo gps;
  manager.OnLocationPositionChanged(route, gps);
  auto const & camera = manager.GetClosestCamForTests();
  TEST(camera.IsValid(), ());
  TEST_EQUAL(camera.m_maxSpeedKmH, 30, ());
  TEST_ALMOST_EQUAL_ABS(camera.m_distFromBeginMeters, startMeters + 0.25 * lengthMeters, 1e-6, ());
  TEST_ALMOST_EQUAL_ABS(camera.m_position, m2::PointD(0.002, 0), 1e-9, ());

  // The second camera of the segment replaces the passed one.
  gps.m_longitude = 0.003;
  TEST(route.MoveIterator(gps), ());
  manager.OnLocationPositionChanged(route, gps);
  auto const & next = manager.GetClosestCamForTests();
  TEST_EQUAL(next.m_maxSpeedKmH, 50, ());
  TEST_ALMOST_EQUAL_ABS(next.m_distFromBeginMeters, startMeters + 0.75 * lengthMeters, 1e-6, ());
  TEST_ALMOST_EQUAL_ABS(next.m_position, m2::PointD(0.004, 0), 1e-9, ());
}
}  // namespace
