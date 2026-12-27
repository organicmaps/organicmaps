#include "search-v2/street_set.hpp"

#include "search-v2/street_utils.hpp"

#include "base/assert.hpp"

#include <array>
#include <optional>

namespace search::v2
{
namespace
{
size_t constexpr kLookupsCacheSize = 8;

bool IsSkippableToken(SettingsHandle const & settings, StreetSet const & set)
{
  // A complete street type at the end of a query too: "ленинская улица".
  if (settings.IsStreetType(set.GetToken()))
    return true;

  if (set.IsToken())
  {
    /// @todo Choose the simples way right now - skip the direction.
    /// Can make any smarter solution in future ..

    auto const & tok = set.GetTokenUtf8();
    return (tok.size() == 1 && (tok[0] == 'n' || tok[0] == 's' || tok[0] == 'w' || tok[0] == 'e')) ||
           (tok == "north" || tok == "south" || tok == "west" || tok == "east");
  }
  else
    return false;
}

bool LoadCompound(SearchContextFull const & ctx, StreetSet const & set, StreetSet::Data & result)
{
  auto const parts = street::GetEqualQueryCandidates(ctx.m_settings, set.GetTokenUtf8());
  if (parts.empty() || parts.front().empty())
    return false;

  auto const & index = ctx.m_nameIndexes[Type::STREET];
  auto const search = [&](strings::UniString const & token, bool isToken, StreetSet::Data & ids)
  {
    auto const handle =
        isToken ? index.TokenSearch(strings::ToUtf8(token)) : index.PrefixSearch(strings::ToUtf8(token));
    index.ForEachData(handle.m_range, [&ids](auto const & range) { ids.AddRangeWithErrors(range, 0); });
    ids.Normalize();
  };

  // The whole compound as a key, like "abcdstrasse" and "abcdstr" of "abcdstraße". The base word alone
  // is a key of the other types too: "bahnhof" of "Bahnhofplatz".
  auto const & token = set.GetToken();
  search(token, set.IsToken(), result);
  for (size_t i = 1; i < parts.size(); ++i)
    search(strings::MakeUniString(parts[i]), set.IsToken(), result);

  StreetSet::Data base;
  auto const baseToken = strings::MakeUniString(parts.front());
  search(baseToken, true /* isToken */, base);
  strings::UniString const suffix(token.begin() + baseToken.size(), token.end());
  std::vector<strings::UniString> types = ctx.m_settings.GetStreetSynonyms(suffix);
  types.push_back(ctx.m_settings.GetStreetNameAsKey(suffix));
  types.push_back(suffix);
  StreetSet::Data typed;
  for (auto const & type : types)
    search(type, set.IsToken(), typed);

  StreetSet::Data both;
  idset::ForEachIntersection(base, typed, both);
  both.CheckNormalized();
  result.AddRange(both);
  return true;
}
}  // namespace

StreetsContext::Data const & StreetsContext::GetOne(StreetID id)
{
  bool found = false;
  Data & data = m_streetCache.Find(id, found);
  if (!found)
  {
    data.clear();
    m_ctx.m_streetPoiSearch.ForEachPoi(std::array{id}, m_ctx.m_streetLookupRadiusM, data);
    m_ctx.ForEachFarPoi(Type::STREET, id, data);
    data.Normalize();
  }
  return data;
}

StreetsContext::Data const & StreetsContext::GetMany(Streets const & streets)
{
  for (auto const & [key, data] : m_lookupCache)
    if (key == streets)
      return data;

  if (m_lookupCache.size() == kLookupsCacheSize)
    m_lookupCache.pop_front();
  auto & [key, data] = m_lookupCache.emplace_back(streets, Data());
  m_ctx.m_streetPoiSearch.ForEachPoi(key, m_ctx.m_streetLookupRadiusM, data);
  for (auto const street : key)
    m_ctx.ForEachFarPoi(Type::STREET, street, data);
  data.Normalize();
  return data;
}

StreetsContext::Data const & StreetsContext::GetPois(Streets const & streets)
{
  if (streets.size() > kSeparateLookups)
    return GetMany(streets);

  // A POI around several streets comes once.
  m_union.clear();
  for (auto const street : streets)
    m_union.AddRange(GetOne(street));
  m_union.Normalize();
  return m_union;
}

StreetSet::StreetSet(size_t tokenIdx, StreetsContext & ctx)
  : FinalSet(tokenIdx, ctx.GetSearchContext())
  , m_streetsCtx(ctx)
{
  m_predicateId = PredicateT::STREET;
  m_skippable = IsSkippableToken(m_ctx.m_settings, *this);
  auto const & token = GetToken();
  m_weak = token.size() == 1 && !strings::IsASCIIDigit(token[0]);
}

StreetSet * StreetSet::MakeCopy(Data & fid) const
{
  StreetSet * copy = new StreetSet(m_tokenIdx, m_streetsCtx);

  fid.CheckNormalized();
  copy->m_IDs.swap(fid);
  copy->m_loaded = true;
  copy->m_skippable = m_skippable;
  copy->m_weak = m_weak;
  copy->m_merged = m_merged;
  copy->m_isRoute = m_isRoute;

  return copy;
}

void StreetSet::JoinRoute(StreetSet const & a, StreetSet const & b)
{
  m_isRoute = a.m_isRoute || b.m_isRoute;
  m_routeTokens = a.m_routeTokens | b.m_routeTokens;
  if (m_routeTokens == 0)
    return;

  // A direction or a street type out of the route is a part of its name or none: "state route 211 east".
  auto const isFree = [](StreetSet const & set) { return set.m_routeTokens == 0 && set.CanSkip(); };
  auto const get = [](StreetSet const & set) -> Data const &
  { return set.m_routeTokens == 0 ? set.m_IDs : set.m_routeStreets; };
  m_routeStreets.clear();
  if (isFree(a))
    m_routeStreets = b.m_routeStreets;
  else if (isFree(b))
    m_routeStreets = a.m_routeStreets;
  else
    idset::ForEachIntersection(get(a), get(b), m_routeStreets);
  m_routeStreets.CheckNormalized();

  if (m_routeTokens != m_ctx.m_tokenizer.GetRoute()->m_tokens)
    return;
  m_isRoute = !m_routeStreets.empty();
  m_IDs.AddRange(m_routeStreets);
  m_IDs.Normalize();
  m_routeTokens = 0;
  m_routeStreets.clear();
}

uint64_t StreetSet::EstimateComplexity()
{
  // A token of a route which no street has in its name names the roads of the route with the other ones.
  Load();
  return m_IDs.size() + m_routeStreets.size();
}

StreetsContext::Data const & StreetSet::GetNeighbourPois() const
{
  StreetsContext::Streets streets;
  streets.reserve(m_IDs.size());
  for (auto const id : m_IDs)
    streets.push_back(id.Get());
  return m_streetsCtx.GetPois(streets);
}

bool StreetSet::NeedToFilter() const
{
  ASSERT(m_loaded, ());
  return m_IDs.size() > (m_isRoute ? kMaxCount : kSuitableCount);
}

bool StreetSet::NeedToProcess() const
{
  return ShouldProcessCandidates(m_IDs.size(), m_merged ? kMaxCount : kSuitableCount, m_streetsCtx.GetStreetsCount());
}

void StreetSet::Load()
{
  if (m_loaded)
    return;

  bool const isToken = IsToken();
  auto const & ctx = m_streetsCtx.GetSearchContext();

  // The index keeps a street type by its key, "улица" of "көшесі", which no prefix of the type finds: a word in process
  // takes the keys of the types which it starts, "276 Қапал көш".
  auto synonyms = ctx.m_settings.GetStreetSynonyms(GetToken(), !isToken);
  synonyms.push_back(GetToken());
  std::sort(synonyms.begin(), synonyms.end());
  synonyms.erase(std::unique(synonyms.begin(), synonyms.end()), synonyms.end());

  // A compound with a street type ("xyzstrasse", "xyzstr") is its base word with the type, like the keys
  // of the index: a typo of the whole must not reach the type of every street ("abcdstraße"). A compound
  // which no key has may be a typo of the base word: "Banhofstraße".
  if (!LoadCompound(ctx, *this, m_IDs) || m_IDs.empty())
    for (auto const & token : synonyms)
      ctx.m_streetPoiSearch.FillFidsContainer(token, isToken || token != GetToken(), m_IDs);

  // A number names the streets of its ordinal too, "23 road" is "23rd Road", and an ordinal names the streets
  // of its number, "67th avenue" is "67 Avenue", a token in process too: the other form is a whole word of the
  // name, without typos, "23rd" names "23 Road" and no "230 Road". A number in process needs no ordinal: the
  // prefix search of the token above finds "23rd" for "23" with no errors already.
  auto ordinal = isToken ? ctx.m_settings.GetOrdinal(GetToken()) : std::nullopt;
  if (!ordinal)
    ordinal = ctx.m_settings.GetOrdinalNumber(GetToken());
  // An ordinal word names the streets of its ordinal and back: "first street" is "1st Street", "1st street" and
  // "1 street" are "First Street".
  std::optional<strings::UniString> ordinalWord;
  if (auto const number = isToken ? ctx.m_settings.GetNumber(GetToken()) : std::nullopt)
  {
    ordinalWord = ctx.m_settings.GetOrdinalWord(*number);
    if (ordinalWord == GetToken())
      ordinalWord = ctx.m_settings.GetOrdinal(*number);
  }
  // The words which an abbreviation stands for are such forms too: "ntra" of "Calle Nuestra Señora".
  auto forms = ctx.m_settings.GetQuerySynonyms(GetToken());
  for (auto const * form : {&ordinal, &ordinalWord})
    if (*form)
      forms.push_back(**form);
  for (auto const & form : forms)
  {
    auto const & index = ctx.m_nameIndexes[Type::STREET];
    index.ForEachData(index.TokenSearch(strings::ToUtf8(form)).m_range,
                      [this](auto const & range) { m_IDs.AddRangeWithErrors(range, 0); });
  }

  // Street keys store a direction as separate words ("nw", "northwest" -> "north west"),
  // so a direction token also matches the streets that have all of them.
  Data direction;
  auto const words = ctx.m_settings.GetDirectionWords(GetToken());
  for (size_t i = 0; i < words.size(); ++i)
  {
    Data ids;
    auto const & index = ctx.m_nameIndexes[Type::STREET];
    index.ForEachData(index.TokenSearch(strings::ToUtf8(words[i])).m_range,
                      [&ids](auto const & range) { ids.AddRangeWithErrors(range, 0); });
    ids.Normalize();
    if (i > 0)
    {
      Data common;
      idset::ForEachIntersection(direction, ids, common);
      common.CheckNormalized();
      ids.swap(common);
    }
    direction.swap(ids);
  }
  m_IDs.AddRange(direction);

  m_IDs.Normalize();
  FilterFeatureIds([&](CommonID id) { return ctx.IsFeatureAvailable(Type::STREET, id); });

  auto const token = Tokenizer::TokensMask{1} << m_tokenIdx;
  if (auto const & route = ctx.m_tokenizer.GetRoute(); route && (route->m_tokens & token) != 0)
  {
    m_routeTokens = token;
    m_routeStreets = ctx.GetRouteStreets();
  }

  m_loaded = true;
}
}  // namespace search::v2
