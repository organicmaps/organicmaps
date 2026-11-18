#pragma once

#include "coding/dd_vector.hpp"
#include "coding/reader.hpp"

#include "base/macros.hpp"

#include <cstdint>
#include <utility>

namespace search::v2
{
namespace cont
{

/// A vector with the reader that it reads from: nothing is loaded into memory. A reader of a file
/// and its vectors keep the last read data, so an adapter is not thread safe.
template <class TReader, template <class> class TVector>
class ReaderAdapter
{
  TReader m_reader;

  using VectorT = TVector<TReader>;
  VectorT m_vector;

  // The vector refers to the reader.
  DISALLOW_COPY_AND_MOVE(ReaderAdapter);

public:
  using size_type = typename VectorT::size_type;
  using value_type = typename VectorT::value_type;

  template <class TInReader, class... TVectorInit>
  ReaderAdapter(TInReader && reader, TVectorInit const &... vectorInit)
    : m_reader(std::forward<TInReader>(reader))
    , m_vector(m_reader, vectorInit...)
  {}

  auto operator[](size_type idx) const { return m_vector[idx]; }
  auto get(size_type idx) const { return m_vector.get(idx); }
  auto size() const { return m_vector.size(); }
  auto num_ones() const { return m_vector.num_ones(); }

  auto rank(size_type idx) const { return m_vector.rank(idx); }
  auto select(size_type idx) const { return m_vector.select(idx); }
  auto successor1(size_type pos) const { return m_vector.successor1(pos); }
  auto select_range(size_type idx) const { return m_vector.select_range(idx); }
};

template <template <class> class TVector>
using FileAdapter = ReaderAdapter<ModelReaderPtr, TVector>;

template <template <class> class TVector>
using MemoryAdapter = ReaderAdapter<MemReader, TVector>;

}  // namespace cont
}  // namespace search::v2
