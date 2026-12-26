#pragma once

#include "search-v2/house_number_parts.hpp"
#include "search-v2/search_context.hpp"
#include "search-v2/search_set.hpp"

#include <unordered_map>

namespace search::v2
{

class HouseSet final : public SearchSet
{
public:
  HouseSet(size_t tokenIdx, SearchContext const & ctx)
    : SearchSet(tokenIdx, ctx)
    , m_query(ctx.m_settings, {GetToken()}, !IsToken())
  {
    m_loaded = true;
    m_predicateId = PredicateT::HOUSE;
  }

  /// Multi-token house number ("84 07", "63 17 литт", "16 к2"): adjacent HOUSE
  /// tokens are merged by SamplesGenerator into one set over the concatenated
  /// tokens - separators are irrelevant in the parts normal form, so
  /// "84-07" == "84 07".
  HouseSet(size_t tokenIdx, SearchContext const & ctx, std::vector<strings::UniString> const & tokens, bool isPrefix)
    : SearchSet(tokenIdx, ctx)
    , m_query(ctx.m_settings, tokens, isPrefix)
  {
    m_loaded = true;
    m_predicateId = PredicateT::HOUSE;
  }

  uint64_t EstimateComplexity() override
  {
    // QueryParse validates numeric starts and supported building-part prefixes,
    // while rejecting digit-prefixed words such as "5th"/"125th".
    return m_query.IsValid() ? 1 : 0;
  }

  void Load() override {}

  /// @return The errors of the match, from 0 of a literal one to hn::kPartMatch, or hn::kNoMatch, @see
  /// hn::QueryParse::Match.
  uint8_t MatchErrors(std::string const & hn) const { return m_query.Match(m_ctx.m_settings, hn); }
  uint8_t MatchErrors(PoiID id) const { return m_ctx.MatchHouseNumber(id, m_query); }
  /// The match of the buildings around a POI, @see Intersect(PoiNameSet, HouseSet). It is kept for the query:
  /// the samples join the same POIs, in different sets, with the house number again and again.
  template <class FnT>
  uint8_t MatchAround(PoiID id, FnT && match) const
  {
    auto const [it, added] = m_aroundErrors.try_emplace(id);
    if (added)
      it->second = match();
    return it->second;
  }

  bool IsMatch(std::string const & hn) const { return MatchErrors(hn) != hn::kNoMatch; }

private:
  hn::QueryParse m_query;
  mutable std::unordered_map<PoiID, uint8_t> m_aroundErrors;
};

}  // namespace search::v2
