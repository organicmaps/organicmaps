#include "search-v2/street_utils.hpp"

#include "search-v2/settings.hpp"

#include "indexer/search_delimiters.hpp"
#include "indexer/search_string_utils.hpp"

#include "base/string_utils.hpp"

#include <algorithm>
#include <string_view>

namespace search::v2
{
namespace street
{
namespace
{
// The base of a compound is a word: "vallee" is not "v" with "allee", while "austrasse" is "au" with "strasse".
bool IsCompoundBase(std::string_view base)
{
  size_t constexpr kMinBaseLength = 2;
  return strings::MakeUniString(base).size() >= kMinBaseLength;
}

}  // namespace

std::vector<std::string> GetEqualIndexCandidates(SettingsHandle const & settings, std::string const & canonical)
{
  std::vector<std::string> res;

  auto const uni = strings::MakeUniString(canonical);
  if (std::find_if(uni.begin(), uni.end(), Delimiters()) != uni.end())
    return res;

  for (auto const & s : settings)
  {
    for (auto const & [key, value] : s.m_streetEquals)
    {
      if (!canonical.ends_with(key))
        continue;

      // The type alone has an empty base, which the callers skip.
      auto const prefix = canonical.substr(0, canonical.size() - key.size());
      if (!prefix.empty() && !IsCompoundBase(prefix))
        continue;
      res.push_back(prefix);
      res.push_back(prefix + value);
      return res;
    }
  }

  return res;
}

std::vector<std::string> GetEqualQueryCandidates(SettingsHandle const & settings, std::string const & canonical)
{
  auto res = GetEqualIndexCandidates(settings, canonical);
  if (!res.empty())
    return res;

  size_t constexpr kMinAbbreviation = 3;
  auto const uni = strings::MakeUniString(canonical);
  if (std::find_if(uni.begin(), uni.end(), Delimiters()) != uni.end())
    return res;
  for (auto const & s : settings)
  {
    for (auto const & [key, value] : s.m_streetEquals)
    {
      if (value.size() < kMinAbbreviation || !canonical.ends_with(value))
        continue;

      auto const prefix = canonical.substr(0, canonical.size() - value.size());
      if (IsCompoundBase(prefix))
      {
        res.push_back(prefix);
        res.push_back(prefix + key);
        return res;
      }
    }
  }
  return res;
}

std::string GetRouteKey(RouteSystem system, std::string_view number)
{
  std::string key;
  switch (system)
  {
  case RouteSystem::State: key = "#sr"; break;
  case RouteSystem::County: key = "#cr"; break;
  case RouteSystem::US: key = "#us"; break;
  case RouteSystem::Any: key = "#rt"; break;
  }
  return key.append(number);
}

}  // namespace street
}  // namespace search::v2
