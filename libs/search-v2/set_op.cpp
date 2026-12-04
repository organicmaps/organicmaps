#include "search-v2/set_op.hpp"

#include "search-v2/house_set.hpp"
#include "search-v2/place_set.hpp"
#include "search-v2/poi_name_set.hpp"
#include "search-v2/postcode_set.hpp"
#include "search-v2/state_set.hpp"
#include "search-v2/street_set.hpp"
#include "search-v2/utils.hpp"

#include "indexer/ftypes_matcher.hpp"

#include "base/buffer_vector.hpp"
#include "base/stl_helpers.hpp"

#include <optional>
#include <utility>

namespace search::v2
{
namespace
{

// The tokens of a postcode go in a row: b has the token after the ones of a.
SearchSetPtr Intersect(PostcodeSet * a, PostcodeSet * b, SearchContext const &)
{
  return b->Continue(*a);
}

struct IdentityRect
{
  m2::RectD operator()(m2::RectD const & rect, idset::IdValue<PlaceID>) const { return rect; }
};

/// The items of b in the areas of the places of a, of the map and borrowed: the set tells both alike.
/// @param[in] nearby  Penalty when the geometric evidence is a weaker
/// fallback than a chain link (Normalize keeps the chain match on duplicates), @see idset::Errors.
/// @param[in] rectFn  Per-item rect transform of a place of the map: a place's "honest" rect is its
/// admin polygon outline, while addr:place streets/houses routinely lie beyond
/// the mapped outline (the Ізбіно lane is 350m beyond the AL10 rect, the
/// Старына street is 2.1km from the node) - fallback arms grow it to the
/// population radius.
/// @param[in] which  The borrowed places only when the links tell the places of the map,
/// @see IntersectLikeParentsImpl.
template <class ASetT, class BSetT, class RectFnT = IdentityRect>
void IntersectLikeRectImpl(typename BSetT::Data & intersection, ASetT * a, BSetT * b, SearchContextFull const & ctx,
                           Type type, uint8_t nearby = 0, RectFnT && rectFn = {},
                           BasePlaceSet::Areas which = BasePlaceSet::Areas::All)
{
  // An area with the bounds of its rect as the prediction index has them: a candidate whose bounds do not meet
  // them is not read.
  using Bounds = geom::PredictionIndex::Bounds;
  std::vector<std::pair<BasePlaceSet::Area, Bounds>> areas;
  a->ForEachArea([&](BasePlaceSet::Area area)
  {
    if (area.m_place)
      area.m_rect = rectFn(area.m_rect, idset::IdValue<PlaceID>(*area.m_place, area.m_errors));
    area.m_errors.AddNearby(std::max<uint8_t>(nearby, area.m_nearby ? 1 : 0));
    // A rect which is not valid holds no point.
    if (area.m_rect.IsValid())
      areas.emplace_back(area, ctx.EncodePredictedBounds(type, area.m_rect));
  }, which);

  // Text lookup already supplies the candidate IDs; a state-sized spatial scan can be much larger.
  if (!areas.empty())
  {
    for (auto val : b->Get())
    {
      auto const bounds = ctx.GetPredictedBounds(type, val.Get());
      std::optional<m2::PointD> point;
      std::optional<idset::Errors> errors;
      for (auto const & [area, areaBounds] : areas)
      {
        if ((errors && area.m_errors >= *errors) || !geom::PredictionIndex::IsIntersect(bounds, areaBounds))
          continue;
        if (!point)
          point = ctx.GetCenter(type, val.Get());
        if (area.Holds(*point))
          errors = area.m_errors;
      }
      if (errors)
      {
        val.AddErrors(*errors);
        intersection(val);
      }
    }
  }

  // A borrowed state or country which holds the map holds every item of it.
  if (auto const errors = a->GetCoveringErrors())
  {
    for (auto val : b->Get())
    {
      val.AddErrors(*errors);
      intersection(val);
    }
  }
}

/// The borrowed places of b which a qualifies: both name the same World places, or a holds the map.
void IntersectWorld(BasePlaceSet const * a, BasePlaceSet const * b, FinalSet::Data & world)
{
  idset::ForEachIntersection(a->GetWorld(), b->GetWorld(), world);
  world.CheckNormalized();
  if (auto const errors = a->GetCoveringErrors())
  {
    FinalSet::Data covered;
    for (auto val : b->GetWorld())
    {
      val.AddErrors(*errors);
      covered(val);
    }
    covered.AddRange(world);
    covered.Normalize();
    world.swap(covered);
  }
}

// Includes the starting place; returning false stops the traversal.
template <class FnT>
void ForEachPlaceAncestor(PlaceID place, SearchContext const & ctx, FnT && fn)
{
  for (; place != kInvalidPlaceID; place = ctx.GetPlace(Type::PLACE, place))
    if (!fn(place))
      break;
}

template <class ASetT, class BSetT, class ParentGetterT>
void IntersectLikeParentsImpl(typename BSetT::Data & intersection, ASetT * a, BSetT * b, SearchContext const & ctx,
                              ParentGetterT && parentGet)
{
  for (auto const & item : b->Get())
  {
    // get all parents
    buffer_vector<PlaceID, 8> parents;
    ForEachPlaceAncestor(parentGet(item.Get()), ctx, [&](PlaceID id)
    {
      parents.push_back(id);
      return true;
    });

    // compare with input parent set
    for (auto const & parent : a->Get())
    {
      if (base::IsExist(parents, parent.Get()))
      {
        auto val(item);
        val.AddErrors(parent.GetErrorKinds());
        intersection(val);
        break;
      }
    }
  }
}

template <class ASetT, class BSetT, class ParentGetterT>
SearchSetPtr IntersectLikeParents(ASetT * a, BSetT * b, SearchContext const & ctx, ParentGetterT && parentGet)
{
  typename BSetT::Data intersection;
  IntersectLikeParentsImpl(intersection, a, b, ctx, parentGet);

  intersection.Normalize();
  return SearchSetPtr(b->MakeCopy(intersection));
}

/// A direction or a street type goes without only when the streets have no such word: "rue bar" is
/// "avenue la bar", while "bahnhof platz" stays "Bahnhofplatz" and not "Bahnhofstraße".
SearchSetPtr Intersect(StreetSet * a, StreetSet * b, SearchContext const &)
{
  // The copy keeps the token of a word which is not skippable: the streets of "way street" are a street.
  if (a->CanSkip())
    std::swap(a, b);

  typename StreetSet::Data intersection;
  idset::ForEachIntersection(a->Get(), b->Get(), intersection);
  // A skippable a has a skippable b after the swap.
  if (intersection.empty() && b->CanSkip())
    intersection = a->Get();

  auto * copy = a->MakeCopy(intersection);
  copy->SetMerged();
  return SearchSetPtr(copy);
}

/// Two place tokens may qualify EACH OTHER ("Макаўе Вілейка" - a suburb + its
/// town): besides the natural ID intersection, keep a place when the other set
/// holds one of its chain parents (both directions).
SearchSetPtr Intersect(PlaceSet * a, PlaceSet * b, SearchContext const & ctx)
{
  auto const & full = static_cast<SearchContextFull const &>(ctx);
  typename PlaceSet::Data intersection, world;
  a->IntersectNamed(*b, intersection, world);

  auto const getParent = [&ctx](PlaceID id) { return ctx.GetPlace(Type::PLACE, id); };
  IntersectLikeParentsImpl(intersection, a, b, ctx, getParent);
  IntersectLikeParentsImpl(intersection, b, a, ctx, getParent);

  // A suburb of this map in a borrowed city ("Mannheim F2"): the links tell the places of the map. The circle of the
  // population of the city holds it, a nearby match like the other holds of such a circle.
  IntersectLikeRectImpl(intersection, a, b, full, Type::PLACE, 1 /* nearby */, IdentityRect(),
                        BasePlaceSet::Areas::Borrowed);
  IntersectLikeRectImpl(intersection, b, a, full, Type::PLACE, 1 /* nearby */, IdentityRect(),
                        BasePlaceSet::Areas::Borrowed);

  intersection.Normalize();
  return a->CopyWith(intersection, world);
}

/// The states and the countries which both tokens name. A state and the country which holds it name the
/// state, @see StateSet::AddStatesOf.
SearchSetPtr Intersect(StateSet * a, StateSet * b, SearchContext const &)
{
  typename StateSet::Data intersection, world;
  a->IntersectNamed(*b, intersection, world);
  a->AddStatesOf(*b, intersection, world);
  b->AddStatesOf(*a, intersection, world);

  intersection.Normalize();
  world.Normalize();
  return a->CopyWith(intersection, world);
}

/// Grows the identity rect to at least the place's population radius around its
/// center: rural addr:place objects routinely lie beyond the mapped outline.
struct PopulationRect
{
  PlaceSet const * m_places;
  SearchContextFull const * m_ctx;

