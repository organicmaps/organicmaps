#pragma once

#include "search-v2/house_number_parts.hpp"
#include "search-v2/search_context.hpp"
#include "search-v2/search_set.hpp"

#include <optional>
#include <unordered_map>

namespace search::v2
{

class HouseSet final : public SearchSet
{
public:
  HouseSet(size_t tokenIdx, SearchContext const & ctx)
    : HouseSet(tokenIdx, ctx, {ctx.m_tokenizer.GetToken(tokenIdx)}, ctx.m_tokenizer.IsPrefix(tokenIdx))
  {}

  /// Multi-token house number ("84 07", "63 17 литт", "16 к2"): adjacent HOUSE
  /// tokens are merged by SamplesGenerator into one set over the concatenated
  /// tokens - separators are irrelevant in the parts normal form, so
  /// "84-07" == "84 07".
  HouseSet(size_t tokenIdx, SearchContext const & ctx, std::vector<strings::UniString> const & tokens, bool isPrefix)
    : SearchSet(tokenIdx, ctx)
    , m_query(ctx.m_settings, tokens, isPrefix)
  {
    if (isPrefix)
      m_number.emplace(ctx.m_settings, tokens, false /* isPrefix */);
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
  /// @param[in] errors  The match of the POI, @see MatchErrors.
  /// @return true when the POI has the number as it is typed now: "12", not "120" of "12" in process, nor the house
  /// without the building of the query.
  bool HasNumber(PoiID id, uint8_t errors) const
  {
    if (m_number && errors != hn::kNoMatch)
      errors = m_ctx.MatchHouseNumber(id, *m_number);
    return errors != hn::kNoMatch && !IsWithoutBuilding(errors);
  }
  /// @return true for the match of the house without the building of the query, "16" of "16 к2".
  bool IsWithoutBuilding(uint8_t errors) const { return errors == hn::kPartMatch && GetNumber().m_hasBuilding; }
  /// The gap between the number as it is typed now and a house without it, @see hn::QueryParse::GetGap.
  std::optional<hn::Gap> GetGap(PoiID id) const { return m_ctx.GetHouseNumberGap(id, GetNumber()); }
  /// @see hn::QueryParse::GetMaxGap.
  uint8_t GetMaxGap() const { return GetNumber().GetMaxGap(); }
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
  hn::QueryParse const & GetNumber() const { return m_number ? *m_number : m_query; }

  hn::QueryParse m_query;
  /// The query with its last token taken for a whole one, when the token is in process: else m_query is that.
  std::optional<hn::QueryParse> m_number;
  mutable std::unordered_map<PoiID, uint8_t> m_aroundErrors;
};

}  // namespace search::v2
