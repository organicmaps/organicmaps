#include "search-v2/postcode_set.hpp"

#include "search-v2/place_set.hpp"
#include "search-v2/poi_name_set.hpp"
#include "search-v2/search_context_full.hpp"
#include "search-v2/street_set.hpp"

namespace search::v2
{
PostcodeSet::PostcodeSet(size_t tokenIdx, StreetsContext & streets, PlacesContext const & places)
  : SearchSet(tokenIdx, streets.GetSearchContext())
  , m_streets(streets)
  , m_places(places)
{
  m_predicateId = PredicateT::POSTCODE;
}

void PostcodeSet::Load()
{
  if (m_loaded)
    return;

  auto const & tokenizer = m_ctx.m_tokenizer;
  m_postcodes.m_key = GetTokenUtf8();
  Load(m_postcodes);
  for (size_t i = 0; i < m_continued.size() && i < m_tokenIdx; ++i)
  {
    auto const & next = i == 0 ? m_postcodes : m_continued[i - 1];
    m_continued[i].m_key = tokenizer.GetTokenUtf8(m_tokenIdx - 1 - i) + next.m_key;
    Load(m_continued[i]);
  }
  m_loaded = true;
}

void PostcodeSet::Load(Postcodes & postcodes) const
{
  // Postcodes are never fuzzy. A trailing prefix is completed only when it is long enough and
  // not overly broad; a shorter one is matched as a complete fragment ("KT1 2AB", "123 45").
  bool const exact = IsToken() || GetToken().size() < kMinPrefixLength;
  LoadHolders(m_streets.GetSearchContext(), postcodes.m_key, exact, postcodes.m_ids);
}

void PostcodeSet::LoadHolders(SearchContextFull const & ctx, std::string const & key, bool exact, TypedData & holders)
{
  // Too many completions are dropped, while the postcode of the token itself stays whatever its size: one US ZIP has
  // up to 114 thousand holders (85032 in Phoenix), and "7501" gives the 122 thousand ones of 20 postcodes of Paris.
  size_t constexpr kMaxPrefixCandidates = 10000;
  TypedData own, completions;
  // The holders of the completions: no more of them are read when they are too many.
  size_t count = 0;
  for (auto const type : {Type::POI, Type::STREET, Type::PLACE})
  {
    auto const & searcher = ctx.GetPostcodeIndex(type);
    auto [first, last] = searcher.PrefixSearch(key).m_range;
    // The first token of the range of a prefix is the prefix itself, when it is a token.
    if (first < last && searcher.TokenSearch(key).m_range.first == first)
    {
      searcher.ForEachData({first, first + 1}, [&](auto const & range) { own[type].AddRangeWithErrors(range, 0); });
      ++first;
    }
    own[type].Normalize();
    if (exact)
      continue;
    for (; first < last && count <= kMaxPrefixCandidates; ++first)
    {
      // The holders over the limit are dropped with all the completions: they are not kept and not sorted.
      searcher.ForEachData({first, first + 1}, [&](auto const & range)
      {
        count += range.size();
        if (count <= kMaxPrefixCandidates)
          completions[type].AddRangeWithErrors(range, 0);
      });
    }
    if (count <= kMaxPrefixCandidates)
      completions[type].Normalize();
  }
  bool const withCompletions = count <= kMaxPrefixCandidates;
  for (auto const type : {Type::POI, Type::STREET, Type::PLACE})
  {
    auto & ids = own[type];
    if (withCompletions)
    {
      ids.AddRange(completions[type]);
      ids.Normalize();
    }
    for (auto const id : ids)
      if (ctx.IsFeatureAvailable(type, id.Get()))
        holders[type](id);
  }
  for (auto & ids : holders)
    ids.CheckNormalized();
}

uint64_t PostcodeSet::EstimateComplexity()
{
  Load();
  uint64_t count = 0;
  auto const add = [&count](Postcodes const & postcodes)
  {
    for (auto const & ids : postcodes.m_ids)
      count += ids.size();
  };
  add(m_postcodes);
  for (auto const & postcodes : m_continued)
    add(postcodes);
  return count;
}

// A token which only goes on with a postcode makes no postcode of its own.
bool PostcodeSet::NeedToProcess() const
{
  for (auto const & ids : m_postcodes.m_ids)
    if (!ids.empty())
      return true;
  return false;
}

SearchSet::Key PostcodeSet::GetCacheKey() const
{
  auto key = SearchSet::GetCacheKey();
  for (size_t i = 0; i < m_continued.size() && i < m_tokenIdx; ++i)
  {
    auto const & token = m_ctx.m_tokenizer.GetToken(m_tokenIdx - 1 - i);
    key.m_token.push_back(' ');
    key.m_token.append(token.begin(), token.end());
  }
  return key;
}

std::shared_ptr<PostcodeSet> PostcodeSet::Continue(PostcodeSet const & first) const
{
  auto copy = std::make_shared<PostcodeSet>(m_tokenIdx, m_streets, m_places);
  copy->m_postcodes.m_key = first.m_postcodes.m_key + GetTokenUtf8();
  // The same key tells the same tokens: the set has the postcodes of the tokens before its one.
  for (auto const & postcodes : m_continued)
    if (postcodes.m_key == copy->m_postcodes.m_key)
      copy->m_postcodes.m_ids = postcodes.m_ids;
  copy->m_loaded = true;
  return copy;
}

std::shared_ptr<FinalSet> PostcodeSet::GetResultSet(Type type) const
{
  Data ids = Get(type);
  if (ids.empty())
    return nullptr;

  // Consume the postcode into an ordinary set once, before address matching.
  switch (type)
  {
  case Type::POI: return std::shared_ptr<FinalSet>(PoiNameSet(m_tokenIdx, m_ctx).MakeCopy(ids));
  case Type::STREET: return std::shared_ptr<FinalSet>(StreetSet(m_tokenIdx, m_streets).MakeCopy(ids));
  case Type::PLACE: return std::shared_ptr<FinalSet>(PlaceSet(m_tokenIdx, m_ctx, m_places).MakeCopy(ids));
  }
  UNREACHABLE();
}

}  // namespace search::v2
