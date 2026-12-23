#include "testing/testing.hpp"

#include "routing/road_access.hpp"
#include "routing/road_access_serialization.hpp"

#include "routing/routing_tests/index_graph_tools.hpp"

#include "platform/platform_tests_support/helpers.hpp"

#include "coding/reader.hpp"
#include "coding/writer.hpp"

#include <string>
#include <vector>

namespace road_access_test
{
using namespace routing;
using namespace routing_test;
using namespace platform::tests_support;
using namespace std;

using TestEdge = TestIndexGraphTopology::Edge;

void FillRoadAccessBySample_1(RoadAccess & roadAccess)
{
  RoadAccess::Ways const ways = {
      {1 /* featureId */, RoadAccess::Type::No},
      {2 /* featureId */, RoadAccess::Type::Private},
  };

  RoadAccess::Points const points = {
      {RoadPoint(3 /* featureId */, 0 /* pointId */), RoadAccess::Type::No},
      {RoadPoint(4 /* featureId */, 7 /* pointId */), RoadAccess::Type::Private},
  };

  roadAccess.SetAccess(ways, points);
}

void FillRoadAccessBySample_2(RoadAccess & roadAccess)
{
  RoadAccess::Ways const ways = {
      {1 /* featureId */, RoadAccess::Type::Private},
      {2 /* featureId */, RoadAccess::Type::Destination},
  };

  RoadAccess::Points const points = {
      {RoadPoint(3 /* featureId */, 10 /* pointId */), RoadAccess::Type::Destination},
      {RoadPoint(4 /* featureId */, 0 /* pointId */), RoadAccess::Type::No},
  };

  roadAccess.SetAccess(ways, points);
}

osmoh::OpeningHours ToOH(std::string const & s)
{
  osmoh::OpeningHours res(s);
  TEST(res.IsValid(), (s));
  return res;
}

void FillRoadAccessBySampleConditional_1(RoadAccess & roadAccess)
{
  RoadAccess::Conditional conditional_1;
  conditional_1.Insert(RoadAccess::Type::No, ToOH("Mo-Su"));
  conditional_1.Insert(RoadAccess::Type::Private, ToOH("10:00-18:00"));

  RoadAccess::Conditional conditional_2;
  conditional_2.Insert(RoadAccess::Type::Destination, ToOH("Mo-Fr 10:00-14:00"));

  RoadAccess::Conditional conditional_3;
  conditional_3.Insert(RoadAccess::Type::No, ToOH("Apr - May"));
  conditional_3.Insert(RoadAccess::Type::Destination, ToOH("09:00-13:00"));

  RoadAccess::Conditional conditional_4;
  conditional_4.Insert(RoadAccess::Type::Destination, ToOH("2010 - 2100"));

  RoadAccess::WayToAccessConditional wayToAccessConditional = {{1 /* featureId */, conditional_1},
                                                               {2 /* featureId */, conditional_2}};

  RoadAccess::PointToAccessConditional pointToAccessConditional = {
      {RoadPoint(3 /* featureId */, 0 /* pointId */), conditional_3},
      {RoadPoint(4 /* featureId */, 7 /* pointId */), conditional_4}};

  roadAccess.SetAccessConditional(std::move(wayToAccessConditional), std::move(pointToAccessConditional));
}

void FillRoadAccessBySampleConditional_2(RoadAccess & roadAccess)
{
  RoadAccess::Conditional conditional_1;
  conditional_1.Insert(RoadAccess::Type::Private, ToOH("Mo"));

  RoadAccess::Conditional conditional_2;
  conditional_2.Insert(RoadAccess::Type::No, ToOH("Apr-May 03:00-04:25"));
  conditional_2.Insert(RoadAccess::Type::Private, ToOH("Mo-Sa 12:00-13:00"));

  RoadAccess::Conditional conditional_3;
  conditional_3.Insert(RoadAccess::Type::Destination, ToOH("2010-2098"));

  RoadAccess::Conditional conditional_4;
  conditional_4.Insert(RoadAccess::Type::No, ToOH("Nov-Apr"));
  conditional_4.Insert(RoadAccess::Type::No, ToOH("19:00-21:00"));

  RoadAccess::WayToAccessConditional wayToAccessConditional = {{1 /* featureId */, conditional_1},
                                                               {2 /* featureId */, conditional_2}};

  RoadAccess::PointToAccessConditional pointToAccessConditional = {
      {RoadPoint(3 /* featureId */, 10 /* pointId */), conditional_3},
      {RoadPoint(4 /* featureId */, 2 /* pointId */), conditional_4}};

  roadAccess.SetAccessConditional(std::move(wayToAccessConditional), std::move(pointToAccessConditional));
}

class RoadAccessSerDesTest
{
public:
  void Serialize(RoadAccessSerializer::RoadAccessByVehicleType const & roadAccessAllTypes)
  {
    MemWriter writer(m_buffer);
    RoadAccessSerializer::Serialize(writer, roadAccessAllTypes);
  }

