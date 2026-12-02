#include "testing/testing.hpp"

#include "search-v2/ranges.hpp"
#include "search-v2/trie.hpp"

#include "base/levenshtein_dfa.hpp"
#include "base/stl_helpers.hpp"
#include "base/string_utils.hpp"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace trie_tests
{
using namespace search::v2::ds::trie;

// A trie of sorted words in the layout of SuccinctTrieReader: the nodes in BFS order, the children of a node in
// a row. A node is a prefix of the words: a level of the BFS is its prefixes of one length in the sorted order.
class MemTrieReader
{
public:
  explicit MemTrieReader(std::vector<std::string> const & words)
  {
    m_nodes.emplace_back();
    for (size_t length = 1;; ++length)
    {
      std::set<std::string> level;
      for (auto const & word : words)
        if (word.size() >= length)
          level.insert(word.substr(0, length));
      if (level.empty())
        break;
      m_nodes.insert(m_nodes.end(), level.begin(), level.end());
    }

    for (auto const & node : m_nodes)
    {
      m_chars.push_back(node.empty() ? 0 : static_cast<CharT>(node.back()));
      m_endings.push_back(std::binary_search(words.begin(), words.end(), node));
      m_leafs.push_back(std::count_if(words.begin(), words.end(), [&](auto const & w) { return w.starts_with(node); }));
      auto const isChild = [&](std::string const & s) { return s.size() == node.size() + 1 && s.starts_with(node); };
      auto const first = std::find_if(m_nodes.begin(), m_nodes.end(), isChild);
      m_children.emplace_back(first - m_nodes.begin(), std::count_if(first, m_nodes.end(), isChild));
    }
  }

  CharT GetChar(NodeID id) const { return m_chars[id]; }
  void GetChars(NodeID first, NodeID count, CharT * chars) const { std::copy_n(m_chars.begin() + first, count, chars); }
  TokenID GetLeafsCount(NodeID id) const { return m_leafs[id]; }
  bool HasEnding(NodeID id) const { return m_endings[id]; }
  std::pair<NodeID, NodeID> GetChildStartSize(NodeID id) const { return m_children[id]; }

private:
  std::vector<std::string> m_nodes;
  std::vector<CharT> m_chars;
  std::vector<bool> m_endings;
  std::vector<TokenID> m_leafs;
  std::vector<std::pair<NodeID, NodeID>> m_children;
};

// The distance of LevenshteinDFA: a transposition of neighbours is one error, and no char is edited twice.
size_t GetDistance(strings::UniString const & a, strings::UniString const & b)
{
  std::vector<std::vector<size_t>> d(a.size() + 1, std::vector<size_t>(b.size() + 1));
  for (size_t i = 0; i <= a.size(); ++i)
    d[i][0] = i;
  for (size_t j = 0; j <= b.size(); ++j)
    d[0][j] = j;
  for (size_t i = 1; i <= a.size(); ++i)
  {
    for (size_t j = 1; j <= b.size(); ++j)
    {
      d[i][j] = std::min({d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1)});
      if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1])
        d[i][j] = std::min(d[i][j], d[i - 2][j - 2] + 1);
    }
  }
  return d[a.size()][b.size()];
}

