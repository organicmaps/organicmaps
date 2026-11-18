#pragma once

#include "search-v2/place_set.hpp"
#include "search-v2/search.hpp"
#include "search-v2/search_context_full.hpp"
#include "search-v2/state_set.hpp"
#include "search-v2/street_set.hpp"

namespace search::v2
{

class SearchFull : public Search
{
public:
  /// @param[in] world  The places of the World map which a query of this map may name, @see WorldPlaces.
  /// @param[in] places  The kept places of this map, @see MapPlaces; they outlive the search.
  explicit SearchFull(SearchContextFull & ctx, WorldPlaces const * world = nullptr, MapPlaces const * places = nullptr);

  /// The places or the streets which the PLACE or the STREET tokens of a parse of the last query name together.
  /// @param[out] world  The borrowed places of the World map among them.
  FinalSet::Data GetParsePlaces(SearchResult::Parse const & parse, FinalSet::Data * world = nullptr);
  FinalSet::Data GetParseStreets(SearchResult::Parse const & parse);
  /// @return true if every STATE token of a parse of the last query names a state or a country, of the map or
  /// borrowed, without a typo.
  bool AreParseStatesExact(SearchResult::Parse const & parse);

  /// The place name matches of this map for the tokens of the query, @see WorldPlaces.
  PlaceNameMatches & GetPlaceNameMatches() { return m_placeNameMatches; }

protected:
  virtual void Init() override;

  virtual std::vector<SearchSetPtr> ProcessToken(size_t tokenIdx) override;
  virtual uint8_t GetIntersectPriority(PredicateT predicateId) const override;
  virtual uint8_t GetRankPriority(PredicateT predicateId) const override;
  virtual uint64_t GetIntersectionComplexity(PredicateT predA, uint64_t cmplA, PredicateT predB,
                                             uint64_t cmplB) const override;

  virtual SearchSetPtr IntersectImpl(SearchSetPtr const & a, SearchSetPtr const & b) const override;
  virtual void FilterImpl(SearchSetPtr & ptr) override;

private:
  template <class MakeSet>
  SearchSetPtr GetParseSet(SearchResult::Parse const & parse, PredicateT predicate, MakeSet && makeSet);

  StreetsContext m_streetsCtx;
  PlaceNameMatches m_placeNameMatches;
  // The places of the map are read here unless the caller keeps them.
  MapPlaces m_ownPlaces;
  MapPlaces const * m_mapPlaces;
  PlacesContext m_placesCtx;
  StatesContext m_statesCtx;
  uint64_t m_editsRevision;
};

}  // namespace search::v2
