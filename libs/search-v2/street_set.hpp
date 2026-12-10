#pragma once

#include "search-v2/search_context_full.hpp"
#include "search-v2/search_set.hpp"
#include "search-v2/street_utils.hpp"

#include "base/assert.hpp"
#include "base/cache.hpp"

#include <algorithm>
#include <array>
#include <deque>
#include <optional>
#include <utility>
#include <vector>

namespace search::v2
{

class StreetsContext
{
public:
  using Data = idset::Vector<PoiID>;
  using Streets = std::vector<StreetID>;

private:
  // Up to this number, the streets are looked up one by one and kept by the street: the next
  // query asks for them again, alone or among other streets. More streets take one lookup, which
  // costs less than theirs together; it is kept, since the sets of a query ask for it again.
  static constexpr size_t kSeparateLookups = 16;
  static constexpr size_t kLookupsCacheSize = 8;

  SearchContextFull const & m_ctx;
  base::Cache<StreetID, Data> m_streetCache;
  std::deque<std::pair<Streets, Data>> m_lookupCache;

  Data const & GetOne(StreetID id)
  {
    bool found = false;
    Data & data = m_streetCache.Find(id, found);
    if (!found)
    {
      data.clear();
      m_ctx.m_streetPoiSearch.ForEachPoi(std::array{id}, m_ctx.m_streetLookupRadiusM, data);
    }
    return data;
  }

  Data const & GetMany(Streets const & streets)
  {
    for (auto const & [key, data] : m_lookupCache)
      if (key == streets)
        return data;

    if (m_lookupCache.size() == kLookupsCacheSize)
      m_lookupCache.pop_front();
    auto & [key, data] = m_lookupCache.emplace_back(streets, Data());
    m_ctx.m_streetPoiSearch.ForEachPoi(key, m_ctx.m_streetLookupRadiusM, data);
    return data;
  }

public:
  explicit StreetsContext(SearchContextFull const & ctx) : m_ctx(ctx), m_streetCache(10) {}

  SearchContextFull const & GetSearchContext() const { return m_ctx; }

  // Calls fn for the POIs around the streets. A POI around several streets may come again.
  template <class FnT>
  void ForEachPoi(Streets const & streets, FnT && fn)
  {
    if (streets.size() > kSeparateLookups)
    {
      for (auto const poi : GetMany(streets))
        fn(poi);
      return;
    }
    for (auto const street : streets)
      for (auto const poi : GetOne(street))
        fn(poi);
  }

  uint32_t GetStreetsCount() const { return m_ctx.m_waysWithNameCount; }
};

class StreetSet : public FinalSet
{
public:
  // Long roads are many segments ("Приморское шоссе" = 363): the viewport filter
  // must not trim a real street's set before a house intersect, so the gate sits
  // above them; true monsters (numbered highways, thousands of segments) still
  // get filtered.
  static constexpr size_t kSuitableCount = 500;
  // A set of several tokens of up to so many candidates is cut to kSuitableCount by the viewport: the streets
  // of every block of Kuwait are numbered, "Street 2" is 1,162 of its 30,519 streets. One token is a name with
  // up to kSuitableCount candidates: "2" alone is a house number there. A bigger set drops the sample unless it
  // is a small part of the streets of the map, @see NeedToProcess.
  static constexpr size_t kMaxCount = 3000;

  StreetSet(size_t tokenIdx, StreetsContext & ctx) : FinalSet(tokenIdx, ctx.GetSearchContext()), m_streetsCtx(ctx)
  {
    m_predicateId = PredicateT::STREET;
    m_skippable = IsSkippableToken();
    auto const & token = GetToken();
    m_weak = token.size() == 1 && !strings::IsASCIIDigit(token[0]);
  }

  /// @return true for one word of a direction or a street type, which the other street tokens of a sample may
  /// go without: "rue bar" is "avenue la bar". Such a word alone is not the street of a POI, a house or a place,
  /// @see Intersect. Words merged into a street are its name: "Way Street".
  bool CanSkip() const { return m_skippable; }

  /// @return true for one letter of an abbreviation ("б"), too short to name a street by itself.
  bool IsWeak() const { return m_weak; }

  /// The streets of several words: a name, @see CanSkip.
  void SetMerged()
  {
    m_skippable = false;
    m_weak = false;
    m_merged = true;
  }

private:
  bool IsSkippableToken() const
  {
    // A complete street type at the end of a query too: "ленинская улица".
    if (m_ctx.m_settings.IsStreetType(GetToken()))
      return true;

    if (IsToken())
    {
      /// @todo Choose the simples way right now - skip the direction.
      /// Can make any smarter solution in future ..

      auto const & tok = GetTokenUtf8();
      return (tok.size() == 1 && (tok[0] == 'n' || tok[0] == 's' || tok[0] == 'w' || tok[0] == 'e')) ||
             (tok == "north" || tok == "south" || tok == "west" || tok == "east");
    }
    else
      return false;
  }

public:
  StreetSet * MakeCopy(Data & fid) const override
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

