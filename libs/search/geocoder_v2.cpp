#include "search/geocoder_v2.hpp"

#include "search/cancel_exception.hpp"
#include "search/model.hpp"
#include "search/postcode_points.hpp"
#include "search/pre_ranker.hpp"
#include "search/pre_ranking_info.hpp"
#include "search/ranker.hpp"
#include "search/retrieval.hpp"
#include "search/token_range.hpp"
#include "search/tracer.hpp"
#include "search/utils.hpp"

#include "search-v2/category_set.hpp"
#include "search-v2/search_context_full.hpp"
#include "search-v2/search_full.hpp"

#include "storage/country_info_getter.hpp"

#include "editor/osm_editor.hpp"

#include "indexer/data_source.hpp"
#include "indexer/editable_map_object.hpp"
#include "indexer/feature_algo.hpp"
#include "indexer/feature_data.hpp"
#include "indexer/ftypes_matcher.hpp"
#include "indexer/postcodes_matcher.hpp"
#include "indexer/search_string_utils.hpp"

#include "geometry/mercator.hpp"

#include "coding/string_utf8_multilang.hpp"

#include "base/assert.hpp"
#include "base/buffer_vector.hpp"
#include "base/control_flow.hpp"
#include "base/logging.hpp"
#include "base/scope_guard.hpp"
#include "base/stl_helpers.hpp"

#include "defines.hpp"

#include <algorithm>
#include <atomic>
#include <bit>
#include <exception>
#include <future>
#include <limits>
#include <memory>
#include <numeric>
#include <optional>
#include <set>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <utility>

// Uncomment, or define for the compiler, to log the candidates which the geocoder emits, with their parses, signals
// and infos, in any build: a candidate keeps the parse for it.
// #define SEARCH_DBG_PRINT

namespace search
{
// A map with its v2 search: open for the search of one query, not between the queries.
struct GeocoderV2::Context
{
  /// @param[in] handle  The locked handle of the map: the context keeps it, and what a query reads of the map goes by
  /// the context, so the map is locked once for it.
  Context(DataSource const & dataSource, MwmSet::MwmHandle && handle, v2::WorldPlaces const * world,
          PlacesByMap & places, std::mutex & placesMutex, v2::LevenshteinDFACache & dfaCache,
          base::Cancellable const & cancellable)
    : m_id(handle.GetId())
    , m_context(dataSource, std::move(handle))
    , m_search(m_context, world, &GetPlaces(places, placesMutex))
  {
    m_context.SetDFACache(&dfaCache);
    m_search.SetCancellable(&cancellable);
  }

  // The places of a map are collected for its first context and kept until ClearCaches, with the edits of that
  // query, like the localities of the v1 geocoder. The maps of a query are searched in parallel: each of them has
  // its own entry, and the entries are added one at a time.
  v2::MapPlaces const & GetPlaces(PlacesByMap & places, std::mutex & mutex) const
  {
    std::unique_lock lock(mutex);
    auto const [it, added] = places.try_emplace(m_id);
    lock.unlock();
    if (added)
      it->second = v2::MapPlaces(m_context);
    return it->second;
  }

  MwmSet::MwmId m_id;
  v2::SearchContextFull m_context;
  v2::SearchFull m_search;
};

// The bits of a token in Candidate::m_readings.
size_t constexpr kReadingBits = 4;
uint64_t constexpr kReadingMask = (uint64_t{1} << kReadingBits) - 1;
static_assert(base::Underlying(v2::PredicateT::COUNT) < kReadingMask);
static_assert(v2::Tokenizer::kMaxTokens * kReadingBits <= 64);

// A result of one map. Its match has two views which do not know each other: the signals of search v2, which
// rank the results of the maps with the v2 index, and the info of the v1 pre-ranker and ranker, which make the
// results and rank them together with the ones of the maps with the v1 index.
struct GeocoderV2::Candidate
{
  Candidate(FeatureID const & id, PreRankingInfo const & info, v2::RankingSignals const & signals, double score)
    : m_id(id)
    , m_info(info)
    , m_signals(signals)
    , m_score(score)
  {}

  // Every query char which is not of a stop word is taken by a reading of the result: the one of its rank or another
  // one, "1-я Тверская-Ямская 1" is the street of the number of its name too.
  bool IsComplete() const
  {
    return base::AnyOf(m_readings, [](auto const & r) { return r.second == 0; });
  }

  // The house stands in for a missing number, @see v2::hn::Gap.
  bool IsHouseNeighbour() const { return m_signals.m_errors.IsHouseNeighbour(); }

  FeatureID m_id;
  PreRankingInfo m_info;
  v2::RankingSignals m_signals;
  // The final rank of the result: search v2 makes it of the signals, @see v2::SearchResult::Item::m_relevance.
  double m_score;
  // A partial interpretation which may stand in when there is no complete one.
  bool m_fallback = false;
  // The reading of a house leaves out a postcode of the query only, @see v2::SearchResult::Item::m_withoutPostcode.
  bool m_withoutPostcode = false;
  // A house next to its buildings which stand in for the one of the query, @see
  // v2::SearchResult::Item::m_withoutBuilding: a complete result, which hides neither them nor the street.
  bool m_withoutBuilding = false;
  // A house whose number is longer than the one in process: "120" of "12".
  bool m_numberCompletion = false;
  // One reading of the result takes every query char as it is, @see v2::SearchResult::Item::Reading: not a complete
  // reading of a typo next to a partial one without typos.
  bool m_exact = false;
  // How the readings of the result read the query: 4 bits a token, its predicate + 1, 0 for a left out one, with the
  // chars which they leave out. The first one is of the rank.
  buffer_vector<std::pair<uint64_t, uint16_t>, v2::SearchResult::PreResult::kMaxMatches> m_readings;
  // The tokens of the processor which name a POI or its category, by their bits: an edit of the feature
  // may change them.
  uint32_t m_ownTokens = 0;
  // The default name of a street, or of the street of a complete result: the segments of a street share it.
  std::string m_streetName;
  // How the result lies on the street of its info, @see Collect.
  enum class OnStreet : uint8_t
  {
    // By its address, like a result of a query without a house number.
    ByAddress,
    // A house near the street which tells no street and has the whole number of the query: the house of the street,
    // which does not tell that the street has the number.
    Around,
    // A house of another street around the corner, or one near the street with a part of the number only.
    Apart,
  };
  OnStreet m_onStreet = OnStreet::ByAddress;
  // The street of a result which uses it does not stand in next to the result.
  bool UsesStreet() const { return m_onStreet != OnStreet::Apart; }
  // The center of the city of the info, @see PreRankingInfo::m_cityId, when it has one: the streets are filtered
  // by it without reading the map of the city.
  m2::PointD m_cityCenter;
#ifdef SEARCH_DBG_PRINT
  // For the log: the name, and a letter of the predicate for every token, '-' for a left out one.
  std::string m_name;
  std::string m_parse;
#endif
};

// A place of World which a part of the query names, with what it holds.
struct GeocoderV2::WorldPlace
{
  bool Holds(storage::CountryInfoGetter const & infoGetter, m2::PointD const & point) const
  {
    return m_regions.empty() ? m_rect.IsPointInside(point) : infoGetter.BelongsToAnyRegion(point, m_regions);
  }

  FeatureID m_id;
  Model::Type m_type;
  TokenRange m_range;
  // The center of a city or a town, and the circle of its population.
  m2::PointD m_center;
  m2::RectD m_rect;
  // The regions of a state or a country.
  storage::CountryInfoGetter::RegionIdVec m_regions;
};

// The tokens of a query against the features of the editor, which no search index has. Like the retrieval of
// the v1 index, a token takes such a feature by a word of a name or by a type of a category of the token; like
// search v2, by a name of any language. The requests are made for the first map which has such features.
struct GeocoderV2::EditedQuery
{
  explicit EditedQuery(QueryParams const & params) : m_params(params) {}

  // {the token takes the feature, without typos}
  std::pair<bool, bool> MatchName(osm::EditableMapObject const & emo, size_t token) const
  {
    Init();
    return token < m_names.size() ? MatchEditedFeature(emo, m_names[token]) : MatchEditedFeature(emo, *m_prefixName);
  }

  std::pair<bool, bool> MatchType(osm::EditableMapObject const & emo, size_t token) const
  {
    Init();
    return MatchEditedFeature(emo, m_types[token]);
  }

  /// The address of an edited feature which takes a part of the tokens, @see MatchAddress.
  struct Address
  {
    uint32_t m_street = 0;
    uint32_t m_postcode = 0;
    bool m_exact = true;
    std::string m_streetName;
    /// The street of the map, unknown for a street which the editor keeps far away.
    uint32_t m_streetId = IntersectionResult::kInvalidId;
  };

  /// The tokens of the mask which the address of an edited feature takes: the street which the editor keeps for it or
  /// a street around it, like the street of an indexed POI without an address (@see v2::StreetSet::ForEachAddressPoi),
  /// and its postcode. The street takes the most tokens of its words, not the words of a street type only.
  /// @param[in] center  [lon, lat].
  Address MatchAddress(v2::SearchContextFull const & ctx, std::string const & editorStreet, std::string_view postcode,
                       m2::PointD const & center, uint32_t mask) const
  {
    Init();
    Address address;
    // A street type goes with any street which the other tokens name, like a word of a street of the index which
    // the streets of a sample may go without, @see v2::StreetSet::CanSkip.
    uint32_t types = 0;
    for (size_t i = 0; i < m_params.GetNumTokens(); ++i)
    {
      auto const & token = m_params.GetToken(i).GetOriginal();
      if ((mask >> i & 1) != 0 && (m_params.IsPrefixToken(i) ? IsStreetSynonymPrefix(token) : IsStreetSynonym(token)))
        types |= uint32_t{1} << i;
    }
    auto const matchStreet = [&](std::string_view name, uint32_t streetId)
    {
      uint32_t named = 0;
      bool exact = true;
      for (size_t i = 0; i < m_params.GetNumTokens(); ++i)
      {
        if (((mask & ~types) >> i & 1) == 0)
          continue;
        auto const [byName, noTypos] =
            i < m_names.size() ? MatchEditedName(name, m_names[i]) : MatchEditedName(name, *m_prefixName);
        if (!byName)
          continue;
        named |= uint32_t{1} << i;
        exact = exact && noTypos;
      }
      uint32_t const matched = named | types;
      if (named != 0 && std::popcount(matched) > std::popcount(address.m_street))
      {
        address.m_street = matched;
        address.m_exact = exact;
        address.m_streetName = name;
        address.m_streetId = streetId;
      }
    };
    double const radius = ctx.m_streetLookupRadiusM;
    auto const & loader = ctx.GetFeatures();
    ctx.ForEach(v2::Type::STREET, mercator::MetersToLatLon(center.x, center.y, radius, radius), [&](v2::StreetID id)
    {
      if (ctx.GetStreetDistance(id, center) > radius)
        return;
      auto const nativeId = ctx.GetNativeFeatureId(v2::Type::STREET, id);
      auto street = loader.GetFeatureByIndex(nativeId);
      CHECK(street, (nativeId));
      street->ForEachName([&](int8_t, std::string_view name) { matchStreet(name, nativeId); });
    });
    // The editor keeps the name of the street, usually of the one around: the street of the map with its id goes
    // first, the one of the editor takes more tokens only.
    if (!editorStreet.empty())
      matchStreet(editorStreet, IntersectionResult::kInvalidId);
    // The default name of the street tells the street among the results, @see Candidate::m_streetName.
    if (address.m_streetId != IntersectionResult::kInvalidId)
      address.m_streetName = loader.GetFeatureByIndex(address.m_streetId)->GetDefaultName();

    address.m_postcode = MatchPostcode(postcode, mask & ~address.m_street);
    return address;
  }

