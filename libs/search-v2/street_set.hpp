#pragma once

#include "search-v2/search_context_full.hpp"
#include "search-v2/search_set.hpp"

#include "base/cache.hpp"

#include <algorithm>
#include <deque>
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
  // Up to this number, the streets are looked up one by one and kept by the street: the sets of a query ask for
  // them again, alone or among other streets. More streets take one lookup, which costs less than theirs
  // together; it is kept, since the sets of a query ask for it again.
  static constexpr size_t kSeparateLookups = 16;

  SearchContextFull const & m_ctx;
  /// @name Caches of the lookups of the POIs around a street and around many streets, sorted.
  /// @{
  base::Cache<StreetID, Data> m_streetCache;
  std::deque<std::pair<Streets, Data>> m_lookupCache;
  /// @}
  // No cache: the scratch union of the lookups of a few streets, @see GetPois.
  Data m_union;

  Data const & GetOne(StreetID id);
  Data const & GetMany(Streets const & streets);

public:
  explicit StreetsContext(SearchContextFull const & ctx) : m_ctx(ctx), m_streetCache(10) {}

  SearchContextFull const & GetSearchContext() const { return m_ctx; }

  /// @return The POIs around the streets, sorted, each of them once. Valid till the next call.
  Data const & GetPois(Streets const & streets);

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

  StreetSet(size_t tokenIdx, StreetsContext & ctx);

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

  /// Adds the streets of the name which are of the types that the token in process starts to the result: "Қапал көшесі"
  /// of "қапал көш". A type goes with the other words of a name only: alone, or next to the same type, a token which
  /// starts a name is no type, "да" and "проспект да" are "проспект Данилова" and not every avenue ("даңғылы"). The
  /// name may be a word of another type: "Набережная көшесі".
  void IntersectTypeStreets(StreetSet const & name, Data & result) const;

  /// Adds the streets of the route of the query to the set of the joined a and b when they have all the tokens of the
  /// route, @see Tokenizer::GetRoute: "state rd 1" names the roads of the ref "SR 1" like the ones of the name "State
  /// Road 1", while "state" or "state 1" names none of them. The other tokens of the set still tell the streets: "state
  /// rd 1 dupont".
  void JoinRoute(StreetSet const & a, StreetSet const & b);

  StreetSet * MakeCopy(Data & fid) const override;
  uint64_t EstimateComplexity() override;
  bool NeedToFilter() const override;
  bool NeedToProcess() const override;
  void Load() override;
  Type GetResultType() const override { return Type::STREET; }

  /// @return The POIs around the streets of the set, sorted: the lookup of the index takes the POIs of the cells
  /// around the streets, so a join checks the address or the distance of a POI itself. With them, the POIs which
  /// state a street of the set and which the lookup misses, @see SearchContextFull::ForEachFarPoi. Valid till the
  /// next lookup of the streets.
  StreetsContext::Data const & GetNeighbourPois() const;

  // Calls fn(poi, street) for the POIs around the streets which have one of them in the address:
  // a nearby POI may belong to another street. Calls unlinkedFn(poi) for the ones with no street in the address.
  template <class FnT, class UnlinkedFnT>
  void ForEachAddressPoi(FnT && fn, UnlinkedFnT && unlinkedFn) const
  {
    auto const & ctx = m_streetsCtx.GetSearchContext();
    for (auto const poi : GetNeighbourPois())
    {
      auto const street = ctx.GetPoiStreet(poi);
      if (street == kInvalidStreetID)
      {
        unlinkedFn(poi);
        continue;
      }
      if (auto const * linked = idset::Find(m_IDs, street))
        fn(poi, *linked);
    }
  }

protected:
  StreetsContext & GetContext() const { return m_streetsCtx; }

  StreetsContext & m_streetsCtx;
  bool m_skippable = false;
  bool m_weak = false;
  bool m_merged = false;
  /// The streets of the types which a token in process starts and which the prefix search does not find, @see
  /// IntersectTypeStreets.
  Data m_typeStreets;
  /// The tokens of the route of the query which the set has while it has not all of them, and the streets of the route
  /// which its other tokens keep, @see JoinRoute.
  Tokenizer::TokensMask m_routeTokens = 0;
  Data m_routeStreets;
  /// The set has the streets of the route: a route goes across the map, and the viewport does not cut it up to
  /// kMaxCount streets. "US Highway 1" is hundreds of streets of central New Jersey.
  bool m_isRoute = false;
};

}  // namespace search::v2
