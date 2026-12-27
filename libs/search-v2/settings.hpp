#pragma once

#include "base/assert.hpp"
#include "base/string_utils.hpp"

#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <vector>

namespace search::v2
{
/// The endings of the Russian and Belarusian ordinals after their numbers, lowercase and not normalized: "15-й",
/// "2-я", "1-е", "1-ы". The normalization makes "й" the stop word "и".
inline constexpr std::string_view kOrdinalEndings[] = {"й", "я", "е", "ы"};

struct Settings
{
  using StringT = strings::UniString;
  struct StreetSynonym
  {
    StringT name;
    StringT key;
    int priority = std::numeric_limits<int>::max();

    bool operator<(StreetSynonym const & rhs) const { return name < rhs.name; }

    StreetSynonym() = default;
    StreetSynonym(StringT const & n) : name(n) {}
    StreetSynonym(StringT const & n, StringT const & k, int p) : name(n), key(k), priority(p) {}

    StringT const & GetKey() const { return key.empty() ? name : key; }
  };

  std::set<StreetSynonym> m_streetSynonyms;
  // Ambiguous abbreviations can expand queries without changing indexed street names.
  std::map<StringT, std::vector<StringT>> m_streetQuerySynonyms;
  // One-to-many query expansions also apply to POI and locality names.
  std::map<StringT, std::vector<StringT>> m_querySynonyms;
  /// The ordinal suffixes of the numbers which end with 1, 2 and 3 and of the other ones: "st", "nd", "rd", "th".
  /// @see SettingsHandle::GetOrdinal.
  std::vector<StringT> m_ordinalSuffixes;
  /// The ordinals from 1 on as words: "first", "second", @see SettingsHandle::GetNumber.
  std::vector<StringT> m_ordinalWords;
  std::map<StringT, StringT> m_directionAliases;
  /// The words of the direction aliases: "north", "west".
  std::set<StringT> m_directionWords;

  std::set<StringT> m_stopwords;
  size_t m_stopwordMaxLen = 0;
  /// The articles which are no stop words: they tell places apart ("Le Havre" and Havre), but find nothing alone.
  std::set<StringT> m_articles;
  /// The words of an apartment or a suite of an address, with a number after them: "apt", "suite".
  std::set<StringT> m_unitWords;
  /// The words which announce a house number: "дом 5", "д. 5".
  std::set<StringT> m_houseWords;
  /// The words of the place types which a place name or an address may have with the name, and their abbreviations:
  /// addr:place "Tolvajos tanya" of the place "Tolvajos", @see SettingsHandle::GetPlaceNameWithoutType.
  std::set<StringT> m_placeSynonyms;

  /// House-number building parts (@see search::v2::hn): full words, matched exactly
  /// ("корпус", "литера", "bis"), and abbreviations that may also glue a single
  /// litera letter ("лит" -> "литТ"). Prefixes are sorted longest-first.
  std::set<StringT> m_buildingParts;
  std::vector<StringT> m_buildingPartPrefixes;

  /// The street types which end a compound name with their abbreviations ("strasse" -> "str"),
  /// normalized like the tokens they are looked for in, @see street::GetEqualIndexCandidates.
  std::vector<std::pair<std::string, std::string>> m_streetEquals;
};

class SettingsHolder
{
public:
  explicit SettingsHolder(char const * json);

  SettingsHolder(SettingsHolder const &) = delete;
  SettingsHolder & operator=(SettingsHolder const &) = delete;

  std::vector<std::string> const & GetLanguages() const { return m_languages; }
  std::map<std::string, Settings> const & GetSettings() const { return m_settings; }

private:
  std::vector<std::string> m_languages;  // to preserve languages order from json
  std::map<std::string, Settings> m_settings;
};

SettingsHolder const & GetBuiltinSettings();

class SettingsHandle
{
  std::vector<Settings const *> m_settings;

public:
  explicit SettingsHandle(SettingsHolder const & holder, std::vector<std::string> const & languages)
  {
    for (auto const & l : languages)
    {
      auto it = holder.GetSettings().find(l);
      CHECK(it != holder.GetSettings().end(), (l));
      m_settings.push_back(&it->second);
    }
  }

  explicit SettingsHandle(SettingsHolder const & holder) : SettingsHandle(holder, holder.GetLanguages()) {}

  using SettingsIter = decltype(m_settings.cbegin());
  class iterator : public SettingsIter
  {
  public:
    iterator(SettingsIter mapIter) : SettingsIter(mapIter) {}

    Settings const * operator->() const { return *SettingsIter::operator->(); }
    Settings const & operator*() const { return *SettingsIter::operator*(); }
  };

