#pragma once

#include "search-v2/fixed_bits_ddvector.hpp"

#include "indexer/v2/succinct_wrapper.hpp"

#include "coding/reader.hpp"
#include "coding/reader_wrapper.hpp"
#include "coding/write_to_sink.hpp"
#include "coding/writer.hpp"

#include "base/assert.hpp"
#include "base/checked_cast.hpp"
#include "base/macros.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace search::v2
{
namespace cont
{

/// Disk driven vector for fixed-bits-count values, most of which are zero.
/// Format:
/// - uint64_t to store the size of the presence bits, zero when every value has a slot.
/// - RsBitsVector marking the non-zero values, if its size is not zero.
/// - FixedBitsDDVector of the non-zero values, or of all values.
template <class TReader,              /// reader with random offset read functions
          typename TSize = uint32_t,  /// vector index type (platform independent)
          typename TValue = uint32_t  /// vector value type (platform independent)
          >
class SparseBitsDDVector
{
  using PartT = SubReaderWrapper<TReader const>;

  PartT m_presenceReader;
  PartT m_valuesReader;
  std::optional<idx::v2::RsBitsVector<PartT>> m_presence;
  FixedBitsDDVector<PartT, TSize, TValue> m_values;

  // The views refer to the part readers.
  DISALLOW_COPY_AND_MOVE(SparseBitsDDVector);

public:
  using size_type = TSize;
  using value_type = TValue;

public:
  explicit SparseBitsDDVector(TReader const & reader)
    : m_presenceReader(PartT(&reader).SubReader(sizeof(uint64_t), ReadPrimitiveFromPos<uint64_t>(reader, 0)))
    , m_valuesReader(PartT(&reader).SubReader(sizeof(uint64_t) + m_presenceReader.Size(),
                                              reader.Size() - sizeof(uint64_t) - m_presenceReader.Size()))
    , m_values(m_valuesReader)
  {
    if (m_presenceReader.Size() == 0)
      return;
    m_presence.emplace(m_presenceReader);
    CHECK_EQUAL(m_presence->num_ones(), m_values.size(), ());
  }

  TSize size() const { return m_presence ? base::asserted_cast<TSize>(m_presence->size()) : m_values.size(); }

  TValue get(TSize index) const
  {
    if (!m_presence)
      return m_values.get(index);
    return (*m_presence)[index] ? m_values.get(static_cast<TSize>(m_presence->rank(index))) : TValue(0);
  }

  TValue operator[](TSize index) const { return get(index); }
};

template <typename TSize = uint32_t,  /// vector index type (platform independent)
          typename TValue = uint32_t  /// vector value type (platform independent)
          >
class SparseBitsDDVectorBuilder
{
  std::vector<TValue> m_data;

  template <class TBuilder>
  static std::vector<uint8_t> FlushToBuffer(TBuilder & builder)
  {
    std::vector<uint8_t> buffer;
    MemWriter<std::vector<uint8_t>> writer(buffer);
    builder.Flush(writer);
    return buffer;
  }

public:
  using size_type = TSize;
  using value_type = TValue;

  template <class TReader>
  using ContainerT = SparseBitsDDVector<TReader, TSize, TValue>;

public:
  explicit SparseBitsDDVectorBuilder(TSize count) : m_data(count, 0) {}

  void Add(TSize index, TValue value) { m_data[index] = value; }

  /// Takes the smaller of the two layouts.
  template <class TWriter>
  void Flush(TWriter & writer)
  {
    FixedBitsDDVectorBuilder<TSize, TValue> all;
    FixedBitsDDVectorBuilder<TSize, TValue> nonZero;
    idx::v2::RsBitsVectorBuilder presence;
    for (auto const value : m_data)
    {
      all.PushBack(value);
      presence.PushBack(value != 0);
      if (value != 0)
        nonZero.PushBack(value);
    }

    auto const dense = FlushToBuffer(all);
    auto const bits = FlushToBuffer(presence);
    auto const sparse = FlushToBuffer(nonZero);
    bool const isSparse = bits.size() + sparse.size() < dense.size();

    WriteToSink(writer, uint64_t{isSparse ? bits.size() : 0});
    if (isSparse)
      writer.Write(bits.data(), bits.size());
    auto const & values = isSparse ? sparse : dense;
    writer.Write(values.data(), values.size());
  }
};

}  // namespace cont
}  // namespace search::v2