  bool NeedToFilter() const override
  {
    ASSERT(m_loaded, ());
    return m_IDs.size() > kSuitableCount;
  }

  bool NeedToProcess() const override
  {
    return ShouldProcessCandidates(m_IDs.size(), m_merged ? kMaxCount : kSuitableCount, m_streetsCtx.GetStreetsCount());
  }

  void Load() override
  {
    if (!m_loaded)
    {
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
      if (!LoadCompound(ctx) || m_IDs.empty())
        for (auto const & token : synonyms)
          ctx.m_streetPoiSearch.FillFidsContainer(token, isToken, m_IDs);

      // A number names the streets of its ordinal too, "23 road" is "23rd Road", and an ordinal names the streets
      // of its number, "67th avenue" is "67 Avenue", a token in process too: the other form is a whole word of the
      // name, without typos, "23rd" names "23 Road" and no "230 Road".
      auto ordinal = ctx.m_settings.GetOrdinal(GetToken());
      if (!ordinal)
        ordinal = ctx.m_settings.GetOrdinalNumber(GetToken());
      if (ordinal)
      {
        auto const & index = ctx.m_streetNameIndex;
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
        auto const & index = ctx.m_streetNameIndex;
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
  }

  bool LoadCompound(SearchContextFull const & ctx)
  {
    auto const parts = street::GetEqualQueryCandidates(ctx.m_settings, GetTokenUtf8());
    if (parts.empty() || parts.front().empty())
      return false;

    auto const & index = ctx.m_streetNameIndex;
    auto const search = [&](strings::UniString const & token, bool isToken, Data & ids)
    {
      auto const handle =
          isToken ? index.TokenSearch(strings::ToUtf8(token)) : index.PrefixSearch(strings::ToUtf8(token));
      index.ForEachData(handle.m_range, [&ids](auto const & range) { ids.AddRangeWithErrors(range, 0); });
      ids.Normalize();
    };

    // The whole compound as a key, like "abcdstrasse" and "abcdstr" of "abcdstraße". The base word alone
    // is a key of the other types too: "bahnhof" of "Bahnhofplatz".
    search(GetToken(), IsToken(), m_IDs);
    for (size_t i = 1; i < parts.size(); ++i)
      search(strings::MakeUniString(parts[i]), IsToken(), m_IDs);

    Data base;
    auto const baseToken = strings::MakeUniString(parts.front());
    search(baseToken, true /* isToken */, base);
    strings::UniString const suffix(GetToken().begin() + baseToken.size(), GetToken().end());
    std::vector<strings::UniString> types = ctx.m_settings.GetStreetSynonyms(suffix);
    types.push_back(ctx.m_settings.GetStreetNameAsKey(suffix));
    types.push_back(suffix);
    Data typed;
    for (auto const & type : types)
      search(type, IsToken(), typed);

    Data both;
    idset::ForEachIntersection(base, typed, both);
    both.CheckNormalized();
    m_IDs.AddRange(both);
    return true;
  }

  Type GetResultType() const override { return Type::STREET; }

  // Calls fn(poi, errors) for the POIs around the streets, with the errors of a street around.
  // A POI around streets of different errors comes with each of them.
  template <class FnT>
  void ForEachNeighbourPoi(FnT && fn) const
  {
    std::array<StreetsContext::Streets, idset::kErrorsMask + 1> byErrors;
    for (auto const id : m_IDs)
      byErrors[id.GetErrors()].push_back(id.Get());
    for (uint8_t errors = 0; errors < byErrors.size(); ++errors)
      if (!byErrors[errors].empty())
        m_streetsCtx.ForEachPoi(byErrors[errors], [&](PoiID poi) { fn(poi, errors); });
  }

  // Calls fn(poi, street) for the POIs around the streets which have one of them in the address:
  // a nearby POI may belong to another street. Calls unlinkedFn(poi) for the ones with no street in the address.
  template <class FnT, class UnlinkedFnT>
  void ForEachAddressPoi(FnT && fn, UnlinkedFnT && unlinkedFn) const
  {
    StreetsContext::Streets streets;
    streets.reserve(m_IDs.size());
    for (auto const id : m_IDs)
      streets.push_back(id.Get());

    auto const & ctx = m_streetsCtx.GetSearchContext();
    m_streetsCtx.ForEachPoi(streets, [&](PoiID poi)
    {
      auto const street = ctx.GetPoiStreet(poi);
      if (street == kInvalidStreetID)
      {
        unlinkedFn(poi);
        return;
      }
      auto const it = std::lower_bound(m_IDs.begin(), m_IDs.end(), street, idset::LessIdValue());
      if (it != m_IDs.end() && it->Get() == street)
        fn(poi, *it);
    });
  }

protected:
  StreetsContext & GetContext() const { return m_streetsCtx; }

  StreetsContext & m_streetsCtx;
  bool m_skippable = false;
  bool m_weak = false;
  bool m_merged = false;
};

}  // namespace search::v2
