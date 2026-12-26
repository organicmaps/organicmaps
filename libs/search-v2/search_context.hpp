#pragma once

#include "search-v2/compress.hpp"
#include "search-v2/house_number_parts.hpp"
#include "search-v2/levenshtein_dfa_cache.hpp"
#include "search-v2/search_result.hpp"
#include "search-v2/tokenizer.hpp"

#include "indexer/search_string_utils.hpp"

#include "coding/files_container.hpp"
#include "coding/string_utf8_multilang.hpp"

#include "geometry/rect2d.hpp"

#include "base/buffer_vector.hpp"

#include <functional>

namespace search::v2
{
class CategoryContext;

/** \brief Storage of search context (data + indices).
 */
class SearchContext
{
public:
  SettingsHandle m_settings;
  Tokenizer m_tokenizer;
  /// The automata of the query tokens, shared by the tries of all indexes and the ranking of the results:
  /// the cache of the caller, else the one of the context.
  LevenshteinDFACache & GetDFACache() const { return m_keptDfaCache ? *m_keptDfaCache : m_dfaCache; }
  /// A caller which makes a context for every query keeps the automata between them: the next query
  /// usually repeats the tokens of this one, and the maps of a query have the same tokens. The cache
  /// outlives the context.
  void SetDFACache(LevenshteinDFACache * cache) { m_keptDfaCache = cache; }

  /// A query may go without any of its tokens, not only without the ones which find nothing: the caller
  /// takes the places which a part of a query names, like the places of World which tell where to search.
  /// Such a part is one continuous range of the tokens of the places and their qualifiers, @see
  /// SearchSet::NamesPlace; the other predicates take the whole query.
  bool m_skipAnyToken = false;
  /// The tokens of the query which make whole category names, by their bits, @see CategoryContext::GetWholeTokens: the
  /// search of the query sets them. Their words in a name tell its kind: the tap "Water tap" of "water tap" is a tap
  /// like the others. The ones which a reading takes for the name with another word are words of the name.
  Tokenizer::TokensMask m_categoryTokens = 0;
  /// The tokens of the query which are street types, @see SettingsHandle::IsStreetType, and the ones of
  /// m_categoryTokens which make the names of the categories of the streets.
  Tokenizer::TokensMask m_streetTypeTokens = 0;
  Tokenizer::TokensMask m_streetCategoryTokens = 0;
  /// The languages of the user: the ones of the device and of the input with their similar ones, the search of the
  /// query sets them. A name of another language is NameKind::Foreign. Empty when they are not known: no name is
  /// foreign then.
  LangsBufferT m_userLangs;
  /// @return The category tokens for a result of a type. A street type is a word of the name of a street, though the
  /// roads have a category of such names: "avenue road" names the street "Avenue Road", it does not ask for roads. So
  /// is a name of a category of the streets: "herdecke hauptstraße" names the Hauptstraße of the town.
  Tokenizer::TokensMask GetCategoryTokens(Type type) const
  {
    return type == Type::STREET ? m_categoryTokens & ~(m_streetTypeTokens | m_streetCategoryTokens) : m_categoryTokens;
  }

private:
  /// @name Caches of the automata of the tokens, @see GetDFACache.
  /// @{
  mutable LevenshteinDFACache m_dfaCache;
  // The cache of the caller instead of the own one: the searches of a query share it, @see SetDFACache.
  LevenshteinDFACache * m_keptDfaCache = nullptr;
  /// @}

public:
  using CommonID = SearchResult::CommonID;
  using PointT = m2::PointD;
  using RectT = m2::RectD;

  explicit SearchContext(SettingsHandle const & settings) : m_settings(settings), m_tokenizer(m_settings) {}

  virtual ~SearchContext() = default;

protected:
  using IdFnT = std::function<void(CommonID)>;
  virtual void ForEachImpl(Type type, RectT const & rect, IdFnT && fn) const = 0;
  virtual void ForEachInRectsImpl(Type type, std::vector<RectT> const & rects, IdFnT && fn) const = 0;

public:
  // Feature IDs are local to the supplied type. Spatial queries use longitude/latitude.
  template <class FnT>
  void ForEach(Type type, RectT const & rect, FnT && fn) const
  {
    ForEachImpl(type, rect, [&fn](CommonID id) { fn(id); });
  }