  void TestDeserialize(VehicleType vehicleType, RoadAccess const & answer)
  {
    RoadAccess deserializedRoadAccess;

    MemReader memReader(m_buffer.data(), m_buffer.size());
    ReaderSource<MemReader> src(memReader);
    RoadAccessSerializer::Deserialize(src, vehicleType, deserializedRoadAccess);
    TEST_EQUAL(answer, deserializedRoadAccess, ());
  }

  void ClearBuffer() { m_buffer.clear(); }

private:
  vector<uint8_t> m_buffer;
};

UNIT_TEST(RoadAccess_LookupWithoutConditional)
{
  using Type = RoadAccess::Type;
  RoadAccess access;
  auto const get = [&access](auto const & key) { return access.GetAccessWithoutConditional(key).first; };
  TEST_EQUAL(get(0u), Type::Yes, ());
  TEST_EQUAL(get(RoadPoint(0, 0)), Type::Yes, ());

  // Ids on both sides of a 64-bit word, several points of one feature.
  access.SetAccess({{130, Type::Private}, {0, Type::No}, {63, Type::Destination}, {64, Type::Private}},
                   {{{64, 9}, Type::No}, {{64, 0}, Type::Private}, {{64, 3}, Type::Destination}, {{2, 1}, Type::No}});
  TEST_EQUAL(get(0u), Type::No, ());
  TEST_EQUAL(get(1u), Type::Yes, ());
  TEST_EQUAL(get(63u), Type::Destination, ());
  TEST_EQUAL(get(64u), Type::Private, ());
  TEST_EQUAL(get(130u), Type::Private, ());
  TEST_EQUAL(get(131u), Type::Yes, ());
  TEST_EQUAL(get(100000u), Type::Yes, ());

  TEST_EQUAL(get(RoadPoint(2, 1)), Type::No, ());
  TEST_EQUAL(get(RoadPoint(2, 0)), Type::Yes, ());
  TEST_EQUAL(get(RoadPoint(63, 0)), Type::Yes, ());
  TEST_EQUAL(get(RoadPoint(64, 0)), Type::Private, ());
  TEST_EQUAL(get(RoadPoint(64, 3)), Type::Destination, ());
  TEST_EQUAL(get(RoadPoint(64, 4)), Type::Yes, ());
  TEST_EQUAL(get(RoadPoint(64, 9)), Type::No, ());
  TEST_EQUAL(get(RoadPoint(100000, 0)), Type::Yes, ());

  // The serializer and operator== use only these getters.
  TEST_EQUAL(access.GetWayToAccess(),
             (RoadAccess::Ways{{0, Type::No}, {63, Type::Destination}, {64, Type::Private}, {130, Type::Private}}), ());
  TEST_EQUAL(access.GetPointToAccess(),
             (RoadAccess::Points{
                 {{2, 1}, Type::No}, {{64, 0}, Type::Private}, {{64, 3}, Type::Destination}, {{64, 9}, Type::No}}),
             ());
}

UNIT_CLASS_TEST(RoadAccessSerDesTest, RoadAccess_Serdes)
{
  RoadAccessSerializer::RoadAccessByVehicleType roadAccessAllTypes;
  auto & roadAccessCar = roadAccessAllTypes[static_cast<size_t>(VehicleType::Car)];
  FillRoadAccessBySample_1(roadAccessCar);

  auto & roadAccessPedestrian = roadAccessAllTypes[static_cast<size_t>(VehicleType::Pedestrian)];
  FillRoadAccessBySample_2(roadAccessPedestrian);

  Serialize(roadAccessAllTypes);
  TestDeserialize(VehicleType::Car, roadAccessCar);
  TestDeserialize(VehicleType::Pedestrian, roadAccessPedestrian);
}

UNIT_CLASS_TEST(RoadAccessSerDesTest, RoadAccess_Serdes_Conditional_One_Vehicle)
{
  auto constexpr kVehicleTypeCount = static_cast<size_t>(VehicleType::Count);
  for (size_t vehicleTypeId = 0; vehicleTypeId < kVehicleTypeCount; ++vehicleTypeId)
  {
    RoadAccessSerializer::RoadAccessByVehicleType roadAccessAllTypes;
    auto & roadAccess = roadAccessAllTypes[vehicleTypeId];
    FillRoadAccessBySampleConditional_1(roadAccess);

    Serialize(roadAccessAllTypes);
    TestDeserialize(static_cast<VehicleType>(vehicleTypeId), roadAccess);
    ClearBuffer();
  }
}

UNIT_CLASS_TEST(RoadAccessSerDesTest, RoadAccess_Serdes_Conditional_Several_Vehicles)
{
  RoadAccessSerializer::RoadAccessByVehicleType roadAccessAllTypes;
  auto & roadAccessCar = roadAccessAllTypes[static_cast<size_t>(VehicleType::Car)];
  FillRoadAccessBySampleConditional_1(roadAccessCar);

  auto & roadAccessPedestrian = roadAccessAllTypes[static_cast<size_t>(VehicleType::Pedestrian)];
  FillRoadAccessBySampleConditional_2(roadAccessPedestrian);

  Serialize(roadAccessAllTypes);
  TestDeserialize(VehicleType::Car, roadAccessCar);
  TestDeserialize(VehicleType::Pedestrian, roadAccessPedestrian);
}

UNIT_CLASS_TEST(RoadAccessSerDesTest, RoadAccess_Serdes_Conditional_Mixed_Several_Vehicles)
{
  RoadAccessSerializer::RoadAccessByVehicleType roadAccessAllTypes;
  auto & roadAccessCar = roadAccessAllTypes[static_cast<size_t>(VehicleType::Car)];
  FillRoadAccessBySampleConditional_1(roadAccessCar);
  FillRoadAccessBySample_1(roadAccessCar);

  auto & roadAccessPedestrian = roadAccessAllTypes[static_cast<size_t>(VehicleType::Pedestrian)];
  FillRoadAccessBySampleConditional_2(roadAccessPedestrian);
  FillRoadAccessBySample_2(roadAccessPedestrian);

  Serialize(roadAccessAllTypes);
  TestDeserialize(VehicleType::Car, roadAccessCar);
  TestDeserialize(VehicleType::Pedestrian, roadAccessPedestrian);
}

UNIT_TEST(RoadAccess_WayBlocked)
{
  // Add edges to the graph in the following format: (from, to, weight).
  // Block edges in the following format: (from, to).

  uint32_t const numVertices = 4;
  TestIndexGraphTopology graph(numVertices);

  graph.AddDirectedEdge(0, 1, 1.0);
  graph.AddDirectedEdge(1, 2, 1.0);
  graph.AddDirectedEdge(2, 3, 1.0);

  double const expectedWeight = 0.0;
  vector<TestEdge> const expectedEdges = {};

  graph.SetEdgeAccess(1, 2, RoadAccess::Type::No);

  TestTopologyGraph(graph, 0, 3, false /* pathFound */, expectedWeight, expectedEdges);
}

UNIT_TEST(RoadAccess_WayBlocking)
{
  uint32_t const numVertices = 6;
  TestIndexGraphTopology graph(numVertices);

  graph.AddDirectedEdge(0, 1, 1.0);
  graph.AddDirectedEdge(1, 2, 1.0);
  graph.AddDirectedEdge(2, 5, 1.0);
  graph.AddDirectedEdge(0, 3, 1.0);
  graph.AddDirectedEdge(3, 4, 2.0);
  graph.AddDirectedEdge(4, 5, 1.0);

  double expectedWeight;
  vector<TestEdge> expectedEdges;

  expectedWeight = 3.0;
  expectedEdges = {{0, 1}, {1, 2}, {2, 5}};
  TestTopologyGraph(graph, 0, 5, true /* pathFound */, expectedWeight, expectedEdges);

  // Test avoid access=private while we have route with RoadAccess::Type::Yes.
  graph.SetEdgeAccess(1, 2, RoadAccess::Type::Private);
  expectedWeight = 4.0;
  expectedEdges = {{0, 3}, {3, 4}, {4, 5}};
  TestTopologyGraph(graph, 0, 5, true /* pathFound */, expectedWeight, expectedEdges);

  // Test avoid access=destination while we have route with RoadAccess::Type::Yes.
  graph.SetEdgeAccess(1, 2, RoadAccess::Type::Destination);
  TestTopologyGraph(graph, 0, 5, true /* pathFound */, expectedWeight, expectedEdges);

  // Test avoid access=no while we have route with RoadAccess::Type::Yes.
  graph.SetEdgeAccess(1, 2, RoadAccess::Type::No);
  TestTopologyGraph(graph, 0, 5, true /* pathFound */, expectedWeight, expectedEdges);

  // Test it's possible to build the route because private usage restriction is not strict:
  // we use minimal possible number of access=yes/access={private, destination} crossing
  // but allow to use private/destination if there is no other way.
  graph.SetEdgeAccess(3, 4, RoadAccess::Type::Private);
  TestTopologyGraph(graph, 0, 5, true /* pathFound */, expectedWeight, expectedEdges);

  // Test we have the same behaviour for access=destination.
  graph.SetEdgeAccess(3, 4, RoadAccess::Type::Destination);
  TestTopologyGraph(graph, 0, 5, true /* pathFound */, expectedWeight, expectedEdges);

  // Test we have strict restriction for access=no and can not build route.
  graph.SetEdgeAccess(3, 4, RoadAccess::Type::No);
  TestTopologyGraph(graph, 0, 5, false /* pathFound */, expectedWeight, expectedEdges);
}

UNIT_TEST(RoadAccess_BarrierBypassing)
{
  uint32_t const numVertices = 6;
  TestIndexGraphTopology graph(numVertices);

  // An edge from the barrier is before the edge to it: the access must be set for both.
  graph.AddDirectedEdge(1, 2, 1.0);
  graph.AddDirectedEdge(0, 1, 1.0);
  graph.AddDirectedEdge(2, 5, 1.0);
  graph.AddDirectedEdge(0, 3, 1.0);
  graph.AddDirectedEdge(3, 4, 2.0);
  graph.AddDirectedEdge(4, 5, 1.0);

  double expectedWeight;
  vector<TestEdge> expectedEdges;

  expectedWeight = 3.0;
  expectedEdges = {{0, 1}, {1, 2}, {2, 5}};
  TestTopologyGraph(graph, 0, 5, true /* pathFound */, expectedWeight, expectedEdges);

  // Test avoid access=private while we have route with RoadAccess::Type::Yes.
  graph.SetVertexAccess(1, RoadAccess::Type::Private);
  expectedWeight = 4.0;
  expectedEdges = {{0, 3}, {3, 4}, {4, 5}};
  TestTopologyGraph(graph, 0, 5, true /* pathFound */, expectedWeight, expectedEdges);

  // Test avoid access=destination while we have route with RoadAccess::Type::Yes.
  graph.SetVertexAccess(1, RoadAccess::Type::Destination);
  TestTopologyGraph(graph, 0, 5, true /* pathFound */, expectedWeight, expectedEdges);

  // Test avoid access=no while we have route with RoadAccess::Type::Yes.
  TEST_EQUAL(graph.GetIngoingEdges(1, 2), (vector<TestEdge>{{0, 1}}), ());
  graph.SetVertexAccess(1, RoadAccess::Type::No);
  TestTopologyGraph(graph, 0, 5, true /* pathFound */, expectedWeight, expectedEdges);
  TEST_EQUAL(graph.GetIngoingEdges(1, 2), vector<TestEdge>(), ());

  // Test it's possible to build the route because private usage restriction is not strict:
  // we use minimal possible number of access=yes/access={private, destination} crossing
  // but allow to use private/destination if there is no other way.
  graph.SetVertexAccess(3, RoadAccess::Type::Private);
  TestTopologyGraph(graph, 0, 5, true /* pathFound */, expectedWeight, expectedEdges);

  // Test we have the same behaviour for access=destination.
  graph.SetVertexAccess(3, RoadAccess::Type::Destination);
  TestTopologyGraph(graph, 0, 5, true /* pathFound */, expectedWeight, expectedEdges);

  // Test we have strict restriction for access=no and can not build route.
  graph.SetVertexAccess(3, RoadAccess::Type::No);
  TestTopologyGraph(graph, 0, 5, false /* pathFound */, expectedWeight, expectedEdges);
}

UNIT_TEST(RoadAccess_EqualPenaltyAndTime)
{
  // Two ways to 3 -> 4 of the same integrated weight: 3 seconds with a private gate and 7203 seconds.
  // The weights are equal for operator<, but not for operator==.
  TestIndexGraphTopology graph(5 /* numVertices */);
  graph.AddDirectedEdge(0, 1, 1.0);
  graph.AddDirectedEdge(1, 3, 1.0);
  graph.AddDirectedEdge(0, 2, 2.0);
  graph.AddDirectedEdge(2, 3, RouteWeight::s_AccessPenaltyS);
  graph.AddDirectedEdge(3, 4, 1.0);
  graph.SetVertexAccess(1, RoadAccess::Type::Private);

  // The first found way stays.
  TestTopologyGraph(graph, 0 /* from */, 4 /* to */, true /* pathFound */, 3.0, {{0, 1}, {1, 3}, {3, 4}});
}

UNIT_TEST(RoadAccess_WayBlockedConditional)
{
  uint32_t const numVertices = 4;
  TestIndexGraphTopology graph(numVertices);

  graph.AddDirectedEdge(0, 1, 1.0);
  graph.AddDirectedEdge(1, 2, 1.0);
  graph.AddDirectedEdge(2, 3, 1.0);

  double expectedWeight = 3.0;
  vector<TestEdge> expectedEdges = {{0, 1}, {1, 2}, {2, 3}};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, true /* pathFound */, expectedWeight, expectedEdges);