  /// @return The tokens of the mask which are words of the postcode.
  uint32_t MatchPostcode(std::string_view postcode, uint32_t mask) const
  {
    uint32_t matched = 0;
    auto const words = NormalizeAndTokenizeString(postcode);
    for (size_t i = 0; i < m_params.GetNumTokens(); ++i)
    {
      if ((mask >> i & 1) == 0)
        continue;
      auto const & token = m_params.GetToken(i).GetOriginal();
      bool const prefix = m_params.IsPrefixToken(i);
      if (base::AnyOf(words, [&](auto const & word) { return prefix ? StartsWith(word, token) : word == token; }))
        matched |= uint32_t{1} << i;
    }
    return matched;
  }

  QueryParams const & m_params;
  // The places of World which a part of the query names.
  std::vector<WorldPlace> m_places;

private:
  void Init() const
  {
    std::call_once(m_once, [this]
    {
      std::vector<int8_t> langs(StringUtf8Multilang::kMaxSupportedLanguages);
      std::iota(langs.begin(), langs.end(), int8_t{0});
      for (size_t i = 0; i < m_params.GetNumTokens(); ++i)
      {
        if (m_params.IsPrefixToken(i))
        {
          FillRequestFromToken(m_params.GetToken(i), m_prefixName.emplace());
          m_prefixName->SetLangs(langs);
        }
        else
        {
          FillRequestFromToken(m_params.GetToken(i), m_names.emplace_back());
          m_names.back().SetLangs(langs);
        }
        auto & types = m_types.emplace_back();
        for (auto const index : m_params.GetTypeIndices(i))
          types.m_categories.emplace_back(FeatureTypeToString(index));
      }
    });
  }

  /// @name Caches of the requests of the tokens, made for the first match, @see Init.
  /// @{
  mutable std::once_flag m_once;
  mutable std::vector<SearchTrieRequest<strings::LevenshteinDFA>> m_names;
  mutable std::optional<SearchTrieRequest<strings::PrefixDFAModifier<strings::LevenshteinDFA>>> m_prefixName;
  mutable std::vector<SearchTrieRequest<strings::LevenshteinDFA>> m_types;
  /// @}
};

namespace
{
// How a parse reads the query, @see Candidate::m_readings.
uint64_t GetReading(v2::SearchResult::Parse const & parse)
{
  uint64_t reading = 0;
  for (size_t i = 0; i < parse.size(); ++i)
    if (parse[i] != v2::PredicateT::COUNT)
      reading |= (uint64_t{base::Underlying(parse[i])} + 1) << (kReadingBits * i);
  return reading;
}

// A street has the house number of a house reading in its name: "25" of "25 de mayo 1234", @see Candidate::m_readings.
bool IsNumberOfStreet(uint64_t house, uint64_t street)
{
  auto const is = [](uint64_t reading, v2::PredicateT predicate)
  { return (reading & kReadingMask) == uint64_t{base::Underlying(predicate)} + 1; };
  for (; house != 0; house >>= kReadingBits, street >>= kReadingBits)
    if (is(house, v2::PredicateT::HOUSE) && !is(street, v2::PredicateT::STREET))
      return false;
  return true;
}

// A result may lie over the border of the map of the viewport or of the position, so the maps within this
// distance of them are searched too: the radius of the position of the v1 search, @see Processor::GetPivotRect.
double constexpr kNearMapsDistanceM = 50000.0;

// The far maps are searched while the near country maps have fewer exact results. World does not count: it has the
// big places only, and its town "Зерноград" of the prefix "Зерно" does not tell that the query names it.
size_t constexpr kEnoughExactResults = 3;

// The rect with a margin of kNearMapsDistanceM.
m2::RectD GetNearRect(m2::RectD const & rect)
{
  auto result = rect;
  result.Add(mercator::RectByCenterXYAndSizeInMeters(rect.LeftBottom(), kNearMapsDistanceM));
  result.Add(mercator::RectByCenterXYAndSizeInMeters(rect.RightTop(), kNearMapsDistanceM));
  return result;
}

#ifdef SEARCH_DBG_PRINT
std::string ToString(v2::SearchResult::Parse const & parse)
{
  std::string result;
  for (auto const predicate : parse)
    result += predicate == v2::PredicateT::COUNT ? '-' : "APZSNCH?"[static_cast<size_t>(predicate)];
  return result;
}
#endif

bool IsLocality(Model::Type type)
{
  return type == Model::TYPE_CITY || type == Model::TYPE_VILLAGE || type == Model::TYPE_STATE ||
         type == Model::TYPE_COUNTRY;
}

// How the name tokens of the parse cover a name of the feature but an alt or old one, @see
// v2::SearchResult::GetFullName.
v2::FullName GetFullName(v2::SearchContext const & ctx, v2::SearchResult::Parse const & parse, FeatureType & feature)
{
  auto res = v2::FullName::No;
  feature.ForEachName([&](int8_t lang, std::string_view name)
  {
    if (!StringUtf8Multilang::IsAltOrOldName(lang))
      res = std::max(res, v2::SearchResult::GetFullName(ctx, v2::Type::POI, parse, std::string(name)));
    return base::ControlFlow::Continue;
  });
  return res;
}

// How the whole query is in a longer name of the feature but an alt or old one: a run of its words or one word of it,
// @see v2::SearchResult::GetQueryInName.
v2::QueryInName GetQueryInName(v2::SearchContext const & ctx, v2::SearchResult::Parse const & parse,
                               FeatureType & feature)
{
  auto res = v2::QueryInName::No;
  feature.ForEachName([&](int8_t lang, std::string_view name)
  {
    if (!StringUtf8Multilang::IsAltOrOldName(lang))
      res = std::max(res, v2::SearchResult::GetQueryInName(ctx, v2::Type::POI, parse, std::string(name)));
    return base::ControlFlow::Continue;
  });
  return res;
}

// How the words of the name tokens begin a name of the feature but an alt or old one, @see
// v2::Tokenizer::GetNameStart.
v2::NameStart GetNameStart(v2::Tokenizer const & query, v2::Tokenizer::TokensMask names, FeatureType & feature)
{
  auto res = v2::NameStart::No;
  feature.ForEachName([&](int8_t lang, std::string_view name)
  {
    if (!StringUtf8Multilang::IsAltOrOldName(lang))
      res = std::max(res, query.GetNameStart(name, names));
    return res == v2::NameStart::Whole ? base::ControlFlow::Break : base::ControlFlow::Continue;
  });
  return res;
}

// The places which a part of the query names tell where to search, @see v2::SearchContext::m_skipAnyToken. It is
// another question than the final rank of the results, which counts the distance to the pivot and the chars which a
// place leaves out, so they are chosen by an order of their own, and the results of the search keep the one of the
// rank: a place named in full goes first, "Paris" before "San José de Pare" of "paris gare de lyon"; then the one of
// more tokens, "San Martin" and "Santa Fe" before "San" of "san martin av santa fe"; then the one of fewer errors,
// then the bigger one. The final rank orders only the places which are equal by all of that.
// @return The first maxCount places of this order.
std::vector<v2::SearchResult::Place const *> GetSearchPlaces(v2::SearchResult const & found, size_t maxCount)
{
  using Place = v2::SearchResult::Place;
  // The tokens of the reading of a place which takes the most of them: "san marting" names San Martin with a typo,
  // while the rank may take the reading which leaves the word out.
  auto const tokens = [&found](Place const * place)
  {
    long most = 0;
    for (uint8_t k = 0; k < place->m_readingsCount; ++k)
    {
      auto const & parse = found.m_parses[place->m_readings[k].m_parse];
      most = std::max<long>(
          most, std::count_if(parse.begin(), parse.end(), [](v2::PredicateT p) { return p != v2::PredicateT::COUNT; }));
    }
    return most;
  };

  // The places come by their final rank.
  std::vector<Place const *> places;
  for (auto const & place : std::get<v2::Type::PLACE>(found.m_results))
    places.push_back(&place);
  std::stable_sort(places.begin(), places.end(), [&tokens](Place const * a, Place const * b)
  {
    if (a->m_signals.m_fullName != b->m_signals.m_fullName)
      return a->m_signals.m_fullName > b->m_signals.m_fullName;
    auto const aTokens = tokens(a);
    auto const bTokens = tokens(b);
    if (aTokens != bTokens)
      return aTokens > bTokens;
    if (a->m_matchErrors.GetCount() != b->m_matchErrors.GetCount())
      return a->m_matchErrors.GetCount() < b->m_matchErrors.GetCount();
    return a->m_signals.m_population > b->m_signals.m_population;
  });
  // The place which takes the most tokens of the query goes before them all, whatever its name is: "Santa Cruz de
  // la Sierra" of "santa cruz sierra hotel" is not named in full, and is not left behind the cities named "Santa
  // Cruz". Only the first one of such places: a word of a name with a state takes as many tokens ("la" of the
  // places of "La Paz" of Bolivia).
  auto const most = std::max_element(places.begin(), places.end(),
                                     [&tokens](Place const * a, Place const * b) { return tokens(a) < tokens(b); });
  if (most != places.end())
    std::rotate(places.begin(), most, most + 1);
  if (places.size() > maxCount)
    places.resize(maxCount);
  return places;
}

// Like the features of a category request of the geocoder: a type of the category or of its subtree.
bool HasPreferredType(FeatureType & feature, std::vector<uint32_t> const & preferred)
{
  bool found = false;
  feature.ForEachType([&](uint32_t type)
  {
    for (auto const p : preferred)
    {
      auto truncated = type;
      ftype::TruncValue(truncated, ftype::GetLevel(p));
      found = found || truncated == p;
    }
  });
  return found;
}

// A name up to its separators: "Schweiz/Suisse/Svizzera/Svizra" is the affiliation "Schweiz, Suisse, Svizzera, Svizra".
std::string GetAffiliationKey(std::string_view name)
{
  std::string key;
  ForEachNormalizedToken(name, [&key](strings::UniString const & token) { key += strings::ToUtf8(token); });
  return key;
}
}  // namespace

// The regions of the affiliation of a state or a country of World. The affiliations of the maps are the names of their
// borders, which the default name of the place may not be: "United States" are the "United States of America" of
// their international name, @see data/synonyms.txt, and "New Zealand / Aotearoa" is "New Zealand/Aotearoa".
storage::CountryInfoGetter::RegionIdVec GetAffiliation(FeaturesLoaderGuard const & world,
                                                       storage::CountryInfoGetter const & infoGetter, uint32_t place)
{
  storage::CountryInfoGetter::RegionIdVec result;
  auto feature = world.GetFeatureByIndex(place);
  CHECK(feature, (place));
  std::vector<std::string> keys;
  for (int8_t const lang :
       {StringUtf8Multilang::kDefaultCode, StringUtf8Multilang::kInternationalCode, StringUtf8Multilang::kEnglishCode})
  {
    auto const name = feature->GetName(lang);
    if (name.empty())
      continue;
    infoGetter.GetMatchedRegions(std::string(name), result);
    if (!result.empty())
      return result;
    keys.push_back(GetAffiliationKey(name));
  }

  if (auto const * affiliations = infoGetter.GetAffiliations(); affiliations && !keys.empty())
  {
    for (auto const & entry : *affiliations)
    {
      if (base::IsExist(keys, GetAffiliationKey(entry.first)))
      {
        infoGetter.GetMatchedRegions(entry.first, result);
        break;
      }
    }
  }
  return result;
}

// The areas of the states and the countries of World, which has no boundaries: the regions of their
// affiliations, like for the geocoder. The regions of a state are matched when it is asked about for the
// first time, on the thread of the query, and kept between the queries. The searches of the maps go in
// parallel and read the regions of the states which the tokens of the query name: these are matched before.
class GeocoderV2::StateRegions : public v2::StateAreas
{
public:
  using RegionIds = storage::CountryInfoGetter::RegionIdVec;

