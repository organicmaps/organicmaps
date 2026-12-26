#pragma once

#include <algorithm>
#include <list>

namespace search::v2
{
namespace util
{

template <class T, class ValueT>
class RangesHolder
{
  struct Item
  {
    T beg, end;
    ValueT val;
  };

  std::list<Item> m_ranges;

public:
  void Add(T beg, T end, ValueT const & val)
  {
    auto i = m_ranges.begin();
    while (i != m_ranges.end())
    {
      if (end <= i->beg)
        break;
      if (beg >= i->end)
      {
        ++i;
        continue;
      }

      if (beg < i->beg)
      {
        m_ranges.insert(i, {beg, i->beg, val});
        beg = i->beg;
      }
      else if (beg > i->beg)
      {
        m_ranges.insert(i, {i->beg, beg, i->val});
        i->beg = beg;
      }

      // now beg == i->beg

      if (end < i->end)
      {
        m_ranges.insert(i, {beg, end, std::min(val, i->val)});
        i->beg = end;
      }
      else
      {
        i->val = std::min(val, i->val);
        if (end > i->end)
        {
          beg = i->end;
          ++i;
          continue;
        }
      }
      return;
    }

    m_ranges.insert(i, {beg, end, val});
  }

  template <class FnT>
  void ForEach(FnT && fn) const
  {
    for (auto const & e : m_ranges)
      fn(e.beg, e.end, e.val);
  }
};

}  // namespace util
}  // namespace search::v2
