#include "search-v2/samples_generator.hpp"

#include "search-v2/house_number_parts.hpp"
#include "search-v2/house_set.hpp"
#include "search-v2/search_context.hpp"

#include "base/assert.hpp"
#include "base/stl_helpers.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace search::v2
{
namespace
{
// Up to 3 tokens of a house number: "63 17 литт", "16 к2 литв", and the building part words which name its parts:
// "корпус 339б строение 1".
uint32_t constexpr kMaxHouseTokens = 3;

/// @param[in] tokens  The predicate of every query token in a sample, COUNT for a token which the sample leaves out.
/// @return false if a token of another predicate stands between the street and the house number: "северная аллея
/// снт дружный 2" is not the house 2 of the street. A left out word does not split them: "ленина дом 5".
bool IsHouseNextToStreet(std::array<PredicateT, Tokenizer::kMaxTokens> const & tokens)
{
  int stFirst = -1, stLast = -1, hnFirst = -1, hnLast = -1;
  for (int i = 0; i < static_cast<int>(tokens.size()); ++i)
  {
    if (tokens[i] == PredicateT::STREET)
    {
      stLast = i;
      if (stFirst < 0)
        stFirst = i;
    }
    else if (tokens[i] == PredicateT::HOUSE)
    {
      hnLast = i;
      if (hnFirst < 0)
        hnFirst = i;
    }
  }
  if (stFirst < 0 || hnFirst < 0)
    return true;

  int const from = hnFirst > stLast ? stLast : hnLast;
  int const to = hnFirst > stLast ? hnFirst : stFirst;
  for (int i = from + 1; i < to; ++i)
    if (tokens[i] != PredicateT::COUNT)
      return false;
  return true;
}
}  // namespace

// The predicates of a sample token by token, to tell if each of them goes without a gap:
// "hn st st" - ok
// "st hn st" - not ok
// "pl post pl" - ok (POSTCODE can split PLACE)
// "pl hn pl", "pl hn post pl" - ok (the HOUSE of a place can split PLACE: "Sunnehof 2, 8932 Mettmenstetten")
// "pl st post pl" - not ok (only an adjacent POSTCODE or HOUSE continues PLACE)
// "post pl post" - not ok
class SamplesGenerator::Continuity
{
public:
  Continuity() { m_last.fill(kNone); }

  bool Has(PredicateT predicate) const { return m_last[static_cast<size_t>(predicate)] != kNone; }

  /// @return false if the next predicate of the sample comes after a gap: no predicate after it mends the sample.
  bool Add(PredicateT predicate)
  {
    auto & last = m_last[static_cast<size_t>(predicate)];
    if (last != kNone && last + 1 != m_size)
      return false;
    last = m_size;

    // A postcode which follows the place is taken for the place, and so is the house number of a house without a
    // street, whose address is its place: the farm "Sunnehof 2" of "8932 Mettmenstetten".
    if (predicate == PredicateT::POSTCODE || predicate == PredicateT::HOUSE)
    {
      auto & place = m_last[static_cast<size_t>(PredicateT::PLACE)];
      if (place != kNone && place + 1 == m_size)
        place = m_size;
    }

    ++m_size;
    return true;
  }

private:
  static constexpr int8_t kNone = -1;

  // The index in the sample of the last token of every predicate.
  std::array<int8_t, static_cast<size_t>(PredicateT::COUNT)> m_last;
  int8_t m_size = 0;
};

// Sized for Tokenizer::kMaxTokens x the biggest per-token predicate count (SearchFull has 7):
// a smaller cache is scan-evicted within one PrepareSamples pass and loses all
// cross-keystroke reuse for longer queries.
SamplesGenerator::SamplesGenerator(PredicateGen & predicateGen, SearchContext & ctx)
  : m_predicatesCache(70)
  , m_predicateGen(predicateGen)
  , m_ctx(ctx)
{}

void SamplesGenerator::GetOrUpdateCache(SearchSetPtr & p)
{
  bool found;
  auto & cached = m_predicatesCache.Find(p->GetCacheKey(), found);
  if (!found)
  {
    cached = p;
    p->Load();
    return;
  }

  // A token which the query repeats ("main street main"): the set of the cache stands for the token at its own
  // position, and a set knows its position. This one is loaded again.
  auto const & tokenizer = m_ctx.m_tokenizer;
  size_t const other = cached->GetTokenIdx();
  if (other != p->GetTokenIdx() && other < tokenizer.GetCount() && tokenizer.GetToken(other) == p->GetToken() &&
      tokenizer.IsPrefix(other) == !p->IsToken())
  {
    p->Load();
    return;
  }
  AssignFromCache(p, cached);
}

Tokenizer::TokensMask SamplesGenerator::GetTokens(PredicateT predicate) const
{
  Tokenizer::TokensMask tokens = 0;
  for (size_t i = 0; i < m_branches.size(); ++i)
    if (base::AnyOf(m_branches[i],
                    [predicate](SearchSetPtr const & ptr) { return ptr && ptr->GetPredicateId() == predicate; }))
      tokens |= Tokenizer::TokensMask{1} << i;
  return tokens;
}

bool SamplesGenerator::PrepareSamples()
{
  // reset internal state
  m_branches.clear();
  m_samples.clear();
  m_samplePos = 0;
  m_mergedHouses.clear();
  m_rangeGaps.clear();

  // The id of a sample numbers its branches, the first token in the lowest digit (@see GenerateSample):
  // the product of the per-token predicate counts must fit uint32_t.
  uint32_t const numTokens = m_ctx.m_tokenizer.GetCount();
  ASSERT_GREATER(numTokens, 0, ());
  ASSERT_LESS_OR_EQUAL(numTokens, Tokenizer::kMaxTokens, ());

  // Building branches.
  for (size_t i = 0; i < numTokens; ++i)
  {
    auto predicates = m_predicateGen.ProcessToken(i);

#ifndef NDEBUG
    size_t const count = predicates.size();
    ASSERT_GREATER(count, 0, ());
    for (size_t j = 0; j < count - 1; ++j)
      for (size_t k = j + 1; k < count; ++k)
        ASSERT_NOT_EQUAL(predicates[j]->GetPredicateId(), predicates[k]->GetPredicateId(), ());
#endif

    for (auto & p : predicates)
    {
      if (IsCancelled())
        return false;

      // A cached set keeps the token index of its last token, while a house number merges its tokens by their
      // indexes, "1 unit 1": a house set has nothing to load anyway.
      if (p->GetPredicateId() != PredicateT::HOUSE)
        GetOrUpdateCache(p);
    }

    m_branches.push_back(std::move(predicates));
  }

  // remove obviously empty samples with zero complexity
  // except an HN CONTINUATION after an HN: digits ("84 07"), literal suffixes
  // ("107 E" -> `107e`), building parts ("16 к2 литв") - @see MergeHouseTokens.
  bool prevTokenHn = false;
  size_t tokenIdx = 0;
  for (auto & predicates : m_branches)
  {
    if (IsCancelled())
      return false;

    auto const & token = m_ctx.m_tokenizer.GetToken(tokenIdx);
    bool const continuation =
        prevTokenHn && (hn::IsContinuationToken(m_ctx.m_settings, token) ||
                        (m_ctx.m_tokenizer.IsPrefix(tokenIdx) && hn::IsBuildingPartPrefix(m_ctx.m_settings, token)));
    // A building part word starts the house number of the next token: "корпус 339б строение 1".
    bool const leading = tokenIdx + 1 < m_branches.size() &&
                         hn::QueryParse(m_ctx.m_settings, {token, m_ctx.m_tokenizer.GetToken(tokenIdx + 1)},
                                        m_ctx.m_tokenizer.IsPrefix(tokenIdx + 1))
                             .IsValid();

    auto it = std::remove_if(predicates.begin(), predicates.end(), [continuation, leading](SearchSetPtr const & ptr)
    {
      bool const preserveSecondHn = ptr->GetPredicateId() == PredicateT::HOUSE && (continuation || leading);
      return !preserveSecondHn && ptr->EstimateComplexity() == 0;
    });
    predicates.erase(it, predicates.end());

    // Continuations count too, so chains like "16 к2 литв" survive.
    prevTokenHn =
        base::AnyOf(predicates, [](SearchSetPtr const & ptr) { return ptr->GetPredicateId() == PredicateT::HOUSE; });
    ++tokenIdx;
  }

  // add permutations without tokens
  for (size_t i = 0; i < m_branches.size(); ++i)
  {
    if (IsCancelled())
      return false;

    auto & predicates = m_branches[i];

    // if postcode -> add permutations without it to handle possible redundant data
    // if hn -> add permutations without it to have fallback to street if address is
    // unknown. Surviving HOUSE branches are valid anchors or continuations - both
    // deserve the fallback (a wrong "к2"/"07" must not poison every sample).
    bool const address = base::AnyOf(predicates, [](SearchSetPtr const & ptr)
    {
      PredicateT const id = ptr->GetPredicateId();
      return id == PredicateT::POSTCODE || id == PredicateT::HOUSE;
    });

    // if last token is stopword prefix -> add permutations with skipped last token
    auto const & token = m_ctx.m_tokenizer.GetToken(i);
    bool const stopWord = (m_ctx.m_tokenizer.IsPrefix(i) && m_ctx.m_settings.IsStopWordPrefix(token)) ||
                          m_ctx.m_settings.IsStopWord(token);

    // a street type may go without: "avenida santa fe street" is "Avenida Santa Fe", and so a stop word which
    // the tokenizer keeps for its synonyms: "la France à Paris Rue de la Paix"
    bool const streetType = m_ctx.m_settings.IsStreetType(token);

    // skip if empty, or if only the places of the World map have the token: like a query out of this map
    bool const found = base::AnyOf(predicates, [](SearchSetPtr const & ptr) { return ptr->HasOwnCandidates(); });

    // a word which announces the house number of the next token: "19 квартал, дом 2" is the house 2, not a POI
    // "Дом ..."
    bool const houseWord = i + 1 < m_branches.size() && m_ctx.m_settings.IsHouseWord(token) &&
                           strings::IsASCIIDigit(m_ctx.m_tokenizer.GetToken(i + 1)[0]);

    bool const skipToken = address || stopWord || streetType || houseWord || !found;
    // A sample leaves out a stop word or a word which finds nothing, also inside a range of the places, while a
    // street type, a house number and a postcode end the range: "city" of "san martin city av santa fe" is not a
    // category of "Santa Fe".
    m_rangeGaps.push_back(stopWord || (!found && !streetType && !address));
    if (skipToken || m_ctx.m_skipAnyToken)
      predicates.push_back(nullptr);
  }

  SamplesBuilder builder;
  size_t const count = m_branches.size();
  if (!AddSamples(builder, 0 /* tokenIdx */, 0 /* sampleId */, 1 /* idScale */, {}, 0 /* numHouseTokens */, 0, count))
    return false;
  // The parts of the query: every continuous range of its tokens takes its places, its states and their qualifiers
  // without the tokens around it ("W W C", "C W C", not "W C W").
  if (m_ctx.m_skipAnyToken)
  {
    for (size_t begin = 0; begin < count; ++begin)
      for (size_t end = begin + 1; end <= count; ++end)
        if (end - begin < count && !AddSamples(builder, 0, 0, 1, {}, 0, begin, end))
          return false;
  }
  std::sort(m_samples.begin(), m_samples.end());
  // A range with a gap at an end of it is a shorter range too.
  m_samples.erase(std::unique(m_samples.begin(), m_samples.end()), m_samples.end());

  return true;
}

bool SamplesGenerator::GetSample(SampleT & sample, std::pair<uint32_t, int> & rank, SearchResult::Parse & parse)
{
  while (m_samplePos < m_samples.size())
  {
    uint32_t const sampleId = m_samples[m_samplePos].second;
    GenerateSample(sampleId, sample, &parse);

    ReorderBufferT reorderBuffer;
    reorderBuffer.reserve(sample.size());
    ReorderSampleForIntersect(sample, reorderBuffer);

    // Rank counts per-token predicates, so it runs BEFORE the HN merge below.
    rank = GetSampleRank(sample);

    MergeHouseTokens(sample);

    m_samplePos += 1;

    // A house number which does not parse matches nothing: a building part word or a continuation without the number
    // before it, "корпус" of "корпус 339б".
    if (std::none_of(sample.begin(), sample.end(), [](SearchSetPtr const & set)
    { return set->GetPredicateId() == PredicateT::HOUSE && set->EstimateComplexity() == 0; }))
      return true;
  }
  return false;
}

void SamplesGenerator::MergeHouseTokens(SampleT & sample)
{
  size_t i = 0;
  while (i < sample.size())
  {
    if (sample[i]->GetPredicateId() != PredicateT::HOUSE)
    {
      ++i;
      continue;
    }

    // HOUSE entries are contiguous and tokenIdx-ordered after the reorder.
    size_t j = i + 1;
    while (j < sample.size() && sample[j]->GetPredicateId() == PredicateT::HOUSE)
      ++j;

    if (j - i > 1)
    {
      // Consume the tokens right away into one multi-token HouseSet ("84 07",
      // "63 17 литт") - the parts normal form makes the separators irrelevant.
      // The samples which merge the same tokens share the set, like the sets of one token.
      uint32_t tokensMask = 0;
      for (size_t k = i; k < j; ++k)
        tokensMask |= uint32_t{1} << sample[k]->GetTokenIdx();
      auto & house = m_mergedHouses[tokensMask];
      if (!house)
      {
        std::vector<strings::UniString> tokens;
        for (size_t k = i; k < j; ++k)
          tokens.push_back(m_ctx.m_tokenizer.GetToken(sample[k]->GetTokenIdx()));
        bool const isPrefix = !sample[j - 1]->IsToken();
        house = std::make_shared<HouseSet>(sample[i]->GetTokenIdx(), m_ctx, tokens, isPrefix);
      }

      sample[i] = house;
      sample.erase(sample.begin() + i + 1, sample.begin() + j);
      j = i + 1;
    }

    i = j;
  }
}

bool SamplesGenerator::AddSamples(SamplesBuilder & builder, size_t tokenIdx, uint32_t sampleId, uint32_t idScale,
                                  Continuity continuity, uint32_t numHouseTokens, size_t begin, size_t end)
{
  if (IsCancelled())
    return false;

  // A part of the query names a place: its category alone is not one.
  bool const part = end - begin < m_branches.size();
  if (tokenIdx == m_branches.size())
  {
    if (builder.m_sample.empty() || (part && !continuity.Has(PredicateT::PLACE) && !continuity.Has(PredicateT::STATE)))
      return true;

    builder.m_ordered = builder.m_sample;
    ReorderSampleForIntersect(builder.m_ordered, builder.m_reorderBuffer);
    m_samples.emplace_back(EstimateSampleComplexity(builder.m_ordered), sampleId);
    return true;
  }

  // A sample which is not continuous or has too many house number tokens stays so with any tokens after
  // these ones: the samples which start like it are not walked.
  auto const & predicates = m_branches[tokenIdx];
  uint32_t const nextScale = idScale * static_cast<uint32_t>(predicates.size());
  bool const inRange = begin <= tokenIdx && tokenIdx < end;
  for (uint32_t i = 0; i < predicates.size(); ++i)
  {
    // No predicate: the sample is without the token.
    auto const & ptr = predicates[i];
    if (m_ctx.m_skipAnyToken)
    {
      // A token of the range is taken, by a set of the places when the range is a part of the query, or left out
      // when it is a gap; a token out of the range is left out.
      bool const allowed = ptr ? inRange && (!part || ptr->NamesPlace()) : !inRange || m_rangeGaps[tokenIdx];
      if (!allowed)
        continue;
    }

    auto next = continuity;
    uint32_t houseTokens = numHouseTokens;
    if (ptr)
    {
      if (ptr->GetPredicateId() == PredicateT::HOUSE &&
          !hn::IsBuildingPartPrefix(m_ctx.m_settings, m_ctx.m_tokenizer.GetToken(tokenIdx)))
        ++houseTokens;
      if (houseTokens > kMaxHouseTokens || !next.Add(ptr->GetPredicateId()))
        continue;
      builder.m_sample.push_back(ptr);
    }

    bool const isOK =
        AddSamples(builder, tokenIdx + 1, sampleId + i * idScale, nextScale, next, houseTokens, begin, end);
    if (ptr)
      builder.m_sample.pop_back();
    if (!isOK)
      return false;
  }
  return true;
}

void SamplesGenerator::GenerateSample(uint32_t sampleId, SampleT & sample, SearchResult::Parse * parse) const
{
  sample.clear();
  // By the branches: equal tokens of a query share their cached sets, which keep one token index.
  if (parse)
    parse->assign(m_branches.size(), PredicateT::COUNT);
  for (uint32_t tokenIdx = 0; tokenIdx < m_branches.size(); ++tokenIdx)
  {
    uint32_t const predicateIdx = sampleId % m_branches[tokenIdx].size();
    auto const & curBranch = m_branches[tokenIdx][predicateIdx];

    if (curBranch)
    {
      sample.push_back(curBranch);
      if (parse)
        (*parse)[tokenIdx] = curBranch->GetPredicateId();
    }

    sampleId /= m_branches[tokenIdx].size();
  }
}

void SamplesGenerator::ReorderSampleForIntersect(SampleT & sample, ReorderBufferT & buffer) const
{
  buffer.clear();
  for (uint32_t i = 0; i < sample.size(); ++i)
  {
    uint64_t constexpr scale = 1'000'000'000UL;
    auto const priority = m_predicateGen.GetIntersectPriority(sample[i]->GetPredicateId());
    uint64_t score = priority * scale;

    // house numbers reordering may cause invalid search, and the tokens of a postcode go in a row
    /// @todo: consider preserving order for other predicates
    if (sample[i]->GetPredicateId() == PredicateT::HOUSE || sample[i]->GetPredicateId() == PredicateT::POSTCODE)
      score += sample[i]->GetTokenIdx();
    else
      score += sample[i]->EstimateComplexity();

    buffer.order.push_back(std::make_pair(score, i));
  }

  std::sort(buffer.order.begin(), buffer.order.end());

  for (size_t i = 0; i < sample.size(); ++i)
  {
    uint32_t tokenIdx = buffer.order[i].second;
    buffer.sample.push_back(std::move(sample[tokenIdx]));
  }
  std::swap(sample, buffer.sample);
}

uint64_t SamplesGenerator::EstimateSampleComplexity(SampleT const & sample) const
{
  uint64_t overallCmpl = 0;
  auto prev = sample[0];
  uint64_t prevCmpl = prev->EstimateComplexity();
  for (size_t i = 1; i < sample.size(); ++i)
  {
    auto const cur = sample[i];
    uint64_t const curCmpl = cur->EstimateComplexity();
    uint64_t const intersectCmpl =
        m_predicateGen.GetIntersectionComplexity(prev->GetPredicateId(), prevCmpl, cur->GetPredicateId(), curCmpl);

    overallCmpl += intersectCmpl;
    prev = cur;
    prevCmpl = std::min(prevCmpl, curCmpl);  // We have no more than min as intersection.
  }
  return overallCmpl;
}

std::pair<uint32_t, int> SamplesGenerator::GetSampleRank(SampleT const & sample) const
{
  // Count predicates occurrences. More tokens define some predicate - better score.
  std::array<uint32_t, static_cast<size_t>(PredicateT::COUNT)> cnt;
  cnt.fill(0);

  // -1 = no house number. Token indices can exceed sample.size() when earlier
  // tokens are skipped, so sample.size() is NOT a valid sentinel here.
  int hnIdx = -1;
  int stCount = 0;
  std::array<PredicateT, Tokenizer::kMaxTokens> tokens;
  tokens.fill(PredicateT::COUNT);
  for (auto & ptr : sample)
  {
    PredicateT const predicate = ptr->GetPredicateId();
    tokens[ptr->GetTokenIdx()] = predicate;
    switch (predicate)
    {
    case PredicateT::HOUSE:
      if (hnIdx < 0 || ptr->GetTokenIdx() < static_cast<size_t>(hnIdx))
        hnIdx = static_cast<int>(ptr->GetTokenIdx());
      break;
    case PredicateT::STREET:
    case PredicateT::POSTCODE: ++stCount; break;
    default: break;
    }

    cnt[m_predicateGen.GetRankPriority(predicate)]++;
  }

  // Bigger predicate index (see PredicateGen::GetRankPriority) - better score.
  for (size_t i = 0; i < cnt.size(); ++i)
    if (cnt[i])
      cnt[i] += i;

  uint32_t res = 0;
  for (uint32_t c : cnt)
    res += c * c;

  if (hnIdx >= 0)
  {
    // A house number apart from its street ranks like a house number with a place.
    if (!IsHouseNextToStreet(tokens))
      stCount = 0;

    /// @todo Hack for better hn + st and less hn + place.
    double const score = stCount > 0 ? std::pow(res, std::min(4, stCount + 1)) : std::sqrt(res);
    // The boost of a long address (a house number with 9 postcode tokens) exceeds the range: saturate.
    res = static_cast<uint32_t>(std::min(std::round(score), double{std::numeric_limits<uint32_t>::max()}));
    return {res, hnIdx};
  }

  return {res, -1};
}

}  // namespace search::v2