  graph.SetEdgeAccessConditional(1, 2, RoadAccess::Type::No, "Jan - Jul");

  auto const april = []() { return GetUnixtimeByDate(2020, Month::Apr, 1, 12 /* hh */, 00 /* mm */); };

  graph.SetCurrentTimeGetter(april);
  expectedWeight = 0;
  expectedEdges = {};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, false /* pathFound */, expectedWeight, expectedEdges);

  auto const november = []() { return GetUnixtimeByDate(2020, Month::Nov, 1, 12 /* hh */, 00 /* mm */); };

  graph.SetCurrentTimeGetter(november);
  expectedWeight = 3.0;
  expectedEdges = {{0, 1}, {1, 2}, {2, 3}};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, true /* pathFound */, expectedWeight, expectedEdges);
}

UNIT_TEST(RoadAccess_PointBlockedConditional)
{
  uint32_t const numVertices = 4;
  TestIndexGraphTopology graph(numVertices);

  // An edge from the blocked point is before the edge to it: the access must be set for both.
  graph.AddDirectedEdge(1, 2, 1.0);
  graph.AddDirectedEdge(0, 1, 1.0);
  graph.AddDirectedEdge(2, 3, 1.0);

  double expectedWeight = 3.0;
  vector<TestEdge> expectedEdges = {{0, 1}, {1, 2}, {2, 3}};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, true /* pathFound */, expectedWeight, expectedEdges);

  graph.SetVertexAccessConditional(1, RoadAccess::Type::No, "Jan - Jul");

  auto const april = []() { return GetUnixtimeByDate(2020, Month::Apr, 1, 12 /* hh */, 00 /* mm */); };

  graph.SetCurrentTimeGetter(april);
  expectedWeight = 0;
  expectedEdges = {};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, false /* pathFound */, expectedWeight, expectedEdges);
  TEST_EQUAL(graph.GetIngoingEdges(1, 2), vector<TestEdge>(), ());

  auto const november = []() { return GetUnixtimeByDate(2020, Month::Nov, 1, 12 /* hh */, 00 /* mm */); };

  graph.SetCurrentTimeGetter(november);
  expectedWeight = 3.0;
  expectedEdges = {{0, 1}, {1, 2}, {2, 3}};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, true /* pathFound */, expectedWeight, expectedEdges);
  TEST_EQUAL(graph.GetIngoingEdges(1, 2), (vector<TestEdge>{{0, 1}}), ());
}

