#include "routing/road_index.hpp"

#include <algorithm>
#include <limits>
#include <numeric>
#include <unordered_map>

namespace routing
{
std::vector<uint32_t> RoadIndex::Build(Entries entries)
{
  std::vector<uint32_t> order;
  {
    // The vehicle filter can deliver points of the same road out of order.
    // Keep the original unordered_map iteration order for equal-cost turns.
    std::unordered_map<uint32_t, uint32_t> lastPoints;
    uint64_t featureCount = 0;
    for (auto const & entry : entries)
    {
      auto const featureId = entry.m_point.GetFeatureId();
      featureCount = std::max(featureCount, uint64_t{featureId} + 1);
      auto & last = lastPoints[featureId];
      last = std::max(last, entry.m_point.GetPointId());
    }

    succinct::bit_vector_builder features(featureCount);
    uint64_t slots = 0;
    for (auto const & [featureId, last] : lastPoints)
    {
      features.set(featureId, true);
      slots += uint64_t{last} + 1;
    }
    CHECK_LESS_OR_EQUAL(slots, std::numeric_limits<uint32_t>::max(), ());
    succinct::rs_bit_vector(&features).swap(m_features);

    order.reserve(lastPoints.size());
    m_offsets.assign(lastPoints.size() + 1, 0);
    for (auto const & [featureId, last] : lastPoints)
    {
      order.push_back(featureId);
      m_offsets[m_features.rank(featureId) + 1] = last + 1;
    }
  }

  std::partial_sum(m_offsets.begin(), m_offsets.end(), m_offsets.begin());
  m_jointIds.assign(m_offsets.back(), Joint::kInvalidId);
  for (auto const & [point, joint] : entries)
  {
    auto & id = m_jointIds[m_offsets[m_features.rank(point.GetFeatureId())] + point.GetPointId()];
    ASSERT_NOT_EQUAL(joint, Joint::kInvalidId, ());
    ASSERT_EQUAL(id, Joint::kInvalidId, (point));
    id = joint;
  }
  return order;
}
}  // namespace routing
