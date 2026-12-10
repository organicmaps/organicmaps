#pragma once

#include "search-v2/ranges.hpp"

#include "base/assert.hpp"
#include "base/levenshtein_dfa.hpp"
#include "base/string_utils.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <memory>
#include <stack>
#include <string>
#include <tuple>
#include <vector>

#include <utf8.h>

namespace search::v2::ds
{

namespace trie
{

using CharT = uint8_t;
using NodeID = uint32_t;
using TokenID = uint32_t;  // Token id, same as Leaf id, same as cumulative subtree size

constexpr NodeID kSpecialNodeID = std::numeric_limits<NodeID>::max();
// A child per value of a char.
constexpr NodeID kMaxChildren = 256;
constexpr TokenID kSpecialTokenID = std::numeric_limits<TokenID>::max();

/// The writing systems of chars, a bit each. A typo of a letter is a letter of its writing system, so a search with
/// typos walks only the chars of the writing systems of its token: the names of a map of the world are in all of
/// them, and a token with an error left takes any char. The alphabets whose letters look alike and stand for each
/// other in names, Latin, Greek and Cyrillic, are one system.
using Scripts = uint8_t;
constexpr Scripts kAllScripts = std::numeric_limits<Scripts>::max();

/// @return The writing system of the chars whose UTF-8 starts with the octet: the trie has the octets of the chars.
constexpr Scripts GetScript(CharT first)
{
  // U+0000 - U+04FF: Latin, Greek, Cyrillic.
  if (first < 0xD4)
    return 1 << 0;
  // U+0500 - U+07FF: Armenian, Hebrew, Arabic, Syriac, Thaana, NKo.
  if (first < 0xE0)
    return 1 << 1;
  // U+0800 - U+0FFF: the Indic scripts, Thai, Lao, Tibetan.
  if (first == 0xE0)
    return 1 << 2;
  // U+1000 - U+1FFF: Myanmar, Georgian, Hangul letters, Ethiopic, Khmer, Mongolian.
  if (first == 0xE1)
    return 1 << 3;
  // U+2000 - U+2FFF: punctuation and symbols.
  if (first == 0xE2)
    return 1 << 4;
  // U+3000 - U+9FFF: kana and the CJK ideographs.
  if (first < 0xEA)
    return 1 << 5;
  // U+A000 - U+DFFF: Yi, the Hangul syllables.
  if (first < 0xEE)
    return 1 << 6;
  // The compatibility forms and the chars of four octets.
  return 1 << 7;
}

/// @return true if the chars whose UTF-8 starts with the octet are of the writing systems. The ASCII ones are of all
/// of them: a name of any writing system has digits and Latin letters, "قطعةE" is the block E.
constexpr bool HasScript(Scripts scripts, CharT first)
{
  return first < 0x80 || (scripts & GetScript(first)) != 0;
}

/// @return The first octet of the UTF-8 of a char.
constexpr CharT GetFirstOctet(strings::UniChar c)
{
  if (c < 0x80)
    return static_cast<CharT>(c);
  if (c < 0x800)
    return static_cast<CharT>(0xC0 | (c >> 6));
  if (c < 0x10000)
    return static_cast<CharT>(0xE0 | (c >> 12));
  return static_cast<CharT>(0xF0 | (c >> 18));
}

/// @return The writing systems of the chars of a token.
inline Scripts GetScripts(strings::UniString const & token)
{
  Scripts scripts = 0;
  for (auto const c : token)
    scripts |= GetScript(GetFirstOctet(c));
  return scripts;
}

/* TReader Requirements:
 *
 * CharT GetChar(NodeID nodeID);
 * void GetChars(NodeID firstNodeID, NodeID count, CharT * chars);
 * TokenID GetLeafsCount(NodeID nodeID);
 * bool HasEnding(NodeID nodeID);
 * std::pair<NodeID, NodeID> GetChildStartSize(NodeID nodeID) const
 */

template <class TReader>
class Trie
{
public:
  explicit Trie(std::unique_ptr<TReader> trieReader) : m_trieReader(std::move(trieReader)) {}

  TReader const * GetReader() const { return m_trieReader.get(); }

  std::string GetToken(TokenID tokenID) const
  {
    std::string token;

    NodeID root = 0;
    TokenID accumulatedID = 0;

    NodeID leftID, len;
    std::tie(leftID, len) = GetChildStartSize(root);

    while (len != 0)
    {
      if (HasEnding(root))
      {
        if (tokenID == accumulatedID)
          return token;
        ++accumulatedID;
      }

      NodeID const endID = leftID + len;
      for (; leftID < endID; ++leftID)
      {
        TokenID const size = GetLeafsCount(leftID);
        if (tokenID < accumulatedID + size)
        {
          token.push_back(GetChar(leftID));
          break;
        }
        else
          accumulatedID += size;
      }

      ASSERT_LESS(leftID, endID, ());  // should exit on break

      root = leftID;
      std::tie(leftID, len) = GetChildStartSize(root);
    }

    return token;
  }

