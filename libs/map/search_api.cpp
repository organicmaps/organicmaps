#include "map/search_api.hpp"

#include "map/bookmark_manager.hpp"
#include "map/bookmark_name_index.hpp"
#include "map/bookmarks_search_params.hpp"
#include "map/everywhere_search_params.hpp"

#include "search/geometry_utils.hpp"
#include "search/highlighting.hpp"
#include "search/utils.hpp"

#include "storage/downloader_search_params.hpp"

#include "indexer/feature_data.hpp"
#include "indexer/feature_utils.hpp"
#include "indexer/scales.hpp"

#include "platform/platform.hpp"
#include "platform/preferred_languages.hpp"

#include "geometry/mercator.hpp"

#include "base/assert.hpp"
#include "base/checked_cast.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <mutex>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>

using namespace search;
namespace
{
using BookmarkIdDoc = std::pair<bookmarks::Id, bookmarks::Doc>;

double const kDistEqualQueryMeters = 100.0;
double const kDistEqualQueryMercator = mercator::MetersToMercator(kDistEqualQueryMeters);

// Cancels search query by |handle|.
void CancelQuery(std::weak_ptr<ProcessorHandle> & handle)
{
  if (auto queryHandle = handle.lock())
    queryHandle->Cancel();
  handle.reset();
}

bookmarks::Id KmlMarkIdToSearchBookmarkId(kml::MarkId id)
{
  static_assert(std::is_integral<kml::MarkId>::value, "");
  static_assert(std::is_integral<bookmarks::Id>::value, "");

  static_assert(std::is_unsigned<kml::MarkId>::value, "");
  static_assert(std::is_unsigned<bookmarks::Id>::value, "");

  static_assert(sizeof(bookmarks::Id) == sizeof(kml::MarkId), "");

  return base::asserted_cast<bookmarks::Id>(id);
}

bookmarks::GroupId KmlGroupIdToSearchGroupId(kml::MarkGroupId id)
{
  static_assert(std::is_integral<kml::MarkGroupId>::value, "");
  static_assert(std::is_integral<bookmarks::GroupId>::value, "");

  static_assert(std::is_unsigned<kml::MarkGroupId>::value, "");
  static_assert(std::is_unsigned<bookmarks::GroupId>::value, "");

  static_assert(sizeof(bookmarks::GroupId) >= sizeof(kml::MarkGroupId), "");

  if (id == kml::kInvalidMarkGroupId)
    return bookmarks::kInvalidGroupId;

  return base::asserted_cast<bookmarks::GroupId>(id);
}

kml::MarkId SearchBookmarkIdToKmlMarkId(bookmarks::Id id)
{
  return static_cast<kml::MarkId>(id);
}

void AppendBookmarkIdDocs(std::vector<BookmarkInfo> const & marks, std::vector<BookmarkIdDoc> & result)
{
  result.reserve(result.size() + marks.size());

  auto const locale = languages::Normalize(languages::GetCurrentMapLanguage());
  for (auto const & mark : marks)
    result.emplace_back(KmlMarkIdToSearchBookmarkId(mark.m_bookmarkId), bookmarks::Doc(*mark.m_bookmarkData, locale));
}

void AppendBookmarkIds(std::vector<kml::MarkId> const & marks, std::vector<bookmarks::Id> & result)
{
  result.reserve(result.size() + marks.size());
  std::transform(marks.begin(), marks.end(), std::back_inserter(result), KmlMarkIdToSearchBookmarkId);
}

class BookmarksSearchCallback
{
public:
  using OnResults = BookmarksSearchParams::OnResults;

  BookmarksSearchCallback(SearchAPI::Delegate & delegate, OnResults onResults)
    : m_delegate(delegate)
    , m_onResults(std::move(onResults))
  {}

  void operator()(Results const & results)
  {
    if (results.IsEndMarker())
    {
      if (results.IsEndedNormal())
      {
        m_status = BookmarksSearchParams::Status::Completed;
      }
      else
      {
        ASSERT(results.IsEndedCancelled(), ());
        m_status = BookmarksSearchParams::Status::Cancelled;
      }
    }
    else
    {
      ASSERT_EQUAL(m_status, BookmarksSearchParams::Status::InProgress, ());
    }

    auto const & rs = results.GetBookmarksResults();
    ASSERT_LESS_OR_EQUAL(m_results.size(), rs.size(), ());

    for (size_t i = m_results.size(); i < rs.size(); ++i)
      m_results.emplace_back(SearchBookmarkIdToKmlMarkId(rs[i].m_id));

    m_delegate.RunUITask([onResults = m_onResults, results = m_results, status = m_status]() mutable
    { onResults(std::move(results), status); });
  }

private:
  BookmarksSearchParams::Results m_results;
  BookmarksSearchParams::Status m_status = BookmarksSearchParams::Status::InProgress;

