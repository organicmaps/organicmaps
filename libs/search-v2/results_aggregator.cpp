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
  for (auto & e : m_namesTop)
    e = std::numeric_limits<double>::lowest();
}

PreResultAggregator::ContT::iterator PreResultAggregator::Unique(ContT & cont)
{
  std::sort(cont.begin(), cont.end());

  // A result keeps the best distinct readings of its candidates, @see PreResult::Merge.
  auto out = cont.begin();
  for (auto it = cont.begin(); it != cont.end(); ++it)
    if (out != cont.begin() && *(out - 1) == *it)
      (out - 1)->Merge(*it);
    else
      *out++ = *it;
  return out;
}

void PreResultAggregator::Flush(Type idx)
{
  ContT & cont = m_buffers[idx];
  cont.erase(Unique(cont), cont.end());

  auto const better = [](ValueT const & a, ValueT const & b) { return a.Compare(b); };
  std::sort(cont.begin(), cont.end(), better);

  // The full name of a candidate is read when the cut is going to drop it and the full name could keep it: with the
  // name the candidate may take a place of another one, which is then asked too. Up to kMaxNamesRead names are
  // read: a word or a prefix of more candidates names nothing.
  double const fullNameScore = RankingSignals::GetFullNameScore(SearchResult::FullName::OfParse);
  if (!cont.empty() && cont.front().GetCutScore() > m_namesTop[idx] + fullNameScore)
  {
    m_namesTop[idx] = cont.front().GetCutScore();
    m_namesRead[idx] = 0;
  }
  while (cont.size() > m_maxCount)
  {
    double const last = cont[m_maxCount - 1].GetCutScore();
    size_t asked = 0;
    bool found = false;
    for (auto it = cont.begin() + m_maxCount; it != cont.end(); ++it)
    {
      if (it->m_fullName)
        continue;
      // Sorted: the next ones get no place either.
      if (it->GetCutScore() + fullNameScore <= last)
        break;
      if (m_namesRead[idx] == kMaxNamesRead)
        break;
      auto const fullName = m_fullNameFn(idx, *it);
      it->m_fullName = fullName.value_or(SearchResult::FullName::No);
      // A reading without a name has nothing to read: the peaks of "гора" before the volcano "Эльбрус" of "гора
      // эльбрус" do not take its read.
      if (!fullName)
        continue;
      ++m_namesRead[idx];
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
