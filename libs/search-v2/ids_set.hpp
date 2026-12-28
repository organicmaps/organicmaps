#pragma once

#include "base/assert.hpp"

#include <algorithm>
#include <compare>
#include <cstdint>
#include <limits>
#include <string>
#include <tuple>
#include <vector>

#include <boost/iterator/iterator_facade.hpp>

namespace search::v2::idset
{

namespace impl
{

template <class T, class TContainer>
class Base
{
protected:
  TContainer m_cont;
  bool m_normalized = true;

public:
  using value_type = T;
  using const_iterator = typename TContainer::const_iterator;
  using iterator = typename TContainer::iterator;

  bool IsNormalized() const { return m_normalized; }

  const_iterator begin() const { return m_cont.begin(); }
  const_iterator end() const { return m_cont.end(); }

  size_t size() const { return m_cont.size(); }
  bool empty() const { return m_cont.empty(); }

  void clear()
  {
    m_cont.clear();
    m_normalized = true;
  }

  void swap(Base & c)
  {
    m_cont.swap(c.m_cont);
    std::swap(m_normalized, c.m_normalized);
  }
};

template <class T, class TContainer>
class Vectored : public Base<T, TContainer>
{
public:
  void CheckNormalized()
  {
    ASSERT(std::is_sorted(this->m_cont.begin(), this->m_cont.end()), ());
    this->m_normalized = true;
  }

  void operator()(T const & val)
  {
    this->m_normalized = false;
    this->m_cont.push_back(val);
  }

  template <class IterT>
  void AddRange(IterT beg, IterT end)
  {
    this->m_normalized = false;
    this->m_cont.insert(this->m_cont.end(), beg, end);
  }

  template <class TRange>
  void AddRange(TRange const & range)
  {
    AddRange(range.begin(), range.end());
  }

  void Normalize()
  {
    if (!this->m_normalized)
    {
      auto & c = this->m_cont;
      // The ids of a spatial lookup come sorted.
      if (!std::is_sorted(c.begin(), c.end()))
        std::sort(c.begin(), c.end());
      c.erase(std::unique(c.begin(), c.end()), c.end());

      this->m_normalized = true;
    }
  }
};

}  // namespace impl

/// Number of bits to store errors count in ID.
constexpr uint8_t kErrorBits = 3;
constexpr uint8_t kErrorsMask = (1 << kErrorBits) - 1;
/// Number of bits to store the count of the errors of a kind in ID, @see Errors.
constexpr uint8_t kErrorKindBits = 2;
constexpr uint8_t kErrorKindMask = (1 << kErrorKindBits) - 1;
/// All the bits of the errors in ID.
constexpr uint8_t kAllErrorBits = kErrorBits + 2 * kErrorKindBits;
/// The biggest ID: the IDs are local to a partition of a map, so they share 32 bits with the errors.
/// The next value is the empty one.
constexpr uint32_t kMaxId = (uint32_t{1} << (32 - kAllErrorBits)) - 2;

/// The errors of a match: their count, which orders the matches, and its kinds, which are different signals
/// for the ranking of the results:
///  - typos: the misspelled tokens of the names and the categories;
///  - nearby: a place which holds the match by the geometry only, while a link tells it for sure;
///  - structural: an interpretation of a house number ("14" of "12-16"), or kErrorKindMask of them for a house which
///    stands in for a missing number, @see IsHouseNeighbour.
/// The count saturates at kErrorsMask, the nearby and the structural ones at kErrorKindMask, which no other match
/// reaches: the typos are the rest of the count. Errors compare by the count, then by the typos, then by the
/// places nearby, like the final rank weighs them: of the matches of an ID with as many errors, the one with
/// fewer typos stays, @see IdValue::operator<.
class Errors
{
public:
  Errors() = default;
  explicit Errors(uint8_t typos) : Errors(typos, 0, 0) {}

  static Errors FromBits(uint8_t bits)
  {
    Errors errors;
    errors.m_bits = bits;
    return errors;
  }
  uint8_t GetBits() const { return m_bits; }

  uint8_t GetCount() const { return m_bits >> (2 * kErrorKindBits); }
  uint8_t GetTypos() const { return GetCount() - GetNearby() - GetStructural(); }
  uint8_t GetNearby() const { return (m_bits >> kErrorKindBits) & kErrorKindMask; }
  uint8_t GetStructural() const { return m_bits & kErrorKindMask; }
  /// The match has not the house number of the query but one of the nearest ones, @see hn::kNeighbour.
  bool IsHouseNeighbour() const { return GetStructural() == kErrorKindMask; }

