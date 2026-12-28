#pragma once

#include "search-v2/place_set.hpp"

namespace search::v2
{

class StatesContext : public BasePlaceContext
{
public:
  explicit StatesContext(MapPlaces const & places, PlaceNameMatches * matches = nullptr,
                         WorldPlaces const * world = nullptr)
    : BasePlaceContext(places, true /* states */, matches, world)
  {}
};

class StateSet : public BasePlaceSet
{
public:
  StateSet(size_t tokenIdx, SearchContext const & ctx, StatesContext const & states)
    : BasePlaceSet(tokenIdx, ctx, states)
  {
    m_predicateId = PredicateT::STATE;
  }

  StateSet * MakeCopy(Data & placeIDs) const override
  {
    StateSet * copy = new StateSet(m_tokenIdx, m_ctx, static_cast<StatesContext const &>(m_places));

    placeIDs.CheckNormalized();
    copy->m_IDs.swap(placeIDs);
    copy->m_loaded = true;

    return copy;
  }

  /// Adds the states of this set which a country of another set holds, with the errors of both: a state and
  /// the country which holds it name the state, "Springfield Illinois USA" is the city of Illinois.
  /// The states of the map go to ids, the borrowed ones to world.
  void AddStatesOf(StateSet const & countries, Data & ids, Data & world) const
  {
    OwnStates const own{GetContext(), m_places};
    AddStatesOf(own, m_IDs, own, countries.m_IDs, ids);
    if (auto const * borrowed = m_places.GetWorld())
    {
      AddStatesOf(own, m_IDs, *borrowed, countries.m_worldIDs, ids);
      AddStatesOf(*borrowed, m_worldIDs, *borrowed, countries.m_worldIDs, world);
    }
  }

protected:
  double GetRadius(PlaceID) const override
  {
    /// @todo Default state radius is 200 km now.
    return 200000.0;
  }

private:
  /// The states and the countries of the map: what WorldPlaces tells of the borrowed ones.
  struct OwnStates
  {
    bool IsCountry(PlaceID id) const { return m_places.IsCountry(id); }
    m2::PointD GetCenter(PlaceID id) const { return m_ctx.GetCenter(Type::PLACE, id); }

    bool Holds(PlaceID country, m2::PointD const & point) const
    {
      if (auto const region = m_ctx.GetPlaceRegion(country); region != kInvalidRegionID)
        return m_ctx.m_adminBounds.GetRegion(region).CalculateRect().IsPointInside(point);
      return m_ctx.m_stateAreas && m_ctx.m_stateAreas->Holds(country, point);
    }

    SearchContextFull const & m_ctx;
    BasePlaceContext const & m_places;
  };

  /// The states and the countries are of the map (OwnStates) or borrowed (WorldPlaces), with their ids there.
  template <class StatesT, class CountriesT>
  static void AddStatesOf(StatesT const & statePlaces, Data const & states, CountriesT const & countryPlaces,
                          Data const & countries, Data & result)
  {
    for (auto state : states)
    {
      if (statePlaces.IsCountry(state.Get()))
        continue;

      std::optional<m2::PointD> center;
      std::optional<idset::Errors> errors;
      for (auto const country : countries)
      {
        if ((errors && *errors <= country.GetErrorKinds()) || !countryPlaces.IsCountry(country.Get()))
          continue;
        if (!center)
          center = statePlaces.GetCenter(state.Get());
        if (countryPlaces.Holds(country.Get(), *center))
          errors = country.GetErrorKinds();
      }
      if (errors)
      {
        state.AddErrors(*errors);
        result(state);
      }
    }
  }
};

}  // namespace search::v2
