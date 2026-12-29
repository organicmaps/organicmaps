#include "search-v2/search.hpp"

#include "search-v2/category_set.hpp"
#include "search-v2/house_set.hpp"
#include "search-v2/multilang.hpp"
#include "search-v2/place_set.hpp"
#include "search-v2/poi_name_set.hpp"
#include "search-v2/postcode_set.hpp"
#include "search-v2/search_context.hpp"
#include "search-v2/set_op.hpp"
#include "search-v2/street_set.hpp"
#include "search-v2/utils.hpp"

#include "indexer/feature_utils.hpp"

#include "geometry/distance_on_sphere.hpp"

#include "base/assert.hpp"
#include "base/buffer_vector.hpp"
#include "base/stl_helpers.hpp"

#include <algorithm>
#include <limits>
#include <optional>
#include <vector>

namespace search::v2
{
namespace
{
// The sets of a sample: a token takes one at most.
using SetsT = buffer_vector<SearchSetPtr, Tokenizer::kMaxTokens>;

/// The size of the house number of a parse: the reading of a house which stands in for a missing number leaves the
/// number out, @see idset::Errors::IsHouseNeighbour.
uint16_t GetHouseNumberSize(SearchContext const & ctx, SearchResult::Parse const & parse)
{
  size_t size = 0;
  for (size_t i = 0; i < parse.size(); ++i)
    if (parse[i] == PredicateT::HOUSE)
      size += ctx.m_tokenizer.GetToken(i).size();
  return static_cast<uint16_t>(size);
}
}  // namespace

Search::Search(SearchContextFile & ctx) : m_ctx(ctx), m_samplesGenerator(*this, ctx) {}

void Search::Clear()
{
  m_result.Clear();
  m_merges.clear();
  m_refines.clear();
  m_steps.clear();
  m_postcodeJoins.clear();
  m_parseIds.clear();
  m_laneSamples.clear();
  m_laneCandidates.clear();
  m_typePois.reset();
}

SearchResult::PreResult Search::MakePreResult(SampleCandidate const & candidate, uint32_t parseIdx, int8_t hnIndex)
{
  SearchResult::PreResult pre{.m_id = candidate.m_id, .m_cellDistance = candidate.m_cellDistance};
  pre.m_matches[0] = {.m_parse = parseIdx,
                      .m_errors = candidate.m_errors,
                      .m_errorsCount = candidate.m_errorsCount,
                      .m_hnIndex = hnIndex,
                      .m_houseGap = candidate.m_houseGap,
                      .m_preScore = candidate.m_preScore};
  pre.m_matchesCount = 1;
  return pre;
}

template <class FnT>
SearchSetPtr const & Search::GetJoin(Joins & joins, SearchSetPtr const & a, SearchSetPtr const & b, FnT && join)
{
  auto const [it, added] = joins.try_emplace({a.get(), b.get()});
  if (added)
    it->second = {a, b, join()};
  return it->second.m_result;
}

SearchSetPtr Search::Intersect(SearchSetPtr const & a, SearchSetPtr const & b) const
{
  if (!a || !b)
    return nullptr;

  return IntersectImpl(a, b);
}

template <class TFilter>
bool Search::ProcessSample(size_t index, std::vector<SearchSetPtr> const & sample, TFilter && filter, int8_t hnIndex,
                           SearchResult::Parse const & parse)
{
  // A category of the places qualifies the places of the nearest token which names a place of it, the token before
  // it first, and before the tokens of the places are merged: "Multnomah County" of "Old Town Portland Multnomah
  // County" is the county and not the neighbourhood, "av santa fe" of "san martin city av santa fe" is in the city.
  // A category which qualifies none of them stays one of the POIs.
  SetsT sets(sample.begin(), sample.end());
  auto const findPlaces = [&sets](size_t tokenIdx) -> SearchSetPtr *
  {
    for (auto & ptr : sets)
    {
      auto const predicate = ptr->GetPredicateId();
      if (ptr->GetTokenIdx() == tokenIdx && (predicate == PredicateT::PLACE || predicate == PredicateT::STATE))
        return &ptr;
    }
    return nullptr;
  };
  for (size_t i = 0; i < sets.size();)
  {
    SearchSetPtr const category = sets[i];
    auto const * qualifier =
        category->GetPredicateId() == PredicateT::CATEGORY ? CastTo<CategorySet>(category) : nullptr;
    if (qualifier)
      category->Load();
    bool qualified = false;
    if (qualifier && !qualifier->GetPlaceCategories().empty())
    {
      size_t const idx = category->GetTokenIdx();
      for (size_t distance = 1; distance < Tokenizer::kMaxTokens && !qualified; ++distance)
      {
        for (size_t const tokenIdx : {idx - distance, idx + distance})
        {
          // An index before the first token is of no set.
          auto * places = findPlaces(tokenIdx);
          if (!places)
            continue;
          (*places)->Load();
          auto const & copy = GetJoin(m_merges, *places, category, [&]
          { return CastTo<BasePlaceSet>(*places)->CopyOfCategories(qualifier->GetPlaceCategories()); });
          if (copy)
          {
            *places = copy;
            qualified = true;
            break;
          }
        }
      }
    }
    if (qualified)
      sets.erase(sets.begin() + i);
    else
      ++i;
  }

  SetsT merged;
  for (size_t i = 0; i < sets.size();)
  {
    if (IsCancelled())
      return false;

    size_t j = i + 1;
    auto curPtr = sets[i];
    auto currPredicate = curPtr->GetPredicateId();
    curPtr->Load();

    while (j < sets.size() && sets[j]->GetPredicateId() == currPredicate)
    {
      if (IsCancelled())
        return false;

      auto newPtr = sets[j];
      newPtr->Load();
      curPtr = GetJoin(m_merges, curPtr, newPtr, [&] { return Intersect(curPtr, newPtr); });
      // Every same-predicate pair has a dispatch arm, @see v2::Intersect.
      ASSERT(curPtr, ());

      ++j;
    }

    i = j;
    merged.push_back(curPtr);
  }

  bool doProcess = true;
  for (auto & ptr : merged)
  {
    if (!ptr->NeedToProcess())
    {
      // Let an oversized set shrink itself to the most relevant candidates (each
      // set kind knows its own policy, @see SearchSet::Refine); if it stays
      // non-discriminative, the whole interpretation is dropped.
      if (auto const & refined = GetJoin(m_refines, ptr, nullptr, [&] { return ptr->Refine(m_distanceCalc->m_pivot); }))
        ptr = refined;
      if (!ptr->NeedToProcess())
      {
        doProcess = false;
        break;
      }
    }
  }
  if (!doProcess)
    return true;

  // The parse is kept when the sample gives a result.
  std::optional<uint32_t> parseIdx;

  auto const process = [&](SetsT const & predicates)
  {
    m_distanceCalc->StartSample();
    SearchSetPtr finalIntersection;
    for (auto const & ptr : predicates)
    {
      if (IsCancelled())
        return false;

      finalIntersection = GetJoin(m_steps, finalIntersection, ptr, [&]
      {
        SearchSetPtr result = finalIntersection ? Intersect(finalIntersection, ptr) : ptr;
        if (result)
          filter(result);
        return result;
      });
      if (!finalIntersection)
        return true;
      // The places go before the other sets by the intersect priority: they anchor the distances of the sets after
      // them.
      m_distanceCalc->SetAfterIsect(finalIntersection);
    }

    auto const ptr = CastTo<FinalSet>(finalIntersection);
    if (!ptr)
      return true;

    Type const type = ptr->GetResultType();
    // The signals of the reading which the cut knows: the parse, the errors and the distance of a candidate.
    RankingSignals reading;
    SetReadingSignals(type, parse, reading);
    reading.m_hasPosition = m_distanceCalc->m_position.has_value();
    reading.m_viewportRadius = m_distanceCalc->m_viewportRadius;
    // A house stands in for a missing number when the reading takes the other words of the query: "2 main street" is
    // no neighbour of "84-08 main street" by its "08". The house number of the sample tells its gap.
    HouseSet const * missing = nullptr;
    if (reading.m_unconsumed <= m_ctx.m_tokenizer.GetCutTokensSize())
      for (auto const & set : predicates)
        if (set->GetPredicateId() == PredicateT::HOUSE)
          missing = static_cast<HouseSet const *>(set.get());
    uint16_t const missingSize = missing ? GetHouseNumberSize(m_ctx, parse) : 0;
    // A token which the query repeats for the name of a place is in a name of the place as many times: "new york
    // new york" is the city in its state, not the city "New York" of four words, while "baden baden" is
    // "Baden-Baden".
    bool const repeated = type == Type::PLACE && SearchResult::HasRepeatedNameTokens(m_ctx, parse, type);
    ptr->ForEachID([&](idset::IdValue<uint32_t> id)
    {
      if (m_inRectOnly && !m_distanceCalc->m_viewport.IsPointInside(m_ctx.GetCenter(type, id.Get())))
        return;
      if (type == Type::POI && m_typePois && !idset::Find(*m_typePois, id.Get()))
        return;
      if (repeated && !SearchResult::HasNameTokens(m_ctx, type, id.Get(), parse))
        return;
      bool const isNeighbour = id.GetErrorKinds().IsHouseNeighbour();
      if (isNeighbour && !missing)
        return;
      auto const dist = m_distanceCalc->GetFastDistance(type, id);
      auto signals = reading;
      signals.m_errors = id.GetErrorKinds();
      if (isNeighbour)
      {
        // The reading of such a house leaves the number out, and the house is near it.
        auto const gap = missing->GetGap(PoiID(id.Get()));
        CHECK(gap, (m_ctx.GetPoiHN(PoiID(id.Get()))));
        signals.m_houseGap = gap->m_value;
        signals.m_unconsumed += missingSize;
      }
      // Unconsumed query chars are errors too; a long junk tail must not wrap around.
      auto const errors = static_cast<uint8_t>(
          std::min<size_t>(id.GetErrors() + signals.m_unconsumed, std::numeric_limits<uint8_t>::max()));
      // The distance to the nearest anchor of the sample stands for both distances of the final rank.
      signals.m_viewportDistance = signals.m_positionDistance = static_cast<float>(dist);
      SampleCandidate const candidate{.m_id = id.Get(),
                                      .m_cellDistance = dist,
                                      .m_preScore = static_cast<float>(signals.GetPreScore()),
                                      .m_errors = signals.m_errors,
                                      .m_errorsCount = errors,
                                      .m_houseGap = signals.m_houseGap,
                                      .m_type = type};
      // A lane keeps the candidates for the search which it helps: the cut takes them in the order of the samples.
      if (m_isLane)
      {
        if (!parseIdx)
        {
          parseIdx = 0;
          m_laneSamples.push_back({index, m_laneCandidates.size(), hnIndex, parse});
        }
        m_laneCandidates.push_back(candidate);
        return;
      }
      if (!parseIdx)
      {
        parseIdx = static_cast<uint32_t>(m_result.m_parses.size());
        m_result.m_parses.push_back(parse);
      }
      m_resultsAgg.Push(type, MakePreResult(candidate, *parseIdx, hnIndex));
    });
    return true;
  };

  auto const postal = std::find_if(merged.begin(), merged.end(),
                                   [](auto const & ptr) { return ptr->GetPredicateId() == PredicateT::POSTCODE; });
  if (postal == merged.end())
    return process(merged);

  auto const postcode = std::static_pointer_cast<PostcodeSet>(*postal);
  merged.erase(postal);
  // Consume the postcode into its typed holder, then use the ordinary address joins.
  for (auto const type : {Type::POI, Type::STREET, Type::PLACE})
  {
    if (IsCancelled())
      return false;
    SearchSetPtr holder = postcode->GetResultSet(type);
    if (!holder)
      continue;
    auto predicates = merged;
    auto const named = std::find_if(predicates.begin(), predicates.end(), [&](auto const & ptr)
    { return ptr->GetPredicateId() == holder->GetPredicateId(); });
    if (named != predicates.end())
    {
      // A postal token such as WEST must not act as a skippable street direction.
      SearchSetPtr const first = type == Type::STREET ? SearchSetPtr(postcode) : holder;
      holder = GetJoin(m_postcodeJoins, first, *named, [&] { return Intersect(first, *named); });
      predicates.erase(named);
    }

    if (type == Type::POI && holder)
    {
      auto const street = std::find_if(predicates.begin(), predicates.end(),
                                       [](auto const & ptr) { return ptr->GetPredicateId() == PredicateT::STREET; });
      if (street != predicates.end())
      {
        SearchSetPtr const pois = holder;
        holder = GetJoin(m_postcodeJoins, pois, *street, [&]
        { return IntersectPostcodePoi(*CastTo<PoiNameSet>(pois), *CastTo<StreetSet>(*street), m_ctx); });
        predicates.erase(street);
      }
    }
    if (!holder || CastTo<FinalSet>(holder)->Get().empty())
      continue;
    predicates.push_back(std::move(holder));
    std::sort(predicates.begin(), predicates.end(), [&](auto const & a, auto const & b)
    { return GetIntersectPriority(a->GetPredicateId()) < GetIntersectPriority(b->GetPredicateId()); });
    if (!process(predicates))
      return false;
  }

  return !IsCancelled();
}

SearchResult const & Search::operator()(Parameters const & params)
{
  return (*this)(params, {} /* helpers */, {} /* runLanes */);
}

SearchResult const & Search::operator()(Parameters const & params, std::vector<Search *> const & helpers,
                                        RunLanesFn const & runLanes)
{
  std::vector<Search *> lanes{this};
  lanes.insert(lanes.end(), helpers.begin(), helpers.end());
  auto const run = [&lanes, &runLanes](std::function<void(size_t)> const & fn)
  {
    if (lanes.size() == 1)
      fn(0);
    else
      runLanes(lanes.size(), fn);
  };

  // A lane tells its outcome to its own element.
  std::vector<uint8_t> done(lanes.size());
  run([&](size_t lane) { done[lane] = lanes[lane]->Prepare(params); });
  if (!done[0])
    return m_result;
  for (size_t i = 1; i < lanes.size(); ++i)
  {
    if (lanes[i]->m_result.m_isTerminated)
    {
      m_result.m_isTerminated = true;
      return m_result;
    }
  }
  // The lanes read the map one after another: a helper which has other samples, of a map which was edited between
  // them, takes no part.
  std::erase_if(lanes, [this](Search const * lane)
  { return lane != this && lane->m_samplesGenerator.GetSamples() != m_samplesGenerator.GetSamples(); });

  // Keep a wider pre-result pool: the aggregator cuts by the pre-score of the readings, with the full name of the
  // candidates which it would drop, while the signals of the names and of the features come later in Item::Calc -
  // MakeResults cuts to m_maxResultsNum after that re-rank.
  m_resultsAgg.Init(std::max(params.m_maxResultsNum, std::min(16 * params.m_maxResultsNum, kMaxCandidates)),
                    [this](Type type, SearchResult::PreResult const & pre)
  {
    // Any kept reading may name the candidate in full, not the one of the best pre-score only.
    std::optional<SearchResult::FullName> res;
    for (uint8_t i = 0; i < pre.m_matchesCount; ++i)
    {
      auto const & parse = m_result.m_parses[pre.m_matches[i].m_parse];
      if (SearchResult::GetNameTokens(parse, type) != 0)
      {
        // Like the name match of the result, @see GetBestNameMatch.
        res = std::max(res.value_or(FullName::No),
                       SearchResult::GetFullName(m_ctx, type, pre.m_id, parse, true /* withoutTypes */));
      }
    }
    return res;
  });

  for (auto * lane : lanes)
    lane->m_isLane = lanes.size() > 1;
  if (lanes.size() == 1)
  {
    std::vector<SearchSetPtr> sample;
    int hnIndex;
    SearchResult::Parse parse;
    for (size_t i = 0; i < m_samplesGenerator.GetSamples().size(); ++i)
    {
      if (m_samplesGenerator.GetSample(i, sample, hnIndex, parse) &&
          !ProcessSample(i, sample, [this](SearchSetPtr & p) { FilterImpl(p); }, hnIndex, parse))
      {
        m_result.m_isTerminated = true;
        return m_result;
      }
    }
  }
  else
  {
    auto const families = GetSampleFamilies();
    std::atomic<size_t> next = 0;
    run([&](size_t lane) { done[lane] = lanes[lane]->ProcessSamples(families, next); });
    if (std::find(done.begin(), done.begin() + lanes.size(), 0) != done.begin() + lanes.size())
    {
      m_result.m_isTerminated = true;
      return m_result;
    }
    AddLaneCandidates(lanes);
  }

  MakeResults(params.m_maxResultsNum, lanes, runLanes);
  return m_result;
}

bool Search::Prepare(Parameters const & params)
{
  Clear();
  SetLanguage(params.m_language, params.m_deviceLanguage);

  // Updating ctx.
  if (!m_ctx.m_tokenizer.Set(params.m_query))
    return false;

  m_distanceCalc->SetViewport(params.m_rect, params.m_pivot.value_or(params.m_rect.Center()), params.m_position);
  m_inRectOnly = params.m_inRectOnly;
  if (!params.m_poiTypes.empty())
  {
    m_typePois = GetTypePois(params.m_poiTypes);
    // The index has no types which the map does not draw, like the airports of World: they come by their names, and the
    // caller checks the types of the results.
    if (m_typePois->empty())
      m_typePois.reset();
  }

  if (!m_samplesGenerator.PrepareSamples())
  {
    m_result.m_isTerminated = true;
    return false;
  }
  // By the names of the categories, not by the category sets of this map: a map without a hotel has the cafe "Hotel",
  // which a category word names all the same.
  if (params.m_categoryTokens)
  {
    m_ctx.m_categoryTokens = params.m_categoryTokens->m_all;
    m_ctx.m_streetCategoryTokens = params.m_categoryTokens->m_streets;
  }
  else
  {
    m_ctx.m_categoryTokens = m_categoryCtx.GetWholeTokens(m_ctx.m_tokenizer, Tokenizer::kAllTokens, m_ctx.m_settings);
    m_ctx.m_streetCategoryTokens =
        m_categoryCtx.GetWholeTokens(m_ctx.m_tokenizer, m_ctx.m_categoryTokens, m_ctx.m_settings, true /* streets */);
  }
  m_ctx.m_streetTypeTokens = 0;
  for (size_t i = 0; i < m_ctx.m_tokenizer.GetCount(); ++i)
    if (m_ctx.m_settings.IsStreetType(m_ctx.m_tokenizer.GetToken(i)))
      m_ctx.m_streetTypeTokens |= Tokenizer::TokensMask{1} << i;
  return true;
}

Search::SampleFamilies Search::GetSampleFamilies() const
{
  struct Family
  {
    uint64_t m_complexity = 0;
    std::vector<size_t> m_samples;
  };
  std::vector<Family> families;
  std::map<std::pair<PredicateT, Tokenizer::TokensMask>, size_t> indexes;
  auto const & samples = m_samplesGenerator.GetSamples();
  for (size_t i = 0; i < samples.size(); ++i)
  {
    auto const [it, added] = indexes.try_emplace(m_samplesGenerator.GetFamily(i), families.size());
    if (added)
      families.emplace_back();
    auto & family = families[it->second];
    // A sample of one set has no joins to estimate.
    family.m_complexity += samples[i].first + 1;
    family.m_samples.push_back(i);
  }
  // The heaviest first: the light ones even the loads of the lanes in the end.
  std::stable_sort(families.begin(), families.end(),
                   [](Family const & a, Family const & b) { return a.m_complexity > b.m_complexity; });

  SampleFamilies result;
  for (auto & family : families)
    result.push_back(std::move(family.m_samples));
  return result;
}

bool Search::ProcessSamples(SampleFamilies const & families, std::atomic<size_t> & next)
{
  std::vector<SearchSetPtr> sample;
  int hnIndex;
  SearchResult::Parse parse;
  for (size_t i = next.fetch_add(1); i < families.size(); i = next.fetch_add(1))
  {
    for (auto const index : families[i])
      if (m_samplesGenerator.GetSample(index, sample, hnIndex, parse) &&
          !ProcessSample(index, sample, [this](SearchSetPtr & p) { FilterImpl(p); }, hnIndex, parse))
        return false;
  }
  return true;
}

void Search::AddLaneCandidates(std::vector<Search *> const & lanes)
{
  // {the lane, the index of the sample in the lane} by the index of the sample: a sample goes by one lane.
  std::vector<std::pair<Search const *, size_t>> samples(m_samplesGenerator.GetSamples().size());
  for (auto const * lane : lanes)
  {
    for (size_t i = 0; i < lane->m_laneSamples.size(); ++i)
    {
      auto & sample = samples[lane->m_laneSamples[i].m_index];
      ASSERT(!sample.first, (lane->m_laneSamples[i].m_index));
      sample = {lane, i};
    }
  }

  for (auto const & [lane, i] : samples)
  {
    if (!lane)
      continue;
    auto const & sample = lane->m_laneSamples[i];
    size_t const end =
        i + 1 < lane->m_laneSamples.size() ? lane->m_laneSamples[i + 1].m_begin : lane->m_laneCandidates.size();
    auto const parseIdx = static_cast<uint32_t>(m_result.m_parses.size());
    m_result.m_parses.push_back(sample.m_parse);
    for (size_t j = sample.m_begin; j < end; ++j)
    {
      auto const & candidate = lane->m_laneCandidates[j];
      m_resultsAgg.Push(candidate.m_type, MakePreResult(candidate, parseIdx, sample.m_hnIndex));
    }
  }
}

LangsBufferT MakeLangs(std::string const & language, std::string const & deviceLanguage)
{
  LangsBufferT langs;
  for (auto const * subtag : {&deviceLanguage, &language})
  {
    int8_t const code = util::GetLangCode(*subtag);
    if (code >= 0 && (langs.empty() || langs.back() != code))
      langs.push_back(code);
  }
  return langs;
}

void Search::SetLanguage(std::string const & language, std::string const & deviceLanguage)
{
  m_langs = MakeLangs(language, deviceLanguage);
  m_ctx.m_userLangs.clear();
  for (auto const lang : m_langs)
    for (auto const similar : feature::GetSimilar(lang))
      if (!base::IsExist(m_ctx.m_userLangs, similar))
        m_ctx.m_userLangs.push_back(similar);
  m_categoryCtx.SetLocales(language, deviceLanguage);
}

namespace
{
template <class T>
T Saturate(size_t value)
{
  return static_cast<T>(std::min<size_t>(value, std::numeric_limits<T>::max()));
}
}  // namespace

void Search::SetReadingSignals(Type type, SearchResult::Parse const & parse, RankingSignals & signals) const
{
  signals.m_unconsumed = Saturate<uint16_t>(SearchResult::GetUnconsumedSize(m_ctx, parse));
  signals.m_querySize = Saturate<uint16_t>(m_ctx.m_tokenizer.GetSize());
  signals.m_tokens = static_cast<uint8_t>(m_ctx.m_tokenizer.GetCount());
  auto const roles = SearchResult::GetRoles(parse, type);
  signals.m_nameTokens = roles.m_name;
  signals.m_categoryTokens = roles.m_category;
  signals.m_streetTokens = roles.m_street;
  signals.m_sampleRank = roles.m_runs;
  signals.m_houseByStreet = roles.m_houseByStreet;
  signals.m_nameCategoryTokens = SearchResult::GetNameCategoryTokens(parse, type, m_ctx.GetCategoryTokens(type));
  signals.m_type = type;
}

Search::CategoryTokens Search::GetCategoryTokens() const
{
  return {m_ctx.m_categoryTokens, m_ctx.m_streetCategoryTokens};
}

// The signals which a match and the feature tell: Calc() has taken the ones of the names.
void Search::SetSignals(Type type, SearchResult::PreResult::Match const & match, SearchResult::Parse const & parse,
                        size_t cutSize, SearchResult::Item & item) const
{
  auto & signals = item.m_signals;
  SetReadingSignals(type, parse, signals);
  // The words after the tokens which the address of the result has are words of the result.
  signals.m_unconsumed -= static_cast<uint16_t>(std::min<size_t>(cutSize, signals.m_unconsumed));
  signals.m_errors = match.m_errors;
  if (signals.m_errors.IsHouseNeighbour())
  {
    // The reading of such a house leaves the number out, and the house is near it.
    signals.m_unconsumed += GetHouseNumberSize(m_ctx, parse);
    signals.m_houseGap = match.m_houseGap;
    // Like the full address of a house, the number is missing on the street of the query: another street of a part of
    // its name does not go before the house with the number there, "9 grenelle" of "Quai de Grenelle" and "Rue de
    // Grenelle".
    if (base::IsExist(parse, PredicateT::STREET) && !signals.m_streetFull && !signals.m_streetWithoutType)
      signals.m_houseGap = 0;
  }
  // A category of the query asks for such a POI: the ATM of "sberbank atm" is not after the bank offices. An address
  // asks for the house.
  bool const hasCategory = base::IsExist(parse, PredicateT::CATEGORY);
  signals.m_auxiliary =
      type == POI && !hasCategory && !base::IsExist(parse, PredicateT::HOUSE) && m_ctx.IsAuxiliary(type, item.m_id);
  if (type == POI && hasCategory)
  {
    Tokenizer::TokensMask tokens = 0;
    for (size_t i = 0; i < parse.size(); ++i)
      if (parse[i] == PredicateT::CATEGORY)
        tokens |= Tokenizer::TokensMask{1} << i;
    auto const match = m_ctx.GetCategoryNameMatch(item.m_id, tokens, m_categoryCtx);
    signals.m_categoryPart.Add(match.m_matched, match.m_words);
  }
  // A minor way goes like a POI: the steps of a park take its name, while the street of an address may be a
  // service road or a footway.
  signals.m_type = type == STREET && m_ctx.IsAuxiliary(type, item.m_id) ? POI : type;
  auto const distance = [&item](m2::PointD const & pt)
  { return static_cast<float>(ms::DistanceOnEarth(item.m_center.y, item.m_center.x, pt.y, pt.x)); };
  signals.m_viewportDistance = distance(m_distanceCalc->m_viewport.Center());
  signals.m_viewportRadius = m_distanceCalc->m_viewportRadius;
  if (auto const & position = m_distanceCalc->m_position)
  {
    signals.m_hasPosition = true;
    signals.m_positionDistance = distance(*position);
  }
  signals.m_population = Saturate<uint8_t>(m_ctx.GetRank(type, item.m_id));
  signals.m_popularity = m_ctx.GetPopularity(type, item.m_id);
  signals.m_capital = type == PLACE ? m_ctx.GetCapitalLevel(item.m_id) : 0;
}

void Search::MakeResults(size_t maxCount, std::vector<Search *> const & lanes, RunLanesFn const & runLanes)
{
  m_result.m_pivot = m_distanceCalc->m_pivot;
  base::for_each_in_tuple(m_result.m_results,
                          [this](size_t i, auto & res) { res.resize(m_resultsAgg.Finish(static_cast<Type>(i))); });

  // Every candidate has its result already: the lanes fill different ones.
  std::atomic<size_t> next = 0;
  auto const makeItems = [&](size_t lane) { lanes[lane]->MakeItems(m_resultsAgg, next, m_result); };
  if (lanes.size() == 1)
    makeItems(0);
  else
    runLanes(lanes.size(), makeItems);

  base::for_each_in_tuple(m_result.m_results, [&](size_t i, auto & res)
  {
    // The candidates come in the order of their cut: the results go by their final rank.
    std::sort(res.begin(), res.end(), [](auto const & a, auto const & b) { return (a.Compare(b) < 0); });
    if (i == Type::POI)
    {
      // The houses which stand in for a missing number are the ones of one street, the best of them, and not two of
      // every town around. Another reading of the query may give the street two more.
      size_t constexpr kMaxNeighbours = 2;
      size_t count = 0;
      std::optional<SearchContext::AddressStreet> street;
      std::erase_if(res, [&](auto const & item)
      {
        if (!item.m_matchErrors.IsHouseNeighbour())
          return false;
        auto const itemStreet = m_ctx.GetHouseStreet(item.m_id);
        if (!street)
          street = itemStreet;
        return itemStreet != *street || ++count > kMaxNeighbours;
      });
      for (auto & item : res)
        item.m_withoutBuilding = item.m_withoutBuilding && street && m_ctx.GetHouseStreet(item.m_id) == *street;
    }
    if (res.size() > maxCount)
      res.resize(maxCount);
  });
}

void Search::MakeItems(PreResultAggregator const & candidates, std::atomic<size_t> & next, SearchResult & result)
{
  for (;;)
  {
    // The index of a candidate among the ones of all the types.
    size_t index = next.fetch_add(1);
    bool made = false;
    base::for_each_in_tuple(result.m_results, [&](size_t i, auto & res)
    {
      if (made)
        return;
      if (index < res.size())
      {
        Type const type = static_cast<Type>(i);
        MakeItem(type, candidates.Get(type)[index], result, res[index]);
        made = true;
      }
      else
        index -= res.size();
    });
    if (!made)
      break;
  }
}

template <class Item>
void Search::MakeItem(Type type, SearchResult::PreResult const & pre, SearchResult const & result, Item & data)
{
  data.m_id = pre.m_id;

  data.m_center = m_ctx.GetCenter(type, data.m_id);
  data.SetDistanceTo(result.m_pivot);
  data.m_name = m_ctx.GetName(type, data.m_id, m_langs);

  // No sample takes the words after the tokens: the tail of a long address, which the address of the result
  // may have.
  size_t cutSize = 0;
  uint32_t cutTokens = 0;
  if (auto const & cut = m_ctx.m_tokenizer.GetCutTokens(); !cut.empty())
  {
    cutTokens = m_ctx.GetAddressCutTokens(type, data.m_id);
    for (size_t k = 0; k < cut.size(); ++k)
      if ((cutTokens >> k & 1) != 0)
        cutSize += cut[k].size();
  }

  // A kept sample is one reading with its own signals: the errors of a parse with the names of another one
  // describe no reading. The reading which scores more is the result.
  auto const score = [&](SearchResult::PreResult::Match const & match, Item & item)
  {
    item.m_parse = match.m_parse;
    item.m_matchErrors = match.m_errors;
    item.m_errorsCount = match.m_errorsCount;
    // Not "= {}": GCC has no conversion from {} to an aggregate with default initialized enum bit-fields.
    item.m_signals = RankingSignals();
    auto const & parse = result.m_parses[match.m_parse];
    if constexpr (std::is_same_v<Item, SearchResult::Poi>)
      item.m_streetID = GetNearbyStreet(match, parse, item.m_id);
    // The signals of a place take the tokens which its names have not for the ones of its holder.
    if (type == PLACE)
    {
      auto const reading = SearchResult::GetPlaceReading(m_ctx, item.m_id, parse);
      item.Calc(match, reading, m_ctx);
      SetSignals(type, match, reading, cutSize, item);
    }
    else
    {
      item.Calc(match, parse, m_ctx);
      SetSignals(type, match, parse, cutSize, item);
    }
    item.m_relevance = item.m_signals.GetScore();
  };
  score(pre.GetBest(), data);
  auto const makeReading = [](Item const & item)
  {
    auto const & errors = item.m_signals.m_errors;
    return SearchResult::Item::Reading{item.m_parse, item.m_signals.m_unconsumed,
                                       errors.GetTypos() == 0 && errors.GetStructural() < hn::kPartMatch};
  };
  // A house which stands in for a missing number goes by that reading, not by one which leaves out a part of the query
  // too: "16 к9" is a house 16 without the "к2" of "16 к2".
  auto const isBetter = [](Item const & a, Item const & b)
  {
    bool const isNeighbour = a.m_matchErrors.IsHouseNeighbour();
    if (isNeighbour != b.m_matchErrors.IsHouseNeighbour() && (isNeighbour ? b : a).m_signals.m_unconsumed != 0)
      return isNeighbour;
    return a.m_relevance > b.m_relevance;
  };
  data.m_readings[0] = makeReading(data);
  for (uint8_t k = 1; k < pre.m_matchesCount; ++k)
  {
    auto other = data;
    score(pre.m_matches[k], other);
    data.m_readings[k] = makeReading(other);
    if (isBetter(other, data))
    {
      other.m_readings = data.m_readings;
      data = std::move(other);
    }
  }
  data.m_readingsCount = pre.m_matchesCount;
  // Only a building number leaves neighbours next to such a house, @see MakeResults.
  data.m_withoutBuilding =
      std::any_of(pre.m_matches.begin(), pre.m_matches.begin() + pre.m_matchesCount,
                  [](auto const & match) { return match.m_errors.GetStructural() == hn::kPartMatch; });

  // The address parts are display strings too: localize the street name
  // (the parent chain is localized by the caller via GetParents(langs)).
  if constexpr (std::is_same_v<Item, SearchResult::Poi>)
  {
    if (!m_langs.empty() && data.m_streetID != kInvalidStreetID)
      data.m_streetName = m_ctx.GetName(Type::STREET, data.m_streetID, m_langs);

    auto const & parse = result.m_parses[data.m_parse];
    data.m_withoutPostcode = !data.m_matchErrors.IsHouseNeighbour() && base::IsExist(parse, PredicateT::HOUSE) &&
                             SearchResult::IsWithoutPostcode(m_ctx, parse, cutTokens);
  }
}

}  // namespace search::v2