UNIT_TEST(RoadAccess_SeveralEdgesAtBarrier)
{
  // Two edges to the barrier and two edges from it, the second ones are checked.
  TestIndexGraphTopology graph(5 /* numVertices */);
  graph.AddDirectedEdge(0, 1, 1.0);
  graph.AddDirectedEdge(1, 2, 1.0);
  graph.AddDirectedEdge(3, 1, 1.0);
  graph.AddDirectedEdge(1, 4, 1.0);

  graph.SetVertexAccess(1, RoadAccess::Type::No);
  TestTopologyGraph(graph, 3 /* from */, 4 /* to */, false /* pathFound */, 0.0, {});
  TEST_EQUAL(graph.GetIngoingEdges(1, 4), vector<TestEdge>(), ());

  graph.SetVertexAccessConditional(1, RoadAccess::Type::Yes, "24/7");
  TestTopologyGraph(graph, 3 /* from */, 4 /* to */, true /* pathFound */, 2.0, {{3, 1}, {1, 4}});
  TEST_EQUAL(graph.GetIngoingEdges(1, 4).size(), 2, ());
}

UNIT_TEST(RoadAccess_WayBlockedAvoidConditional)
{
  uint32_t const numVertices = 4;
  TestIndexGraphTopology graph(numVertices);

  graph.AddDirectedEdge(0, 1, 1.0);
  graph.AddDirectedEdge(0, 2, 10.0);
  graph.AddDirectedEdge(1, 3, 1.0);
  graph.AddDirectedEdge(2, 3, 10.0);

  double expectedWeight = 2.0;
  vector<TestEdge> expectedEdges = {{0, 1}, {1, 3}};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, true /* pathFound */, expectedWeight, expectedEdges);

  graph.SetEdgeAccessConditional(0, 1, RoadAccess::Type::No, "Mo-Fr 10:00 - 19:00");

  auto const mondayAlmostTenHours = []()
  { return GetUnixtimeByWeekday(2020, Month::Apr, Weekday::Monday, 9 /* hh */, 50 /* mm */); };

  // In this time we probably will able to pass 0->1 edge, but we are not sure, so we should avoid
  // such edges.
  graph.SetCurrentTimeGetter(mondayAlmostTenHours);
  expectedWeight = 20.0;
  expectedEdges = {{0, 2}, {2, 3}};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, true /* pathFound */, expectedWeight, expectedEdges);

  graph.SetEdgeAccess(0, 2, RoadAccess::Type::No);

  // But if this is the only path (we blocked 0->2 above), we should pass edge 0->1 anyway.
  graph.SetCurrentTimeGetter(mondayAlmostTenHours);
  expectedWeight = 2.0;
  expectedEdges = {{0, 1}, {1, 3}};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, true /* pathFound */, expectedWeight, expectedEdges);

  auto const mondayTwelveHours = []()
  { return GetUnixtimeByWeekday(2020, Month::Apr, Weekday::Monday, 12 /* hh */, 00 /* mm */); };

  // But if we sure that in this time edge: 0->1 will be blocked, we definitely should not pass
  // 0->1. In this case no way will be found.
  graph.SetCurrentTimeGetter(mondayTwelveHours);
  expectedWeight = 0.0;
  expectedEdges = {};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, false /* pathFound */, expectedWeight, expectedEdges);
}

