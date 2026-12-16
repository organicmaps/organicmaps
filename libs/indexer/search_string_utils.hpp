#pragma once

#include "indexer/search_delimiters.hpp"

#include "base/levenshtein_dfa.hpp"
#include "base/string_utils.hpp"

#include <functional>
#include <string>
#include <vector>

namespace search
{
inline constexpr uint8_t GetMaxErrorsForTokenLength(size_t length)
{
  if (length < 4)
    return 0;
  if (length < 8)
    return 1;
  return 2;
}

inline constexpr uint8_t GetMaxErrorsForToken_Category(size_t length)
{
  if (length < 7)
    return 0;
  if (length < 10)
    return 1;
  return 2;
}

uint8_t GetMaxErrorsForToken(strings::UniString const & token);

strings::LevenshteinDFA BuildLevenshteinDFA(strings::UniString const & s);
strings::LevenshteinDFA BuildLevenshteinDFA_Category(strings::UniString const & s);

/// @return The base letter of a lower Cyrillic letter with a descender or a stroke, which has no decomposition, like
/// the diacritic folding of Unicode (UTR #30) takes it: "Қапал" of Kazakh is "Капал" of a Russian keyboard. The other
/// letters of Kazakh ("ә", "ө", "ү", "і", "һ") are letters of their own. NormalizeAndSimplifyString() folds them, and
/// a search index of a map generated before it did has them as they were: its reader folds them, @see
/// impl::MatchInTrie.
inline strings::UniChar FoldCyrillicLetter(strings::UniChar c)
{
  switch (c)
  {
  case 0x0493: return 0x0433;  // ғ -> г
  case 0x0497: return 0x0436;  // җ -> ж
  case 0x0499: return 0x0437;  // ҙ -> з
  case 0x049B: return 0x043A;  // қ -> к
  case 0x04A3: return 0x043D;  // ң -> н
  case 0x04AB: return 0x0441;  // ҫ -> с
  case 0x04B1: return 0x04AF;  // ұ -> ү
  case 0x04B3: return 0x0445;  // ҳ -> х
  case 0x04B7: return 0x0447;  // ҷ -> ч
  }
  return c;
}

// This function should be used for all search strings normalization.
// It does some magic text transformation which greatly helps us to improve our search.
strings::UniString NormalizeAndSimplifyString(std::string_view s);

// Replace abbreviations which can be split during tokenization with full form.
// Eg. "пр-т" -> "проспект".
void PreprocessBeforeTokenization(strings::UniString & query);

template <class Delims, typename Fn>
void SplitUniString(strings::UniString const & uniS, Fn && fn, Delims const & delims)
{
  size_t const count = uniS.size();
  size_t i = 0;
  while (true)
  {
    while (i < count && delims(uniS[i]))
      ++i;
    if (i >= count)
      break;

    size_t j = i + 1;
    while (j < count && !delims(uniS[j]))
      ++j;

    auto const beg = uniS.begin();
    strings::UniString str(beg + i, beg + j);

    // Transform "xyz's" -> "xyzs".
    if (j + 1 < count && uniS[j] == '\'' && uniS[j + 1] == 's' && (j + 2 == count || delims(uniS[j + 2])))
    {
      str.push_back(uniS[j + 1]);
      j += 2;
    }

    fn(std::move(str));

    i = j;
  }
}

template <class FnT>
void ForEachNormalizedToken(std::string_view s, FnT && fn)
{
  SplitUniString(NormalizeAndSimplifyString(s), fn, Delimiters());
}

std::vector<strings::UniString> NormalizeAndTokenizeString(std::string_view s);
bool TokenizeStringAndCheckIfLastTokenIsPrefix(std::string_view s, std::vector<strings::UniString> & tokens);

strings::UniString FeatureTypeToString(uint32_t type);

// Chops off the last query token (the "prefix" one) from |str|.
std::string DropLastToken(std::string const & str);

strings::UniString GetStreetNameAsKey(std::string_view name, bool ignoreStreetSynonyms);

// The callback normalizes a token and returns its street-synonym priority. It receives the lowest
// priority selected so far; returning that value leaves the token in place. The lowest-priority
// synonym moves to the end of the space-separated key. Input must be normalized and simplified.
using StreetTokenNormalizer = std::function<int(strings::UniString & token, int priority)>;
strings::UniString GetStreetNameAsKey(strings::UniString const & name, StreetTokenNormalizer const & normalizeToken);
// Used for matching: "N 20th Rd" -> "20throadnorth"
// Process English abbreviations only for now.
strings::UniString GetNormalizedStreetName(std::string_view name);

// *NOTE* The argument string must be normalized and simplified.
bool IsStreetSynonym(strings::UniString const & s);
bool IsStreetSynonymPrefix(strings::UniString const & s);
bool IsStreetSynonymWithMisprints(strings::UniString const & s);
bool IsStreetSynonymPrefixWithMisprints(strings::UniString const & s);

/// Checks if |s| is a street type synonym ("street", "avenue", "road", "улица", etc.)
/// or a cardinal direction ("north", "south", "west", "east", etc.).
/// These tokens are never standalone street names — they are always modifiers.
bool IsStreetSynonymOrAffixOnly(strings::UniString const & s);

/// Normalizes both str and substr, and then returns true if substr is found in str.
/// Used in native platform code for search in localized strings (cuisines, categories, strings etc.).
bool ContainsNormalized(std::string const & str, std::string const & substr);

// This class can be used as a filter for street tokens.  As there can
// be street synonyms in the street name, single street synonym is
// skipped, but multiple synonyms are left as is. For example, when
// applied to ["улица", "ленина"] the filter must emit only
// ["ленина"], but when applied to ["улица", "набережная"] the filter
// must emit both tokens as is, i.e. ["улица", "набережная"].
class StreetTokensFilter
{
public:
  using Callback = std::function<void(strings::UniString const & token, size_t tag)>;

  template <typename C>
  StreetTokensFilter(C && callback, bool withMisprints)
    : m_callback(std::forward<C>(callback))
    , m_withMisprints(withMisprints)
  {}

  // Puts token to the filter. Filter checks following cases:
  // * when |token| is the first street synonym met so far, it's delayed
  // * when |token| is the second street synonym met so far,
  //   callback is called for the |token| and for the previously delayed token
  // * otherwise, callback is called for the |token|
  void Put(strings::UniString const & token, bool isPrefix, size_t tag);

private:
  Callback m_callback;
  bool m_withMisprints = false;
};

// D-A-CH countries have special street suffixes processing.
using String2StringMap = std::map<strings::UniString, strings::UniString>;
String2StringMap const & GetDACHStreets();

}  // namespace search