  explicit StateRegions(storage::CountryInfoGetter const & infoGetter) : m_infoGetter(infoGetter) {}

  /// The World of a query, null after it. The kept regions are of the places of one World.
  void SetWorld(v2::SearchContextFull const * world)
  {
    m_world = world;
    m_frozen = false;
    if (world && world->GetMwmId() != m_worldId)
    {
      m_states.clear();
      m_worldId = world->GetMwmId();
    }
  }

  /// No regions are matched after it: the searches of the maps read them in parallel.
  void Freeze() { m_frozen = true; }
  void Clear() { m_states.clear(); }

  RegionIds const & Get(v2::PlaceID state) const { return GetState(state).m_regions; }

  // v2::StateAreas overrides:
  m2::RectD GetRect(v2::PlaceID state) const override { return GetState(state).m_rect; }

  bool Holds(v2::PlaceID state, m2::PointD const & point) const override
  {
    return m_infoGetter.BelongsToAnyRegion(mercator::FromLatLon(point.y, point.x), Get(state));
  }

  bool Covers(v2::PlaceID state, MwmSet::MwmId const & map) const override
  {
    return m_infoGetter.BelongsToAnyRegion(map.GetInfo()->GetCountryName(), Get(state));
  }

private:
  struct State
  {
    RegionIds m_regions;
    // The [lon, lat] rect of the regions.
    m2::RectD m_rect;
  };

  State const & GetState(v2::PlaceID state) const
  {
    auto it = m_states.find(state);
    if (it == m_states.end())
    {
      CHECK(!m_frozen && m_world, (state));
      auto const id = m_world->GetNativeFeatureId(v2::Type::PLACE, state);
      it = m_states.emplace(state, State{GetAffiliation(m_world->GetFeatures(), m_infoGetter, id), {}}).first;
      m2::RectD rect;
      for (auto const region : it->second.m_regions)
        rect.Add(m_infoGetter.GetCountries()[region].m_rect);
      // A state of no known region holds no point, Holds() tells it anywhere.
      it->second.m_rect = rect.IsValid() ? mercator::ToLatLon(rect) : m2::RectD(-180.0, -90.0, 180.0, 90.0);
    }
    return it->second;
  }