  void Add(Errors rhs)
  {
    *this = Errors(GetCount() + rhs.GetCount(), GetNearby() + rhs.GetNearby(), GetStructural() + rhs.GetStructural());
  }
  void AddNearby(uint8_t count) { *this = Errors(GetCount() + count, GetNearby() + count, GetStructural()); }
  void AddStructural(uint8_t count) { *this = Errors(GetCount() + count, GetNearby(), GetStructural() + count); }

  bool operator==(Errors const &) const = default;
  // Not the order of the bits, which puts a typo before a place nearby. The structural errors are the rest.
  auto operator<=>(Errors const & rhs) const
  {
    return std::tuple(GetCount(), GetTypos(), GetNearby()) <=>
           std::tuple(rhs.GetCount(), rhs.GetTypos(), rhs.GetNearby());
  }

private:
  Errors(unsigned count, unsigned nearby, unsigned structural)
    : m_bits(static_cast<uint8_t>(std::min<unsigned>(count, kErrorsMask) << (2 * kErrorKindBits) |
                                  std::min<unsigned>(nearby, kErrorKindMask) << kErrorKindBits |
                                  std::min<unsigned>(structural, kErrorKindMask)))
  {}

  uint8_t m_bits = 0;
};

inline std::string DebugPrint(Errors errors)
{
  return "{typos: " + std::to_string(errors.GetTypos()) + ", nearby: " + std::to_string(errors.GetNearby()) +
         ", structural: " + std::to_string(errors.GetStructural()) + "}";
}

/// Wrapped value class to avoid errors with mixing ID with error.
template <class T>
class IdValue
{
  static_assert(std::is_integral_v<T> && std::is_unsigned_v<T> && sizeof(T) <= sizeof(uint32_t));
  static constexpr uint32_t kAllErrorsMask = (uint32_t{1} << kAllErrorBits) - 1;
  uint32_t m_val;

public:
  /// Empty value.
  IdValue() : m_val(std::numeric_limits<uint32_t>::max()) {}
  explicit IdValue(T v, uint8_t typos) : IdValue(v, Errors(typos)) {}
  IdValue(T v, Errors errors) : m_val((uint32_t{v} << kAllErrorBits) | errors.GetBits())
  {
    ASSERT_LESS_OR_EQUAL(v, kMaxId, ());
  }

  void AddErrors(Errors errors)
  {
    Update([errors](Errors & e) { e.Add(errors); });
  }
  void AddNearby(uint8_t count)
  {
    Update([count](Errors & e) { e.AddNearby(count); });
  }
  void AddStructural(uint8_t count)
  {
    Update([count](Errors & e) { e.AddStructural(count); });
  }

  /// All operation with empty value are undefined.
  bool IsEmpty() const { return m_val == std::numeric_limits<uint32_t>::max(); }
  T Get() const { return static_cast<T>(m_val >> kAllErrorBits); }
  /// The count of the errors.
  uint8_t GetErrors() const { return GetErrorKinds().GetCount(); }
  Errors GetErrorKinds() const { return Errors::FromBits(static_cast<uint8_t>(m_val & kAllErrorsMask)); }