  SearchAPI::Delegate & m_delegate;
  OnResults m_onResults;
};
}  // namespace

struct SearchAPI::BookmarkNames
{
  struct Snapshot
  {
    std::mutex m_mutex;
    BookmarkNameIndex::Ptr m_index;
  };

  BookmarkNames(BookmarkManager const & manager, m2::RectD const & viewport) : m_manager(manager), m_viewport(viewport)
  {}

  template <typename MakeChanges>
  void Update(MakeChanges makeChanges)
  {
    // Serialize with bookmark imports. The background queue also delivers GPS fixes.
    GetPlatform().RunTask(Platform::Thread::File,
                          [weak = std::weak_ptr(m_snapshot), makeChanges = std::move(makeChanges)]() mutable
    {
      if (auto snapshot = weak.lock())
      {
        // Only this queue writes the pointer. Build and destroy indexes outside the lock.
        auto next = BookmarkNameIndex::Update(snapshot->m_index, makeChanges());
        std::lock_guard lock(snapshot->m_mutex);
        snapshot->m_index.swap(next);
      }
    });
  }

  void UpdateTitles(std::vector<BookmarkIdDoc> && data)
  {
    Update([data = std::move(data)]() mutable
    {
      BookmarkNameIndex::Changes changes;
      changes.reserve(data.size());
      for (auto & [id, doc] : data)
        changes.emplace(id, doc.TakeTitle());
      return changes;
    });
  }

  std::vector<Result> Find(std::string const & query) const
  {
    // Matches borrow keys. Keep the index in place so the file queue frees it after the lookup.
    std::lock_guard lock(m_snapshot->m_mutex);
    if (!m_snapshot->m_index)
      return {};
    auto const [tokens, matches] = m_snapshot->m_index->Search(query);
    if (matches.empty())
      return {};

    auto const & position = m_manager.MyPositionMark();
    auto const pivot = position.HasPosition() && m_viewport.IsPointInside(position.GetPivot()) ? position.GetPivot()
                                                                                               : m_viewport.Center();
    // Preserve index order for equally close matches.
    using Candidate = std::tuple<BookmarkNameIndex::Rank, double, size_t, Bookmark const *>;
    buffer_vector<Candidate, BookmarkNameIndex::kMaxCandidates> candidates;
    for (size_t i = 0; i < matches.size(); ++i)
    {
      auto const * mark = m_manager.GetBookmark(matches[i].m_id);
      if (!mark)
        continue;
      ASSERT_NOT_EQUAL(mark->GetGroupId(), kml::kInvalidMarkGroupId, (mark->GetId()));
      candidates.emplace_back(matches[i].m_rank, mercator::DistanceOnEarth(pivot, mark->GetPivot()), i, mark);
    }
    std::ranges::sort(candidates);

    size_t constexpr kMaxRows = 3;
    std::vector<Result> rows;
    rows.reserve(std::min(kMaxRows, candidates.size()));
    for (auto const & [rank, distance, i, mark] : candidates)
    {
      // The background index can lag an edit or deletion.
      auto title = mark->GetPreferredName();
      if (BookmarkNameIndex::Normalize(title) != matches[i].m_key)
        continue;
      rows.emplace_back(mark->GetId(), mark->GetPivot(), std::move(title),
                        m_manager.GetCategoryName(mark->GetGroupId()));
      auto & row = rows.back();
      SearchStringTokensIntersectionRanges(row.GetString(), tokens.begin(), tokens.end(),
                                           [&row](auto range) { row.AddHighlightRange(range); });
      if (rows.size() == kMaxRows)
        break;
    }
    return rows;
  }

  // Resolve once on the GUI thread so subsequent map batches keep the same row positions.
  struct Preview
  {
    std::weak_ptr<BookmarkNames> m_names;
    std::string m_query;
    std::vector<Result> m_rows;
    size_t m_position = 0;

