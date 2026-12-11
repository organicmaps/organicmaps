#pragma once

#include "base/mem_trie.hpp"
#include "base/string_utils.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

class Reader;

class CategoriesHolder
{
public:
  struct Category
  {
    static constexpr uint8_t kEmptyPrefixLength = 10;

    struct Name
    {
      std::string m_name;
      /// This language/locale code is completely different from our built-in langs in
      /// string_utf8_multilang.cpp and is only used for mapping user's input language to our values
      /// in categories.txt file
      int8_t m_locale;
      uint8_t m_prefixLengthToSuggest;
    };

    std::vector<Name> m_synonyms;

    void Swap(Category & r) { m_synonyms.swap(r.m_synonyms); }
  };

  struct Mapping
  {
    char const * m_name;
    int8_t m_code;
  };

  using GroupTranslations = std::unordered_map<std::string, std::vector<Category::Name>>;

private:
  using Type2CategoryCont = std::multimap<uint32_t, std::shared_ptr<Category>>;
  using Trie = base::MemTrie<strings::UniString, base::VectorValues<uint32_t>>;

  Type2CategoryCont m_type2cat;

  // Maps locale and category token to the list of corresponding types.
  // Locale is treated as a special symbol prepended to the token.
  Trie m_name2type;

  GroupTranslations m_groupTranslations;

public:
  // Should match codes in the array below.
  static int8_t constexpr kEnglishCode = 1;
  static int8_t constexpr kUnsupportedLocaleCode = -1;
  static int8_t constexpr kSimplifiedChineseCode = 47;
  static int8_t constexpr kTraditionalChineseCode = 48;
  // Codes are the 1-based array indices used by MapIntegerToLocale(); English must remain first.
  // Append new locales with the next code. Regional and script variants must follow their base locale
  // so reverse lookup prefers them. The named constants above must match their corresponding entries.
  static auto constexpr kLocaleMapping = std::to_array<CategoriesHolder::Mapping>({
      {"en", kEnglishCode},
      {"en-AU", 2},
      {"en-GB", 3},
      {"en-US", 4},
      {"ar", 5},
      {"be", 6},
      {"bg", 7},
      {"ca", 8},
      {"cs", 9},
      {"cy", 10},
      {"da", 11},
      {"de", 12},
      {"el", 13},
      {"es", 14},
      {"es-MX", 15},
      {"et", 16},
      {"eu", 17},
      {"fa", 18},
      {"fi", 19},
      {"fr", 20},
      {"he", 21},
      {"hi", 22},
      {"hu", 23},
      {"id", 24},
      {"it", 25},
      {"ja", 26},
      {"ko", 27},
      {"lt", 28},
      {"lv", 29},
      {"mr", 30},
      {"nb", 31},
      {"nl", 32},
      {"pl", 33},
      {"pt", 34},
      {"pt-BR", 35},
      {"ro", 36},
      {"ru", 37},
      {"sk", 38},
      {"sl", 39},
      {"sr", 40},
      {"sv", 41},
      {"sw", 42},
      {"th", 43},
      {"tr", 44},
      {"uk", 45},
      {"vi", 46},
      {"zh-Hans", kSimplifiedChineseCode},
      {"zh-Hant", kTraditionalChineseCode},
  });

  explicit CategoriesHolder(std::unique_ptr<Reader> && reader);

  template <class ToDo>
  void ForEachCategory(ToDo && toDo) const
  {
    for (auto const & p : m_type2cat)
      toDo(*p.second);
  }

  template <class ToDo>
  void ForEachTypeAndCategory(ToDo && toDo) const
  {
    for (auto const & it : m_type2cat)
      toDo(it.first, *it.second);
  }

  template <class ToDo>
  void ForEachName(ToDo && toDo) const
  {
    for (auto const & p : m_type2cat)
      for (auto const & synonym : p.second->m_synonyms)
        toDo(synonym);
  }

  template <class ToDo>
  void ForEachNameAndType(ToDo && toDo) const
  {
    for (auto const & p : m_type2cat)
      for (auto const & synonym : p.second->m_synonyms)
        toDo(synonym, p.first);
  }

  template <class ToDo>
  void ForEachNameByType(uint32_t type, ToDo && toDo) const
  {
    // A type can appear in multiple category records with different synonyms.
    auto const [begin, end] = m_type2cat.equal_range(type);
    for (auto it = begin; it != end; ++it)
      for (auto const & name : it->second->m_synonyms)
        toDo(name);
  }

  template <class ToDo>
  void ForEachTypeByName(int8_t locale, strings::UniString const & name, ToDo && toDo) const
  {
    auto const localePrefix = strings::UniString(1, static_cast<strings::UniChar>(locale));
    m_name2type.ForEachInNode(localePrefix + name, toDo);
  }

  GroupTranslations const & GetGroupTranslations() const { return m_groupTranslations; }

  /// Search name for type with preffered locale language.
  /// If no name for this language, return en name.
  /// @return false if no categories for type.
  bool GetNameByType(uint32_t type, int8_t locale, std::string & name) const;

  /// @returns raw classificator type if it's not localized in categories.txt.
  std::string GetReadableFeatureType(uint32_t type, int8_t locale) const;

  // Exposes the tries that map category tokens to types.
  Trie const & GetNameToTypesTrie() const { return m_name2type; }
  bool IsTypeExist(uint32_t type) const;

  // Returns the most specific indexed category for a feature type, or Classificator::INVALID_TYPE.
  // Subtypes fall back to ancestors down to level 2; standalone level-1 types are checked as-is.
  uint32_t GetCategoryType(uint32_t type) const;

  void Swap(CategoriesHolder & r)
  {
    m_type2cat.swap(r.m_type2cat);
    std::swap(m_name2type, r.m_name2type);
  }

  // Converts any language |locale| from UI to the corresponding
  // internal integer code.
  static int8_t MapLocaleToInteger(std::string_view const locale);

  // Returns corresponding string representation for an internal
  // integer |code|. Returns an empty string in case of invalid
  // |code|.
  static std::string MapIntegerToLocale(int8_t code);

private:
  void LoadFromStream(std::istream & s);
  void AddCategory(Category & cat, std::vector<uint32_t> & types);
  static bool ValidKeyToken(strings::UniString const & s);
};

inline void swap(CategoriesHolder & a, CategoriesHolder & b)
{
  return a.Swap(b);
}

// Defined in categories_holder_loader.cpp.
CategoriesHolder const & GetDefaultCategories();
CategoriesHolder const & GetDefaultCuisineCategories();
