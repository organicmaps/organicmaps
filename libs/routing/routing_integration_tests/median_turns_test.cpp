#include "testing/testing.hpp"

#include "routing/routing_integration_tests/routing_test_tools.hpp"

#include "routing/route.hpp"
#include "routing/routing_callbacks.hpp"

#include <vector>

namespace median_turns_test
{
using namespace routing;
using mercator::FromLatLon;
using turns::CarDirection;

// Reproduction tests for two bugs reported at divided-road (median) junctions where the
// median ends or begins and both carriageways are mapped as separate one-way ways:
//   1) A spurious turn instruction is given when the route continues straight through
//      such a junction.
//   2) A U-turn maneuver at the junction (southbound one-way -> northbound one-way,
//      directly connected at the merge node without an intermediate link road) is
//      announced as a left turn instead of a u-turn.
//
// Failure points:
//   P1: 43.465885, -111.98421  (S 25th East / Hitt Rd, ID), node at (43.4659011, -111.9842173)
//   P2: 43.587251, -116.393734 (S Meridian Rd / ID-69 @ W Davenport Dr, ID),
//       node at (43.5872871, -116.3937795)
//
// Test endpoints are placed mid-edge (not at vertices) to avoid route artifacts at
// incidental junctions where a one-way carriageway connects to the intersection node.

namespace
{
void TestRouteTurns(ms::LatLon const & from, ms::LatLon const & to, std::vector<CarDirection> const & expectedTurns)
{
  TRouteResult const routeResult = integration::CalculateRoute(integration::GetVehicleComponents(VehicleType::Car),
                                                               FromLatLon(from), {0., 0.}, FromLatLon(to));
  TEST_EQUAL(routeResult.second, RouterResultCode::NoError, ());
  integration::TestTurns(*routeResult.first, expectedTurns);
}
}  // namespace

// ---------------------------------------------------------------------------
// P2: S Meridian Rd / ID-69. North of the node: two parallel one-way primary ways
// (southbound 881410298 ends at the node, northbound 893414966 starts at it).
// South of the node: two-way 1041573410. West Davenport Drive branches off ~101 deg.
// ---------------------------------------------------------------------------

UNIT_TEST(UsIdaho_MeridianRd_Southbound_ThroughMedianEnd_TurnTest)
{
  // The route continues straight through the median-end junction: no turn instruction
  // is expected there.
  TestRouteTurns({43.5895095, -116.3938831}, {43.5864618, -116.3937915}, {});
}

UNIT_TEST(UsIdaho_MeridianRd_Northbound_ThroughMedianBegin_TurnTest)
{
  TestRouteTurns({43.5864618, -116.3937915}, {43.5880720, -116.3937063}, {});
}

// U-turn at the median end: start on the southbound one-way ~130 m north of the node,
// destination on the northbound one-way just past the merge point. The only legal path
// is south to the node, u-turn onto the northbound way. Expected: a single UTurnLeft.
UNIT_TEST(UsIdaho_MeridianRd_UTurnAtMedianEnd_Short_TurnTest)
{
  TestRouteTurns({43.5884542, -116.3938759}, {43.5880720, -116.3937063}, {CarDirection::UTurnLeft});
}

// Same maneuver but the destination is further north on the divided road, so more than
// one same-named segment follows the junction. The u-turn lookahead in CheckUTurnOnRoute
// must still classify it as a u-turn.
UNIT_TEST(UsIdaho_MeridianRd_UTurnAtMedianEnd_Long_TurnTest)
{
  TestRouteTurns({43.5884542, -116.3938759}, {43.5887218, -116.3937099}, {CarDirection::UTurnLeft});
}

// ---------------------------------------------------------------------------
// P1: S 25th East / Hitt Rd. North of the node: two parallel one-way secondary ways
// (southbound 1533872534 ends at the node, northbound 1533872533 starts at it).
// South of the node: two-way 386848826.
// ---------------------------------------------------------------------------

UNIT_TEST(UsIdaho_25thEast_Southbound_ThroughMedianEnd_TurnTest)
{
  TestRouteTurns({43.4664200, -111.9843600}, {43.4644147, -111.9841813}, {});
}

UNIT_TEST(UsIdaho_25thEast_Northbound_ThroughMedianBegin_TurnTest)
{
  TestRouteTurns({43.4644147, -111.9841813}, {43.4669000, -111.9841600}, {});
}

// U-turn at the median end on S 25th East: southbound one-way -> node -> northbound
// one-way. Expected: a single UTurnLeft.
UNIT_TEST(UsIdaho_25thEast_UTurnAtMedianEnd_TurnTest)
{
  TestRouteTurns({43.4664200, -111.9843600}, {43.4669000, -111.9841600}, {CarDirection::UTurnLeft});
}

}  // namespace median_turns_test
