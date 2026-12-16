#pragma once

#include "generator/generate_info.hpp"

#include "indexer/ftypes_matcher.hpp"

#include <string>
#include <unordered_map>
#include <vector>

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

// Builds the latest version of the search index section and writes it to the mwm file.
// The mwm must have no search index, streets and places sections yet: CHECKed before the build.
// The version of the mwm stays: an index rebuilt for an old mwm may not match it and crash the search.
bool BuildSearchIndexFromDataFile(std::string const & country, feature::GenerateInfo const & info,
                                  uint32_t threadsCount);
}  // namespace indexer
