#pragma once
#include "map/transit/transit_display.hpp"

#include "routing/index_router.hpp"
#include "routing/routing_callbacks.hpp"

#include "traffic/traffic_cache.hpp"

#include "storage/country_info_getter.hpp"

#include "map/features_fetcher.hpp"

#include "platform/country_file.hpp"
#include "platform/local_country_file.hpp"

#include <memory>
#include <set>
#include <string>
#include <vector>

/*
 * These tests are developed to simplify routing integration tests writing.
 * You can use the interface bellow however you want but there are some hints.
 * 1. Use GetVehicleComponents() to reuse a router for a vehicle type. It loads maps from
 *    Platform::WritableDir() and Platform::ResourcesDir() once per vehicle type.
 *    Construct VehicleRouterComponents with a specific map set when a test needs one.
 * 2. Loading maps and calculating routes is a time consuming process.
 *    Do this only if you really need it.
 * 3. If you want to check that a turn is absent - use TestTurnCount.
 * 4. The easiest way to gather all the information for writing an integration test is
 *    - to put a break point in CalculateRoute() method;
 *    - to make a route with the desktop application;
 *    - to get all necessary parameters and result of the route calculation;
 *    - to place them into the test you're writing.
 * 5. The recommended way for naming tests for a route from one place to another one is
 *    <Country><City><Street1><House1><Street2><House2><Test time. TurnTest or RouteTest for the
 * time being>
 * 6. Add a comment to describe what this particular test is testing (e.g. "respect the bicycle=no tag").
 *    And add a ref to a Github issue if applicable.
 * 7. It's a good idea to use short routes for testing turns. The thing is geometry of long routes
 *    could be changed from one dataset to another. The shorter the route the less is the chance it's changed.
 */

typedef std::pair<std::shared_ptr<routing::Route>, routing::RouterResultCode> TRouteResult;

// All routes of a single calculation: the primary (active) route at index 0, followed by any
// alternatives in their stored order. Used to test alternative-route generation (e.g. transit).
typedef std::pair<std::vector<std::shared_ptr<routing::Route>>, routing::RouterResultCode> TRoutesResult;

namespace integration
{
using namespace routing;
using namespace turns;
using platform::LocalCountryFile;

std::shared_ptr<FeaturesFetcher> CreateFeaturesFetcher(std::vector<LocalCountryFile> const & localFiles);

std::unique_ptr<storage::CountryInfoGetter> CreateCountryInfoGetter();

/// @return The ids of |localFiles| which are registered in |dataSource|.
NumMwmIds MakeNumMwmIds(DataSource const & dataSource, std::vector<LocalCountryFile> const & localFiles);

/// |numMwmIds| must outlive the router.
std::unique_ptr<IndexRouter> CreateVehicleRouter(DataSource & dataSource, storage::CountryInfoGetter const & infoGetter,
                                                 traffic::TrafficCache const & trafficCache,
                                                 NumMwmIds const & numMwmIds, VehicleType vehicleType);

class IRouterComponents
{
public:
  IRouterComponents(std::vector<LocalCountryFile> const & localFiles)
    : m_featuresFetcher(CreateFeaturesFetcher(localFiles))
    , m_infoGetter(CreateCountryInfoGetter())
  {}

  virtual ~IRouterComponents() = default;

  virtual IRouter & GetRouter() const = 0;

  storage::CountryInfoGetter const & GetCountryInfoGetter() const noexcept { return *m_infoGetter; }
  FeaturesFetcher & GetFeaturesFetcher() const { return *m_featuresFetcher; }

protected:
  std::shared_ptr<FeaturesFetcher> m_featuresFetcher;
  std::unique_ptr<storage::CountryInfoGetter> m_infoGetter;
};

class VehicleRouterComponents : public IRouterComponents
{
public:
  VehicleRouterComponents(std::vector<LocalCountryFile> const & localFiles, VehicleType vehicleType)
    : IRouterComponents(localFiles)
    , m_numMwmIds(MakeNumMwmIds(m_featuresFetcher->GetDataSource(), localFiles))
    , m_indexRouter(CreateVehicleRouter(m_featuresFetcher->GetDataSource(), *m_infoGetter, m_trafficCache, m_numMwmIds,
                                        vehicleType))
  {}

  IRouter & GetRouter() const override { return *m_indexRouter; }

