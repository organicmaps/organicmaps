#pragma once

#include "search-v2/decl.hpp"
#include "search-v2/levenshtein_dfa_cache.hpp"
#include "search-v2/settings.hpp"

#include "base/buffer_vector.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace search::v2
{

/// The tokens of a name: its normalized words without the stop words, like the tokens of a query, so a name and a
/// query count their tokens alike, @see Tokenizer.
class Tokens
{
public:
  using TString = strings::UniString;

  Tokens() = default;
  Tokens(SettingsHandle const & settings, std::string_view str) { Append(settings, str); }

  /// Appends the tokens of the string. A string of stop words only keeps them, and a street named by a letter: "Die",
  /// "M Street".
  void Append(SettingsHandle const & settings, std::string_view str);

  size_t GetCount() const { return m_tokens.size(); }
  TString const & GetToken(size_t i) const { return m_tokens[i]; }

  template <class FnT>
  void ForEachToken(FnT && fn) const
  {
    for (auto const & e : m_tokens)
      fn(e);
  }

protected:
  // The matchers of a query read the tokens of a name.
  friend class Tokenizer;
  using TVector = buffer_vector<TString, 32>;

  /// Abbreviations with name expansions are kept even when they are stopwords.
  static bool IsStopWord(SettingsHandle const & settings, TString const & token);

  TVector m_tokens;
};

/// The tokens of a query and their roles: a prefix in process, street ordinals and letters, the words before the
/// stop words were dropped.
class Tokenizer : public Tokens
{
public:
  /// SamplesGenerator enumerates all {token} x {predicate} combinations, so Set() keeps
  /// only the first kMaxTokens tokens of a longer query.
  static constexpr size_t kMaxTokens = 10;
  /// The words of a longer query are left out. The ones after the first kMaxTokens are the bits of a mask,
  /// @see SearchContext::GetAddressCutTokens.
  static constexpr size_t kMaxWords = 32;
  static_assert(kMaxWords - kMaxTokens <= 32);

  explicit Tokenizer(SettingsHandle const & settings) : m_settings(settings) {}

  void Clear();
  bool Set(std::string const & query);

  /// The length of the words of the query: the tokens and the ones after them.
  size_t GetSize() const { return m_size; }
  /// The length of the words of the query after the first kMaxTokens: no sample takes them.
  size_t GetCutTokensSize() const { return m_cutSize; }
  /// The words of the query after the first kMaxTokens, without the ones after its first kMaxWords. A result takes
  /// the ones which its address has, @see SearchContext::GetAddressCutTokens: the tail of a long address is its
  /// places, its postcode and its country.
  std::vector<TString> const & GetCutTokens() const { return m_cutTokens; }
  /// @return true for the last cut token of a query in process: a start of a word.
  bool IsCutPrefix(size_t i) const { return m_cutPrefix && i + 1 == m_cutTokens.size(); }

  std::string const & GetTokenUtf8(size_t i) const { return m_tokensUtf8[i]; }

  bool IsPrefix(size_t i) const { return i + 1 == m_tokens.size() && !m_prefix.empty(); }
  bool IsHNPrefix(size_t i) const { return i + 1 == m_tokens.size() && (!m_prefix.empty() || m_lastHNSeparator); }
  bool IsStreetOrdinal(size_t i) const { return m_streetOrdinals[i] != 0; }
  /// @return true for a street letter next to a street type or a direction: the name of a street, "avenue d 5",
  /// "m street", which a sample leaves out for free like the other stop words, removed by Set(). Also for a stop
  /// word which is a direction alias at the start of a query or after a number: "s" of "100 s fairfax st".
  /// @see SettingsHandle::IsStreetLetter, SettingsHandle::IsStreetLetterName for the names.
  bool IsOptional(size_t i) const { return m_optional[i] != 0; }
  /// @return true for the letter of the house number before it or of its building, "а" of "Ленина 10 а" and "к" of
  /// "16 к 2": a sample does not leave it out for free. A letter in process may be the start of a word.
  bool IsHouseLetter(size_t i) const;

  /// A bit for every token of a query.
  using TokensMask = uint32_t;
  static constexpr TokensMask kAllTokens = ~TokensMask{0};

  /// A route which a query names by a type of a road and a number, with the word of its system before them or without
  /// it: "state rd 1", "county route 55", "u.s. hwy 22", "route 9".
  struct Route
  {
    TokensMask m_tokens = 0;
    /// @see street::GetRouteKey: of the system of the route, or of its number alone for a route without the word of
    /// one, "route 9" is "US 9", "NY 9" or "CR 9".
    std::string m_key;
    /// The tokens as a name, and the name with the directions next to them: "us highway 1", "us highway 1 south". The
    /// road of the ref "US 1" is of both.
    std::vector<std::string> m_names;
  };
  /// @return The first route of the query, nothing when it names none: "state street 1", "county road", "road 5".
  std::optional<Route> const & GetRoute() const { return m_route; }
  /// @return The count of the words of the query as Set() got them, with the stop words and the units which are no
  /// tokens.
  size_t GetWordsCount() const { return m_words.size(); }

  /// @param[in] dfaCache  Gives the automata of the tokens, built for the search in the tries before.
  /// @param[in] mask      The tokens to match.
  /// @param[in] exact     The tokens which match without errors only.
  /// @return The number of the tokens which match a token of src, each one its own: the most of such pairs.
  size_t GetMatchedCount(Tokens const & src, LevenshteinDFACache & dfaCache, TokensMask mask = kAllTokens,
                         TokensMask exact = 0) const;
  /// The tokens of the query which the words of a string match, a mask a word.
  using WordsTokens = buffer_vector<TokensMask, 16>;
  /// Appends the tokens of the mask which the words of src match without errors (as they are, by a synonym, the last
  /// token in process by its start) to words, for the words which match one.
  void AddExactWords(Tokens const & src, LevenshteinDFACache & dfaCache, TokensMask mask, WordsTokens & words) const;
  /// @return true if every token of the mask has a word of its own: "lee lee" is two words of "Lee Lee's Baked Goods"
  /// and one word of "Lee Street".
  static bool HasOwnWords(WordsTokens const & words, TokensMask mask);
  /// @return true if the tokens of the mask, in their order, match the tokens of src one by one: "tower london" are
  /// the tokens of "Tower London", not of "London Tower". The last token in process matches a whole token only:
  /// "tisza" is no full name of "Tiszaalpár".
  bool MatchesInOrder(Tokens const & src, LevenshteinDFACache & dfaCache, TokensMask mask) const;
  /// @return true if the tokens of the mask, in their order, match a run of the tokens of src one by one, at its start
  /// or inside it: "notre dame paris" of "Cathédrale Notre Dame Paris". The last token in process matches the start of
  /// a token: "california acad" of "California Academy of Sciences".
  bool MatchesRun(Tokens const & src, LevenshteinDFACache & dfaCache, TokensMask mask) const;
  /// @return The number of the tokens of src which are tokens of the mask, without typos: "ice cream shop" has both
  /// tokens of "Ice Cream". The last token of a query in process may be the start of one.
  size_t GetTokensOf(Tokens const & src, TokensMask mask = kAllTokens) const;
  /// @return The tokens of the mask which name src in full, 0 when a token of src is none of them or has no token
  /// of its own: one "baden" does not name "Baden-Baden". A token names a word like the search finds it: with its
  /// typos, by its abbreviation, the last token in process by its start.
  TokensMask GetNamingTokens(Tokens const & src, LevenshteinDFACache & dfaCache, TokensMask mask) const;
  /// @return true if the tokens of the house number are the house tokens of the query, one by one: "21.1" is
  /// "21 1", while the house "21" leaves out the "1". A typed number is its own house, not its completions.
  bool IsHouseNumber(std::string const & hn, TokensMask house) const;
  /// @return How the words of the tokens of the mask begin the name, @see NameStart: their words in a row with the
  /// stop words before and between them, "Im Gässle" is no name of "gässle", which the tokens name in full without
  /// its stop word. No when a token out of the mask is among them. The last word of a query in process is a prefix.
  NameStart GetNameStart(std::string_view name, TokensMask mask) const;

private:
  /// @return Last char if not empty or 0.
  strings::UniChar Tokenize(std::string const & str);
  bool IsStopWord(TString const & token) const { return Tokens::IsStopWord(m_settings, token); }
  void PrepareDFAs(LevenshteinDFACache & dfaCache) const;
  /// @return The errors of the query token i which matches the token: a prefix token matches a start of it,
  /// like in the trie of the index, with the fewest errors, or the whole token only when \a whole.
  std::optional<size_t> MatchToken(size_t i, TString const & token, bool whole = false) const;
  void MarkStreetOrdinals(std::string const & query);
  /// @return true for a token which may be a house number, "200" or "200a", and is no ordinal: "2nd".
  bool IsNumber(size_t i) const;
  void FindRoute();

  // The words of the query as Set() got them, before it removes the stop words and cuts the tokens.
  std::vector<TString> m_words;
  bool m_lastWordPrefix = false;
  buffer_vector<uint8_t, 32> m_streetOrdinals;
  buffer_vector<uint8_t, 32> m_optional;
  // The index in m_words of every token.
  buffer_vector<uint8_t, 32> m_tokenWords;

  /// @name Caches filled in PrepareDFAs.
  /// @{
  mutable std::vector<LevenshteinDFACache::Ptr> m_dfas;
  // The street type keys of the tokens which are street types, sorted, @see SettingsHandle::GetStreetKeys.
  mutable std::vector<std::vector<TString>> m_streetKeys;
  // The words which the tokens stand for as abbreviations, sorted, @see SettingsHandle::GetQuerySynonyms.
  mutable std::vector<std::vector<TString>> m_synonyms;
  // The numbers of the tokens which name one: "23" of "23rd", "1" of "first", @see SettingsHandle::GetNumber.
  mutable std::vector<std::optional<TString>> m_numbers;
  /// @}

  std::optional<Route> m_route;
  TString m_prefix;
  bool m_lastHNSeparator = false;
  size_t m_size = 0;
  size_t m_cutSize = 0;
  std::vector<TString> m_cutTokens;
  bool m_cutPrefix = false;

  buffer_vector<std::string, 32> m_tokensUtf8;
  SettingsHandle m_settings;
};

}  // namespace search::v2
