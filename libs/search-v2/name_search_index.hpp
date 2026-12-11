#pragma once

#include "search-v2/levenshtein_dfa_cache.hpp"
#include "search-v2/succinct_trie.hpp"
#include "search-v2/trie.hpp"
#include "search-v2/types.hpp"

#include "base/assert.hpp"

#include "defines.hpp"

#include <vector>

namespace search::v2::index
{

class NamesSearchLeaf
{
public:
  /// @name Writer (builder) part.
  ///@{
  void Add(FeatureID id) { m_data.push_back(id); }
  size_t Finalize();

  /// Writes the finalized postings or the reference as one packet, @see idx::v2::IdsPacket.
  void Save(std::vector<uint8_t> & to) const;
  ///@}

  using TokenID = ds::trie::TokenID;
  bool IsRef() const { return m_ref != TokenID(-1); }
  void SetRef(TokenID ref) { m_ref = ref; }
  TokenID GetRef() const { return m_ref; }

  /// @name Reader part.
  ///@{
  void Load(uint8_t const * from, uint32_t numBytes);
  auto const & GetData() const { return m_data; }
  ///@}

private:
  /// @todo Check, but looks like buffer_vector is not reasonable here ..
  std::vector<FeatureID> m_data;
  TokenID m_ref = -1;
};

class NamesSearchIndex
{
  using ReaderT = ds::trie::SuccinctTrieReader;
  using TrieT = ds::trie::Trie<ReaderT>;
  using TokenID = ds::trie::TokenID;

public:
  template <class TFilesContainer>
  NamesSearchIndex(TFilesContainer & cont, std::string const & prefix)
    : m_trie(std::make_unique<ReaderT>(cont, prefix + "_" SEARCH_INDEX_FILE_TAG))
  {}

  std::string GetLastTokenString() const { return m_trie.GetLastTokenString(); }

  struct Handle
  {
    using RangeT = std::pair<ds::trie::TokenID, ds::trie::TokenID>;
    RangeT m_range;
  };

  Handle PrefixSearch(std::string const & prefixName) const;
  Handle TokenSearch(std::string const & tokenName) const;

  std::string GetToken(TokenID id) const { return m_trie.GetToken(id); }

  template <class FnT>
  void ForEachDataEx(Handle::RangeT const & range, FnT && fn) const
  {
    NamesSearchLeaf leaf;
    for (TokenID tokenID = range.first; tokenID < range.second; ++tokenID)
    {
      m_trie.GetReader()->GetLeaf(tokenID, leaf);
      fn(leaf.GetData(), tokenID);
    }
  }
  template <class FnT>
  void ForEachData(Handle::RangeT const & range, FnT && fn) const
  {
    ForEachDataEx(range, [&fn](auto const & ids, TokenID) { fn(ids); });
  }

  /// @param[in]  isStreet  Set if called for matching street name. If true,
  /// we don't make correction for prefix digits. To avoid entropy in US street names.
  /// @param[in]  dfaCache  Gives the automaton of the token: the same one for all indexes.
  template <class FnT>
  void CorrectionsSearch(strings::UniString str, bool isToken, bool isStreet, LevenshteinDFACache & dfaCache,
                         FnT && fn) const
  {
    using namespace strings;

    size_t errorsCount = GetErrorsCount(str);
    TrieT::NodeHandle startNode = TrieT::NodeHandle::Root();

    if (isStreet)
    {
      size_t count = str.size();
      ASSERT_LESS(count, std::numeric_limits<TrieT::LengthT>::max() / 4, ());

      // Calc restricted prefix.
      size_t restricted = 0;
      while (count > restricted && strings::IsASCIIDigit(str[restricted]))
        ++restricted;

      if (restricted > 0)
      {
        // Update input start node and token.
        startNode = m_trie.TraverseToken(ToUtf8(UniString(str.begin(), str.begin() + restricted)));
        if (!startNode.IsValid())
          return;

        str = UniString(str.begin() + restricted, str.end());
        count = str.size();
        if (errorsCount > count)
          errorsCount = count;
      }
    }

    // Reuse allocated leaf for multiple readings.
    NamesSearchLeaf leaf;
    auto const process = [&](TokenID id, TrieT::LengthT err)
    {
      m_trie.GetReader()->GetLeaf(id, leaf);
      fn(leaf.GetData(), err);
    };

    ASSERT_GREATER_OR_EQUAL(str.size(), errorsCount, ());
    auto const dfa = dfaCache.Get(str, static_cast<uint8_t>(errorsCount));
    // A typo of the token is a char of its writing systems: the names of the other ones are not walked.
    auto const scripts = ds::trie::GetScripts(str);
    if (isToken)
      m_trie.TokenCorrectionSearch(*dfa, errorsCount, process, startNode, scripts);
    else
      m_trie.PrefixCorrectionSearch(*dfa, errorsCount, process, startNode, scripts);
  }

  static size_t GetErrorsCount(strings::UniString const & name);

private:
  TrieT m_trie;
};

}  // namespace search::v2::index