UNIT_TEST(SearchV2_TrieCorrectionsAgainstBruteForce)
{
  using Range = std::pair<TokenID, TokenID>;
  // ASCII, 2-, 3- and 4-byte chars, the words with the first octet of a char in common, the prefixes of words.
  // The words with a char of another writing system: "ca東e" is one typo away from "cafe", "東a都" from "東都".
  std::vector<std::string> words = {"12",     "123",   "1234",   "12ab",  "a",     "ab",   "abc",    "amin",
                                    "main",   "maine", "man",    "mann",  "cafe",  "café", "cafè",   "strasse",
                                    "straße", "лена",  "ленина", "улиц",  "улица", "東京", "東京都", "東都",
                                    "😀",     "😀a",   "a😀",    "ca東e", "cаfe",  "東a都"};
  std::sort(words.begin(), words.end());
  TEST(std::adjacent_find(words.begin(), words.end()) == words.end(), ());
  Trie<MemTrieReader> const trie(std::make_unique<MemTrieReader>(words));

  // A token is the number of its word in the sorted order.
  for (TokenID id = 0; id < words.size(); ++id)
  {
    TEST_EQUAL(trie.GetToken(id), words[id], ());
    TEST_EQUAL(trie.TokenSearch(words[id]), Range(id, id + 1), ());
  }
  TEST_EQUAL(trie.GetLastTokenString(), words.back(), ());
  for (auto const & word : words)
  {
    // Every prefix, by bytes: the words which start with it.
    for (size_t length = 1; length <= word.size(); ++length)
    {
      auto const prefix = word.substr(0, length);
      auto const first = std::lower_bound(words.begin(), words.end(), prefix);
      auto const last = std::find_if_not(first, words.end(), [&](auto const & w) { return w.starts_with(prefix); });
      TEST_EQUAL(trie.PrefixSearch(prefix), Range(first - words.begin(), last - words.begin()), (prefix));
    }
  }
  Range const notFound(kSpecialTokenID, 0);
  TEST_EQUAL(trie.TokenSearch("ma"), notFound, ());
  TEST_EQUAL(trie.TokenSearch("mains"), notFound, ());
  TEST_EQUAL(trie.PrefixSearch("mx"), notFound, ());
  TEST_EQUAL(trie.PrefixSearch("улицы"), notFound, ());

  // The errors of a word, or of the best prefix of it for a prefix search, after the prefix of the start node. The
  // search walks the chars of its writing systems only: a word, or a prefix of it, with another char is not matched.
  auto const check = [&](std::string const & query, uint8_t errors, std::string const & start, Scripts scripts)
  {
    auto const uniQuery = strings::MakeUniString(query);
    strings::LevenshteinDFA const dfa(uniQuery, errors);
    auto const getDistance = [&](strings::UniString const & s)
    {
      bool const walked = base::AllOf(s, [&](auto c) { return HasScript(scripts, GetFirstOctet(c)); });
      return walked ? GetDistance(uniQuery, s) : std::numeric_limits<size_t>::max();
    };
    std::map<TokenID, size_t> expectedTokens, expectedPrefixes;
    for (TokenID id = 0; id < words.size(); ++id)
    {
      if (!words[id].starts_with(start))
        continue;
      auto const rest = strings::MakeUniString(words[id].substr(start.size()));
      size_t const whole = getDistance(rest);
      if (whole <= errors)
        expectedTokens[id] = whole;
      size_t best = whole;
      for (size_t length = 0; length < rest.size(); ++length)
        best = std::min(best, getDistance(strings::UniString(rest.begin(), rest.begin() + length)));
      if (best <= errors)
        expectedPrefixes[id] = best;
    }

    auto const startNode = trie.TraverseToken(start);
    TEST(startNode.IsValid(), (start));
    std::map<TokenID, size_t> tokens, prefixes;
    trie.TokenCorrectionSearch(dfa, errors, [&](TokenID id, size_t err)
    { TEST(tokens.emplace(id, err).second, (query, id)); }, startNode, scripts);
    trie.PrefixCorrectionSearch(dfa, errors, [&](TokenID id, size_t err)
    { TEST(prefixes.emplace(id, err).second, (query, id)); }, startNode, scripts);
    TEST_EQUAL(tokens, expectedTokens, (query, errors, start, scripts));
    TEST_EQUAL(prefixes, expectedPrefixes, (query, errors, start, scripts));
  };

  for (auto const * query : {"main", "mian", "amni", "cafe", "café", "strase", "straße", "улица", "ленина", "улца",
                             "東都", "京", "😀", "a😀", "😀b", "zzzz"})
  {
    for (uint8_t errors = 0; errors <= 2; ++errors)
    {
      check(query, errors, "", kAllScripts);
      check(query, errors, "", GetScripts(strings::MakeUniString(query)));
    }
  }
  // A search after the digits of a street name, @see NamesSearchIndex::CorrectionsSearch.
  for (auto const * query : {"3", "34", "ab", "b"})
  {
    for (uint8_t errors = 0; errors <= 1; ++errors)
    {
      check(query, errors, "12", kAllScripts);
      check(query, errors, "12", GetScripts(strings::MakeUniString(query)));
    }
  }
}

