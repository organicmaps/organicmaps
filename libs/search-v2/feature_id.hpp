#pragma once

#include "search-v2/decl.hpp"

#include "indexer/data_header.hpp"

#include "base/assert.hpp"

#include <cstdint>
#include <utility>

namespace search::v2
{
// Each search type owns a local ID space in the paired MWM's feature range.
inline std::pair<uint32_t, uint32_t> GetFeatureRange(feature::DataHeader const & header, Type type)
{
  using Group = feature::DataHeader::FeatureGroup;
  switch (type)
  {
  case Type::POI: return header.GetFeatureRange(Group::Pois);
  case Type::STREET: return header.GetFeatureRange(Group::Streets);
  case Type::PLACE: return header.GetFeatureRange(Group::Places);
  }
  UNREACHABLE();
}

inline uint32_t GetFeatureCount(feature::DataHeader const & header, Type type)
{
  auto const [begin, end] = GetFeatureRange(header, type);
  return end - begin;
}

inline uint32_t GetNativeFeatureId(feature::DataHeader const & header, Type type, uint32_t localId)
{
  auto const [begin, end] = GetFeatureRange(header, type);
  ASSERT_LESS(localId, end - begin, (type, localId));
  return begin + localId;
}

inline uint32_t GetLocalFeatureId(feature::DataHeader const & header, Type type, uint32_t nativeId)
{
  auto const [begin, end] = GetFeatureRange(header, type);
  ASSERT_GREATER_OR_EQUAL(nativeId, begin, (type, nativeId));
  ASSERT_LESS(nativeId, end, (type, nativeId));
  return nativeId - begin;
}
}  // namespace search::v2
