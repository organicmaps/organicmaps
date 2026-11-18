#pragma once

#include "search-v2/adapters_file.hpp"
#include "search-v2/sparse_bits_ddvector.hpp"
#include "search-v2/types.hpp"

#include "base/checked_cast.hpp"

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

}  // namespace search::v2::index