    void Apply(Results & results)
    {
      if (!m_query.empty())
      {
        if (auto names = m_names.lock(); names && !results.IsEndedCancelled())
        {
          m_rows = names->Find(m_query);
          // Later batches can append more pins, but must not move a row already shown.
          while (m_position < results.GetCount() && (results[m_position].GetResultType() == Result::Type::LatLon ||
                                                     results[m_position].GetResultType() == Result::Type::Postcode))
            ++m_position;
        }
        m_query.clear();
      }
      if (!m_rows.empty())
        results.InsertBookmarks(m_position, m_rows);
    }
  };

  BookmarkManager const & m_manager;
  m2::RectD const & m_viewport;
  std::shared_ptr<Snapshot> const m_snapshot = std::make_shared<Snapshot>();
};

void SearchAPI::SetBookmarkManager(BookmarkManager const & manager)
{
  ASSERT(!m_bookmarkNames, ());
  m_bookmarkNames = std::make_shared<BookmarkNames>(manager, m_viewport);
}

SearchAPI::SearchAPI(DataSource & dataSource, storage::Storage const & storage,
                     storage::CountryInfoGetter const & infoGetter, size_t numThreads, Delegate & delegate)
  : m_dataSource(dataSource)
  , m_storage(storage)
  , m_infoGetter(infoGetter)
  , m_delegate(delegate)
  , m_engine(m_dataSource, GetDefaultCategories(), m_infoGetter,
             Engine::Params(languages::GetCurrentMapTwine() /* locale */, numThreads))
{}

void SearchAPI::OnViewportChanged(m2::RectD const & viewport)
{
  // The map may be scrolled past the antimeridian, while the search engine works with canonical coordinates only.
  /// @todo A rect crossing the antimeridian is searched in its canonical part only: the engine (mwm selection,
  /// features collection, pivot distances) doesn't support two-parts rects.
  m_viewport = mercator::WrapRectX(viewport);

  auto const forceSearchInViewport = !m_isViewportInitialized;
  if (!m_isViewportInitialized)
  {
    m_isViewportInitialized = true;
    for (size_t i = 0; i < static_cast<size_t>(Mode::Count); i++)
    {
      auto & intent = m_searchIntents[i];
      // Viewport search will be triggered below, in PokeSearchInViewport().
      if (!intent.m_isDelayed || static_cast<Mode>(i) == Mode::Viewport)
        continue;
      intent.m_params.m_viewport = m_viewport;
      intent.m_params.m_position = m_delegate.GetCurrentPosition();
      Search(intent);
    }
  }

  PokeSearchInViewport(forceSearchInViewport);
}

bool SearchAPI::SearchEverywhere(EverywhereSearchParams params)
{
  CHECK(params.m_onResults, ());

  SearchParams p;
  p.m_query = std::move(params.m_query);
  p.m_inputLocale = std::move(params.m_inputLocale);
  p.m_mode = Mode::Everywhere;
  p.m_position = m_delegate.GetCurrentPosition();
  SetViewportIfPossible(p);  // Search request will be delayed if viewport is not available.
  p.m_maxNumResults = SearchParams::kDefaultNumResultsEverywhere;
  p.m_suggestsEnabled = true;
  p.m_needAddress = true;
  p.m_needHighlighting = true;
  p.m_categorialRequest = params.m_isCategory;
  if (params.m_timeout)
    p.m_timeout = *params.m_timeout;

  std::shared_ptr<BookmarkNames::Preview> preview;
  if (m_bookmarkNames && !params.m_isCategory && !p.m_query.empty() && !p.m_query.starts_with('?'))
    preview = std::make_shared<BookmarkNames::Preview>(m_bookmarkNames, p.m_query);

  p.m_onResults = [this, onResults = std::move(params.m_onResults), preview](Results const & results)
  {
    RunUITask([onResults, results = results, preview]() mutable
    {
      if (preview)
        preview->Apply(results);
      onResults(std::move(results));
    });
  };

  return Search(std::move(p), true /* forceSearch */);
}