UNIT_TEST(RoadAccess_PointBlockedAvoidConditional)
{
  uint32_t const numVertices = 4;
  TestIndexGraphTopology graph(numVertices);

  graph.AddDirectedEdge(0, 1, 1.0);
  graph.AddDirectedEdge(0, 2, 10.0);
  graph.AddDirectedEdge(1, 3, 1.0);
  graph.AddDirectedEdge(2, 3, 10.0);

  double expectedWeight = 2.0;
  vector<TestEdge> expectedEdges = {{0, 1}, {1, 3}};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, true /* pathFound */, expectedWeight, expectedEdges);

  graph.SetVertexAccessConditional(1, RoadAccess::Type::No, "Mo-Fr 10:00 - 19:00");

  auto const mondayAlmostTenHours = []()
  { return GetUnixtimeByWeekday(2020, Month::Apr, Weekday::Monday, 9 /* hh */, 50 /* mm */); };

  // In this time we probably will able to pass vertex: 1, but we are not sure, so we should avoid
  // such edges.
  graph.SetCurrentTimeGetter(mondayAlmostTenHours);
  expectedWeight = 20.0;
  expectedEdges = {{0, 2}, {2, 3}};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, true /* pathFound */, expectedWeight, expectedEdges);

  graph.SetEdgeAccess(0, 2, RoadAccess::Type::No);

  // But if this is the only path (we blocked 0->2 above), we should pass through vertex: 1 anyway.
  graph.SetCurrentTimeGetter(mondayAlmostTenHours);
  expectedWeight = 2.0;
  expectedEdges = {{0, 1}, {1, 3}};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, true /* pathFound */, expectedWeight, expectedEdges);

  auto const mondayTwelveHours = []()
  { return GetUnixtimeByWeekday(2020, Month::Apr, Weekday::Monday, 12 /* hh */, 00 /* mm */); };

  // But if we sure that in this time vertex: 1 will be blocked, we definitely should not pass
  // through vertex: 1. In this case no way will be found.
  graph.SetCurrentTimeGetter(mondayTwelveHours);
  expectedWeight = 0.0;
  expectedEdges = {};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, false /* pathFound */, expectedWeight, expectedEdges);
}