  std::string GetLastTokenString() const
  {
    TokenID const last = GetLeafsCount(0);
    return (last > 0) ? GetToken(last - 1) : std::string();
  }

  struct NodeHandle
  {
    NodeID node;
    TokenID token;

    bool IsValid() const { return node != kSpecialNodeID; }

    static NodeHandle Root() { return {0, 0}; }
    static NodeHandle Invalid() { return {kSpecialNodeID, kSpecialTokenID}; }
  };

  NodeHandle TraverseToken(std::string const & token) const
  {
    NodeHandle handle = NodeHandle::Root();
    for (CharT c : token)
    {
      handle = BinarySearch(handle, c);
      if (!handle.IsValid())
        break;
    }
    return handle;
  }

  /// @return <First tokenID, Last tokenID (exclusive)>
  std::pair<TokenID, TokenID> PrefixSearch(std::string const & token) const
  {
    NodeHandle const h = TraverseToken(token);
    if (h.IsValid())
      return {h.token, h.token + GetLeafsCount(h.node)};
    else
      return {kSpecialTokenID, 0};
  }

  /// @return <First tokenID, Last tokenID (exclusive)>
  std::pair<TokenID, TokenID> TokenSearch(std::string const & token) const
  {
    NodeHandle const h = TraverseToken(token);
    if (h.IsValid() && HasEnding(h.node))
      return {h.token, h.token + 1};
    else
      return {kSpecialTokenID, 0};
  }

  using UStringT = strings::UniString;
  using LengthT = uint16_t;  // optimize memory pressure with reasonable string length ..

  /// @param[in]  dfa         The automaton of the token with \a errorsNum errors: its construction
  /// costs as much as a search, so the caller shares it between the tries.
  /// @param[in]  errorsNum   Number of possible errors.
  /// @param[in]  startNode   Node id from which to start search. Use TraverseToken(prefix) to skip some prefix.
  /// @param[in]  scripts     The writing systems of the chars to walk, the ones of the token (@see GetScripts): a
  /// token does not match a char of another one, with a typo either.
  /// @name Traverse trie edges with the shared Levenshtein automaton.
  ///@{
  template <class FnT>
  void TokenCorrectionSearch(strings::LevenshteinDFA const & dfa, LengthT errorsNum, FnT && fn,
                             NodeHandle startNode = NodeHandle::Root(), Scripts scripts = kAllScripts) const
  {
    typename ErrorCorrectionRes::Params params{dfa, errorsNum, scripts};

    CorrectionsStack theStack;
    theStack.push({startNode, params});

    while (!theStack.empty())
    {
      auto curr = theStack.top();
      theStack.pop();

      LengthT const err = curr.GetErrorsCount();
      if (err <= errorsNum)
      {
        if (HasEnding(curr.m_node.node))
          fn(curr.m_node.token, err);
      }

      PushCorrectionsForChilds(curr, theStack);
    }
  }

  template <class FnT>
  void PrefixCorrectionSearch(strings::LevenshteinDFA const & dfa, LengthT errorsNum, FnT && fn,
                              NodeHandle startNode = NodeHandle::Root(), Scripts scripts = kAllScripts) const
  {
    typename ErrorCorrectionRes::Params params{dfa, errorsNum, scripts};

    util::RangesHolder<TokenID, LengthT> ranges;

    CorrectionsStack theStack;
    theStack.push({startNode, params});

    while (!theStack.empty())
    {
      auto curr = theStack.top();
      theStack.pop();

      LengthT const err = curr.GetErrorsCount();
      if (err <= errorsNum)
      {
        ranges.Add(curr.m_node.token, curr.m_node.token + GetLeafsCount(curr.m_node.node), err);

        if (err == 0)
          continue;
      }

      PushCorrectionsForChilds(curr, theStack);
    }

    ranges.ForEach([&fn](TokenID beg, TokenID end, LengthT err)
    {
      while (beg != end)
        fn(beg++, err);
    });
  }
  ///@}

  /// Calls fn(unichar, its last node) for the unichars that start with the node, whose char is \a first.
  template <class FnT>
  void ForEachUniChar(NodeHandle const & handle, CharT first, FnT && fn) const
  {
    // Should be the first octet in unichar.
    ASSERT_NOT_EQUAL(first & 0xC0, 0x80, ());

    UCharT c;
    c.put(first);
    // The leading ones of the first octet count all octets of a multibyte unichar.
    ForEachChainImpl(handle, first < 0x80 ? 0 : std::countl_one(first) - 1, c, fn);
  }

private:
  struct UCharT
  {
    CharT arr[4];
    uint8_t ind = 0;

    void put(CharT c)
    {
      ASSERT_LESS(ind, 4, ());
      arr[ind++] = c;
    }

    strings::UniChar get() const
    {
      CharT const * it = arr;
      return utf8::unchecked::next(it);
    }
  };

  /// @param[in] c  The octets of the unichar up to the node.
  template <class FnT>
  void ForEachChainImpl(NodeHandle const & handle, uint8_t depth, UCharT const & c, FnT && fn) const
  {
    if (depth == 0)
    {
      fn(c.get(), handle);
      return;
    }

    ForEachChild(handle, [&](NodeHandle const & h, CharT octet)
    {
      UCharT next = c;
      next.put(octet);
      ForEachChainImpl(h, depth - 1, next, fn);
    });
  }