UNIT_TEST(SearchV2_TrieScripts)
{
  auto const scripts = [](std::string const & s) { return GetScripts(strings::MakeUniString(s)); };

  // The first octet of a char is the one of its UTF-8.
  for (auto const * s : {"a", "é", "я", "ա", "ش", "ก", "ქ", "あ", "東", "한", "😀"})
  {
    auto const c = strings::MakeUniString(s);
    TEST_EQUAL(c.size(), 1, (s));
    TEST_EQUAL(GetFirstOctet(c[0]), static_cast<CharT>(s[0]), (s));
    TEST(std::has_single_bit(scripts(s)), (s));
  }

  // The letters of Latin, Greek and Cyrillic look alike and stand for each other in names: one writing system.
  TEST_EQUAL(scripts("cafe"), scripts("кафе"), ());
  TEST_EQUAL(scripts("cafe"), scripts("καφέ"), ());
  TEST_EQUAL(scripts("cafe"), scripts("café 12"), ());
  // Kana and the ideographs are one too.
  TEST_EQUAL(scripts("とうきょう"), scripts("東京"), ());

  TEST_NOT_EQUAL(scripts("cafe"), scripts("東京"), ());
  TEST_NOT_EQUAL(scripts("cafe"), scripts("مقهى"), ());
  TEST_NOT_EQUAL(scripts("东京"), scripts("도쿄"), ());
  // A token of two writing systems has both.
  TEST_EQUAL(scripts("cafe東京"), scripts("cafe") | scripts("東京"), ());
  TEST_EQUAL(scripts(""), 0, ());

  // The ASCII chars are of every writing system: "قطعةE", "東京2".
  TEST(HasScript(scripts("東京"), 'e'), ());
  TEST(HasScript(scripts("قطعة"), '2'), ());
  TEST(!HasScript(scripts("東京"), static_cast<CharT>("я"[0])), ());
  TEST(!HasScript(scripts("cafe"), static_cast<CharT>("東"[0])), ());
  TEST(HasScript(scripts("cafe"), static_cast<CharT>("я"[0])), ());
}

UNIT_TEST(SearchV2_RangesHolderKeepsMinimum)
{
  search::v2::util::RangesHolder<uint32_t, uint16_t> ranges;
  std::map<uint32_t, uint16_t> expected;
  auto const fill = [&](uint32_t beg, uint32_t end, uint16_t err)
  {
    for (; beg < end; ++beg)
      expected[beg] = err;
  };
  auto const check = [&]()
  {
    std::map<uint32_t, uint16_t> errors;
    uint32_t last = 0;
    ranges.ForEach([&](uint32_t beg, uint32_t end, uint16_t err)
    {
      // Sorted, without overlaps.
      TEST_LESS(beg, end, ());
      TEST_LESS_OR_EQUAL(last, beg, ());
      last = end;
      for (; beg < end; ++beg)
        errors[beg] = err;
    });
    TEST_EQUAL(errors, expected, ());
  };

  ranges.Add(0, 10, 3);
  ranges.Add(5, 15, 1);
  ranges.Add(2, 4, 0);
  ranges.Add(20, 25, 2);
  fill(0, 2, 3);
  fill(2, 4, 0);
  fill(4, 5, 3);
  fill(5, 15, 1);
  fill(20, 25, 2);
  check();

  // A bigger error inside a range, a range over a gap.
  ranges.Add(6, 8, 5);
  ranges.Add(12, 22, 0);
  fill(12, 22, 0);
  check();
}
}  // namespace trie_tests