  template <class FnT>
  void ForEachInRects(Type type, std::vector<RectT> const & rects, FnT && fn) const
  {
    ForEachInRectsImpl(type, rects, [&fn](CommonID id) { fn(id); });
  }

  using LangsT = LangsBufferT;

  virtual PointT GetCenter(Type type, CommonID id) const = 0;
  virtual std::string GetName(Type type, CommonID id) const = 0;
  /// Multilang-aware display name by \a langs priority.
  /// Default implementation returns the display name without language selection.
  virtual std::string GetName(Type type, CommonID id, LangsT const & /* langs */) const { return GetName(type, id); }

  /// The kind of a name of a feature: a name of a language (or an alias), an alt name, which is a name of today too,
  /// and an old name, which matches the query but does not name the feature: "$1 Pizza" with the old name "Subway" is
  /// no Subway. A foreign name is a name of a language which the user does not ask in, @see m_userLangs: not the
  /// default name, the international or the English one either. It names the feature like a name, and the result
  /// which only it names is hardly meant: the Indonesian "Korea Utara" of "ut".
  enum class NameKind : uint8_t
  {
    Name,
    Alt,
    Old,
    Foreign
  };
  /// The arguments: a name and its kind.
  using NameFnT = std::function<void(std::string const &, NameKind)>;
  /// Calls \a fn for each searchable name; the default implementation uses the display name.
  /// @param[in] aliases  With the names which are not the names of the feature itself, like its operator:
  /// reading them may cost more than the names.
  virtual void ForEachName(Type type, CommonID id, NameFnT const & fn, bool /* aliases */ = true) const
  {
    fn(GetName(type, id), NameKind::Name);
  }

  virtual PlaceID GetPlace(Type type, CommonID id) const = 0;
  /// The places of an address: a chain of a few links.
  using PlacesT = buffer_vector<PlaceID, 8>;
  /// fn(names, rank, popularity) of a place: its names but the old ones.
  using PlaceNamesFn = std::function<void(std::vector<std::string> const &, uint32_t, uint8_t)>;
  /// Calls fn for the places which the tokens of the query name and which hold a feature without the links of the
  /// map to them: the states of World by their regions (@see StateAreas), and the places of World which another map
  /// borrows by their areas (@see WorldPlaces).
  virtual void ForEachQueryPlace(Type /* type */, CommonID /* id */, PlaceNamesFn const & /* fn */) const {}
  /// @return The places of the address of a feature from the nearest one; the default implementation follows
  /// the links of GetPlace().
  virtual PlacesT GetParentPlaces(Type type, CommonID id) const
  {
    PlacesT res;
    for (auto place = GetPlace(type, id); place != kInvalidPlaceID && res.size() < 8;
         place = GetPlace(Type::PLACE, place))
      res.push_back(place);
    return res;
  }
  /// @return The places which hold a feature by the links of the map: its parents, and a unit right after its seat
  /// which an address leaves out, "elmfield municipality" is the town in its municipality.
  virtual PlacesT GetHolderPlaces(Type type, CommonID id) const { return GetParentPlaces(type, id); }
  /// The street of an address, whole: the segments of a street share its name and the first city, town or village of
  /// their places. A house without a street has its place for it.
  using AddressStreet = std::pair<PlaceID, std::string>;
  AddressStreet GetAddressStreet(StreetID id) const
  {
    for (auto const place : GetParentPlaces(Type::STREET, id))
      if (IsSettlement(place))
        return {place, GetName(Type::STREET, id)};
    return {kInvalidPlaceID, GetName(Type::STREET, id)};
  }
  AddressStreet GetHouseStreet(PoiID id) const
  {
    auto const street = GetPoiStreet(id);
    return street != kInvalidStreetID ? GetAddressStreet(street) : AddressStreet(GetPlace(Type::POI, id), {});
  }
  /// @return true for a city, a town or a village.
  virtual bool IsSettlement(PlaceID /* id */) const { return false; }
  /// @return The words of the query after its tokens, @see Tokenizer::GetCutTokens, which the address of a feature
  /// has, by their bits: a word of a name of a place which holds the feature, or its postcode. No sample takes these
  /// words, so a result is asked about them: the tail of a long address is its places, its postcode and its country.
  virtual uint32_t GetAddressCutTokens(Type /* type */, CommonID /* id */) const { return 0; }
  /// @return false when no token of the mask names the place in the index, whole or with typos: none of its names
  /// has a word of them to read. True when the context does not know the matches of a token.
  virtual bool MayNamePlace(Tokenizer::TokensMask /* tokens */, PlaceID /* place */) const { return true; }
  virtual uint32_t GetRank(Type type, CommonID id) const = 0;