  /// Calls fn(child, its char) for the children of the node.
  template <class FnT>
  void ForEachChild(NodeHandle const & handle, FnT && fn) const
  {
    NodeID id, count;
    std::tie(id, count) = GetChildStartSize(handle.node);
    if (count == 0)
      return;

    // The chars of the children are neighbours: one read instead of a read for every child.
    std::array<CharT, kMaxChildren> chars;
    ASSERT_LESS_OR_EQUAL(count, kMaxChildren, ());
    m_trieReader->GetChars(id, count, chars.data());

    TokenID accumulated = handle.token + (HasEnding(handle.node) ? 1 : 0);
    for (NodeID i = 0; i < count; ++i, ++id)
    {
      fn(NodeHandle{id, accumulated}, chars[i]);

      if (i + 1 < count)
        accumulated += GetLeafsCount(id);
    }
  }

  struct ErrorCorrectionRes
  {
    struct Params
    {
      Params(strings::LevenshteinDFA const & dfa, LengthT errorsNum, Scripts scripts)
        : m_dfa(dfa)
        , m_errorsNum(errorsNum)
        , m_scripts(scripts)
      {}

      strings::LevenshteinDFA const & m_dfa;
      LengthT m_errorsNum;
      Scripts m_scripts;
    };

    ErrorCorrectionRes(NodeHandle const & node, Params const & params)
      : m_node(node)
      , m_params(params)
      , m_state(params.m_dfa.Begin())
    {}

    ErrorCorrectionRes Transition(strings::UniChar ch, NodeHandle const & newNode) const
    {
      auto res = *this;
      res.m_node = newNode;
      res.m_state.Move(ch);
      return res;
    }

    bool IsValid() const { return !m_state.Rejects(); }

    LengthT GetErrorsCount() const { return m_state.Accepts() ? m_state.ErrorsMade() : m_params.m_errorsNum + 1; }

    /// @return true if the chars which start with the octet are of the writing systems of the search.
    bool HasScript(CharT first) const { return trie::HasScript(m_params.m_scripts, first); }

  public:
    NodeHandle m_node;

  private:
    Params const & m_params;
    strings::LevenshteinDFA::Iterator m_state;
  };

  // A vector: a walk pushes a few states, no blocks of a deque are allocated for them.
  using CorrectionsStack = std::stack<ErrorCorrectionRes, std::vector<ErrorCorrectionRes>>;

  template <class ContT>
  void PushCorrectionsForChilds(ErrorCorrectionRes const & curr, ContT & cont) const
  {
    ForEachChild(curr.m_node, [&](NodeHandle const & h1, CharT first)
    {
      // The chars of a first octet are of one writing system: the subtree of another one than of the token is not
      // walked, before its chars are read for the automaton.
      if (!curr.HasScript(first))
        return;
      ForEachUniChar(h1, first, [&](strings::UniChar c, NodeHandle const & h2)
      {
        auto next = curr.Transition(c, h2);
        if (next.IsValid())
          cont.push(std::move(next));
      });
    });
  }

  // Go by edge from nodeID. Return nodeID of target or kSpecialNodeID if there's no such edge.
  NodeHandle BinarySearch(NodeHandle const & nodeID, CharT const edgeChar) const
  {
    NodeID firstChild, len;
    std::tie(firstChild, len) = GetChildStartSize(nodeID.node);
    if (len == 0)
      return NodeHandle::Invalid();

    // The chars of the children are neighbours and sorted: one read instead of a read for every probe.
    std::array<CharT, kMaxChildren> chars;
    ASSERT_LESS_OR_EQUAL(len, kMaxChildren, ());
    m_trieReader->GetChars(firstChild, len, chars.data());
    auto const end = chars.begin() + len;
    auto const it = std::lower_bound(chars.begin(), end, edgeChar);
    if (it == end || *it != edgeChar)
      return NodeHandle::Invalid();

    NodeID const child = firstChild + static_cast<NodeID>(it - chars.begin());
    TokenID accumulated = nodeID.token + (HasEnding(nodeID.node) ? 1 : 0);
    for (; firstChild < child; ++firstChild)
      accumulated += GetLeafsCount(firstChild);
    return {child, accumulated};
  }

  ///@name Reader delegates.
  ///@{
  TokenID GetLeafsCount(NodeID nodeID) const { return m_trieReader->GetLeafsCount(nodeID); }

  std::pair<NodeID, NodeID> GetChildStartSize(NodeID nodeID) const { return m_trieReader->GetChildStartSize(nodeID); }

  CharT GetChar(NodeID nodeID) const { return m_trieReader->GetChar(nodeID); }

  bool HasEnding(NodeID nodeID) const { return m_trieReader->HasEnding(nodeID); }
  ///@}

  std::unique_ptr<TReader> m_trieReader;
};

}  // namespace trie
}  // namespace search::v2::ds
