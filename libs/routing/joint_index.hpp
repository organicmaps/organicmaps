#pragma once

#include "routing/joint.hpp"
#include "routing/road_index.hpp"
#include "routing/road_point.hpp"

#include "base/assert.hpp"

#include <cstdint>
#include <span>

#include "3party/succinct/rs_bit_vector.hpp"

namespace routing
{
// JointIndex contains mapping from Joint::Id to RoadPoints.
//
// It is vector<Joint> conceptually.
// Technically the points of all joints go in a row, each of them in as many bits as the index needs.
class JointIndex final
{
public:
  uint32_t GetNumJoints() const { return m_numJoints; }
  uint32_t GetNumPoints() const { return m_numPoints; }

  template <typename F>
  void ForEachPoint(Joint::Id jointId, F && f) const
  {
    ASSERT_LESS(jointId, m_numJoints, ());
    uint64_t const pos = m_starts.select(jointId);
    uint64_t const end = m_starts.successor1(pos + 1) - jointId - 1;
    for (uint64_t i = pos - jointId; i < end; ++i)
      f(GetPoint(i));
  }

  void Build(RoadIndex const & roads, std::span<uint32_t const> order, uint32_t numJoints);

private:
  RoadPoint GetPoint(uint64_t i) const
  {
    uint64_t const width = m_featureBits + m_pointBits;
    uint64_t const point = m_points.get_bits(i * width, width);
    return {static_cast<uint32_t>(point >> m_pointBits),
            static_cast<uint32_t>(point & ((uint64_t{1} << m_pointBits) - 1))};
  }

  // A feature id and a point id of each point.
  succinct::bit_vector m_points;
  uint8_t m_featureBits = 0;
  uint8_t m_pointBits = 0;
  // The i-th bit is at the first point of the joint i plus i, the last one is the end of all points:
  // a joint may have no points.
  succinct::rs_bit_vector m_starts;

  uint32_t m_numJoints = 0;
  uint32_t m_numPoints = 0;
};
}  // namespace routing