  // Used in combination with sort + unique in Normalize() function: the better match of an ID goes first, by
  // the order of Errors.
  bool operator<(IdValue const & rhs) const
  {
    if (Get() != rhs.Get())
      return Get() < rhs.Get();
    return GetErrorKinds() < rhs.GetErrorKinds();
  }
  bool operator==(IdValue const & rhs) const
  {
    // compare on equal without errors
    return (Get() == rhs.Get());
  }

private:
  template <class FnT>
  void Update(FnT && fn)
  {
    auto errors = GetErrorKinds();
    fn(errors);
    m_val = (m_val & ~kAllErrorsMask) | errors.GetBits();
  }
};

struct LessIdValue
{
  template <class T>
  bool operator()(IdValue<T> v1, T v2) const
  {
    return (v1.Get() < v2);
  }
  template <class T>
  bool operator()(T v1, IdValue<T> v2) const
  {
    return (v1 < v2.Get());
  }
  template <class T>
  bool operator()(IdValue<T> v1, IdValue<T> v2) const
  {
    return (v1.Get() < v2.Get());
  }
  template <class T>
  bool operator()(T v1, T v2) const
  {
    return (v1 < v2);
  }
};

struct EqualIdValue
{
  template <class T>
  bool operator()(IdValue<T> v1, T v2) const
  {
    return (v1.Get() == v2);
  }
  template <class T>
  bool operator()(T v1, IdValue<T> v2) const
  {
    return (v1 == v2.Get());
  }
  template <class T>
  bool operator()(T v1, T v2) const
  {
    return (v1 == v2);
  }
};

struct CombineIdValue
{
  template <class T>
  IdValue<T> operator()(IdValue<T> v1, T) const
  {
    return v1;
  }
  template <class T>
  IdValue<T> operator()(IdValue<T> v1, IdValue<T> v2) const
  {
    v1.AddErrors(v2.GetErrorKinds());
    return v1;
  }
  template <class T>
  T operator()(T v1, T) const
  {
    return v1;
  }
};

namespace impl
{

/// Used as input iterator class to bind errors count.
template <class IterT>
class IdErrorIterator
  : public boost::iterator_facade<IdErrorIterator<IterT>, IdValue<typename std::iterator_traits<IterT>::value_type>,
                                  std::random_access_iterator_tag,
                                  IdValue<typename std::iterator_traits<IterT>::value_type>>
{
  IterT m_it;
  uint8_t m_err;

public:
  using value_type = IdValue<typename std::iterator_traits<IterT>::value_type>;
  using difference_type = typename std::iterator_traits<IterT>::difference_type;

  // Limit errors count with kErrorBits space.
  IdErrorIterator(IterT it, uint8_t err) : m_it(it), m_err(std::min(err, kErrorsMask)) {}

  value_type dereference() const { return value_type(*m_it, m_err); }
  void advance(difference_type n) { m_it += n; }
  difference_type distance_to(IdErrorIterator const & to) const { return std::distance(m_it, to.m_it); }
  void increment() { ++m_it; }
  void decrement() { --m_it; }
  bool equal(IdErrorIterator const & rhs) const { return (m_it == rhs.m_it); }
};

template <class IterT>
IdErrorIterator<IterT> MakeIdErrorIterator(IterT it, uint8_t errors)
{
  return IdErrorIterator<IterT>(it, errors);
}

}  // namespace impl

template <class T>
using Vector = impl::Vectored<T, std::vector<T>>;

/// Vectored container to store ID with errors.
template <class T>
class VectorWithErrors : public Vector<IdValue<T>>
{
  using BaseT = Vector<IdValue<T>>;

public:
  template <class TRange>
  void AddRangeWithErrors(TRange const & range, uint8_t errors)
  {
    BaseT::AddRange(impl::MakeIdErrorIterator(range.begin(), errors), impl::MakeIdErrorIterator(range.end(), errors));
  }
};

/// @return The value of an id in normalized ids, null when they have no such id.
template <class T>
IdValue<T> const * Find(VectorWithErrors<T> const & ids, T id)
{
  ASSERT(ids.IsNormalized(), ());
  auto const it = std::lower_bound(ids.begin(), ids.end(), id, LessIdValue());
  return it != ids.end() && it->Get() == id ? &*it : nullptr;
}

template <class T1, class T2, class LessC, class EqualC, class CombineC, class FnT>
void ForEachIntersectionEx(T1 const & t1, T2 const & t2, LessC lessC, EqualC equalC, CombineC combineC, FnT && fn)
{
  auto first1 = std::begin(t1);
  auto last1 = std::end(t1);
  auto first2 = std::begin(t2);
  auto last2 = std::end(t2);

  if (first1 == last1 || first2 == last2)
    return;

  if (lessC(*first1, *first2))
    first1 = std::lower_bound(first1, last1, *first2, lessC);
  else
    first2 = std::lower_bound(first2, last2, *first1, lessC);

  while (first1 != last1 && first2 != last2)
    if (lessC(*first1, *first2))
      ++first1;
    else if (equalC(*first1, *first2))
    {
      fn(combineC(*first1, *first2));
      ++first1;
    }
    else
      ++first2;
}

template <class T1, class T2, class FnT>
void ForEachIntersection(T1 const & t1, T2 const & t2, FnT && fn)
{
  ASSERT(t1.IsNormalized(), ());
  ASSERT(t2.IsNormalized(), ());

  ForEachIntersectionEx(t1, t2, LessIdValue(), EqualIdValue(), CombineIdValue(), fn);
}

}  // namespace search::v2::idset