bool SearchAPI::SearchInViewport(ViewportSearchParams params)
{
  // A later viewport change uses the latest callback even if this request is skipped.
  m_onViewportSearchCompleted = params.m_onCompleted;

  SearchParams p;
  p.m_query = std::move(params.m_query);
  p.m_inputLocale = std::move(params.m_inputLocale);
  p.m_position = m_delegate.GetCurrentPosition();
  SetViewportIfPossible(p);  // Search request will be delayed if viewport is not available.
  p.m_maxNumResults = SearchParams::kDefaultNumResultsInViewport;
  p.m_mode = Mode::Viewport;
  p.m_suggestsEnabled = false;
  p.m_needAddress = false;
  p.m_needHighlighting = false;
  p.m_categorialRequest = params.m_isCategory;

  if (params.m_timeout)
    p.m_timeout = *params.m_timeout;

  if (params.m_onStarted)
  {
    p.m_onStarted = [this, onStarted = std::move(params.m_onStarted)]() mutable
    { RunUITask([onStarted = std::move(onStarted)]() { onStarted(); }); };
  }

  p.m_onResults = ViewportSearchCallback(m_viewport, *this, std::move(params.m_onCompleted));

  return Search(std::move(p), false /* forceSearch */);
}

bool SearchAPI::SearchInDownloader(storage::DownloaderSearchParams params)
{
  SearchParams p;
  p.m_query = params.m_query;
  p.m_inputLocale = params.m_inputLocale;
  p.m_position = m_delegate.GetCurrentPosition();
  SetViewportIfPossible(p);  // Search request will be delayed if viewport is not available.
  p.m_maxNumResults = SearchParams::kDefaultNumResultsEverywhere;
  p.m_mode = Mode::Downloader;
  p.m_suggestsEnabled = false;
  p.m_needAddress = false;
  p.m_needHighlighting = false;

  p.m_onResults = DownloaderSearchCallback(*this, m_dataSource, m_infoGetter, m_storage, std::move(params));

  return Search(std::move(p), true /* forceSearch */);
}

bool SearchAPI::SearchInBookmarks(search::BookmarksSearchParams params)
{
  SearchParams p;
  p.m_query = std::move(params.m_query);
  p.m_position = m_delegate.GetCurrentPosition();
  SetViewportIfPossible(p);  // Search request will be delayed if viewport is not available.
  p.m_maxNumResults = SearchParams::kDefaultNumBookmarksResults;
  p.m_mode = Mode::Bookmarks;
  p.m_suggestsEnabled = false;
  p.m_needAddress = false;

  p.m_bookmarksGroupId = params.m_groupId;
  p.m_onResults = BookmarksSearchCallback(m_delegate, std::move(params.m_onResults));

  return Search(std::move(p), true /* forceSearch */);
}

void SearchAPI::PokeSearchInViewport(bool forceSearch)
{
  if (!m_isViewportInitialized || !IsViewportSearchActive())
    return;

  // Copy is intentional here, to skip possible duplicating requests.
  auto params = m_searchIntents[static_cast<size_t>(Mode::Viewport)].m_params;
  SetViewportIfPossible(params);
  params.m_position = m_delegate.GetCurrentPosition();
  params.m_onResults = ViewportSearchCallback(m_viewport, *this, m_onViewportSearchCompleted);

  Search(std::move(params), forceSearch);
}

void SearchAPI::CancelSearch(Mode mode)
{
  ASSERT_NOT_EQUAL(mode, Mode::Count, ());

  if (mode == Mode::Viewport)
    m_delegate.ClearViewportSearchResults();

  auto & intent = m_searchIntents[static_cast<size_t>(mode)];
  intent.m_params.Clear();
  CancelQuery(intent.m_handle);
}

void SearchAPI::CancelAllSearches()
{
  for (size_t i = 0; i < static_cast<size_t>(Mode::Count); ++i)
    CancelSearch(static_cast<Mode>(i));
}

void SearchAPI::RunUITask(std::function<void()> fn)
{
  return m_delegate.RunUITask(std::move(fn));
}

bool SearchAPI::IsViewportSearchActive() const
{
  return !m_searchIntents[static_cast<size_t>(Mode::Viewport)].m_params.m_query.empty();
}

void SearchAPI::ShowViewportSearchResults(Results::ConstIter begin, Results::ConstIter end, bool clear)
{
  return m_delegate.ShowViewportSearchResults(begin, end, clear);
}

void SearchAPI::EnableIndexingOfBookmarksDescriptions(bool enable)
{
  m_engine.EnableIndexingOfBookmarksDescriptions(enable);
}