UNIT_TEST(RoadAccess_WayBlockedConditional_Yes_No)
{
  uint32_t const numVertices = 4;
  TestIndexGraphTopology graph(numVertices);

  graph.AddDirectedEdge(0, 1, 1.0);
  graph.AddDirectedEdge(1, 2, 1.0);
  graph.AddDirectedEdge(2, 3, 1.0);

  double expectedWeight = 3.0;
  vector<TestEdge> expectedEdges = {{0, 1}, {1, 2}, {2, 3}};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, true /* pathFound */, expectedWeight, expectedEdges);

  graph.SetEdgeAccessConditional(1, 2, RoadAccess::Type::No, "Mo-Fr");
  graph.SetEdgeAccessConditional(1, 2, RoadAccess::Type::Yes, "Sa-Su");

  auto const tuesday = []()
  { return GetUnixtimeByWeekday(2020, Month::Apr, Weekday::Tuesday, 10 /* hh */, 00 /* mm */); };

  // Way is blocked from Monday to Friday
  graph.SetCurrentTimeGetter(tuesday);
  expectedWeight = 0;
  expectedEdges = {};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, false /* pathFound */, expectedWeight, expectedEdges);

  auto const saturday = []()
  { return GetUnixtimeByWeekday(2020, Month::Nov, Weekday::Saturday, 10 /* hh */, 00 /* mm */); };

  // And open from Saturday to Sunday, the condition is stronger than the access without conditions.
  graph.SetEdgeAccess(1, 2, RoadAccess::Type::No);
  graph.SetCurrentTimeGetter(saturday);
  expectedWeight = 3.0;
  expectedEdges = {{0, 1}, {1, 2}, {2, 3}};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, true /* pathFound */, expectedWeight, expectedEdges);
}

