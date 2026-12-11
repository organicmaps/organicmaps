#include "search-v2/name_search_index.hpp"

#include "indexer/search_string_utils.hpp"
#include "indexer/v2/ids_packet.hpp"

#include "coding/reader.hpp"
#include "coding/writer.hpp"

#include "base/assert.hpp"

#include <algorithm>

namespace search::v2::index
{
size_t NamesSearchLeaf::Finalize()
{
  std::sort(m_data.begin(), m_data.end());
  m_data.erase(std::unique(m_data.begin(), m_data.end()), m_data.end());
  return m_data.size();
}

void NamesSearchLeaf::Save(std::vector<uint8_t> & to) const
{
  to.clear();
  MemWriter writer(to);
  if (IsRef())
  {
    idx::v2::IdsPacket::WriteReference(writer, m_ref);
    return;
  }

  ASSERT(!m_data.empty(), ());
  idx::v2::IdsPacket::Write(writer, m_data, m_data.front());
}

void NamesSearchLeaf::Load(uint8_t const * from, uint32_t numBytes)
{
  MemReader reader(from, numBytes);
  ReaderSource src(reader);
  m_data.clear();
  m_ref = TokenID(-1);

  idx::v2::IdsPacket::Read(src, idx::v2::IdsPacket::Singleton::Split, m_ref, [](uint64_t first)
  { return static_cast<FeatureID>(first); }, [this](FeatureID id) { m_data.push_back(id); });
  ASSERT_EQUAL(src.Size(), 0, ());
}

NamesSearchIndex::Handle NamesSearchIndex::PrefixSearch(std::string const & prefixName) const
{
  return {m_trie.PrefixSearch(prefixName)};
}

NamesSearchIndex::Handle NamesSearchIndex::TokenSearch(std::string const & tokenName) const
{
  return {m_trie.TokenSearch(tokenName)};
}

size_t NamesSearchIndex::GetErrorsCount(strings::UniString const & name)
{
  ASSERT(!name.empty(), ());
  // The typos of v1: none for a number ("127002" is not "127001") or a short token, at most two.
  return GetMaxErrorsForToken(name);
}

}  // namespace search::v2::index
