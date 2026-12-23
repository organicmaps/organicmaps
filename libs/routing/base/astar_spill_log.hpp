#pragma once

#include "routing/base/astar_spill_file.hpp"

#include "base/assert.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <utility>
#include <vector>

namespace routing::astar
{
/// Append-only array. With a memory limit set, the oldest chunks above it are written
/// to a temporary file and read from it on demand, the newest elements stay in memory.
template <typename T>
class SpillLog
{
  static_assert(std::is_trivially_copyable_v<T>);

public:
  static size_t constexpr kChunkSize = size_t(1) << 14;

  void SetMemoryLimit(size_t bytes) { m_maxChunksInMemory = std::max<size_t>(1, bytes / (kChunkSize * sizeof(T))); }

  uint32_t PushBack(T const & value)
  {
    if (m_size % kChunkSize == 0)
      AddChunk();

    m_chunks.back().push_back(value);
    return static_cast<uint32_t>(m_size++);
  }

  T Get(size_t i) const
  {
    ASSERT_LESS(i, m_size, ());
    size_t const chunk = i / kChunkSize;
    if (chunk >= m_firstInMemory)
      return m_chunks[chunk][i % kChunkSize];

    T value;
    m_file.Read(i * sizeof(T), &value, sizeof(T));
    return value;
  }

  size_t Size() const { return m_size; }
  size_t SizeInFile() const { return m_firstInMemory * kChunkSize; }

  void Clear()
  {
    m_chunks.clear();
    m_size = 0;
    m_firstInMemory = 0;
    m_file.Clear();
  }

private:
  void AddChunk()
  {
    std::vector<T> chunk;
    if (m_chunks.size() - m_firstInMemory >= m_maxChunksInMemory &&
        m_file.Append(m_chunks[m_firstInMemory].data(), kChunkSize * sizeof(T)))
    {
      // The memory of a written chunk is reused.
      chunk.swap(m_chunks[m_firstInMemory++]);
      chunk.clear();
    }
    else
      chunk.reserve(kChunkSize);
    m_chunks.push_back(std::move(chunk));
  }

  std::vector<std::vector<T>> m_chunks;
  size_t m_size = 0;
  // The chunks before this one are in the file.
  size_t m_firstInMemory = 0;
  size_t m_maxChunksInMemory = std::numeric_limits<size_t>::max();
  mutable SpillFile m_file;
};
}  // namespace routing::astar
