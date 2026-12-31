#pragma once

#include "indexer/search_string_utils.hpp"

#include "kml/types.hpp"

#include "coding/string_utf8_multilang.hpp"

#include "base/string_utils.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace search
{
namespace bookmarks
{
// TODO (@m, @y): add more features for a bookmark here, i.e. address, center.
class Data
{
public:
  Data() = default;

  Data(kml::BookmarkData const & bookmarkData, std::string const & languageNorm)
    : m_description(kml::GetDefaultStr(bookmarkData.m_description))
  {
    auto name = kml::GetPreferredBookmarkStr(bookmarkData.m_name, languageNorm);
    auto custom = kml::GetPreferredBookmarkStr(bookmarkData.m_customName, languageNorm);
    strings::Trim(name);
    strings::Trim(custom);
    if (!custom.empty() && custom != name)
      m_names.push_back(std::move(custom));
    if (!name.empty())
      m_names.push_back(std::move(name));
    // Generic type labels such as "Parking" would crowd out named bookmarks in general search.
    m_hasTitle = !m_names.empty();

    auto type = kml::GetLocalizedFeatureType(bookmarkData.m_featureTypes);
    strings::Trim(type);
    if (!type.empty() && std::ranges::find(m_names, type) == m_names.end())
      m_names.push_back(std::move(type));
  }

  std::string TakeTitle() { return m_hasTitle ? std::move(m_names.front()) : std::string{}; }

  template <typename Fn>
  void ForEachNameToken(Fn && fn) const
  {
    auto withDefaultLang = [&](strings::UniString const & token)
    {
      // Note that the Default Language here is not the same as in the kml library.
      // Bookmark search by locale is not supported so every name is stored
      // in the default branch of the search trie.
      fn(StringUtf8Multilang::kDefaultCode, token);
    };

    for (auto const & name : m_names)
      ForEachNormalizedToken(name, withDefaultLang);
  }

  template <typename Fn>
  void ForEachDescriptionToken(Fn && fn) const
  {
    auto withDefaultLang = [&](strings::UniString const & token) { fn(StringUtf8Multilang::kDefaultCode, token); };

    ForEachNormalizedToken(m_description, withDefaultLang);
  }

  std::vector<std::string> const & GetNames() const { return m_names; }
  std::string const & GetDescription() const { return m_description; }

private:
  bool m_hasTitle = false;
  std::vector<std::string> m_names;
  std::string m_description;
};

std::string DebugPrint(Data const & data);
}  // namespace bookmarks
}  // namespace search
