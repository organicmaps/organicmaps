#include "routing/async_router.hpp"

#include "platform/platform.hpp"

#include "base/logging.hpp"
#include "base/macros.hpp"
#include "base/scope_guard.hpp"
#include "base/timer.hpp"

#include <functional>
#include <sstream>

namespace routing
{
using std::lock_guard;
// ----------------------------------------------------------------------------------------------------------------------------

AsyncRouter::RouterDelegateProxy::RouterDelegateProxy(ReadyCallbackOwnership const & onReady,
                                                      NeedMoreMapsCallback const & onNeedMoreMaps,
                                                      RemoveRouteCallback const & onRemoveRoute,
                                                      PointCheckCallback const & onPointCheck,
                                                      ProgressCallback const & onProgress, uint32_t timeoutSec,
                                                      std::optional<RoutingOptions> routingOptions)
  : m_onReadyOwnership(onReady)
  , m_onNeedMoreMaps(onNeedMoreMaps)
  , m_onRemoveRoute(onRemoveRoute)
  , m_onPointCheck(onPointCheck)
  , m_onProgress(onProgress)
  , m_delegate(routingOptions)
{
  m_delegate.Reset();
  m_delegate.SetPointCheckCallback(std::bind(&RouterDelegateProxy::OnPointCheck, this, std::placeholders::_1));
  m_delegate.SetProgressCallback(std::bind(&RouterDelegateProxy::OnProgress, this, std::placeholders::_1));
  m_delegate.SetTimeout(timeoutSec);
}

void AsyncRouter::RouterDelegateProxy::OnReady(std::shared_ptr<RoutesResult> result, RouterResultCode resultCode)
{
  if (!m_onReadyOwnership)
    return;
  {
    lock_guard l(m_guard);
    if (m_delegate.IsCancelled())
      return;
  }
  m_onReadyOwnership(std::move(result), resultCode);
}

void AsyncRouter::RouterDelegateProxy::OnNeedMoreMaps(uint64_t routeId, std::set<std::string> const & absentCounties)
{
  if (!m_onNeedMoreMaps)
    return;
  {
    lock_guard l(m_guard);
    if (m_delegate.IsCancelled())
      return;
  }
  m_onNeedMoreMaps(routeId, absentCounties);
}

void AsyncRouter::RouterDelegateProxy::OnRemoveRoute(RouterResultCode resultCode, std::string const & report)
{
  {
    lock_guard l(m_guard);
    if (m_delegate.IsCancelled())
      return;
  }
  m_onRemoveRoute(resultCode, report);
}

void AsyncRouter::RouterDelegateProxy::Cancel()
{
  lock_guard l(m_guard);
  m_delegate.Cancel();
}

bool AsyncRouter::FindClosestProjectionToRoad(m2::PointD const & point, m2::PointD const & direction, double radius,
                                              EdgeProj & proj)
{
  lock_guard ul(m_guard);
  // Calculations mutate the road graph caches. GPS updates can return the session to OnRoute
  // before a rebuild finishes, so guard projection by worker activity, not session state.
  if (!m_router || m_isCalculating)
    return false;

  return m_router->FindClosestProjectionToRoad(point, direction, radius, proj);
}

void AsyncRouter::RouterDelegateProxy::OnProgress(float progress)
{
  {
    lock_guard l(m_guard);
    if (!m_onProgress || m_delegate.IsCancelled())
      return;
  }

  GetPlatform().RunTask(Platform::Thread::Gui, [self = shared_from_this(), progress]()
  {
    // Cancellation can happen after the worker queues a progress update.
    if (self->m_delegate.IsCancelled())
      return;
    self->m_onProgress(progress);
  });
}

void AsyncRouter::RouterDelegateProxy::OnPointCheck(ms::LatLon const & pt)
{
#ifdef SHOW_ROUTE_DEBUG_MARKS
  PointCheckCallback onPointCheck = nullptr;
  m2::PointD point;
  {
    lock_guard<mutex> l(m_guard);
    CHECK(m_onPointCheck, ());

    if (m_delegate.IsCancelled())
      return;

    onPointCheck = m_onPointCheck;
    point = mercator::FromLatLon(pt);
  }

  GetPlatform().RunTask(Platform::Thread::Gui, [onPointCheck, point]() { onPointCheck(point); });
#else
  UNUSED_VALUE(pt);
#endif
}

// -------------------------------------------------------------------------------------------------

AsyncRouter::AsyncRouter(PointCheckCallback const & pointCheckCallback)
  : m_threadExit(false)
  , m_hasRequest(false)
  , m_clearState(false)
  , m_pointCheckCallback(pointCheckCallback)
{
  m_thread = threads::SimpleThread(&AsyncRouter::ThreadFunc, this);
}

AsyncRouter::~AsyncRouter()
{
  {
    lock_guard ul(m_guard);

    ResetDelegate();

    m_threadExit = true;
    m_threadCondVar.notify_one();
  }

  m_thread.join();
}

void AsyncRouter::SetRouter(std::unique_ptr<IRouter> && router, std::unique_ptr<AbsentRegionsFinder> && finder)
{
  lock_guard ul(m_guard);

  ResetDelegate();

  m_router = std::move(router);
  m_absentRegionsFinder = std::move(finder);
  m_cachedRoutesId = 0;
}

void AsyncRouter::CalculateRoute(Checkpoints const & checkpoints, m2::PointD const & direction, bool adjustToPrevRoute,
                                 bool needAlternatives, ReadyCallbackOwnership const & readyCallback,
                                 NeedMoreMapsCallback const & needMoreMapsCallback,
                                 RemoveRouteCallback const & removeRouteCallback,
                                 ProgressCallback const & progressCallback, uint32_t timeoutSec,
                                 std::optional<RoutingOptions> routingOptions)
{
  lock_guard ul(m_guard);

  m_checkpoints = checkpoints;
  m_startDirection = direction;
  m_adjustToPrevRoute = adjustToPrevRoute;
  m_needAlternatives = needAlternatives;
  m_cachedRoutesId = 0;

  ResetDelegate();

  m_delegateProxy =
      std::make_shared<RouterDelegateProxy>(readyCallback, needMoreMapsCallback, removeRouteCallback,
                                            m_pointCheckCallback, progressCallback, timeoutSec, routingOptions);

  m_hasRequest = true;
  m_threadCondVar.notify_one();
}

void AsyncRouter::SetGuidesTracks(GuidesTracks && guides)
{
  lock_guard ul(m_guard);
  m_guides = std::move(guides);
}

void AsyncRouter::ClearState()
{
  lock_guard ul(m_guard);

  m_clearState = true;
  m_cachedRoutesId = 0;
  m_threadCondVar.notify_one();

  ResetDelegate();
}

bool AsyncRouter::SwapAltRouteToActive(uint64_t routesId)
{
  lock_guard ul(m_guard);
  // Requests invalidate the generation before the worker can touch its caches. Only a successful
  // completion republishes it together with the idle state.
  if (!m_router || routesId == 0 || routesId != m_cachedRoutesId)
    return false;

  ASSERT(!m_isCalculating, ());
  m_router->SwapAltRouteToActive();
  return true;
}

// static
void AsyncRouter::LogCode(RouterResultCode code, double const elapsedSec)
{
  switch (code)
  {
  case RouterResultCode::StartPointNotFound: LOG(LWARNING, ("Can't find start or end node")); break;
  case RouterResultCode::EndPointNotFound: LOG(LWARNING, ("Can't find end point node")); break;
  case RouterResultCode::PointsInDifferentMWM: LOG(LWARNING, ("Points are in different MWMs")); break;
  case RouterResultCode::RouteNotFound: LOG(LWARNING, ("Route not found")); break;
  case RouterResultCode::NeedMoreMaps:
    LOG(LINFO, ("Routing can find a better way with additional maps, elapsed seconds:", elapsedSec));
    break;
  case RouterResultCode::Cancelled: LOG(LINFO, ("Route calculation cancelled, elapsed seconds:", elapsedSec)); break;
  case RouterResultCode::NoError: LOG(LINFO, ("Route found, elapsed seconds:", elapsedSec)); break;
  case RouterResultCode::NoCurrentPosition: LOG(LINFO, ("No current position")); break;
  case RouterResultCode::InternalError: LOG(LINFO, ("Internal error")); break;
  case RouterResultCode::FileTooOld: LOG(LINFO, ("File too old")); break;
  case RouterResultCode::IntermediatePointNotFound: LOG(LWARNING, ("Can't find intermediate point node")); break;
  case RouterResultCode::TransitRouteNotFoundNoNetwork:
    LOG(LWARNING, ("No transit route is found because there's no transit network in the mwm of "
                   "the route point"));
    break;
  case RouterResultCode::TransitRouteNotFoundTooLongPedestrian:
    LOG(LWARNING, ("No transit route is found because pedestrian way is too long"));
    break;
  case RouterResultCode::RouteNotFoundRedressRouteError:
    LOG(LWARNING, ("Route not found because of a redress route error"));
    break;
  case RouterResultCode::HasWarnings: LOG(LINFO, ("Route has warnings, elapsed seconds:", elapsedSec)); break;
  }
}

void AsyncRouter::ResetDelegate()
{
  if (m_delegateProxy)
  {
    m_delegateProxy->Cancel();
    m_delegateProxy.reset();
  }
}

void AsyncRouter::ThreadFunc()
{
  while (true)
  {
    {
      std::unique_lock ul(m_guard);
      m_threadCondVar.wait(ul, [this]() { return m_threadExit || m_hasRequest || m_clearState; });

      if (m_clearState && m_router)
      {
        m_router->ClearState();
        m_clearState = false;
      }

      if (m_threadExit)
        break;

      if (!m_hasRequest)
        continue;
    }

    CalculateRoute();
  }
}

void AsyncRouter::CalculateRoute()
{
  Checkpoints checkpoints;
  std::shared_ptr<RouterDelegateProxy> delegateProxy;
  m2::PointD startDirection;
  bool adjustToPrevRoute = false;
  bool needAlternatives = true;
  std::shared_ptr<AbsentRegionsFinder> absentRegionsFinder;
  std::shared_ptr<IRouter> router;
  uint64_t routeId = 0;

  {
    lock_guard ul(m_guard);

    bool hasRequest = m_hasRequest;
    m_hasRequest = false;
    if (!hasRequest)
      return;
    if (!m_router)
      return;
    if (!m_delegateProxy)
      return;

    checkpoints = m_checkpoints;
    startDirection = m_startDirection;
    adjustToPrevRoute = m_adjustToPrevRoute;
    needAlternatives = m_needAlternatives;
    delegateProxy = m_delegateProxy;
    router = m_router;
    absentRegionsFinder = m_absentRegionsFinder;
    routeId = ++m_routeCounter;
    router->SetGuides(std::move(m_guides));
    m_guides.clear();
    m_isCalculating = true;
  }

  // The search for absent regions borrows the delegate: join it on every exit before releasing |delegateProxy|.
  // Does nothing after GetAbsentRegions().
  SCOPE_GUARD(joinRegionsSearch, [&absentRegionsFinder]
  {
    if (absentRegionsFinder)
      absentRegionsFinder->GetAllRegions();
  });

  auto result = std::make_shared<RoutesResult>(router->GetName(), routeId);
  RouterResultCode code = RouterResultCode::NoError;

  base::Timer timer;
  double elapsedSec = 0.0;

  auto const postFailure = [&](RouterResultCode failure)
  {
    std::string report;
    if (IsInternalRouteError(failure))
    {
      std::ostringstream body;
      body << "Routing error: " << ToString(failure) << "\nRouter: " << result->m_routerName
           << "\nCheckpoints: " << DebugPrint(checkpoints);
      if (startDirection != m2::PointD::Zero())
        body << "\nStart direction: " << DebugPrint(startDirection);
      auto const & details = result->m_failureDetails;
      auto const options =
          details.m_routingOptions ? details.m_routingOptions : delegateProxy->GetDelegate().GetRoutingOptions();
      if (options)
        body << "\n" << DebugPrint(*options);
      body << std::boolalpha << "\nAdjust previous route: " << adjustToPrevRoute
           << "\nSearch alternatives: " << needAlternatives;
      if (!details.m_cause.empty())
        body << "\nCause: " << details.m_cause;
      if (!details.m_loadedMaps.empty())
      {
        body << "\nLoaded maps:";
        for (auto const & [name, version] : details.m_loadedMaps)
          body << "\n  " << name << " " << version;
      }
      report = std::move(body).str();
    }
    GetPlatform().RunTask(Platform::Thread::Gui, [delegateProxy, failure, report = std::move(report)]()
    { delegateProxy->OnRemoveRoute(failure, report); });
  };

  try
  {
    bool completed = false;
    // Publish the cache generation together with the idle state. A failed or superseded request
    // cannot safely associate the old displayed alternatives with the router's current caches.
    SCOPE_GUARD(routerIdle, [&]
    {
      lock_guard ul(m_guard);
      bool const cacheIsValid = completed && code == RouterResultCode::NoError && result->IsValid() &&
                                m_delegateProxy == delegateProxy && !m_clearState;
      m_cachedRoutesId = cacheIsValid ? routeId : 0;
      m_isCalculating = false;
    });

    LOG(LINFO,
        ("Calculating the route of direct length", checkpoints.GetSummaryLengthBetweenPointsMeters(),
         "m. checkpoints:", checkpoints, "startDirection:", startDirection, "router name:", result->m_routerName));

    // Can be nullptr for the Ruler router.
    if (absentRegionsFinder)
      code = absentRegionsFinder->GenerateAbsentRegions(checkpoints, delegateProxy->GetDelegate(),
                                                        result->m_failureDetails.m_cause);

    if (code == RouterResultCode::NoError)
    {
      code = router->CalculateRoute(checkpoints, startDirection, adjustToPrevRoute, needAlternatives,
                                    delegateProxy->GetDelegate(), *result);
    }

    router->SetGuides({});
    elapsedSec = timer.ElapsedSeconds();  // routing build time
    LogCode(code, elapsedSec);
    if (result->IsValid())
      LOG(LINFO, ("ETA:", result->GetActive().GetTotalTimeSec(), "sec."));
    completed = true;
  }
  catch (RootException const & e)
  {
    code = RouterResultCode::InternalError;
    LOG(LERROR, ("Exception happened while calculating route:", e.Msg()));
    if (delegateProxy->HasRemoveRouteCallback())
    {
      result->m_failureDetails.m_cause = e.what();
      postFailure(code);
    }
    else
    {
      // Navigation reroutes handle failures in their ready callback.
      GetPlatform().RunTask(Platform::Thread::Gui,
                            [delegateProxy, result, code]() { delegateProxy->OnReady(result, code); });
    }
    return;
  }

  // Draw route without waiting network latency.
  if (code == RouterResultCode::NoError)
  {
    // Note. After call of this method |result| should be used only on ui thread.
    // And |result| should stop using on routing background thread, in this method.
    GetPlatform().RunTask(Platform::Thread::Gui,
                          [delegateProxy, result, code]() { delegateProxy->OnReady(result, code); });
  }

  AbsentRegionsFinder::RegionsSetT absent;
  if (absentRegionsFinder && code != RouterResultCode::Cancelled)
  {
    absent = absentRegionsFinder->GetAbsentRegions();
    if (!absent.empty())
    {
      code = RouterResultCode::NeedMoreMaps;
      LOG(LDEBUG, ("Absent regions:", absent));
    }
  }

  elapsedSec = timer.ElapsedSeconds();  // routing time + absents fetch time
  LogCode(code, elapsedSec);

  // Call callback only if we have some new data.
  if (code != RouterResultCode::NoError)
  {
    if (code == RouterResultCode::NeedMoreMaps)
    {
      /// @todo Move 'absent' regions.
      GetPlatform().RunTask(Platform::Thread::Gui,
                            [delegateProxy, routeId, absent]() { delegateProxy->OnNeedMoreMaps(routeId, absent); });
    }
    else if (delegateProxy->HasRemoveRouteCallback())
    {
      postFailure(code);
    }
  }
}
}  // namespace routing