  m2::RectD operator()(m2::RectD const & rect, idset::IdValue<PlaceID> aVal) const
  {
    PlaceID const id = aVal.Get();
    double const r = PlaceSet::GetRadiusByPopulation(m_places->GetPopulation(id));
    auto const c = m_ctx->GetCenter(Type::PLACE, id);
    m2::RectD res = mercator::MetersToLatLon(c.x, c.y, r, r);
    res.Add(rect);
    return res;
  }
};

/// The places and the streets of a state or a place, here and in the arms below. The chain pass is the precise
/// evidence. A state holds its places and streets by its boundary or the regions of its maps, exactly: no error,
/// "springfield il" is the city of Illinois. A place holds them by the rect of its boundary or the circle of its
/// population, the recall fallback at +1 error (a non-exact match): a place/street chains to ONE parent (the claimed
/// polygon's place), while addresses routinely use the addr:place hamlet next to it ("1-ы Рабочы завулак 3 Ізбіно" -
/// the street chains to Вілейка, the hamlet is 700m away), so the chain alone finds nothing there. Normalize keeps
/// the chain match on duplicates.
SearchSetPtr Intersect(StateSet * a, PlaceSet * b, SearchContextFull const & ctx)
{
  typename PlaceSet::Data intersection;

  IntersectLikeRectImpl(intersection, a, b, ctx, Type::PLACE);

  IntersectLikeParentsImpl(intersection, a, b, ctx, [&ctx](PlaceID id) { return ctx.GetPlace(Type::PLACE, id); });

  intersection.Normalize();
  typename PlaceSet::Data world;
  IntersectWorld(a, b, world);
  return b->CopyWith(intersection, world);
}

SearchSetPtr Intersect(StateSet * a, StreetSet * b, SearchContextFull const & ctx)
{
  if (b->CanSkip())
    return nullptr;

  typename StreetSet::Data intersection;

  IntersectLikeRectImpl(intersection, a, b, ctx, Type::STREET);

  IntersectLikeParentsImpl(intersection, a, b, ctx,
                           [&ctx](StreetID id) { return ctx.GetAddressPlace(Type::STREET, id); });

  intersection.Normalize();
  return SearchSetPtr(b->MakeCopy(intersection));
}

SearchSetPtr Intersect(PlaceSet * a, StreetSet * b, SearchContextFull const & ctx)
{
  // "sick city sick street" is not every street of the city.
  if (b->CanSkip())
    return nullptr;

  typename StreetSet::Data intersection;

  IntersectLikeRectImpl(intersection, a, b, ctx, Type::STREET, 1 /* nearby */, PopulationRect{a, &ctx});

  IntersectLikeParentsImpl(intersection, a, b, ctx,
                           [&ctx](StreetID id) { return ctx.GetAddressPlace(Type::STREET, id); });

  intersection.Normalize();
  return SearchSetPtr(b->MakeCopy(intersection));
}

// BasePlaceSet: shared by PlaceSet and StateSet (state x postcode samples).
SearchSetPtr Intersect(BasePlaceSet * a, PoiNameSet * b, SearchContextFull const & ctx)
{
  if (b->IsNumeric())
    return nullptr;

  typename PoiNameSet::Data intersection;

  // Geometric evidence: POI center inside the place's rect.
  IntersectLikeRectImpl(intersection, a, b, ctx, Type::POI);

  // Addr evidence: the POI's place link (direct addr:* one or via its street) chains
  // to the place. Additive on purpose: strictly more recall than the geometric pass.
  IntersectLikeParentsImpl(intersection, a, b, ctx, [&ctx](PoiID id) { return ctx.GetPlace(Type::POI, id); });

  // Keeps min errors on duplicates.
  intersection.Normalize();
  auto * copy = b->MakeCopy(intersection);
  copy->SetLocated(true);
  return SearchSetPtr(copy);
}

bool IsPlaceAncestor(PlaceID ancestor, PlaceID place, SearchContext const & ctx)
{
  bool found = false;
  ForEachPlaceAncestor(place, ctx, [&](PlaceID id)
  {
    found = id == ancestor;
    return !found;
  });
  return found;
}

/// "place housenumber" query (addr:place model, no street token): the houses which state a place themselves, by
/// their addr:place or as houses without a street (SearchContextFull::GetPoiPlace), inside the place's rect, filtered
/// by the house number match. A house of a street is the house of its street, @see Intersect(StreetSet, HouseSet):
/// "20 new york" is no house 20 of every street of the city, while "Brno Štýřice 54" is the house of the
/// conscription number 54 of the city part. The link of a POI is read before its center and its house number. The
/// result is a POI set.
SearchSetPtr Intersect(PlaceSet * a, HouseSet * b, SearchContextFull const & ctx)
{
  // The areas of the places overlap ("new york" is the city, its boroughs and the state): one walk of the index over
  // all their rects reads a POI once, and the POI joins every area which holds it.
  struct AreaPois
  {
    BasePlaceSet::Area m_area;
    PoiNameSet::Data m_linked, m_near;
  };
  std::vector<AreaPois> areas;
  std::vector<m2::RectD> rects;
  a->ForEachArea([&](BasePlaceSet::Area area)
  {
    area.m_errors.AddNearby(area.m_nearby ? 1 : 0);
    rects.push_back(area.m_rect);
    areas.push_back({std::move(area), {}, {}});
  });

  /// @todo Include POIs linked to this place or its descendants beyond the spatial lookup.
  ctx.ForEachInRects(Type::POI, rects, [&](PoiID id)
  {
    auto const parent = ctx.GetPoiPlace(id);
    if (parent == kInvalidPlaceID)
      return;
    std::optional<m2::PointD> center;
    auto const inside = [&](m2::RectD const & rect)
    {
      if (!center)
        center = ctx.GetCenter(Type::POI, id);
      return rect.IsPointInside(*center);
    };
    std::optional<uint8_t> hnErrors;
    for (auto & [area, linkedPois, nearPois] : areas)
    {
      // A house states the place when its place is that one or inside it. A parent region allows spatial
      // refinement; a link to an unrelated locality cannot match by proximity. A borrowed city has no links in
      // this map: the houses inside it which state a place of the map.
      bool linked = false;
      if (area.m_place)
      {
        linked = IsPlaceAncestor(*area.m_place, parent, ctx);
        if (!linked && (!IsPlaceAncestor(parent, *area.m_place, ctx) || !inside(area.m_rect)))
          continue;
      }
      else if (!inside(area.m_rect))
      {
        continue;
      }
      if (!hnErrors)
        hnErrors = b->MatchErrors(id);
      if (*hnErrors == hn::kNoMatch)
        return;
      idset::IdValue<PoiID> val(id, area.m_errors);
      val.AddStructural(*hnErrors);
      // A house of the parent region is in the place by its location only, nearby, like a house near a street of
      // another address: "104 23rd" names the houses of Nukus, whose addresses state the city, around its
      // neighbourhood "23rd microdistrict".
      if (area.m_place && !linked)
        val.AddNearby(1);
      (linked ? linkedPois : nearPois)(val);
    }
  });

  PoiNameSet::Data pois;
  // The houses which state the place: "Баравая 36" is the house of the village, not another "36" near it.
  for (auto const & [area, linkedPois, nearPois] : areas)
    pois.AddRange(linkedPois.empty() ? nearPois : linkedPois);
  pois.Normalize();

  /// @todo Looks like hack to create new PoiNameSet loaded instance.
  std::unique_ptr<PoiNameSet> res(new PoiNameSet(b->GetTokenIdx(), ctx));
  return SearchSetPtr(res->MakeCopy(pois));
}

SearchSetPtr Intersect(StreetSet * a, PoiNameSet * b, SearchContext const & ctx)
{
  // "б дмитровка" is a street, not the cafe "больная дмитровка" on it; "avenida santa fe street" is not the
  // shop "Bond Street" there.
  if (a->CanSkip() || a->IsWeak() || b->IsNumeric() ||
      (typeid(*b) == typeid(PoiNameSet) && b->IsToken() && ctx.m_settings.IsStreetType(b->GetToken())))
    return nullptr;

  PoiNameSet::Data aUnion;
  a->ForEachNeighbourPoi([&](PoiID id, uint8_t errors) { aUnion(idset::IdValue<PoiID>(id, errors)); });
  aUnion.Normalize();

  // The lookup takes the POIs in the rects around the segments of the streets, and the rect of a long segment
  // across the grid has the POIs which are far from it. A POI of b stays with the street of its address, else
  // with a street within the radius of the lookup, and takes the errors of that street.
  auto const & full = static_cast<SearchContextFull const &>(ctx);
  auto const & streets = a->Get();
  StreetsAround around(full, streets, full.m_streetLookupRadiusM);

  PoiNameSet::Data intersection;
  idset::ForEachIntersectionEx(b->Get(), aUnion, idset::LessIdValue(), idset::EqualIdValue(),
                               [](idset::IdValue<PoiID> poi, idset::IdValue<PoiID>) { return poi; },
                               [&](idset::IdValue<PoiID> poi)
  {
    std::optional<idset::Errors> errors;
    auto const linked = full.GetPoiStreet(poi.Get());
    auto const it = std::lower_bound(streets.begin(), streets.end(), linked, idset::LessIdValue());
    if (linked != kInvalidStreetID && it != streets.end() && it->Get() == linked)
      errors = it->GetErrorKinds();
    else if (auto const street = around.Get(poi.Get()))
      errors = street->GetErrorKinds();
    if (errors)
    {
      poi.AddErrors(*errors);
      intersection(poi);
    }
  });
  intersection.Normalize();

  auto * copy = b->MakeCopy(intersection);
  copy->SetLocated(true);
  return SearchSetPtr(copy);
}

SearchSetPtr Intersect(StreetSet * a, HouseSet * b, SearchContext const & ctx)
{
  if (a->CanSkip() || a->IsWeak())
    return nullptr;

  PoiNameSet::Data pois;

  auto const linked = [&](PoiID id, idset::IdValue<StreetID> street)
  {
    // Inherit street errors count to correspondent POIs.
    uint8_t const hnErrors = b->MatchErrors(id);
    if (hnErrors != hn::kNoMatch)
    {
      idset::IdValue<PoiID> val(id, street.GetErrorKinds());
      val.AddStructural(hnErrors);
      pois(val);
    }
  };
  // A house whose address tells no street of the map is the house of a street of the set near it, like a POI of
  // Intersect(StreetSet, PoiNameSet) with the radius of a house: a nearby match.
  StreetsAround around(static_cast<SearchContextFull const &>(ctx), a->Get(), StreetsAround::kHouseRadiusM);
  auto const unlinked = [&](PoiID id)
  {
    // The link to the place tells a house among the POIs without an address, whose features are not read for a
    // house number then: 7% of the time of the address queries. Remove the check if the standalone houses, with a
    // number and neither a street nor a place in the address, are to be matched.
    if (ctx.GetPlace(Type::POI, id) == kInvalidPlaceID)
      return;
    uint8_t const hnErrors = b->MatchErrors(id);
    if (hnErrors == hn::kNoMatch)
      return;
    if (auto const street = around.Get(id))
    {
      idset::IdValue<PoiID> val(id, street->GetErrorKinds());
      val.AddNearby(1);
      val.AddStructural(hnErrors);
      pois(val);
    }
  };
  a->ForEachAddressPoi(linked, unlinked);

  pois.Normalize();

  /// @todo Looks like hack to create new PoiNameSet loaded instance.
  std::unique_ptr<PoiNameSet> res(new PoiNameSet(b->GetTokenIdx(), ctx));
  return SearchSetPtr(res->MakeCopy(pois));
}

bool IsBuilding(SearchContextFull const & ctx, PoiID id)
{
  return ftypes::IsBuildingChecker::Instance()(ctx.GetPoiBestType(id));
}

/// Two names of one POI, or a POI inside another one: the later word names the inner POI, "supervised cafe"
/// is the cafe in the office "Supervised", "Telekom shop" also the shops of the "Telekom" area.
SearchSetPtr Intersect(PoiNameSet * a, PoiNameSet * b, SearchContextFull const & ctx)
{
  PoiNameSet::Data intersection;
  idset::ForEachIntersection(a->Get(), b->Get(), intersection);

  auto * outer = a;
  auto * inner = b;
  if (inner->GetTokenIdx() < outer->GetTokenIdx())
    std::swap(outer, inner);
  // Points are POIs of one building when they are this close.
  double constexpr kSamePlaceMeters = 10.0;
  uint64_t constexpr kMaxPairs = 100000;
  if (uint64_t{outer->Get().size()} * inner->Get().size() <= kMaxPairs)
  {
    // A spatial join instead of all the pairs. The inner POIs go by the min x of the bounds which the
    // prediction index tells of them, each with the max x of the ones before it: two bisections give
    // the POIs which an outer POI may hold. The center of a POI is read from its feature once.
    struct Inner
    {
      geom::PredictionIndex::Bounds m_bounds;
      uint16_t m_maxX;
      idset::IdValue<PoiID> m_id;
      std::optional<m2::PointD> m_center;
    };
    std::vector<Inner> inners;
    inners.reserve(inner->Get().size());
    for (auto const i : inner->Get())
      inners.push_back({ctx.GetPredictedBounds(Type::POI, i.Get()), 0, i, {}});
    std::sort(inners.begin(), inners.end(),
              [](Inner const & l, Inner const & r) { return l.m_bounds[0] < r.m_bounds[0]; });
    uint16_t maxX = 0;
    for (auto & i : inners)
      i.m_maxX = maxX = std::max(maxX, i.m_bounds[2]);

    using Bounds = geom::PredictionIndex::Bounds;
    // Calls fn for the inner POIs whose bounds meet the query, but the outer POI itself, while it returns true.
    auto const forEachInner = [&inners](Bounds const & query, PoiID outerId, auto && fn)
    {
      auto const begin =
          std::partition_point(inners.begin(), inners.end(), [&query](Inner const & i) { return i.m_maxX < query[0]; });
      auto const end =
          std::partition_point(begin, inners.end(), [&query](Inner const & i) { return i.m_bounds[0] <= query[2]; });
      for (auto it = begin; it != end; ++it)
        if (it->m_id.Get() != outerId && geom::PredictionIndex::IsIntersect(it->m_bounds, query) && !fn(*it))
          return;
    };

    // The feature of an outer POI is read when an inner one may be in it: within the distance of one place, with a
    // reserve, of the bounds which the prediction index keeps of the outer POI and its neighbours. Most of the outer
    // POIs have none.
    auto const margin = ctx.GetPredictedMargin(Type::POI, 2 * kSamePlaceMeters);
    for (auto const o : outer->Get())
    {
      bool near = false;
      forEachInner(geom::PredictionIndex::Inflate(ctx.GetPredictedBounds(Type::POI, o.Get()), margin), o.Get(),
                   [&near](Inner const &)
      {
        near = true;
        return false;
      });
      if (!near)
        continue;

      auto rect = ctx.GetPoiBounds(o.Get());
      auto const center = rect.Center();
      rect.Add(mercator::MetersToLatLon(center.x, center.y, kSamePlaceMeters, kSamePlaceMeters));
      auto const outerType = ctx.GetPoiBestType(o.Get());

      forEachInner(ctx.EncodePredictedBounds(Type::POI, rect), o.Get(), [&](Inner & i)
      {
        if (!i.m_center)
          i.m_center = ctx.GetCenter(Type::POI, i.m_id.Get());
        if (!rect.IsPointInside(*i.m_center))
          return true;
        // A POI is not inside another one of its type, two ATMs at one point, and a building is not inside a POI.
        auto const innerType = ctx.GetPoiBestType(i.m_id.Get());
        if (innerType != outerType && !ftypes::IsBuildingChecker::Instance()(innerType))
        {
          auto id = i.m_id;
          id.AddErrors(o.GetErrorKinds());
          intersection(id);
        }
        return true;
      });
    }
  }
  intersection.Normalize();

  auto * copy = a->MakeCopy(intersection);
  copy->SetNumeric(a->IsNumeric() && b->IsNumeric());
  copy->SetLocated(a->IsLocated() || b->IsLocated());
  return SearchSetPtr(copy);
}

/// The POIs with the house number, or inside a house with it when a street or a place locates them:
/// "computing street 0 cafe" is the cafe of the house 0 there, "0 cafe" is not every cafe of the houses 0.
SearchSetPtr Intersect(PoiNameSet * a, HouseSet * b, SearchContextFull const & ctx)
{
  PoiNameSet::Data intersection;

  // Points are POIs of one building when they are this close, @see Intersect(PoiNameSet, PoiNameSet).
  double constexpr kSamePlaceMeters = 10.0;
  size_t constexpr kMaxLookups = 100;
  bool const lookups = a->IsLocated() && a->Get().size() <= kMaxLookups;
  for (auto const & id : a->Get())
  {
    uint8_t hnErrors = b->MatchErrors(id.Get());
    if (hnErrors == hn::kNoMatch && lookups)
    {
      hnErrors = b->MatchAround(id.Get(), [&]
      {
        uint8_t errors = hn::kNoMatch;
        if (IsBuilding(ctx, id.Get()))
          return errors;
        auto const center = ctx.GetCenter(Type::POI, id.Get());
        ctx.ForEach(Type::POI, mercator::MetersToLatLon(center.x, center.y, kSamePlaceMeters, kSamePlaceMeters),
                    [&](PoiID house)
        {
          if (house != id.Get() && IsBuilding(ctx, house))
            errors = std::min(errors, b->MatchErrors(house));
        });
        return errors;
      });
    }
    if (hnErrors != hn::kNoMatch)
    {
      auto val = id;
      val.AddStructural(hnErrors);
      intersection(val);
    }
  }

  return SearchSetPtr(a->MakeCopy(intersection));
}

/// The streets nearest to a mercator point, by the bounds which the prediction index keeps of a street and its
/// neighbours: neither the index of the map nor a feature is read for them.
StreetSet::Data GetNearestStreets(StreetSet::Data const & streets, size_t count, SearchContextFull const & ctx,
                                  m2::PointD const & point)
{
  if (streets.size() <= count)
    return streets;

  std::vector<std::pair<double, idset::IdValue<StreetID>>> byDistance;
  byDistance.reserve(streets.size());
  for (auto const id : streets)
    byDistance.emplace_back(ctx.GetPredictedDistance(Type::STREET, id.Get(), point), id);
  // The streets of the same distance go by their ids.
  std::nth_element(byDistance.begin(), byDistance.begin() + count, byDistance.end());

  StreetSet::Data nearest;
  for (size_t i = 0; i < count; ++i)
    nearest(byDistance[i].second);
  nearest.Normalize();
  return nearest;
}

/// When the streets of the fewest errors are a minority, they stay wherever they are and the viewport cuts the
/// streets of more errors only: thousands of "Agiou" streets around the viewport do not push the exact "Aigaiou"
/// of a house far away out.
SearchSetPtr CutByViewport(StreetSet * a, m2::PointD const & center, SearchContextFull const & ctx)
{
  auto const point = mercator::FromLatLon(center.y, center.x);
  auto const & all = a->Get();
  uint8_t best = std::numeric_limits<uint8_t>::max();
  size_t bestCount = 0;
  for (auto const id : all)
  {
    if (id.GetErrors() < best)
    {
      best = id.GetErrors();
      bestCount = 1;
    }
    else if (id.GetErrors() == best)
    {
      ++bestCount;
    }
  }

  if (2 * bestCount >= all.size() || bestCount >= StreetSet::kSuitableCount)
  {
    auto res = GetNearestStreets(all, StreetSet::kSuitableCount, ctx, point);
    return SearchSetPtr(a->MakeCopy(res));
  }

  StreetSet::Data fewest, other;
  for (auto const id : all)
    (id.GetErrors() == best ? fewest : other)(id);
  fewest.CheckNormalized();
  other.CheckNormalized();

  auto res = GetNearestStreets(other, StreetSet::kSuitableCount - bestCount, ctx, point);
  res.AddRange(fewest);
  res.Normalize();
  return SearchSetPtr(a->MakeCopy(res));
}

}  // namespace

std::optional<idset::IdValue<StreetID>> StreetsAround::Get(PoiID poi)
{
  if (m_bounds.empty())
  {
    m_bounds.reserve(m_streets.size());
    for (auto const street : m_streets)
      m_bounds.push_back(m_ctx.GetPredictedBounds(Type::STREET, street.Get()));
  }

  auto const center = m_ctx.GetCenter(Type::POI, poi);
  auto const query =
      m_ctx.EncodePredictedBounds(Type::STREET, mercator::MetersToLatLon(center.x, center.y, m_radiusM, m_radiusM));
  std::optional<idset::IdValue<StreetID>> best;
  size_t i = 0;
  for (auto const street : m_streets)
  {
    auto const & bounds = m_bounds[i++];
    if ((best && best->GetErrorKinds() <= street.GetErrorKinds()) || !geom::PredictionIndex::IsIntersect(bounds, query))
      continue;
    if (m_ctx.GetStreetDistance(street.Get(), center) <= m_radiusM)
      best = street;
  }
  return best;
}

// Direct POI postcodes qualify their stored street link, not a nearby corridor.
SearchSetPtr IntersectPostcodePoi(PoiNameSet const & a, StreetSet const & b, SearchContext const & ctx)
{
  PoiNameSet::Data intersection;
  auto const & streets = b.Get();
  for (auto const id : a.Get())
  {
    StreetID const street = ctx.GetPoiStreet(id.Get());
    auto const it = std::lower_bound(streets.begin(), streets.end(), street, idset::LessIdValue());
    if (street != kInvalidStreetID && it != streets.end() && it->Get() == street)
    {
      auto value = id;
      value.AddErrors(it->GetErrorKinds());
      intersection(value);
    }
  }
  return SearchSetPtr(a.MakeCopy(intersection));
}

SearchSetPtr Intersect(SearchSetPtr const & a, SearchSetPtr const & b, SearchContext const & ctx)
{
  auto * aPostcode = CastTo<PostcodeSet>(a);
  auto * bPostcode = CastTo<PostcodeSet>(b);
  if (aPostcode && bPostcode)
    return Intersect(aPostcode, bPostcode, ctx);
  if (aPostcode || bPostcode)
  {
    auto const * postcode = aPostcode ? aPostcode : bPostcode;
    auto const * street = CastTo<StreetSet>(aPostcode ? b : a);
    if (!street)
      return nullptr;
    FinalSet::Data common;
    if (street->CanSkip())
    {
      if (auto const holder = postcode->GetResultSet(Type::STREET))
        common = holder->Get();
    }
    else
      idset::ForEachIntersection(postcode->Get(Type::STREET), street->Get(), common);
    return SearchSetPtr(street->MakeCopy(common));
  }

  StateSet * aStateSet = CastTo<StateSet>(a);
  StateSet * bStateSet = CastTo<StateSet>(b);
  PlaceSet * aPlaceSet = CastTo<PlaceSet>(a);
  PlaceSet * bPlaceSet = CastTo<PlaceSet>(b);
  StreetSet * aStreetSet = CastTo<StreetSet>(a);
  StreetSet * bStreetSet = CastTo<StreetSet>(b);
  PoiNameSet * aPoiSet = CastTo<PoiNameSet>(a);
  PoiNameSet * bPoiSet = CastTo<PoiNameSet>(b);
  HouseSet * bHouseSet = CastTo<HouseSet>(b);

  // @note Multi-token house numbers never reach this dispatcher: adjacent HOUSE
  // entries are merged by SamplesGenerator::MergeHouseTokens.

  if (aStateSet && bStateSet)
    return Intersect(aStateSet, bStateSet, ctx);
  if (aStateSet && bPlaceSet)
    return Intersect(aStateSet, bPlaceSet, dynamic_cast<SearchContextFull const &>(ctx));
  if (aStateSet && bStreetSet)
    return Intersect(aStateSet, bStreetSet, dynamic_cast<SearchContextFull const &>(ctx));
  // Same rect + parent-chains arm for poi-name/category sets ("georgia starbucks").
  if (aStateSet && bPoiSet)
    return Intersect(static_cast<BasePlaceSet *>(aStateSet), bPoiSet, dynamic_cast<SearchContextFull const &>(ctx));
  if (aStateSet)
  {
    // No State x House arm yet: StateSet holds PLACE ids and must never
    // reach the POI-id fallthroughs below (arbitrary POIs' house numbers would
    // match at a place's index). Discard the interpretation.
    return nullptr;
  }

  if (aPlaceSet && bPlaceSet)
    return Intersect(aPlaceSet, bPlaceSet, ctx);
  if (aPlaceSet && bStreetSet)
    return Intersect(aPlaceSet, bStreetSet, dynamic_cast<SearchContextFull const &>(ctx));
  if (aPlaceSet && bPoiSet)
    return Intersect(aPlaceSet, bPoiSet, dynamic_cast<SearchContextFull const &>(ctx));
  // Before the (PoiNameSet, HouseSet) fallthrough: PlaceSet is a PoiNameSet, and
  // Intersect(PoiNameSet, HouseSet) would treat PLACE-space ids as POI ids.
  if (aPlaceSet && bHouseSet)
    return Intersect(aPlaceSet, bHouseSet, dynamic_cast<SearchContextFull const &>(ctx));

  if (aStreetSet && bStreetSet)
    return Intersect(aStreetSet, bStreetSet, ctx);
  if (aStreetSet && bPoiSet)
    return Intersect(aStreetSet, bPoiSet, ctx);
  if (aStreetSet && bHouseSet)
    return Intersect(aStreetSet, bHouseSet, ctx);

  if (aPoiSet && bPoiSet)
    return Intersect(aPoiSet, bPoiSet, dynamic_cast<SearchContextFull const &>(ctx));
  if (aPoiSet && bHouseSet)
    return Intersect(aPoiSet, bHouseSet, dynamic_cast<SearchContextFull const &>(ctx));

  // Unhandled pairs cannot produce an interpretation.
  return nullptr;
}

SearchSetPtr CutByViewport(SearchSetPtr const & a, m2::PointD const & center, SearchContext const & ctx)
{
  if (auto * streets = CastTo<StreetSet>(a))
    return CutByViewport(streets, center, dynamic_cast<SearchContextFull const &>(ctx));
  if (auto * places = CastTo<PlaceSet>(a))
    return places->CutByViewport(center);

  return nullptr;
}

}  // namespace search::v2
