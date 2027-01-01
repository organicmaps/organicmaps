#include "testing/testing.hpp"

#include "generator/generator_tests_support/test_generator.hpp"
#include "generator/restriction_generator.hpp"

#include "routing/index_graph.hpp"
#include "routing/segment.hpp"

#include "platform/platform_tests_support/scoped_file.hpp"

#include "geometry/latlon.hpp"

#include <cstdint>
#include <memory>
#include <string>

namespace turn_restrictions_tests
{
using namespace routing;

ms::LatLon constexpr kWest(50.0, 8.0);
ms::LatLon constexpr kEast(50.0, 8.002);

// Generates a map and checks the turns of its car graph.
class TurnsChecker
{
public:
  explicit TurnsChecker(std::string const & osmData)
  {
    std::string const country = "Turns";
    platform::tests_support::ScopedFile const osmFile("turn_restrictions.osm",
                                                      "<osm version=\"0.6\">" + osmData + "</osm>");

    m_generator.BuildFB(osmFile.GetFullPath(), country);
    m_generator.BuildFeatures(country);
    m_generator.BuildRouting(country, "Germany");

    m_ways = m_generator.LoadFID2OsmID(country);
    m_graph = routing_builder::CreateIndexGraph(m_generator.GetMwmPath(country), country,
                                                [](std::string const &) { return std::string(); });
  }

  // The same ways mean a U-turn.
  bool CanTurn(uint64_t fromWay, uint64_t toWay, ms::LatLon const & node) const
  {
    bool isNodeFound = false, canTurn = false;
    m_graph->ForEachRoad([&](uint32_t featureId, RoadJointIds const &)
    {
      if (GetWay(featureId) != fromWay)
        return;

      uint32_t const lastSegment = m_graph->GetRoadGeometry(featureId).GetPointsCount() - 2;
      for (Segment const & from : {Segment(0 /* mwmId */, featureId, 0 /* segmentIdx */, false /* forward */),
                                   Segment(0 /* mwmId */, featureId, lastSegment, true /* forward */)})
      {
        if (!m_graph->GetPoint(from, true /* front */).EqualDxDy(node, 1.0E-4))
          continue;

        isNodeFound = true;
        IndexGraph::SegmentEdgeListT edges;
        m_graph->GetEdgeList(from, true /* isOutgoing */, false /* useRoutingOptions */, edges);
        for (auto const & e : edges)
          canTurn |= GetWay(e.GetTarget().GetFeatureId()) == toWay;
      }
    });

    TEST(isNodeFound, (fromWay, node));
    return canTurn;
  }

private:
  uint64_t GetWay(uint32_t featureId) const { return m_ways.at(featureId).GetSerialId(); }

  generator::tests_support::TestRawGenerator m_generator;
  FeatureIdToOsmId m_ways;
  std::unique_ptr<IndexGraph> m_graph;
};

std::string MakeRestriction(std::string const & type, uint64_t from, std::string const & via, uint64_t to)
{
  static uint64_t id = 1000;
  return "<relation id=\"" + std::to_string(++id) + "\"><member type=\"way\" ref=\"" + std::to_string(from) +
         "\" role=\"from\"/><member " + via + " role=\"via\"/><member type=\"way\" ref=\"" + std::to_string(to) +
         "\" role=\"to\"/><tag k=\"type\" v=\"restriction\"/><tag k=\"restriction\" v=\"" + type + "\"/></relation>";
}

//          *--W2--*
//         ╱        ╲
// *--W3--*----W1----*--W4--*
//       West       East
std::string MakeCrescent(bool isW2FromWest = true)
{
  std::string const w2Nodes = isW2FromWest ? R"(<nd ref="101"/><nd ref="103"/><nd ref="102"/>)"
                                           : R"(<nd ref="102"/><nd ref="103"/><nd ref="101"/>)";
  return R"(
    <node id="101" lat="50.0" lon="8.0"/>
    <node id="102" lat="50.0" lon="8.002"/>
    <node id="103" lat="50.001" lon="8.001"/>
    <node id="104" lat="50.0" lon="7.999"/>
    <node id="105" lat="50.0" lon="8.003"/>
    <way id="1"><nd ref="101"/><nd ref="102"/><tag k="highway" v="secondary"/></way>
    <way id="3"><nd ref="101"/><nd ref="104"/><tag k="highway" v="secondary"/></way>
    <way id="4"><nd ref="102"/><nd ref="105"/><tag k="highway" v="secondary"/></way>
    <way id="2">)" +
         w2Nodes + R"(<tag k="highway" v="secondary"/></way>)";
}

// https://github.com/organicmaps/organicmaps/issues/14692
UNIT_TEST(TurnRestrictions_NoUTurnWithoutOtherRestrictions)
{
  TurnsChecker const checker(MakeCrescent() + MakeRestriction("no_u_turn", 1, R"(type="node" ref="101")", 1));

  TEST(!checker.CanTurn(1, 1, kWest), ());
  TEST(checker.CanTurn(1, 1, kEast), ());
}

// https://github.com/organicmaps/organicmaps/issues/14689
UNIT_TEST(TurnRestrictions_OnlyBansUTurn)
{
  TurnsChecker const checker(MakeCrescent() + MakeRestriction("only_straight_on", 1, R"(type="node" ref="102")", 4));

  TEST(checker.CanTurn(1, 4, kEast), ());
  TEST(!checker.CanTurn(1, 2, kEast), ());
  TEST(!checker.CanTurn(1, 1, kEast), ());

  TEST(checker.CanTurn(1, 1, kWest), ());
  TEST(checker.CanTurn(4, 4, kEast), ());
}

// https://github.com/organicmaps/organicmaps/issues/14691
UNIT_TEST(TurnRestrictions_OnlyForRoadsWithTwoCommonEnds)
{
  for (bool const isW2FromWest : {true, false})
  {
    std::string const osmData = MakeCrescent(isW2FromWest);

    {
      TurnsChecker const checker(osmData + MakeRestriction("only_left_turn", 1, R"(type="node" ref="102")", 2));

      TEST(checker.CanTurn(1, 2, kEast), (isW2FromWest));
      TEST(!checker.CanTurn(1, 4, kEast), (isW2FromWest));
      TEST(!checker.CanTurn(1, 1, kEast), (isW2FromWest));

      TEST(checker.CanTurn(1, 2, kWest), (isW2FromWest));
      TEST(checker.CanTurn(1, 3, kWest), (isW2FromWest));
      TEST(checker.CanTurn(1, 1, kWest), (isW2FromWest));
    }

    {
      TurnsChecker const checker(osmData + MakeRestriction("only_right_turn", 1, R"(type="node" ref="101")", 2));

      TEST(checker.CanTurn(1, 2, kWest), (isW2FromWest));
      TEST(!checker.CanTurn(1, 3, kWest), (isW2FromWest));
      TEST(!checker.CanTurn(1, 1, kWest), (isW2FromWest));

      TEST(checker.CanTurn(1, 2, kEast), (isW2FromWest));
      TEST(checker.CanTurn(1, 4, kEast), (isW2FromWest));
      TEST(checker.CanTurn(1, 1, kEast), (isW2FromWest));
    }
  }
}
}  // namespace turn_restrictions_tests
