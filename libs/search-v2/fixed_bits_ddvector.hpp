#pragma once

#include "coding/bit_streams.hpp"
#include "coding/reader.hpp"
#include "coding/reader_wrapper.hpp"
#include "coding/write_to_sink.hpp"

#include "base/assert.hpp"
#include "base/bits.hpp"

#include <algorithm>
#include <climits>
#include <limits>
#include <type_traits>
#include <vector>

namespace search::v2
{
namespace cont
{

/// Disk driven vector for fixed-bits-count values.
/// Format:
/// - TSize to store vector's size
/// - uint8_t to store bits-per-item count.
/// - Raw bits vector.
template <class TReader,              /// reader with random offset read functions
          typename TSize = uint32_t,  /// vector index type (platform independent)
          typename TValue = uint32_t  /// vector value type (platform independent)
          >
class FixedBitsDDVector
{
  static_assert(std::is_unsigned<TSize>::value, "");
  static_assert(std::is_unsigned<TValue>::value, "");

  using TSelf = FixedBitsDDVector<TReader, TSize, TValue>;

  SubReaderWrapper<TReader const> m_bitsReader;
  TSize m_size;
  uint8_t m_bitsPerItem;  /// number of fixed bits
  TValue m_mask;

  enum
  {
    kOFFSET = sizeof(m_size) + sizeof(m_bitsPerItem)
  };

public:
  using size_type = TSize;
  using value_type = TValue;

public:
  explicit FixedBitsDDVector(TReader const & reader)
    : m_bitsReader(SubReaderWrapper<TReader const>(&reader).SubReader(kOFFSET, reader.Size() - kOFFSET))
  {
    m_size = ReadPrimitiveFromPos<TSize>(reader, 0);
    /// @todo Make aligned header (4 bytes instead of current 1 byte for m_bitsPerItem).
    m_bitsPerItem = ReadPrimitiveFromPos<uint8_t>(reader, sizeof(TSize));

    // A value is taken from one TValue block, @see get.
    CHECK_LESS_OR_EQUAL(m_bitsPerItem, std::numeric_limits<TValue>::digits - CHAR_BIT + 1, ());
    m_mask = (TValue(1) << m_bitsPerItem) - 1;
  }

  TSize size() const { return m_size; }

  TValue get(TSize index) const
  {
    ASSERT_LESS(index, m_size, ());
    uint64_t const bitsOffset = uint64_t(index) * m_bitsPerItem;

    uint64_t bytesOffset = bitsOffset / CHAR_BIT;
    size_t constexpr kBlockSize = sizeof(TValue);
    if (bytesOffset + kBlockSize > m_bitsReader.Size())
      bytesOffset = m_bitsReader.Size() - kBlockSize;

    // read low bits from the first block
    TValue v1;
    m_bitsReader.Read(bytesOffset, &v1, sizeof(TValue));

    uint8_t const digits = bitsOffset - bytesOffset * CHAR_BIT;
    v1 >>= digits;
    v1 &= m_mask;
    return v1;
  }

  TValue operator[](TSize index) const { return get(index); }
};

template <typename TSize = uint32_t,  /// vector index type (platform independent)
          typename TValue = uint32_t  /// vector value type (platform independent)
          >
class FixedBitsDDVectorBuilder
{
  std::vector<TValue> m_data;

public:
  using size_type = TSize;
  using value_type = TValue;

  template <class TReader>
  using ContainerT = FixedBitsDDVector<TReader, TSize, TValue>;

public:
  FixedBitsDDVectorBuilder() = default;
  explicit FixedBitsDDVectorBuilder(TSize count, TValue def = 0) { m_data.resize(count, def); }

  /// Should be constructed with count ctor.
  void Add(TSize index, TValue value) { m_data[index] = value; }
  /// Should be constructed with default ctor.
  void PushBack(TValue value) { m_data.push_back(value); }

  template <class TWriter>
  void Flush(TWriter & writer) const
  {
    // The padding is counted from the beginning of the writer.
    ASSERT_EQUAL(writer.Pos(), 0, ());

    uint8_t bitsPerItem = 0;
    for (auto const & v : m_data)
      bitsPerItem = std::max(bitsPerItem, static_cast<uint8_t>(bits::FloorLog(v) + 1));

    // The reader takes a value from one TValue block, @see FixedBitsDDVector::get.
    CHECK_LESS_OR_EQUAL(bitsPerItem, std::numeric_limits<TValue>::digits - CHAR_BIT + 1, ("Use a bigger value type"));

    WriteToSink(writer, GetCount());
    WriteToSink(writer, bitsPerItem);

    {
      BitWriter<TWriter> bits(writer);
      for (auto const & v : m_data)
        bits.WriteAtMost64Bits(v, bitsPerItem);
    }

    // Write padding, if needed.
    int64_t constexpr kMinSize = sizeof(TSize) + sizeof(bitsPerItem) + sizeof(TValue);
    if (writer.Pos() < kMinSize)
    {
      TValue dummy = 0;
      writer.Write(&dummy, kMinSize - writer.Pos());
    }
  }

  TSize GetCount() const { return static_cast<TSize>(m_data.size()); }
};

}  // namespace cont
}  // namespace search::v2
