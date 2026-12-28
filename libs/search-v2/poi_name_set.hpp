#pragma once

#include "search-v2/search_context_full.hpp"
#include "search-v2/search_set.hpp"

#include "base/stl_helpers.hpp"

namespace search::v2
{

class PoiNameSet : public FinalSet
{
public:
  PoiNameSet(size_t tokenIdx, SearchContext const & ctx) : FinalSet(tokenIdx, ctx) { m_predicateId = PredicateT::POI; }

  /// @return A loaded set of the POIs of a token.
  static SearchSetPtr Make(size_t tokenIdx, SearchContext const & ctx, Data & poiIDs)
  {
    auto set = std::make_shared<PoiNameSet>(tokenIdx, ctx);
    poiIDs.CheckNormalized();
    set->m_IDs.swap(poiIDs);
    set->m_loaded = true;
    return set;
  }

  PoiNameSet * MakeCopy(Data & poiIDs) const override
  {
    PoiNameSet * copy = new PoiNameSet(m_tokenIdx, m_ctx);

    poiIDs.CheckNormalized();
    copy->m_IDs.swap(poiIDs);
    copy->m_loaded = true;
    copy->m_numeric = m_numeric;
    copy->m_located = m_located;

    return copy;
  }

  /// @return true if a street or a place qualified the POIs.
  bool IsLocated() const { return m_located; }
  void SetLocated(bool located) { m_located = located; }

  /// @return true if only numbers name the POIs: next to a street or a place a number is a house number,
  /// "feynman street 1" is not the POI "lantern 1" there.
  bool IsNumeric() const { return m_numeric; }
  void SetNumeric(bool numeric) { m_numeric = numeric; }

  /// The ids of an index of the context which have the token in a name, with the errors of the match.
  static void LoadNames(index::NamesSearchIndex const & index, SearchContext const & ctx, StringT const & token,
                        bool isToken, Data & ids)
  {
    index.CorrectionsSearch(token, isToken, false, ctx.GetDFACache(),
                            [&ids](auto const & range, uint8_t errors) { ids.AddRangeWithErrors(range, errors); });
    // Expand exact abbreviations for complete tokens and the trailing prefix. An abbreviation stands for whole words,
    // like in Tokenizer::MatchToken: "saint" in process is "St", not a start of "Station".
    for (auto const & synonym : ctx.m_settings.GetQuerySynonyms(token))
      index.ForEachData(index.TokenSearch(strings::ToUtf8(synonym)).m_range,
                        [&ids](auto const & range) { ids.AddRangeWithErrors(range, 0); });
    ids.Normalize();
  }

  void Load() override
  {
    if (m_loaded)
      return;

    LoadNames(GetIndex(), m_ctx, GetToken(), IsToken(), m_IDs);
    FilterFeatureIds([&](CommonID id) { return GetContext().IsFeatureAvailable(GetResultType(), id); });
    m_numeric = base::AllOf(GetToken(), strings::IsASCIIDigit<strings::UniChar>);

    m_loaded = true;
  }

  Type GetResultType() const override { return Type::POI; }

protected:
  SearchContextFull const & GetContext() const { return static_cast<SearchContextFull const &>(m_ctx); }
  virtual index::NamesSearchIndex const & GetIndex() const { return GetContext().m_nameIndexes[Type::POI]; }

  bool m_numeric = false;
  bool m_located = false;
};

}  // namespace search::v2
