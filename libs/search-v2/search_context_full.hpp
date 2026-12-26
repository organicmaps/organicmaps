#pragma once

#include "search-v2/adapters_file.hpp"
#include "search-v2/admin_boundaries.hpp"
#include "search-v2/feature_mapping.hpp"
#include "search-v2/ids_set.hpp"
#include "search-v2/name_search_index.hpp"
#include "search-v2/prediction_index.hpp"
#include "search-v2/search_context.hpp"
#include "search-v2/street_poi_search.hpp"

#include "indexer/data_source.hpp"
#include "indexer/rank_table.hpp"
#include "indexer/unique_index.hpp"
#include "indexer/v2/succinct_wrapper.hpp"

#include "base/assert.hpp"
#include "base/cache.hpp"

#include <array>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace search::v2
{
/// @return true for a POI which serves another feature by its best type, like the one of the result: a parking,
/// an ATM, a post box, while a bank with an ATM is a bank, @see RankingSignals::m_auxiliary.
bool IsAuxiliaryPoi(feature::TypesHolder types);

/// The population of a place feature, a default one by its kind without the tag: the circle of a place without a
/// boundary is of its population, @see BasePlaceSet::ForEachArea.
uint64_t GetPlacePopulation(FeatureType & place);

// One MWM and its v2 search indexes. Like FeaturesLoaderGuard, use one context per search thread.
// POI, street and place IDs are local to their feature ranges in this MWM.
struct MapPlaces;
class PlaceNameMatches;
class StateAreas;
class WorldPlaces;

namespace impl
{
// The handle of the map goes before the index: the index reader shares the file reader of the handle's value,
// which is not thread safe, so the value must stay locked while the reader is in use.
struct MapFeaturesHolder
{
  MapFeaturesHolder(DataSource const & dataSource, MwmSet::MwmHandle && handle)
    : m_features(dataSource, std::move(handle))
  {
    CHECK(m_features.GetHandle().IsAlive(), ());
  }

  FeaturesLoaderGuard m_features;
};
}  // namespace impl

struct SearchContextFull
  : private impl::MapFeaturesHolder
  , public SearchContextFile
{
  // By Type.
  std::array<index::NamesSearchIndex, 3> m_nameIndexes;
  std::array<index::NamesSearchIndex, 3> m_postcodeIndexes;
  index::NamesSearchIndex m_categoryIndex;
  StreetPoiSearch m_streetPoiSearch;
  index::AdminBoundaries m_adminBounds;

  uint32_t m_streetLookupRadiusM;
  uint32_t m_waysWithNameCount;

  // The context of a map with the search v2 index (MwmValue::HasSearchV2Index).
  // dataSource must outlive this context; the guard keeps the MWM registered while it is in use.
  SearchContextFull(DataSource const & dataSource, MwmSet::MwmId const & mwmId);
  // The same with the index of another reader: a container which is built apart from the map.
  SearchContextFull(ModelReaderPtr const & index, DataSource const & dataSource, MwmSet::MwmId const & mwmId);
  // The same with a handle of the map which the caller has locked: the context locks no other one.
  SearchContextFull(DataSource const & dataSource, MwmSet::MwmHandle && handle);

  MwmSet::MwmId const & GetMwmId() const { return m_features.GetId(); }
  /// The features of the map by the handle of the context: who reads them with the context needs no handle of its
  /// own, which is one more value of the map with its readers. For the thread of the context, like the context.
  FeaturesLoaderGuard const & GetFeatures() const { return m_features; }

  /// Tells the areas of the states and the countries of this map, for a map which has no boundaries of them:
  /// the World map. Without it a state without a boundary is a circle, @see StateSet. Outlives the context.
  StateAreas const * m_stateAreas = nullptr;
  /// The places of this map, the place names which the tokens of the query match, and the places of World which
  /// the map borrows: its search sets them, @see ForEachQueryPlace.
  MapPlaces const * m_places = nullptr;
  PlaceNameMatches const * m_placeNameMatches = nullptr;
  WorldPlaces const * m_worldPlaces = nullptr;
  /// The places of World which this map has itself with their boundaries, sorted, @see WorldPlaces::GetOwn: their
  /// circles tell the places nearby and hold no feature.
  std::vector<PlaceID> m_ownWorldPlaces;

  index::NamesSearchIndex const & GetPostcodeIndex(Type type) const;
  uint32_t GetFeatureCount(Type type) const;
  uint32_t GetNativeFeatureId(Type type, CommonID id) const;
  CommonID GetLocalFeatureId(Type type, uint32_t nativeId) const;
  /// The type of a feature of the map with its id of the type: nothing for a feature which the index has not,
  /// like a created one.
  std::optional<std::pair<Type, CommonID>> FindLocalFeature(uint32_t nativeId) const;
  template <class Fn>
  void ForEachFeatureId(Type type, Fn && fn) const
  {
    for (CommonID id = 0, count = GetFeatureCount(type); id < count; ++id)
      if (IsFeatureAvailable(type, id))
        fn(id);
  }
  bool IsValidID(Type type, CommonID id) const;
  bool IsFeatureAvailable(Type type, CommonID id) const;
  feature::TypesHolder GetFeatureTypes(Type type, CommonID id) const;
  bool HasName(Type type, CommonID id) const;
  uint64_t GetPopulation(PlaceID id) const;
  /// The bounds of a feature as the prediction index keeps them, the ones of its neighbours too, to join many
  /// features with the EncodePredictedBounds() of many rects, @see geom::PredictionIndex::IsIntersect. A feature
  /// which may be anywhere, an edited one or without the index, has the whole range.
  geom::PredictionIndex::Bounds GetPredictedBounds(Type type, CommonID id) const;
  /// The bounds of a [lon, lat] rect to compare with GetPredictedBounds() of the features of the type: a feature
  /// whose bounds do not meet them is not in the rect.
  geom::PredictionIndex::Bounds EncodePredictedBounds(Type type, m2::RectD const & rect) const;
  /// The margin of a distance for the bounds of the features of the type, @see geom::PredictionIndex::Inflate.
  geom::PredictionIndex::Margin GetPredictedMargin(Type type, double meters) const;
  /// The squared distance from a mercator point to the bounds which the prediction index keeps of a feature and
  /// its neighbours: not more than to the feature, and nothing is read for it. Zero for a feature which may be
  /// anywhere, an edited one or without the index.
  double GetPredictedDistance(Type type, CommonID id, m2::PointD const & mercatorPoint) const;
  /// The [lon, lat] bounds of a POI.
  m2::RectD GetPoiBounds(PoiID id) const;
  /// The type which describes a POI best, @see feature::TypesHolder::GetBestType.
  uint32_t GetPoiBestType(PoiID id) const;

  m2::PointD GetCenter(Type type, CommonID id) const override;
  std::string GetName(Type type, CommonID id) const override;
  std::string GetName(Type type, CommonID id, LangsT const & langs) const override;
  void ForEachName(Type type, CommonID id, NameFnT const & fn, bool aliases = true) const override;
  PlaceID GetPlace(Type type, CommonID id) const override;
  /// The place which a house states itself, by its addr:place or as a house without a street, not the place of its
  /// street, @see GetPlace.
  PlaceID GetPoiPlace(PoiID id) const;
  uint32_t GetRank(Type type, CommonID id) const override;
  uint8_t GetCapitalLevel(PlaceID id) const override;
  uint8_t GetPopularity(Type type, CommonID id) const override;
  bool IsAuxiliary(Type type, CommonID id) const override;
  CategoryNameMatch GetCategoryNameMatch(PoiID id, Tokenizer::TokensMask tokens,
                                         CategoryContext const & categoryCtx) const override;
  std::string GetPoiHN(PoiID id) const override;
  bool IsAddressInterpolation(PoiID id) const override;
  /// The [lon, lat] point of a POI nearest to a [lon, lat] point, the point itself inside its area, and the
  /// distance to it in meters.
  std::pair<m2::PointD, double> GetPoiDistanceEx(PoiID id, m2::PointD const & point) const;
  StreetID GetPoiStreet(PoiID id) const override;
  uint8_t MatchHouseNumber(PoiID id, hn::QueryParse const & query) const override;
  void GetStreetGeometry(StreetID id, StreetPointsT & points) const override;
  double GetStreetDistance(StreetID id, m2::PointD const & point) const override;
  /// The same with the [lon, lat] point of the street nearest to the point: a square is an area or a point.
  std::pair<m2::PointD, double> GetStreetDistanceEx(StreetID id, m2::PointD const & point) const;
  /// Calls fn for the POIs which state the street or the place in their address and which a lookup around it does
  /// not find: around a street within m_streetLookupRadiusM (@see StreetPoiSearch::ForEachPoi), in the area of a
  /// place (@see BasePlaceSet::ForEachArea). None in the maps of 261206, which have no such links. A POI which the
  /// editor has deleted is not, like in a lookup.
  /// @todo Require the links when the beta has no maps of 261206.
  template <class FnT>
  void ForEachFarPoi(Type type, CommonID id, FnT && fn) const
  {
    ASSERT(type == Type::STREET || type == Type::PLACE, (type));
    if (auto const & links = type == Type::STREET ? m_street2farPois : m_place2farPois)
    {
      links->ForEach(id, [&](PoiID poi)
      {
        if (IsFeatureAvailable(Type::POI, poi))
          fn(poi);
      });
    }
  }
  RegionID GetPlaceRegion(PlaceID id) const override;
  void ForEachQueryPlace(Type type, CommonID id, PlaceNamesFn const & fn) const override;
  /// The places of the address of a feature from the nearest one: the chain of its address links, else the
  /// boundaries which enclose it, the smallest first. Of the places which the map does not hold whole, @see
  /// IsOuterPlace, only the localities are among them, after the places of the map, @see IsOuterLocality. The unit
  /// right after its seat is not, @see IsSeatOfParent. A place with a link has the places of its chain only.
  PlacesT GetParentPlaces(Type type, CommonID id) const override;
  PlacesT GetHolderPlaces(Type type, CommonID id) const override;
  /// By the name matches of the places, @see PlaceNameMatches.
  bool MayNamePlace(Tokenizer::TokensMask tokens, PlaceID place) const override;
  /// What the map has for the words of the query after its tokens, @see Tokenizer::GetCutTokens.
  struct CutMatches
  {
    using Data = idset::VectorWithErrors<CommonID>;
    // The words which the matches are of, and if the last one is in process.
    std::vector<strings::UniString> m_words;
    bool m_prefix = false;
    // By a word: the places of the map which have the word in a name, without typos.
    std::vector<Data> m_places;
    // By a word and a number of words: the holders of the postcode made of the words from the word, by their types.
    static constexpr size_t kMaxPostcodeWords = 3;
    std::vector<std::array<std::array<Data, 3>, kMaxPostcodeWords>> m_postcodes;
  };
  CutMatches const & GetCutMatches() const;
  /// @return The streets of the route which the query names, @see Tokenizer::GetRoute, by their refs and names: the
  /// road "Dupont Road" of the ref "SR 1" of "state rd 1".
  idset::VectorWithErrors<CommonID> const & GetRouteStreets() const;
  /// By the links of the map, the areas of its states, the borrowed places of World and the postcode indexes.
  uint32_t GetAddressCutTokens(Type type, CommonID id) const override;
  /// A place which the map does not hold whole: a state which the map cuts, the city of a city map. The links
  /// lead to it for the joins of a query, and an address names it after the places of the map, @see GetParentPlaces.
  bool IsOuterPlace(PlaceID id) const { return m_outerPlaces[id]; }
  /// An outer city, town or village, like the city of a city map: an address names it, since the region of the
  /// map may not, and it holds the features of the map in the ranking. The region names an outer state, and an
  /// address leaves out an outer division, like the Regierungsbezirk of a map.
  bool IsOuterLocality(PlaceID id) const;
  bool IsSettlement(PlaceID id) const override;
  /// A place whose parent is a unit of which it is the seat: the town Grocka of "Grocka Urban Municipality".
  /// The address of the town names it once, the one of a village of the unit names the unit.
  bool IsSeatOfParent(PlaceID id) const { return m_seatPlaces[id]; }
  /// The first place of the address of a feature: its link, like GetPlace(). The map keeps the link of a street
  /// only when the boundaries do not tell it, so a street without a link, and a house of such a street, takes
  /// the place of the smallest boundary around the street. It reads the center of the street and the boundary
  /// index, and the polygon of a boundary when the street is in a cell of its border.
  PlaceID GetAddressPlace(Type type, CommonID id) const;
  /// @return The place of the smallest boundary around the point, of the same area the one of the smaller id.
  PlaceID GetBoundaryPlace(m2::PointD const & point) const;
  ParentsVectorT GetParents(Type type, ItemT const & item, LangsT const & langs) const override;

protected:
  void ForEachImpl(Type type, m2::RectD const & rect, IdFnT && fn) const override;
  void ForEachInRectsImpl(Type type, std::vector<m2::RectD> const & rects, IdFnT && fn) const override;

private:
  /// @param[in] index  The index reader, or null for the one of the map.
  SearchContextFull(ModelReaderPtr const * index, DataSource const & dataSource, MwmSet::MwmHandle && handle);

  /// @param[in] seatUnits  Keep a unit right after its seat, @see GetHolderPlaces.
  PlacesT GetParentPlaces(Type type, CommonID id, bool seatUnits) const;
  /// @return The place, or its first ancestor which the edits did not remove.
  PlaceID GetAvailablePlace(PlaceID place) const;
  FeatureType & GetFeature(Type type, CommonID id) const;
  std::pair<m2::PointD, double> GetDistanceEx(Type type, CommonID id, m2::PointD const & point) const;

  /// @return true for a feature which the editor has changed: it may be anywhere, the index tells it as it was.
  bool IsEdited(Type type, CommonID id) const;

  DataSource const & m_dataSource;
  // The map has edited features, as it was when the context opened: a context and its searches take the edits of
  // that time, @see README.md. The status of a feature is not asked without them: the sets and the joins of a
  // query ask about tens of thousands of features, and the editor is shared by the search threads.
  bool const m_hasEdits;

  /// @name Caches of the last read data: a context serves one thread and one search, @see README.md.
  /// @{
  mutable base::Cache<uint32_t, std::unique_ptr<FeatureType>> m_featureCache{8};
  // The centers of the last features by their native ids: the samples and the joins of a query ask for
  // the center of a feature again and again, more than half of the times, while its feature is not kept.
  mutable base::Cache<uint32_t, m2::PointD> m_centerCache{10};
  // The places of the boundaries around the last streets without a link (16 KiB), @see GetAddressPlace: the
  // joins of a place with the streets ask for them in every sample of a query, and each costs a lookup in the
  // index of the boundaries.
  mutable base::Cache<uint32_t, PlaceID> m_boundaryPlaceCache{11};
  /// @}

  /// @name Cache of the popularity ranks of the map, read for the first result which asks.
  /// @{
  mutable std::unique_ptr<RankTable> m_popularity;
  mutable bool m_popularityLoaded = false;
  /// @}

  /// @name Cache of the matches of the words of the last query after its tokens, made for the first result which
  /// asks, @see GetCutMatches.
  /// @{
  mutable CutMatches m_cutMatches;
  /// @}

  /// @name Cache of the streets of the route of the last query, @see GetRouteStreets.
  /// @{
  mutable std::string m_routeKey;
  mutable idset::VectorWithErrors<CommonID> m_routeStreets;
  /// @}

  std::array<std::optional<geom::PredictionIndex>, 3> m_predictions;
  // No cache: the scratch set of every spatial lookup of this context, lent to it.
  mutable CheckUniqueIndexes m_checkUnique;
  index::FeatureMapping m_poi2street;
  cont::FileAdapter<idx::v2::RsBitsVector> m_regionIds;
  cont::FileAdapter<idx::v2::BitsVector> m_outerPlaces;
  cont::FileAdapter<idx::v2::BitsVector> m_seatPlaces;
  // By Type.
  std::array<index::FeatureMapping, 3> m_feature2place;
  /// None in a map without them, @see ForEachFarPoi.
  std::optional<index::FeatureLinks> m_street2farPois;
  std::optional<index::FeatureLinks> m_place2farPois;
};
}  // namespace search::v2
