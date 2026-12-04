#pragma once

#include "search-v2/search_result.hpp"

#include <array>
#include <functional>
#include <optional>
#include <vector>

namespace search::v2
{

class PreResultAggregator
{
  using ValueT = SearchResult::PreResult;

public:
  PreResultAggregator();

  /// Tells how the query names a candidate in full, @see SearchResult::PreResult::m_fullName: nothing for a
  /// candidate whose reading has no name, which reads no name and is not counted, @see kMaxNamesRead.
  using FullNameFn = std::function<std::optional<SearchResult::FullName>(Type, ValueT const &)>;

  /// The names which the cut reads for the candidates of a type, @see Flush.
  static constexpr size_t kMaxNamesRead = 1024;

  /// Keep the best maxCount candidates of a type.
  /// @param[in] fullNameFn  Asked for the candidates which the cut is going to drop while a full name could keep them,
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
  // The number of the names read for the candidates of a type, since the best score of the cut was m_namesTop: a
  // candidate more than a full name above it starts the count again, the names below cannot take its place.
  std::array<size_t, 3> m_namesRead;
  std::array<double, 3> m_namesTop;

  size_t m_maxCount;
  size_t m_bufferSize;
  FullNameFn m_fullNameFn;
};

}  // namespace search::v2
