#include "testing/testing.hpp"

#include "routing/routing_tests/tools.hpp"

#include "routing/route.hpp"
#include "routing/router.hpp"
#include "routing/routing_callbacks.hpp"
#include "routing/routing_helpers.hpp"
#include "routing/routing_session.hpp"
#include "routing/ruler_router.hpp"

#include "platform/duration.hpp"

#include "geometry/point2d.hpp"
#include "geometry/point_with_altitude.hpp"

#include "base/logging.hpp"
#include "base/scope_guard.hpp"

#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace routing_session_test
{
using namespace routing;
using namespace std;

using chrono::seconds;
using chrono::steady_clock;

vector<m2::PointD> kTestRoute = {{0., 1.}, {0., 1.}, {0., 3.}, {0., 4.}};
vector<m2::PointD> const kTestAltRoute = {{0., 1.}, {0., 1.}, {1., 3.}, {0., 4.}};
vector<Segment> const kTestSegments = {{0, 0, 0, true}, {0, 0, 1, true}, {0, 0, 2, true}};
vector<turns::TurnItem> const kTestTurnsReachOnly = {turns::TurnItem(1, turns::CarDirection::None),
                                                     turns::TurnItem(2, turns::CarDirection::None),
                                                     turns::TurnItem(3, turns::CarDirection::ReachedYourDestination)};
vector<turns::TurnItem> const kTestTurns = {turns::TurnItem(1, turns::CarDirection::None),
                                            turns::TurnItem(2, turns::CarDirection::TurnLeft),
                                            turns::TurnItem(3, turns::CarDirection::ReachedYourDestination)};
vector<double> const kTestTimes = {5.0, 10.0, 15.0};
auto const kRouteBuildingMaxDuration = seconds(30);

void FillSubroutesInfo(Route & route, vector<turns::TurnItem> const & turns = kTestTurnsReachOnly,
                       vector<double> const & times = kTestTimes);

// Simple router. It returns route given to him on creation.
class DummyRouter : public IRouter
{
private:
  Route m_route;
  size_t & m_buildCount;

public:
  DummyRouter(size_t & buildCounter, vector<turns::TurnItem> const & turns = kTestTurnsReachOnly)
    : m_buildCount(buildCounter)
  {
    m_route.SetGeometry(kTestRoute.begin(), kTestRoute.end());
    if (!turns.empty())
      FillSubroutesInfo(m_route, turns);
  }

  string GetName() const override { return "dummy"; }
  void ClearState() override {}
  void SetGuides(GuidesTracks && /* guides */) override {}

  RouterResultCode CalculateRoute(Checkpoints const & /* checkpoints */, m2::PointD const & /* startDirection */,
                                  bool /* adjust */, bool /* needAlternatives */, RouterDelegate const & /* delegate */,
                                  RoutesResult & result) override
  {
    ++m_buildCount;
    result.MakeFrom(GetName(), Route(m_route));
    return RouterResultCode::NoError;
  }

  bool FindClosestProjectionToRoad(m2::PointD const & point, m2::PointD const & direction, double radius,
                                   EdgeProj & proj) override
  {
    return false;
  }
};

// Router recording whether the session asked for alternative routes.
class AlternativesFlagRouter : public DummyRouter
{
public:
  AlternativesFlagRouter(size_t & buildCounter, vector<bool> & flags) : DummyRouter(buildCounter), m_flags(flags) {}

  RouterResultCode CalculateRoute(Checkpoints const & checkpoints, m2::PointD const & startDirection, bool adjust,
                                  bool needAlternatives, RouterDelegate const & delegate,
                                  RoutesResult & result) override
  {
    m_flags.push_back(needAlternatives);
    return DummyRouter::CalculateRoute(checkpoints, startDirection, adjust, needAlternatives, delegate, result);
  }

private:
  vector<bool> & m_flags;
};

// Router returning two route variants and counting the "user picked the other one" notifications.
class AltRoutesRouter : public IRouter
{
public:
  explicit AltRoutesRouter(size_t & swapCount, vector<double> const & times = kTestTimes,
                           vector<double> const & altTimes = kTestTimes)
    : m_swapCount(swapCount)
    , m_times(times)
    , m_altTimes(altTimes)
  {}

  string GetName() const override { return "alt routes"; }
  void ClearState() override {}
  void SetGuides(GuidesTracks && /* guides */) override {}
  void SwapAltRouteToActive() override { ++m_swapCount; }

  RouterResultCode CalculateRoute(Checkpoints const & /* checkpoints */, m2::PointD const & /* startDirection */,
                                  bool /* adjust */, bool /* needAlternatives */, RouterDelegate const & /* delegate */,
                                  RoutesResult & result) override
  {
    Route active;
    active.SetGeometry(kTestRoute.begin(), kTestRoute.end());
    FillSubroutesInfo(active, kTestTurnsReachOnly, m_times);
    result.MakeFrom(GetName(), std::move(active));

    Route alt;
    alt.SetGeometry(kTestAltRoute.begin(), kTestAltRoute.end());
    FillSubroutesInfo(alt, kTestTurnsReachOnly, m_altTimes);
    result.m_routes.emplace_back(std::move(static_cast<RouteBase &>(alt)));
    return RouterResultCode::NoError;
  }

  bool FindClosestProjectionToRoad(m2::PointD const & point, m2::PointD const & direction, double radius,
                                   EdgeProj & proj) override
  {
    return false;
  }

private:
  size_t & m_swapCount;
  vector<double> m_times;
  vector<double> m_altTimes;
};

struct BlockedTrafficRequest
{
  promise<void> m_started;
  promise<void> m_resume;
  shared_future<void> m_resumeFuture = m_resume.get_future().share();
  promise<bool> m_cancelled;
};

// Returning the chosen geometry makes a session reset observable without accessing router internals.
class TrafficChoiceRouter : public AltRoutesRouter
{
public:
  explicit TrafficChoiceRouter(size_t & swapCount, shared_ptr<BlockedTrafficRequest> blockedRequest = {})
    : AltRoutesRouter(swapCount)
    , m_blockedRequest(std::move(blockedRequest))
  {}

  void ClearState() override
  {
    ++m_clearCount;
    m_alternativeSelected = false;
  }

  void SwapAltRouteToActive() override
  {
    AltRoutesRouter::SwapAltRouteToActive();
    m_alternativeSelected = !m_alternativeSelected;
  }

  RouterResultCode CalculateRoute(Checkpoints const & checkpoints, m2::PointD const & startDirection, bool adjust,
                                  bool needAlternatives, RouterDelegate const & delegate,
                                  RoutesResult & result) override
  {
    m_adjustFlags.push_back(adjust);
    if (m_blockedRequest && m_adjustFlags.size() == 2)
    {
      m_blockedRequest->m_started.set_value();
      CHECK(m_blockedRequest->m_resumeFuture.wait_for(kRouteBuildingMaxDuration) == future_status::ready, ());
      m_blockedRequest->m_cancelled.set_value(delegate.IsCancelled());
    }

    auto const code =
        AltRoutesRouter::CalculateRoute(checkpoints, startDirection, adjust, needAlternatives, delegate, result);
    if (m_alternativeSelected)
      swap(result.m_routes[0], result.m_routes[1]);
    if (!needAlternatives)
      result.m_routes.resize(1);
    return code;
  }

  size_t m_clearCount = 0;
  vector<bool> m_adjustFlags;

private:
  bool m_alternativeSelected = false;
  shared_ptr<BlockedTrafficRequest> m_blockedRequest;
};

void RunOnGuiAndWait(function<void()> task)
{
  auto completed = make_shared<promise<void>>();
  auto future = completed->get_future();
  GetPlatform().RunTask(Platform::Thread::Gui, [task = std::move(task), completed]
  {
    try
    {
      task();
      completed->set_value();
    }
    catch (...)
    {
      completed->set_exception(current_exception());
    }
  });
  TEST(future.wait_for(kRouteBuildingMaxDuration) == future_status::ready, ("GUI task timed out."));
  future.get();
}

RoutesResult WaitForRoute(RoutingSession & session, function<void()> request)
{
  auto completed = make_shared<promise<pair<RoutesResult, RouterResultCode>>>();
  auto future = completed->get_future();
  RunOnGuiAndWait([&session, completed, request = std::move(request)]
  {
    ReadyCallback ready = [completed](RoutesResult const & result, RouterResultCode code)
    { completed->set_value({result, code}); };
    session.SetRoutingCallbacks(ready, ready, nullptr, nullptr);
    request();
  });
  TEST(future.wait_for(kRouteBuildingMaxDuration) == future_status::ready, ("Route was not built."));
  auto [result, code] = future.get();
  TEST_EQUAL(code, RouterResultCode::NoError, ());
  return result;
}

// Router which every next call of CalculateRoute() method return different return codes.
class ReturnCodesRouter : public IRouter
{
public:
  ReturnCodesRouter(initializer_list<RouterResultCode> const & returnCodes, vector<m2::PointD> const & route)
    : m_returnCodes(returnCodes)
    , m_route(route)
  {}

  // IRouter overrides:
  string GetName() const override { return "return codes router"; }
  void ClearState() override {}
  void SetGuides(GuidesTracks && /* guides */) override {}

  RouterResultCode CalculateRoute(Checkpoints const & /* checkpoints */, m2::PointD const & /* startDirection */,
                                  bool /* adjust */, bool /* needAlternatives */, RouterDelegate const & /* delegate */,
                                  RoutesResult & result) override
  {
    TEST_LESS(m_returnCodesIdx, m_returnCodes.size(), ());
    Route route;
    route.SetGeometry(m_route.begin(), m_route.end());
    FillSubroutesInfo(route);
    result.MakeFrom(GetName(), std::move(route));
    return m_returnCodes[m_returnCodesIdx++];
  }

  bool FindClosestProjectionToRoad(m2::PointD const & point, m2::PointD const & direction, double radius,
                                   EdgeProj & proj) override
  {
    return false;
  }

private:
  vector<RouterResultCode> m_returnCodes;
  vector<m2::PointD> m_route;
  size_t m_returnCodesIdx = 0;
};

class TimedSignal
{
public:
  TimedSignal() : m_flag(false) {}
  void Signal()
  {
    lock_guard<mutex> guard(m_waitingMutex);
    m_flag = true;
    m_cv.notify_one();
  }

  bool WaitUntil(steady_clock::time_point const & time)
  {
    unique_lock<mutex> lock(m_waitingMutex);
    m_cv.wait_until(lock, time, [this, &time] { return m_flag || steady_clock::now() > time; });
    return m_flag;
  }

private:
  mutex m_waitingMutex;
  condition_variable m_cv;
  bool m_flag;
};

/// \brief This class is developed to test callback on RoutingSession::m_state changing.
/// An new instance of the class should be constructed for every new test.
class SessionStateTest
{
public:
  SessionStateTest(initializer_list<SessionState> expectedStates, RoutingSession & routingSession)
    : m_expectedStates(expectedStates)
    , m_session(routingSession)
  {
    for (size_t i = 1; i < expectedStates.size(); ++i)
    {
      // Note. Change session state callback is called only if the state is change.
      if (m_expectedStates[i - 1] != m_expectedStates[i])
        ++m_expectedNumberOfStateChanging;
    }

    TimedSignal timedSignal;
    GetPlatform().RunTask(Platform::Thread::Gui, [this, &timedSignal]()
    {
      m_session.SetChangeSessionStateCallback([this](SessionState previous, SessionState current)
      { TestChangeSessionStateCallbackCall(previous, current); });
      timedSignal.Signal();
    });
    TEST(timedSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Callback is not set."));
  }

  ~SessionStateTest()
  {
    TEST_EQUAL(m_numberOfTestCalls, m_expectedNumberOfStateChanging,
               ("Wrong number of calls of SetState() callback.", m_expectedStates));
    TimedSignal timedSignal;
    GetPlatform().RunTask(Platform::Thread::Gui, [this, &timedSignal]()
    {
      m_session.SetChangeSessionStateCallback(nullptr);
      timedSignal.Signal();
    });
    TEST(timedSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Callback is not set."));
  }

private:
  void TestChangeSessionStateCallbackCall(SessionState previous, SessionState current)
  {
    TEST_LESS(m_numberOfTestCalls + 1, m_expectedStates.size(),
              ("Too many calls of the method. previous:", previous, ", current:", current));
    TEST_EQUAL(previous, m_expectedStates[m_numberOfTestCalls], (previous, current));
    TEST_EQUAL(current, m_expectedStates[m_numberOfTestCalls + 1], (previous, current));

    ++m_numberOfTestCalls;
  }

  size_t m_numberOfTestCalls = 0;
  vector<SessionState> const m_expectedStates;
  size_t m_expectedNumberOfStateChanging = 0;
  RoutingSession & m_session;
};

void FillSubroutesInfo(Route & route, vector<turns::TurnItem> const & turns /* = kTestTurnsReachOnly */,
                       vector<double> const & times /* = kTestTimes */)
{
  // Promoting RouteBase to Route reconstructs the followed polyline from the subroute start and
  // segment junctions, so the segments must use this route's geometry.
  auto const & polyPts = route.GetPoly().GetPoints();

  vector<geometry::PointWithAltitude> junctions;
  for (auto const & point : polyPts)
    junctions.emplace_back(point, geometry::kDefaultAltitudeMeters);

  vector<RouteSegment> segmentInfo;
  RouteSegmentsFrom(kTestSegments, polyPts, turns, {}, segmentInfo);
  FillSegmentInfo(times, segmentInfo);
  route.SetRouteSegments(std::move(segmentInfo));
  route.SetSubroutes(vector<Route::SubrouteAttrs>(
      {Route::SubrouteAttrs(junctions.front(), junctions.back(), 0, kTestSegments.size())}));
}

void TestMovingByUpdatingLat(SessionStateTest const & sessionState, vector<double> const & lats,
                             location::GpsInfo const & info, RoutingSession & session)
{
  location::GpsInfo uptInfo(info);
  TimedSignal signal;
  GetPlatform().RunTask(Platform::Thread::Gui, [&session, &signal, &lats, &uptInfo]()
  {
    for (auto const lat : lats)
    {
      uptInfo.m_latitude = lat;
      session.OnLocationPositionChanged(uptInfo);
    }

    signal.Signal();
  });
  TEST(signal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Along route moving timeout."));
}

void TestLeavingRoute(RoutingSession & session, location::GpsInfo const & info)
{
  vector<double> const latitudes = {0.0,    -0.001, -0.002, -0.003, -0.004, -0.005,
                                    -0.006, -0.007, -0.008, -0.009, -0.01,  -0.011};
  SessionStateTest sessionStateTest({SessionState::OnRoute, SessionState::RouteNeedRebuild}, session);
  TestMovingByUpdatingLat(sessionStateTest, latitudes, info, session);
}

UNIT_CLASS_TEST(AsyncGuiThreadTestWithRoutingSession, TestRouteBuilding)
{
  // Multithreading synchronization note. |counter| and |session| are constructed on the main thread,
  // then used on gui thread and then if timeout in timedSignal.WaitUntil() is not reached,
  // |counter| is used again.
  TimedSignal timedSignal;
  size_t counter = 0;

  GetPlatform().RunTask(Platform::Thread::Gui, [&timedSignal, &counter, this]()
  {
    InitRoutingSession();

    m_session->SetRouter(unique_ptr<DummyRouter>(new DummyRouter(counter, {})), nullptr);
    m_session->SetRoutingCallbacks([&timedSignal](RoutesResult const &, RouterResultCode)
    {
      LOG(LINFO, ("Ready"));
      timedSignal.Signal();
    }, nullptr /* rebuildReadyCallback */, nullptr /* needMoreMapsCallback */, nullptr /* removeRouteCallback */);
    m_session->BuildRoute(Checkpoints(kTestRoute.front(), kTestRoute.back()), RouterDelegate::kNoTimeout);
  });

  // Manual check of the routeBuilding mutex to avoid spurious results.
  TEST(timedSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Route was not built."));
  TEST_EQUAL(counter, 1, ());
}

UNIT_CLASS_TEST(AsyncGuiThreadTestWithRoutingSession, TestTrafficRebuildRespectsRouter)
{
  class TrafficInsensitiveRouter final : public DummyRouter
  {
  public:
    using DummyRouter::DummyRouter;
    bool IsTrafficSensitive() const override { return false; }
  };
  unique_ptr<IRouter> ruler = make_unique<RulerRouter>();
  TEST(!ruler->IsTrafficSensitive(), ());

  size_t counter = 0;
  TimedSignal built, rebuilt, switched, checked;
  GetPlatform().RunTask(Platform::Thread::Gui, [&, this]()
  {
    InitRoutingSession();
    m_session->SetRouter(make_unique<DummyRouter>(counter), nullptr);
    m_session->SetRoutingCallbacks([&](RoutesResult const &, RouterResultCode) { built.Signal(); },
                                   [&](RoutesResult const &, RouterResultCode) { rebuilt.Signal(); }, nullptr, nullptr);
    m_session->BuildRoute(Checkpoints(kTestRoute.front(), kTestRoute.back()), RouterDelegate::kNoTimeout);
  });
  TEST(built.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Route was not built."));
  TEST_EQUAL(counter, 1, ());

  GetPlatform().RunTask(Platform::Thread::Gui, [this]()
  {
    m_session->OnTrafficInfoClear();
    TEST(m_session->IsRebuildingOnly(), ());
  });
  TEST(rebuilt.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Traffic did not rebuild the route."));
  TEST_EQUAL(counter, 2, ());

  GetPlatform().RunTask(Platform::Thread::Gui, [&, this]()
  {
    m_session->SetRouter(make_unique<TrafficInsensitiveRouter>(counter), nullptr);
    m_session->SetRoutingCallbacks([&](RoutesResult const &, RouterResultCode) { switched.Signal(); }, nullptr, nullptr,
                                   nullptr);
    m_session->BuildRoute(Checkpoints(kTestRoute.front(), kTestRoute.back()), RouterDelegate::kNoTimeout);
  });
  TEST(switched.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Switched route was not built."));
  TEST_EQUAL(counter, 3, ());

  GetPlatform().RunTask(Platform::Thread::Gui, [&, this]()
  {
    auto const * route = m_session->GetRoute();
    m_session->OnTrafficInfoClear();
    TEST(!m_session->IsBuilding(), ());
    TEST(m_session->GetRoute() == route, ());
    // Join the routing worker before checking the final build count.
    m_session.reset();
    checked.Signal();
  });
  TEST(checked.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Traffic check timed out."));
  TEST_EQUAL(counter, 3, ());
}

// Test on route rebuilding when current position moving from the route. Each next position
// is farther from the route then previous one.
UNIT_CLASS_TEST(AsyncGuiThreadTestWithRoutingSession, TestRouteRebuildingMovingAway)
{
  location::GpsInfo info;
  size_t counter = 0;

  TimedSignal alongTimedSignal;
  GetPlatform().RunTask(Platform::Thread::Gui, [&alongTimedSignal, this, &counter]()
  {
    InitRoutingSession();

    m_session->SetRouter(make_unique<DummyRouter>(counter), nullptr);

    // Go along the route.
    m_session->SetRoutingCallbacks([&alongTimedSignal](RoutesResult const &, RouterResultCode) {
      alongTimedSignal.Signal();
    }, nullptr /* rebuildReadyCallback */, nullptr /* needMoreMapsCallback */, nullptr /* removeRouteCallback */);
    m_session->BuildRoute(Checkpoints(kTestRoute.front(), kTestRoute.back()),
                          RouterDelegate::RouterDelegate::kNoTimeout);
  });
  TEST(alongTimedSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Route was not built."));
  TEST_EQUAL(counter, 1, ());

  {
    SessionStateTest sessionStateTest({SessionState::RouteNotStarted, SessionState::OnRoute,
                                       SessionState::RouteBuilding, SessionState::RouteNotStarted},
                                      *m_session);
    TimedSignal oppositeTimedSignal;
    GetPlatform().RunTask(Platform::Thread::Gui, [&oppositeTimedSignal, &info, this]()
    {
      info.m_horizontalAccuracy = 0.01;
      info.m_verticalAccuracy = 0.01;
      info.m_longitude = 0.;
      info.m_latitude = 1.;
      SessionState code = SessionState::NoValidRoute;

      {
        while (info.m_latitude < kTestRoute.back().y)
        {
          code = m_session->OnLocationPositionChanged(info);
          TEST_EQUAL(code, SessionState::OnRoute, ());
          info.m_latitude += 0.01;
        }
      }

      // Rebuild route and go in opposite direction. So initiate a route rebuilding flag.
      m_session->SetRoutingCallbacks([&oppositeTimedSignal](RoutesResult const &, RouterResultCode) {
        oppositeTimedSignal.Signal();
      }, nullptr /* rebuildReadyCallback */, nullptr /* needMoreMapsCallback */, nullptr /* removeRouteCallback */);
      {
        m_session->BuildRoute(Checkpoints(kTestRoute.front(), kTestRoute.back()), RouterDelegate::kNoTimeout);
      }
    });
    TEST(oppositeTimedSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Route was not built."));
  }

  // Going away from route to set rebuilding flag.
  TimedSignal checkTimedSignal;
  GetPlatform().RunTask(Platform::Thread::Gui, [&checkTimedSignal, &info, this]()
  {
    info.m_longitude = 0.;
    info.m_latitude = 1.;
    info.m_speed = measurement_utils::KmphToMps(60);
    SessionState code = SessionState::NoValidRoute;
    for (size_t i = 0; i < 10; ++i)
    {
      code = m_session->OnLocationPositionChanged(info);
      info.m_latitude -= 0.1;
    }
    TEST_EQUAL(code, SessionState::RouteNeedRebuild, ());
    checkTimedSignal.Signal();
  });
  TEST(checkTimedSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Route was not rebuilt."));
}

// Test on route rebuilding when current position moving to the route starting far from the route.
// Each next position is closer to the route then previous one but is not covered by route matching passage.
UNIT_CLASS_TEST(AsyncGuiThreadTestWithRoutingSession, TestRouteRebuildingMovingToRoute)
{
  location::GpsInfo info;
  size_t counter = 0;

  TimedSignal alongTimedSignal;
  GetPlatform().RunTask(Platform::Thread::Gui, [&alongTimedSignal, this, &counter]()
  {
    InitRoutingSession();

    m_session->SetRouter(make_unique<DummyRouter>(counter), nullptr);

    m_session->SetRoutingCallbacks([&alongTimedSignal](RoutesResult const &, RouterResultCode) {
      alongTimedSignal.Signal();
    }, nullptr /* rebuildReadyCallback */, nullptr /* needMoreMapsCallback */, nullptr /* removeRouteCallback */);
    m_session->BuildRoute(Checkpoints(kTestRoute.front(), kTestRoute.back()), RouterDelegate::kNoTimeout);
  });
  TEST(alongTimedSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Route was not built."));
  TEST_EQUAL(counter, 1, ());

  // Going starting far from the route and moving to the route but rebuild flag still is set.
  {
    SessionStateTest sessionStateTest({SessionState::RouteNotStarted, SessionState::RouteNeedRebuild}, *m_session);
    TimedSignal checkTimedSignalAway;
    GetPlatform().RunTask(Platform::Thread::Gui, [&checkTimedSignalAway, &info, this]()
    {
      info.m_longitude = 0.0;
      info.m_latitude = 0.0;
      info.m_speed = measurement_utils::KmphToMps(60);
      SessionState code = SessionState::NoValidRoute;
      {
        for (size_t i = 0; i < 8; ++i)
        {
          code = m_session->OnLocationPositionChanged(info);
          info.m_latitude += 0.1;
        }
      }
      TEST_EQUAL(code, SessionState::RouteNeedRebuild, ());
      checkTimedSignalAway.Signal();
    });
    TEST(checkTimedSignalAway.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Route was not rebuilt."));
  }
}

UNIT_CLASS_TEST(AsyncGuiThreadTestWithRoutingSession, TestFollowRouteFlagPersistence)
{
  location::GpsInfo info;
  size_t counter = 0;

  TimedSignal alongTimedSignal;
  GetPlatform().RunTask(Platform::Thread::Gui, [&alongTimedSignal, this, &counter]()
  {
    InitRoutingSession();

    m_session->SetRouter(make_unique<DummyRouter>(counter, kTestTurns), nullptr);

    // Go along the route.
    m_session->SetRoutingCallbacks([&alongTimedSignal](RoutesResult const &, RouterResultCode) {
      alongTimedSignal.Signal();
    }, nullptr /* rebuildReadyCallback */, nullptr /* needMoreMapsCallback */, nullptr /* removeRouteCallback */);
    m_session->BuildRoute(Checkpoints(kTestRoute.front(), kTestRoute.back()), RouterDelegate::kNoTimeout);
  });
  TEST(alongTimedSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Route was not built."));
  TEST_EQUAL(m_onNewTurnCallbackCounter, 0, ());

  TimedSignal oppositeTimedSignal;
  GetPlatform().RunTask(Platform::Thread::Gui, [&oppositeTimedSignal, &info, this, &counter]()
  {
    TEST(!m_session->IsFollowing(), ());
    m_session->EnableFollowMode();
    TEST(m_session->IsFollowing(), ());

    info.m_horizontalAccuracy = 0.01;
    info.m_verticalAccuracy = 0.01;
    info.m_longitude = 0.;
    info.m_latitude = 1.;
    while (info.m_latitude < kTestRoute.back().y)
    {
      m_session->OnLocationPositionChanged(info);
      TEST(m_session->IsOnRoute(), ());
      TEST(m_session->IsFollowing(), ());
      info.m_latitude += 0.01;
    }
    TEST_EQUAL(counter, 1, ());

    // Rebuild route and go in opposite direction. So initiate a route rebuilding flag.
    m_session->SetRoutingCallbacks([&oppositeTimedSignal](RoutesResult const &, RouterResultCode) {
      oppositeTimedSignal.Signal();
    }, nullptr /* rebuildReadyCallback */, nullptr /* needMoreMapsCallback */, nullptr /* removeRouteCallback */);
    m_session->BuildRoute(Checkpoints(kTestRoute.front(), kTestRoute.back()), RouterDelegate::kNoTimeout);
  });
  TEST(oppositeTimedSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Route was not built."));
  TEST_EQUAL(m_onNewTurnCallbackCounter, 1, ());

  TimedSignal rebuildTimedSignal;
  GetPlatform().RunTask(Platform::Thread::Gui, [&rebuildTimedSignal, &info, this]
  {
    // Manual route building resets the following flag.
    TEST(!m_session->IsFollowing(), ());
    m_session->EnableFollowMode();
    TEST(m_session->IsFollowing(), ());
    info.m_longitude = 0.;
    info.m_latitude = 1.;
    info.m_speed = measurement_utils::KmphToMps(60);
    SessionState code = SessionState::NoValidRoute;
    for (size_t i = 0; i < 10; ++i)
    {
      code = m_session->OnLocationPositionChanged(info);
      info.m_latitude -= 0.1;
    }
    TEST_EQUAL(code, SessionState::RouteNeedRebuild, ());
    TEST(m_session->IsFollowing(), ());

    m_session->RebuildRoute(kTestRoute.front(), [&rebuildTimedSignal](RoutesResult const &, RouterResultCode)
    { rebuildTimedSignal.Signal(); }, nullptr /* needMoreMapsCallback */, nullptr /* removeRouteCallback */,
                            RouterDelegate::kNoTimeout, SessionState::RouteBuilding, false /* adjust */);
  });
  TEST(rebuildTimedSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Route was not built."));
  TEST_EQUAL(m_onNewTurnCallbackCounter, 1, ());

  TimedSignal checkTimedSignal;
  GetPlatform().RunTask(Platform::Thread::Gui, [&checkTimedSignal, this]
  {
    TEST(m_session->IsFollowing(), ());
    checkTimedSignal.Signal();
  });
  TEST(checkTimedSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Route checking timeout."));
  TEST_EQUAL(m_onNewTurnCallbackCounter, 1, ());
}

UNIT_CLASS_TEST(AsyncGuiThreadTestWithRoutingSession, TestFollowRoutePercentTest)
{
  TimedSignal alongTimedSignal;
  size_t counter = 0;
  GetPlatform().RunTask(Platform::Thread::Gui, [&alongTimedSignal, &counter, this]()
  {
    InitRoutingSession();

    m_session->SetRouter(make_unique<DummyRouter>(counter), nullptr);

    // Get completion percent of unexisted route.
    TEST_EQUAL(m_session->GetCompletionPercent(), 0, (m_session->GetCompletionPercent()));
    // Go along the route.
    m_session->SetRoutingCallbacks([&alongTimedSignal](RoutesResult const &, RouterResultCode) {
      alongTimedSignal.Signal();
    }, nullptr /* rebuildReadyCallback */, nullptr /* needMoreMapsCallback */, nullptr /* removeRouteCallback */);
    m_session->BuildRoute(Checkpoints(kTestRoute.front(), kTestRoute.back()), RouterDelegate::kNoTimeout);
  });
  TEST(alongTimedSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Route was not built."));

  TimedSignal checkTimedSignal;
  GetPlatform().RunTask(Platform::Thread::Gui, [&checkTimedSignal, this]
  {
    // Get completion percent of unstarted route.
    TEST_EQUAL(m_session->GetCompletionPercent(), 0, (m_session->GetCompletionPercent()));

    location::GpsInfo info;
    info.m_horizontalAccuracy = 0.01;
    info.m_verticalAccuracy = 0.01;

    // Go through the route.
    info.m_longitude = 0.;
    info.m_latitude = 1.;
    m_session->OnLocationPositionChanged(info);
    TEST(AlmostEqualAbs(m_session->GetCompletionPercent(), 0., 0.5), (m_session->GetCompletionPercent()));

    info.m_longitude = 0.;
    info.m_latitude = 2.;
    m_session->OnLocationPositionChanged(info);
    TEST(AlmostEqualAbs(m_session->GetCompletionPercent(), 33.3, 0.5), (m_session->GetCompletionPercent()));

    info.m_longitude = 0.;
    info.m_latitude = 3.;
    m_session->OnLocationPositionChanged(info);
    TEST(AlmostEqualAbs(m_session->GetCompletionPercent(), 66.6, 0.5), (m_session->GetCompletionPercent()));

    info.m_longitude = 0.;
    info.m_latitude = 3.99;
    m_session->OnLocationPositionChanged(info);
    TEST(AlmostEqualAbs(m_session->GetCompletionPercent(), 100., 0.5), (m_session->GetCompletionPercent()));
    checkTimedSignal.Signal();
  });
  TEST(checkTimedSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Route checking timeout."));
}

UNIT_CLASS_TEST(AsyncGuiThreadTestWithRoutingSession, TestRouteRebuildingError)
{
  vector<m2::PointD> const kRoute = {{0.0, 0.001}, {0.0, 0.002}, {0.0, 0.003}, {0.0, 0.004}};
  // Creation RoutingSession.
  TimedSignal createTimedSignal;
  GetPlatform().RunTask(Platform::Thread::Gui, [this, &kRoute, &createTimedSignal]()
  {
    InitRoutingSession();
    unique_ptr<ReturnCodesRouter> router = make_unique<ReturnCodesRouter>(
        initializer_list<RouterResultCode>{RouterResultCode::NoError, RouterResultCode::InternalError}, kRoute);
    m_session->SetRouter(std::move(router), nullptr);
    createTimedSignal.Signal();
  });
  TEST(createTimedSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("RouteSession was not created."));

  // Building a route.
  {
    SessionStateTest sessionStateTest(
        {SessionState::NoValidRoute, SessionState::RouteBuilding, SessionState::RouteNotStarted}, *m_session);
    TimedSignal buildTimedSignal;
    GetPlatform().RunTask(Platform::Thread::Gui, [this, &kRoute, &buildTimedSignal]()
    {
      m_session->SetRoutingCallbacks([&buildTimedSignal](RoutesResult const &, RouterResultCode) {
        buildTimedSignal.Signal();
      }, nullptr /* rebuildReadyCallback */, nullptr /* needMoreMapsCallback */, nullptr /* removeRouteCallback */);

      m_session->BuildRoute(Checkpoints(kRoute.front(), kRoute.back()), RouterDelegate::kNoTimeout);
    });
    TEST(buildTimedSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Route was not built."));
  }

  location::GpsInfo info;
  info.m_horizontalAccuracy = 5.0;  // meters
  info.m_verticalAccuracy = 5.0;    // meters
  info.m_longitude = 0.0;

  // Moving along route.
  {
    SessionStateTest sessionStateTest({SessionState::RouteNotStarted, SessionState::OnRoute}, *m_session);
    vector<double> const latitudes = {0.001, 0.0015, 0.002};
    TestMovingByUpdatingLat(sessionStateTest, latitudes, info, *m_session);
  }

  // Test 1. Leaving the route and returning to the route when state is |SessionState::RouteNeedRebuil|.
  TestLeavingRoute(*m_session, info);

  // Continue moving along the route. Stay short of lat=0.003 so the session stays in OnRoute —
  // reaching that point would trigger RouteFinished (segments[2] ends there for the 4-point kRoute)
  // and the subsequent TestLeavingRoute call would not transition out of RouteFinished.
  {
    SessionStateTest sessionStateTest({SessionState::RouteNeedRebuild, SessionState::OnRoute}, *m_session);
    vector<double> const latitudes = {0.002, 0.0025, 0.0028};
    TestMovingByUpdatingLat(sessionStateTest, latitudes, info, *m_session);
  }

  // Test 2. Leaving the route until, can not rebuilding it, and going along an old route.
  // It happens we the route is left and it's impossible to build a new route.
  // In this case the navigation is continued based on the former route.
  TestLeavingRoute(*m_session, info);
  {
    SessionStateTest sessionStateTest({SessionState::RouteNeedRebuild, SessionState::RouteRebuilding}, *m_session);
    TimedSignal signal;
    GetPlatform().RunTask(Platform::Thread::Gui, [this, &signal]()
    {
      m_session->SetState(SessionState::RouteRebuilding);
      signal.Signal();
    });
    TEST(signal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("State was not set."));
  }

  // Continue moving along the route until the destination is reached. The first GPS at lat=0.003
  // already triggers the route-finished check (segments[2] ends there for the 4-point kRoute), so
  // the state jumps directly RouteRebuilding -> RouteFinished without an intermediate OnRoute.
  {
    SessionStateTest sessionStateTest({SessionState::RouteRebuilding, SessionState::RouteFinished}, *m_session);
    vector<double> const latitudes = {0.003, 0.0035, 0.004};
    TestMovingByUpdatingLat(sessionStateTest, latitudes, info, *m_session);
  }
}

// Alternatives are drawn only outside navigation (RoutingManager::InsertRoute), so a rebuild in
// follow mode must not pay for computing them.
UNIT_CLASS_TEST(AsyncGuiThreadTestWithRoutingSession, TestAlternativesSkippedWhileFollowing)
{
  size_t counter = 0;
  vector<bool> flags;

  TimedSignal builtSignal;
  GetPlatform().RunTask(Platform::Thread::Gui, [&builtSignal, &counter, &flags, this]()
  {
    InitRoutingSession();
    m_session->SetRouter(make_unique<AlternativesFlagRouter>(counter, flags), nullptr);
    m_session->SetRoutingCallbacks([&builtSignal](RoutesResult const &, RouterResultCode) {
      builtSignal.Signal();
    }, nullptr /* rebuildReadyCallback */, nullptr /* needMoreMapsCallback */, nullptr /* removeRouteCallback */);
    m_session->BuildRoute(Checkpoints(kTestRoute.front(), kTestRoute.back()), RouterDelegate::kNoTimeout);
  });
  TEST(builtSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Route was not built."));
  TEST_EQUAL(flags, vector<bool>({true}), ("The initial build computes alternatives."));

  TimedSignal rebuiltSignal;
  GetPlatform().RunTask(Platform::Thread::Gui, [&rebuiltSignal, this]()
  {
    TEST(m_session->EnableFollowMode(), ());
    m_session->RebuildRoute(kTestRoute.front(), [&rebuiltSignal](RoutesResult const &, RouterResultCode)
    { rebuiltSignal.Signal(); }, nullptr /* needMoreMapsCallback */, nullptr /* removeRouteCallback */,
                            RouterDelegate::kNoTimeout, SessionState::RouteRebuilding, true /* adjustToPrevRoute */);
  });
  TEST(rebuiltSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Route was not rebuilt."));
  TEST_EQUAL(flags, vector<bool>({true, false}), ("A rebuild while navigating skips alternatives."));
}

// Picking an alternative route must reach the router: IndexRouter remembers the chosen variant
// there and keeps its weights on the next rebuild.
// https://github.com/organicmaps/organicmaps/issues/13205
UNIT_CLASS_TEST(AsyncGuiThreadTestWithRoutingSession, TestSwapActiveAlternative)
{
  TimedSignal builtSignal;
  size_t swapCount = 0;

  GetPlatform().RunTask(Platform::Thread::Gui, [&builtSignal, &swapCount, this]()
  {
    InitRoutingSession();
    m_session->SetRouter(make_unique<AltRoutesRouter>(swapCount), nullptr);
    m_session->SetRoutingCallbacks([&builtSignal](RoutesResult const &, RouterResultCode) {
      builtSignal.Signal();
    }, nullptr /* rebuildReadyCallback */, nullptr /* needMoreMapsCallback */, nullptr /* removeRouteCallback */);
    m_session->BuildRoute(Checkpoints(kTestRoute.front(), kTestRoute.back()), RouterDelegate::kNoTimeout);
  });
  TEST(builtSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Route was not built."));

  TimedSignal swappedSignal;
  GetPlatform().RunTask(Platform::Thread::Gui, [&swappedSignal, &swapCount, this]()
  {
    TEST(m_session->SwapActiveAlternative(1), ());
    TEST_EQUAL(swapCount, 1, ());

    // Picking the route which is already active changes nothing.
    TEST(!m_session->SwapActiveAlternative(1), ());
    TEST_EQUAL(swapCount, 1, ());

    // Switching back is forwarded just the same.
    TEST(m_session->SwapActiveAlternative(0), ());
    TEST_EQUAL(swapCount, 2, ());

    swappedSignal.Signal();
  });
  TEST(swappedSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Alternative was not swapped."));
}

UNIT_CLASS_TEST(AsyncGuiThreadTestWithRoutingSession, TestFollowingInfoPreservesSeconds)
{
  TimedSignal signal;
  GetPlatform().RunTask(Platform::Thread::Gui, [this, &signal]()
  {
    InitRoutingSession();
    struct Case
    {
      double m_timeSec;
      int m_expectedSeconds;
    };
    Case const cases[] = {{0.0, 0},     {0.9, 0},   {20.75, 20},    {59.99, 59},      {60.0, 60},    {89.5, 89},
                          {89.999, 89}, {90.0, 90}, {1649.5, 1649}, {1649.999, 1649}, {1650.0, 1650}};
    for (auto const & test : cases)
    {
      Route route;
      route.SetGeometry(kTestRoute.begin(), kTestRoute.end());
      FillSubroutesInfo(route, kTestTurnsReachOnly, {test.m_timeSec / 3, test.m_timeSec * 2 / 3, test.m_timeSec});
      m_session->AssignRouteForTesting(std::move(route), RouterResultCode::NoError);

      for (bool const navigable : {true, false})
      {
        if (!navigable)
          TEST(m_session->DisableFollowMode(), ());
        TEST_EQUAL(m_session->IsNavigable(), navigable, ());
        FollowingInfo info;
        m_session->GetRouteFollowingInfo(info);
        TEST(info.IsValid(), (test.m_timeSec));
        TEST_EQUAL(info.m_time, test.m_expectedSeconds, ());
        TEST_EQUAL(platform::Duration(info.m_time).GetRoutingString(),
                   platform::Duration(test.m_timeSec).GetRoutingString(), (test.m_timeSec));
        TEST(!m_session->IsFinished(), (test.m_timeSec));
      }
    }
    signal.Signal();
  });
  TEST(signal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Following info timeout."));
}

UNIT_CLASS_TEST(AsyncGuiThreadTestWithRoutingSession, TestAlternativeEstimatesPreserveSeconds)
{
  TimedSignal builtSignal;
  size_t swapCount = 0;
  GetPlatform().RunTask(Platform::Thread::Gui, [this, &builtSignal, &swapCount]()
  {
    InitRoutingSession();
    m_session->SetRouter(
        make_unique<AltRoutesRouter>(swapCount, vector<double>{500, 1000, 1665}, vector<double>{600, 1200, 2085}),
        nullptr);
    m_session->SetRoutingCallbacks([&builtSignal](RoutesResult const &, RouterResultCode) { builtSignal.Signal(); },
                                   nullptr, nullptr, nullptr);
    m_session->BuildRoute(Checkpoints(kTestRoute.front(), kTestRoute.back()), RouterDelegate::kNoTimeout);
  });
  TEST(builtSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Route building timeout."));

  TimedSignal checkedSignal;
  GetPlatform().RunTask(Platform::Thread::Gui, [this, &checkedSignal]()
  {
    for (size_t const idx : {0, 1, 0})
    {
      m_session->SwapActiveAlternative(idx);
      FollowingInfo info;
      m_session->GetRouteFollowingInfo(info);
      TEST_EQUAL(info.m_time, idx == 0 ? 1665 : 2085, ());
      auto const expected = platform::Duration(idx == 0 ? 1680 : 2100).GetPlatformLocalizedString();
      TEST_EQUAL(platform::Duration(info.m_time).GetRoutingString(), expected, ());
      TEST_EQUAL(platform::Duration(m_session->GetRoute()->GetTotalTimeSec()).GetRoutingString(), expected, ());
    }
    checkedSignal.Signal();
  });
  TEST(checkedSignal.WaitUntil(steady_clock::now() + kRouteBuildingMaxDuration), ("Alternative checking timeout."));
}

UNIT_CLASS_TEST(AsyncGuiThreadTestWithRoutingSession, TestTrafficRebuildPreservesChoice)
{
  size_t swapCount = 0;
  TrafficChoiceRouter * router = nullptr;
  RunOnGuiAndWait([&]
  {
    InitRoutingSession();
    auto choiceRouter = make_unique<TrafficChoiceRouter>(swapCount);
    router = choiceRouter.get();
    m_session->SetRouter(std::move(choiceRouter), nullptr);
  });
  WaitForRoute(*m_session, [this]
  { m_session->BuildRoute(Checkpoints(kTestRoute.front(), kTestRoute.back()), RouterDelegate::kNoTimeout); });
  auto const clearCount = router->m_clearCount;
  RunOnGuiAndWait([this] { TEST(m_session->SwapActiveAlternative(1), ()); });

  auto const clear = [this] { m_session->OnTrafficInfoClear(); };
  auto const add = [this]
  {
    m_session->OnTrafficInfoAdded(traffic::TrafficInfo::BuildForTesting(
        {{traffic::TrafficInfo::RoadSegmentId(1, 0, traffic::TrafficInfo::RoadSegmentId::kForwardDirection),
          traffic::SpeedGroup::G0}}));
  };
  auto const remove = [this] { m_session->OnTrafficInfoRemoved(MwmSet::MwmId()); };
  vector<function<void()>> const updates = {clear, add, remove};
  for (size_t i = 0; i < updates.size(); ++i)
  {
    auto const result = WaitForRoute(*m_session, updates[i]);
    TEST_EQUAL(result.GetActive().GetRouteSegments()[1].GetJunction().GetPoint(), kTestAltRoute[2], ());
    TEST_EQUAL(router->m_clearCount, clearCount, ("Traffic must preserve the journey's router state."));
    TEST(!router->m_adjustFlags.back(), ("Traffic requires a full calculation."));
    RunOnGuiAndWait([this, i]
    {
      traffic::AllMwmTrafficInfo traffic;
      m_session->CopyTraffic(traffic);
      TEST_EQUAL(traffic.size(), i == 1 ? 1 : 0, ());
      TEST(m_session->EnableFollowMode(), ());
    });
  }
  RunOnGuiAndWait([this]
  {
    traffic::AllMwmTrafficInfo traffic;
    m_session->CopyTraffic(traffic);
    TEST(traffic.empty(), ("Removing traffic must update the cache."));
    TEST(m_session->IsFollowing(), ());
  });

  auto const newJourney = WaitForRoute(*m_session, [this]
  { m_session->BuildRoute(Checkpoints(kTestRoute.front(), kTestRoute.back()), RouterDelegate::kNoTimeout); });
  TEST_EQUAL(newJourney.GetActive().GetRouteSegments()[1].GetJunction().GetPoint(), kTestRoute[2], ());
  TEST_GREATER(router->m_clearCount, clearCount, ("A new journey resets the selected strategy."));
  RunOnGuiAndWait([this] { TEST(!m_session->IsFollowing(), ()); });
}

UNIT_CLASS_TEST(AsyncGuiThreadTestWithRoutingSession, TestTrafficUpdateCancelsSupersededRebuild)
{
  size_t swapCount = 0;
  auto supersededCallbacks = make_shared<atomic<size_t>>(0);
  auto blockedRequest = make_shared<BlockedTrafficRequest>();
  auto started = blockedRequest->m_started.get_future();
  auto cancelled = blockedRequest->m_cancelled.get_future();
  bool resumed = false;
  SCOPE_GUARD(resumeRequest, [&]
  {
    if (!resumed)
      blockedRequest->m_resume.set_value();
  });

  RunOnGuiAndWait([&]
  {
    InitRoutingSession();
    m_session->SetRouter(make_unique<TrafficChoiceRouter>(swapCount, blockedRequest), nullptr);
  });
  WaitForRoute(*m_session, [this]
  { m_session->BuildRoute(Checkpoints(kTestRoute.front(), kTestRoute.back()), RouterDelegate::kNoTimeout); });
  RunOnGuiAndWait([&]
  {
    TEST(m_session->SwapActiveAlternative(1), ());
    m_session->SetRoutingCallbacks(nullptr, [supersededCallbacks](RoutesResult const &, RouterResultCode)
    { ++*supersededCallbacks; }, nullptr, nullptr);
    m_session->OnTrafficInfoClear();
  });
  TEST(started.wait_for(kRouteBuildingMaxDuration) == future_status::ready, ("Traffic rebuild did not start."));

  auto completed = make_shared<promise<RoutesResult>>();
  auto future = completed->get_future();
  RunOnGuiAndWait([&]
  {
    m_session->SetRoutingCallbacks(nullptr, [completed](RoutesResult const & result, RouterResultCode code)
    {
      CHECK_EQUAL(code, RouterResultCode::NoError, ());
      completed->set_value(result);
    }, nullptr, nullptr);
    m_session->OnTrafficInfoRemoved(MwmSet::MwmId());
  });
  // Removal queues its GUI work; this barrier ensures it has replaced the blocked request.
  RunOnGuiAndWait([] {});
  blockedRequest->m_resume.set_value();
  resumed = true;
  TEST(future.wait_for(kRouteBuildingMaxDuration) == future_status::ready, ("Replacement route was not built."));
  auto const result = future.get();
  TEST_EQUAL(result.GetActive().GetRouteSegments()[1].GetJunction().GetPoint(), kTestAltRoute[2], ());
  TEST(cancelled.get(), ("The superseded delegate must be cancelled."));
  TEST_EQUAL(supersededCallbacks->load(), 0, ());
}
}  // namespace routing_session_test
