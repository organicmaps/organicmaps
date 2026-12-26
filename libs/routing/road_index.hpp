#pragma once

#include "routing/joint.hpp"

#include "base/assert.hpp"
#include "base/checked_cast.hpp"

#include "3party/succinct/rs_bit_vector.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

#ifdef _MSVC_STL_VERSION
#include <boost/container/deque.hpp>
#else
#include <deque>
#endif

namespace routing
{
class RoadIndex;

/// Joints of a road: a view to the index which owns the storage.
class RoadJointIds final
{
public:
  /// @param[in] idx The rank of the road in |index|.
  RoadJointIds(RoadIndex const & index, size_t idx);

  Joint::Id GetJointId(uint32_t pointId) const;
  Joint::Id GetEndingJointId() const;
  uint32_t GetJointsNumber() const;

  template <typename F>
  void ForEachJoint(F && f) const;

  /// @return The nearest point with a joint after |pointId|, or before it if not |forward|.
  /// Without such a joint it is the last or the first point of the road.
  uint32_t FindNeighbor(uint32_t pointId, bool forward, uint32_t pointsNumber) const;

private:
  RoadIndex const & m_index;
  // The points of the road in the bits of the index, the last of them is a joint.
  uint64_t m_begin;
  uint64_t m_end;
};

class RoadIndex final
{
public:
  struct Entry
  {
    RoadPoint m_point;
    Joint::Id m_joint;
  };
#ifdef _MSVC_STL_VERSION
  // Microsoft's deque allocates a separate block for every 12-byte entry.
  using Entries = boost::container::deque<Entry>;
#else
  using Entries = std::deque<Entry>;
#endif

  // Consume the temporary entries before allocating the reverse index.
  // Return the order of the roads which sets the order of turns at each joint.
  std::vector<uint32_t> Build(Entries entries);

  bool IsRoad(uint32_t featureId) const { return featureId < m_features.size() && m_features[featureId]; }

  RoadJointIds GetRoad(uint32_t featureId) const
  {
    CHECK(IsRoad(featureId), (featureId));
    return GetRoadByRank(m_features.rank(featureId));
  }

  uint32_t GetSize() const { return m_offsets.empty() ? 0 : base::asserted_cast<uint32_t>(m_offsets.size() - 1); }

  Joint::Id GetJointId(RoadPoint const & rp) const
  {
    auto const featureId = rp.GetFeatureId();
    if (!IsRoad(featureId))
      return Joint::kInvalidId;
    return GetRoadByRank(m_features.rank(featureId)).GetJointId(rp.GetPointId());
  }

  // Enumerate set bits in increasing feature ID order.
  template <typename F>
  void ForEachRoad(F && f) const
  {
    auto const size = GetSize();
    if (size == 0)
      return;

    succinct::bit_vector::unary_enumerator roads(m_features, 0);
    for (uint32_t i = 0; i < size; ++i)
      f(base::asserted_cast<uint32_t>(roads.next()), GetRoadByRank(i));
  }

private:
  friend class RoadJointIds;

  RoadJointIds GetRoadByRank(size_t i) const { return RoadJointIds(*this, i); }

  // The rank of a road feature identifies the range of its points in |m_joints|:
  // a road has the points up to its last joint there.
  succinct::rs_bit_vector m_features;
  std::vector<uint32_t> m_offsets;
  // A bit for a point with a joint, its rank is the place of the joint id.
  succinct::rs_bit_vector m_joints;
  std::vector<Joint::Id> m_jointIds;
};

inline RoadJointIds::RoadJointIds(RoadIndex const & index, size_t idx)
  : m_index(index)
  , m_begin(index.m_offsets[idx])
  , m_end(index.m_offsets[idx + 1])
{
  ASSERT_LESS(m_begin, m_end, ());
}

inline Joint::Id RoadJointIds::GetJointId(uint32_t pointId) const
{
  uint64_t const pos = m_begin + pointId;
  if (pos < m_end && m_index.m_joints[pos])
    return m_index.m_jointIds[m_index.m_joints.rank(pos)];

  return Joint::kInvalidId;
}

inline Joint::Id RoadJointIds::GetEndingJointId() const
{
  ASSERT(m_index.m_joints[m_end - 1], ());
  return m_index.m_jointIds[m_index.m_joints.rank(m_end - 1)];
}

inline uint32_t RoadJointIds::GetJointsNumber() const
{
  auto const & joints = m_index.m_joints;
  return base::asserted_cast<uint32_t>(joints.rank(m_end) - joints.rank(m_begin));
}

inline uint32_t RoadJointIds::FindNeighbor(uint32_t pointId, bool forward, uint32_t pointsNumber) const
{
  CHECK_GREATER_OR_EQUAL(pointsNumber, 2, ("Number of points of road should be greater or equal 2"));
  ASSERT_LESS_OR_EQUAL(m_end - m_begin, pointsNumber, ());

  auto const & joints = m_index.m_joints;
  uint64_t pos = m_begin + pointId;
  if (forward)
    return pos + 1 < m_end ? static_cast<uint32_t>(joints.successor1(pos + 1) - m_begin) : pointsNumber - 1;

  for (pos = std::min(pos, m_end); pos > m_begin; --pos)
    if (joints[pos - 1])
      return static_cast<uint32_t>(pos - 1 - m_begin);
  return 0;
}

template <typename F>
void RoadJointIds::ForEachJoint(F && f) const
{
  auto const & joints = m_index.m_joints;
  uint64_t idx = joints.rank(m_begin);
  for (uint64_t pos = m_begin; pos < m_end; ++pos)
    if (joints[pos])
      f(static_cast<uint32_t>(pos - m_begin), m_index.m_jointIds[idx++]);
}
}  // namespace routing
