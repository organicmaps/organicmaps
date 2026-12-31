#pragma once

#include "3party/succinct/elias_fano.hpp"

namespace coding
{
/// Elias-Fano numbers read by select only. New tables are built without the rank index (older maps have it, and it
/// is ignored), so rank() and operator[], which need it, are not exposed. The layout is the same with an empty index.
class EliasFanoSelect : private succinct::elias_fano
{
public:
  using Builder = succinct::elias_fano::elias_fano_builder;

  EliasFanoSelect() = default;
  explicit EliasFanoSelect(Builder & builder) : succinct::elias_fano(&builder, false /* with_rank_index */) {}

  using succinct::elias_fano::map;
  using succinct::elias_fano::num_ones;
  using succinct::elias_fano::select;
  using succinct::elias_fano::size;
};
}  // namespace coding
