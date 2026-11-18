#pragma once

#include "search-v2/adapters_file.hpp"
#include "search-v2/trie.hpp"

#include "indexer/v2/succinct_wrapper.hpp"

#include "coding/reader.hpp"

#include "base/assert.hpp"
#include "base/buffer_vector.hpp"

namespace search::v2::ds
{
namespace trie
{

class SuccinctTrieReader
{
public:
  template <class TFilesContainer>
  SuccinctTrieReader(TFilesContainer & cont, std::string const & prefix)
    : m_subTreeSizes(cont.GetReader(prefix + "_size"))
    , m_charSequenceFile(cont.GetReader(prefix + "_chars"))
    , m_leafsFile(cont.GetReader(prefix + "_leafs"))
    , m_trieTopology(cont.GetReader(prefix + "_topology"))
    , m_isEnding(cont.GetReader(prefix + "_ending"))
    , m_leafOffsets(cont.GetReader(prefix + "_leafOffsets"))
  {}

  template <typename TLeafType>
  size_t GetLeaf(TokenID tokenID, TLeafType & leaf) const
  {
    size_t sz;
    while (true)
    {
      auto const offsets = m_leafOffsets.select_range(tokenID);
      sz = offsets.second - offsets.first;

      buffer_vector<uint8_t, 4096> buffer(sz);
      m_leafsFile.Read(offsets.first, buffer.data(), sz);
      leaf.Load(buffer.data(), sz);

      if (leaf.IsRef())
        tokenID = leaf.GetRef();
      else
        break;
    }

    return sz;
  }

  CharT GetChar(NodeID nodeID) const
  {
    ASSERT_LESS(nodeID, m_charSequenceFile.Size(), ());
    return ReadPrimitiveFromPos<uint8_t>(m_charSequenceFile, nodeID);
  }

  // The chars of the nodes [firstNodeID, firstNodeID + count): the children of a node, by one read.
  void GetChars(NodeID firstNodeID, NodeID count, CharT * chars) const
  {
    ASSERT_LESS_OR_EQUAL(uint64_t{firstNodeID} + count, m_charSequenceFile.Size(), ());
    m_charSequenceFile.Read(firstNodeID, chars, count);
  }

  TokenID GetLeafsCount(NodeID nodeID) const
  {
    // The root has all the leaves. Any other node has a leaf, and mostly the only one: the list has
    // the counts minus one, which take no bits for these nodes.
    if (nodeID == 0)
      return static_cast<TokenID>(m_leafOffsets.num_ones() - 1);
    ASSERT_LESS_OR_EQUAL(nodeID, m_subTreeSizes.size(), ());
    return static_cast<TokenID>(m_subTreeSizes[nodeID - 1] + 1);
  }

  std::pair<NodeID, NodeID> GetChildStartSize(NodeID nodeID) const
  {
    // The zeros of the children are between the bit of the node and the bit of the next one,
    // which is a few bits away: a scan instead of the second select.
    auto const first = m_trieTopology.select(nodeID);
    auto const next = m_trieTopology.successor1(first + 1);
    return {first - nodeID, next - first - 1};
  }

  bool HasEnding(NodeID nodeID) const { return m_isEnding[nodeID]; }

private:
  // Nothing of the trie is loaded: every part reads from the container on demand.
  cont::FileAdapter<idx::v2::EfCompressedList> m_subTreeSizes;

  ModelReaderPtr m_charSequenceFile;
  ModelReaderPtr m_leafsFile;

  cont::FileAdapter<idx::v2::RsBitsVector> m_trieTopology;
  cont::FileAdapter<idx::v2::BitsVector> m_isEnding;
  cont::FileAdapter<idx::v2::EfBitsVector> m_leafOffsets;
};

}  // namespace trie
}  // namespace search::v2::ds
