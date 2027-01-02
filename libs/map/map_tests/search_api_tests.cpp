// NOTE: the purpose of this test is to test interaction between
// SearchAPI and search engine. If you would like to test search
// engine behaviour, please, consider implementing another search
// integration test.

#include "testing/testing.hpp"

#include "generator/generator_tests_support/test_feature.hpp"

#include "search/search_tests_support/test_results_matching.hpp"
#include "search/search_tests_support/test_with_custom_mwms.hpp"

#include "map/bookmarks_search_params.hpp"
#include "map/search_api.hpp"
#include "map/viewport_search_params.hpp"

#include "storage/country_info_getter.hpp"
#include "storage/downloader_search_params.hpp"
#include "storage/storage.hpp"

#include "indexer/classificator.hpp"

#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <utility>

namespace search_api_tests
{
using namespace search::tests_support;
using namespace generator::tests_support;
using namespace search;
using namespace std;
using namespace storage;

namespace
{
using Rules = vector<shared_ptr<MatchingRule>>;

struct TestCafe : public TestPOI
{
public:
  TestCafe(m2::PointD const & center, string const & name, string const & lang) : TestPOI(center, name, lang)
  {
    SetTypes({{"amenity", "cafe"}});
  }

  ~TestCafe() override = default;
};

class Delegate : public SearchAPI::Delegate
{
public:
  ~Delegate() override = default;

