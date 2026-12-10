#include "testing/testing.hpp"

#include "routing/lanes/lanes_collapse.hpp"

namespace routing::turns::lanes::test
{
namespace
{
LaneInfo Plain(LaneWays ways)
{
  return {ways, LaneWay::None};
}

LaneInfo Recommended(LaneWay way)
{
  return {{way}, way};
}

LaneInfo Collapsed(LaneWays ways, std::uint16_t count)
{
  return {ways, LaneWay::None, count};
}

void Append(LanesInfo & lanes, LaneInfo const & lane, size_t count)
{
  lanes.insert(lanes.end(), count, lane);
}
}  // namespace

UNIT_TEST(CollapseLanes_FittingLanesArePassedThroughVerbatim)
{
  LanesInfo lanes;
  Append(lanes, Plain({LaneWay::Left}), 2);
  Append(lanes, Recommended(LaneWay::Through), 2);
  Append(lanes, Plain({LaneWay::Right}), 2);

  TEST_EQUAL(CollapseLanes(lanes), CollapsedLanes({lanes, false, false}), ());
}

UNIT_TEST(CollapseLanes_IdenticalLanesCollapseOnlyPastTheCap)
{
  LanesInfo lanes;
  Append(lanes, Plain({LaneWay::Through}), kMaxLanesToDisplay);
  TEST_EQUAL(CollapseLanes(lanes), CollapsedLanes({lanes, false, false}), ());

  lanes.push_back(Plain({LaneWay::Through}));
  LanesInfo const expected{Collapsed({LaneWay::Through}, kMaxLanesToDisplay + 1)};
  TEST_EQUAL(CollapseLanes(lanes), CollapsedLanes({expected, false, false}), ());
}

UNIT_TEST(CollapseLanes_TrimsTheEdgeFartherFromRecommendedLanes)
{
  LanesInfo lanes{Plain({LaneWay::Left}),        Recommended(LaneWay::Through),  Plain({LaneWay::Through}),
                  Plain({LaneWay::SlightRight}), Plain({LaneWay::Right}),        Plain({LaneWay::SharpRight}),
                  Plain({LaneWay::MergeToLeft}), Plain({LaneWay::MergeToRight}), Plain({LaneWay::ReverseRight}),
                  Plain({LaneWay::None})};

  LanesInfo const expected(lanes.begin(), lanes.end() - 2);
  TEST_EQUAL(CollapseLanes(lanes), CollapsedLanes({expected, false, true}), ());
}

UNIT_TEST(CollapseLanes_RecommendedLaneKeepsNeighboursOnBothSides)
{
  // More distinct entries than the cap on each side of the recommended lane.
  LanesInfo lanes;
  for (size_t i = 0; i < 9; ++i)
    lanes.push_back(Plain({i % 2 == 0 ? LaneWay::None : LaneWay::Through}));
  lanes.push_back(Recommended(LaneWay::Through));
  for (size_t i = 0; i < 9; ++i)
    lanes.push_back(Plain({i % 2 == 0 ? LaneWay::None : LaneWay::Through}));

  LanesInfo const expected(lanes.begin() + 6, lanes.begin() + 6 + kMaxLanesToDisplay);
  TEST_EQUAL(CollapseLanes(lanes), CollapsedLanes({expected, true, true}), ());
}

UNIT_TEST(CollapseLanes_TollPlazaCollapsesToExactCounts)
{
  // 50 booths, the two recommended ones in the middle: 20 + 2 + 28 -> 4 entries, no trimming.
  LanesInfo lanes;
  Append(lanes, Plain({LaneWay::None}), 20);
  Append(lanes, Recommended(LaneWay::Through), 2);
  Append(lanes, Plain({LaneWay::None}), 28);

  LanesInfo expected{Collapsed({LaneWay::None}, 20), Recommended(LaneWay::Through), Recommended(LaneWay::Through),
                     Collapsed({LaneWay::None}, 28)};
  TEST_EQUAL(CollapseLanes(lanes), CollapsedLanes({expected, false, false}), ());
}

UNIT_TEST(CollapseLanes_RecommendedLanesAreNotMerged)
{
  LanesInfo lanes;
  Append(lanes, Recommended(LaneWay::Through), 2);
  Append(lanes, Plain({LaneWay::None}), 10);
  Append(lanes, Recommended(LaneWay::Through), 2);

  LanesInfo expected{Recommended(LaneWay::Through), Recommended(LaneWay::Through), Collapsed({LaneWay::None}, 10),
                     Recommended(LaneWay::Through), Recommended(LaneWay::Through)};
  TEST_EQUAL(CollapseLanes(lanes), CollapsedLanes({expected, false, false}), ());
}

UNIT_TEST(CollapseLanes_MixedPlazaTrimsNonRecommendedEdgesFirst)
{
  LanesInfo lanes;
  Append(lanes, Plain({LaneWay::None}), 10);
  Append(lanes, Plain({LaneWay::Through}), 5);
  Append(lanes, Plain({LaneWay::None}), 5);
  Append(lanes, Recommended(LaneWay::Through), 3);
  Append(lanes, Plain({LaneWay::None}), 10);
  Append(lanes, Plain({LaneWay::Through}), 5);
  Append(lanes, Plain({LaneWay::None}), 12);

  LanesInfo expected{Collapsed({LaneWay::Through}, 5), Collapsed({LaneWay::None}, 5), Recommended(LaneWay::Through),
                     Recommended(LaneWay::Through),    Recommended(LaneWay::Through), Collapsed({LaneWay::None}, 10),
                     Collapsed({LaneWay::Through}, 5), Collapsed({LaneWay::None}, 12)};
  TEST_EQUAL(CollapseLanes(lanes), CollapsedLanes({expected, true, false}), ());
}

UNIT_TEST(CollapseLanes_InteriorNonRecommendedDroppedBeforeRecommendedEdges)
{
  LanesInfo lanes{Recommended(LaneWay::SharpLeft), Plain({LaneWay::Left}),         Plain({LaneWay::SlightLeft}),
                  Plain({LaneWay::Through}),       Plain({LaneWay::SlightRight}),  Plain({LaneWay::Right}),
                  Plain({LaneWay::MergeToLeft}),   Plain({LaneWay::MergeToRight}), Plain({LaneWay::ReverseLeft}),
                  Recommended(LaneWay::SharpRight)};

  LanesInfo expected{Recommended(LaneWay::SharpLeft), Plain({LaneWay::Through}),       Plain({LaneWay::SlightRight}),
                     Plain({LaneWay::Right}),         Plain({LaneWay::MergeToLeft}),   Plain({LaneWay::MergeToRight}),
                     Plain({LaneWay::ReverseLeft}),   Recommended(LaneWay::SharpRight)};
  TEST_EQUAL(CollapseLanes(lanes), CollapsedLanes({expected, false, false}), ());
}

UNIT_TEST(CollapseLanes_AllRecommendedDegenerateTrimsRight)
{
  LanesInfo lanes;
  Append(lanes, Recommended(LaneWay::Through), 50);

  LanesInfo expected;
  Append(expected, Recommended(LaneWay::Through), kMaxLanesToDisplay);
  TEST_EQUAL(CollapseLanes(lanes), CollapsedLanes({expected, false, true}), ());
}

UNIT_TEST(CollapseLanes_AllNonRecommendedKeepsTheMiddle)
{
  LanesInfo lanes;
  for (size_t i = 0; i < 25; ++i)
  {
    lanes.push_back(Plain({LaneWay::None}));
    lanes.push_back(Plain({LaneWay::Through}));
  }

  LanesInfo const expected(lanes.begin() + 21, lanes.begin() + 21 + kMaxLanesToDisplay);
  TEST_EQUAL(CollapseLanes(lanes), CollapsedLanes({expected, true, true}), ());
}
}  // namespace routing::turns::lanes::test
