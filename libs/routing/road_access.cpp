#include "routing/road_access.hpp"

#include "base/assert.hpp"

#include <algorithm>
#include <chrono>
#include <sstream>

namespace routing
{

namespace
{
std::string const kNames[] = {"No", "Private", "Destination", "Yes", "Count"};

template <typename KV>
std::string DebugPrintKV(KV const & kvs, size_t maxKVToShow)
{
  // Print all range for now.
  return DebugPrintSequence(kvs.begin(), kvs.end());
}
}  // namespace

// RoadAccess --------------------------------------------------------------------------------------
// The time is asked at each check of a conditional access. IndexGraph::SetRoadAccess replaces the getter
// with the one of the graph: the graph loader and the generator fix the time there.
RoadAccess::RoadAccess() : m_currentTimeGetter([]() { return GetCurrentTimestamp(); }) {}

std::pair<RoadAccess::Type, RoadAccess::Confidence> RoadAccess::GetAccess(uint32_t featureId,
                                                                          RouteWeight const & weightToFeature) const
{
  return GetAccess(featureId, weightToFeature.GetWeight());
}

std::pair<RoadAccess::Type, RoadAccess::Confidence> RoadAccess::GetAccess(RoadPoint const & point,
                                                                          RouteWeight const & weightToPoint) const
{
  return GetAccess(point, weightToPoint.GetWeight());
}

std::pair<RoadAccess::Type, RoadAccess::Confidence> RoadAccess::GetAccess(uint32_t featureId, double weight) const
{
  auto const itConditional = m_wayToAccessConditional.find(featureId);
  if (itConditional != m_wayToAccessConditional.cend())
  {
    auto const time = m_currentTimeGetter();
    auto const & conditional = itConditional->second;
    for (auto const & access : conditional.GetAccesses())
    {
      auto const op = GetConfidenceForAccessConditional(time + weight, access.m_openingHours);
      if (op)
        return {access.m_type, *op};
    }
  }

  return GetAccessWithoutConditional(featureId);
}

std::pair<RoadAccess::Type, RoadAccess::Confidence> RoadAccess::GetAccess(RoadPoint const & point, double weight) const
{
  auto const itConditional = m_pointToAccessConditional.find(point);
  if (itConditional != m_pointToAccessConditional.cend())
  {
    auto const time = m_currentTimeGetter();
    auto const & conditional = itConditional->second;
    for (auto const & access : conditional.GetAccesses())
    {
      auto const op = GetConfidenceForAccessConditional(time + weight, access.m_openingHours);
      if (op)
        return {access.m_type, *op};
    }
  }

  return GetAccessWithoutConditional(point);
}

std::pair<RoadAccess::Type, RoadAccess::Confidence> RoadAccess::GetAccessWithoutConditional(uint32_t featureId) const
{
  if (featureId < m_ways.GetSize() && m_ways.Has(featureId))
    return {m_ways.Get(featureId), Confidence::Sure};

  return {Type::Yes, Confidence::Sure};
}

std::pair<RoadAccess::Type, RoadAccess::Confidence> RoadAccess::GetAccessWithoutConditional(
    RoadPoint const & point) const
{
  uint32_t const featureId = point.GetFeatureId();
  if (featureId < m_pointFeatures.size() && m_pointFeatures[featureId])
  {
    uint64_t const rank = m_pointFeatures.rank(featureId);
    for (uint32_t i = m_pointOffsets[rank]; i < m_pointOffsets[rank + 1]; ++i)
      if (m_pointIds[i] == point.GetPointId())
        return {m_pointTypes[i], Confidence::Sure};
  }

  return {Type::Yes, Confidence::Sure};
}

void RoadAccess::SetPoints(Points points)
{
  std::sort(points.begin(), points.end());
  ASSERT(std::adjacent_find(points.begin(), points.end(),
                            [](auto const & l, auto const & r) { return l.first == r.first; }) == points.end(),
         ());

  succinct::bit_vector_builder bits(points.empty() ? 0 : uint64_t{points.back().first.GetFeatureId()} + 1);
  m_pointOffsets.clear();
  m_pointIds.clear();
  m_pointTypes.clear();
  m_pointOffsets.reserve(points.size() + 1);
  m_pointIds.reserve(points.size());
  m_pointTypes.reserve(points.size());
  for (size_t i = 0; i < points.size(); ++i)
  {
    auto const & [point, type] = points[i];
    if (i == 0 || points[i - 1].first.GetFeatureId() != point.GetFeatureId())
    {
      bits.set(point.GetFeatureId(), true);
      m_pointOffsets.push_back(static_cast<uint32_t>(m_pointIds.size()));
    }
    m_pointIds.push_back(point.GetPointId());
    m_pointTypes.push_back(type);
  }
  m_pointOffsets.push_back(static_cast<uint32_t>(m_pointIds.size()));
  succinct::rs_bit_vector(&bits).swap(m_pointFeatures);
}

RoadAccess::Ways RoadAccess::GetWayToAccess() const
{
  Ways result;
  result.reserve(m_ways.GetValueCount());
  m_ways.ForEach([&result](uint64_t featureId, Type type)
  { result.emplace_back(static_cast<uint32_t>(featureId), type); });
  return result;
}

RoadAccess::Points RoadAccess::GetPointToAccess() const
{
  Points result;
  if (m_pointIds.empty())
    return result;

  result.reserve(m_pointIds.size());
  succinct::bit_vector::unary_enumerator features(m_pointFeatures, 0);
  for (size_t rank = 0; rank + 1 < m_pointOffsets.size(); ++rank)
  {
    auto const featureId = static_cast<uint32_t>(features.next());
    for (uint32_t i = m_pointOffsets[rank]; i < m_pointOffsets[rank + 1]; ++i)
      result.emplace_back(RoadPoint(featureId, m_pointIds[i]), m_pointTypes[i]);
  }
  return result;
}

bool RoadAccess::operator==(RoadAccess const & rhs) const
{
  return GetWayToAccess() == rhs.GetWayToAccess() && GetPointToAccess() == rhs.GetPointToAccess() &&
         m_wayToAccessConditional == rhs.m_wayToAccessConditional &&
         m_pointToAccessConditional == rhs.m_pointToAccessConditional;
}

// static
std::optional<RoadAccess::Confidence> RoadAccess::GetConfidenceForAccessConditional(
    time_t momentInTime, osmoh::OpeningHours const & openingHours)
{
  auto const left = momentInTime - kConfidenceIntervalSeconds / 2;
  auto const right = momentInTime + kConfidenceIntervalSeconds / 2;

  auto const leftOpen = openingHours.IsOpen(left);
  auto const rightOpen = openingHours.IsOpen(right);

  if (!leftOpen && !rightOpen)
    return {};

  return leftOpen && rightOpen ? Confidence::Sure : Confidence::Maybe;
}

// Functions ---------------------------------------------------------------------------------------
time_t GetCurrentTimestamp()
{
  using system_clock = std::chrono::system_clock;
  return system_clock::to_time_t(system_clock::now());
}

std::string ToString(RoadAccess::Type type)
{
  if (type <= RoadAccess::Type::Count)
    return kNames[static_cast<size_t>(type)];
  CHECK(false, ("Bad road access type", static_cast<size_t>(type)));
  return {};
}

void FromString(std::string_view s, RoadAccess::Type & result)
{
  for (size_t i = 0; i <= static_cast<size_t>(RoadAccess::Type::Count); ++i)
  {
    if (s == kNames[i])
    {
      result = static_cast<RoadAccess::Type>(i);
      return;
    }
  }
  CHECK(false, ("Could not read RoadAccess from the string", s));
}

std::string DebugPrint(RoadAccess::Conditional const & conditional)
{
  std::ostringstream oss;
  oss << "Conditional { ";
  for (auto const & access : conditional.GetAccesses())
    oss << DebugPrint(access.m_type) << " @ (" << access.m_openingHours.GetRule() << "), ";
  oss << " }";
  return oss.str();
}

std::string DebugPrint(RoadAccess::Confidence confidence)
{
  switch (confidence)
  {
  case RoadAccess::Confidence::Maybe: return "Maybe";
  case RoadAccess::Confidence::Sure: return "Sure";
  }
  UNREACHABLE();
}

std::string DebugPrint(RoadAccess::Type type)
{
  return ToString(type);
}

std::string DebugPrint(RoadAccess const & r)
{
  size_t constexpr kMaxIdsToShow = 10;

  std::ostringstream oss;
  oss << "RoadAccess { WayToAccess " << DebugPrintKV(r.GetWayToAccess(), kMaxIdsToShow) << "; PointToAccess "
      << DebugPrintKV(r.GetPointToAccess(), kMaxIdsToShow) << "; WayToAccessConditional "
      << DebugPrintKV(r.GetWayToAccessConditional(), kMaxIdsToShow) << "; PointToAccessConditional "
      << DebugPrintKV(r.GetPointToAccessConditional(), kMaxIdsToShow) << " }";
  return oss.str();
}

}  // namespace routing