  // SearchAPI::Delegate overrides:
  void RunUITask(function<void()> fn) override { fn(); }
};

class SearchAPITest : public generator::tests_support::TestWithCustomMwms
{
public:
  SearchAPITest()
    : m_infoGetter(CountryInfoReader::CreateCountryInfoGetter(GetPlatform()))
    , m_api(m_dataSource, m_storage, *m_infoGetter, 1 /* numThreads */, m_delegate)
  {}

protected:
  Storage m_storage;
  unique_ptr<CountryInfoGetter> m_infoGetter;
  Delegate m_delegate;
  SearchAPI m_api;
};

UNIT_CLASS_TEST(SearchAPITest, MultipleViewportsRequests)
{
  TestCafe cafe1(m2::PointD(0, 0), "cafe 1", "en");
  TestCafe cafe2(m2::PointD(0.5, 0.5), "cafe 2", "en");
  TestCafe cafe3(m2::PointD(10, 10), "cafe 3", "en");
  TestCafe cafe4(m2::PointD(10.5, 10.5), "cafe 4", "en");

  auto const id = BuildCountry("Wonderland", [&](TestMwmBuilder & builder)
  {
    builder.Add(cafe1);
    builder.Add(cafe2);
    builder.Add(cafe3);
    builder.Add(cafe4);
  });

  ViewportSearchParams params;
  params.m_query = "cafe ";
  params.m_inputLocale = "en";

  auto const firstCompletion = make_shared<promise<Results>>();
  auto first = firstCompletion->get_future();
  params.m_onCompleted = [firstCompletion](Results results) { firstCompletion->set_value(std::move(results)); };
  TEST(m_api.SearchInViewport(params), ());
  m_api.OnViewportChanged(m2::RectD(-1, -1, 1, 1));
  TEST(first.wait_for(chrono::seconds(10)) == future_status::ready, ());
  auto const firstResults = first.get();
  TEST(firstResults.IsEndedNormal(), ());
  TEST(MatchResults(m_dataSource, {ExactMatch(id, cafe1), ExactMatch(id, cafe2)}, firstResults), ());

  auto const nextCompletion = make_shared<promise<Results>>();
  auto next = nextCompletion->get_future();
  params.m_onCompleted = [nextCompletion](Results results) { nextCompletion->set_value(std::move(results)); };
  TEST(!m_api.SearchInViewport(params), ());
  m_api.OnViewportChanged(m2::RectD(9, 9, 11, 11));
  TEST(next.wait_for(chrono::seconds(10)) == future_status::ready, ());
  auto const nextResults = next.get();
  TEST(nextResults.IsEndedNormal(), ());
  TEST(MatchResults(m_dataSource, {ExactMatch(id, cafe3), ExactMatch(id, cafe4)}, nextResults), ());
}

UNIT_CLASS_TEST(SearchAPITest, ViewportPastAntimeridian)
{
  TestCafe cafe1(m2::PointD(0, 0), "cafe 1", "en");
  TestCafe cafe2(m2::PointD(0.5, 0.5), "cafe 2", "en");
  TestCafe cafe3(m2::PointD(10, 10), "cafe 3", "en");

  auto const id = BuildCountry("Wonderland", [&](TestMwmBuilder & builder)
  {
    builder.Add(cafe1);
    builder.Add(cafe2);
    builder.Add(cafe3);
  });

  promise<void> promise;
  auto future = promise.get_future();

  ViewportSearchParams params;
  params.m_query = "cafe ";
  params.m_inputLocale = "en";
  params.m_onCompleted = [&](Results const & results)
  {
    TEST(!results.IsEndedCancelled(), ());
    if (!results.IsEndMarker())
      return;

    Rules const rules = {ExactMatch(id, cafe1), ExactMatch(id, cafe2)};
    TEST(MatchResults(m_dataSource, rules, results), ());
    promise.set_value();
  };

  // The map scrolled past the antimeridian reports the viewport shifted by the whole world.
  m_api.OnViewportChanged(m2::RectD(359, -1, 361, 1));
  m_api.SearchInViewport(params);
  future.wait();
}

UNIT_CLASS_TEST(SearchAPITest, CancelBeforeFirstViewport)
{
  int cancelled = 0;
  // The delegate runs UI tasks inline. Each request must finish exactly once without a viewport.
  auto const checkCancellation = [&](Mode mode, auto start)
  {
    cancelled = 0;
    TEST(start(), ());
    TEST_EQUAL(cancelled, 0, ());
    TEST(start(), ());
    TEST_EQUAL(cancelled, 1, ());
    m_api.CancelSearch(mode);
    TEST_EQUAL(cancelled, 2, ());
    m_api.CancelSearch(mode);
    TEST_EQUAL(cancelled, 2, ());
  };

  EverywhereSearchParams params;
  params.m_query = "Warehouse";
  params.m_onResults = [&](Results results)
  {
    TEST(results.IsEndedCancelled(), ());
    TEST_EQUAL(results.GetCount(), 0, ());
    ++cancelled;
  };

  checkCancellation(Mode::Everywhere, [&] { return m_api.SearchEverywhere(params); });

  BookmarksSearchParams bookmarks;
  bookmarks.m_query = "Warehouse";
  bookmarks.m_onResults = [&](BookmarksSearchParams::Results ids, BookmarksSearchParams::Status status)
  {
    TEST_EQUAL(status, BookmarksSearchParams::Status::Cancelled, ());
    TEST(ids.empty(), ());
    ++cancelled;
  };
  checkCancellation(Mode::Bookmarks, [&] { return m_api.SearchInBookmarks(bookmarks); });

  DownloaderSearchParams downloader;
  downloader.m_query = "France";
  downloader.m_onResults = [&](DownloaderSearchResults results)
  {
    TEST(results.m_endMarker, ());
    TEST(results.m_results.empty(), ());
    TEST_EQUAL(results.m_query, downloader.m_query, ());
    ++cancelled;
  };
  checkCancellation(Mode::Downloader, [&] { return m_api.SearchInDownloader(downloader); });
}

UNIT_CLASS_TEST(SearchAPITest, DelayedSearchAndTimeout)
{
  TestCafe cafe(m2::PointD(0, 0), "cafe", "en");
  auto const id = BuildCountry("Wonderland", [&](TestMwmBuilder & builder) { builder.Add(cafe); });

  EverywhereSearchParams params;
  params.m_query = "cafe ";
  params.m_inputLocale = "en";
  auto const start = [&]
  {
    auto const completion = make_shared<promise<Results>>();
    params.m_onResults = [completion](Results results)
    {
      if (results.IsEndMarker())
        completion->set_value(std::move(results));
    };
    TEST(m_api.SearchEverywhere(params), ());
    return completion->get_future();
  };
  auto const check = [&](future<Results> completion)
  {
    TEST(completion.wait_for(chrono::seconds(10)) == future_status::ready, ());
    auto const results = completion.get();
    TEST(results.IsEndedNormal(), ());
    TEST(MatchResults(m_dataSource, {ExactMatch(id, cafe)}, results), ());
  };

  auto delayed = start();
  m_api.OnViewportChanged(m2::RectD(-1, -1, 1, 1));
  check(std::move(delayed));

  // A deadline ends the search normally, unlike explicit cancellation.
  params.m_timeout = chrono::seconds(-1);
  check(start());
}

UNIT_CLASS_TEST(SearchAPITest, BookmarksSearch)
{
  // BookmarkInfo stores a non-owning pointer, so each entry needs its own BookmarkData.
  vector<kml::BookmarkData> data(3);
  kml::SetDefaultStr(data[0].m_name, "R&R dinner");
  kml::SetDefaultStr(data[0].m_description, "They've got a cherry pie there that'll kill ya!");
  kml::SetDefaultStr(data[1].m_name, "Silver Mustang Casino");
  kml::SetDefaultStr(data[1].m_description, "Joyful place, owners Bradley and Rodney are very friendly!");
  kml::SetDefaultStr(data[2].m_name, "Great Northern Hotel");
  kml::SetDefaultStr(data[2].m_description, "Clean place with a reasonable price");

  vector<BookmarkInfo> marks;
  for (kml::MarkId i = 0; i < data.size(); ++i)
    marks.emplace_back(i, &data[i]);
  m_api.EnableIndexingOfBookmarksDescriptions(true);
  m_api.EnableIndexingOfBookmarkGroup(10, true /* enable */);
  m_api.OnBookmarksCreated(marks);
  m_api.OnViewportChanged(m2::RectD(-1, -1, 1, 1));

  auto runTest = [&](string const & query, kml::MarkGroupId const & groupId, vector<kml::MarkId> const & expected)
  {
    promise<vector<kml::MarkId>> idsPromise;
    auto idsFuture = idsPromise.get_future();

    BookmarksSearchParams params;
    params.m_query = query;
    params.m_onResults = [&](vector<kml::MarkId> const & results, BookmarksSearchParams::Status status)
    {
      if (status != BookmarksSearchParams::Status::Completed)
        return;
      idsPromise.set_value(results);
    };
    params.m_groupId = groupId;

    m_api.SearchInBookmarks(params);

    auto const ids = idsFuture.get();
    TEST_EQUAL(ids, expected, ());
  };

  string const query = "gread silver hotel";
  runTest(query, kml::kInvalidMarkGroupId, vector<kml::MarkId>());

  {
    vector<BookmarkGroupInfo> groupInfos;
    groupInfos.emplace_back(kml::MarkGroupId(10), vector<kml::MarkId>({0, 1}));
    groupInfos.emplace_back(kml::MarkGroupId(11), vector<kml::MarkId>({2}));
    m_api.OnBookmarksAttached(groupInfos);
  }

  runTest(query, kml::kInvalidMarkGroupId, vector<kml::MarkId>({1}));
  runTest(query, kml::MarkGroupId(11), {});
  m_api.EnableIndexingOfBookmarkGroup(11, true /* enable */);
  runTest(query, kml::kInvalidMarkGroupId, vector<kml::MarkId>({2, 1}));
  runTest(query, kml::MarkGroupId(11), vector<kml::MarkId>({2}));
  m_api.EnableIndexingOfBookmarkGroup(11, false /* enable */);
  runTest(query, kml::kInvalidMarkGroupId, vector<kml::MarkId>({1}));
  runTest(query, kml::MarkGroupId(11), {});
  m_api.EnableIndexingOfBookmarkGroup(11, true /* enable */);

  {
    vector<BookmarkGroupInfo> groupInfos;
    groupInfos.emplace_back(kml::MarkGroupId(10), vector<kml::MarkId>({1}));
    m_api.OnBookmarksDetached(groupInfos);
  }
  {
    vector<BookmarkGroupInfo> groupInfos;
    groupInfos.emplace_back(kml::MarkGroupId(11), vector<kml::MarkId>({1}));
    m_api.OnBookmarksAttached(groupInfos);
  }
  runTest(query, kml::MarkGroupId(11), vector<kml::MarkId>({2, 1}));

  m_api.ResetBookmarksEngine();
  runTest(query, kml::MarkGroupId(11), {});
}
}  // namespace
}  // namespace search_api_tests
