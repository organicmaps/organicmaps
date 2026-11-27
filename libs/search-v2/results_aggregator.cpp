#include "search-v2/results_aggregator.hpp"

#include "base/assert.hpp"

#include <algorithm>
#include <limits>

namespace search::v2
{

size_t constexpr kMinBufferSize = 1024;

PreResultAggregator::PreResultAggregator()
{
  InitInfinite();
}

void PreResultAggregator::Init(size_t maxCount, FullNameFn fullNameFn)
{
  m_maxCount = maxCount;
  ASSERT_GREATER(m_maxCount, 0, ());
  m_fullNameFn = std::move(fullNameFn);

  // Flush cuts a full buffer down to m_maxCount, so it must leave headroom for
  // amortized pushes: 4x m_maxCount, also when the caller asks for more than
  // kMinBufferSize / 4 results per type.
  m_bufferSize = std::max(kMinBufferSize, 4 * m_maxCount);
  for (auto & e : m_buffers)
    e.reserve(m_bufferSize);

  Clear();
}

void PreResultAggregator::InitInfinite()
{
  m_maxCount = 0;
  m_bufferSize = kMinBufferSize;
  Clear();
}

void PreResultAggregator::Push(Type idx, ValueT const & v)
{
  ContT & cont = m_buffers[idx];
  if (IsFinite() && cont.size() >= m_bufferSize)
    Flush(idx);

  cont.push_back(v);
}

uint32_t PreResultAggregator::Finish(Type idx)
{
  ContT & cont = m_buffers[idx];
  if (IsFinite())
    Flush(idx);
  else
    cont.erase(Unique(cont), cont.end());
  return cont.size();
}

void PreResultAggregator::Clear()
{
  for (auto & e : m_buffers)
    e.clear();

  for (auto & e : m_namesRead)
    e = 0;
  for (auto & e : m_namesErrors)
    e = std::numeric_limits<uint8_t>::max();
}

PreResultAggregator::ContT::iterator PreResultAggregator::Unique(ContT & cont)
{
  std::sort(cont.begin(), cont.end());

  // The best of equal ids stays, with the name parse of the ones which have the same errors and the best full parse.
  auto out = cont.begin();
  for (auto it = cont.begin(); it != cont.end(); ++it)
  {
    if (out != cont.begin() && *(out - 1) == *it)
    {
      auto & best = *(out - 1);
      if (it->m_errorsCount == best.m_errorsCount && it->m_ownTokens > best.m_ownTokens)
      {
        best.m_ownTokens = it->m_ownTokens;
        best.m_nameParse = it->m_nameParse;
        // Of the new name parse.
        best.m_fullName = it->m_fullName;
      }
      auto const errors = it->m_fullMatchErrors.GetCount();
      auto const bestErrors = best.m_fullMatchErrors.GetCount();
      if (it->m_fullParse != ValueT::kNoParse && (best.m_fullParse == ValueT::kNoParse || errors < bestErrors ||
                                                  (errors == bestErrors && it->m_fullOwnTokens > best.m_fullOwnTokens)))
      {
        best.m_fullParse = it->m_fullParse;
        best.m_fullMatchErrors = it->m_fullMatchErrors;
        best.m_fullOwnTokens = it->m_fullOwnTokens;
      }
    }
    else
      *out++ = *it;
  }
  return out;
}

void PreResultAggregator::Flush(Type idx)
{
  ContT & cont = m_buffers[idx];
  cont.erase(Unique(cont), cont.end());

  auto const better = [](ValueT const & a, ValueT const & b) { return a.Compare(b); };
  std::sort(cont.begin(), cont.end(), better);

  // The full name of a candidate is read when the cut is going to drop it: with the name the candidate
  // may take a place of another one, which is then asked too. Not every candidate is asked:
  // - only the ones with the fewest errors, the first ones of the results: the many candidates of a worse
  //   match are not worth their names;
  // - not the one which the best name leaves after the last kept candidate: when many candidates have
  //   the name of a query, the nearest of them take the places and the other ones are not asked;
  // - up to kMaxNamesRead of them: a word or a prefix of more candidates names nothing.
  if (!cont.empty() && cont.front().m_errorsCount < m_namesErrors[idx])
  {
    m_namesErrors[idx] = cont.front().m_errorsCount;
    m_namesRead[idx] = 0;
  }
  while (cont.size() > m_maxCount)
  {
    auto const minErrors = cont.front().m_errorsCount;
    auto const & last = cont[m_maxCount - 1];
    size_t asked = 0;
    bool found = false;
    for (auto it = cont.begin() + m_maxCount; it != cont.end() && it->m_errorsCount == minErrors; ++it)
    {
      if (it->m_fullName)
        continue;
      auto named = *it;
      named.m_fullName = SearchResult::FullName::OfQuery;
      if (last.Compare(named))
        continue;

      if (m_namesRead[idx] == kMaxNamesRead)
        break;
      ++m_namesRead[idx];
      it->m_fullName = m_fullNameFn(idx, *it);
      found = found || *it->m_fullName != SearchResult::FullName::No;
      // The found ones take their places before the next candidates are asked.
      if (++asked >= m_maxCount && found)
        break;
    }
    if (!found)
    {
      cont.resize(m_maxCount);
      break;
    }
    std::sort(cont.begin(), cont.end(), better);
  }
}

}  // namespace search::v2
