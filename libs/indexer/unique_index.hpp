#pragma once

#include "base/base.hpp"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <vector>

class CheckUniqueIndexes
{
public:
  bool operator()(uint32_t index) { return Add(index); }

  /// Add index to the set.
  /// @return true If index was absent.
  bool Add(uint32_t index)
  {
    size_t const word = index / kWordBits;
    if (m_words.size() <= word)
      m_words.resize(word + 1);
    uint64_t const bit = uint64_t{1} << (index % kWordBits);
    bool const ret = (m_words[word] & bit) == 0;
    m_words[word] |= bit;
    return ret;
  }

  /// Calls fn for the indices of the set in the increasing order.
  template <class Fn>
  void ForEach(Fn && fn) const
  {
    for (size_t i = 0; i < m_words.size(); ++i)
      for (uint64_t word = m_words[i]; word != 0; word &= word - 1)
        fn(static_cast<uint32_t>(i * kWordBits + std::countr_zero(word)));
  }

  // Keeps the memory for the next use.
  void Clear() { m_words.clear(); }

private:
  static constexpr size_t kWordBits = 64;

  std::vector<uint64_t> m_words;
};