void SearchAPI::EnableIndexingOfBookmarkGroup(kml::MarkGroupId const & groupId, bool enable)
{
  m_engine.EnableIndexingOfBookmarkGroup(KmlGroupIdToSearchGroupId(groupId), enable);
}

void SearchAPI::OnBookmarksCreated(std::vector<BookmarkInfo> const & marks)
{
  std::vector<BookmarkIdDoc> data;
  AppendBookmarkIdDocs(marks, data);
  m_engine.OnBookmarksCreated(data);
  if (m_bookmarkNames)
    m_bookmarkNames->UpdateTitles(std::move(data));
}

void SearchAPI::OnBookmarksUpdated(std::vector<BookmarkInfo> const & marks)
{
  std::vector<BookmarkIdDoc> data;
  AppendBookmarkIdDocs(marks, data);
  m_engine.OnBookmarksUpdated(data);
  if (m_bookmarkNames)
    m_bookmarkNames->UpdateTitles(std::move(data));
}

void SearchAPI::OnBookmarksDeleted(std::vector<kml::MarkId> const & marks)
{
  std::vector<bookmarks::Id> data;
  AppendBookmarkIds(marks, data);
  m_engine.OnBookmarksDeleted(data);
  if (m_bookmarkNames)
    m_bookmarkNames->Update([ids = std::move(data)]
    {
      BookmarkNameIndex::Changes changes;
      changes.reserve(ids.size());
      for (auto id : ids)
        changes.emplace(id, std::string{});
      return changes;
    });
}

void SearchAPI::OnBookmarksAttached(std::vector<BookmarkGroupInfo> const & groupInfos)
{
  for (auto const & info : groupInfos)
  {
    std::vector<bookmarks::Id> data;
    AppendBookmarkIds(info.m_bookmarkIds, data);
    m_engine.OnBookmarksAttachedToGroup(KmlGroupIdToSearchGroupId(info.m_groupId), data);
  }
}

void SearchAPI::OnBookmarksDetached(std::vector<BookmarkGroupInfo> const & groupInfos)
{
  for (auto const & info : groupInfos)
  {
    std::vector<bookmarks::Id> data;
    AppendBookmarkIds(info.m_bookmarkIds, data);
    m_engine.OnBookmarksDetachedFromGroup(KmlGroupIdToSearchGroupId(info.m_groupId), data);
  }
}

bool SearchAPI::Search(SearchParams params, bool forceSearch)
{
  if (m_delegate.ParseSearchQueryCommand(params))
    return false;

  auto const mode = params.m_mode;
  auto & intent = m_searchIntents[static_cast<size_t>(mode)];

  if (!forceSearch && QueryMayBeSkipped(intent.m_params, params))
    return false;

  intent.m_params = std::move(params);

  // Cancels previous search request (if any) and initiates a new search request.
  CancelQuery(intent.m_handle);

  intent.m_params.m_minDistanceOnMapBetweenResults = m_delegate.GetMinDistanceBetweenResults();

  Search(intent);

  return true;
}

void SearchAPI::Search(SearchIntent & intent)
{
  if (!m_isViewportInitialized)
  {
    intent.m_isDelayed = true;
    return;
  }

  intent.m_handle = m_engine.Search(intent.m_params);
  intent.m_isDelayed = false;
}

void SearchAPI::SetViewportIfPossible(SearchParams & params)
{
  if (m_isViewportInitialized)
    params.m_viewport = m_viewport;
}

void SearchAPI::SetLocale(std::string const & locale)
{
  m_engine.SetLocale(locale);
}

bool SearchAPI::QueryMayBeSkipped(SearchParams const & prevParams, SearchParams const & currParams) const
{
  auto const & prevViewport = prevParams.m_viewport;
  auto const & currViewport = currParams.m_viewport;

  if (!prevParams.IsEqualCommon(currParams))
    return false;

  if (!prevViewport.IsValid() || !IsEqualMercator(prevViewport, currViewport, kDistEqualQueryMercator))
    return false;

  if (prevParams.m_position && currParams.m_position &&
      mercator::DistanceOnEarth(*prevParams.m_position, *currParams.m_position) > kDistEqualQueryMeters)
  {
    return false;
  }

  return true;
}

