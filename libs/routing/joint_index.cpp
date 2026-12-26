#include "routing/joint_index.hpp"

#include <algorithm>
#include <bit>
#include <numeric>
#include <vector>

namespace routing
{
void JointIndex::Build(RoadIndex const & roads, std::span<uint32_t const> order, uint32_t numJoints)
{
  // Initially store counts, then end offsets. Filling each range backwards
  // leaves its begin offset and a final sentinel equal to the point count.
  std::vector<uint32_t> offsets(static_cast<size_t>(numJoints) + 1, 0);
  uint32_t maxFeatureId = 0;
  uint32_t maxPointId = 0;
  roads.ForEachRoad([&](uint32_t featureId, RoadJointIds const & road)
  {
    maxFeatureId = std::max(maxFeatureId, featureId);
    road.ForEachJoint([&](uint32_t pointId, Joint::Id id)
    {
      ASSERT_LESS(id, numJoints, ());
      ++offsets[id];
      maxPointId = std::max(maxPointId, pointId);
    });
  });

  std::partial_sum(offsets.begin(), offsets.end(), offsets.begin());
  m_numJoints = numJoints;
  m_numPoints = offsets.back();

  m_featureBits = static_cast<uint8_t>(std::bit_width(maxFeatureId));
  m_pointBits = static_cast<uint8_t>(std::bit_width(maxPointId));
  uint64_t const width = m_featureBits + m_pointBits;

  // Only the fill pass goes in |order|, which sets the order of turns at each joint.
  succinct::bit_vector_builder points(m_numPoints * width);
  for (auto const featureId : order)
  {
    roads.GetRoad(featureId).ForEachJoint([&](uint32_t pointId, Joint::Id id)
    { points.set_bits(--offsets[id] * width, (uint64_t{featureId} << m_pointBits) | pointId, width); });
  }
  succinct::bit_vector(&points).swap(m_points);
  // Both passes went through the same points.
  ASSERT_EQUAL(offsets.front(), 0, ());

  succinct::bit_vector_builder starts(uint64_t{m_numPoints} + offsets.size());
  for (size_t i = 0; i < offsets.size(); ++i)
    starts.set(offsets[i] + i, true);
  succinct::rs_bit_vector(&starts, true /* with_select_hints */).swap(m_starts);
}
}  // namespace routing