  storage::CountryInfoGetter const & m_infoGetter;
  v2::SearchContextFull const * m_world = nullptr;
  /// @name Cache of the regions of the states and the countries by their place ids in the World of m_worldId,
  /// with their rect, kept between the queries, @see GetState.
  /// @{
  MwmSet::MwmId m_worldId;
  mutable std::unordered_map<v2::PlaceID, State> m_states;
  /// @}
  bool m_frozen = false;
};

TokensMap::TokensMap(v2::Tokenizer const & tokenizer, QueryParams const & params)
  : m_processor(tokenizer.GetCount())
  , m_dropped(params.GetNumTokens(), true)
{
  size_t next = 0;
  for (size_t i = 0; i < m_processor.size(); ++i)
  {
    std::vector<strings::UniString> words;
    SplitUniString(tokenizer.GetToken(i), base::MakeBackInsertFunctor(words), Delimiters());
    for (size_t begin = next; begin + words.size() <= params.GetNumTokens(); ++begin)
    {
      size_t end = begin;
      while (end < begin + words.size() && params.GetToken(end).GetOriginal() == words[end - begin])
        ++end;
      if (end != begin + words.size())
        continue;
      m_processor[i] = TokenRange(begin, end);
      std::fill(m_dropped.begin() + begin, m_dropped.begin() + end, false);
      next = end;
      break;
    }
  }
  // The words after the last token of a long query are not dropped stop words, @see v2::Tokenizer::GetCutTokens:
  // no range takes them, a result has them in its address.
  if (!tokenizer.GetCutTokens().empty())
    std::fill(m_dropped.begin() + next, m_dropped.end(), false);
}

// The range from the first token of the mask of processor tokens to its last one.
TokenRange GetRange(uint32_t tokens)
{
  return TokenRange(std::countr_zero(tokens), 32 - std::countl_zero(tokens));
}

// The mask of the processor tokens of the range.
uint32_t GetMask(TokenRange const & range)
{
  return static_cast<uint32_t>((uint64_t{1} << range.End()) - (uint64_t{1} << range.Begin()));
}

TokenRange GetRange(v2::SearchResult::Parse const & parse, TokensMap const & tokens,
                    std::initializer_list<v2::PredicateT> predicates)
{
  size_t begin = std::numeric_limits<size_t>::max();
  size_t end = 0;
  for (size_t i = 0; i < parse.size(); ++i)
  {
    auto const & range = tokens.m_processor[i];
    if (range.Empty() || std::find(predicates.begin(), predicates.end(), parse[i]) == predicates.end())
      continue;
    begin = std::min(begin, range.Begin());
    end = std::max(end, range.End());
  }
  if (begin >= end)
    return {};
  while (end < tokens.m_dropped.size() && tokens.m_dropped[end])
    ++end;
  return TokenRange(begin, end);
}

GeocoderV2::GeocoderV2(DataSource const & dataSource, storage::CountryInfoGetter const & infoGetter,
                       PreRanker & preRanker, Ranker & ranker, base::Cancellable const & cancellable)
  : m_dataSource(dataSource)
  , m_infoGetter(infoGetter)
  , m_preRanker(preRanker)
  , m_ranker(ranker)
  , m_cancellable(cancellable)
  , m_stateRegions(std::make_unique<StateRegions>(infoGetter))
{}

GeocoderV2::~GeocoderV2() = default;

void GeocoderV2::ClearCaches()
{
  m_places.clear();
  m_stateRegions->Clear();
}

void GeocoderV2::PrepareMaps(Mode mode)
{
  std::vector<std::shared_ptr<MwmInfo>> infos;
  m_dataSource.GetMwmsInfo(infos);
  for (auto const & info : infos)
  {
    if (!info->IsRegistered() || info->GetType() == MwmInfo::COASTS)
      continue;
    // The downloader looks for the maps by the places of World, @see Geocoder::ForEachCountry.
    if (mode == Mode::Downloader && info->GetType() != MwmInfo::WORLD)
      continue;

    MwmSet::MwmId const id(info);
    if (info->m_searchV2Index)
      m_maps.push_back(id);
    else if (info->GetType() == MwmInfo::COUNTRY)
      m_v1Maps.push_back(id);
    else
      m_v1World = true;
  }

  // A deterministic map order keeps ties reproducible. World goes first: the other maps borrow its places. The maps
  // with the v1 index need no order here: a query of such maps only does not sort them twice.
  auto const isWorld = [](MwmSet::MwmId const & id) { return id.GetInfo()->GetType() == MwmInfo::WORLD; };
  std::sort(m_maps.begin(), m_maps.end(), [&isWorld](MwmSet::MwmId const & a, MwmSet::MwmId const & b)
  {
    bool const aWorld = isWorld(a);
    bool const bWorld = isWorld(b);
    return aWorld != bWorld ? aWorld : a.GetInfo()->GetCountryName() < b.GetInfo()->GetCountryName();
  });
  if (!m_maps.empty() && isWorld(m_maps.front()))
  {
    auto handle = m_dataSource.GetMwmHandleById(m_maps.front());
    if (!handle.IsAlive())
    {
      m_maps.erase(m_maps.begin());
      return;
    }
    m_world = std::make_unique<Context>(m_dataSource, std::move(handle), nullptr /* world */, m_places, m_placesMutex,
                                        m_dfaCache, m_cancellable);
    // The places which any part of the query names tell where to search, "via Roma Torino" is in one of the
    // two cities, and the v1 geocoder takes them as the localities of its maps.
    m_world->m_context.m_skipAnyToken = true;
    // Like the geocoder, a state or a country of World holds the maps and the points of its affiliation.
    m_stateRegions->SetWorld(&m_world->m_context);
    m_world->m_context.m_stateAreas = m_stateRegions.get();
  }
}

// World goes before the other maps: it tells where to search, and they borrow its places.
std::vector<GeocoderV2::Candidate> GeocoderV2::SearchWorld(v2::Search::Parameters const & query,
                                                           SearchParams const & params,
                                                           Geocoder::Params const & geocoderParams, Maps & cityMaps,
                                                           Maps & regionMaps, std::vector<WorldPlace> & named)
{
  // World tells the places of the query wherever they are. All its place candidates are asked for: the ones which
  // tell where to search are chosen by an order of their own, not by the final rank, @see GetSearchPlaces. They
  // are the places of World among the results, after the first results of the other types.
  auto worldQuery = query;
  worldQuery.m_inRectOnly = false;
  worldQuery.m_maxResultsNum = std::max(query.m_maxResultsNum, v2::Search::kMaxCandidates);
  auto const & found = m_world->m_search(worldQuery);
  if (found.m_isTerminated)
    BailIfCancelled(m_cancellable);
  Items items;
  auto const add = [&](v2::Type type, auto const & results)
  {
    for (size_t i = 0; i < std::min(results.size(), query.m_maxResultsNum); ++i)
      items.emplace_back(type, &results[i]);
  };
  add(v2::Type::POI, std::get<v2::Type::POI>(found.m_results));
  add(v2::Type::STREET, std::get<v2::Type::STREET>(found.m_results));
  for (auto const * place : GetSearchPlaces(found, query.m_maxResultsNum))
    items.emplace_back(v2::Type::PLACE, place);
  auto candidates = Collect(*m_world, found, items, params, geocoderParams);

  // What the other maps borrow of World does not change from here: the name matches of the tokens, the kept
  // places of World, the best places of the query, and the regions of its states and countries.
  auto best = FindPlaceMaps(geocoderParams, candidates, cityMaps, regionMaps, named);
  auto const & places = m_places.at(m_world->m_id);
  auto const & matches = m_world->m_search.GetPlaceNameMatches();
  auto const & tokenizer = m_world->m_context.m_tokenizer;
  // A city of the best places goes with its state, which is not one of them when the cities take them all
  // ("plymouth city massachusetts pizza"): the other maps borrow the states of the tokens which hold such a city
  // too. They point at no maps.
  std::vector<v2::PlaceID> cityStates;
  for (size_t i = 0; i < tokenizer.GetCount(); ++i)
  {
    auto const * ids = matches.Find(tokenizer.GetToken(i), !tokenizer.IsPrefix(i));
    CHECK(ids, (i));
    for (auto const id : *ids)
    {
      auto const state = id.Get();
      if (!places.IsState(state) || std::binary_search(best.begin(), best.end(), state))
        continue;
      if (base::AnyOf(best, [&](v2::PlaceID city)
      { return !places.IsState(city) && m_stateRegions->Holds(state, m2::PointD(places.Get(city).m_center)); }))
        cityStates.push_back(state);
    }
  }
  best.insert(best.end(), cityStates.begin(), cityStates.end());
  base::SortUnique(best);
  // The other maps read the names of the borrowed places for the signals of the places which hold their results,
  // and their types and centers, @see SetPlace: World is read here, by its context, and is locked by nothing else.
  std::vector<v2::WorldPlaces::Borrowed> borrowed(best.size());
  auto const & world = m_world->m_context;
  for (size_t i = 0; i < best.size(); ++i)
  {
    auto feature = world.GetFeatures().GetFeatureByIndex(world.GetNativeFeatureId(v2::Type::PLACE, best[i]));
    CHECK(feature, (best[i]));
    m_borrowed.push_back({best[i], Model().GetType(*feature), feature::GetCenter(*feature)});
    borrowed[i].m_popularity = world.GetPopularity(v2::Type::PLACE, best[i]);
    world.ForEachName(v2::Type::PLACE, best[i],
                      [&names = borrowed[i].m_names](std::string const & name, v2::SearchContext::NameKind kind)
    {
      if (kind != v2::SearchContext::NameKind::Old)
        names.push_back(name);
    }, false /* aliases */);
  }
  m_worldPlaces = std::make_unique<v2::WorldPlaces>(tokenizer, matches, places, m_stateRegions.get(), std::move(best),
                                                    std::move(borrowed));
  // The words after the tokens name places of World too, which no sample takes: the country of a long address.
  std::vector<std::vector<v2::PlaceID>> cutPlaces;
  for (auto const & ids : world.GetCutMatches().m_places)
  {
    auto & named = cutPlaces.emplace_back();
    for (auto const id : ids)
    {
      named.push_back(id.Get());
      if (places.IsState(id.Get()))
        m_stateRegions->Get(id.Get());
    }
  }
  m_worldPlaces->SetCutPlaces(std::move(cutPlaces));
  v2::FinalSet::Data states;
  for (size_t i = 0; i < tokenizer.GetCount(); ++i)
  {
    m_worldPlaces->Load(tokenizer.GetToken(i), !tokenizer.IsPrefix(i), true /* states */, states);
    for (auto const state : states)
      m_stateRegions->Get(state.Get());
  }
  m_stateRegions->Freeze();

  // Distant v1 maps also need these localities if the near pass yields too few exact hits.
  if (!m_v1Maps.empty())
    FindWorldLocalities(candidates);
  // The search of the visible map takes the places in it.
  if (params.m_mode == Mode::Viewport)
  {
    base::EraseIf(candidates, [&params](Candidate const & candidate)
    { return !params.m_viewport.IsPointInside(candidate.m_info.m_center); });
  }
  FilterStreets(candidates, geocoderParams.m_pivot.Center(), params.m_filteringParams);
  return candidates;
}

// The v1 geocoder takes the localities for its maps. It searches the maps inside a locality and
// tells itself if the locality stands in for nothing found there, @see Geocoder::MatchCities.
void GeocoderV2::FindWorldLocalities(std::vector<Candidate> const & world)
{
  for (auto const & candidate : world)
  {
    auto const & info = candidate.m_info;
    // A place which is found by its postcode only is not named by the query.
    auto const & range = info.InnermostTokenRange();
    if (!IsLocality(info.m_type) || range.Empty() || range == info.m_postcodeRange)
      continue;
    m_worldLocalities.push_back({candidate.m_id, info.m_type, range, info.m_exactMatch});
  }
}

// V1's order of the maps: World, the map of the pivot, the others by the distance to the pivot,
// @see Geocoder::OrderCountries.
void GeocoderV2::OrderMaps(m2::PointD const & center)
{
  auto const centerMap = m_infoGetter.GetRegionCountryId(center);

  std::vector<std::pair<double, size_t>> order;
  for (size_t i = 0; i < m_maps.size(); ++i)
  {
    auto const & info = m_maps[i].GetInfo();
    auto const & rect = info->m_bordersRect;
    double score = info->GetCountryName() == centerMap ? -4.0 : mercator::DistanceOnEarth(center, rect.Center());
    if (rect.IsPointInside(center))
      score = std::min(score, 0.0);
    if (info->GetType() == MwmInfo::WORLD)
      score = -6.0;
    order.emplace_back(score, i);
  }
  std::stable_sort(order.begin(), order.end(), base::LessBy(&std::pair<double, size_t>::first));

  std::vector<MwmSet::MwmId> maps;
  for (auto const & [score, i] : order)
    maps.push_back(m_maps[i]);
  m_maps = std::move(maps);
}

// The maps of the postcode points which a part of the query names, like the maps of a place of World: "Nero G4 9HS"
// is in Glasgow, whose map is not near the viewport and which no place of World names. The postcode is the tokens of
// a part of the query in a row, @see Processor::SearchPostcode. Only a full postcode of tokens of letters and digits,
// the UK one, tells its area so: a number is a house number more often, and its postcode goes with the name of its
// place; "G4" is a wide district.
void GeocoderV2::AddPostcodeMaps(QueryParams const & params, Maps & maps) const
{
  size_t constexpr kMaxPostcodeTokens = 3;
  size_t constexpr kMinPostcodeSymbols = 5;
  std::vector<strings::UniString> postcodes;
  size_t const count = params.GetNumTokens();
  for (size_t first = 0; first < count; ++first)
  {
    std::string postcode;
    size_t symbols = 0;
    for (size_t last = first; last < count && last < first + kMaxPostcodeTokens; ++last)
    {
      auto const & token = params.GetToken(last).GetOriginal();
      auto const digits = std::count_if(token.begin(), token.end(), [](auto c) { return strings::IsASCIIDigit(c); });
      if (digits == 0 || digits == static_cast<std::ptrdiff_t>(token.size()))
        break;
      if (last > first)
        postcode += ' ';
      postcode += strings::ToUtf8(token);
      symbols += token.size();
      if (symbols >= kMinPostcodeSymbols && LooksLikePostcode(postcode, params.IsPrefixToken(last)))
        postcodes.push_back(NormalizeAndSimplifyString(postcode));
    }
  }
  if (postcodes.empty())
    return;

  std::vector<m2::PointD> points;
  for (auto const & id : m_maps)
  {
    // World is open by its context: no other handle of it is locked.
    bool const world = m_world && id == m_world->m_id;
    auto const own = world ? MwmSet::MwmHandle() : m_dataSource.GetMwmHandleById(id);
    auto const & handle = world ? m_world->m_context.GetFeatures().GetHandle() : own;
    if (!handle.IsAlive() || !handle.GetValue()->m_cont.IsExist(POSTCODE_POINTS_FILE_TAG))
      continue;
    PostcodePoints const postcodePoints(*handle.GetValue());
    std::vector<m2::PointD> found;
    for (auto const & postcode : postcodes)
    {
      postcodePoints.Get(postcode, found);
      points.insert(points.end(), found.begin(), found.end());
    }
  }
  for (auto const & point : points)
  {
    auto const country = m_infoGetter.GetRegionCountryId(point);
    auto const it = std::find_if(m_maps.begin(), m_maps.end(),
                                 [&country](auto const & id) { return id.GetInfo()->GetCountryName() == country; });
    if (it != m_maps.end())
      maps.insert(*it);
  }
}

std::vector<v2::PlaceID> GeocoderV2::FindPlaceMaps(QueryParams const & params, std::vector<Candidate> const & places,
                                                   Maps & cityMaps, Maps & regionMaps,
                                                   std::vector<WorldPlace> & named) const
{
  // The first places of World in the order which tells where to search, @see GetSearchPlaces: the other places of
  // a name of hundreds, like "San", point at the maps of junk. Its other results, like the islands and the
  // airports, point at nothing.
  size_t constexpr kMaxPlaces = 10;
  std::vector<v2::PlaceID> best;
  auto const & loader = m_world->m_context.GetFeatures();
  for (auto const & candidate : places)
  {
    if (best.size() == kMaxPlaces)
      break;
    auto const type = candidate.m_info.m_type;
    bool const city = type == Model::TYPE_CITY || type == Model::TYPE_VILLAGE;
    if (!city && type != Model::TYPE_STATE && type != Model::TYPE_COUNTRY)
      continue;
    auto const id = m_world->m_context.GetLocalFeatureId(v2::Type::PLACE, candidate.m_id.m_index);
    WorldPlace place{candidate.m_id, type, candidate.m_info.InnermostTokenRange(), {}, {}, {}};
    // A place which a part of an address names by chance points at no map, the other maps borrow it only: the one of
    // numbers only, like a locality of the v1 geocoder (@see LocalityScorer), and the one of a token which names it
    // neither by a whole name nor by the start of one without typos. "7" is a word of "Tomsk-7", the old name of
    // Seversk, "Block" is Płock with a typo, and "State" is a word of "United States", whose hundreds of maps take
    // minutes.
    auto const & range = place.m_range;
    auto const & signals = candidate.m_signals;
    bool const byName = signals.m_errors.GetTypos() == 0 &&
                        (signals.m_fullName != v2::FullName::No || signals.m_nameStart != v2::NameStart::No);
    bool const points = range.Empty() || (!params.IsNumberTokens(range) && (range.Size() > 1 || byName));
    if (city)
    {
      // World has the node of a place only: the circle of its population.
      auto feature = loader.GetFeatureByIndex(candidate.m_id.m_index);
      CHECK(feature, (candidate.m_id));
      place.m_center = feature::GetCenter(*feature);
      place.m_rect = mercator::RectByCenterXYAndSizeInMeters(
          place.m_center, ftypes::GetRadiusByPopulation(ftypes::GetPopulation(*feature)));
      for (auto const * maps : {&m_maps, &m_v1Maps})
        for (auto const & map : *maps)
          if (points && map.GetInfo()->GetType() == MwmInfo::COUNTRY &&
              map.GetInfo()->m_bordersRect.IsIntersect(place.m_rect))
            cityMaps.insert(map);
    }
    else
    {
      place.m_regions = m_stateRegions->Get(id);
      for (auto const * maps : {&m_maps, &m_v1Maps})
        for (auto const & map : *maps)
          if (points && map.GetInfo()->GetType() == MwmInfo::COUNTRY && m_stateRegions->Covers(id, map))
            regionMaps.insert(map);
    }
    best.push_back(id);
    if (!place.m_range.Empty())
      named.push_back(std::move(place));
  }
  std::sort(best.begin(), best.end());
  return best;
}

std::vector<GeocoderV2::Candidate> GeocoderV2::Collect(Context & context, std::vector<v2::Search *> const & helpers,
                                                       v2::Search::Parameters const & query,
                                                       SearchParams const & params,
                                                       Geocoder::Params const & geocoderParams)
{
  auto const & found = context.m_search(
      query, helpers, [this](size_t count, std::function<void(size_t)> const & fn) { RunLanes(count, fn); });
  if (found.m_isTerminated)
    BailIfCancelled(m_cancellable);

  Items items;
  v2::SearchResult::Iterator it(found);
  while (!it.IsEnd())
  {
    auto const & item = it.Next();
    items.emplace_back(it.m_type, &item);
  }
  return Collect(context, found, items, params, geocoderParams);
}

std::vector<GeocoderV2::Candidate> GeocoderV2::Collect(Context & context, v2::SearchResult const & found,
                                                       Items const & items, SearchParams const & params,
                                                       Geocoder::Params const & geocoderParams)
{
  using Predicate = v2::PredicateT;
  auto const & ctx = context.m_context;
  TokensMap const tokens(ctx.m_tokenizer, geocoderParams);

  auto const & loader = ctx.GetFeatures();
  std::vector<Candidate> candidates;
  for (auto const & [type, ptr] : items)
  {
    auto const & item = *ptr;
    // The ranges of the tokens are the ones of the match which gives the final rank of the result, @see
    // v2::SearchResult::PreResult::Match.
    auto const & parse = found.GetParse(item);
    auto const nativeId = ctx.GetNativeFeatureId(type, item.m_id);
    auto feature = loader.GetFeatureByIndex(nativeId);
    CHECK(feature, (context.m_id, nativeId));

    // A categorial request takes the features of the categories which the whole query names. It is the request of a
    // category of the UI only: a typed cuisine, a categorial request of the v1 geocoder too (@see
    // QueryParams::IsCategorialRequest), is matched by its categories and by the names here, like any query.
    if (params.m_categorialRequest && !HasPreferredType(*feature, geocoderParams.m_preferredTypes))
      continue;

    TokenRange range;
    switch (type)
    {
    case v2::Type::POI: range = GetRange(parse, tokens, {Predicate::POI, Predicate::CATEGORY, Predicate::HOUSE}); break;
    case v2::Type::STREET: range = GetRange(parse, tokens, {Predicate::STREET}); break;
    case v2::Type::PLACE: range = GetRange(parse, tokens, {Predicate::PLACE, Predicate::STATE}); break;
    }
    // A result found by its postcode only.
    if (range.Empty())
      range = GetRange(parse, tokens, {Predicate::POSTCODE});

    // The signals of search v2 tell the match; the info tells it to the v1 pre-ranker and ranker.
    auto const & signals = item.m_signals;
    PreRankingInfo info(Model().GetType(*feature), range);
    info.m_center = mercator::FromLatLon(item.m_center.y, item.m_center.x);
    info.m_centerLoaded = true;
    info.m_postcodeRange = GetRange(parse, tokens, {Predicate::POSTCODE});
    // A left out token which is not a word of the query does not make the interpretation partial.
    info.m_allTokensUsed = std::any_of(item.m_readings.begin(), item.m_readings.begin() + item.m_readingsCount,
                                       [](auto const & r) { return r.m_unconsumed == 0; });

    auto const streetRange = GetRange(parse, tokens, {Predicate::STREET});
    auto onStreet = Candidate::OnStreet::ByAddress;
    if (type == v2::Type::POI && !streetRange.Empty())
    {
      // The street of the address when the query names it, else the nearest of the named ones.
      auto const & streets = context.m_search.GetParseStreets(parse);
      auto street = ctx.GetPoiStreet(item.m_id);
      if (!v2::idset::Find(streets, street))
      {
        // The house of another street around the corner is not the one of the query, and a house near the street
        // which tells none is, by its whole number only: "10 46004" of a wrong postcode is no "10" around.
        if (base::IsExist(parse, Predicate::HOUSE))
        {
          bool const whole = street == v2::kInvalidStreetID && signals.m_errors.GetStructural() < v2::hn::kPartMatch;
          onStreet = whole ? Candidate::OnStreet::Around : Candidate::OnStreet::Apart;
        }
        street = v2::kInvalidStreetID;
        double distance = std::numeric_limits<double>::max();
        for (auto const id : streets)
        {
          auto const d = ctx.GetStreetDistance(id.Get(), item.m_center);
          if (d < distance)
          {
            distance = d;
            street = id.Get();
          }
        }
      }
      if (street != v2::kInvalidStreetID)
      {
        info.m_tokenRanges[Model::TYPE_STREET] = streetRange;
        info.m_geoParts.m_street = ctx.GetNativeFeatureId(v2::Type::STREET, street);
      }
    }

    auto const placeRange = GetRange(parse, tokens, {Predicate::PLACE});
    std::optional<m2::PointD> cityCenter;
    if (type != v2::Type::PLACE && !placeRange.Empty())
      cityCenter = SetPlace(context, item, parse, placeRange, info);

    // Like the geocoder, a match without typos. The errors of a match also count its place which holds it by
    // the geometry only and an interpretation of its house number: these are no typos, @see v2::idset::Errors.
    info.m_exactMatch = signals.m_errors.GetTypos() == 0;

    Candidate candidate(FeatureID(context.m_id, nativeId), info, signals, item.m_relevance);
    candidate.m_onStreet = onStreet;
    if (cityCenter)
      candidate.m_cityCenter = *cityCenter;
    // Like the relaxed results of the geocoder, a street or a place stands in for an address which is not
    // found, and a house for the one of another postcode; the other POIs are not found by a part of the query, and
    // nothing by stop words, articles and street types alone.
    bool stopWords = true;
    for (size_t i = 0; i < parse.size(); ++i)
    {
      if (parse[i] == Predicate::COUNT)
        continue;
      auto const & token = ctx.m_tokenizer.GetToken(i);
      stopWords =
          stopWords && (ctx.m_settings.IsStopWord(token) || ctx.m_settings.IsArticle(token) || IsStreetSynonym(token));
    }
    candidate.m_withoutPostcode = item.m_withoutPostcode;
    candidate.m_withoutBuilding = item.m_withoutBuilding;
    candidate.m_info.m_isNearbyHouse = candidate.IsHouseNeighbour() || candidate.m_withoutBuilding;
    // The houses of the nearest numbers stand in for the one of a missing number.
    candidate.m_fallback = (type != v2::Type::POI && !stopWords) || candidate.IsHouseNeighbour() ||
                           (candidate.m_withoutPostcode && candidate.UsesStreet());
    candidate.m_numberCompletion = parse.back() == Predicate::HOUSE && ctx.m_tokenizer.IsPrefix(parse.size() - 1) &&
                                   !signals.m_exactHouseNumber && signals.m_errors.GetStructural() == 0;
    candidate.m_readings.emplace_back(GetReading(parse), signals.m_unconsumed);
    for (uint8_t k = 0; k < item.m_readingsCount; ++k)
    {
      auto const & reading = item.m_readings[k];
      if (reading.m_parse != item.m_parse)
        candidate.m_readings.emplace_back(GetReading(found.m_parses[reading.m_parse]), reading.m_unconsumed);
      candidate.m_exact = candidate.m_exact || (reading.m_unconsumed == 0 && reading.m_exact);
    }
    // The names which the choice of the results needs when the map is not open any more.
    if (type == v2::Type::STREET)
      candidate.m_streetName = feature->GetDefaultName();
    else if (info.m_allTokensUsed && info.m_geoParts.m_street != IntersectionResult::kInvalidId)
    {
      auto street = loader.GetFeatureByIndex(info.m_geoParts.m_street);
      CHECK(street, (context.m_id, info.m_geoParts.m_street));
      candidate.m_streetName = street->GetDefaultName();
    }
    if (type == v2::Type::POI)
    {
      for (size_t i = 0; i < parse.size(); ++i)
        if (parse[i] == Predicate::POI || parse[i] == Predicate::CATEGORY)
          candidate.m_ownTokens |= GetMask(tokens.m_processor[i]);
    }
#ifdef SEARCH_DBG_PRINT
    candidate.m_name = item.m_name;
    candidate.m_parse = ToString(parse);
#endif
    candidates.push_back(std::move(candidate));
  }
  return candidates;
}

// The nearest of the places which the query names, of this map or borrowed from World.
std::optional<m2::PointD> GeocoderV2::SetPlace(Context & context, v2::SearchResult::Item const & item,
                                               v2::SearchResult::Parse const & parse, TokenRange const & range,
                                               PreRankingInfo & info)
{
  auto const & [own, borrowed] = context.m_search.GetParsePlaces(parse);
  std::optional<FeatureID> place;
  BorrowedPlace const * borrowedPlace = nullptr;
  double distance = std::numeric_limits<double>::max();
  auto const nearest = [&](Context const & owner, v2::PlaceID id, m2::PointD const & center)
  {
    auto const d = item.m_center.SquaredLength(center);
    if (d >= distance)
      return false;
    distance = d;
    place = FeatureID(owner.m_id, owner.m_context.GetNativeFeatureId(v2::Type::PLACE, id));
    return true;
  };
  for (auto const id : own)
    nearest(context, id.Get(), context.m_context.GetCenter(v2::Type::PLACE, id.Get()));
  // The maps are searched in parallel: World tells its places without its context.
  if (m_world && &context != m_world.get())
  {
    for (auto const id : borrowed)
    {
      if (!nearest(*m_world, id.Get(), m_worldPlaces->GetCenter(id.Get())))
        continue;
      auto const it = std::lower_bound(m_borrowed.begin(), m_borrowed.end(), id.Get(),
                                       [](BorrowedPlace const & p, v2::PlaceID i) { return p.m_id < i; });
      CHECK(it != m_borrowed.end() && it->m_id == id.Get(), (id.Get()));
      borrowedPlace = &*it;
    }
  }
  if (!place)
    return {};

  // A place of this map is read by the handle of the context, and a borrowed one is not read: the map of a place
  // is not locked again.
  auto type = Model::TYPE_COUNT;
  m2::PointD center;
  if (borrowedPlace)
  {
    type = borrowedPlace->m_type;
    center = borrowedPlace->m_center;
  }
  else
  {
    auto feature = context.m_context.GetFeatures().GetFeatureByIndex(place->m_index);
    CHECK(feature, (*place));
    type = Model().GetType(*feature);
    center = feature::GetCenter(*feature);
  }
  if (type == Model::TYPE_SUBURB && place->m_mwmId == context.m_id)
  {
    info.m_tokenRanges[type] = range;
    info.m_geoParts.m_suburb = place->m_index;
  }
  else if (type == Model::TYPE_CITY || type == Model::TYPE_VILLAGE)
  {
    info.m_tokenRanges[type] = range;
    info.m_cityId = *place;
    return center;
  }
  return {};
}

// Like the street predictions of the geocoder: the nearest streets to the pivot or to the matched city,
// at least m_maxStreetsCount of them and all inside m_streetSearchRadiusM, @see CentersFilter::ProcessStreets.
void GeocoderV2::FilterStreets(std::vector<Candidate> & candidates, m2::PointD const & pivot,
                               RecommendedFilteringParams const & filtering)
{
  // A street of a city with its distance to the center of the city, or to the pivot without a city.
  struct Street
  {
    double m_distance;
    size_t m_index;
    m2::PointD m_center;
  };
  struct City
  {
    m2::PointD m_center;
    std::vector<Street> m_streets;
  };
  std::map<FeatureID, City> cities;
  for (size_t i = 0; i < candidates.size(); ++i)
  {
    auto const & candidate = candidates[i];
    if (candidate.m_info.m_type != Model::TYPE_STREET)
      continue;

    auto const & cityId = candidate.m_info.m_cityId;
    auto const [it, added] = cities.try_emplace(cityId);
    auto & city = it->second;
    if (added)
      city.m_center = cityId.IsValid() ? candidate.m_cityCenter : pivot;
    // The center of a candidate is the one of its street.
    auto const & center = candidate.m_info.m_center;
    city.m_streets.push_back({center.Length(city.m_center), i, center});
  }

  if (cities.empty())
    return;
  std::vector<bool> keep(candidates.size(), true);
  for (auto & [cityId, city] : cities)
  {
    auto & streets = city.m_streets;
    std::sort(streets.begin(), streets.end(), [](Street const & l, Street const & r)
    { return std::tie(l.m_distance, l.m_index) < std::tie(r.m_distance, r.m_index); });
    // The nearest streets and every other one in the rect: the order is by the distance, and a street in a corner
    // of the rect is farther than a street out of its side.
    auto const rect = mercator::RectByCenterXYAndSizeInMeters(city.m_center, filtering.m_streetSearchRadiusM);
    for (size_t i = filtering.m_maxStreetsCount; i < streets.size(); ++i)
      if (!rect.IsPointInside(streets[i].m_center))
        keep[streets[i].m_index] = false;
  }

  std::vector<Candidate> kept;
  for (size_t i = 0; i < candidates.size(); ++i)
    if (keep[i])
      kept.push_back(std::move(candidates[i]));
  candidates.swap(kept);
}

// The index of a map does not know the features of the editor. A created feature, and a modified one which
// the index does not find, is a result when every token of the query takes it, is of its address or is of a place
// of World which holds it: "wifi bar quahog", "compass harbour road", "compass 12345". A candidate of a modified
// feature stays when the tokens which name it still do.
void GeocoderV2::AddEdited(Context const & context, EditedQuery const & edited, SearchParams const & params,
                           Geocoder::Params const & geocoderParams, std::vector<Candidate> & candidates)
{
  auto const & id = context.m_id;
  auto const & editor = osm::Editor::Instance();
  auto const modified = editor.GetFeaturesByStatus(id, FeatureStatus::Modified);
  auto const created = editor.GetFeaturesByStatus(id, FeatureStatus::Created);
  if (modified.empty() && created.empty())
    return;

  auto const & loader = context.m_context.GetFeatures();
  TokensMap const tokens(context.m_context.m_tokenizer, geocoderParams);
  size_t const count = geocoderParams.GetNumTokens();
  uint32_t const all = static_cast<uint32_t>((uint64_t{1} << count) - 1);
  for (auto const * features : {&modified, &created})
  {
    for (auto const index : *features)
    {
      FeatureID const featureId(id, index);
      // A feature of a removed map or with a broken edit is skipped, like in the retrieval of the v1 index.
      auto const emo = editor.GetEditedFeature(featureId);
      auto feature = emo ? loader.GetFeatureByIndex(index) : nullptr;
      if (!feature)
        continue;

      // A categorial request takes the features of the categories which the whole query names. The types of the
      // tokens of a cuisine are all the eating types, @see Processor::SetQuery: like the cuisine filter of the
      // geocoder, a type takes the feature of one of the cuisines only.
      bool const cuisine =
          geocoderParams.m_cuisineTypes.empty() || HasPreferredType(*feature, geocoderParams.m_cuisineTypes);
      uint32_t names = 0;
      uint32_t types = 0;
      bool exact = true;
      if (params.m_categorialRequest)
      {
        if (cuisine && HasPreferredType(*feature, geocoderParams.m_preferredTypes))
          types = all;
      }
      else
      {
        for (size_t i = 0; i < count; ++i)
        {
          auto const byName = edited.MatchName(*emo, i);
          auto const byType = (byName.first || !cuisine) ? std::pair{false, false} : edited.MatchType(*emo, i);
          if (!byName.first && !byType.first)
            continue;
          (byName.first ? names : types) |= uint32_t{1} << i;
          exact = exact && (byName.second || byType.second);
        }
      }
      uint32_t const own = names | types;

      // The index has the postcode of the feature before the edit. A house is found without its postcode anyway.
      auto const hasOldPostcode = [&](Candidate const & candidate)
      {
        uint32_t const postcode = GetMask(candidate.m_info.m_postcodeRange);
        return candidate.m_ownTokens != 0 && postcode != 0 &&
               (postcode & ~edited.MatchPostcode(emo->GetPostcode(), postcode)) != 0 &&
               loader.GetOriginalFeatureByIndex(index)->GetMetadata(feature::Metadata::FMD_POSTCODE) !=
                   emo->GetPostcode();
      };
      // The index has the names and the types of the feature before the edit: its candidate stays when the
      // tokens which name it still do, and a complete one is the result.
      bool complete = false;
      base::EraseIf(candidates, [&](Candidate const & candidate)
      {
        if (candidate.m_id != featureId)
          return false;
        if ((candidate.m_ownTokens & ~own) != 0 || hasOldPostcode(candidate))
          return true;
        complete = complete || candidate.IsComplete();
        return false;
      });
      auto const center = feature::GetCenter(*feature);
      if (complete || own == 0 || (params.m_mode == Mode::Viewport && !params.m_viewport.IsPointInside(center)))
        continue;

      // The other tokens are the address of the feature, and a place of World which holds it takes the rest.
      auto const & ctx = context.m_context;
      EditedQuery::Address address;
      if (own != all)
      {
        std::string editorStreet;
        UNUSED_VALUE(editor.GetEditedFeatureStreet(featureId, editorStreet));
        auto const ll = mercator::ToLatLon(center);
        address = edited.MatchAddress(ctx, editorStreet, emo->GetPostcode(), {ll.m_lon, ll.m_lat}, all & ~own);
        exact = exact && address.m_exact;
      }
      uint32_t const rest = all & ~own & ~address.m_street & ~address.m_postcode;
      WorldPlace const * place = nullptr;
      if (rest != 0)
      {
        for (auto const & named : edited.m_places)
        {
          if ((rest & ~GetMask(named.m_range)) == 0 && named.Holds(m_infoGetter, center))
          {
            place = &named;
            break;
          }
        }
        if (!place)
          continue;
      }
      // The feature is a complete result now, not a partial one of the index.
      base::EraseIf(candidates, [&featureId](Candidate const & candidate) { return candidate.m_id == featureId; });

      PreRankingInfo info(Model().GetType(*feature), GetRange(own));
      info.m_center = center;
      info.m_centerLoaded = true;
      info.m_allTokensUsed = true;
      info.m_exactMatch = exact;
      if (place && (place->m_type == Model::TYPE_CITY || place->m_type == Model::TYPE_VILLAGE))
      {
        info.m_tokenRanges[place->m_type] = place->m_range;
        info.m_cityId = place->m_id;
      }
      if (address.m_street != 0)
      {
        info.m_tokenRanges[Model::TYPE_STREET] = GetRange(address.m_street);
        info.m_geoParts.m_street = address.m_streetId;
      }
      if (address.m_postcode != 0)
        info.m_postcodeRange = GetRange(address.m_postcode);
      // The tokens of such a feature are matched by the processor, not by search v2: its match as a parse of the
      // tokens of search v2, with the signals which an indexed POI gets of such a parse.
      v2::SearchResult::Parse parse(ctx.m_tokenizer.GetCount(), v2::PredicateT::COUNT);
      v2::Tokenizer::TokensMask categories = 0;
      v2::Tokenizer::TokensMask named = 0;
      for (size_t i = 0; i < parse.size(); ++i)
      {
        uint32_t const token = GetMask(tokens.m_processor[i]);
        if (token == 0)
          continue;
        if ((token & ~names) == 0)
        {
          parse[i] = v2::PredicateT::POI;
          named |= v2::Tokenizer::TokensMask{1} << i;
        }
        else if ((token & ~own) == 0)
        {
          parse[i] = v2::PredicateT::CATEGORY;
          categories |= v2::Tokenizer::TokensMask{1} << i;
        }
        else if ((token & ~address.m_street) == 0)
        {
          parse[i] = v2::PredicateT::STREET;
        }
        else if ((token & ~address.m_postcode) == 0)
        {
          parse[i] = v2::PredicateT::POSTCODE;
        }
        else if (place && (token & ~GetMask(place->m_range)) == 0)
        {
          parse[i] = v2::PredicateT::PLACE;
        }
      }
      feature::TypesHolder const featureTypes(*feature);
      auto const nameTokens = std::popcount(named);

      v2::RankingSignals signals;
      context.m_search.SetReadingSignals(v2::Type::POI, parse, signals);
      signals.m_errors = v2::idset::Errors(exact ? 0 : 1);
      signals.m_population = feature->GetRank();
      signals.m_viewportDistance = static_cast<float>(mercator::DistanceOnEarth(center, params.m_viewport.Center()));
      signals.m_viewportRadius =
          static_cast<float>(mercator::DistanceOnEarth(params.m_viewport.Center(), params.m_viewport.RightTop()));
      if (params.m_position)
      {
        signals.m_hasPosition = true;
        signals.m_positionDistance = static_cast<float>(mercator::DistanceOnEarth(center, *params.m_position));
      }
      signals.m_matchedTokens = static_cast<uint8_t>(nameTokens);
      // Every token names the feature, its address or a place which holds it, else it is no candidate: the whole
      // query is in its string when no token has a typo, @see v2::RankingSignals::m_queryInResult.
      signals.m_queryInResult = exact;
      signals.m_fullName = GetFullName(ctx, parse, *feature);
      signals.m_queryInName = GetQueryInName(ctx, parse, *feature);
      signals.m_nameStart = GetNameStart(ctx.m_tokenizer, named, *feature);
      signals.m_auxiliary = types == 0 && v2::IsAuxiliaryPoi(featureTypes);
      if (categories != 0)
      {
        auto const match = context.m_search.GetCategoryContext().GetNameMatch(featureTypes, ctx.m_tokenizer, categories,
                                                                              ctx.m_settings);
        signals.m_categoryPart.Add(match.m_matched, match.m_words);
      }
      if (named != 0)
      {
        v2::SearchResult::NamePart best;
        feature->ForEachName([&](int8_t lang, std::string_view name)
        {
          if (StringUtf8Multilang::IsAltOrOldName(lang))
            return base::ControlFlow::Continue;
          auto const part = v2::SearchResult::GetNamePart(ctx, v2::Type::POI, std::string(name), named);
          if (best.m_words == 0 || part.IsBetter(best))
            best = part;
          return base::ControlFlow::Continue;
        });
        signals.m_namePart.Add(best.m_matched, best.m_words);
      }

      auto & candidate = candidates.emplace_back(featureId, info, signals, signals.GetScore());
      if (info.m_cityId.IsValid())
        candidate.m_cityCenter = place->m_center;
      candidate.m_ownTokens = own;
      if (address.m_street != 0)
        candidate.m_streetName = address.m_streetName;
      candidate.m_readings.emplace_back(GetReading(parse), signals.m_unconsumed);
      candidate.m_exact = signals.m_unconsumed == 0 && exact;
#ifdef SEARCH_DBG_PRINT
      candidate.m_name = emo->GetDefaultName();
      candidate.m_parse = "edited";
#endif
    }
  }
}

std::vector<GeocoderV2::Candidate> GeocoderV2::SearchMap(MwmSet::MwmId const & id, v2::Search::Parameters const & query,
                                                         SearchParams const & params,
                                                         Geocoder::Params const & geocoderParams,
                                                         EditedQuery const & edited, size_t lanes)
{
  // The query waits for the searches which it has started, also when it is cancelled, @see Go: a cancelled one does
  // not open the rest of its maps, like the far ones of a typed query which a new one has replaced.
  BailIfCancelled(m_cancellable);
  // The map is open while it is searched; it may be deregistered since the query started. Its contexts keep the
  // only handles of it, one a lane: every handle is one more value of the map with its files and readers, so what
  // the search reads of the map goes by the contexts, @see v2::SearchContextFull::GetFeatures.
  auto handle = m_dataSource.GetMwmHandleById(id);
  if (!handle.IsAlive())
    return {};

  Context context(m_dataSource, std::move(handle), m_worldPlaces.get(), m_places, m_placesMutex, m_dfaCache,
                  m_cancellable);
  // The other lanes of the search have their own contexts of the map. They are made after the first one, which
  // keeps the places of the map for them.
  std::vector<std::unique_ptr<Context>> helpers;
  std::vector<v2::Search *> searches;
  for (size_t i = 1; i < lanes; ++i)
  {
    auto helper = m_dataSource.GetMwmHandleById(id);
    // No value for one more lane, like without a free file.
    if (!helper.IsAlive())
      break;
    helpers.push_back(std::make_unique<Context>(m_dataSource, std::move(helper), m_worldPlaces.get(), m_places,
                                                m_placesMutex, m_dfaCache, m_cancellable));
    searches.push_back(&helpers.back()->m_search);
  }
  auto candidates = Collect(context, searches, query, params, geocoderParams);
  AddEdited(context, edited, params, geocoderParams, candidates);
  FilterStreets(candidates, geocoderParams.m_pivot.Center(), params.m_filteringParams);
  return candidates;
}

void GeocoderV2::MakeWorkers()
{
  if (m_workers)
    return;
  m_workers = std::make_unique<base::DelayedThreadPool>(GetWorkersCount(), base::DelayedThreadPool::Exit::ExecPending);
}

size_t GeocoderV2::GetWorkersCount()
{
  return std::clamp<size_t>(std::thread::hardware_concurrency(), 2, kMaxWorkers);
}

void GeocoderV2::RunLanes(size_t count, std::function<void(size_t)> const & fn)
{
  std::vector<std::future<void>> lanes;
  for (size_t i = 1; i < count; ++i)
  {
    auto task = std::make_shared<std::packaged_task<void()>>([&fn, i] { fn(i); });
    lanes.push_back(task->get_future());
    if (!m_workers->Push([task] { (*task)(); }).m_isSuccess)
      (*task)();
  }
  // The lanes read the data of the caller: all of them end before an error of one of them goes on.
  std::exception_ptr error;
  try
  {
    fn(0);
  }
  catch (...)
  {
    error = std::current_exception();
  }
  for (auto & lane : lanes)
  {
    try
    {
      lane.get();
    }
    catch (...)
    {
      if (!error)
        error = std::current_exception();
    }
  }
  if (error)
    std::rethrow_exception(error);
}

void GeocoderV2::Emit(MapCandidates const & candidates, std::vector<size_t> const & maps,
                      std::function<bool(Candidate const &)> const & filter, bool coreOrder)
{
  // The maps go in their order, which breaks the ties.
  std::vector<Candidate const *> emitted;
  for (auto const map : maps)
  {
    for (auto const & candidate : candidates[map])
    {
      if (!filter(candidate))
        continue;
#ifdef SEARCH_DBG_PRINT
      LOG(LINFO, ("GeocoderV2 emit:", candidate.m_id, candidate.m_name, "complete:", candidate.IsComplete(),
                  "parse:", candidate.m_parse, candidate.m_signals, candidate.m_info));
#endif
      emitted.push_back(&candidate);
    }
  }
  if (emitted.empty())
    return;

  // The maps go in their order for the results of the same rank.
  if (coreOrder)
  {
    std::stable_sort(emitted.begin(), emitted.end(),
                     [](Candidate const * a, Candidate const * b) { return a->m_score > b->m_score; });
  }

  std::vector<Ranker::OrderedResult> results;
  for (auto const * candidate : emitted)
  {
    ResultTracer::Provenance provenance;
    if (!candidate->IsComplete())
      provenance.push_back(ResultTracer::Branch::Relaxed);
    if (!coreOrder)
    {
      m_preRanker.Emplace(candidate->m_id, candidate->m_info, provenance);
      continue;
    }
    results.push_back({PreRankerResult(candidate->m_id, candidate->m_info, provenance)});
#ifdef SEARCH_DBG_INFO
    results.back().m_signals = candidate->m_signals;
#endif
  }

  if (coreOrder)
  {
    m_ranker.EmitInOrder(results);
    // The results of the order of search v2 go by no pre-ranker: the shown ones are the found results of the soft
    // deadline, @see SearchCancellable.
    m_cancellable.SetHasResults(true);
    return;
  }
  // The v1 geocoder publishes the candidates of the maps of both indexes together, with the batches of its maps.
  if (!m_hasV1Maps)
    m_preRanker.UpdateResults(false /* lastUpdate */);
  UpdateHasResults();
}

void GeocoderV2::UpdateHasResults()
{
  m_cancellable.SetHasResults(m_preRanker.Size() != 0 || m_preRanker.NumSentResults() != 0);
}

// The v2 search of every map gives the candidates; the processor ranks them and makes the results.
void GeocoderV2::Go(SearchParams const & params, Geocoder::Params const & geocoderParams,
                    std::string const & deviceLocale)
{
  SCOPE_GUARD(releaseMaps, [this]
  {
    m_worldPlaces.reset();
    m_borrowed.clear();
    m_stateRegions->SetWorld(nullptr);
    m_world.reset();
    m_maps.clear();
    m_v1Maps.clear();
    m_v1World = false;
    m_hasV1Maps = false;
  });
  m_worldLocalities.clear();
  m_needV1Geocoder = true;
  UpdateHasResults();
  // A query without words, like "-" or "#", finds no feature, like in the v1 geocoder: no map is opened for it.
  if (geocoderParams.IsEmpty())
    return;
  PrepareMaps(params.m_mode);
  if (m_maps.empty())
    return;

  // The position of the user in the viewport, else its center, like the geocoder.
  auto const pivot = mercator::ToLatLon(geocoderParams.m_pivot.Center());
  v2::Search::Parameters query;
  query.m_rect = mercator::ToLatLon(params.m_viewport);
  query.m_pivot = m2::PointD(pivot.m_lon, pivot.m_lat);
  if (params.m_position)
  {
    auto const position = mercator::ToLatLon(*params.m_position);
    query.m_position = m2::PointD(position.m_lon, position.m_lat);
  }
  query.m_query = params.m_query;
  query.m_language = params.m_inputLocale;
  query.m_deviceLanguage = deviceLocale;
  query.m_maxResultsNum = params.m_maxNumResults;
  // The search of the visible map takes the results in it only: the ones around it do not take their places
  // among the best of a map, and a complete one of them does not hide the partial ones in the viewport.
  bool const viewportSearch = params.m_mode == Mode::Viewport;
  query.m_inRectOnly = viewportSearch;
  if (params.m_categorialRequest)
    query.m_poiTypes = geocoderParams.m_preferredTypes;

  LOG(LDEBUG, ("GeocoderV2 query:", params.m_query, "locale:", params.m_inputLocale, "mode:", params.m_mode,
               "categorial:", params.m_categorialRequest));

  OrderMaps(geocoderParams.m_pivot.Center());
  // A map which intersects the rect around the viewport or the one around the position is near.
  buffer_vector<m2::RectD, 2> nearRects{GetNearRect(params.m_viewport)};
  if (params.m_position)
    nearRects.push_back(mercator::RectByCenterXYAndSizeInMeters(*params.m_position, kNearMapsDistanceM));
  auto const isNear = [&nearRects](m2::RectD const & rect)
  { return base::AnyOf(nearRects, [&rect](m2::RectD const & nearRect) { return nearRect.IsIntersect(rect); }); };
  // A near map with the v1 index takes part in the query.
  m_hasV1Maps = base::AnyOf(m_v1Maps, [&](MwmSet::MwmId const & id)
  {
    auto const & rect = id.GetInfo()->m_bordersRect;
    return viewportSearch ? params.m_viewport.IsIntersect(rect) : isNear(rect);
  });
  MapCandidates candidates(m_maps.size());
  // The maps which the World places of the query point at.
  Maps cityMaps, regionMaps;
  // The features of the editor are matched with the tokens of the processor.
  EditedQuery edited(geocoderParams);
  // The maps by their indexes. The first batch is the one of the v1 geocoder: World, the maps of the viewport,
  // of the position and of the cities which the query names.
  std::vector<size_t> firstBatch, otherMaps;

  // World goes first and alone: it tells where to search, and the other maps borrow its places.
  if (m_world)
  {
    BailIfCancelled(m_cancellable);
    size_t const world = std::distance(m_maps.begin(), std::find(m_maps.begin(), m_maps.end(), m_world->m_id));
    candidates[world] = SearchWorld(query, params, geocoderParams, cityMaps, regionMaps, edited.m_places);
    firstBatch.push_back(world);
    // The category tokens of the query are the same for every map.
    query.m_categoryTokens = m_world->m_search.GetCategoryTokens();
  }
  if (!viewportSearch)
    AddPostcodeMaps(geocoderParams, cityMaps);
  // The results keep the order of search v2 while no map with the v1 index takes part in the query: the v1 ranker
  // orders the results of both indexes together otherwise.
  bool coreOrder = !m_hasV1Maps && params.m_mode == Mode::Everywhere;

  // World tells where to search: the maps of the places which the query names. The maps around the
  // viewport and around the position are searched for any query, and the other maps only when these have no
  // exact result: a far map has results for every word, they would take the time and the places of the near ones.
  size_t const firstSearch = firstBatch.size();
  std::vector<size_t> farMaps;
  for (size_t i = 0; i < m_maps.size(); ++i)
  {
    auto const & id = m_maps[i];
    if (m_world && id == m_world->m_id)
      continue;

    auto const & rect = id.GetInfo()->m_bordersRect;
    bool const inViewport = params.m_viewport.IsIntersect(rect);
    bool const pointed = cityMaps.count(id) != 0 || regionMaps.count(id) != 0;
    bool const near = isNear(rect);
    // The search of the visible map needs the maps in it only.
    if (viewportSearch ? !inViewport : !pointed && !near)
    {
      if (!viewportSearch)
        farMaps.push_back(i);
      LOG(LDEBUG, ("GeocoderV2 skips", id));
      continue;
    }

    bool const first =
        inViewport || (params.m_position && rect.IsPointInside(*params.m_position)) || cityMaps.count(id) != 0;
    (first ? firstBatch : otherMaps).push_back(i);
  }

  // The maps are searched in parallel: every search has its own handle of the map, context and sets. What
  // they borrow of World is read before them and does not change. They share the kept places of the maps and
  // the automata of the tokens, which are locked. A search which fails or is cancelled tells it when its
  // candidates are taken, on this thread.
  struct MapSearch
  {
    size_t m_map;
    std::future<std::vector<Candidate>> m_candidates;
  };
  // Like the soft deadline of the processor, a query which has found something goes no further after its deadline,
  // @see Processor::IsCancelled. The processor tells it by the pre-ranker, which the order of search v2 does not fill:
  // the far maps ask the deadline themselves before they start, and the started ones stop by the shown results,
  // @see Emit. Before the searches, which read them: the guard below waits for the started ones when the query is
  // cancelled.
  std::atomic<bool> found = false;
  auto const pastDeadline = [this]
  { return m_cancellable.CancellationStatus() == base::Cancellable::Status::DeadlineExceeded; };
  std::vector<MapSearch> searches;
  // The searches read the parameters of the query: no one of them outlives it.
  SCOPE_GUARD(waitSearches, [&searches]
  {
    for (auto & search : searches)
      if (search.m_candidates.valid())
        search.m_candidates.wait();
  });
  size_t const searchesCount = firstBatch.size() - firstSearch + otherMaps.size();
  searches.reserve(searchesCount);
  // @param[in] maps  The maps of the pass: the only one is searched on the thread of the query.
  // @param[in] far  A far map: it is not opened after the deadline, and its complete results are found results.
  auto const start = [&](size_t map, size_t maps, bool far = false)
  {
    // The workers go to the maps first, a map a worker, and the free ones to their lanes, up to kMapLanes: the only
    // map of a pass goes by the thread of the query and a worker, each of two maps by two of four workers, more maps
    // by one lane. More maps at once are faster than fewer maps by more lanes, which read the query again and have
    // their own caches. No more lanes than the free workers: a map which waits for its lanes always has them.
    bool const alone = maps == 1;
    size_t const lanes =
        std::clamp<size_t>(alone ? std::thread::hardware_concurrency() : GetWorkersCount() / maps, 1, kMapLanes);
    ASSERT(lanes == 1 || maps * lanes <= GetWorkersCount(), (maps, lanes, GetWorkersCount()));
    auto task = std::make_shared<std::packaged_task<std::vector<Candidate>()>>(
        [this, map, far, lanes, &found, &pastDeadline, &query, &params, &geocoderParams, &edited]
    {
      if (far && found && pastDeadline())
        return std::vector<Candidate>();
      try
      {
        auto candidates = SearchMap(m_maps[map], query, params, geocoderParams, edited, lanes);
        if (far && base::AnyOf(candidates, [](Candidate const & c) { return c.IsComplete(); }))
          found = true;
        return candidates;
      }
      catch (CancelException const &)
      {
        // A far map which the deadline stops adds nothing, like the one which is not opened after it: the results
        // of the other maps stay.
        if (!far || !pastDeadline())
          throw;
        return std::vector<Candidate>();
      }
    });
    searches.push_back({map, task->get_future()});
    // The threads are made for the first query which needs them.
    if (!alone || lanes > 1)
      MakeWorkers();
    if (alone || !m_workers->Push([task] { (*task)(); }).m_isSuccess)
      (*task)();
  };
  for (size_t i = firstSearch; i < firstBatch.size(); ++i)
    start(firstBatch[i], searchesCount);
  for (auto const map : otherMaps)
    start(map, searchesCount);

  // For the v1 ranker the complete interpretations of a batch are emitted when its maps are searched, the first
  // batch before the other maps: the results of the viewport, of the position and of the named cities do not wait
  // for them. The order of search v2 takes the results of all the maps at once: an exact house of another map goes
  // before a partial match of the viewport.
  auto const isComplete = [](Candidate const & candidate) { return candidate.IsComplete(); };
  auto const take = [&](size_t begin, size_t end)
  {
    for (size_t i = begin; i < end; ++i)
      candidates[searches[i].m_map] = searches[i].m_candidates.get();
  };
  take(0, firstBatch.size() - firstSearch);
  if (!coreOrder)
    Emit(candidates, firstBatch, isComplete, false /* coreOrder */);
  take(firstBatch.size() - firstSearch, searches.size());
  if (!coreOrder)
    Emit(candidates, otherMaps, isComplete, false /* coreOrder */);

  // The far maps are searched when the country maps above have fewer than kEnoughExactResults exact results, complete
  // ones without typos and with the whole house number: the town "Marseillan" of a downloaded map far away, which World
  // has not, before "Marseille" of World with a typo. Only the complete results of a far map are taken: its partial
  // ones would stand in for the whole query. The segments of a street are one result.
  auto const isExact = [](Candidate const & candidate) { return candidate.m_exact; };
  // An exact result of any map, World too.
  bool exact = false;
  size_t exactCount = 0;
  std::set<std::pair<MwmSet::MwmId, std::string_view>> exactStreets;
  for (size_t i = 0; i < candidates.size(); ++i)
  {
    bool const world = m_world && m_maps[i] == m_world->m_id;
    for (auto const & candidate : candidates[i])
    {
      if (!isExact(candidate))
        continue;
      exact = true;
      if (!world && (candidate.m_info.m_type != Model::TYPE_STREET ||
                     exactStreets.emplace(candidate.m_id.m_mwmId, candidate.m_streetName).second))
      {
        ++exactCount;
      }
    }
  }
  bool const searchFar = exactCount < kEnoughExactResults && !farMaps.empty();
  // A far map with the v1 index which a place of the query points at takes part when nothing exact is found. An
  // exact result tells that the query names something else: "av Santa Fe" in Buenos Aires is its avenue, though
  // the name points at the old maps of New Mexico and of Granada.
  if (coreOrder && !exact && base::AnyOf(m_v1Maps, [&](MwmSet::MwmId const & id) {
    return cityMaps.count(id) != 0 || regionMaps.count(id) != 0;
  }))
  {
    m_hasV1Maps = true;
    coreOrder = false;
    Emit(candidates, firstBatch, isComplete, false /* coreOrder */);
    Emit(candidates, otherMaps, isComplete, false /* coreOrder */);
  }
  // A result to show: a complete one, or a partial street or place which may stand in.
  found = base::AnyOf(candidates, [](std::vector<Candidate> const & map)
  {
    return base::AnyOf(map, [](Candidate const & candidate) { return candidate.IsComplete() || candidate.m_fallback; });
  });
  // The results of the maps which are searched: the complete ones and the fallbacks which stand in for them. In the
  // order of search v2 they go in place of the emitted ones, @see Ranker::EmitInOrder.
  auto const emitResults = [&]
  {
    // The fallbacks stand in for nothing complete of the searched maps: for the v1 ranker they wait for the last map.
    // A fallback street stays with the complete results unless one of them lies on it ("20 1st" is not the street
    // "1st") by its address, @see Candidate::UsesStreet, a fallback place does not, @see Geocoder::MatchCities.
    bool complete = false;
    // How the fallback streets and places read the query, with the chars which they leave out, and the streets whose
    // name the query has, in full or its start.
    std::set<std::pair<uint64_t, uint16_t>> fallbacks;
    std::set<std::pair<uint64_t, uint16_t>> namedStreets;
    auto bestComplete = std::numeric_limits<double>::lowest();
    for (auto const & map : candidates)
    {
      for (auto const & candidate : map)
      {
        if (candidate.IsComplete())
          bestComplete = std::max(bestComplete, candidate.m_score);
        // A house goes with its street and does not hide it as a reading.
        else if (candidate.m_fallback && !candidate.IsHouseNeighbour() && !candidate.m_withoutPostcode)
          fallbacks.insert(candidate.m_readings.begin(), candidate.m_readings.end());
        auto const & signals = candidate.m_signals;
        if (candidate.m_info.m_type == Model::TYPE_STREET &&
            (signals.m_fullName != v2::FullName::No || signals.m_nameStart != v2::NameStart::No))
        {
          namedStreets.insert(candidate.m_readings.front());
        }
      }
    }
    // The number which a house leaves out is the house number and no postcode when a street has the other one in its
    // name: "25 de mayo 1234" is no house 25 of "Avenida de Mayo" when there is the street "25 de Mayo", and
    // "7 линия 120" is no house 7 of another line.
    auto const isPostcode = [&](Candidate const & house)
    {
      return !base::AnyOf(namedStreets, [&](auto const & street)
      {
        return street.second <= house.m_signals.m_unconsumed &&
               IsNumberOfStreet(house.m_readings.front().first, street.first);
      });
    };
    // The numbers of a query are left out one by one, the least important one first: a postcode, then the house number,
    // and the street stays. The house without the postcode is the answer, like the complete result of the query without
    // it, unless a complete result goes before it.
    auto const isAnswer = [&](Candidate const & candidate)
    {
      return candidate.IsComplete() || (candidate.m_fallback && candidate.m_withoutPostcode &&
                                        candidate.m_score > bestComplete && isPostcode(candidate));
    };
    std::set<FeatureID> used;
    // Like the street clusters of the geocoder, the other segments of a used street are used too. They are told by
    // the name only, the map and the place are not asked: a street of this name anywhere does not stay with the
    // complete results either.
    std::set<std::string> usedStreets;
    // The best house which stands in for a missing number: a map has the ones of one street, and so have all the maps.
    // None stands in after an answer: the number is on another street of the name, or it is no house number, "3" of
    // "street 8 lane 3". A number in process may be missing next to its completions, and a house around the street
    // does not tell that the street has the number.
    Candidate const * bestNeighbour = nullptr;
    auto bestAnswer = std::numeric_limits<double>::lowest();
    auto const useStreet = [&](Candidate const & candidate)
    {
      auto const & info = candidate.m_info;
      if (info.m_geoParts.m_street != IntersectionResult::kInvalidId)
        used.emplace(candidate.m_id.m_mwmId, info.m_geoParts.m_street);
      // An edited POI tells the street which the editor keeps for it by the name only.
      if (info.m_type != Model::TYPE_STREET && !candidate.m_streetName.empty())
        usedStreets.insert(candidate.m_streetName);
    };
    for (auto const & map : candidates)
    {
      for (auto const & candidate : map)
      {
        if (!isAnswer(candidate))
        {
          if (candidate.IsHouseNeighbour() && (!bestNeighbour || candidate.m_score > bestNeighbour->m_score))
            bestNeighbour = &candidate;
          continue;
        }
        complete = true;
        if (!candidate.m_numberCompletion && !candidate.m_withoutBuilding &&
            candidate.m_onStreet == Candidate::OnStreet::ByAddress)
        {
          bestAnswer = std::max(bestAnswer, candidate.m_score);
        }
        used.insert(candidate.m_id);
        auto const & info = candidate.m_info;
        // The street stays next to the house without the postcode.
        if (candidate.UsesStreet() && candidate.IsComplete() && !candidate.m_withoutBuilding)
          useStreet(candidate);
        if (info.m_geoParts.m_suburb != IntersectionResult::kInvalidId)
          used.emplace(candidate.m_id.m_mwmId, info.m_geoParts.m_suburb);
        if (info.m_cityId.IsValid())
          used.insert(info.m_cityId);
      }
    }
    if (bestNeighbour && bestNeighbour->m_score < bestAnswer)
      bestNeighbour = nullptr;
    // The street stays next to the house without the building only with the other buildings of it.
    if (!bestNeighbour)
    {
      for (auto const & map : candidates)
        for (auto const & candidate : map)
          if (candidate.m_withoutBuilding && isAnswer(candidate) && candidate.UsesStreet() && candidate.IsComplete())
            useStreet(candidate);
    }

    auto const standsIn = [&](Candidate const & candidate)
    {
      if (candidate.IsComplete() || !candidate.m_fallback || params.m_categorialRequest)
        return false;
      if (candidate.IsHouseNeighbour() && (!bestNeighbour || candidate.m_id.m_mwmId != bestNeighbour->m_id.m_mwmId))
        return false;
      if (candidate.m_withoutPostcode)
        return isAnswer(candidate);
      // In a joint ranking the v1 geocoder decides which World localities stand in.
      if (m_hasV1Maps && candidate.m_id.IsWorld() && IsLocality(candidate.m_info.m_type))
        return false;
      if (!complete)
      {
        // A fallback stands in unless another one reads all its tokens the same way and takes more of the query:
        // the street of "springfield evergren drive 99" stands in for its city. "Preston Road" of "opportunity way,
        // reston, va" does not hide the city Reston, whose name it takes for its own with a typo, though it leaves
        // out a char less.
        // Any reading of the fallback: "springfield evergren" of the street is its city and the street.
        return base::AnyOf(candidate.m_readings, [&](auto const & reading)
        {
          uint64_t tokens = 0;
          for (size_t i = 0; i < v2::Tokenizer::kMaxTokens; ++i)
            if ((reading.first >> (kReadingBits * i) & kReadingMask) != 0)
              tokens |= kReadingMask << (kReadingBits * i);
          return std::none_of(fallbacks.begin(), fallbacks.end(), [&](auto const & other)
          { return other.second < reading.second && (other.first & tokens) == reading.first; });
        });
      }
      if (candidate.IsHouseNeighbour())
        return true;
      return candidate.m_info.m_type == Model::TYPE_STREET && used.count(candidate.m_id) == 0 &&
             usedStreets.count(candidate.m_streetName) == 0;
    };
    auto maps = firstBatch;
    maps.insert(maps.end(), otherMaps.begin(), otherMaps.end());
    // A street which stands in for an address goes by its rank too: before the complete matches of typos.
    if (coreOrder)
      Emit(candidates, maps, [&](Candidate const & c) { return isComplete(c) || standsIn(c); }, true);
    else
      Emit(candidates, maps, standsIn, false /* coreOrder */);
  };
  // The order of search v2 shows the results of the maps above before the far maps are searched, and all the results
  // in their order after them: the cafes "Зерно" of a far map before the town "Зерноград" of World and its places of a
  // typo, which would take the whole list before them.
  if (searchFar && coreOrder)
    emitResults();
  if (searchFar)
  {
    BailIfCancelled(m_cancellable);
    size_t const farSearch = searches.size();
    for (auto const map : farMaps)
      start(map, farMaps.size(), true /* far */);
    take(farSearch, searches.size());
    for (auto const map : farMaps)
      std::erase_if(candidates[map], [](Candidate const & candidate) { return !candidate.IsComplete(); });
    if (!coreOrder)
      Emit(candidates, farMaps, isComplete, false /* coreOrder */);
    otherMaps.insert(otherMaps.end(), farMaps.begin(), farMaps.end());
  }
  // World with the v1 index is searched for any query. The other maps with the v1 index which take no part in the
  // query are far maps: the v1 geocoder searches them like the far maps with the v2 index, before the deadline of a
  // query which has found something. The search of the visible map has no far maps.
  m_needV1Geocoder =
      m_v1World || m_hasV1Maps ||
      (!viewportSearch && !m_v1Maps.empty() && exactCount < kEnoughExactResults && !(found && pastDeadline()));

  // The results above are shown already when the far maps add nothing to them.
  if (searchFar && coreOrder && base::AllOf(farMaps, [&candidates](size_t map) { return candidates[map].empty(); }))
    return;
  emitResults();
}
}  // namespace search