namespace search
{
namespace
{
// Results farther than this from the viewport center (or than the viewport's half diagonal multiplied by the factor)
// are shown by moving the viewport instead of zooming it out.
double constexpr kFarDistanceMeters = 20000.0;
double constexpr kFarViewportFactor = 2.0;
// Results that fit into a rect of this scale are considered localized and are shown all at once.
int constexpr kLocalizedScale = 15;
double constexpr kMarginFactor = 0.05;

// Mercator size of a square that is shown at |scale| (a tile of the world).
double GetSizeForScale(int scale)
{
  return mercator::Bounds::kRangeX / (1 << scale);
}

// The scale to show a single result at: its feature's own comfort scale (e.g. a city is shown farther than a cafe).
int GetScaleForResult(Result const & result)
{
  if (result.GetResultType() != Result::Type::Feature)
    return scales::GetUpperComfortScale();

  feature::TypesHolder types(feature::GeomType::Point);
  types.Assign(result.GetFeatureType());
  return feature::GetFeatureViewportScale(result.GetFeatureID(), types);
}
}  // namespace

bool AdjustViewportToSearchResults(Results const & results, m2::AnyRectD & viewport)
{
  // Prefer ordinary map matches, even when their error count is unknown.
  // Fit bookmarks only if no map match exists.
  auto const priority = [](Result const & r)
  { return std::pair(r.GetResultType() == Result::Type::Bookmark, r.GetErrorsMade().m_errorsMade); };
  auto best = std::pair(true, ErrorsMade::kInfiniteErrors);
  for (auto const & r : results)
    if (!r.IsSuggest())
      best = std::min(best, priority(r));

  m2::PointD const center = viewport.Center();
  // The viewport may be scrolled past the antimeridian: take the results in the world copy nearest to it.
  auto const nearestCopy = [&center](m2::PointD pt)
  {
    pt.x = mercator::NearestWrapX(pt.x, center.x);
    return pt;
  };

  Result const * top = nullptr;
  m2::PointD topPt, nearestPt;
  double minDistance = std::numeric_limits<double>::max();
  size_t count = 0;
  // Bounding rect of the results in the local coordinates of the viewport.
  m2::RectD bounds;
  for (auto const & r : results)
  {
    if (r.IsSuggest() || priority(r) != best)
      continue;

    m2::PointD const pt = nearestCopy(r.GetFeatureCenter());
    if (viewport.IsPointInside(pt))
      return false;

    if (!top)
    {
      top = &r;
      topPt = pt;
    }
    ++count;
    bounds.Add(viewport.ConvertTo(pt));
    double const dist = center.SquaredLength(pt);
    if (dist < minDistance)
    {
      minDistance = dist;
      nearestPt = pt;
    }
  }

  if (!top)
    return false;

  m2::RectD const local = viewport.GetLocalRect();
  double const farDistance =
      std::max(kFarDistanceMeters,
               kFarViewportFactor * mercator::DistanceOnEarth(center, viewport.ConvertFrom(local.RightTop())));
  if (mercator::DistanceOnEarth(center, nearestPt) <= farDistance)
  {
    // Zoom out symmetrically around the center, keeping the original extents.
    m2::PointD const offset = viewport.ConvertTo(nearestPt) - local.Center();
    viewport.Inflate(std::max(0.0, std::fabs(offset.x) - local.SizeX() / 2),
                     std::max(0.0, std::fabs(offset.y) - local.SizeY() / 2));
  }
  else
  {
    double const localizedSize = GetSizeForScale(kLocalizedScale);
    // Too far and spread to be shown at once: show the top result only, like a tap on it.
    if (bounds.SizeX() > localizedSize || bounds.SizeY() > localizedSize)
    {
      count = 1;
      bounds = m2::RectD(viewport.ConvertTo(topPt), 0.0 /* dx */, 0.0 /* dy */);
    }
    // Show all the results, but not closer than the comfort scale (or the single result's own scale).
    double const minSize = GetSizeForScale(count == 1 ? GetScaleForResult(*top) : scales::GetUpperComfortScale());
    bounds.Inflate(std::max(0.0, (minSize - bounds.SizeX()) / 2), std::max(0.0, (minSize - bounds.SizeY()) / 2));
    viewport = m2::AnyRectD(viewport.GlobalZero(), viewport.Angle(), bounds);
  }

  viewport.Inflate(viewport.GetLocalRect().SizeX() * kMarginFactor, viewport.GetLocalRect().SizeY() * kMarginFactor);
  return true;
}
}  // namespace search
