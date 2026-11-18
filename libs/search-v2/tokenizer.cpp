#include "search-v2/tokenizer.hpp"

#include "search-v2/name_search_index.hpp"

#include "indexer/search_delimiters.hpp"
#include "indexer/search_string_utils.hpp"

#include "base/dfa_helpers.hpp"
#include "base/levenshtein_dfa.hpp"
#include "base/stl_helpers.hpp"

#include <algorithm>
#include <limits>
#include <string_view>

namespace search::v2
{

void Tokenizer::AppendTokens(std::string const & str)
{
  // Skip the same stopwords as Set(), so a name and a query count their tokens alike.
  size_t const first = m_tokens.size();
  SplitUniString(NormalizeAndSimplifyString(str), [this](strings::UniString && s) { m_tokens.push_back(std::move(s)); },
                 Delimiters());
  auto const isStopWord = [this](TString const & s) { return IsStopWord(s); };
  // A name of stop words only keeps them, and a street named by a letter.
  if (!std::all_of(m_tokens.begin() + first, m_tokens.end(), isStopWord) &&
      !m_settings.IsStreetLetterName(m_tokens.begin() + first, m_tokens.end()))
  {
    m_tokens.erase(std::remove_if(m_tokens.begin() + first, m_tokens.end(), isStopWord), m_tokens.end());
  }
  m_streetOrdinals.resize(m_tokens.size(), 0);
  m_optional.resize(m_tokens.size(), 0);
}

bool Tokenizer::IsStopWord(TString const & token) const
{
  return m_settings.IsStopWord(token) && m_settings.GetQuerySynonyms(token).empty();
}

void Tokenizer::Clear()
{
  m_tokens.clear();
  m_streetOrdinals.clear();
  m_optional.clear();
  m_dfas.clear();
  m_tokensUtf8.clear();
  m_prefix.clear();

  m_lastHNSeparator = false;
  m_cutSize = 0;
}

strings::UniChar Tokenizer::Tokenize(std::string const & str)
{
  strings::UniString const uniQuery = NormalizeAndSimplifyString(str);

  SplitUniString(uniQuery, [this](strings::UniString && s) { m_tokens.push_back(std::move(s)); }, Delimiters());
  m_streetOrdinals.resize(m_tokens.size(), 0);

  return uniQuery.empty() ? 0 : uniQuery.back();
}

void Tokenizer::MarkStreetOrdinals(std::string const & query)
{
  // Preserve explicit ordinal endings before normalization turns й into the stopword и.
  // Keep the indexed numeric token unchanged: only its HOUSE interpretation is excluded.
  using Iter = utf8::unchecked::iterator<std::string::const_iterator>;
  strings::TokenizeIterator<Delimiters, Iter> token(query.begin(), query.end(), Delimiters());
  std::string_view previous;
  for (; token; ++token)
  {
    std::string_view const current = *token;
    auto const suffix = strings::MakeLowerCase(std::string(current));
    bool const ordinal = suffix == "й" || suffix == "я" || suffix == "е" || suffix == "ы";
    if (ordinal && !previous.empty() && base::AllOf(previous, strings::IsASCIIDigit<char>))
    {
      auto const * end = previous.data() + previous.size();
      bool const adjacent = std::all_of(end, current.data(), [](char c) { return c == '-' || c == ' ' || c == '\t'; });
      // Spaced я/е can be house-number letters; their ordinal forms need a hyphen.
      bool const ordinalSeparator =
          suffix == "й" || suffix == "ы" || std::find(end, current.data(), '-') != current.data();
      if (adjacent && ordinalSeparator)
      {
        // Count with the same normalizer/splitter as the complete query: Unicode expansion,
        // punctuation and possessives can change the number of preceding tokens.
        size_t count = 0;
        auto const prefix = NormalizeAndSimplifyString(std::string_view(query.data(), end - query.data()));
        SplitUniString(prefix, [&](auto const &) { ++count; }, Delimiters());
        if (count > m_streetOrdinals.size())
          return;
        ASSERT_GREATER(count, 0, (query));
        m_streetOrdinals[count - 1] = 1;
      }
    }
    previous = current;
  }
}

bool Tokenizer::Set(std::string const & query)
{
  Clear();

  auto const lastChar = Tokenize(query);
  if (m_tokens.empty())
    return false;
  bool lastPrefix = !Delimiters()(lastChar);
  m_lastHNSeparator = (lastChar == '-' || lastChar == '/' || lastChar == '\\');

  size_t constexpr maxSize = 32;
  if (m_tokens.size() > maxSize)
  {
    for (size_t i = maxSize; i < m_tokens.size(); ++i)
      if (!IsStopWord(m_tokens[i]))
        m_cutSize += m_tokens[i].size();
    m_tokens.resize(maxSize);
    m_streetOrdinals.resize(maxSize);
    lastPrefix = false;
  }
  MarkStreetOrdinals(query);

  // Store last prefix.
  uint8_t prefixOrdinal = 0;
  if (lastPrefix)
  {
    m_prefix = m_tokens.back();
    m_tokens.pop_back();
    prefixOrdinal = m_streetOrdinals.back();
    m_streetOrdinals.pop_back();
  }

  // Remove stopwords and return prefix back, if needed.
  // Cases when query's prefix is a stopword's prefix is handled in SamplesGenerator
  // A query of stop words only keeps them: a name may be made of them, like the town "Die".
  bool const stopWordsOnly =
      m_prefix.empty() && base::AllOf(m_tokens, [this](TString const & s) { return IsStopWord(s); });
  // A letter next to a street type or a direction may be the name of the street, @see IsOptional. The prefix is
  // the token after the last one.
  size_t const count = m_tokens.size();
  buffer_vector<uint8_t, 32> streetLike;
  streetLike.resize(count + 1, 0);
  for (size_t i = 0; i < count; ++i)
    streetLike[i] = m_settings.IsStreetLike(m_tokens[i]);
  streetLike[count] = !m_prefix.empty() && m_settings.IsStreetLike(m_prefix);
  auto const isStreetLetter = [&](TString const & token, size_t i)
  { return m_settings.IsStreetLetter(token) && ((i > 0 && streetLike[i - 1]) || streetLike[i + 1]); };

  m_optional.clear();
  m_optional.resize(count, 0);
  size_t kept = 0;
  for (size_t i = 0; i < count; ++i)
  {
    bool optional = false;
    if (!stopWordsOnly && IsStopWord(m_tokens[i]))
    {
      if (!isStreetLetter(m_tokens[i], i))
        continue;
      optional = true;
    }
    if (kept != i)
      m_tokens[kept] = std::move(m_tokens[i]);
    m_optional[kept] = optional;
    m_streetOrdinals[kept++] = m_streetOrdinals[i];
  }
  m_tokens.resize(kept);
  m_streetOrdinals.resize(kept);
  m_optional.resize(kept);
  if (!m_prefix.empty())
  {
    m_tokens.push_back(m_prefix);
    m_streetOrdinals.push_back(prefixOrdinal);
    // The prefix has a token before it only.
    m_optional.push_back(IsStopWord(m_prefix) && m_settings.IsStreetLetter(m_prefix) && count > 0 &&
                         streetLike[count - 1]);
  }

  if (m_tokens.size() > kMaxTokens)
  {
    for (size_t i = kMaxTokens; i < m_tokens.size(); ++i)
      m_cutSize += m_tokens[i].size();
    m_tokens.resize(kMaxTokens);
    m_streetOrdinals.resize(kMaxTokens);
    m_optional.resize(kMaxTokens);
    // The last kept token is followed by the cut ones, so it is a complete token.
    m_prefix.clear();
    m_lastHNSeparator = false;
  }

  // Fill UTF-8 tokens container.
  m_tokensUtf8.reserve(m_tokens.size());
  for (auto const & e : m_tokens)
    m_tokensUtf8.push_back(strings::ToUtf8(e));

  return !m_tokens.empty();
}

size_t Tokenizer::GetMatchedCount(Tokenizer const & src, LevenshteinDFACache & dfaCache, TokensMask mask) const
{
  size_t const count = m_tokens.size();
  // Reuse query automata across all candidate names; AppendTokens-only instances never take them.
  m_dfas.reserve(count);
  while (m_dfas.size() < count)
  {
    auto const & token = m_tokens[m_dfas.size()];
    m_dfas.push_back(dfaCache.Get(token, static_cast<uint8_t>(index::NamesSearchIndex::GetErrorsCount(token))));
  }
  // A token out of the mask is like a matched one.
  std::vector<bool> used(count, false);
  size_t toMatch = count;
  for (size_t i = 0; i < std::min<size_t>(count, sizeof(TokensMask) * 8); ++i)
  {
    if ((mask >> i & 1) == 0)
    {
      used[i] = true;
      --toMatch;
    }
  }
  if (toMatch == 0)
    return 0;
  size_t res = 0;

  auto const & vec = src.m_tokens;
  for (size_t j = 0; j < vec.size(); ++j)
  {
    size_t best = count;
    size_t score = std::numeric_limits<size_t>::max();
    for (size_t i = 0; i < count; ++i)
    {
      if (used[i])
        continue;

      bool const isPrefix = IsPrefix(i);

      auto state = m_dfas[i]->Begin();
      size_t const chars = isPrefix ? std::min(vec[j].size(), m_tokens[i].size()) : vec[j].size();
      strings::DFAMove(state, vec[j].begin(), vec[j].begin() + chars);
      size_t const locScore = state.ErrorsMade();
      if (state.Accepts() && locScore < score)
      {
        score = locScore;
        best = i;
      }
    }

    if (best < count)
    {
      used[best] = true;
      if (++res == toMatch)
        return res;
    }
  }

  return res;
}

size_t Tokenizer::GetHNMatchedFactor(std::string const & hn, int hnIndex) const
{
  if (hnIndex >= 0)
  {
    // Query tokens are normalized: compare them with the same form of the house number ("12A").
    auto const normalized = strings::ToUtf8(NormalizeAndSimplifyString(hn));
    auto const & token = GetTokenUtf8(hnIndex);
    if (IsHNPrefix(hnIndex) ? normalized.starts_with(token) : normalized == token)
      return 2;
  }

  return 1;
}

}  // namespace search::v2
