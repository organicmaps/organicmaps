#include "search-v2/search.hpp"

#include "search-v2/category_set.hpp"
#include "search-v2/multilang.hpp"
#include "search-v2/place_set.hpp"
#include "search-v2/poi_name_set.hpp"
#include "search-v2/postcode_set.hpp"
#include "search-v2/search_context.hpp"
#include "search-v2/set_op.hpp"
#include "search-v2/street_set.hpp"
#include "search-v2/utils.hpp"

#include "base/assert.hpp"
#include "base/buffer_vector.hpp"
#include "base/stl_helpers.hpp"

#include <algorithm>
#include <limits>
#include <optional>

namespace search::v2
{
namespace
{
// The sets of a sample: a token takes one at most.
using SetsT = buffer_vector<SearchSetPtr, Tokenizer::kMaxTokens>;
}  // namespace

Search::Search(SearchContextFile & ctx) : m_ctx(ctx), m_samplesGenerator(*this, ctx) {}

void Search::Clear()
{
  m_result.Clear();
  m_merges.clear();
  m_refines.clear();
  m_steps.clear();
  m_postcodeJoins.clear();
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
bool Search::ProcessSample(std::vector<SearchSetPtr> const & sample, TFilter && filter, uint32_t relevance,
                           int8_t hnIndex, size_t allTokensSize, SearchResult::Parse const & parse)
{
  SetsT merged;
  for (size_t i = 0; i < sample.size();)
  {
    if (IsCancelled())
      return false;

    size_t j = i + 1;
    auto curPtr = sample[i];
    auto currPredicate = curPtr->GetPredicateId();
    curPtr->Load();

    while (j < sample.size() && sample[j]->GetPredicateId() == currPredicate)
    {
      if (IsCancelled())
        return false;

      auto newPtr = sample[j];
      newPtr->Load();
      curPtr = GetJoin(m_merges, curPtr, newPtr, [&] { return Intersect(curPtr, newPtr); });
      // Every same-predicate pair has a dispatch arm, @see v2::Intersect.
      ASSERT(curPtr, ());

      ++j;
    }

    i = j;
    merged.push_back(curPtr);
  }

  // A category of the places qualifies the places of the sample before the joins with the other predicates take
  // them away: "av santa fe" of "san martin city av santa fe" is in the city. A category which qualifies none of
  // them stays one of the POIs.
  auto const find = [&merged](PredicateT predicate)
  {
    return std::find_if(merged.begin(), merged.end(),
                        [predicate](SearchSetPtr const & ptr) { return ptr->GetPredicateId() == predicate; });
  };
  auto const category = find(PredicateT::CATEGORY);
  auto places = find(PredicateT::PLACE);
  if (places == merged.end())
    places = find(PredicateT::STATE);
  auto const * qualifier = category != merged.end() ? CastTo<CategorySet>(*category) : nullptr;
  if (qualifier && !qualifier->GetPlaceCategories().empty() && places != merged.end())
  {
    auto const & qualified = GetJoin(m_merges, *places, *category, [&]
    { return CastTo<BasePlaceSet>(*places)->CopyOfCategories(qualifier->GetPlaceCategories()); });
    if (qualified)
    {
      *places = qualified;
      merged.erase(category);
    }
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

  size_t sampleTokensSize = 0;
  for (auto const & ptr : sample)
    sampleTokensSize += ptr->GetTokensSize();
  // An optional letter which the sample leaves out costs nothing, like a removed stop word, @see
  // Tokenizer::IsOptional.
  for (size_t i = 0; i < parse.size(); ++i)
    if (parse[i] == PredicateT::COUNT && m_ctx.m_tokenizer.IsOptional(i))
      allTokensSize -= m_ctx.m_tokenizer.GetToken(i).size();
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

      /// @todo SetBeforeIsect and SetAfterIsect depends on places intersect priority.
      /// For the full search Place set comes first (use SetAfterIsect),
      /// for the address search - comes last (use SetBeforeIsect).
      m_distanceCalc->SetBeforeIsect(ptr);
      finalIntersection = GetJoin(m_steps, finalIntersection, ptr, [&]
      {
        SearchSetPtr result = finalIntersection ? Intersect(finalIntersection, ptr) : ptr;
        if (result)
          filter(result);
        return result;
      });
      if (!finalIntersection)
        return true;
      m_distanceCalc->SetAfterIsect(finalIntersection);
    }

    auto const ptr = CastTo<FinalSet>(finalIntersection);
    if (!ptr)
      return true;

    Type const type = ptr->GetResultType();
    // The words after the first Tokenizer::kMaxTokens are left out by every sample.
    bool const full = allTokensSize == sampleTokensSize && m_ctx.m_tokenizer.GetCutTokensSize() == 0;
    bool const pureCategory = m_categoryQuery && full && std::all_of(parse.begin(), parse.end(), [](PredicateT p) {
      return p == PredicateT::CATEGORY;
    });
    uint8_t const ownTokens = SearchResult::GetOwnTokens(parse, type);
    // A token which the query repeats for the name of a place is in a name of the place as many times: "new york
    // new york" is the city in its state, not the city "New York" of four words, while "baden baden" is
    // "Baden-Baden".
    bool const repeated = type == Type::PLACE && SearchResult::HasRepeatedNameTokens(m_ctx, parse, type);
    ptr->ForEachID([&](idset::IdValue<uint32_t> id)
    {
      if (m_inRectOnly && !m_distanceCalc->m_viewport.IsPointInside(m_ctx.GetCenter(type, id.Get())))
        return;
      if (repeated && !SearchResult::HasNameTokens(m_ctx, type, id.Get(), parse))
        return;
      auto const dist = m_distanceCalc->GetFastDistance(type, id);
      // Unconsumed query chars are errors too; a long junk tail must not wrap around.
      auto const errors = static_cast<uint8_t>(
          std::min<size_t>(id.GetErrors() + (allTokensSize - sampleTokensSize), std::numeric_limits<uint8_t>::max()));
      if (!parseIdx)
      {
        parseIdx = static_cast<uint32_t>(m_result.m_parses.size());
        m_result.m_parses.push_back(parse);
      }
      m_resultsAgg.Push(type, {.m_id = id.Get(),
                               .m_relevance = relevance,
                               .m_cellDistance = dist,
                               .m_errorsCount = errors,
                               .m_hnIndex = hnIndex,
                               .m_matchErrors = id.GetErrorKinds(),
                               .m_parse = *parseIdx,
                               .m_nameParse = *parseIdx,
                               .m_ownTokens = ownTokens,
                               .m_fullParse = full ? *parseIdx : SearchResult::PreResult::kNoParse,
                               .m_fullMatchErrors = id.GetErrorKinds(),
                               .m_fullOwnTokens = ownTokens,
                               .m_pureCategory = pureCategory});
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
  Clear();
  SetLanguage(params.m_language, params.m_deviceLanguage);

  // Updating ctx.
  if (!m_ctx.m_tokenizer.Set(params.m_query))
    return m_result;

  size_t allTokensSize = 0;
  m_categoryQuery = true;
  for (size_t i = 0; i < m_ctx.m_tokenizer.GetCount(); ++i)
  {
    auto const & token = m_ctx.m_tokenizer.GetToken(i);
    allTokensSize += token.size();
    m_categoryQuery = m_categoryQuery && (m_ctx.m_tokenizer.IsOptional(i) || IsCategoryToken(token, m_categoryLocales));
  }

  m_distanceCalc->SetViewport(params.m_rect, params.m_pivot.value_or(params.m_rect.Center()));
  m_inRectOnly = params.m_inRectOnly;

  if (!m_samplesGenerator.PrepareSamples())
  {
    m_result.m_isTerminated = true;
    return m_result;
  }

  // Keep a wider pre-result pool: the aggregator cuts by the cheap
  // (errors, sample rank, cell distance) key, with the full name of the candidates
  // which it would drop, while the other informed signals (matched tokens, rank)
  // come later in Item::Calc - MakeResults cuts to m_maxResultsNum after that re-rank.
  m_resultsAgg.Init(std::max(params.m_maxResultsNum, std::min<size_t>(16 * params.m_maxResultsNum, 256)),
                    [this](Type type, SearchResult::PreResult const & pre)
  { return SearchResult::GetFullName(m_ctx, type, pre.m_id, m_result.m_parses[pre.m_nameParse]); });

  std::vector<SearchSetPtr> sample;
  std::pair<uint32_t, int> sampleRank;
  SearchResult::Parse parse;
  while (m_samplesGenerator.GetSample(sample, sampleRank, parse))
  {
    bool const isOK = ProcessSample(sample, [this](SearchSetPtr & p) { FilterImpl(p); }, sampleRank.first,
                                    sampleRank.second, allTokensSize, parse);

    if (!isOK)
    {
      m_result.m_isTerminated = true;
      return m_result;
    }
  }

  MakeResults(params.m_maxResultsNum);
  return m_result;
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
  // The kept sets of the tokens have the categories of the locales of the last query.
  if (auto locales = MakeCategoryLocales(language, deviceLanguage); locales != m_categoryLocales)
  {
    m_categoryLocales = std::move(locales);
    ClearPredicatesCache();
  }
}

void Search::MakeResults(size_t maxCount)
{
  m_result.m_pivot = m_distanceCalc->m_pivot;

  base::for_each_in_tuple(m_result.m_results, [&](size_t i, auto & res)
  {
    Type const type = static_cast<Type>(i);

    res.resize(m_resultsAgg.Finish(type));
    size_t j = 0;

    m_resultsAgg.ForEach(type, [&](SearchResult::PreResult const & pre)
    {
      auto & data = res[j++];

      data.m_id = pre.m_id;
      data.m_errorsCount = pre.m_errorsCount;
      data.m_matchErrors = pre.m_matchErrors;
      data.m_parse = pre.m_parse;
      data.m_nameParse = pre.m_nameParse;
      data.m_fullParse = pre.m_fullParse;
      data.m_fullMatchErrors = pre.m_fullMatchErrors;
      data.m_relevance = pre.m_relevance;

      data.m_center = m_ctx.GetCenter(type, data.m_id);
      data.SetDistanceTo(m_result.m_pivot);
      data.m_name = m_ctx.GetName(type, data.m_id, m_langs);

      data.Calc(pre, m_result.m_parses[pre.m_nameParse], m_ctx);

      // The address parts are display strings too: localize the street name
      // (the parent chain is localized by the caller via GetParents(langs)).
      if constexpr (std::is_same_v<std::decay_t<decltype(data)>, SearchResult::Poi>)
      {
        if (!m_langs.empty() && data.m_streetID != kInvalidStreetID)
          data.m_streetName = m_ctx.GetName(Type::STREET, data.m_streetID, m_langs);
      }
    });

    if constexpr (std::is_same_v<std::decay_t<decltype(res)>, std::vector<SearchResult::Place>>)
      SearchResult::PutCitiesBeforeStates(res, m_ctx);

    // Sort once again after updated relevance in Calc -> Item::UpdateRelevance.
    std::sort(res.begin(), res.end(), [](auto const & a, auto const & b) { return (a.Compare(b) < 0); });
    // The places which a part of the query names tell where to search (@see SearchContext::m_skipAnyToken): a
    // place named in full goes first, "Paris" before "San José de Pare" of "paris gare de lyon"; then the one of
    // more tokens, "San Martin" and "Santa Fe" before "San" of "san martin av santa fe"; then the one of fewer
    // typos, then the more relevant one, like the bigger city, whatever the left out tokens are.
    if constexpr (std::is_same_v<std::decay_t<decltype(res)>, std::vector<SearchResult::Place>>)
    {
      if (m_ctx.m_skipAnyToken)
      {
        auto const tokens = [this](SearchResult::Place const & place)
        {
          auto const & parse = m_result.m_parses[place.m_parse];
          return std::count_if(parse.begin(), parse.end(), [](PredicateT p) { return p != PredicateT::COUNT; });
        };
        std::stable_sort(res.begin(), res.end(), [&tokens](auto const & a, auto const & b)
        {
          if (a.m_fullName != b.m_fullName)
            return a.m_fullName > b.m_fullName;
          auto const aTokens = tokens(a);
          auto const bTokens = tokens(b);
          if (aTokens != bTokens)
            return aTokens > bTokens;
          if (a.m_matchErrors.GetCount() != b.m_matchErrors.GetCount())
            return a.m_matchErrors.GetCount() < b.m_matchErrors.GetCount();
          return a.m_relevance > b.m_relevance;
        });
        // The place which takes the most tokens of the query goes before them all, whatever its name is: "Santa
        // Cruz de la Sierra" of "santa cruz sierra hotel" is not named in full, and is not left behind the cities
        // named "Santa Cruz". Only the first one of such places: a word of a name with a state takes as many
        // tokens ("la" of the places of "La Paz" of Bolivia).
        auto const most = std::max_element(res.begin(), res.end(),
                                           [&tokens](auto const & a, auto const & b) { return tokens(a) < tokens(b); });
        if (most != res.end())
          std::rotate(res.begin(), most, most + 1);
      }
    }
    if (res.size() > maxCount)
      res.resize(maxCount);
  });
}

}  // namespace search::v2
