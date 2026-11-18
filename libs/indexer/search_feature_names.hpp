#pragma once

#include "indexer/ftypes_matcher.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class FeatureType;

namespace indexer
{
class SynonymsHolder
{
public:
  // Default ctor is reading data/synonyms.txt file.
  SynonymsHolder();
  explicit SynonymsHolder(std::string const & fPath);

  template <class ToDo>
  void ForEach(std::string const & key, ToDo && toDo) const
  {
    auto it = m_map.find(key);
    if (it != m_map.end())
      for (auto const & v : it->second)
        toDo(v);
  }

  template <class Types>
  static bool CanApply(Types const & types)
  {
    auto const type = ftypes::IsLocalityChecker::Instance().GetType(types);
    return (type == ftypes::LocalityType::Country || type == ftypes::LocalityType::State);
  }

private:
  std::unordered_map<std::string, std::vector<std::string>> m_map;
};

// Visits additional search names without changing the feature's display names.
// Country/state synonyms are included only when a holder is supplied.
// Returns true iff a road-shield reference was emitted.
bool ForEachSearchAlias(FeatureType & feature, std::function<void(int8_t, std::string_view)> const & fn,
                        SynonymsHolder const * synonyms = nullptr);
}  // namespace indexer
