#pragma once

#include "indexer/search_string_utils.hpp"

#include "base/levenshtein_dfa.hpp"
#include "base/lru_cache.hpp"
#include "base/math.hpp"
#include "base/string_utils.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string_view>

namespace search::v2
{
// What a Levenshtein automaton is made of: a token and the number of the errors allowed in it.
struct LevenshteinDFAKey
{
  strings::UniString m_token;
  uint8_t m_errors;

  bool operator==(LevenshteinDFAKey const &) const = default;
};
}  // namespace search::v2

namespace std
{
template <>
struct hash<search::v2::LevenshteinDFAKey>
{
  size_t operator()(search::v2::LevenshteinDFAKey const & key) const
  {
    std::basic_string_view<strings::UniChar> const token(key.m_token.data(), key.m_token.size());
    return math::Hash(token, key.m_errors);
  }
};
}  // namespace std

namespace search::v2
{
// The Levenshtein automata of the last tokens. A token needs its automaton for the trie of every
// index and for the ranking of the results, and the next query usually repeats the tokens of
// this one, while the automaton of a long token takes up to a third of a millisecond to construct.
// The maps of a query are searched in parallel with one cache: it is locked while an automaton is taken.
class LevenshteinDFACache
{
public:
  using Ptr = std::shared_ptr<strings::LevenshteinDFA const>;

  /// An automaton stays valid for its holder after the cache has dropped it.
  Ptr Get(strings::UniString const & token, uint8_t errors)
  {
    std::lock_guard lock(m_mutex);
    bool found;
    Ptr & dfa = m_cache.Find({token, errors}, found);
    if (!found)
      dfa = std::make_shared<strings::LevenshteinDFA const>(token, errors);
    return dfa;
  }

  /// The automaton of OM's category typo policy for a token, @see BuildLevenshteinDFA_Category.
  Ptr GetCategory(strings::UniString const & token)
  {
    std::lock_guard lock(m_mutex);
    bool found;
    Ptr & dfa = m_cache.Find({token, kCategoryPolicy}, found);
    if (!found)
      dfa = std::make_shared<strings::LevenshteinDFA const>(BuildLevenshteinDFA_Category(token));
    return dfa;
  }

private:
  // Not a number of errors: the key of the automaton of the category policy.
  static constexpr uint8_t kCategoryPolicy = 0xFF;
  // The tokens of a query (Tokenizer::kMaxTokens) with their category automata and some of their synonyms.
  static constexpr size_t kSize = 32;

  LruCache<LevenshteinDFAKey, Ptr> m_cache{kSize};
  std::mutex m_mutex;
};
}  // namespace search::v2
