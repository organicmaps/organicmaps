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

  return copy;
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
  return m_IDs.size() > kSuitableCount;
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

  std::vector<StringT> synonyms;
  if (isToken)
  {
    // - Use street-type synonyms only for full token match
    // - Do not process errors in input "short" street tokens
    synonyms = ctx.m_settings.GetStreetSynonyms(GetToken());
  }
  auto const querySynonyms = ctx.m_settings.GetQuerySynonyms(GetToken());
  synonyms.insert(synonyms.end(), querySynonyms.begin(), querySynonyms.end());
  synonyms.push_back(GetToken());
  std::sort(synonyms.begin(), synonyms.end());
  synonyms.erase(std::unique(synonyms.begin(), synonyms.end()), synonyms.end());

  // A compound with a street type ("xyzstrasse", "xyzstr") is its base word with the type, like the keys
  // of the index: a typo of the whole must not reach the type of every street ("abcdstraße"). A compound
  // which no key has may be a typo of the base word: "Banhofstraße".
  if (!LoadCompound(ctx, *this, m_IDs) || m_IDs.empty())
    for (auto const & token : synonyms)
      ctx.m_streetPoiSearch.FillFidsContainer(token, isToken, m_IDs);

  // A number names the streets of its ordinal too, "23 road" is "23rd Road", and an ordinal names the streets
  // of its number, "67th avenue" is "67 Avenue", a token in process too: the other form is a whole word of the
  // name, without typos, "23rd" names "23 Road" and no "230 Road". A number in process needs no ordinal: the
  // prefix search of the token above finds "23rd" for "23" with no errors already.
  auto ordinal = isToken ? ctx.m_settings.GetOrdinal(GetToken()) : std::nullopt;
  if (!ordinal)
    ordinal = ctx.m_settings.GetOrdinalNumber(GetToken());
  if (ordinal)
  {
    auto const & index = ctx.m_nameIndexes[Type::STREET];
    index.ForEachData(index.TokenSearch(strings::ToUtf8(*ordinal)).m_range,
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

  m_loaded = true;
}
}  // namespace search::v2