  strings::UniString GetStreetNameAsKey(strings::UniString const & name) const;
  strings::UniString GetStreetNameAsKey(std::string_view name) const;
  /// @return Words that GetStreetNameAsKey stores for a direction token
  /// ("nw", "northwest" -> {"north", "west"}), empty for other tokens.
  std::vector<strings::UniString> GetDirectionWords(strings::UniString const & token) const;
  /// @return The keys of the street types which the token abbreviates or names in another language, "street" of "st",
  /// without the token itself.
  /// @param[in] isPrefix  Of the types which the token starts, from two letters on: "улица" of "көш" and of "көшесі",
  /// nothing of "ул", which starts its key.
  std::vector<strings::UniString> GetStreetSynonyms(strings::UniString const & token, bool isPrefix = false) const;
  /// @return The street types which the token names, sorted: "str" -> {"strasse", "street"}, "street" -> {"street"},
  /// empty for a token which is no street type.
  std::vector<strings::UniString> GetStreetKeys(strings::UniString const & token) const;
  /// @return true for a word of a street type: "street", "st", "rue", "улица".
  bool IsStreetType(strings::UniString const & token) const;
  std::vector<strings::UniString> GetQuerySynonyms(strings::UniString const & token) const;
  /// @return The ordinal of a number, "23rd" of "23", nothing for another token.
  std::optional<strings::UniString> GetOrdinal(strings::UniString const & number) const;
  /// @return The number of an ordinal, "23" of "23rd", nothing for another token.
  std::optional<strings::UniString> GetOrdinalNumber(strings::UniString const & ordinal) const;
  /// @return true if the ordinal is the one of the number, "23rd" of "23": a number and its ordinal are one word
  /// both ways, "23 road" names "23rd Road" and "129th street" names "East 129 Street".
  bool IsOrdinal(strings::UniString const & number, strings::UniString const & ordinal) const;
  /// @return The number which a word names: "23" of "23" and of "23rd", "1" of "first", nothing for another word.
  std::optional<strings::UniString> GetNumber(strings::UniString const & word) const;
  /// @return The ordinal word of a number: "first" of "1", nothing for a number which has none.
  std::optional<strings::UniString> GetOrdinalWord(strings::UniString const & number) const;
  /// @return true if two words of street names are one word: equal, one number ("23", "23rd"; "first", "1st"), a
  /// street type and its abbreviation or its name in another language ("st", "street"; "көшесі", "улица").
  bool IsSameStreetWord(strings::UniString const & word, strings::UniString const & other) const;
  bool IsStopWord(strings::UniString const & token) const;
  bool IsStopWordPrefix(strings::UniString const & token) const;
  /// @return true for an article which is no stop word, @see Settings::m_articles.
  bool IsArticle(strings::UniString const & token) const;
  /// @return true for a word of an apartment or a suite, @see Settings::m_unitWords.
  bool IsUnitWord(strings::UniString const & token) const;
  /// @return true for a word which announces a house number, @see Settings::m_houseWords.
  bool IsHouseWord(strings::UniString const & token) const;
  /// @return true for a word of a place type, @see Settings::m_placeSynonyms.
  bool IsPlaceType(strings::UniString const & token) const;
  /// @return The normalized name without the word of a place type at its end, or at its start with the stop words
  /// after it: "tolvajos" of "tolvajos tanya", "i. korzet" of "i. korzet tanya"; empty for a name without such a word
  /// or of the word alone. The generator matches the addr:place of an address with the place names by it. The client
  /// does not: it matches the place type words of a query by the categories of the classifier types (categories.txt),
  /// which take the type of the place too ("Santa Fe city" is a city, not the cafe "Santa Fe").
  strings::UniString GetPlaceNameWithoutType(strings::UniString const & name) const;
  /// @return true for a street type or a direction, as a query or a street key has it: "street", "st", "nw",
  /// "north".
  bool IsStreetLike(strings::UniString const & token) const;

  /// @return true for a Latin letter which is a stop word: the name of a lettered street ("Avenue D", "M Street").
  /// The one-letter stop words of other scripts are words ("в", "и").
  bool IsStreetLetter(strings::UniString const & token) const
  {
    return token.size() == 1 && token[0] >= 'a' && token[0] <= 'z' && IsStopWord(token);
  }

  /// @return true for a street named by a letter: the street letters with street types and directions only ("Avenue
  /// D", "M Street NW"). Such a name keeps its stop words, like the query its letter next to a street type or a
  /// direction, @see Tokenizer::IsOptional.
  template <class It>
  bool IsStreetLetterName(It begin, It end) const
  {
    bool letter = false;
    for (auto it = begin; it != end; ++it)
      if (IsStreetLetter(*it))
        letter = true;
      else if (!IsStreetLike(*it))
        return false;
    return letter;
  }

  iterator begin() const { return {m_settings.cbegin()}; }
  iterator end() const { return {m_settings.cend()}; }

private:
  strings::UniString const * FindDirectionAlias(strings::UniString const & token) const;
};

}  // namespace search::v2
