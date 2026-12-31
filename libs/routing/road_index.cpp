#include "routing/road_index.hpp"

#include <algorithm>
#include <limits>

namespace routing
{
void RoadIndex::Build(Entries entries)
{
  {
    uint64_t featureCount = 0;
    for (auto const & entry : entries)
      featureCount = std::max(featureCount, uint64_t{entry.m_point.GetFeatureId()} + 1);

    succinct::bit_vector_builder features(featureCount);
    for (auto const & entry : entries)
      features.set(entry.m_point.GetFeatureId(), true);
    succinct::rs_bit_vector(&features).swap(m_features);
  }

  // The number of points of each road up to its last joint, then the ends of these points.
  // The vehicle filter can deliver points of the same road out of order.
  m_offsets.assign(m_features.num_ones() + 1, 0);
  for (auto const & entry : entries)
  {
    auto & count = m_offsets[m_features.rank(entry.m_point.GetFeatureId()) + 1];
    count = std::max(count, entry.m_point.GetPointId() + 1);
  }

  uint64_t slots = 0;
  for (auto & offset : m_offsets)
    offset = static_cast<uint32_t>(slots += offset);
  CHECK_LESS_OR_EQUAL(slots, std::numeric_limits<uint32_t>::max(), ());

  auto const getPos = [this](RoadPoint const & point)
  { return m_offsets[m_features.rank(point.GetFeatureId())] + point.GetPointId(); };

  succinct::bit_vector_builder joints(m_offsets.back());
  for (auto const & entry : entries)
    joints.set(getPos(entry.m_point), true);
  succinct::rs_bit_vector(&joints).swap(m_joints);
  // A point has one joint.
  ASSERT_EQUAL(m_joints.num_ones(), entries.size(), ());

  m_jointIds.resize(entries.size());
  for (auto const & [point, joint] : entries)
  {
    ASSERT_NOT_EQUAL(joint, Joint::kInvalidId, ());
    m_jointIds[m_joints.rank(getPos(point))] = joint;
  }
}
}  // namespace routing
