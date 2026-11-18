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

#include "defines.hpp"

#include <functional>

namespace search::v2
{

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

private:
  mutable LevenshteinDFACache m_dfaCache;
  LevenshteinDFACache * m_keptDfaCache = nullptr;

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

  using NameFnT = std::function<void(std::string const &)>;
  /// Calls \a fn for each searchable name; the default implementation uses the display name.
  /// @param[in] aliases  With the names which are not the names of the feature itself, like its operator:
  /// reading them may cost more than the names.
  virtual void ForEachName(Type type, CommonID id, NameFnT const & fn, bool /* aliases */ = true) const
  {
    fn(GetName(type, id));
  }

  virtual PlaceID GetPlace(Type type, CommonID id) const = 0;
  virtual uint32_t GetRank(Type type, CommonID id) const = 0;

  /// A city or a state among the places, for the order of the results, @see SearchResult::PutCitiesBeforeStates.
  enum class PlaceKind : uint8_t
  {
    Other,
    City,
    State
  };
  virtual PlaceKind GetPlaceKind(PlaceID /* id */) const { return PlaceKind::Other; }

  virtual std::string GetPoiHN(PoiID id, std::string const * hint = nullptr) const = 0;
  /// @return true for an address interpolation line: its GetPoiHN is a range of house numbers.
  virtual bool IsAddressInterpolation(PoiID /* id */) const { return false; }
  virtual StreetID GetPoiStreet(PoiID id) const = 0;
  /// Returns hn::kNoMatch, or the matching error penalty for this address.
  virtual uint8_t MatchHouseNumber(PoiID id, hn::QueryParse const & query) const
  {
    return query.Match(m_settings, GetNormalizedHN(id));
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
