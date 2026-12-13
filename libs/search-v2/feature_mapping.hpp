#pragma once

#include "search-v2/adapters_file.hpp"
#include "search-v2/fixed_bits_ddvector.hpp"
#include "search-v2/sparse_bits_ddvector.hpp"
#include "search-v2/types.hpp"

#include "base/assert.hpp"
#include "base/checked_cast.hpp"

#include <bit>

namespace search::v2::index
{

// Links of the features to other features. Few features of a kind may have a link: only a house
// without a street has a place of its own.
template <class TReader>
class FeatureMappingT
{
  using KeyID = uint32_t;
  static_assert(sizeof(KeyID) >= sizeof(FeatureID), "");

  using BaseBuilderT = cont::SparseBitsDDVectorBuilder<KeyID, uint64_t>;

public:
  class BuilderT : public BaseBuilderT
  {
  public:
    // Zero means no link; widen before adding one to preserve every feature ID.
    explicit BuilderT(uint64_t count) : BaseBuilderT(count) {}
    void Add(KeyID k, FeatureID v) { BaseBuilderT::Add(k, uint64_t{v} + 1); }
  };

public:
  template <class TInReader>
  explicit FeatureMappingT(TInReader && reader) : m_cont(std::forward<TInReader>(reader))
  {}

  FeatureID Get(KeyID key) const
  {
    uint64_t const v = m_cont.get(key);
    return v == 0 ? kInvalidFeatureID : base::asserted_cast<FeatureID>(v - 1);
  }

private:
  cont::ReaderAdapter<TReader, BaseBuilderT::ContainerT> m_cont;
};

using FeatureMapping = FeatureMappingT<ModelReaderPtr>;

// Links of few features to several features each, like the houses which state a street far from them: the {key,
// value} pairs, sorted, packed into one value each, the key above the bits of a value. The builder and the reader
// take these bits from the count of the features which the values are of.
template <class TReader>
class FeatureLinksT
{
  using KeyID = uint32_t;
  using BaseBuilderT = cont::FixedBitsDDVectorBuilder<uint32_t, uint64_t>;
  static uint8_t GetValueBits(uint64_t valuesCount) { return static_cast<uint8_t>(std::bit_width(valuesCount)); }

public:
  class BuilderT : public BaseBuilderT
  {
  public:
    /// @param[in] valuesCount  The values are less than it.
    explicit BuilderT(uint64_t valuesCount) : m_valueBits(GetValueBits(valuesCount)) {}

    /// The links go by their keys, then by their values.
    void Add(KeyID k, FeatureID v)
    {
      CHECK_EQUAL(uint64_t{v} >> m_valueBits, 0, (k, v));
      auto const value = uint64_t{k} << m_valueBits | v;
      CHECK(GetCount() == 0 || m_last < value, (k, v));
      m_last = value;
      PushBack(value);
    }

  private:
    uint8_t const m_valueBits;
    uint64_t m_last = 0;
  };

  /// @param[in] valuesCount  The one of the builder.
  template <class TInReader>
  FeatureLinksT(TInReader && reader, uint64_t valuesCount)
    : m_cont(std::forward<TInReader>(reader))
    , m_valueBits(GetValueBits(valuesCount))
  {}

  template <class FnT>
  void ForEach(KeyID key, FnT && fn) const
  {
    uint64_t const first = uint64_t{key} << m_valueBits;
    uint32_t begin = 0;
    uint32_t end = m_cont.size();
    while (begin < end)
    {
      uint32_t const middle = begin + (end - begin) / 2;
      if (m_cont.get(middle) < first)
        begin = middle + 1;
      else
        end = middle;
    }
    for (; begin < m_cont.size(); ++begin)
    {
      uint64_t const value = m_cont.get(begin);
      if (value >> m_valueBits != key)
        break;
      fn(static_cast<FeatureID>(value - first));
    }
  }

private:
  cont::ReaderAdapter<TReader, BaseBuilderT::ContainerT> m_cont;
  uint8_t const m_valueBits;
};

using FeatureLinks = FeatureLinksT<ModelReaderPtr>;

}  // namespace search::v2::index
