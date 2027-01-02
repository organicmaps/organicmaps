#pragma once

#include "routing/joint.hpp"

#include "base/assert.hpp"
#include "base/checked_cast.hpp"

#include "3party/succinct/rs_bit_vector.hpp"

#include <algorithm>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#ifdef _MSVC_STL_VERSION
#include <boost/container/deque.hpp>
#else
#include <deque>
#endif

namespace routing
{
class RoadJointIds final
{
public:
  explicit RoadJointIds(std::span<Joint::Id const> ids) : m_jointIds(ids) { ASSERT(!ids.empty(), ()); }

  Joint::Id GetJointId(uint32_t pointId) const
  {
    if (pointId < m_jointIds.size())
      return m_jointIds[pointId];

    return Joint::kInvalidId;
  }

  Joint::Id GetEndingJointId() const
  {
    ASSERT_NOT_EQUAL(m_jointIds.back(), Joint::kInvalidId, ());
    return m_jointIds.back();
  }

  uint32_t GetJointsNumber() const
  {
    uint32_t count = 0;

    for (Joint::Id const jointId : m_jointIds)
      if (jointId != Joint::kInvalidId)
        ++count;

    return count;
  }

  template <typename F>
  void ForEachJoint(F && f) const
  {
    for (uint32_t pointId = 0; pointId < m_jointIds.size(); ++pointId)
    {
      Joint::Id const jointId = m_jointIds[pointId];
      if (jointId != Joint::kInvalidId)
        f(pointId, jointId);
    }
  }

  std::pair<Joint::Id, uint32_t> FindNeighbor(uint32_t pointId, bool forward, uint32_t pointsNumber) const
  {
    CHECK_GREATER_OR_EQUAL(pointsNumber, 2, ("Number of points of road should be greater or equal 2"));

    uint32_t index = 0;
    if (forward)
    {
      for (index = pointId + 1; index < pointsNumber; ++index)
      {
        Joint::Id const jointId = GetJointId(index);
        if (jointId != Joint::kInvalidId)
          return {jointId, index};
      }
    }
    else
    {
      for (index = std::min(pointId, pointsNumber) - 1; index < pointsNumber; --index)
      {
        Joint::Id const jointId = GetJointId(index);
        if (jointId != Joint::kInvalidId)
          return {jointId, index};
      }
    }

    // Return the end or start of road, depends on forward flag.
    index = forward ? pointsNumber - 1 : 0;
    return {Joint::kInvalidId, index};
  }

private:
  // The graph owns the storage. Points between joints contain Joint::kInvalidId.
  std::span<Joint::Id const> m_jointIds;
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
  // Return the road order needed to preserve the order of turns at each joint.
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
  RoadJointIds GetRoadByRank(size_t i) const
  {
    return RoadJointIds(std::span(m_jointIds).subspan(m_offsets[i], m_offsets[i + 1] - m_offsets[i]));
  }

  // The rank of a road feature identifies its slice in the shared array.
  succinct::rs_bit_vector m_features;
  std::vector<uint32_t> m_offsets;
  std::vector<Joint::Id> m_jointIds;
};
}  // namespace routing
