#pragma once

#include "search-v2/search_result.hpp"

#include <array>
#include <functional>
#include <vector>

namespace search::v2
{

class PreResultAggregator
{
  using ValueT = SearchResult::PreResult;

public:
  PreResultAggregator();

  /// Tells how the query names a candidate in full, @see SearchResult::PreResult::m_fullName.
  using FullNameFn = std::function<SearchResult::FullName(Type, ValueT const &)>;

  /// The names which the cut reads for the candidates of a type with the fewest errors, @see Flush.
  static constexpr size_t kMaxNamesRead = 1024;

  /// Keep the best maxCount candidates of a type.
  /// @param[in] fullNameFn  Asked for the candidates with the fewest errors which the cut is going to drop,
  /// once for a candidate and up to kMaxNamesRead times.
  void Init(size_t maxCount, FullNameFn fullNameFn);
  /// Do not filter.
  void InitInfinite();

  void Push(Type idx, ValueT const & v);

  /// @brief Call this function before ForEach to finalize buffer.
  /// @return Number of final elements.
  uint32_t Finish(Type idx);

  template <class FnT>
  void ForEach(Type idx, FnT && fn)
  {
    for (auto const & e : m_buffers[idx])
      fn(e);
  }

private:
  bool IsFinite() const { return m_maxCount > 0; }
  void Clear();

  using ContT = std::vector<ValueT>;
  /// @return The end of the results with different ids.
  ContT::iterator Unique(ContT & cont);
  void Flush(Type idx);

  std::array<ContT, 3> m_buffers;
  // The number of the names read for the candidates with these errors.
  std::array<size_t, 3> m_namesRead;
  std::array<uint8_t, 3> m_namesErrors;

  size_t m_maxCount;
  size_t m_bufferSize;
  FullNameFn m_fullNameFn;
};

}  // namespace search::v2