UNIT_TEST(RoadAccess_PointBlockedConditional_Yes_No)
{
  uint32_t const numVertices = 4;
  TestIndexGraphTopology graph(numVertices);

  graph.AddDirectedEdge(0, 1, 1.0);
  graph.AddDirectedEdge(1, 2, 1.0);
  graph.AddDirectedEdge(2, 3, 1.0);

  double expectedWeight = 3.0;
  vector<TestEdge> expectedEdges = {{0, 1}, {1, 2}, {2, 3}};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, true /* pathFound */, expectedWeight, expectedEdges);

  graph.SetVertexAccessConditional(1, RoadAccess::Type::No, "Mo-Fr");
  graph.SetVertexAccessConditional(1, RoadAccess::Type::Yes, "Sa-Su");

  auto const tuesday = []()
  { return GetUnixtimeByWeekday(2020, Month::Apr, Weekday::Tuesday, 10 /* hh */, 00 /* mm */); };

  // Way is blocked from Monday to Friday
  graph.SetCurrentTimeGetter(tuesday);
  expectedWeight = 0;
  expectedEdges = {};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, false /* pathFound */, expectedWeight, expectedEdges);

  auto const saturday = []()
  { return GetUnixtimeByWeekday(2020, Month::Nov, Weekday::Saturday, 10 /* hh */, 00 /* mm */); };

  // And open from Saturday to Sunday, the condition is stronger than the access without conditions.
  graph.SetVertexAccess(1, RoadAccess::Type::No);
  graph.SetCurrentTimeGetter(saturday);
  expectedWeight = 3.0;
  expectedEdges = {{0, 1}, {1, 2}, {2, 3}};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, true /* pathFound */, expectedWeight, expectedEdges);
}

UNIT_TEST(RoadAccess_WayBlockedAvoidPrivateConditional)
{
  uint32_t const numVertices = 4;
  TestIndexGraphTopology graph(numVertices);

  graph.AddDirectedEdge(0, 1, 1.0);
  graph.AddDirectedEdge(0, 2, 10.0);
  graph.AddDirectedEdge(1, 3, 1.0);
  graph.AddDirectedEdge(2, 3, 10.0);

  double expectedWeight = 2.0;
  vector<TestEdge> expectedEdges = {{0, 1}, {1, 3}};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, true /* pathFound */, expectedWeight, expectedEdges);

  graph.SetEdgeAccessConditional(0, 1, RoadAccess::Type::Private, "Mo-Fr 19:00 - 23:00");

  auto const mondayAlmostTwentyHalfHours = []()
  { return GetUnixtimeByWeekday(2020, Month::Apr, Weekday::Monday, 20 /* hh */, 30 /* mm */); };

  // We should avoid ways with private accesses. At 20:30 edge: 0->1 definitely has private access,
  // thus the answer is: 0->2->3.
  graph.SetCurrentTimeGetter(mondayAlmostTwentyHalfHours);
  expectedWeight = 20.0;
  expectedEdges = {{0, 2}, {2, 3}};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, true /* pathFound */, expectedWeight, expectedEdges);

  graph.SetEdgeAccess(0, 2, RoadAccess::Type::No);

  // But if this is the only path (we blocked 0->2 above), we should pass through edge: 0->1 anyway.
  graph.SetCurrentTimeGetter(mondayAlmostTwentyHalfHours);
  expectedWeight = 2.0;
  expectedEdges = {{0, 1}, {1, 3}};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, true /* pathFound */, expectedWeight, expectedEdges);
}

UNIT_TEST(RoadAccess_WayBlockedAlwaysNoExceptMonday)
{
  uint32_t const numVertices = 4;
  TestIndexGraphTopology graph(numVertices);

  graph.AddDirectedEdge(0, 1, 1.0);
  graph.AddDirectedEdge(1, 2, 1.0);
  graph.AddDirectedEdge(2, 3, 1.0);

  double expectedWeight = 3.0;
  vector<TestEdge> expectedEdges = {{0, 1}, {1, 2}, {2, 3}};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, true /* pathFound */, expectedWeight, expectedEdges);

  // Always access no for edge: 1->2.
  graph.SetEdgeAccess(1, 2, RoadAccess::Type::No);
  expectedWeight = 0;
  expectedEdges = {};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, false /* pathFound */, expectedWeight, expectedEdges);

  // Except Monday, access yes in this day.
  graph.SetEdgeAccessConditional(1, 2, RoadAccess::Type::Yes, "Mo");

  auto const monday = []()
  { return GetUnixtimeByWeekday(2020, Month::Apr, Weekday::Monday, 10 /* hh */, 00 /* mm */); };

  graph.SetCurrentTimeGetter(monday);
  expectedWeight = 3.0;
  expectedEdges = {{0, 1}, {1, 2}, {2, 3}};
  TestTopologyGraph(graph, 0 /* from */, 3 /* to */, true /* pathFound */, expectedWeight, expectedEdges);
}