  template <class T>
  void SetCurrentTimeGetter(T && getter)
  {
    m_indexRouter->SetCurrentTimeGetter(std::forward<T>(getter));
  }

private:
  traffic::TrafficCache m_trafficCache;
  NumMwmIds const m_numMwmIds;
  std::unique_ptr<IndexRouter> m_indexRouter;
};

void GetAllLocalFiles(std::vector<LocalCountryFile> & localFiles);
void TestOnlineCrosses(ms::LatLon const & startPoint, ms::LatLon const & finalPoint,
                       std::vector<std::string> const & expected, IRouterComponents & routerComponents);
void TestOnlineFetcher(ms::LatLon const & startPoint, ms::LatLon const & finalPoint,
                       std::vector<std::string> const & expected, IRouterComponents & routerComponents);

std::shared_ptr<VehicleRouterComponents> CreateAllMapsComponents(VehicleType vehicleType,
                                                                 std::set<std::string> const & skipMaps);

IRouterComponents & GetVehicleComponents(VehicleType vehicleType);

TRouteResult CalculateRoute(IRouterComponents const & routerComponents, m2::PointD const & startPoint,
                            m2::PointD const & startDirection, m2::PointD const & finalPoint);

TRouteResult CalculateRoute(IRouterComponents const & routerComponents, Checkpoints const & checkpoints,
                            GuidesTracks && guides);

// Like CalculateRoute but keeps every alternative route (primary first), for alt-route testing.
TRoutesResult CalculateRoutes(IRouterComponents const & routerComponents, Checkpoints const & checkpoints);

// Builds the transit Place Page breakdown (TransitRouteInfo with per-leg steps and line numbers) for
// |route| via the real TransitRouteDisplay, reading the transit section through the components'
// DataSource — same path the app uses to render the route summary.
TransitRouteInfo GetTransitRouteInfo(IRouterComponents const & routerComponents, Route const & route);

// Geodesic length in meters of the route's pedestrian (walking) legs — segments without transit
// info. Useful to assert that a less-walking alternative actually walks less.
double GetWalkDistanceMeters(Route const & route);

void TestTurnCount(Route const & route, uint32_t expectedTurnCount);
void TestTurns(Route const & route, std::vector<CarDirection> const & expectedTurns);

/// Testing route length.
/// It is used for checking if routes have expected(sample) length.
/// A created route will pass the test iff
/// expectedRouteMeters - expectedRouteMeters * relativeError  <= route->GetDistance()
/// && expectedRouteMeters + expectedRouteMeters * relativeError >= route->GetDistance()
void TestRouteLength(Route const & route, double expectedRouteMeters, double relativeError = 0.01);
void TestRouteTime(Route const & route, double expectedRouteSeconds, double relativeError = 0.01);
void TestRoutePointsNumber(Route const & route, size_t expectedPointsNumber, double relativeError = 0.1);

void CalculateRouteAndTestRouteLength(IRouterComponents const & routerComponents, m2::PointD const & startPoint,
                                      m2::PointD const & startDirection, m2::PointD const & finalPoint,
                                      double expectedRouteMeters, double relativeError = 0.02);

void CalculateRouteAndTestRouteTime(IRouterComponents const & routerComponents, m2::PointD const & startPoint,
                                    m2::PointD const & startDirection, m2::PointD const & finalPoint,
                                    double expectedTimeSeconds, double relativeError = 0.07);

void CheckSubwayExistence(Route const & route);
void CheckSubwayAbsent(Route const & route);

class TestTurn
{
  friend TestTurn GetNthTurn(Route const & route, uint32_t turnNumber);

  m2::PointD const m_point;
  CarDirection const m_direction;
  turns::lanes::LanesInfo const m_lanes;
  uint32_t const m_roundAboutExitNum;
  bool const m_isValid;

  TestTurn() : m_point({0.0, 0.0}), m_direction(CarDirection::None), m_roundAboutExitNum(0), m_isValid(false) {}
  TestTurn(m2::PointD const & pnt, CarDirection direction, turns::lanes::LanesInfo lanes, uint32_t roundAboutExitNum)
    : m_point(pnt)
    , m_direction(direction)
    , m_lanes(std::move(lanes))
    , m_roundAboutExitNum(roundAboutExitNum)
    , m_isValid(true)
  {}

public:
  TestTurn const & TestValid() const;
  TestTurn const & TestNotValid() const;
  TestTurn const & TestPoint(m2::PointD const & expectedPoint, double inaccuracyMeters = 3.) const;
  TestTurn const & TestDirection(CarDirection expectedDirection) const;
  TestTurn const & TestOneOfDirections(std::set<CarDirection> const & expectedDirections) const;
  TestTurn const & TestLanes(turns::lanes::LanesInfo const & expectedLanes) const;
  TestTurn const & TestRoundAboutExitNum(uint32_t expectedRoundAboutExitNum) const;
};

/// Returns the requested turn, or an invalid TestTurn if the index is out of range.
/// An out-of-range index also asserts in debug builds.
TestTurn GetNthTurn(Route const & route, uint32_t turnNumber);

void TestCurrentStreetName(routing::Route const & route, std::string const & expectedStreetName);

void TestNextStreetName(routing::Route const & route, std::string const & expectedStreetName);

LocalCountryFile GetLocalCountryFileByCountryId(platform::CountryFile const & country);
}  // namespace integration