  /// The signals of the final rank which the features tell, @see RankingSignals: the admin level of a capital
  /// ("place-city-capital-2" is a national one), 0 for the other places, and the popularity.
  virtual uint8_t GetCapitalLevel(PlaceID /* id */) const { return 0; }
  virtual uint8_t GetPopularity(Type /* type */, CommonID /* id */) const { return 0; }
  /// @return true for a feature which serves another one or the street, and often takes the name of its owner:
  /// the parking of "Aldi", the vending machine of "Netto", the bus stop "Greenville Hospital", the steps of a park.
  virtual bool IsAuxiliary(Type /* type */, CommonID /* id */) const { return false; }
  /// @return How the tokens of the query name the category of a POI in a name of the locales, @see
  /// CategoryNameMatch; no words when no name of its categories has them.
  virtual CategoryNameMatch GetCategoryNameMatch(PoiID /* id */, Tokenizer::TokensMask /* tokens */,
                                                 CategoryContext const & /* categoryCtx */) const
  {
    return {};
  }

  virtual std::string GetPoiHN(PoiID id) const = 0;
  /// @return true for an address interpolation line: its GetPoiHN is a range of house numbers.
  virtual bool IsAddressInterpolation(PoiID /* id */) const { return false; }
  virtual StreetID GetPoiStreet(PoiID id) const = 0;
  /// Returns hn::kNoMatch, or the matching error penalty for this address.
  virtual uint8_t MatchHouseNumber(PoiID id, hn::QueryParse const & query) const
  {
    return MatchHN(id, query, GetNormalizedHN(id));
  }
  /// The gap between the number of the query and a house without it, @see hn::QueryParse::GetGap. An interpolation line
  /// is no house of a number.
  std::optional<hn::Gap> GetHouseNumberGap(PoiID id, hn::QueryParse const & query) const
  {
    if (!query.IsValid() || IsAddressInterpolation(id))
      return {};
    return query.GetGap(GetPoiHN(id), [&] { return IsRangeHN(id); });
  }

  /// The points of a street, [lon, lat], like the geometry of a feature: its line, the corners of the rect of a square
  /// mapped as an area, the point of a square mapped as a node. The lookup of the POIs around a street goes around
  /// them, @see StreetPoiSearch::ForEachPoi.
  using StreetPointsT = buffer_vector<PointT, 32>;
  virtual void GetStreetGeometry(StreetID id, StreetPointsT & points) const = 0;
  virtual double GetStreetDistance(StreetID id, PointT const & point) const = 0;

  virtual RegionID GetPlaceRegion(PlaceID id) const = 0;

  using ItemT = SearchResult::Item;
  /// @return Vector of (type, name)
  using ParentsVectorT = std::vector<std::pair<PlaceTypeHolder, std::string>>;
  /// @param[in] langs  Preferred display languages for the parent names
  /// (@see GetName), empty for the default names.
  virtual ParentsVectorT GetParents(Type type, ItemT const & item, LangsT const & langs) const = 0;

  std::string GetNormalizedHN(PoiID id) const { return strings::ToUtf8(NormalizeAndSimplifyString(GetPoiHN(id))); }

protected:
  /// @param[in] hn  The normalized house number of the POI: its dashes join no range in the blocks of Queens.
  uint8_t MatchHN(PoiID id, hn::QueryParse const & query, std::string const & hn) const
  {
    return query.Match(m_settings, hn, [&] { return IsRangeHN(id); });
  }

private:
  bool IsRangeHN(PoiID id) const { return !hn::IsBlockNumbered(GetCenter(Type::POI, id)); }
};

class SearchContextFile : public SearchContext
{
protected:
  // The indexes read from the container on demand, through the page cache of its reader.
  FilesContainerR m_cont;
  using MetaInfo = data::CompressMetaInfo;
  MetaInfo m_meta;

public:
  /// @param[in] index  The reader of the container: the SEARCH_V2_FILE_TAG section of a map.
  explicit SearchContextFile(ModelReaderPtr const & index)
    : SearchContext(MetaInfo::GetRegionSettings())
    , m_cont(index)
    , m_meta(m_cont)
  {}
};

}  // namespace search::v2
