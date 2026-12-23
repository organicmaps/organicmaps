#include "routing/joint_index.hpp"

#include <numeric>

namespace routing
{
void JointIndex::Build(RoadIndex const & roads, std::span<uint32_t const> order, uint32_t numJoints)
{
  // Initially store counts, then end offsets. Filling each range backwards
  // leaves its begin offset and a final sentinel equal to the point count.
  m_offsets.assign(static_cast<size_t>(numJoints) + 1, 0);
  roads.ForEachRoad([this](uint32_t, RoadJointIds const & road)
  {
    road.ForEachJoint([this](uint32_t, Joint::Id id)
    {
      ASSERT_LESS(id, m_offsets.size() - 1, ());
      ++m_offsets[id];
    });
  });

  std::partial_sum(m_offsets.begin(), m_offsets.end(), m_offsets.begin());
  m_points.resize(m_offsets.back());

  // Only the fill pass needs the original order of turns.
  for (auto const featureId : order)
    roads.GetRoad(featureId).ForEachJoint([this, featureId](uint32_t pointId, Joint::Id id)
    { m_points[--m_offsets[id]] = {featureId, pointId}; });

  CHECK_EQUAL(m_offsets.front(), 0, ());
  CHECK_EQUAL(m_offsets.back(), m_points.size(), ());
}
}  // namespace routing