UNIT_TEST(RoadAccess_WayBlockedWhenStartButOpenWhenReach)
{
  uint32_t const numVertices = 7;
  TestIndexGraphTopology graph(numVertices);

  graph.AddDirectedEdge(0, 1, 1.0);
  graph.AddDirectedEdge(1, 2, 1.0);
  graph.AddDirectedEdge(2, 3, 10800.0);
  graph.AddDirectedEdge(3, 4, 1.0);
  graph.AddDirectedEdge(4, 5, 1.0);

  // Alternative way from |3| to |5|.
  graph.AddDirectedEdge(3, 6, 1000.0);
  graph.AddDirectedEdge(6, 5, 1000.0);

  double expectedWeight = 10804.0;
  vector<TestEdge> expectedEdges = {{0, 1}, {1, 2}, {2, 3}, {3, 4}, {4, 5}};
  TestTopologyGraph(graph, 0 /* from */, 5 /* to */, true /* pathFound */, expectedWeight, expectedEdges);

  auto const startAt_11_50 = []()
  { return GetUnixtimeByWeekday(2020, Month::Apr, Weekday::Monday, 11 /* hh */, 50 /* mm */); };

  graph.SetCurrentTimeGetter(startAt_11_50);
  // When we will be at |3|, current time should be:
  // 11:50:00 + (0, 1) weight + (1, 2) weight + (2, 3) weight == 14:50:02, so we should ignore
  // access: (3, 4).
  graph.SetEdgeAccessConditional(3, 4, RoadAccess::Type::No, "10:00 - 13:00");
  expectedWeight = 10804.0;
  expectedEdges = {{0, 1}, {1, 2}, {2, 3}, {3, 4}, {4, 5}};
  TestTopologyGraph(graph, 0 /* from */, 5 /* to */, true /* pathFound */, expectedWeight, expectedEdges);

  auto const startAt_10_50 = []()
  { return GetUnixtimeByWeekday(2020, Month::Apr, Weekday::Monday, 10 /* hh */, 50 /* mm */); };

  graph.SetCurrentTimeGetter(startAt_10_50);
  // When we will be at |3|, current time should be:
  // 10:50:00 + (0, 1) weight + (1, 2) weight + (2, 3) weight == 13:50:02. The road is open then, but an hour
  // earlier it is still closed. So we are not sure and should choose the alternative way.
  expectedWeight = 12802.0;
  expectedEdges = {{0, 1}, {1, 2}, {2, 3}, {3, 6}, {6, 5}};
  TestTopologyGraph(graph, 0 /* from */, 5 /* to */, true /* pathFound */, expectedWeight, expectedEdges);

  // Block alternative way.
  graph.SetEdgeAccess(3, 6, RoadAccess::Type::No);
  // We are still not sure that (3, 4) is open, but the alternative way is blocked, so we should choose (3, 4).
  expectedWeight = 10804.0;
  expectedEdges = {{0, 1}, {1, 2}, {2, 3}, {3, 4}, {4, 5}};
  TestTopologyGraph(graph, 0 /* from */, 5 /* to */, true /* pathFound */, expectedWeight, expectedEdges);

  auto const startAt_8_00 = []()
  { return GetUnixtimeByWeekday(2020, Month::Apr, Weekday::Monday, 8 /* hh */, 00 /* mm */); };

  graph.SetCurrentTimeGetter(startAt_8_00);
  // If we start at 8:00:00 we will arrive at |3| at:
  // 8:00:00 + (0, 1) weight + (1, 2) weight + (2, 3) weight == 11:00:02
  // This is deep inside the 10:00-13:00 window, so the whole confidence
  // interval (arrival +/- 1h) stays strictly inside it and (3, 4) is surely
  // closed. The closing minute is exclusive: an interval endpoint landing on
  // 13:00 would already count as open and degrade the answer to Maybe. Since
  // the alternative way is also blocked, no way should be found.
  expectedWeight = 0.0;
  expectedEdges = {};
  TestTopologyGraph(graph, 0 /* from */, 5 /* to */, false /* pathFound */, expectedWeight, expectedEdges);
}
}  // namespace road_access_test
