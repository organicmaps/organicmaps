#pragma once

#include "search-v2/levenshtein_dfa_cache.hpp"
#include "search-v2/settings.hpp"

#include "base/buffer_vector.hpp"

#include <cstdint>
#include <string>

namespace search::v2
{

class Tokenizer
{
public:
  /// SamplesGenerator enumerates all {token} x {predicate} combinations, so Set() keeps
  /// only the first kMaxTokens tokens of a longer query.
  static constexpr size_t kMaxTokens = 10;

  explicit Tokenizer(SettingsHandle const & settings) : m_settings(settings) {}

  void AppendTokens(std::string const & str);

  void Clear();
  bool Set(std::string const & query);

  size_t GetCount() const { return m_tokens.size(); }
  /// The length of the words of the query after the first kMaxTokens: no result takes them.
  size_t GetCutTokensSize() const { return m_cutSize; }

  strings::UniString const & GetToken(size_t i) const { return m_tokens[i]; }
  std::string const & GetTokenUtf8(size_t i) const { return m_tokensUtf8[i]; }

  template <class FnT>
  void ForEachToken(FnT && fn) const
  {
    for (auto const & e : m_tokens)
      fn(e);
  }

  bool IsPrefix(size_t i) const { return i + 1 == m_tokens.size() && !m_prefix.empty(); }
  bool IsHNPrefix(size_t i) const { return i + 1 == m_tokens.size() && (!m_prefix.empty() || m_lastHNSeparator); }
  bool IsStreetOrdinal(size_t i) const { return m_streetOrdinals[i] != 0; }
  /// @return true for a street letter next to a street type or a direction: the name of a street, "avenue d 5",
  /// "m street", which a sample leaves out for free like the other stop words, removed by Set().
  /// @see SettingsHandle::IsStreetLetter, SettingsHandle::IsStreetLetterName for the names.
  bool IsOptional(size_t i) const { return m_optional[i] != 0; }

  /// A bit for every token of a query.
  using TokensMask = uint32_t;
  static constexpr TokensMask kAllTokens = ~TokensMask{0};

  /// @param[in] dfaCache  Gives the automata of the tokens, built for the search in the tries before.
  /// @param[in] mask      The tokens to match.
  /// @return The number of the tokens which match a token of src, each one its own.
  size_t GetMatchedCount(Tokenizer const & src, LevenshteinDFACache & dfaCache, TokensMask mask = kAllTokens) const;
  size_t GetHNMatchedFactor(std::string const & hn, int hnIndex) const;

private:
  using TString = strings::UniString;
  using TVector = buffer_vector<TString, 32>;

  /// @return Last char if not empty or 0.
  strings::UniChar Tokenize(std::string const & str);
  /// Abbreviations with name expansions are kept even when they are stopwords.
  bool IsStopWord(TString const & token) const;
  void MarkStreetOrdinals(std::string const & query);

  TVector m_tokens;
  buffer_vector<uint8_t, 32> m_streetOrdinals;
  buffer_vector<uint8_t, 32> m_optional;
  mutable std::vector<LevenshteinDFACache::Ptr> m_dfas;
  TString m_prefix;
  bool m_lastHNSeparator = false;
  size_t m_cutSize = 0;

  buffer_vector<std::string, 32> m_tokensUtf8;
  SettingsHandle m_settings;
};

}  // namespace search::v2
