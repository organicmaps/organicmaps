#pragma once

#include "indexer/categories_holder.hpp"

#include <string>
#include <vector>

namespace search
{
class DisplayedCategories
{
public:
  using Keys = std::vector<std::string>;

  explicit DisplayedCategories(CategoriesHolder const & holder) : m_holder(holder) {}

  // Resource keys in display order for the categories search tab.
  Keys const & GetKeys() const;

  // Calls |fn| on each pair (synonym name, synonym locale) for |key|.
  template <typename Fn>
  void ForEachSynonym(std::string const & key, Fn && fn) const
  {
    auto const & translations = m_holder.GetGroupTranslations();
    auto const it = translations.find("@" + key);
    if (it == translations.end())
      return;

    for (auto const & name : it->second)
      fn(name.m_name, CategoriesHolder::MapIntegerToLocale(name.m_locale));
  }

  static bool IsLanguageSupported(std::string_view locale)
  {
    return CategoriesHolder::MapLocaleToInteger(locale) != CategoriesHolder::kUnsupportedLocaleCode;
  }

private:
  CategoriesHolder const & m_holder;
};
}  // namespace search
