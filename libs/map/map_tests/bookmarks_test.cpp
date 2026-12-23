#include "testing/testing.hpp"

#include "map/bookmark_helpers.hpp"
#include "map/framework.hpp"
#include "map/track_mark.hpp"

#include "generator/generator_tests_support/test_feature.hpp"
#include "generator/generator_tests_support/test_mwm_builder.hpp"

#include "drape_frontend/drape_engine.hpp"
#include "drape_frontend/drape_frontend_tests/visual_params_fixture.hpp"

#include "search/bookmarks/processor.hpp"
#include "search/emitter.hpp"

#include "indexer/classificator_loader.hpp"
#include "indexer/feature_utils.hpp"
#include "indexer/mwm_set.hpp"

#include "kml/serdes_common.hpp"

#include "platform/gui_thread.hpp"
#include "platform/localization.hpp"
#include "platform/platform.hpp"
#include "platform/platform_tests_support/scoped_dir.hpp"
#include "platform/platform_tests_support/writable_dir_changer.hpp"
#include "platform/preferred_languages.hpp"

#include "coding/internal/file_data.hpp"
#include "coding/string_utf8_multilang.hpp"
#include "coding/zip_creator.hpp"
#include "coding/zip_reader.hpp"

#include "base/cancellable.hpp"
#include "base/file_name_utils.hpp"
#include "base/scope_guard.hpp"
#include "base/thread_safe_queue.hpp"
#include "base/timer.hpp"

#include "std/target_os.hpp"

#include <utf8.h>  // utf8::is_valid

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>  // strlen
#include <ctime>
#include <future>
#include <map>
#include <numeric>  // std::reduce
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace bookmarks_test
{
using namespace std;
using df::test_support::VisualParamsFixture;

static FrameworkParams const kFrameworkParams(false /* m_enableDiffs */);

/// Redirects SettingsDir to a temporary test directory so that bookmark files
/// don't pollute the default data/bookmarks/. The directory is cleaned up on destruction.
class ScopedBookmarksDir
{
public:
  ScopedBookmarksDir()
  {
    auto & platform = GetPlatform();
    m_origSettingsDir = platform.SettingsDir();
    m_testSettingsDir = base::JoinPath(platform.WritableDir(), "test_bookmarks");
    TEST(Platform::MkDirRecursively(base::JoinPath(m_testSettingsDir, "bookmarks")), ());
    platform.SetSettingsDir(m_testSettingsDir);
  }

  ~ScopedBookmarksDir()
  {
    auto const trashDir = base::JoinPath(m_testSettingsDir, std::string{kTrashDirectoryName});
    if (Platform::IsFileExistsByFullPath(trashDir))
      Platform::RmDirRecursively(trashDir);
    GetPlatform().SetSettingsDir(m_origSettingsDir);
    Platform::RmDirRecursively(m_testSettingsDir);
  }

private:
  string m_origSettingsDir;
  string m_testSettingsDir;
};

class BookmarksTestFixture
  : public Platform::ThreadRunner
  , public VisualParamsFixture
{
  ScopedBookmarksDir m_dir;
};

using Runner = BookmarksTestFixture;

char const * kmlString =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
    "<kml xmlns=\"http://earth.google.com/kml/2.2\">"
    "<Document>"
    "<name>MapName</name>"
    "<description><![CDATA[MapDescription]]></description>"
    "<visibility>0</visibility>"
    "<Style id=\"placemark-blue\">"
    "<IconStyle>"
    "<Icon>"
    "<href>https://omaps.app/placemarks/placemark-blue.png</href>"
    "</Icon>"
    "</IconStyle>"
    "</Style>"
    "<Style id=\"placemark-brown\">"
    "<IconStyle>"
    "<Icon>"
    "<href>https://omaps.app/placemarks/placemark-brown.png</href>"
    "</Icon>"
    "</IconStyle>"
    "</Style>"
    "<Style id=\"placemark-green\">"
    "<IconStyle>"
    "<Icon>"
    "<href>https://omaps.app/placemarks/placemark-green.png</href>"
    "</Icon>"
    "</IconStyle>"
    "</Style>"
    "<Style id=\"placemark-orange\">"
    "<IconStyle>"
    "<Icon>"
    "<href>https://omaps.app/placemarks/placemark-orange.png</href>"
    "</Icon>"
    "</IconStyle>"
    "</Style>"
    "<Style id=\"placemark-pink\">"
    "<IconStyle>"
    "<Icon>"
    "<href>https://omaps.app/placemarks/placemark-pink.png</href>"
    "</Icon>"
    "</IconStyle>"
    "</Style>"
    "<Style id=\"placemark-purple\">"
    "<IconStyle>"
    "<Icon>"
    "<href>https://omaps.app/placemarks/placemark-purple.png</href>"
    "</Icon>"
    "</IconStyle>"
    "</Style>"
    "<Style id=\"placemark-red\">"
    "<IconStyle>"
    "<Icon>"
    "<href>https://omaps.app/placemarks/placemark-red.png</href>"
    "</Icon>"
    "</IconStyle>"
    "</Style>"
    "<Placemark>"
    "<name>Nebraska</name>"
    "<description><![CDATA[]]></description>"
    "<styleUrl>#placemark-red</styleUrl>"
    "<Point>"
    "<coordinates>-99.901810,41.492538,0.000000</coordinates>"
    "</Point>"
    "</Placemark>"
    "<Placemark>"
    "<name>Monongahela National Forest</name>"
    "<description><![CDATA[Huttonsville, WV 26273<br>]]></description>"
    "<styleUrl>#placemark-pink</styleUrl>"
    "<TimeStamp>"
    "<when>1986-08-12T07:10:43Z</when>"
    "</TimeStamp>"
    "<Point>"
    "<coordinates>-79.829674,38.627785,0.000000</coordinates>"
    "</Point>"
    "</Placemark>"
    "<Placemark>"
    "<name>From: Минск, Минская область, Беларусь</name>"
    "<description><![CDATA[]]></description>"
    "<styleUrl>#placemark-blue</styleUrl>"
    "<TimeStamp>"
    "<when>1998-03-03T03:04:48+01:30</when>"
    "</TimeStamp>"
    "<Point>"
    "<coordinates>27.566765,53.900047,0</coordinates>"
    "</Point>"
    "</Placemark>"
    "<Placemark>"
    "<name><![CDATA[<MWM & Sons>]]></name>"
    "<description><![CDATA[Amps & <brackets>]]></description>"
    "<styleUrl>#placemark-green</styleUrl>"
    "<TimeStamp>"
    "<when>2048 bytes in two kilobytes - some invalid timestamp</when>"
    "</TimeStamp>"
    "<Point>"
    "<coordinates>27.551532,53.89306</coordinates>"
    "</Point>"
    "</Placemark>"
    "</Document>"
    "</kml>";

#define BM_CALLBACKS                                                            \
  {[]() -> StringsBundle const &                                                \
  {                                                                             \
    static StringsBundle const dummyBundle;                                     \
    return dummyBundle;                                                         \
  },                                                                            \
   static_cast<BookmarkManager::Callbacks::GetSeacrhAPIFn>(nullptr),            \
   static_cast<BookmarkManager::Callbacks::CreatedBookmarksCallback>(nullptr),  \
   static_cast<BookmarkManager::Callbacks::UpdatedBookmarksCallback>(nullptr),  \
   static_cast<BookmarkManager::Callbacks::DeletedBookmarksCallback>(nullptr),  \
   static_cast<BookmarkManager::Callbacks::AttachedBookmarksCallback>(nullptr), \
   static_cast<BookmarkManager::Callbacks::DetachedBookmarksCallback>(nullptr)}

void CheckBookmarks(BookmarkManager const & bmManager, kml::MarkGroupId groupId)
{
  auto const & markIds = bmManager.GetUserMarkIds(groupId);
  TEST_EQUAL(markIds.size(), 4, ());

  auto it = markIds.rbegin();
  Bookmark const * bm = bmManager.GetBookmark(*it++);
  TEST_EQUAL(kml::GetDefaultStr(bm->GetName()), "Nebraska", ());
  TEST_EQUAL(bm->GetColor(), kml::PredefinedColor::Red, ());
  TEST(bm->GetDescription().empty(), ());
  TEST_EQUAL(kml::ToSecondsSinceEpoch(bm->GetTimeStamp()), 0, ());

  bm = bmManager.GetBookmark(*it++);
  TEST_EQUAL(kml::GetDefaultStr(bm->GetName()), "Monongahela National Forest", ());
  TEST_EQUAL(bm->GetColor(), kml::PredefinedColor::Pink, ());
  TEST_EQUAL(bm->GetDescription(), "Huttonsville, WV 26273<br>", ());
  TEST_EQUAL(kml::ToSecondsSinceEpoch(bm->GetTimeStamp()), 524214643, ());

  bm = bmManager.GetBookmark(*it++);
  m2::PointD org = bm->GetPivot();

  double constexpr kEps = 1e-6;
  TEST(AlmostEqualAbs(mercator::XToLon(org.x), 27.566765, kEps), ());
  TEST(AlmostEqualAbs(mercator::YToLat(org.y), 53.900047, kEps), ());
  TEST_EQUAL(kml::GetDefaultStr(bm->GetName()), "From: Минск, Минская область, Беларусь", ());
  TEST_EQUAL(bm->GetColor(), kml::PredefinedColor::Blue, ());
  TEST(bm->GetDescription().empty(), ());
  TEST_EQUAL(kml::ToSecondsSinceEpoch(bm->GetTimeStamp()), 888888888, ());

  bm = bmManager.GetBookmark(*it++);
  org = bm->GetPivot();
  TEST(AlmostEqualAbs(mercator::XToLon(org.x), 27.551532, kEps), ());
  TEST(AlmostEqualAbs(mercator::YToLat(org.y), 53.89306, kEps), ());
  TEST_EQUAL(kml::GetDefaultStr(bm->GetName()), "<MWM & Sons>", ());
  TEST_EQUAL(bm->GetDescription(), "Amps & <brackets>", ());
  TEST_EQUAL(kml::ToSecondsSinceEpoch(bm->GetTimeStamp()), 0, ());
}

FileType GetActiveFileType()
{
  return FileType::Kml;
}

class AreasTestFixture : public Runner
{
  class GuiQueue final : public base::TaskLoop
  {
  public:
    PushResult Push(Task && task) override
    {
      m_tasks.Push(std::move(task));
      return {true, kNoId};
    }
    PushResult Push(Task const & task) override { return Push(Task(task)); }
    void RunNext()
    {
      Task task;
      m_tasks.WaitAndPop(task);
      task();
    }

  private:
    threads::ThreadSafeQueue<Task> m_tasks;
  };

public:
  AreasTestFixture()
  {
    // Pump only this fixture's callbacks, leaving unrelated Qt callbacks untouched.
    auto queue = std::make_unique<GuiQueue>();
    m_gui = queue.get();
    GetPlatform().SetGuiThread(std::move(queue));
  }

  ~AreasTestFixture() { GetPlatform().SetGuiThread(std::make_unique<platform::GuiThread>()); }

  void RunNextGuiTask() { m_gui->RunNext(); }

private:
  GuiQueue * m_gui;
};

// Areas come only from files: a translucent red square with a blue outline and an unfilled triangle.
kml::MarkGroupId CreateAreasCategory(BookmarkManager & manager, std::string const & name,
                                     std::string const & squareTime = {}, std::string const & triangleTime = {})
{
  auto const timestamp = [](std::string const & time)
  { return time.empty() ? std::string{} : "<TimeStamp><when>" + time + "</when></TimeStamp>"; };
  std::string const input = "<kml><Document><name>" + name + R"(</name>
    <Placemark><name>Square</name>)" +
                            timestamp(squareTime) +
                            R"(<Style><LineStyle><color>c0ff0000</color><width>3</width></LineStyle>
      <PolyStyle><color>800000ff</color></PolyStyle></Style>
      <Polygon><outerBoundaryIs><LinearRing><coordinates>1,1 5,1 5,5 1,5 1,1</coordinates>
      </LinearRing></outerBoundaryIs></Polygon></Placemark>
    <Placemark><name>Triangle</name>)" +
                            timestamp(triangleTime) +
                            R"(<Style><PolyStyle><fill>0</fill></PolyStyle></Style>
      <Polygon><outerBoundaryIs><LinearRing><coordinates>10,1 12,1 10,3 10,1</coordinates>
      </LinearRing></outerBoundaryIs></Polygon></Placemark>
  </Document></kml>)";
  auto data = LoadKmlData(MemReader(input.data(), input.size()), FileType::Kml);
  data->m_categoryData.m_lastModified = kml::TimestampClock::now();
  BookmarkManager::KMLDataCollection collection;
  // An empty file name would update a category created without a file.
  collection.emplace_back(name + ".kml", std::move(data));
  manager.CreateCategories(std::move(collection));
  auto const groupId = manager.GetCategoryId(name);
  CHECK_EQUAL(manager.GetAreaIds(groupId).size(), 2, ());
  return groupId;
}

std::pair<kml::AreaId, kml::AreaId> GetSquareAndTriangle(BookmarkManager const & manager, kml::MarkGroupId groupId)
{
  auto const & ids = manager.GetAreaIds(groupId);
  return {*ids.begin(), *std::next(ids.begin())};
}

UNIT_CLASS_TEST(AreasTestFixture, Bookmarks_AreasImportSaveRestartAndDelete)
{
  std::string const input = R"(<kml><Document><name>Survey areas</name>
    <Placemark><name>First</name><Polygon><outerBoundaryIs><LinearRing>
      <coordinates>1,1 5,1 5,5 1,5 1,1</coordinates>
    </LinearRing></outerBoundaryIs><innerBoundaryIs><LinearRing>
      <coordinates>2,2 3,2 3,3 2,3 2,2</coordinates>
    </LinearRing></innerBoundaryIs></Polygon></Placemark>
    <Placemark><name>Second</name><Polygon><outerBoundaryIs><LinearRing>
      <coordinates>10,1 12,1 10,3 10,1</coordinates>
    </LinearRing></outerBoundaryIs></Polygon></Placemark>
  </Document></kml>)";
  for (auto const fileType : {FileType::Kml, FileType::GeoJson})
  {
    auto parsed = LoadKmlData(MemReader(input.data(), input.size()), FileType::Kml);
    TEST(parsed != nullptr, ());
    TEST_EQUAL(parsed->m_areasData.size(), 2, ());
    auto const sourcePath = base::JoinPath(GetPlatform().SettingsDir(),
                                           fileType == FileType::Kml ? "Survey areas.kml" : "Survey areas.geojson");
    auto const expected = parsed->m_areasData;
    TEST(SaveKmlFileSafe(*parsed, sourcePath, fileType), ());

    {
      BookmarkManager manager(BM_CALLBACKS);
      manager.EnableTestMode(true);
      bool imported = false;
      bool finished = false;
      BookmarkManager::AsyncLoadingCallbacks callbacks;
      callbacks.m_onFileSuccess = [&](std::string const &, bool) { imported = true; };
      callbacks.m_onFinished = [&] { finished = true; };
      manager.SetAsyncLoadingCallbacks(std::move(callbacks));
      manager.LoadBookmark(sourcePath, false);
      manager.LoadBookmarks();
      while (!finished)
        RunNextGuiTask();
      TEST(imported, ());
      auto const group = manager.GetCategoryId("Survey areas");
      TEST_NOT_EQUAL(group, kml::kInvalidMarkGroupId, ());
      TEST(!manager.IsCategoryEmpty(group), ());
      auto const & ids = manager.GetAreaIds(group);
      TEST_EQUAL(ids.size(), 2, ());
      TEST_NOT_EQUAL(*ids.begin(), kml::kInvalidAreaId, ());
      TEST(manager.GetCategoryRect(group, false).IsPointInside(mercator::FromLatLon(5, 5)), ());

      auto edit = manager.GetEditSession();
      edit.SetCategoryName(group, "Saved survey areas");
      edit.SetIsVisible(group, false);
    }

    {
      BookmarkManager manager(BM_CALLBACKS);
      manager.EnableTestMode(true);
      bool finished = false;
      BookmarkManager::AsyncLoadingCallbacks callbacks;
      callbacks.m_onFinished = [&] { finished = true; };
      manager.SetAsyncLoadingCallbacks(std::move(callbacks));
      manager.LoadBookmarks();
      while (!finished)
        RunNextGuiTask();
      auto const group = manager.GetCategoryId("Saved survey areas");
      TEST_NOT_EQUAL(group, kml::kInvalidMarkGroupId, ());
      TEST(!manager.IsVisible(group), ());
      auto const ids = manager.GetAreaIds(group);
      TEST_EQUAL(ids.size(), 2, ());
      size_t i = 0;
      for (auto id : ids)
      {
        auto area = *manager.GetArea(id);
        area.m_id = kml::kInvalidAreaId;
        TEST_EQUAL(area, expected[i++], ());
      }

      std::string output;
      MemWriter writer(output);
      TEST(manager.SaveBookmarkCategory(group, writer, FileType::Kml), ());
      auto exported = LoadKmlData(MemReader(output.data(), output.size()), FileType::Kml);
      TEST(exported != nullptr, ());
      TEST_EQUAL(exported->m_areasData, expected, ());
      manager.GetEditSession().DeleteBmCategory(group, true);
      for (auto id : ids)
        TEST(manager.GetArea(id) == nullptr, ());
    }
    TEST(base::DeleteFileX(sourcePath), ());
  }
}

UNIT_CLASS_TEST(AreasTestFixture, Bookmarks_AreaChangesForDrape)
{
  std::string const input = R"(<kml><Document><name>Pending areas</name>
    <Placemark><Polygon><outerBoundaryIs><LinearRing>
      <coordinates>1,1 5,1 5,5 1,5 1,1</coordinates>
    </LinearRing></outerBoundaryIs></Polygon></Placemark>
  </Document></kml>)";
  auto parsed = LoadKmlData(MemReader(input.data(), input.size()), FileType::Kml);
  TEST(parsed != nullptr, ());
  auto const sourcePath = base::JoinPath(GetPlatform().SettingsDir(), "Pending areas.kml");
  TEST(SaveKmlFileSafe(*parsed, sourcePath, FileType::Kml), ());

  BookmarkManager manager(BM_CALLBACKS);
  manager.EnableTestMode(true);
  bool finished = false;
  BookmarkManager::AsyncLoadingCallbacks callbacks;
  callbacks.m_onFinished = [&] { finished = true; };
  manager.SetAsyncLoadingCallbacks(std::move(callbacks));
  manager.LoadBookmark(sourcePath, false);
  manager.LoadBookmarks();
  while (!finished)
    RunNextGuiTask();
  TEST(base::DeleteFileX(sourcePath), ());

  // Without a drape engine, all changes stay pending in one notification.
  auto const group = manager.GetCategoryId("Pending areas");
  auto const & changes = manager.GetDrapeChangesForTests();
  TEST_EQUAL(changes.GetCreatedAreaIds(), manager.GetAreaIds(group), ());

  TEST(changes.GetBecameVisibleGroupIds().contains(group), ());
  manager.GetEditSession().SetIsVisible(group, false);
  TEST(!changes.GetBecameVisibleGroupIds().contains(group), ("Never shown"));
  TEST(!changes.GetBecameInvisibleGroupIds().contains(group), ("Never shown"));
  manager.GetEditSession().SetIsVisible(group, true);
  TEST(changes.GetBecameVisibleGroupIds().contains(group), ());

  // A category reloaded as hidden stays pending as shown, but its areas must wait until it is shown.
  auto const filePath = manager.GetCategoryFileName(group);
  auto data = LoadKmlFile(filePath, FileType::Kml);
  TEST(data != nullptr, ());
  data->m_categoryData.m_visible = false;
  TEST(SaveKmlFileSafe(*data, filePath, FileType::Kml), ());
  finished = false;
  manager.ReloadBookmark(filePath);
  while (!finished)
    RunNextGuiTask();
  TEST(!manager.IsVisible(group), ());
  TEST(changes.GetBecameVisibleGroupIds().contains(group), ());
  auto const update = df::DrapeEngine::CollectUserMarksUpdate(&changes, df::DrapeEngine::UserMarksUpdateMode::Changes,
                                                              settings::Placement::None);
  TEST(update.m_areas->empty(), ());

  manager.GetEditSession().DeleteBmCategory(group, true);
  TEST(changes.GetCreatedAreaIds().empty() && changes.GetRemovedAreaIds().empty(), ("Never reached the drape engine"));
}

UNIT_CLASS_TEST(AreasTestFixture, Bookmarks_AreaExportCapabilitiesAndSnapshots)
{
  std::string const input = R"(<kml><Document><name>Sharing areas</name>
    <Placemark><name>Point</name><Point><coordinates>2,2</coordinates></Point></Placemark>
    <Placemark><name>Line</name><LineString><coordinates>1,1 3,3</coordinates></LineString></Placemark>
    <Placemark><name>Zone</name><Polygon><outerBoundaryIs><LinearRing>
      <coordinates>1,1 4,1 4,4 1,4 1,1</coordinates>
    </LinearRing></outerBoundaryIs></Polygon></Placemark>
    </Document></kml>)";
  auto data = LoadKmlData(MemReader(input.data(), input.size()), FileType::Kml);
  TEST(data != nullptr, ());
  auto const expectedAreas = data->m_areasData;
  BookmarkManager manager(BM_CALLBACKS);
  manager.EnableTestMode(true);
  BookmarkManager::KMLDataCollection collection;
  collection.emplace_back("", std::move(data));
  manager.CreateCategories(std::move(collection));
  auto const group = manager.GetCategoryId("Sharing areas");
  TEST_NOT_EQUAL(group, kml::kInvalidMarkGroupId, ());
  TEST(manager.GetCategoryFileName(group).empty(), ());

  bool finished = false;
  manager.PrepareFileForSharing({group}, [&](BookmarkManager::SharingResult const & result)
  {
    TEST(result.m_code == BookmarkManager::SharingResult::Code::FileError, ());
    TEST(result.m_sharingPath.empty(), ());
    finished = true;
  }, FileType::Gpx);
  while (!finished)
    RunNextGuiTask();
  // Preparing a snapshot assigns a file name, so this also detects work before rejection.
  TEST(manager.GetCategoryFileName(group).empty(), ());

  auto const trackId = *manager.GetTrackIds(group).begin();
  for (auto const type : {FileType::Kml, FileType::Gpx, FileType::GeoJson})
  {
    bool finished = false;
    manager.PrepareTrackFileForSharing(trackId, [&](BookmarkManager::SharingResult const & result)
    {
      TEST(result.m_code == BookmarkManager::SharingResult::Code::Success, (result.m_errorString));
      TEST(base::DeleteFileX(result.m_sharingPath), ());
      finished = true;
    }, type);
    while (!finished)
      RunNextGuiTask();
  }

  finished = false;
  manager.PrepareFileForSharing({group}, [&](BookmarkManager::SharingResult const & result)
  {
    TEST(result.m_code == BookmarkManager::SharingResult::Code::Success, (result.m_errorString));
    SCOPE_GUARD(deleteFile, [&] { base::DeleteFileX(result.m_sharingPath); });
    auto const loaded = LoadKmlFile(result.m_sharingPath, FileType::GeoJson);
    TEST(loaded != nullptr, ());
    TEST_EQUAL(loaded->m_areasData, expectedAreas, ());
    TEST_EQUAL(loaded->m_bookmarksData.size(), 1, ());
    TEST_EQUAL(loaded->m_tracksData.size(), 1, ());
    finished = true;
  }, FileType::GeoJson);
  while (!finished)
    RunNextGuiTask();

  finished = false;
  manager.PrepareFileForSharing({group}, [&](BookmarkManager::SharingResult const & result)
  {
    TEST(result.m_code == BookmarkManager::SharingResult::Code::Success, (result.m_errorString));
    SCOPE_GUARD(deleteArchive, [&] { base::DeleteFileX(result.m_sharingPath); });
    ZipFileReader::FileList files;
    ZipFileReader::FilesList(result.m_sharingPath, files);
    TEST_EQUAL(files.size(), 1, ());
    auto const path = base::JoinPath(GetPlatform().SettingsDir(), "exported-areas.kml");
    SCOPE_GUARD(deleteFile, [&] { base::DeleteFileX(path); });
    ZipFileReader::UnzipFile(result.m_sharingPath, files.front().first, path);
    auto const loaded = LoadKmlFile(path, FileType::Kml);
    TEST(loaded != nullptr, ());
    TEST_EQUAL(loaded->m_areasData, expectedAreas, ());
    TEST_EQUAL(loaded->m_bookmarksData.size(), 1, ());
    TEST_EQUAL(loaded->m_tracksData.size(), 1, ());
    finished = true;
  }, FileType::Kml);
  while (!finished)
    RunNextGuiTask();
}

UNIT_CLASS_TEST(Runner, Bookmarks_AreaEditsReachDrape)
{
  BookmarkManager manager(BM_CALLBACKS);
  manager.EnableTestMode(true);
  auto const group = CreateAreasCategory(manager, "Edited areas");
  auto const [square, triangle] = GetSquareAndTriangle(manager, group);
  TEST_EQUAL(manager.GetAreaGroupId(square), group, ());
  auto const & changes = manager.GetDrapeChangesForTests();

  auto const squareColor = GetAreaColor(manager.GetArea(square)->m_style);
  manager.GetEditSession().SetAreaParams(square, "Square", {} /* description */, squareColor);
  TEST(changes.GetUpdatedAreaIds().empty(), ("A created area is sent anyway"));
  manager.ResetDrapeChangesForTests();  // The renderer has already received the areas.

  {
    auto es = manager.GetEditSession();
    es.SetAreaParams(square, "Renamed", "Notes", squareColor);
    // An unchanged visibility doesn't resend the area.
    es.SetAreaVisibility(triangle, true);
  }
  TEST(changes.GetUpdatedAreaIds().empty(), ("The renderer draws no texts"));
  TEST(changes.GetUpdatedGroupIds().contains(group), ("The category is saved"));
  manager.ResetDrapeChangesForTests();

  manager.GetEditSession().SetAreaParams(square, {} /* name */, {} /* description */, dp::Color(0x11, 0x22, 0x33));
  TEST_EQUAL(changes.GetUpdatedAreaIds(), kml::AreaIdSet({square}), ());
  TEST(changes.GetUpdatedGroupIds().contains(group), ("The category is saved and sent"));
  using Mode = df::DrapeEngine::UserMarksUpdateMode;
  auto update = df::DrapeEngine::CollectUserMarksUpdate(&changes, Mode::Changes, settings::Placement::None);
  TEST_EQUAL(update.m_areas->size(), 1, ());
  TEST(update.m_areas->contains(square), ());

  manager.GetEditSession().SetAreaVisibility(triangle, false);
  TEST(!manager.GetArea(triangle)->m_visible, ());
  TEST_EQUAL(changes.GetUpdatedAreaIds(), kml::AreaIdSet({square, triangle}), ());

  // Deleting an edited area leaves only its removal.
  manager.GetEditSession().DeleteArea(square);
  TEST_EQUAL(changes.GetUpdatedAreaIds(), kml::AreaIdSet({triangle}), ());
  TEST(changes.GetRemovedAreaIds().contains(square), ());
  TEST(manager.GetArea(square) == nullptr, ());
  TEST_EQUAL(manager.GetAreaGroupId(square), kml::kInvalidMarkGroupId, ());
  TEST_EQUAL(manager.GetAreaIds(group), kml::AreaIdSet({triangle}), ());
  update = df::DrapeEngine::CollectUserMarksUpdate(&changes, Mode::Changes, settings::Placement::None);
  TEST_EQUAL(update.m_removedIds->m_areaIds, kml::AreaIdCollection({square}), ());
  TEST_EQUAL(update.m_groups.at(group)->m_areaIds, kml::AreaIdCollection({triangle}), ());
}

UNIT_CLASS_TEST(Runner, Bookmarks_AreaMoveResendsIt)
{
  BookmarkManager manager(BM_CALLBACKS);
  manager.EnableTestMode(true);
  auto const from = CreateAreasCategory(manager, "Hidden areas");
  auto const to = manager.CreateBookmarkCategory("Shown areas", false /* autoSave */);
  auto const [square, triangle] = GetSquareAndTriangle(manager, from);
  manager.GetEditSession().SetIsVisible(from, false);
  manager.ResetDrapeChangesForTests();

  manager.GetEditSession().MoveBookmarksAndTracks({} /* bookmarkIds */, {} /* trackIds */, {square}, to);
  TEST_EQUAL(manager.GetAreaGroupId(square), to, ());
  TEST_EQUAL(manager.GetAreaIds(from), kml::AreaIdSet({triangle}), ());
  TEST_EQUAL(manager.GetAreaIds(to), kml::AreaIdSet({square}), ());
  TEST_EQUAL(manager.LastEditedBMCategory(), to, ());

  // The hidden category never sent the area to the renderer.
  auto const & changes = manager.GetDrapeChangesForTests();
  TEST(changes.GetUpdatedGroupIds().contains(from) && changes.GetUpdatedGroupIds().contains(to), ());
  auto const update = df::DrapeEngine::CollectUserMarksUpdate(&changes, df::DrapeEngine::UserMarksUpdateMode::Changes,
                                                              settings::Placement::None);
  TEST_EQUAL(update.m_areas->size(), 1, ());
  TEST(update.m_areas->contains(square), ());
  TEST_EQUAL(update.m_groups.at(to)->m_areaIds, kml::AreaIdCollection({square}), ());
}

UNIT_TEST(Bookmarks_AreaColor)
{
  kml::AreaStyle style;
  style.m_fillColor = 0xFF000080;
  style.m_outlineColor = 0x0000FFC0;
  style.m_outlineWidth = 3;
  TEST_EQUAL(GetAreaColor(style), dp::Color(0xFF, 0, 0), ());

  SetAreaColor(style, dp::Color(0x11, 0x22, 0x33, 0xFF));
  TEST_EQUAL(style.m_fillColor, 0x11223380, ("Opacities are kept"));
  TEST_EQUAL(style.m_outlineColor, 0x112233C0, ());
  TEST_EQUAL(style.m_outlineWidth, 3, ());
  TEST(style.m_fill && style.m_outline, ());
  TEST_EQUAL(GetAreaColor(style), dp::Color(0x11, 0x22, 0x33), ());

  // Without a fill an area shows its outline color.
  style.m_outlineColor = 0x445566FF;
  style.m_fillColor = 0x11223300;
  TEST_EQUAL(GetAreaColor(style), dp::Color(0x44, 0x55, 0x66), ());
  style.m_fillColor = 0x11223380;
  style.m_fill = false;
  TEST_EQUAL(GetAreaColor(style), dp::Color(0x44, 0x55, 0x66), ());
}

UNIT_CLASS_TEST(Runner, Bookmarks_AreaEditsAreSaved)
{
  BookmarkManager manager(BM_CALLBACKS);
  manager.EnableTestMode(true);
  auto const group = CreateAreasCategory(manager, "Saved areas");
  auto const [square, triangle] = GetSquareAndTriangle(manager, group);
  auto const color = dp::Color(0x11, 0x22, 0x33);
  {
    auto es = manager.GetEditSession();
    es.SetAreaParams(square, "Renamed", "Notes", GetAreaColor(manager.GetArea(square)->m_style));
    es.SetAreaVisibility(square, false);
    es.SetBookmarksAndTracksColor({} /* bookmarkIds */, {} /* trackIds */, {square, triangle}, color);
  }
  auto const & edited = *manager.GetArea(square);
  TEST_EQUAL(GetAreaColor(edited.m_style), color, ());
  TEST_EQUAL(edited.m_style.m_fillColor, 0x11223380, ());
  TEST_EQUAL(edited.m_style.m_outlineColor, 0x112233C0, ());
  TEST_EQUAL(GetAreaColor(manager.GetArea(triangle)->m_style), color, ("The outline of an unfilled area"));

  auto const check = [&](kml::FileData const & loaded, FileType fileType)
  {
    TEST_EQUAL(loaded.m_areasData.size(), 2, (fileType));
    auto const & area = loaded.m_areasData.front();
    TEST_EQUAL(kml::GetDefaultStr(area.m_name), "Renamed", (fileType));
    TEST_EQUAL(kml::GetDefaultStr(area.m_description), "Notes", (fileType));
    TEST(!area.m_visible, (fileType));
    TEST(area.m_style == edited.m_style, (fileType));
    // GeoJSON stores no fill color of an unfilled area.
    TEST_EQUAL(GetAreaColor(loaded.m_areasData.back().m_style), color, (fileType));
  };

  std::string output;
  MemWriter writer(output);
  TEST(manager.SaveBookmarkCategory(group, writer, FileType::Kml), ());
  auto const loaded = LoadKmlData(MemReader(output.data(), output.size()), FileType::Kml);
  TEST(loaded != nullptr, ());
  check(*loaded, FileType::Kml);

  auto const path = base::JoinPath(GetPlatform().TmpDir(), "Saved areas.geojson");
  SCOPE_GUARD(deleteFile, [&] { base::DeleteFileX(path); });
  TEST(SaveKmlFileSafe(*loaded, path, FileType::GeoJson), ());
  auto const geoJson = LoadKmlFile(path, FileType::GeoJson);
  TEST(geoJson != nullptr, ());
  check(*geoJson, FileType::GeoJson);
}

UNIT_CLASS_TEST(Runner, Bookmarks_AreaRenameKeepsItsColors)
{
  BookmarkManager manager(BM_CALLBACKS);
  manager.EnableTestMode(true);
  auto const group = CreateAreasCategory(manager, "Renamed areas");
  auto const square = GetSquareAndTriangle(manager, group).first;
  auto const & area = *manager.GetArea(square);
  auto const style = area.m_style;

  manager.GetEditSession().SetAreaParams(square, "Renamed", "Notes", GetAreaColor(style));
  TEST_EQUAL(kml::GetDefaultStr(area.m_name), "Renamed", ());
  TEST_EQUAL(kml::GetDefaultStr(area.m_description), "Notes", ());
  TEST(area.m_style == style, ("The blue outline of the red square is kept"));

  manager.GetEditSession().SetAreaParams(square, "Renamed", "Notes", dp::Color(0x11, 0x22, 0x33));
  TEST_EQUAL(area.m_style.m_fillColor, 0x11223380, ());
  TEST_EQUAL(area.m_style.m_outlineColor, 0x112233C0, ());
}

UNIT_CLASS_TEST(Runner, Bookmarks_AreaEditReplacesTranslations)
{
  BookmarkManager manager(BM_CALLBACKS);
  manager.EnableTestMode(true);
  auto const french = StringUtf8Multilang::GetLangIndex("fr");
  // Areas get translations only from files.
  auto const import = [&manager](std::string const & categoryName)
  {
    auto const input = "<kml xmlns:mwm=\"https://omaps.app\"><Document><name>" + categoryName + R"(</name>
      <Placemark><name>Meadow</name><description>Original notes</description>
        <Polygon><outerBoundaryIs><LinearRing><coordinates>1,1 5,1 5,5 1,5 1,1</coordinates>
        </LinearRing></outerBoundaryIs></Polygon>
        <ExtendedData>
          <mwm:name><mwm:lang code="default">Meadow</mwm:lang><mwm:lang code="fr">Prairie</mwm:lang></mwm:name>
          <mwm:description><mwm:lang code="default">Original notes</mwm:lang>
            <mwm:lang code="fr">Notes en français</mwm:lang></mwm:description>
        </ExtendedData></Placemark>
      </Document></kml>)";
    BookmarkManager::KMLDataCollection collection;
    collection.emplace_back(categoryName + ".kml", LoadKmlData(MemReader(input.data(), input.size()), FileType::Kml));
    manager.CreateCategories(std::move(collection));
    return manager.GetCategoryId(categoryName);
  };
  auto const save = [&manager](kml::MarkGroupId group)
  {
    std::string output;
    MemWriter writer(output);
    TEST(manager.SaveBookmarkCategory(group, writer, FileType::Kml), ());
    auto loaded = LoadKmlData(MemReader(output.data(), output.size()), FileType::Kml);
    TEST(loaded != nullptr, ());
    return std::move(loaded->m_areasData.front());
  };

  auto group = import("Renamed");
  auto areaId = *manager.GetAreaIds(group).begin();
  auto const color = GetAreaColor(manager.GetArea(areaId)->m_style);
  TEST_EQUAL(manager.GetArea(areaId)->m_name.at(french), "Prairie", ());
  manager.GetEditSession().SetAreaParams(areaId, "Field", {} /* description */, color);
  auto area = save(group);
  TEST_EQUAL(area.m_name, kml::LocalizableString({{kml::kDefaultLangCode, "Field"}}), ());
  TEST_EQUAL(kml::GetDefaultStr(area.m_description), "Original notes", ("Untouched notes are kept"));
  TEST_EQUAL(area.m_description.at(french), "Notes en français", ());

  group = import("Cleared");
  areaId = *manager.GetAreaIds(group).begin();
  manager.GetEditSession().SetAreaParams(areaId, {} /* name */, "" /* description */, color);
  area = save(group);
  TEST(area.m_description.empty(), ("Cleared notes leave no translation"));
  TEST_EQUAL(area.m_name.at(french), "Prairie", ());
}

UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_ShowAreaUnhidesIt)
{
  ScopedBookmarksDir scopedDir;
  Framework fm(kFrameworkParams, false /* loadMaps */);
  BookmarkManager & bmManager = fm.GetBookmarkManager();
  bmManager.EnableTestMode(true);
  auto const group = CreateAreasCategory(bmManager, "Hidden areas");
  auto const [square, triangle] = GetSquareAndTriangle(bmManager, group);
  {
    auto es = bmManager.GetEditSession();
    es.SetAreaVisibility(square, false);
    es.SetAreaVisibility(triangle, false);
    es.SetIsVisible(group, false);
  }

  fm.ShowArea(square);
  TEST(bmManager.IsVisible(group), ());
  TEST(bmManager.GetArea(square)->m_visible, ());
  TEST(!bmManager.GetArea(triangle)->m_visible, ("Only the shown area"));
}

UNIT_CLASS_TEST(Runner, Bookmarks_AreaCategoryBoundsPreservePolygonFootprints)
{
  std::string const narrow = R"(<Placemark><MultiGeometry>
    <Polygon><outerBoundaryIs><LinearRing>
      <coordinates>179,-10 180,-10 180,10 179,10 179,-10</coordinates>
    </LinearRing></outerBoundaryIs></Polygon>
    <Polygon><outerBoundaryIs><LinearRing>
      <coordinates>-180,-10 -179,-10 -179,10 -180,10 -180,-10</coordinates>
    </LinearRing></outerBoundaryIs></Polygon>
    </MultiGeometry></Placemark>)";
  std::string const mixed = R"(
    <Placemark><Point><coordinates>179.5,0</coordinates></Point></Placemark>
    <Placemark><Point><coordinates>-179.5,0</coordinates></Point></Placemark>
    <Placemark><LineString><coordinates>-179.75,0 -179.5,1</coordinates></LineString></Placemark>)";
  std::string const wide = R"(<Placemark><Polygon><outerBoundaryIs><LinearRing>
    <coordinates>-170,-10 170,-10 170,10 -170,10 -170,-10</coordinates>
    </LinearRing></outerBoundaryIs></Polygon></Placemark>)";
  std::string const wideWithMidpoints = R"(<Placemark><Polygon><outerBoundaryIs><LinearRing>
    <coordinates>-170,-10 0,-10 170,-10 170,10 0,10 -170,10 -170,-10</coordinates>
    </LinearRing></outerBoundaryIs></Polygon></Placemark>
    <Placemark><Point><coordinates>160,0</coordinates></Point></Placemark>)";
  std::string const wholeWorld = R"(<Placemark><Polygon><outerBoundaryIs><LinearRing>
    <coordinates>-180,-10 180,-10 180,10 -180,10 -180,-10</coordinates>
    </LinearRing></outerBoundaryIs></Polygon></Placemark>)";
  std::string const independent = narrow + R"(<Placemark><Polygon><outerBoundaryIs><LinearRing>
    <coordinates>-177,-5 -176,-5 -176,5 -177,5 -177,-5</coordinates>
    </LinearRing></outerBoundaryIs></Polygon></Placemark>)";
  std::string const areaFree = R"(
    <Placemark><Point><coordinates>-10,0</coordinates></Point></Placemark>
    <Placemark><Point><coordinates>10,0</coordinates></Point></Placemark>
    <Placemark><LineString><coordinates>-5,0 5,1</coordinates></LineString></Placemark>)";
  std::string const outsideHole = R"(<Placemark><Polygon>
    <outerBoundaryIs><LinearRing><coordinates>0,0 4,0 4,4 0,4 0,0</coordinates></LinearRing></outerBoundaryIs>
    <innerBoundaryIs><LinearRing><coordinates>10,0 12,0 12,2 10,2 10,0</coordinates></LinearRing></innerBoundaryIs>
    </Polygon></Placemark>)";
  std::string const seamBookmarks = R"(
    <Placemark><Point><coordinates>-179.5,0</coordinates></Point></Placemark>
    <Placemark><Point><coordinates>179.5,0</coordinates></Point></Placemark>)";
  auto const rectangle = [](int lon)
  {
    auto const west = std::to_string(lon);
    auto const east = std::to_string(lon + 1);
    return "<Placemark><Polygon><outerBoundaryIs><LinearRing><coordinates>" + west + ",0 " + east + ",0 " + east +
           ",1 " + west + ",1 " + west + ",0</coordinates></LinearRing></outerBoundaryIs></Polygon></Placemark>";
  };
  std::vector<std::pair<std::string, double>> const cases = {{narrow, 360},
                                                             {narrow + mixed, 360},
                                                             {wide, 340},
                                                             {wideWithMidpoints, 340},
                                                             {wide + mixed, 359.25},
                                                             {wholeWorld, 360},
                                                             {independent, 360},
                                                             {areaFree, 20},
                                                             {outsideHole, 12},
                                                             {seamBookmarks, 359},
                                                             {seamBookmarks + rectangle(170), 359},
                                                             {rectangle(-101) + rectangle(100) + rectangle(0), 202},
                                                             {rectangle(-101) + rectangle(0) + rectangle(100), 202}};
  for (auto const & [geometry, width] : cases)
  {
    BookmarkManager manager(BM_CALLBACKS);
    manager.EnableTestMode(true);
    auto const input = "<kml><Document><name>Bounds</name>" + geometry + "</Document></kml>";
    auto data = LoadKmlData(MemReader(input.data(), input.size()), FileType::Kml);
    TEST(data != nullptr, ());
    BookmarkManager::KMLDataCollection collection;
    collection.emplace_back("", std::move(data));
    manager.CreateCategories(std::move(collection));
    auto const group = manager.GetCategoryId("Bounds");
    auto const rect = manager.GetCategoryRect(group, false);
    TEST_ALMOST_EQUAL_ABS(rect.SizeX(), width, 1e-8, (geometry));
    TEST_GREATER_OR_EQUAL(rect.Center().x, -180, ());
    TEST_LESS(rect.Center().x, 180, ());
  }
}

UNIT_CLASS_TEST(Runner, Bookmarks_ImportKML)
{
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  BookmarkManager::KMLDataCollection kmlDataCollection;

  kmlDataCollection.emplace_back("" /* filePath */,
                                 LoadKmlData(MemReader(kmlString, strlen(kmlString)), FileType::Kml));
  TEST(kmlDataCollection.back().second, ());
  bmManager.CreateCategories(std::move(kmlDataCollection));
  TEST_EQUAL(bmManager.GetBmGroupsCount(), 1, ());

  auto const groupId = bmManager.GetUnsortedBmGroupsIdList().front();
  CheckBookmarks(bmManager, groupId);

  // Name should be overridden from the KML
  TEST_EQUAL(bmManager.GetCategoryName(groupId), "MapName", ());
  TEST_EQUAL(bmManager.IsVisible(groupId), false, ());
}

UNIT_TEST(BookmarkImport_CreatesDirectory)
{
  auto & platform = GetPlatform();
  auto const originalSettingsDir = platform.SettingsDir();
  SCOPE_GUARD(restoreSettingsDir, [&] { platform.SetSettingsDir(originalSettingsDir); });

  kml::FileData data;
  kml::SetDefaultStr(data.m_categoryData.m_name, "Cold import");
  auto & bookmark = data.m_bookmarksData.emplace_back();
  kml::SetDefaultStr(bookmark.m_name, "Test point");
  bookmark.m_point = {1.0, 2.0};

  for (auto const fileType :
       {FileType::Kml, FileType::Gpx, FileType::GeoJson, FileType::Json, FileType::Kmz, FileType::Kmb})
  {
    auto const testDir =
        base::JoinPath(platform.WritableDir(), "bookmark_import" + std::string(GetFileTypeExtension(fileType)));
    platform::tests_support::ScopedDirCleanup const cleanup(testDir);
    platform.SetSettingsDir(testDir);
    auto const sourcePath = base::JoinPath(testDir, "input" + std::string(GetFileTypeExtension(fileType)));
    if (fileType == FileType::Kmz)
    {
      auto const kmlPath = base::JoinPath(testDir, "input.kml");
      TEST(SaveKmlFileSafe(data, kmlPath, FileType::Kml), ());
      TEST(CreateZipFromFiles({kmlPath}, sourcePath), ());
    }
    else
      TEST(SaveKmlFileSafe(data, sourcePath, fileType), (fileType));

    TEST(!Platform::IsFileExistsByFullPath(GetBookmarksDirectory()), (fileType));
    auto const paths = GetKMLOrGPXFilesPathsToLoad(sourcePath);
    TEST_EQUAL(paths.size(), 1, (fileType));
    auto const importedType = fileType == FileType::Kmz || fileType == FileType::Kmb ? FileType::Kml : fileType;
    auto const imported = LoadKmlFile(paths[0], importedType);
    TEST(imported != nullptr, (fileType));
    TEST_EQUAL(imported->m_bookmarksData.size(), 1, (fileType));
    TEST_EQUAL(kml::GetDefaultStr(imported->m_bookmarksData[0].m_name), "Test point", (fileType));
  }
}

UNIT_CLASS_TEST(Runner, Bookmarks_ExportKML)
{
  string const ext = ".kmb";
  string const fileName = base::JoinPath(GetBookmarksDirectory(), "UnitTestBookmarks" + ext);
  SCOPE_GUARD(fileDeleter, [&]() { (void)base::DeleteFileX(fileName); });

  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  BookmarkManager::KMLDataCollection kmlDataCollection1;
  kmlDataCollection1.emplace_back("", LoadKmlData(MemReader(kmlString, strlen(kmlString)), FileType::Kml));
  bmManager.CreateCategories(std::move(kmlDataCollection1));
  TEST_EQUAL(bmManager.GetBmGroupsCount(), 1, ());

  auto const groupId1 = bmManager.GetUnsortedBmGroupsIdList().front();
  CheckBookmarks(bmManager, groupId1);

  TEST_EQUAL(bmManager.IsVisible(groupId1), false, ());

  // Change visibility
  bmManager.GetEditSession().SetIsVisible(groupId1, true);
  TEST_EQUAL(bmManager.IsVisible(groupId1), true, ());

  {
    FileWriter writer(fileName);
    bmManager.SaveBookmarkCategory(groupId1, writer, GetActiveFileType());
  }

  bmManager.GetEditSession().ClearGroup(groupId1);
  TEST_EQUAL(bmManager.GetUserMarkIds(groupId1).size(), 0, ());

  bmManager.GetEditSession().DeleteBmCategory(groupId1, true);
  TEST_EQUAL(bmManager.HasBmCategory(groupId1), false, ());
  TEST_EQUAL(bmManager.GetBmGroupsCount(), 0, ());

  BookmarkManager::KMLDataCollection kmlDataCollection2;
  kmlDataCollection2.emplace_back("", LoadKmlData(FileReader(fileName), GetActiveFileType()));
  TEST(kmlDataCollection2.back().second, ());

  bmManager.CreateCategories(std::move(kmlDataCollection2));
  TEST_EQUAL(bmManager.GetBmGroupsCount(), 1, ());

  auto const groupId2 = bmManager.GetUnsortedBmGroupsIdList().front();
  CheckBookmarks(bmManager, groupId2);
  TEST_EQUAL(bmManager.IsVisible(groupId2), true, ());

  bmManager.GetEditSession().DeleteBmCategory(groupId2, true);
  TEST_EQUAL(bmManager.HasBmCategory(groupId2), false, ());

  BookmarkManager::KMLDataCollection kmlDataCollection3;
  kmlDataCollection3.emplace_back(fileName, LoadKmlFile(fileName, GetActiveFileType()));
  TEST(kmlDataCollection3.back().second, ());

  bmManager.CreateCategories(std::move(kmlDataCollection3), true /* autoSave */);
  TEST_EQUAL(bmManager.GetBmGroupsCount(), 1, ());

  auto const groupId3 = bmManager.GetUnsortedBmGroupsIdList().front();
  CheckBookmarks(bmManager, groupId3);

  TEST(bmManager.SaveBookmarkCategory(groupId3), ());
  // old file shouldn't be deleted if we save bookmarks with new category name
  uint64_t dummy;
  TEST(base::GetFileSize(fileName, dummy), ());
}

namespace
{
double constexpr kTrackDistance = 10.0;
m2::PointD constexpr kTrackPoint(0.5, 0.0);

kml::TrackData MakeTrackData(m2::PointD const & from, m2::PointD const & to)
{
  kml::TrackData trackData;
  trackData.m_layers.push_back(kml::TrackLayer());
  trackData.m_geometry.AddLine({{from, 1}, {to, 2}});
  trackData.m_geometry.AddTimestamps({});
  return trackData;
}

kml::TrackData MakeLineTrackData()
{
  return MakeTrackData({0.0, 0.0}, {1.0, 0.0});
}

kml::TrackId CreateLineTrack(BookmarkManager & manager, kml::MarkGroupId category)
{
  auto session = manager.GetEditSession();
  auto const id = session.CreateTrack(MakeLineTrackData())->GetId();
  session.AttachTrack(id, category);
  return id;
}

void SelectTrack(BookmarkManager & manager, kml::TrackId trackId)
{
  manager.SetTrackSelectionInfo({trackId, kTrackPoint, kTrackDistance}, false /* notifyListeners */);
  manager.OnTrackSelected(trackId);
}

UNIT_CLASS_TEST(Runner, Bookmarks_ReloadPreservesCategoryIdentityAndMetadata)
{
  auto const filePath = base::JoinPath(GetBookmarksDirectory(), "reload_metadata.kml");
  SCOPE_GUARD(fileDeleter, [&]() { (void)base::DeleteFileX(filePath); });
  auto makeFileData =
      [](std::string const & name, std::string const & description, std::time_t modified, size_t bookmarkCount)
  {
    auto data = LoadKmlData(MemReader(kmlString, std::strlen(kmlString)), FileType::Kml);
    TEST(data, ());
    kml::SetDefaultStr(data->m_categoryData.m_name, name);
    kml::SetDefaultStr(data->m_categoryData.m_description, description);
    data->m_categoryData.m_lastModified = kml::TimestampClock::from_time_t(modified);
    data->m_bookmarksData.resize(bookmarkCount);
    data->m_tracksData.push_back(MakeLineTrackData());
    return data;
  };

  auto initialData = makeFileData("MapName", "initial", 1000, 2);
  TEST(SaveKmlFileSafe(*initialData, filePath, FileType::Kml), ());
  TEST(Platform::SetFileModificationTime(filePath, 5000), ());

  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);
  auto loadFile = [&](bool autoSave)
  {
    auto data = LoadKmlData(FileReader(filePath), FileType::Kml);
    TEST(data, ());
    BookmarkManager::KMLDataCollection collection;
    collection.emplace_back(filePath, std::move(data));
    bmManager.CreateCategories(std::move(collection), autoSave);
  };
  loadFile(true /* autoSave */);
  TEST_EQUAL(Platform::GetFileModificationTime(filePath), 5000, ("Loading must not rewrite the source file"));

  auto const groupId = bmManager.GetCategoryByFileName(filePath);
  TEST_NOT_EQUAL(groupId, kml::kInvalidMarkGroupId, ());
  TEST_EQUAL(bmManager.GetUserMarkIds(groupId).size(), 2, ());
  TEST_EQUAL(bmManager.GetTrackIds(groupId).size(), 1, ());
  TEST(!bmManager.IsVisible(groupId), ());
  auto oldBookmarkId = *bmManager.GetUserMarkIds(groupId).begin();
  auto oldTrackId = *bmManager.GetTrackIds(groupId).begin();

  auto reload =
      [&](std::string const & name, std::string const & description, std::time_t modified, size_t bookmarkCount)
  {
    SelectTrack(bmManager, oldTrackId);
    TEST(bmManager.GetTrack(oldTrackId)->IsSelected(), ());
    auto data = makeFileData(name, description, modified, bookmarkCount);
    data->m_categoryData.m_visible = true;
    TEST(SaveKmlFileSafe(*data, filePath, FileType::Kml), ());
    TEST(Platform::SetFileModificationTime(filePath, 5000), ());

    loadFile(true /* autoSave */);

    auto const & categoryData = bmManager.GetCategoryData(groupId);
    TEST_EQUAL(bmManager.GetBmGroupsCount(), 1, ());
    TEST_EQUAL(categoryData.m_id, groupId, ());
    TEST_EQUAL(bmManager.GetCategoryByFileName(filePath), groupId, ());
    TEST_EQUAL(bmManager.GetCategoryName(groupId), name, ());
    TEST_EQUAL(kml::GetDefaultStr(categoryData.m_description), description, ());
    TEST_EQUAL(categoryData.m_lastModified, kml::TimestampClock::from_time_t(modified), ());
    TEST(bmManager.IsVisible(groupId), ());
    TEST_EQUAL(bmManager.GetUserMarkIds(groupId).size(), bookmarkCount, ());
    TEST_EQUAL(bmManager.GetTrackIds(groupId).size(), 1, ());
    TEST(!bmManager.HasBookmark(oldBookmarkId), ());
    TEST(!bmManager.HasTrack(oldTrackId), ());

    TEST_EQUAL(Platform::GetFileModificationTime(filePath), 5000, ());
    oldBookmarkId = *bmManager.GetUserMarkIds(groupId).begin();
    oldTrackId = *bmManager.GetTrackIds(groupId).begin();
    TEST(!bmManager.GetTrack(oldTrackId)->IsSelected(), ("Reloaded tracks do not inherit a stale selection"));
    bmManager.OnTrackDeselected();
  };

  reload("MapName", "same name", 2000, 1);
  reload("Renamed", "new name", 3000, 2);

  auto const otherId = bmManager.CreateBookmarkCategory("Taken", false /* autoSave */);
  auto conflictingData = makeFileData("Taken", "conflicting name", 4000, 1);
  TEST(SaveKmlFileSafe(*conflictingData, filePath, FileType::Kml), ());
  TEST(Platform::SetFileModificationTime(filePath, 5000), ());

  loadFile(true /* autoSave */);
  TEST_EQUAL(bmManager.GetBmGroupsCount(), 2, ());
  TEST_EQUAL(bmManager.GetCategoryName(groupId), "Taken1", ());
  TEST_EQUAL(bmManager.GetCategoryName(otherId), "Taken", ());
  TEST(!bmManager.IsVisible(groupId), ());
  TEST_EQUAL(Platform::GetFileModificationTime(filePath), 5000, ());

  bmManager.GetEditSession().SetCategoryName(groupId, "Edited after reload");
  auto const saved = LoadKmlFile(filePath, FileType::Kml);
  TEST(saved, ());
  TEST_EQUAL(kml::GetDefaultStr(saved->m_categoryData.m_name), "Edited after reload", ());
}

kml::MarkId FindTrackSelectionMark(BookmarkManager const & bm, kml::TrackId trackId)
{
  for (auto markId : bm.GetUserMarkIds(UserMark::Type::TRACK_SELECTION))
    if (bm.GetMark<TrackSelectionMark>(markId)->GetTrackId() == trackId)
      return markId;
  return kml::kInvalidMarkId;
}

// Emulates a tap on an already rendered user mark: Drape hit-tests it on the renderer thread and
// posts only its id to the GUI thread, exactly like place_page::BuildInfo(df::TapInfo const &).
void TapUserMark(Framework & fm, kml::MarkId markId)
{
  place_page::BuildInfo buildInfo;
  buildInfo.m_source = place_page::BuildInfo::Source::User;
  buildInfo.m_mercator = kTrackPoint;
  buildInfo.m_userMarkId = markId;
  fm.BuildAndSetPlacePageInfo(buildInfo);
}

// Sochaczew and Łowicz, on both sides of the border of two regions.
m2::PointD const kMasovianPoint = mercator::FromLatLon(52.229, 20.238);
m2::PointD const kLodzPoint = mercator::FromLatLon(52.106, 19.94);
}  // namespace

UNIT_CLASS_TEST(Runner, Bookmarks_ClearTempRelationTrackDeletesSelectionMark)
{
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  TEST_EQUAL(bmManager.SetTempRelationTrack(MakeLineTrackData()), kml::kTempRelationTrackId, ());
  TEST_NOT_EQUAL(bmManager.GetTrack(kml::kTempRelationTrackId), nullptr, ());

  bmManager.SetTrackSelectionInfo({kml::kTempRelationTrackId, kTrackPoint, kTrackDistance},
                                  false /* notifyListeners */);

  auto const selectionInfo = bmManager.GetTrackSelectionInfo(kml::kTempRelationTrackId);
  TEST_EQUAL(selectionInfo.m_trackId, kml::kTempRelationTrackId, ());
  TEST(selectionInfo.m_trackPoint.EqualDxDy(kTrackPoint, 1e-10), ());
  TEST_EQUAL(selectionInfo.m_distFromBegM, kTrackDistance, ());

  bmManager.OnTrackSelected(kml::kTempRelationTrackId);
  TEST(bmManager.GetTrack(kml::kTempRelationTrackId)->IsSelected(), ());
  TEST_EQUAL(bmManager.GetTrack(kml::kTempRelationTrackId)->GetGroupId(), UserMark::TRACK_SELECTION, ());
  TEST_EQUAL(bmManager.GetTrackIds(UserMark::TRACK_SELECTION).count(kml::kTempRelationTrackId), 1, ());

  bmManager.ClearTempRelationTrack();

  TEST_EQUAL(bmManager.GetTrack(kml::kTempRelationTrackId), nullptr, ());
  TEST_EQUAL(bmManager.GetTrackSelectionInfo(kml::kTempRelationTrackId).m_trackId, kml::kInvalidTrackId, ());
  TEST(bmManager.GetTrackIds(UserMark::TRACK_SELECTION).empty(), ());
  bmManager.OnTrackDeselected();
}

// A selection mark stores the track id only, so a tap on the mark of the current temp relation track
// comes back without a relation id and can't be rebuilt from it. Such a tap must reuse the already
// built track instead of clearing it - it used to leave BuildTrackPlacePage with a null Track.
UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_TapSelectionMarkOfTempRelationTrack)
{
  ScopedBookmarksDir scopedDir;
  Framework fm(kFrameworkParams);

  auto & bmManager = fm.GetBookmarkManager();
  bmManager.EnableTestMode(true);

  TEST_EQUAL(bmManager.SetTempRelationTrack(MakeLineTrackData()), kml::kTempRelationTrackId, ());
  bmManager.SetTrackSelectionInfo({kml::kTempRelationTrackId, kTrackPoint, kTrackDistance},
                                  false /* notifyListeners */);

  auto const markId = FindTrackSelectionMark(bmManager, kml::kTempRelationTrackId);
  TEST_NOT_EQUAL(markId, kml::kInvalidMarkId, ());

  TapUserMark(fm, markId);

  TEST_NOT_EQUAL(bmManager.GetTrack(kml::kTempRelationTrackId), nullptr, ("The tapped track was cleared"));
  TEST(fm.HasPlacePageInfo(), ());
  auto const & info = fm.GetCurrentPlacePageInfo();
  TEST(info.IsRelationTrack(), ());
  TEST_EQUAL(info.GetSelectedObject(), df::SelectionShape::OBJECT_TRACK, ());
  TEST_EQUAL(info.GetBookmarkCategoryId(), kml::kInvalidMarkGroupId, ());
  TEST(info.GetBookmarkCategoryName().empty(), ("A runtime rendering group is not a bookmark category"));
  TEST(bmManager.GetTrack(kml::kTempRelationTrackId)->IsSelected(), ());
  TapUserMark(fm, markId);
  TEST(bmManager.GetTrack(kml::kTempRelationTrackId)->IsSelected(), ("Retapping a temp track keeps its highlight"));
}

// The counterpart: selecting any other track still drops the temp relation track.
UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_TapSelectionMarkClearsTempRelationTrack)
{
  ScopedBookmarksDir scopedDir;
  Framework fm(kFrameworkParams);

  auto & bmManager = fm.GetBookmarkManager();
  bmManager.EnableTestMode(true);

  auto const catId = bmManager.CreateBookmarkCategory("cat", false /* autoSave */);
  kml::TrackId trackId;
  {
    auto es = bmManager.GetEditSession();
    trackId = es.CreateTrack(MakeLineTrackData())->GetId();
    es.AttachTrack(trackId, catId);
  }
  bmManager.SetTrackSelectionInfo({trackId, kTrackPoint, kTrackDistance}, false /* notifyListeners */);
  TEST_EQUAL(bmManager.SetTempRelationTrack(MakeLineTrackData()), kml::kTempRelationTrackId, ());
  SelectTrack(bmManager, kml::kTempRelationTrackId);

  auto const markId = FindTrackSelectionMark(bmManager, trackId);
  TEST_NOT_EQUAL(markId, kml::kInvalidMarkId, ());

  TapUserMark(fm, markId);

  TEST_EQUAL(bmManager.GetTrack(kml::kTempRelationTrackId), nullptr, ());
  TEST(fm.HasPlacePageInfo(), ());
  TEST_EQUAL(fm.GetCurrentPlacePageInfo().GetTrackId(), trackId, ());
  TEST_EQUAL(fm.GetCurrentPlacePageInfo().GetBookmarkCategoryId(), catId, ());
  TEST_EQUAL(fm.GetCurrentPlacePageInfo().GetBookmarkCategoryName(), "cat", ());
  TEST(bmManager.GetTrack(trackId)->IsSelected(), ());
}

UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_TapBookmarkClearsTempRelationTrack)
{
  ScopedBookmarksDir scopedDir;
  Framework fm(kFrameworkParams);
  auto & bmManager = fm.GetBookmarkManager();
  bmManager.EnableTestMode(true);

  auto const catId = bmManager.CreateBookmarkCategory("cat", false /* autoSave */);
  kml::BookmarkData bookmarkData;
  bookmarkData.m_point = {3.0, 3.0};
  auto const bookmarkId = bmManager.GetEditSession().CreateBookmark(std::move(bookmarkData), catId)->GetId();

  bmManager.SetTempRelationTrack(MakeLineTrackData());
  bmManager.SetTrackSelectionInfo({kml::kTempRelationTrackId, kTrackPoint, kTrackDistance},
                                  false /* notifyListeners */);
  auto const selectionMark = FindTrackSelectionMark(bmManager, kml::kTempRelationTrackId);
  TapUserMark(fm, selectionMark);
  TEST(bmManager.GetTrack(kml::kTempRelationTrackId)->IsSelected(), ());

  TapUserMark(fm, bookmarkId);

  TEST(fm.GetCurrentPlacePageInfo().IsBookmark(), ());
  TEST_EQUAL(bmManager.GetTrack(kml::kTempRelationTrackId), nullptr, ());
  TEST(bmManager.GetTrackIds(UserMark::TRACK_SELECTION).empty(), ());
  TEST_EQUAL(FindTrackSelectionMark(bmManager, kml::kTempRelationTrackId), kml::kInvalidMarkId, ());
}

UNIT_CLASS_TEST(Runner, Bookmarks_SelectedTrackSwitchAndEdit)
{
  BookmarkManager manager(BM_CALLBACKS);
  manager.EnableTestMode(true);
  auto const category = manager.CreateBookmarkCategory("tracks", false /* autoSave */);
  std::array<kml::TrackId, 2> const ids = {CreateLineTrack(manager, category), CreateLineTrack(manager, category)};
  auto const original = manager.GetTrack(ids[0])->GetData();
  SelectTrack(manager, ids[0]);
  TEST(manager.GetTrack(ids[0])->IsSelected(), ());
  TEST(!manager.GetTrack(ids[1])->IsSelected(), ());
  TEST_EQUAL(manager.GetTrack(ids[0])->GetDepthLayer(), df::DepthLayer::SelectedUserLineLayer, ());
  TEST_EQUAL(manager.GetTrack(ids[1])->GetDepthLayer(), df::DepthLayer::UserLineLayer, ());
  TEST(!manager.GetTrack(ids[0])->IsDirty(), ("Selection does not dirty saved track data"));

  manager.OnTrackSelected(ids[0]);
  TEST(manager.GetTrack(ids[0])->IsSelected(), ("Selecting the same track is idempotent"));
  SelectTrack(manager, ids[1]);
  TEST(!manager.GetTrack(ids[0])->IsSelected(), ());
  TEST(manager.GetTrack(ids[1])->IsSelected(), ());
  TEST_EQUAL(manager.GetTrack(ids[0])->GetDepthLayer(), df::DepthLayer::UserLineLayer, ());
  TEST_EQUAL(manager.GetTrack(ids[0])->GetData(), original, ());

  manager.GetEditSession().GetTrackForEdit(ids[1])->SetName("edited selection");
  TEST_EQUAL(manager.GetTrack(ids[1])->GetName(), "edited selection", ());
  TEST(manager.GetTrack(ids[1])->IsSelected(), ());
}

UNIT_CLASS_TEST(Runner, Bookmarks_SelectedTrackRemovalClearsSelection)
{
  BookmarkManager manager(BM_CALLBACKS);
  manager.EnableTestMode(true);
  auto const category = manager.CreateBookmarkCategory("tracks", false /* autoSave */);
  auto const id = CreateLineTrack(manager, category);
  SelectTrack(manager, id);
  {
    auto session = manager.GetEditSession();
    session.ChangeTrackColor(id, dp::Color(10, 20, 30, 255));
    session.DeleteTrack(id);
  }
  // Removal already cleared the selection; a stale ID would CHECK on the deleted mark.
  manager.OnTrackDeselected();
  TEST(!manager.HasTrack(id), ());

  SelectTrack(manager, CreateLineTrack(manager, category));
  manager.GetEditSession().ClearGroup(category);
  manager.OnTrackDeselected();
  TEST(manager.GetTrackIds(category).empty(), ());

  auto const otherCategory = manager.CreateBookmarkCategory("other tracks", false /* autoSave */);
  auto const otherId = CreateLineTrack(manager, otherCategory);
  SelectTrack(manager, otherId);
  manager.GetEditSession().DeleteBmCategory(otherCategory, true /* permanently */);
  manager.OnTrackDeselected();
  TEST(!manager.HasTrack(otherId), ());
}

UNIT_CLASS_TEST(Runner, Bookmarks_SelectedTrackPendingCreationRemoval)
{
  BookmarkManager manager(BM_CALLBACKS);
  manager.EnableTestMode(true);
  auto const category = manager.CreateBookmarkCategory("tracks", false /* autoSave */);
  kml::TrackId pendingId;
  {
    auto session = manager.GetEditSession();
    pendingId = session.CreateTrack(MakeLineTrackData())->GetId();
    session.AttachTrack(pendingId, category);
    SelectTrack(manager, pendingId);
    TEST(manager.GetTrack(pendingId)->IsSelected(), ());
    session.DeleteTrack(pendingId);
  }
  // The cancelled creation must not leave a selected ID referencing its removed mark.
  manager.OnTrackDeselected();
  TEST(!manager.HasTrack(pendingId), ());
  TEST(manager.GetTrackIds(category).empty(), ("A pending creation removed in the same transaction leaves no line"));
}

UNIT_CLASS_TEST(Runner, Bookmarks_SelectedTrackVisibilityAndMove)
{
  BookmarkManager manager(BM_CALLBACKS);
  manager.EnableTestMode(true);
  auto const visibleCategory = manager.CreateBookmarkCategory("visible", false /* autoSave */);
  auto const hiddenCategory = manager.CreateBookmarkCategory("hidden", false /* autoSave */);
  kml::TrackId id;
  {
    auto session = manager.GetEditSession();
    id = session.CreateTrack(MakeLineTrackData())->GetId();
    session.AttachTrack(id, visibleCategory);
    session.SetIsVisible(hiddenCategory, false);
  }
  SelectTrack(manager, id);
  manager.GetEditSession().SetTrackVisibility(id, false);
  TEST(manager.GetTrack(id)->IsSelected(), ("Direct visibility changes retain the active selection"));
  TEST(!manager.GetTrack(id)->IsVisible(), ());
  manager.GetEditSession().SetTrackVisibility(id, true);
  manager.GetEditSession().SetIsVisible(visibleCategory, false);
  TEST(manager.GetTrack(id)->IsSelected(), ());
  TEST(!manager.IsVisible(visibleCategory), ());
  manager.GetEditSession().SetIsVisible(visibleCategory, true);

  manager.GetEditSession().MoveTrack(id, visibleCategory, hiddenCategory);
  TEST_EQUAL(manager.GetTrack(id)->GetGroupId(), hiddenCategory, ());
  TEST(manager.GetTrack(id)->IsSelected(), ());
  TEST(!manager.IsVisible(hiddenCategory), ());
  TEST_EQUAL(manager.GetTrackIds(visibleCategory).count(id), 0, ());
  TEST_EQUAL(manager.GetTrackIds(hiddenCategory).count(id), 1, ());
  manager.OnTrackDeselected();
  manager.GetEditSession().SetIsVisible(hiddenCategory, true);
  TEST(!manager.GetTrack(id)->IsSelected(), ("Showing a category must not resurrect a closed selection"));
  SelectTrack(manager, id);
  manager.GetEditSession().MoveTrack(id, hiddenCategory, visibleCategory);
  TEST(manager.GetTrack(id)->IsSelected(), ());
  TEST_EQUAL(manager.GetTrack(id)->GetGroupId(), visibleCategory, ());
  manager.OnTrackDeselected();
  TEST_EQUAL(manager.GetTrack(id)->GetDepthLayer(), df::DepthLayer::UserLineLayer, ());
}

UNIT_CLASS_TEST(Runner, Bookmarks_SelectedTrackDoesNotSaveOrNotify)
{
  BookmarkManager manager(BM_CALLBACKS);
  manager.EnableTestMode(true);
  auto const category = manager.CreateBookmarkCategory("saved selection", true /* autoSave */);
  std::array<kml::TrackId, 2> ids;
  {
    auto session = manager.GetEditSession();
    for (auto & id : ids)
    {
      id = session.CreateTrack(MakeLineTrackData())->GetId();
      session.AttachTrack(id, category);
    }
  }
  auto const filePath = manager.GetCategoryFileName(category);
  TEST(!filePath.empty(), ());
  TEST(Platform::SetFileModificationTime(filePath, 5000), ());
  auto const exportCategory = [&]
  {
    std::string result;
    MemWriter writer(result);
    TEST(manager.SaveBookmarkCategory(category, writer, FileType::Kml), ());
    return result;
  };
  auto const originalExport = exportCategory();
  size_t changes = 0;
  manager.SetBookmarksChangedCallback([&] { ++changes; });
  manager.SetNotificationsEnabled(false);
  SelectTrack(manager, ids[0]);
  manager.OnTrackSelected(ids[0]);
  SelectTrack(manager, ids[1]);
  manager.OnTrackDeselected();
  manager.SetNotificationsEnabled(true);
  TEST_EQUAL(changes, 0, ("Selection is a rendering change, not a bookmark edit"));
  TEST_EQUAL(Platform::GetFileModificationTime(filePath), 5000, ());
  TEST_EQUAL(exportCategory(), originalExport, ("Highlight state is not serialized"));

  // A rendering update in the same outer transaction must not consume a real edit's dirty bit.
  {
    auto session = manager.GetEditSession();
    session.ChangeTrackColor(ids[0], dp::Color(100, 150, 200, 255));
    SelectTrack(manager, ids[0]);
    manager.OnTrackDeselected();
    TEST(manager.GetTrack(ids[0])->IsDirty(), ());
  }
  TEST_EQUAL(changes, 1, ());
  auto const saved = LoadKmlFile(filePath, FileType::Kml);
  TEST(saved && !saved->m_tracksData.empty(), ());
  auto const changedColors =
      std::count_if(saved->m_tracksData.begin(), saved->m_tracksData.end(), [](auto const & track)
  { return track.m_layers.front().m_color.m_rgba == dp::Color(100, 150, 200, 255).GetRGBA(); });
  TEST_EQUAL(changedColors, 1, ("The real edit remains eligible for saving"));
}

UNIT_CLASS_TEST(Runner, Bookmarks_SelectedTempTrackReplacement)
{
  BookmarkManager manager(BM_CALLBACKS);
  manager.EnableTestMode(true);
  manager.SetTempRelationTrack(MakeLineTrackData());
  SelectTrack(manager, kml::kTempRelationTrackId);
  TEST(manager.GetTrack(kml::kTempRelationTrackId)->IsSelected(), ());
  auto replacement = MakeLineTrackData();
  kml::SetDefaultStr(replacement.m_name, "replacement relation");
  manager.SetTempRelationTrack(std::move(replacement));
  TEST_EQUAL(manager.GetTrackIds(UserMark::TRACK_SELECTION).count(kml::kTempRelationTrackId), 1, ());
  TEST(!manager.GetTrack(kml::kTempRelationTrackId)->IsSelected(), ("A reused temp ID is a new track object"));
  TEST_EQUAL(manager.GetTrackSelectionInfo(kml::kTempRelationTrackId).m_trackId, kml::kInvalidTrackId, ());
  // Replacement already cleared the selection; this must be a no-op, not cleanup.
  manager.OnTrackDeselected();
  SelectTrack(manager, kml::kTempRelationTrackId);
  manager.ClearTempRelationTrack();
  TEST(manager.GetTrackIds(UserMark::TRACK_SELECTION).empty(), ());
  TEST_EQUAL(manager.GetTrack(kml::kTempRelationTrackId), nullptr, ());
  manager.OnTrackDeselected();
}

UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_FrameworkTrackHideAndDeleteDeselect)
{
  ScopedBookmarksDir scopedDir;
  Framework framework(kFrameworkParams);
  auto & manager = framework.GetBookmarkManager();
  manager.EnableTestMode(true);
  auto const category = manager.CreateBookmarkCategory("selection", false /* autoSave */);
  kml::TrackId id;
  {
    auto session = manager.GetEditSession();
    id = session.CreateTrack(MakeLineTrackData())->GetId();
    session.AttachTrack(id, category);
  }
  manager.SetTrackSelectionInfo({id, kTrackPoint, kTrackDistance}, false /* notifyListeners */);
  auto const markId = FindTrackSelectionMark(manager, id);
  TapUserMark(framework, markId);
  TEST(manager.GetTrack(id)->IsSelected(), ());
  framework.SetTrackVisibility(id, false);
  TEST(!manager.GetTrack(id)->IsSelected(), ());
  TEST(!framework.HasPlacePageInfo(), ());
  manager.GetEditSession().SetTrackVisibility(id, true);
  TEST(!manager.GetTrack(id)->IsSelected(), ());
  TapUserMark(framework, markId);
  TEST(manager.GetTrack(id)->IsSelected(), ());
  framework.DeleteTrack(id);
  TEST(!manager.HasTrack(id), ());
  TEST(!framework.HasPlacePageInfo(), ());
  // Framework deletion must also clear the manager's private selection identity.
  manager.OnTrackDeselected();
}

UNIT_CLASS_TEST(Runner, Bookmarks_DeleteEditedTrack)
{
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  auto const catId = bmManager.CreateBookmarkCategory("cat", false /* autoSave */);
  kml::TrackId trackId;
  {
    auto es = bmManager.GetEditSession();
    trackId = es.CreateTrack(MakeLineTrackData())->GetId();
    es.AttachTrack(trackId, catId);
  }

  // The pending update of a deleted track must be dropped, not applied when the session ends.
  {
    auto es = bmManager.GetEditSession();
    es.GetTrackForEdit(trackId)->SetName("edited");
    es.DeleteTrack(trackId);
  }
  TEST(bmManager.GetTrack(trackId) == nullptr, ());
  TEST(bmManager.GetTrackIds(catId).empty(), ());
}

// The track place page offers to download the map of the selected track point, like a map point does.
UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_TrackPlacePageHasCountryOfSelectedPoint)
{
  ScopedBookmarksDir scopedDir;
  Framework fm(kFrameworkParams);

  auto & bmManager = fm.GetBookmarkManager();
  bmManager.EnableTestMode(true);

  // The country the platforms get when the place page is published, not just the core snapshot.
  vector<storage::CountryId> published;
  fm.SetPlacePageListeners([&]() { published.push_back(fm.GetCurrentPlacePageInfo().GetCountryId()); },
                           {} /* onClose */, {} /* onUpdate */, {} /* onSwitchFullScreen */);

  auto const trackLength = mercator::DistanceOnEarth(kMasovianPoint, kLodzPoint);
  auto const trackData = MakeTrackData(kMasovianPoint, kLodzPoint);

  auto const selectTrackPoint = [&](kml::TrackId trackId, double fraction)
  {
    place_page::BuildInfo buildInfo;
    buildInfo.m_source = place_page::BuildInfo::Source::User;
    buildInfo.m_mercator = kMasovianPoint + (kLodzPoint - kMasovianPoint) * fraction;
    buildInfo.m_trackId = trackId;
    buildInfo.m_match = place_page::BuildInfo::Match::TrackOnly;
    bmManager.SetTrackSelectionInfo({trackId, buildInfo.m_mercator, trackLength * fraction},
                                    false /* notifyListeners */);
    fm.BuildAndSetPlacePageInfo(buildInfo);
    TEST(fm.HasPlacePageInfo(), ());
  };

  auto const catId = bmManager.CreateBookmarkCategory("cat", false /* autoSave */);
  kml::TrackId trackId;
  {
    auto es = bmManager.GetEditSession();
    trackId = es.CreateTrack(kml::TrackData(trackData))->GetId();
    es.AttachTrack(trackId, catId);
  }
  fm.ShowTrack(trackId);
  TEST_EQUAL(published, vector<storage::CountryId>({"Poland_Masovian Voivodeship"}), ());

  selectTrackPoint(trackId, 1.0);
  TEST_EQUAL(published, vector<storage::CountryId>({"Poland_Masovian Voivodeship", "Poland_Lodz Voivodeship"}), ());

  // Another point of the same region only moves the selection.
  selectTrackPoint(trackId, 0.95);
  TEST_EQUAL(fm.GetCurrentPlacePageInfo().GetCountryId(), "Poland_Lodz Voivodeship", ());
  TEST_EQUAL(published.size(), 2, ());

  TEST_EQUAL(bmManager.SetTempRelationTrack(kml::TrackData(trackData)), kml::kTempRelationTrackId, ());
  bmManager.SetTrackSelectionInfo({kml::kTempRelationTrackId, kLodzPoint, trackLength}, false /* notifyListeners */);
  TapUserMark(fm, FindTrackSelectionMark(bmManager, kml::kTempRelationTrackId));
  TEST_EQUAL(published.size(), 3, ());
  TEST_EQUAL(published.back(), "Poland_Lodz Voivodeship", ());
}

// The place page of the other track candidate offers the map of its own selected point.
UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_TrackCandidateSwitchUpdatesCountry)
{
  ScopedBookmarksDir scopedDir;
  Framework fm(kFrameworkParams);

  auto & bmManager = fm.GetBookmarkManager();
  bmManager.EnableTestMode(true);

  auto const masovianStart = mercator::FromLatLon(52.166881852, 20.087399414);
  auto const lodzStart = mercator::FromLatLon(52.166866838, 20.087363037);
  auto const north = m2::PointD(0.0, 0.0002);
  auto const catId = bmManager.CreateBookmarkCategory("cat", false /* autoSave */);
  kml::TrackId masovianTrackId;
  kml::TrackId lodzTrackId;
  {
    auto es = bmManager.GetEditSession();
    masovianTrackId = es.CreateTrack(MakeTrackData(masovianStart, masovianStart + north))->GetId();
    es.AttachTrack(masovianTrackId, catId);
    lodzTrackId = es.CreateTrack(MakeTrackData(lodzStart, lodzStart + north))->GetId();
    es.AttachTrack(lodzTrackId, catId);
  }

  fm.ShowTrack(masovianTrackId);
  TEST(fm.HasPlacePageInfo(), ());
  TEST_EQUAL(fm.GetCurrentPlacePageInfo().GetCountryId(), "Poland_Masovian Voivodeship", ());

  auto candidates = bmManager.FindTracksInRect(mercator::RectByCenterXYAndSizeInMeters(masovianStart, 20.0));
  TEST_EQUAL(candidates.size(), 2, ());
  fm.GetCurrentPlacePageInfo().SetTrackCandidates(std::move(candidates));
  fm.SelectTrackCandidate(lodzTrackId, {} /* relationId */);

  auto const & info = fm.GetCurrentPlacePageInfo();
  TEST_EQUAL(info.GetTrackId(), lodzTrackId, ());
  TEST_EQUAL(info.GetCountryId(), "Poland_Lodz Voivodeship", ());
}

UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_TrackRetapWithOtherCandidatesUpdatesPlacePage)
{
  ScopedBookmarksDir scopedDir;
  Framework fm(kFrameworkParams);

  auto & bmManager = fm.GetBookmarkManager();
  bmManager.EnableTestMode(true);

  size_t openCount = 0;
  fm.SetPlacePageListeners([&]() { ++openCount; }, {} /* onClose */, {} /* onUpdate */, {} /* onSwitchFullScreen */);

  auto const catId = bmManager.CreateBookmarkCategory("cat", false /* autoSave */);
  auto const trackId = CreateLineTrack(bmManager, catId);
  {
    auto es = bmManager.GetEditSession();
    es.AttachTrack(es.CreateTrack(MakeTrackData({0.0, 0.0}, {0.0, 1.0}))->GetId(), catId);
  }

  fm.ShowTrack(trackId);
  TEST_EQUAL(openCount, 1, ());
  auto const countryId = fm.GetCurrentPlacePageInfo().GetCountryId();

  auto candidates = bmManager.FindTracksInRect(mercator::RectByCenterXYAndSizeInMeters({0.0, 0.0}, 20.0));
  TEST_EQUAL(candidates.size(), 2, ());
  fm.GetCurrentPlacePageInfo().SetTrackCandidates(std::move(candidates));

  m2::PointD const retapPoint(0.5, 0.0);
  bmManager.SetTrackSelectionInfo({trackId, retapPoint, mercator::DistanceOnEarth({0.0, 0.0}, retapPoint)},
                                  false /* notifyListeners */);
  place_page::BuildInfo buildInfo;
  buildInfo.m_source = place_page::BuildInfo::Source::User;
  buildInfo.m_mercator = retapPoint;
  buildInfo.m_trackId = trackId;
  buildInfo.m_match = place_page::BuildInfo::Match::TrackOnly;
  fm.BuildAndSetPlacePageInfo(buildInfo);

  auto const & info = fm.GetCurrentPlacePageInfo();
  TEST_EQUAL(info.GetTrackId(), trackId, ());
  TEST_EQUAL(info.GetCountryId(), countryId, ());
  TEST(info.GetTrackCandidates().empty(), ());
  TEST_EQUAL(openCount, 2, ("The track chooser must not keep the candidates of the previous tap"));
}

// A cycling route tapped on the map is built from its relation and offers the map of the tapped point.
UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_RouteRelationPlacePageHasCountryOfTappedPoint)
{
  Framework fm({} /* params */, false /* loadMaps */);
  auto const cyclingEnabled = fm.IsCyclingEnabled();
  fm.SetCyclingEnabled(true);
  SCOPE_GUARD(restoreCycling, [&]() { fm.SetCyclingEnabled(cyclingEnabled); });

  TEST_EQUAL(fm.RegisterMap(platform::LocalCountryFile::MakeForTesting("minsk-pass")).second,
             MwmSet::RegResult::Success, ());

  // A point of the "Мінская роварная дарожка" cycling route.
  place_page::BuildInfo buildInfo;
  buildInfo.m_source = place_page::BuildInfo::Source::User;
  buildInfo.m_mercator = mercator::FromLatLon(53.8761724, 27.574977);
  fm.BuildAndSetPlacePageInfo(buildInfo);

  TEST(fm.HasPlacePageInfo(), ());
  auto const & info = fm.GetCurrentPlacePageInfo();
  TEST(info.IsRelationTrack(), ());
  TEST_EQUAL(info.GetCountryId(), "Belarus_Minsk Region", ());
}

namespace
{
// Same as in Framework::BuildPlacePageInfo.
UserMark const * GetMark(Framework & fm, m2::PointD const & pt)
{
  double constexpr kEps = 1.0E-7;
  m2::AnyRectD const rect(pt, ang::AngleD(0.0), m2::RectD(-kEps, -kEps, kEps, kEps));
  return fm.GetBookmarkManager().FindNearestUserMark([&rect](UserMark::Type) { return rect; },
                                                     [](UserMark::Type) { return false; });
}

Bookmark const * GetBookmark(Framework & fm, m2::PointD const & pt)
{
  auto const * mark = GetMark(fm, pt);
  TEST(mark && mark->GetMarkType() == UserMark::BOOKMARK, ());
  return dynamic_cast<Bookmark const *>(mark);
}

bool IsValidBookmark(Framework & fm, m2::PointD const & pt)
{
  auto const * mark = GetMark(fm, pt);
  return (mark && mark->GetMarkType() == UserMark::BOOKMARK);
}
}  // namespace

UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_Timestamp)
{
  ScopedBookmarksDir scopedDir;
  Framework fm(kFrameworkParams);

  BookmarkManager & bmManager = fm.GetBookmarkManager();
  bmManager.EnableTestMode(true);

  m2::PointD constexpr orgPoint(10, 10);
  vector<string> const arrCat = {"cat", "cat1"};

  kml::BookmarkData b1;
  kml::SetDefaultStr(b1.m_name, "name");
  b1.m_point = orgPoint;
  auto cat1 = bmManager.CreateBookmarkCategory(arrCat[0], false /* autoSave */);

  Bookmark const * pBm1 = bmManager.GetEditSession().CreateBookmark(std::move(b1), cat1);
  TEST_NOT_EQUAL(kml::ToSecondsSinceEpoch(pBm1->GetTimeStamp()), 0, ());

  kml::BookmarkData b2;
  kml::SetDefaultStr(b2.m_name, "newName");
  b2.m_point = orgPoint;
  kml::BookmarkData b22 = b2;
  Bookmark const * pBm2 = bmManager.GetEditSession().CreateBookmark(std::move(b2), cat1);

  auto cat2 = bmManager.CreateBookmarkCategory(arrCat[0], false /* autoSave */);
  Bookmark const * pBm3 = bmManager.GetEditSession().CreateBookmark(std::move(b22), cat2);

  // Check bookmarks order here. First added should be in the bottom of the list.
  auto const firstId = *bmManager.GetUserMarkIds(cat1).rbegin();
  TEST_EQUAL(firstId, pBm1->GetId(), ());

  Bookmark const * pBm01 = bmManager.GetBookmark(pBm1->GetId());

  TEST_EQUAL(kml::GetDefaultStr(pBm01->GetName()), "name", ());

  Bookmark const * pBm02 = bmManager.GetBookmark(pBm2->GetId());

  TEST_EQUAL(kml::GetDefaultStr(pBm02->GetName()), "newName", ());

  Bookmark const * pBm03 = bmManager.GetBookmark(pBm3->GetId());

  TEST_EQUAL(kml::GetDefaultStr(pBm03->GetName()), "newName", ());

  TEST_EQUAL(bmManager.GetUserMarkIds(cat1).size(), 2, ());
  TEST_EQUAL(bmManager.GetUserMarkIds(cat2).size(), 1, ());
}

UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_ChangeColorForImportedBookmark)
{
  ScopedBookmarksDir scopedDir;
  Framework fm(kFrameworkParams);
  BookmarkManager & bmManager = fm.GetBookmarkManager();
  bmManager.EnableTestMode(true);

  auto const cat1 = bmManager.CreateBookmarkCategory("cat1", false /* autoSave */);
  kml::BookmarkData bm1;
  kml::SetDefaultStr(bm1.m_name, "1");
  bm1.m_point = m2::PointD(38, 20);
  // Imported "mixed" data (a predefined color plus a real rgba) is normalized to an explicit
  // custom color: the rgba is preserved and the predefined color is cleared.
  bm1.m_color.m_predefinedColor = kml::PredefinedColor::Blue;
  bm1.m_color.m_rgba = 0x0066CCFF;
  auto const * pBm1 = bmManager.GetEditSession().CreateBookmark(std::move(bm1), cat1);
  TEST_EQUAL(pBm1->GetData().m_color.m_predefinedColor, kml::PredefinedColor::None, ());
  TEST_EQUAL(pBm1->GetData().m_color.m_rgba, 0x0066CCFFu, ());

  // Switching to a preset color must clear the stale custom rgba.
  kml::BookmarkData bm1upd = pBm1->GetData();
  bm1upd.m_color = {kml::PredefinedColor::Orange, 0};
  bmManager.GetEditSession().UpdateBookmark(pBm1->GetId(), bm1upd);
  bmManager.SaveBookmarkCategory(cat1);
  pBm1 = bmManager.GetBookmark(pBm1->GetId());
  TEST_EQUAL(pBm1->GetData().m_color.m_predefinedColor, kml::PredefinedColor::Orange, ());
  TEST_EQUAL(pBm1->GetData().m_color.m_rgba, 0u, ());
}

UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_CustomColorAndLastEdited)
{
  ScopedBookmarksDir scopedDir;
  Framework fm(kFrameworkParams);
  BookmarkManager & bmManager = fm.GetBookmarkManager();
  bmManager.EnableTestMode(true);

  auto const cat = bmManager.CreateBookmarkCategory("cat", false /* autoSave */);

  kml::BookmarkData bmData;
  bmData.m_point = m2::PointD(27, 53);
  auto const markId = bmManager.GetEditSession().CreateBookmark(std::move(bmData), cat)->GetId();

  // SetColor(dp::Color) stores an opaque custom color and clears the preset.
  auto const customA = dp::Color(123, 45, 200, 255);
  bmManager.GetEditSession().GetBookmarkForEdit(markId)->SetColor(customA);
  auto const * bm = bmManager.GetBookmark(markId);
  TEST_EQUAL(bm->GetData().m_color.m_predefinedColor, kml::PredefinedColor::None, ());
  TEST_EQUAL(bm->GetData().m_color.m_rgba, customA.GetRGBA(), ());
  TEST(bm->GetCustomColor().has_value(), ());
  TEST_EQUAL(*bm->GetCustomColor(), customA, ());

  // A custom->custom edit is detected via the full ColorData and updates the last-edited color.
  auto const customB = dp::Color(10, 20, 30, 255);
  kml::BookmarkData upd = bm->GetData();
  upd.m_color = kml::MakeCustomBookmarkColorData(customB);
  bmManager.GetEditSession().UpdateBookmark(markId, upd);
  TEST_EQUAL(bmManager.LastEditedBMColor().m_predefinedColor, kml::PredefinedColor::None, ());
  TEST_EQUAL(bmManager.LastEditedBMColor().m_rgba, customB.GetRGBA(), ());

  // A new bookmark that seeds its color from the last-edited color (as every platform's
  // new-bookmark path does) carries the full custom color through creation.
  kml::BookmarkData bmData2;
  bmData2.m_point = m2::PointD(28, 54);
  bmData2.m_color = bmManager.LastEditedBMColor();
  auto const * bm2 = bmManager.GetEditSession().CreateBookmark(std::move(bmData2), cat);
  TEST_EQUAL(bm2->GetData().m_color.m_predefinedColor, kml::PredefinedColor::None, ());
  TEST_EQUAL(bm2->GetData().m_color.m_rgba, customB.GetRGBA(), ());
}

// Creates a bookmark at a unique point so several of them can coexist in one category.
kml::MarkId AddBookmark(BookmarkManager & bmManager, kml::MarkGroupId groupId, double x)
{
  kml::BookmarkData bmData;
  bmData.m_point = m2::PointD(x, x);
  return bmManager.GetEditSession().CreateBookmark(std::move(bmData), groupId)->GetId();
}

kml::TrackId AddTrack(BookmarkManager & bmManager, kml::MarkGroupId groupId)
{
  auto es = bmManager.GetEditSession();
  auto const trackId = es.CreateTrack(MakeLineTrackData())->GetId();
  es.AttachTrack(trackId, groupId);
  return trackId;
}

UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_ShowAreaClosesPlacePage)
{
  ScopedBookmarksDir scopedDir;
  Framework fm(kFrameworkParams, false /* loadMaps */);
  BookmarkManager & bmManager = fm.GetBookmarkManager();
  bmManager.EnableTestMode(true);
  auto const group = CreateAreasCategory(bmManager, "Areas and a track");

  fm.ShowTrack(AddTrack(bmManager, group));
  TEST(fm.HasPlacePageInfo(), ());

  fm.ShowArea(GetSquareAndTriangle(bmManager, group).first);
  TEST(!fm.HasPlacePageInfo(), ("An area has no Place Page, so the one of the track is closed"));
}

UNIT_TEST(Bookmarks_AreasSorting)
{
  using SortingType = BookmarkManager::SortingType;
  using Blocks = BookmarkManager::SortedBlocksCollection;

  ScopedBookmarksDir scopedDir;
  Framework fm({} /* params */, false /* loadMaps */);

  BookmarkManager & manager = fm.GetBookmarkManager();
  manager.EnableTestMode(true);

  auto const sort = [&manager](kml::MarkGroupId group, SortingType sortingType)
  {
    Blocks sortedBlocks;
    BookmarkManager::SortParams params;
    params.m_groupId = group;
    params.m_sortingType = sortingType;
    params.m_hasMyPosition = true;
    params.m_onResults = [&sortedBlocks](Blocks && results, BookmarkManager::SortParams::Status status)
    {
      TEST(status == BookmarkManager::SortParams::Status::Completed, ());
      sortedBlocks = std::move(results);
    };
    manager.GetSortedCategory(params);
    return sortedBlocks;
  };
  auto const areasBlock = [](kml::AreaIdCollection areaIds)
  { return BookmarkManager::SortedBlock{BookmarkManager::GetAreasSortedBlockName(), {}, {}, std::move(areaIds)}; };

  auto const group = CreateAreasCategory(manager, "Sorted areas");
  TEST(manager.GetAvailableSortingTypes(group, true /* hasMyPosition */) == std::vector{SortingType::ByName}, ());

  auto const [square, triangle] = GetSquareAndTriangle(manager, group);
  manager.GetEditSession().SetAreaParams(square, "Zulu" /* name */, {} /* description */,
                                         GetAreaColor(manager.GetArea(square)->m_style));
  TEST(sort(group, SortingType::ByName) == Blocks{areasBlock({triangle, square})}, ());
  manager.GetEditSession().SetAreaParams(square, "" /* name */, {} /* description */,
                                         GetAreaColor(manager.GetArea(square)->m_style));
  TEST(sort(group, SortingType::ByName) == Blocks{areasBlock({triangle, square})}, ("Unnamed areas come last"));

  auto const track = AddTrack(manager, group);
  TEST(manager.GetAvailableSortingTypes(group, true /* hasMyPosition */) == std::vector{SortingType::ByName}, ());

  kml::MarkId hotel;
  {
    auto es = manager.GetEditSession();
    kml::BookmarkData bmData;
    bmData.m_point = m2::PointD(0.0, 0.0);
    bmData.m_featureTypes.push_back(classif().GetTypeByReadableObjectName("tourism-hotel"));
    hotel = es.CreateBookmark(std::move(bmData))->GetId();
    es.AttachBookmark(hotel, group);
  }
  TEST(manager.GetAvailableSortingTypes(group, true /* hasMyPosition */) ==
           (std::vector{SortingType::ByType, SortingType::ByDistance, SortingType::ByName}),
       ());

  BookmarkManager::SortedBlock const tracksBlock = {BookmarkManager::GetTracksSortedBlockName(), {}, {track}};
  auto const hotelBlock = [hotel](std::string name)
  { return BookmarkManager::SortedBlock{std::move(name), {hotel}, {}}; };
  TEST(sort(group, SortingType::ByName) ==
           (Blocks{tracksBlock, hotelBlock(BookmarkManager::GetBookmarksSortedBlockName()),
                   areasBlock({triangle, square})}),
       ());
  TEST(sort(group, SortingType::ByType) ==
           (Blocks{tracksBlock, hotelBlock(GetLocalizedBookmarkBaseType(BookmarkBaseType::Hotel)),
                   areasBlock({square, triangle})}),
       ());
  TEST(sort(group, SortingType::ByDistance) ==
           (Blocks{tracksBlock, hotelBlock(BookmarkManager::GetOthersSortedBlockName()),
                   areasBlock({square, triangle})}),
       ());

  auto const datedGroup = CreateAreasCategory(manager, "Dated areas", "2024-06-01T12:00:00Z", "2025-06-01T12:00:00Z");
  TEST(manager.GetAvailableSortingTypes(datedGroup, false /* hasMyPosition */) ==
           (std::vector{SortingType::ByTime, SortingType::ByName}),
       ());
  auto const [datedSquare, datedTriangle] = GetSquareAndTriangle(manager, datedGroup);
  TEST(sort(datedGroup, SortingType::ByTime) == Blocks{areasBlock({datedTriangle, datedSquare})}, ());

  auto const oldGroup = CreateAreasCategory(manager, "Old areas", {} /* squareTime */, "1960-06-01T12:00:00Z");
  auto const [undatedSquare, oldTriangle] = GetSquareAndTriangle(manager, oldGroup);
  TEST(sort(oldGroup, SortingType::ByTime) == Blocks{areasBlock({oldTriangle, undatedSquare})},
       ("Undated areas come after the ones dated before 1970"));
}

UNIT_CLASS_TEST(Runner, Bookmarks_CreationAnimationOnIncrementalUpdates)
{
  BookmarkManager manager(BM_CALLBACKS);
  manager.EnableTestMode(true);
  auto const group = manager.CreateBookmarkCategory("Animated bookmarks", false /* autoSave */);
  manager.GetEditSession().NotifyChanges();
  manager.ResetDrapeChangesForTests();  // The renderer has already received the visible category.
  auto const markId = AddBookmark(manager, group, 1.0);
  auto const & changes = manager.GetDrapeChangesForTests();

  using Mode = df::DrapeEngine::UserMarksUpdateMode;
  for (auto const mode : {Mode::Changes, Mode::All, Mode::Titles})
  {
    auto const update = df::DrapeEngine::CollectUserMarksUpdate(&changes, mode, settings::Placement::None);
    TEST(update.m_marks->contains(markId), ());
    TEST_EQUAL(update.m_marks->at(markId)->m_animateCreation, mode == Mode::Changes, ());
  }
}

UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_BatchDelete)
{
  ScopedBookmarksDir scopedDir;
  Framework fm(kFrameworkParams, false /* loadMaps */);
  BookmarkManager & bmManager = fm.GetBookmarkManager();
  bmManager.EnableTestMode(true);

  auto const cat = bmManager.CreateBookmarkCategory("cat", false /* autoSave */);
  auto const bm1 = AddBookmark(bmManager, cat, 10);
  auto const bm2 = AddBookmark(bmManager, cat, 20);
  auto const bm3 = AddBookmark(bmManager, cat, 30);
  auto const trk1 = AddTrack(bmManager, cat);
  auto const trk2 = AddTrack(bmManager, cat);

  // A stale id - the UI acts on a snapshot that can lag the core - must be skipped, not crash.
  bmManager.GetEditSession().DeleteBookmark(bm3);
  TEST(bmManager.HasRecentlyDeletedBookmark(), ("A single deletion stashes its undo"));

  // Tracks only: the unrelated single-deletion undo above must survive.
  bmManager.GetEditSession().DeleteBookmarksAndTracks({} /* bookmarkIds */, {trk1}, {} /* areaIds */);
  TEST_EQUAL(bmManager.GetTrackIds(cat).size(), 1, ());
  TEST(bmManager.HasRecentlyDeletedBookmark(), ("A tracks-only batch must not drop the Place Page undo"));

  // Bookmark ids that are all stale: still nothing was stashed by this batch.
  bmManager.GetEditSession().DeleteBookmarksAndTracks({bm3}, {} /* trackIds */, {} /* areaIds */);
  TEST(bmManager.HasRecentlyDeletedBookmark(), ("An all-stale batch must not drop the undo either"));

  // Areas only, with a stale one: the undo stays as well.
  auto const areasCat = CreateAreasCategory(bmManager, "areas");
  auto const [area1, area2] = GetSquareAndTriangle(bmManager, areasCat);
  bmManager.GetEditSession().DeleteArea(area2);
  bmManager.GetEditSession().DeleteBookmarksAndTracks({} /* bookmarkIds */, {} /* trackIds */, {area1, area2});
  TEST(bmManager.GetAreaIds(areasCat).empty(), ());
  TEST(bmManager.HasRecentlyDeletedBookmark(), ("An areas-only batch must not drop the undo"));

  // A batch that really deletes a bookmark has no undo of its own, so the stash is dropped.
  bmManager.GetEditSession().DeleteBookmarksAndTracks({bm1, bm3}, {trk2}, {} /* areaIds */);
  TEST_EQUAL(bmManager.GetUserMarkIds(cat).size(), 1, ());
  TEST_EQUAL(bmManager.GetTrackIds(cat).size(), 0, ());
  TEST(bmManager.HasBookmark(bm2), ("Only the listed bookmarks are deleted"));
  TEST(!bmManager.HasRecentlyDeletedBookmark(), ());
}

UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_BatchMove)
{
  ScopedBookmarksDir scopedDir;
  Framework fm(kFrameworkParams, false /* loadMaps */);
  BookmarkManager & bmManager = fm.GetBookmarkManager();
  bmManager.EnableTestMode(true);

  auto const cat1 = bmManager.CreateBookmarkCategory("cat1", false /* autoSave */);
  auto const cat2 = bmManager.CreateBookmarkCategory("cat2", false /* autoSave */);
  auto const bm1 = AddBookmark(bmManager, cat1, 10);
  auto const bm2 = AddBookmark(bmManager, cat1, 20);
  auto const trk = AddTrack(bmManager, cat1);
  auto const staleBm = AddBookmark(bmManager, cat1, 30);
  bmManager.GetEditSession().DeleteBookmark(staleBm);
  auto const areasCat = CreateAreasCategory(bmManager, "areas");
  auto const [area, staleArea] = GetSquareAndTriangle(bmManager, areasCat);
  bmManager.GetEditSession().DeleteArea(staleArea);

  bmManager.GetEditSession().MoveBookmarksAndTracks({bm1, staleBm}, {trk}, {area, staleArea}, cat2);
  TEST_EQUAL(bmManager.GetUserMarkIds(cat1).size(), 1, ("bm2 stays behind"));
  TEST_EQUAL(bmManager.GetUserMarkIds(cat2).size(), 1, ());
  TEST_EQUAL(bmManager.GetTrackIds(cat1).size(), 0, ());
  TEST_EQUAL(bmManager.GetTrackIds(cat2).size(), 1, ());
  TEST_EQUAL(bmManager.GetBookmark(bm1)->GetGroupId(), cat2, ());
  TEST(bmManager.GetAreaIds(areasCat).empty(), ());
  TEST_EQUAL(bmManager.GetAreaGroupId(area), cat2, ());
  // A move is a real change of the last edited category, so the SetLastEditedBmCategory() guard must not swallow it.
  TEST_EQUAL(bmManager.LastEditedBMCategory(), cat2, ());

  // Moving into the category the items already belong to is the no-op the chooser hands back when the current
  // list is picked; it must not detach anything.
  bmManager.GetEditSession().MoveBookmarksAndTracks({bm1}, {trk}, {area}, cat2);
  TEST_EQUAL(bmManager.GetUserMarkIds(cat2).size(), 1, ());
  TEST_EQUAL(bmManager.GetTrackIds(cat2).size(), 1, ());
  TEST_EQUAL(bmManager.GetAreaIds(cat2).size(), 1, ());

  // A destination that disappeared between snapshot and tap leaves everything where it was.
  bmManager.GetEditSession().DeleteBmCategory(cat2, true /* permanently */);
  bmManager.GetEditSession().MoveBookmarksAndTracks({bm2}, {} /* trackIds */, {} /* areaIds */, cat2);
  TEST_EQUAL(bmManager.GetUserMarkIds(cat1).size(), 1, ());
  TEST_EQUAL(bmManager.GetBookmark(bm2)->GetGroupId(), cat1, ());
}

UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_BatchColor)
{
  ScopedBookmarksDir scopedDir;
  Framework fm(kFrameworkParams, false /* loadMaps */);
  BookmarkManager & bmManager = fm.GetBookmarkManager();
  bmManager.EnableTestMode(true);

  auto const cat = bmManager.CreateBookmarkCategory("cat", false /* autoSave */);
  auto const bm = AddBookmark(bmManager, cat, 10);
  auto const trk = AddTrack(bmManager, cat);
  auto const staleBm = AddBookmark(bmManager, cat, 20);
  bmManager.GetEditSession().DeleteBookmark(staleBm);

  auto const areasCat = CreateAreasCategory(bmManager, "areas");
  auto const [area, staleArea] = GetSquareAndTriangle(bmManager, areasCat);
  bmManager.GetEditSession().DeleteArea(staleArea);

  auto const seed = dp::Color(1, 2, 3, 255);
  bmManager.SetLastEditedBmColor(kml::MakeCustomBookmarkColorData(seed));

  // Tracks and areas only: the color the next new bookmark gets must not move.
  auto const trackColor = dp::Color(200, 100, 50, 255);
  bmManager.GetEditSession().SetBookmarksAndTracksColor({} /* bookmarkIds */, {trk}, {area, staleArea}, trackColor);
  TEST_EQUAL(bmManager.GetTrack(trk)->GetColor(0), trackColor, ());
  TEST_EQUAL(GetAreaColor(bmManager.GetArea(area)->m_style), trackColor, ());
  TEST_EQUAL(bmManager.LastEditedBMColor().m_rgba, seed.GetRGBA(), ());

  // Bookmark ids that are all stale must be treated as a tracks-only batch.
  bmManager.GetEditSession().SetBookmarksAndTracksColor({staleBm}, {trk}, {} /* areaIds */, dp::Color(9, 9, 9, 255));
  TEST_EQUAL(bmManager.LastEditedBMColor().m_rgba, seed.GetRGBA(), ());

  // Reaching a live bookmark does move it, and the color is stored as an explicit custom one.
  auto const newColor = dp::Color(10, 20, 30, 255);
  bmManager.GetEditSession().SetBookmarksAndTracksColor({bm, staleBm}, {trk}, {} /* areaIds */, newColor);
  TEST_EQUAL(bmManager.GetBookmark(bm)->GetData().m_color.m_rgba, newColor.GetRGBA(), ());
  TEST_EQUAL(bmManager.GetBookmark(bm)->GetData().m_color.m_predefinedColor, kml::PredefinedColor::None, ());
  TEST_EQUAL(bmManager.GetTrack(trk)->GetColor(0), newColor, ());
  TEST_EQUAL(bmManager.LastEditedBMColor().m_rgba, newColor.GetRGBA(), ());
}

UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_Getting)
{
  ScopedBookmarksDir scopedDir;
  Framework fm(kFrameworkParams);
  fm.OnSize(800, 400);
  fm.ShowRect(m2::RectD(0, 0, 80, 40));

  // This is not correct because Framework::OnSize doesn't work until SetRenderPolicy is called.
  // TEST(AlmostEqualULPs(m2::PointD(400, 200), pixC), (pixC));

  BookmarkManager & bmManager = fm.GetBookmarkManager();
  bmManager.EnableTestMode(true);

  vector<string> const arrCat = {"cat1", "cat2", "cat3"};

  auto const cat1 = bmManager.CreateBookmarkCategory(arrCat[0], false /* autoSave */);
  auto const cat2 = bmManager.CreateBookmarkCategory(arrCat[1], false /* autoSave */);
  auto const cat3 = bmManager.CreateBookmarkCategory(arrCat[2], false /* autoSave */);

  kml::BookmarkData bm1;
  kml::SetDefaultStr(bm1.m_name, "1");
  bm1.m_point = m2::PointD(38, 20);
  auto const * pBm1 = bmManager.GetEditSession().CreateBookmark(std::move(bm1), cat1);

  kml::BookmarkData bm2;
  kml::SetDefaultStr(bm2.m_name, "2");
  bm2.m_point = m2::PointD(41, 20);
  auto const * pBm2 = bmManager.GetEditSession().CreateBookmark(std::move(bm2), cat2);

  kml::BookmarkData bm3;
  kml::SetDefaultStr(bm3.m_name, "3");
  bm3.m_point = m2::PointD(41, 40);
  auto const * pBm3 = bmManager.GetEditSession().CreateBookmark(std::move(bm3), cat3);

  TEST_NOT_EQUAL(pBm1->GetGroupId(), pBm2->GetGroupId(), ());
  TEST_NOT_EQUAL(pBm1->GetGroupId(), pBm3->GetGroupId(), ());
  TEST_NOT_EQUAL(pBm1->GetGroupId(), pBm3->GetGroupId(), ());

  TEST_EQUAL(bmManager.GetBmGroupsCount(), 3, ());

  Bookmark const * mark = GetBookmark(fm, m2::PointD(41, 20));
  TEST_EQUAL(bmManager.GetCategoryName(mark->GetGroupId()), "cat2", ());

  TEST(!IsValidBookmark(fm, m2::PointD(0, 0)), ());
  TEST(!IsValidBookmark(fm, m2::PointD(800, 400)), ());

  mark = GetBookmark(fm, m2::PointD(41, 40));
  TEST_EQUAL(bmManager.GetCategoryName(mark->GetGroupId()), "cat3", ());

  kml::BookmarkData bm4;
  kml::SetDefaultStr(bm4.m_name, "4");
  bm4.m_point = m2::PointD(41, 40);
  bm4.m_color.m_predefinedColor = kml::PredefinedColor::Blue;
  auto const * pBm4 = bmManager.GetEditSession().CreateBookmark(std::move(bm4), cat3);

  TEST_EQUAL(pBm3->GetGroupId(), pBm4->GetGroupId(), ());

  mark = GetBookmark(fm, m2::PointD(41, 40));

  // Should find last added valid result, there two results with the
  // same coordinates 3 and 4, but 4 was added later.
  TEST_EQUAL(kml::GetDefaultStr(mark->GetName()), "4", ());
  TEST_EQUAL(mark->GetColor(), kml::PredefinedColor::Blue, ());

  TEST_EQUAL(bmManager.GetUserMarkIds(mark->GetGroupId()).size(), 2, ());
  bmManager.GetEditSession().DeleteBookmark(mark->GetId());
  TEST_EQUAL(bmManager.GetUserMarkIds(cat3).size(), 1, ());
}

namespace
{
void CheckPlace(Framework const & fm, std::shared_ptr<MwmInfo> const & mwmInfo, double lat, double lon,
                StringUtf8Multilang const & streetNames, std::string const & houseNumber)
{
  auto const info = fm.GetAddressAtPoint(mercator::FromLatLon(lat, lon));

  feature::NameParamsOut out;
  feature::GetReadableName(
      {streetNames, mwmInfo->GetRegionData(), languages::GetCurrentMapLanguage(), false /* allowTranslit */}, out);

  TEST_EQUAL(info.m_street.m_name, out.primary, ());
  TEST_EQUAL(info.GetHouseNumber(), houseNumber, ());
}
}  // namespace

UNIT_TEST(Bookmarks_AddressInfo)
{
  // Maps added in constructor (we need minsk-pass.mwm only)
  Framework fm({} /* params */, false /* loadMaps */);
  auto const regResult = fm.RegisterMap(platform::LocalCountryFile::MakeForTesting("minsk-pass"));
  fm.OnSize(800, 600);

  TEST_EQUAL(regResult.second, MwmSet::RegResult::Success, ());

  auto mwmInfo = regResult.first.GetInfo();

  TEST(mwmInfo != nullptr, ());

  StringUtf8Multilang streetNames;
  streetNames.AddString("default", "вуліца Карла Маркса");
  streetNames.AddString("int_name", "vulica Karla Marksa");
  streetNames.AddString("be", "вуліца Карла Маркса");
  streetNames.AddString("ru", "улица Карла Маркса");

  CheckPlace(fm, mwmInfo, 53.8964918, 27.555559, streetNames, "10" /* houseNumber */);
  CheckPlace(fm, mwmInfo, 53.8964365, 27.5554007, streetNames, "10" /* houseNumber */);
}

UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_NamedLink)
{
  ScopedBookmarksDir scopedDir;
  Framework fm(kFrameworkParams, false /* loadMaps */);
  TEST_EQUAL(fm.RegisterMap(platform::LocalCountryFile::MakeForTesting("minsk-pass")).second,
             MwmSet::RegResult::Success, ());
  fm.OnSize(800, 600);

  auto & manager = fm.GetBookmarkManager();
  manager.EnableTestMode(true);
  struct Case
  {
    char const * m_url;
    char const * m_customName;
    bool m_isFeature;
  };
  for (auto const & test :
       {Case{"geo:0,0?q=53.89395,27.567365(Meetingpoint)", "Meetingpoint", true},
        Case{"om://map?ll=53.89395,27.567365&n=Meetingpoint", "Meetingpoint", true},
        Case{"geo:53.89395,27.567365", "", true},
        Case{"geo:0,0?q=53.893603,27.567032(Meetingpoint)", "Meetingpoint", true},
        Case{"geo:53.893603,27.567032", "", true}, Case{"geo:0,0?q=0,0(Meetingpoint)", "Meetingpoint", false}})
  {
    TEST_EQUAL(fm.ParseAndSetApiURL(test.m_url), url_scheme::ParsedMapApi::UrlType::Map, (test.m_url));
    fm.ExecuteMapApiRequest();
    auto const info = fm.GetCurrentPlacePageInfo();
    TEST_EQUAL(info.IsFeature(), test.m_isFeature, (test.m_url));
    auto data = info.MakeBookmarkData();
    auto const title = test.m_customName[0] != '\0' ? string(test.m_customName) : GetPreferredBookmarkName(data);
    auto const names = data.m_name;
    auto const types = data.m_featureTypes;
    auto const icon = data.m_icon;
    TEST_EQUAL(kml::GetDefaultStr(data.m_customName), test.m_customName, (test.m_url));
    if (info.IsFeature())
    {
      TEST_EQUAL(kml::GetDefaultStr(names),
                 info.GetDefaultName().empty() ? info.GetAddress() : string(info.GetDefaultName()), ());
      info.GetNameMultilang().ForEach([&](int8_t lang, std::string_view name)
      { TEST_EQUAL(names.at(lang), name, (lang)); });
      TEST_EQUAL(types.size(), info.GetTypes().Size(), ());
      for (auto type : info.GetTypes())
        TEST(base::IsExist(types, type), (type));
      if (!info.IsBuilding())
      {
        TEST_EQUAL(info.GetDefaultName(), "Родны Кут", ());
        TEST_EQUAL(icon, kml::BookmarkIcon::Food, ());
      }
    }
    else
    {
      TEST_EQUAL(kml::GetDefaultStr(names), title, ());
      TEST(types.empty(), ());
    }
    data.m_point = info.GetMercator();
    data.m_color = fm.LastEditedBMColor();
    auto const category = manager.CreateBookmarkCategory("Linked places", false /* autoSave */);
    auto const id = manager.GetEditSession().CreateBookmark(std::move(data), category)->GetId();
    TEST_EQUAL(manager.GetBookmark(id)->GetPreferredName(), title, ());

    string saved;
    MemWriter writer(saved);
    TEST(manager.SaveBookmarkCategory(category, writer, FileType::Kml), ());
    if (test.m_customName[0] != '\0')
      TEST(saved.find("<name>" + title + "</name>") != string::npos, (saved));
    manager.GetEditSession().DeleteBmCategory(category, true /* permanently */);

    BookmarkManager::KMLDataCollection collection;
    collection.emplace_back("", LoadKmlData(MemReader(saved.data(), saved.size()), FileType::Kml));
    TEST(collection.back().second, ());
    manager.CreateCategories(std::move(collection));
    auto const reloadedCategory = manager.GetCategoryId("Linked places");
    auto const & ids = manager.GetUserMarkIds(reloadedCategory);
    TEST_EQUAL(ids.size(), 1, ());
    auto const * bookmark = manager.GetBookmark(*ids.begin());
    auto const & reloaded = bookmark->GetData();
    TEST_EQUAL(reloaded.m_name, names, ());
    TEST_EQUAL(kml::GetDefaultStr(reloaded.m_customName), test.m_customName, ());
    TEST_EQUAL(reloaded.m_featureTypes, types, ());
    TEST_EQUAL(reloaded.m_icon, icon, ());

    place_page::BuildInfo buildInfo;
    buildInfo.m_userMarkId = bookmark->GetId();
    fm.BuildAndSetPlacePageInfo(buildInfo);
    TEST_EQUAL(fm.GetCurrentPlacePageInfo().GetTitle(), title, ());

    search::Emitter emitter;
    base::Cancellable cancellable;
    search::bookmarks::Processor processor(emitter, cancellable);
    processor.Add(bookmark->GetId(), search::bookmarks::Doc(reloaded, "en"));
    processor.AttachToGroup(bookmark->GetId(), reloadedCategory);
    processor.EnableIndexingOfBookmarkGroup(reloadedCategory, true /* enable */);
    for (auto const & query : {title, string(info.GetDefaultName())})
    {
      if (query.empty())
        continue;
      emitter.Init([](search::Results const &) {});
      vector<strings::UniString> tokens;
      auto const isPrefix = search::TokenizeStringAndCheckIfLastTokenIsPrefix(query, tokens);
      search::bookmarks::Processor::Params params;
      params.Init(query, tokens, isPrefix);
      processor.Search(params);
      auto const & results = emitter.GetResults().GetBookmarksResults();
      TEST_EQUAL(results.size(), 1, (query));
      TEST_EQUAL(results.front().m_id, bookmark->GetId(), (query));
    }
    manager.GetEditSession().DeleteBmCategory(reloadedCategory, true /* permanently */);
  }
}

UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_TransitCustomNames)
{
  ScopedBookmarksDir scopedDir;
  Framework fm(kFrameworkParams, false /* loadMaps */);
  platform::LocalCountryFile country(GetPlatform().SettingsDir(), platform::CountryFile("BookmarkTransitNames"), 0);
  {
    generator::tests_support::TestMwmBuilder builder(country, feature::DataHeader::MapType::Country);
    builder.SetMwmLanguages({"en"});
    generator::tests_support::TestPOI stop(mercator::FromLatLon(1, 1), "Station", "en");
    stop.SetTypes({{"highway", "bus_stop"}});
    generator::tests_support::TestPOI entrance(mercator::FromLatLon(2, 2), "Station", "en");
    entrance.SetTypes({{"railway", "subway_entrance"}});
    for (auto * poi : {&stop, &entrance})
    {
      poi->GetMetadata().Set(feature::Metadata::FMD_LOCAL_REF, "2");
      builder.Add(*poi);
    }
  }
  TEST_EQUAL(fm.RegisterMap(country).second, MwmSet::RegResult::Success, ());
  fm.OnSize(800, 600);
  auto & manager = fm.GetBookmarkManager();
  manager.EnableTestMode(true);
  auto const category = manager.CreateBookmarkCategory("Transit names", false /* autoSave */);

  for (auto const & [url, defaultTitle] : {pair{"om://map?ll=1,1&n=Meetingpoint%20%282%29", "Station (2)"},
                                           pair{"om://map?ll=2,2&n=Meetingpoint%20%282%29", "2 (Station)"}})
  {
    TEST_EQUAL(fm.ParseAndSetApiURL(url), url_scheme::ParsedMapApi::UrlType::Map, (url));
    fm.ExecuteMapApiRequest();
    auto const & info = fm.GetCurrentPlacePageInfo();
    TEST(info.IsFeature(), (url));
    TEST_EQUAL(info.GetTitle(), "Meetingpoint (2)", (url));
    auto data = info.MakeBookmarkData();
    data.m_point = info.GetMercator();
    auto const * bookmark = manager.GetEditSession().CreateBookmark(std::move(data), category);
    auto const id = bookmark->GetId();
    place_page::BuildInfo buildInfo;
    buildInfo.m_userMarkId = id;
    fm.BuildAndSetPlacePageInfo(buildInfo);
    TEST_EQUAL(bookmark->GetPreferredName(), "Meetingpoint (2)", (url));
    TEST_EQUAL(fm.GetCurrentPlacePageInfo().GetTitle(), "Meetingpoint (2)", (url));

    for (auto const * name : {"Meetingpoint", ""})
    {
      manager.GetEditSession().GetBookmarkForEdit(id)->SetCustomName(name);
      fm.BuildAndSetPlacePageInfo(buildInfo);
      TEST_EQUAL(bookmark->GetPreferredName(), name[0] != '\0' ? name : "Station", (url));
      TEST_EQUAL(fm.GetCurrentPlacePageInfo().GetTitle(), name[0] != '\0' ? name : defaultTitle, (url));
    }
  }
}

UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_MyPositionName)
{
  ScopedBookmarksDir scopedDir;
  Framework fm(kFrameworkParams, false /* loadMaps */);
  fm.AddString("core_my_position", "My Position");
  fm.GetBookmarkManager().MyPositionMark().SetUserPosition(mercator::FromLatLon(53.89395, 27.567365),
                                                           true /* hasPosition */);
  place_page::BuildInfo buildInfo;
  buildInfo.m_isMyPosition = true;
  buildInfo.m_match = place_page::BuildInfo::Match::Nothing;
  fm.BuildAndSetPlacePageInfo(buildInfo);
  auto const & info = fm.GetCurrentPlacePageInfo();
  TEST(info.IsMyPosition(), ());
  TEST_EQUAL(info.GetTitle(), "My Position", ());

  auto const nameBefore = platform::GetLocalizedMyPositionBookmarkName();
  auto const data = info.MakeBookmarkData();
  auto const nameAfter = platform::GetLocalizedMyPositionBookmarkName();
  auto const & name = kml::GetDefaultStr(data.m_name);
  TEST(!name.empty(), ());
  TEST(name == nameBefore || name == nameAfter, (name));
  TEST(data.m_customName.empty(), ());
  TEST(data.m_featureTypes.empty(), ());
}

UNIT_TEST(Bookmarks_IllegalFileName)
{
  vector<string> const arrIllegal = {"?", "?|", "ч\"x", "|x:", "x<>y", "xy*地圖"};
  vector<string> const arrLegal = {"", "", "чx", "x", "xy", "xy地圖"};

  for (size_t i = 0; i < arrIllegal.size(); ++i)
    TEST_EQUAL(arrLegal[i], RemoveInvalidSymbols(arrIllegal[i]), ());
}

UNIT_TEST(Bookmarks_UniqueFileName)
{
  string const BASE = "SomeUniqueFileName";
  string const FILEBASE = base::JoinPath(".", BASE);
  string const FILENAME = FILEBASE + string{kKmlExtension};

  {
    FileWriter file(FILENAME);
    file.Write(FILENAME.data(), FILENAME.size());
  }

  string gen = GenerateUniqueFileName(".", BASE);
  TEST_NOT_EQUAL(gen, FILENAME, ());
  TEST_EQUAL(gen, FILEBASE + "1.kml", ());

  string const FILENAME1 = gen;
  {
    FileWriter file(FILENAME1);
    file.Write(FILENAME1.data(), FILENAME1.size());
  }
  gen = GenerateUniqueFileName(".", BASE);
  TEST_NOT_EQUAL(gen, FILENAME, ());
  TEST_NOT_EQUAL(gen, FILENAME1, ());
  TEST_EQUAL(gen, FILEBASE + "2.kml", ());

  FileWriter::DeleteFileX(FILENAME);
  FileWriter::DeleteFileX(FILENAME1);

  gen = GenerateUniqueFileName(".", BASE);
  TEST_EQUAL(gen, FILENAME, ());
}

namespace
{
// Builds a UTF-8 string overshooting BOTH NAME_MAX flavors (bytes and UTF-16
// units) so the name fails on every target platform.
string MakeLongUtf8Name(string_view seed, size_t minBytes = 800, size_t minCodepoints = 280)
{
  size_t const seedCodepoints = strings::Utf8Length(seed);
  string out;
  out.reserve(minBytes + seed.size());
  size_t codepoints = 0;
  while (out.size() < minBytes || codepoints < minCodepoints)
  {
    out.append(seed);
    codepoints += seedCodepoints;
  }
  return out;
}

// Mirrors the platform-specific NAME_MAX semantics enforced by
// TruncateToValidFileName: UTF-16 code units on Apple, UTF-8 bytes elsewhere.
size_t MeasureFileNameLength(string const & s)
{
#if defined(OMIM_OS_IPHONE) || defined(OMIM_OS_MAC)
  return strings::ToUtf16(s).size();
#else
  return s.size();
#endif
}

bool SaveBookmarkUsingCorePipeline(string const & categoryName)
{
  string const filePath = GenerateValidAndUniqueFilePath(categoryName, FileType::Kml);

  kml::FileData kmlData;
  kml::SetDefaultStr(kmlData.m_categoryData.m_name, categoryName);

  try
  {
    if (!SaveKmlFileSafe(kmlData, filePath, FileType::Kml))
      return false;
  }
  catch (std::exception const & ex)
  {
    LOG(LWARNING, ("SaveKmlFileSafe threw on long file name (basename bytes:",
                   filePath.size() - GetBookmarksDirectory().size() - 1, "):", ex.what()));
    return false;
  }
  return Platform::IsFileExistsByFullPath(filePath);
}
}  // namespace

UNIT_TEST(Bookmarks_TruncateToValidFileName_ShortNameUntouched)
{
  TEST_EQUAL(TruncateToValidFileName(""), "", ());
  TEST_EQUAL(TruncateToValidFileName("hello"), "hello", ());
  TEST_EQUAL(TruncateToValidFileName("Bookmarks"), "Bookmarks", ());
  TEST_EQUAL(TruncateToValidFileName("Очень короткое название"), "Очень короткое название", ());
  TEST_EQUAL(TruncateToValidFileName("地圖"), "地圖", ());
}

UNIT_TEST(Bookmarks_TruncateToValidFileName_AsciiClampedToLimit)
{
  string const longName(500, 'a');
  string const truncated = TruncateToValidFileName(longName);
  TEST_LESS_OR_EQUAL(MeasureFileNameLength(truncated), kMaxFileNameLength, ());
  TEST(longName.starts_with(truncated), ("must be a prefix of the input"));
}

UNIT_TEST(Bookmarks_TruncateToValidFileName_CyrillicRespectsLimit)
{
  string longCyrillic;
  while (longCyrillic.size() < 1000)
    longCyrillic.append("Очень длинное имя ");
  string const truncated = TruncateToValidFileName(longCyrillic);
  TEST_LESS_OR_EQUAL(MeasureFileNameLength(truncated), kMaxFileNameLength, ());
  TEST(::utf8::is_valid(truncated.begin(), truncated.end()), ("UTF-8 must remain well-formed"));
  TEST(longCyrillic.starts_with(truncated), ());
}

UNIT_TEST(Bookmarks_TruncateToValidFileName_ChineseRespectsLimit)
{
  string longChinese;
  while (longChinese.size() < 1000)
    longChinese.append("地圖標籤旅行路線");
  string const truncated = TruncateToValidFileName(longChinese);
  TEST_LESS_OR_EQUAL(MeasureFileNameLength(truncated), kMaxFileNameLength, ());
  TEST(::utf8::is_valid(truncated.begin(), truncated.end()), ());
  TEST_EQUAL(truncated.size() % 3, 0, ("CJK glyphs are 3 bytes -- must not split"));
}

// 4-byte UTF-8 emoji = supplementary-plane codepoint = surrogate pair (2
// UTF-16 units). Verifies the truncator counts surrogate pairs correctly on
// Apple and bytes correctly elsewhere.
UNIT_TEST(Bookmarks_TruncateToValidFileName_EmojiKeepsCodepointBoundaries)
{
  string longEmoji;
  for (int i = 0; i < 300; ++i)
    longEmoji.append("🗺");
  string const truncated = TruncateToValidFileName(longEmoji);
  TEST_LESS_OR_EQUAL(MeasureFileNameLength(truncated), kMaxFileNameLength, ());
  TEST(::utf8::is_valid(truncated.begin(), truncated.end()), ());
  TEST_EQUAL(truncated.size() % 4, 0, ("4-byte UTF-8 codepoint must not be split"));
}

UNIT_TEST(Bookmarks_TruncateToValidFileName_ExactlyAtLimit)
{
  string const exact(kMaxFileNameLength, 'a');  // ASCII -- bytes == UTF-16 units.
  TEST_EQUAL(TruncateToValidFileName(exact), exact, ("at-the-limit input must pass through"));
}

// Verifies the byte-count fast path doesn't cause spurious truncation: a name
// whose byte count exceeds the limit but whose UTF-16 unit count fits must be
// returned unchanged on Apple (where the limit is in UTF-16 units). On
// byte-counted platforms the same input legitimately needs truncation.
UNIT_TEST(Bookmarks_TruncateToValidFileName_NoUnnecessaryTruncation)
{
  // 150 Cyrillic codepoints = 300 UTF-8 bytes = 150 UTF-16 units. Over the
  // byte limit, under the UTF-16-unit limit.
  string name;
  for (int i = 0; i < 150; ++i)
    name.append("я");
  TEST_GREATER(name.size(), kMaxFileNameLength, ("byte fast-path must not short-circuit"));

  string const truncated = TruncateToValidFileName(name);
  if (MeasureFileNameLength(name) <= kMaxFileNameLength)
    TEST_EQUAL(truncated, name, ("input fits the platform's NAME_MAX -- must not be truncated"));
  else
    TEST_LESS_OR_EQUAL(MeasureFileNameLength(truncated), kMaxFileNameLength, ());
}

// Exercises the SaveBookmarks file-name path with names that overflow NAME_MAX
// on at least one target platform. Each test uses ScopedBookmarksDir.

UNIT_TEST(Bookmarks_SaveLongFileName_ASCII)
{
  ScopedBookmarksDir scopedDir;
  TEST(SaveBookmarkUsingCorePipeline(MakeLongUtf8Name("a")), ());
}

UNIT_TEST(Bookmarks_SaveLongFileName_Cyrillic)
{
  ScopedBookmarksDir scopedDir;
  TEST(SaveBookmarkUsingCorePipeline(MakeLongUtf8Name("Очень длинное название трека ")), ());
}

UNIT_TEST(Bookmarks_SaveLongFileName_Chinese)
{
  ScopedBookmarksDir scopedDir;
  TEST(SaveBookmarkUsingCorePipeline(MakeLongUtf8Name("地圖標籤旅行路線")), ());
}

UNIT_TEST(Bookmarks_SaveLongFileName_Arabic)
{
  ScopedBookmarksDir scopedDir;
  TEST(SaveBookmarkUsingCorePipeline(MakeLongUtf8Name("علامة طويلة جدا ")), ());
}

UNIT_TEST(Bookmarks_SaveLongFileName_Emoji)
{
  ScopedBookmarksDir scopedDir;
  TEST(SaveBookmarkUsingCorePipeline(MakeLongUtf8Name("🗺️📍🚶‍♂️")), ());
}

UNIT_TEST(Bookmarks_SaveLongFileName_Mixed)
{
  ScopedBookmarksDir scopedDir;
  TEST(SaveBookmarkUsingCorePipeline(MakeLongUtf8Name("Trip 旅行 Поход 🥾 ")), ());
}

// Destination basename hits exactly NAME_MAX; the ".tmp<thread_id>" suffix
// added by WriteToTempAndRenameToFile pushes open() over.
UNIT_TEST(Bookmarks_SaveLongFileName_BoundaryAtNameMax)
{
  ScopedBookmarksDir scopedDir;
  TEST(SaveBookmarkUsingCorePipeline(MakeLongUtf8Name("a", 251, 251)), ());
}

// Production uses autoSave=true, so a too-long name throws from EditSession's
// destructor (implicitly noexcept) -> std::terminate. To keep the test binary
// alive we disable autoSave and call SaveBookmarks in a try/catch; the
// underlying file-name pipeline is identical.
UNIT_CLASS_TEST(Runner, Bookmarks_SaveLongCategoryName_ThroughBookmarkManager)
{
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  string const longName = MakeLongUtf8Name("Очень длинное имя категории закладок ");
  auto const catId = bmManager.CreateBookmarkCategory(longName, false /* autoSave */);
  {
    auto editSession = bmManager.GetEditSession();
    kml::BookmarkData bm;
    bm.m_point = m2::PointD(0.0, 0.0);
    kml::SetDefaultStr(bm.m_name, "pt");
    auto const bmId = editSession.CreateBookmark(std::move(bm))->GetId();
    editSession.AttachBookmark(bmId, catId);
  }

  try
  {
    bmManager.SaveBookmarks({catId});
  }
  catch (std::exception const & ex)
  {
    TEST(false, ("SaveBookmarks threw on long category name:", ex.what()));
  }

  string const filePath = bmManager.GetCategoryFileName(catId);
  TEST(!filePath.empty(), ("BookmarkManager did not assign a file name on save"));
  TEST(Platform::IsFileExistsByFullPath(filePath), ("Bookmarks file was not created on disk:", filePath));
}

// Two categories whose names share a 200-byte prefix and differ only after
// truncate to the same on-disk basename. GenerateUniqueFileName must
// disambiguate with a numeric suffix, and the in-file <name> elements must
// retain the FULL original strings (truncation only affects the file path).
UNIT_CLASS_TEST(Runner, Bookmarks_TruncatedFileName_CategoryCollision)
{
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  string const sharedPrefix(kMaxFileNameLength, 'A');
  string const nameA = sharedPrefix + " category Alpha";
  string const nameB = sharedPrefix + " category Beta";

  auto const saveCategoryWithMarker = [&](string const & name)
  {
    auto const cat = bmManager.CreateBookmarkCategory(name, false /* autoSave */);
    {
      auto session = bmManager.GetEditSession();
      kml::BookmarkData bm;
      bm.m_point = m2::PointD(0.0, 0.0);
      kml::SetDefaultStr(bm.m_name, "pt");
      auto const bmId = session.CreateBookmark(std::move(bm))->GetId();
      session.AttachBookmark(bmId, cat);
    }
    bmManager.SaveBookmarks({cat});
    return cat;
  };

  auto const catA = saveCategoryWithMarker(nameA);
  auto const catB = saveCategoryWithMarker(nameB);

  string const pathA = bmManager.GetCategoryFileName(catA);
  string const pathB = bmManager.GetCategoryFileName(catB);

  TEST_NOT_EQUAL(pathA, pathB, ("colliding names must produce distinct file paths"));
  TEST(Platform::IsFileExistsByFullPath(pathA), (pathA));
  TEST(Platform::IsFileExistsByFullPath(pathB), (pathB));

  auto const dataA = LoadKmlFile(pathA, FileType::Kml);
  auto const dataB = LoadKmlFile(pathB, FileType::Kml);
  TEST(dataA != nullptr, (pathA));
  TEST(dataB != nullptr, (pathB));
  TEST_EQUAL(kml::GetDefaultStr(dataA->m_categoryData.m_name), nameA, ());
  TEST_EQUAL(kml::GetDefaultStr(dataB->m_categoryData.m_name), nameB, ());
}

// Same collision shape as above, but both categories are saved in a single
// SaveBookmarks({catA, catB}) batch -- this is what NotifyChanges does at
// bookmark_manager.cpp:625 when multiple new categories become dirty in one
// change-tracker tick. PrepareToSaveBookmarks must not pick the same path for
// two iterations, even though neither file is on disk yet at picking time.
UNIT_CLASS_TEST(Runner, Bookmarks_TruncatedFileName_BatchedCollision)
{
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  string const sharedPrefix(kMaxFileNameLength, 'B');
  string const nameA = sharedPrefix + " Alpha";
  string const nameB = sharedPrefix + " Beta";

  auto const catA = bmManager.CreateBookmarkCategory(nameA, false /* autoSave */);
  auto const catB = bmManager.CreateBookmarkCategory(nameB, false /* autoSave */);
  for (auto const cat : {catA, catB})
  {
    auto session = bmManager.GetEditSession();
    kml::BookmarkData bm;
    bm.m_point = m2::PointD(0.0, 0.0);
    kml::SetDefaultStr(bm.m_name, "pt");
    auto const bmId = session.CreateBookmark(std::move(bm))->GetId();
    session.AttachBookmark(bmId, cat);
  }

  bmManager.SaveBookmarks({catA, catB});

  string const pathA = bmManager.GetCategoryFileName(catA);
  string const pathB = bmManager.GetCategoryFileName(catB);
  TEST_NOT_EQUAL(pathA, pathB, ("batched save must produce distinct file paths"));
  TEST(Platform::IsFileExistsByFullPath(pathA), (pathA));
  TEST(Platform::IsFileExistsByFullPath(pathB), (pathB));

  auto const dataA = LoadKmlFile(pathA, FileType::Kml);
  auto const dataB = LoadKmlFile(pathB, FileType::Kml);
  TEST(dataA != nullptr, (pathA));
  TEST(dataB != nullptr, (pathB));
  TEST_EQUAL(kml::GetDefaultStr(dataA->m_categoryData.m_name), nameA, ());
  TEST_EQUAL(kml::GetDefaultStr(dataB->m_categoryData.m_name), nameB, ());
}

// Truncation only applies to the on-disk basename; the in-file <name>
// elements (category + bookmark + track) must round-trip the full UTF-8 input.
UNIT_CLASS_TEST(Runner, Bookmarks_LongName_FullNamePreservedInKml)
{
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  // Use a non-whitespace separator: KML/GPX readers normalise trailing
  // whitespace inside text elements, which would mask the round-trip check.
  string const longCatName = MakeLongUtf8Name("Очень длинное название категории.");
  string const longBookmarkName = MakeLongUtf8Name("Очень длинное название точки.");
  string const longTrackName = MakeLongUtf8Name("Очень длинное название трека.");

  auto const catId = bmManager.CreateBookmarkCategory(longCatName, false /* autoSave */);
  {
    auto session = bmManager.GetEditSession();

    kml::BookmarkData bm;
    bm.m_point = m2::PointD(0.0, 0.0);
    kml::SetDefaultStr(bm.m_name, longBookmarkName);
    auto const bmId = session.CreateBookmark(std::move(bm))->GetId();
    session.AttachBookmark(bmId, catId);

    kml::TrackData trackData;
    trackData.m_name = kml::LocalizableString{{kml::kDefaultLangCode, longTrackName}};
    trackData.m_layers.push_back(kml::TrackLayer());
    trackData.m_geometry.AddLine({{{0.0, 0.0}, 1}, {{1.0, 0.0}, 2}});
    trackData.m_geometry.AddTimestamps({});
    auto const trackId = session.CreateTrack(std::move(trackData))->GetId();
    session.AttachTrack(trackId, catId);
  }

  bmManager.SaveBookmarks({catId});

  string const path = bmManager.GetCategoryFileName(catId);
  string const stem = base::FilenameWithoutExt(base::FileNameFromFullPath(path));
  TEST_LESS_OR_EQUAL(MeasureFileNameLength(stem), kMaxFileNameLength, ("file basename must be truncated:", stem));

  auto const data = LoadKmlFile(path, FileType::Kml);
  TEST(data != nullptr, (path));
  TEST_EQUAL(kml::GetDefaultStr(data->m_categoryData.m_name), longCatName, ());
  TEST_EQUAL(data->m_bookmarksData.size(), 1, ());
  TEST_EQUAL(kml::GetDefaultStr(data->m_bookmarksData.front().m_name), longBookmarkName, ());
  TEST_EQUAL(data->m_tracksData.size(), 1, ());
  TEST_EQUAL(kml::GetDefaultStr(data->m_tracksData.front().m_name), longTrackName, ());
}

// The file-basename truncation lives upstream of every serializer, so KML,
// KMB, and GPX exports must all retain the full <name> regardless of how long
// the input is.
UNIT_TEST(Bookmarks_LongName_FullNamePreservedInExportFormats)
{
  ScopedBookmarksDir scopedDir;
  string const longCatName = MakeLongUtf8Name("Поход в горы.");
  string const longBookmarkName = MakeLongUtf8Name("Точка интереса.");

  kml::FileData src;
  kml::SetDefaultStr(src.m_categoryData.m_name, longCatName);
  {
    kml::BookmarkData bm;
    bm.m_point = m2::PointD(0.0, 0.0);
    kml::SetDefaultStr(bm.m_name, longBookmarkName);
    src.m_bookmarksData.push_back(std::move(bm));
  }

  for (auto const fileType : {FileType::Kml, FileType::Kmb, FileType::Gpx})
  {
    string const path = GenerateValidAndUniqueFilePath(longCatName, fileType);
    TEST(SaveKmlFileSafe(src, path, fileType), (DebugPrint(fileType)));
    TEST(Platform::IsFileExistsByFullPath(path), (DebugPrint(fileType), path));

    auto const loaded = LoadKmlFile(path, fileType);
    TEST(loaded != nullptr, (DebugPrint(fileType), path));
    TEST_EQUAL(kml::GetDefaultStr(loaded->m_categoryData.m_name), longCatName, (DebugPrint(fileType)));
    TEST_EQUAL(loaded->m_bookmarksData.size(), 1, (DebugPrint(fileType)));
    TEST_EQUAL(kml::GetDefaultStr(loaded->m_bookmarksData.front().m_name), longBookmarkName, (DebugPrint(fileType)));
  }
}

UNIT_CLASS_TEST(VisualParamsFixture, Bookmarks_AddingMoving)
{
  ScopedBookmarksDir scopedDir;
  Framework fm(kFrameworkParams);
  fm.OnSize(800, 400);
  fm.ShowRect(m2::RectD(0, 0, 80, 40));

  m2::PointD constexpr globalPoint(40, 20);

  BookmarkManager & bmManager = fm.GetBookmarkManager();
  bmManager.EnableTestMode(true);

  vector<string> const arrCat = {"cat1", "cat2"};
  auto const cat1 = bmManager.CreateBookmarkCategory(arrCat[0], false /* autoSave */);
  auto const cat2 = bmManager.CreateBookmarkCategory(arrCat[1], false /* autoSave */);

  kml::BookmarkData bm1;
  kml::SetDefaultStr(bm1.m_name, "name");
  bm1.m_point = globalPoint;
  auto const * pBm1 = bmManager.GetEditSession().CreateBookmark(std::move(bm1), cat1);
  Bookmark const * mark = GetBookmark(fm, globalPoint);
  TEST_EQUAL(bmManager.GetCategoryName(mark->GetGroupId()), "cat1", ());

  kml::BookmarkData bm2;
  kml::SetDefaultStr(bm2.m_name, "name2");
  bm2.m_point = globalPoint;
  bm2.m_color.m_predefinedColor = kml::PredefinedColor::Blue;
  auto const * pBm11 = bmManager.GetEditSession().CreateBookmark(std::move(bm2), cat1);
  TEST_EQUAL(pBm1->GetGroupId(), pBm11->GetGroupId(), ());
  mark = GetBookmark(fm, globalPoint);
  TEST_EQUAL(bmManager.GetCategoryName(mark->GetGroupId()), "cat1", ());
  TEST_EQUAL(kml::GetDefaultStr(mark->GetName()), "name2", ());
  TEST_EQUAL(mark->GetColor(), kml::PredefinedColor::Blue, ());

  // Edit name, type and category of bookmark
  kml::BookmarkData bm3;
  kml::SetDefaultStr(bm3.m_name, "name3");
  bm3.m_point = globalPoint;
  bm3.m_color.m_predefinedColor = kml::PredefinedColor::Green;
  auto const * pBm2 = bmManager.GetEditSession().CreateBookmark(std::move(bm3), cat2);
  TEST_NOT_EQUAL(pBm1->GetGroupId(), pBm2->GetGroupId(), ());
  TEST_EQUAL(bmManager.GetBmGroupsCount(), 2, ());
  mark = GetBookmark(fm, globalPoint);
  TEST_EQUAL(bmManager.GetCategoryName(mark->GetGroupId()), "cat1", ());
  TEST_EQUAL(bmManager.GetUserMarkIds(cat1).size(), 2, ("Bookmark wasn't moved from one category to another"));
  TEST_EQUAL(kml::GetDefaultStr(mark->GetName()), "name2", ());
  TEST_EQUAL(mark->GetColor(), kml::PredefinedColor::Blue, ());
}

UNIT_TEST(Bookmarks_Sorting)
{
  ScopedBookmarksDir scopedDir;
  Framework fm({} /* params */, false /* loadMaps */);
  fm.RegisterMap(platform::LocalCountryFile::MakeForTesting("World"));

  BookmarkManager & bmManager = fm.GetBookmarkManager();
  bmManager.EnableTestMode(true);

  auto constexpr kDay = std::chrono::hours{24};
  auto constexpr kWeek = 7 * kDay;
  auto constexpr kMonth = 31 * kDay;
  auto constexpr kYear = 365 * kDay;
  auto constexpr kUnknownTime = std::chrono::hours{0};
  auto const currentTime = kml::TimestampClock::now();

  auto const & c = classif();
  auto const setFeatureTypes = [&c](std::vector<std::string> const & readableTypes, kml::BookmarkData & bmData)
  {
    for (auto const & readableType : readableTypes)
    {
      auto const type = c.GetTypeByReadableObjectName(readableType);
      TEST(type != Classificator::INVALID_TYPE, ());
      bmData.m_featureTypes.push_back(type);
    }
  };

  struct TestMarkData
  {
    kml::MarkId m_markId;
    m2::PointD m_position;
    std::chrono::hours m_hoursSinceCreation;
    // Name is autogenerated from types.
    std::vector<std::string> m_types;
  };

  struct TestTrackData
  {
    kml::TrackId m_trackId;
    std::string m_name;
    std::chrono::hours m_hoursSinceCreation;
  };

  auto const kMoscowCenter = mercator::FromLatLon(55.750441, 37.6175138);

  auto const addrMoscow = fm.GetBookmarkManager().GetLocalizedRegionAddress(kMoscowCenter);

  double constexpr kNearR = 20 * 1000;
  m2::PointD const myPos = mercator::GetSmPoint(kMoscowCenter, -kNearR, 0.0);

  std::vector<TestMarkData> const testMarksData = {
      {0, mercator::GetSmPoint(myPos, kNearR * 0.07, 0.0), kDay + std::chrono::hours(1), {"historic-ruins"}},
      {1, mercator::GetSmPoint(myPos, kNearR * 0.06, 0.0), kUnknownTime, {"amenity-restaurant", "cuisine-sushi"}},
      {2, mercator::GetSmPoint(myPos, kNearR * 0.05, 0.0), kUnknownTime, {"shop-music", "shop-gift"}},
      {3, mercator::GetSmPoint(myPos, kNearR * 1.01, 0.0), kWeek + std::chrono::hours(2), {"historic-castle"}},
      {4, mercator::GetSmPoint(myPos, kNearR * 0.04, 0.0), kWeek + std::chrono::hours(3), {"amenity-fast_food"}},
      {5, mercator::GetSmPoint(myPos, kNearR * 1.02, 0.0), kMonth + std::chrono::hours(1), {"historic-memorial"}},
      {6, mercator::GetSmPoint(myPos, kNearR * 0.03, 0.0), kMonth + std::chrono::hours(2), {"shop-music"}},
      {7, mercator::GetSmPoint(myPos, kNearR * 1.05, 0.0), kUnknownTime, {"amenity-cinema"}},
      {8, mercator::GetSmPoint(myPos, kNearR * 0.02, 0.0), std::chrono::hours(1), {"leisure-stadium"}},
      {9, mercator::GetSmPoint(myPos, kNearR * 1.06, 0.0), kDay + std::chrono::hours(3), {"amenity-bar"}},
      {10, mercator::GetSmPoint(myPos, kNearR * 1.03, 0.0), kYear + std::chrono::hours(3), {"historic-castle"}},
      {11, m2::PointD(0.0, 0.0), kWeek + std::chrono::hours(1), {}},
      {12, mercator::GetSmPoint(myPos, kNearR * 1.04, 0.0), kDay + std::chrono::hours(2), {"shop-music"}},
  };

  std::vector<TestTrackData> const testTracksData = {{0, "Z Last Track", kDay + std::chrono::hours(1)},
                                                     {1, "Middle Track", kUnknownTime},
                                                     {2, "First Track", kMonth + std::chrono::hours(1)}};

  BookmarkManager::SortedBlocksCollection const expectedSortedByDistance = {
      {BookmarkManager::GetTracksSortedBlockName(), {}, {0, 1, 2}},
      {BookmarkManager::GetNearMeSortedBlockName(), {8, 6, 4, 2, 1, 0}, {}},
      {addrMoscow, {3, 5, 10, 12, 7, 9}, {}},
      {BookmarkManager::GetOthersSortedBlockName(), {11}, {}}};

  BookmarkManager::SortedBlocksCollection const expectedSortedByTime = {
      {BookmarkManager::GetTracksSortedBlockName(), {}, {0, 2, 1}},
      {BookmarkManager::GetSortedByTimeBlockName(BookmarkManager::SortedByTimeBlockType::WeekAgo), {8, 0, 12, 9}, {}},
      {BookmarkManager::GetSortedByTimeBlockName(BookmarkManager::SortedByTimeBlockType::MonthAgo), {11, 3, 4}, {}},
      {BookmarkManager::GetSortedByTimeBlockName(BookmarkManager::SortedByTimeBlockType::MoreThanMonthAgo), {5, 6}, {}},
      {BookmarkManager::GetSortedByTimeBlockName(BookmarkManager::SortedByTimeBlockType::MoreThanYearAgo), {10}, {}},
      {BookmarkManager::GetSortedByTimeBlockName(BookmarkManager::SortedByTimeBlockType::Others), {7, 2, 1}, {}}};

  BookmarkManager::SortedBlocksCollection const expectedSortedByType = {
      {BookmarkManager::GetTracksSortedBlockName(), {}, {0, 1, 2}},
      {GetLocalizedBookmarkBaseType(BookmarkBaseType::Sights), {0, 3, 5, 10}, {}},
      {GetLocalizedBookmarkBaseType(BookmarkBaseType::Food), {9, 4, 1}, {}},
      {GetLocalizedBookmarkBaseType(BookmarkBaseType::Shop), {12, 6, 2}, {}},
      {BookmarkManager::GetOthersSortedBlockName(), {8, 11, 7}, {}}};

  BookmarkManager::SortedBlocksCollection const expectedSortedByName = {
      {BookmarkManager::GetTracksSortedBlockName(), {}, {2, 1, 0}},
      {BookmarkManager::GetBookmarksSortedBlockName(), {11, 9, 7, 4, 1, 10, 3, 5, 0, 8, 12, 6, 2}, {}},
  };

  auto const kBerlin1 = mercator::FromLatLon(52.5038994, 13.3982282);
  auto const kBerlin2 = mercator::FromLatLon(52.5007139, 13.4005403);
  auto const kBerlin3 = mercator::FromLatLon(52.437256, 13.3026692);
  auto const kMinsk1 = mercator::FromLatLon(53.9040184, 27.5567595);
  auto const kMinsk2 = mercator::FromLatLon(53.9042397, 27.5593612);
  auto const kMinsk3 = mercator::FromLatLon(53.9005419, 27.5416291);
  auto const kMoscow1 = mercator::FromLatLon(55.7640256, 37.5922593);
  auto const kMoscow2 = mercator::FromLatLon(55.7496148, 37.6137586);
  auto const kGreenland = mercator::FromLatLon(62.730205, -46.939619);
  auto const kWashington = mercator::FromLatLon(38.9005971, -77.0385621);
  auto const kKathmandu = mercator::FromLatLon(27.6739262, 85.3255313);
  auto const kVladimir = mercator::FromLatLon(56.2102137, 40.5195297);
  auto const kBermuda = mercator::FromLatLon(32.2946391, -64.7820014);

  std::vector<TestMarkData> const testMarksData2 = {
      {100, kBerlin1, kUnknownTime, {"amenity", "building", "wheelchair-yes", "tourism-museum"}},
      {101, kGreenland, kUnknownTime, {}},
      {102, kVladimir, kUnknownTime, {"tourism-artwork"}},
      {103, kKathmandu, kUnknownTime, {"internet_access-wlan", "wheelchair-no", "amenity-cafe"}},
      {104, kMinsk1, kUnknownTime, {"amenity-place_of_worship"}},
      {105, kBerlin2, kUnknownTime, {"building", "amenity-place_of_worship-christian"}},
      {106, kMoscow2, kUnknownTime, {"tourism-museum"}},
      {107, kMinsk2, kUnknownTime, {"amenity-restaurant"}},
      {108, kMinsk3, kUnknownTime, {"amenity-place_of_worship-jewish"}},
      {109, kWashington, kUnknownTime, {"amenity-restaurant"}},
      {110, kBerlin3, kUnknownTime, {"tourism-museum"}},
      {111, kBermuda, kUnknownTime, {"amenity-cafe"}},
      {112, kMoscow1, kUnknownTime, {"leisure-park"}},
  };

  m2::PointD const myPos2 = mercator::GetSmPoint(kVladimir, 2.0 * kNearR, 2.0 * kNearR);

  auto const addrBerlin = fm.GetBookmarkManager().GetLocalizedRegionAddress(kBerlin1);
  auto const addrMinsk = fm.GetBookmarkManager().GetLocalizedRegionAddress(kMinsk1);
  auto const addrGreenland = fm.GetBookmarkManager().GetLocalizedRegionAddress(kGreenland);
  auto const addrWashington = fm.GetBookmarkManager().GetLocalizedRegionAddress(kWashington);
  auto const addrKathmandu = fm.GetBookmarkManager().GetLocalizedRegionAddress(kKathmandu);
  auto const addrVladimir = fm.GetBookmarkManager().GetLocalizedRegionAddress(kVladimir);
  auto const addrBermuda = fm.GetBookmarkManager().GetLocalizedRegionAddress(kBermuda);

  BookmarkManager::SortedBlocksCollection const expectedSortedByDistance2 = {
      {addrVladimir, {102}, {}},         {addrMoscow, {106, 112}, {}}, {addrMinsk, {107, 104, 108}, {}},
      {addrBerlin, {100, 105, 110}, {}}, {addrGreenland, {101}, {}},   {addrKathmandu, {103}, {}},
      {addrWashington, {109}, {}},       {addrBermuda, {111}, {}},
  };

  BookmarkManager::SortedBlocksCollection const expectedSortedByType2 = {
      {GetLocalizedBookmarkBaseType(BookmarkBaseType::Food), {111, 109, 107, 103}, {}},
      {GetLocalizedBookmarkBaseType(BookmarkBaseType::Museum), {110, 106, 100}, {}},
      {GetLocalizedBookmarkBaseType(BookmarkBaseType::ReligiousPlace), {108, 105, 104}, {}},
      {BookmarkManager::GetOthersSortedBlockName(), {112, 102, 101}, {}}};

  std::vector<TestMarkData> const testMarksData3 = {
      {200, {0.0, 0.0}, kUnknownTime, {"tourism-museum"}},
      {201, {0.0, 0.0}, kUnknownTime, {"leisure-park"}},
      {202, {0.0, 0.0}, kUnknownTime, {"tourism-artwork"}},
      {203, {0.0, 0.0}, kUnknownTime, {"amenity-cafe"}},
      {204, {0.0, 0.0}, kUnknownTime, {"amenity-place_of_worship"}},
      {205, {0.0, 0.0}, kUnknownTime, {"amenity-place_of_worship-christian"}},
  };

  std::vector<TestMarkData> const testMarksData4 = {
      {300, {0.0, 0.0}, kUnknownTime, {"tourism-museum"}},           {301, {0.0, 0.0}, kUnknownTime, {"leisure-park"}},
      {302, {0.0, 0.0}, kUnknownTime, {"tourism-artwork"}},          {303, {0.0, 0.0}, kUnknownTime, {"amenity-cafe"}},
      {304, {0.0, 0.0}, kUnknownTime, {"amenity-place_of_worship"}}, {305, {0.0, 0.0}, kUnknownTime, {"tourism-hotel"}},
  };

  BookmarkManager::SortedBlocksCollection expectedSortedByType4 = {
      {GetLocalizedBookmarkBaseType(BookmarkBaseType::Hotel), {305}, {}},
      {BookmarkManager::GetOthersSortedBlockName(), {304, 303, 302, 301, 300}, {}}};

  std::vector<TestTrackData> const testTracksData5 = {
      {40, "t", kUnknownTime}, {41, "a", kUnknownTime}, {42, "u", std::chrono::hours(1)}, {43, "a", kUnknownTime}};

  BookmarkManager::SortedBlocksCollection const expectedSortedByTime5 = {
      {BookmarkManager::GetTracksSortedBlockName(), {}, {42, 40, 41, 43}}};

  std::vector<TestTrackData> const testTracksData6 = {
      {52, "", kUnknownTime}, {50, "b", kUnknownTime}, {51, "a", kUnknownTime}};

  auto const fillCategory = [&](kml::MarkGroupId cat, std::vector<TestMarkData> const & marksData,
                                std::vector<TestTrackData> const & tracksData)
  {
    auto es = bmManager.GetEditSession();
    for (auto const & [id, position, hours, types] : marksData)
    {
      kml::BookmarkData bmData;
      bmData.m_id = id;
      bmData.m_name = kml::LocalizableString{
          {kml::kDefaultLangCode, std::reduce(types.begin(), types.end(), std::string{},
                                              [](auto const & sum, auto const & type) { return sum + type + " "; })}};
      bmData.m_point = position;
      if (hours != kUnknownTime)
        bmData.m_timestamp = currentTime - hours;
      setFeatureTypes(types, bmData);
      auto const * bm = es.CreateBookmark(std::move(bmData));
      es.AttachBookmark(bm->GetId(), cat);
    }
    for (auto const & [id, name, hours] : tracksData)
    {
      kml::TrackData trackData;
      trackData.m_id = id;
      trackData.m_name = kml::LocalizableString{{kml::kDefaultLangCode, name}};
      trackData.m_geometry.AddLine({{{0.0, 0.0}, 1}, {{1.0, 0.0}, 2}});
      trackData.m_geometry.AddTimestamps({});
      if (hours != kUnknownTime)
        trackData.m_timestamp = currentTime - hours;
      auto const * track = es.CreateTrack(std::move(trackData));
      es.AttachTrack(track->GetId(), cat);
    }
  };

  auto const getSortedBokmarks = [&bmManager](kml::MarkGroupId groupId, BookmarkManager::SortingType sortingType,
                                              bool hasMyPosition, m2::PointD const & myPosition)
  {
    BookmarkManager::SortedBlocksCollection sortedBlocks;
    BookmarkManager::SortParams params;
    params.m_groupId = groupId;
    params.m_sortingType = sortingType;
    params.m_hasMyPosition = hasMyPosition;
    params.m_myPosition = myPosition;
    params.m_onResults =
        [&sortedBlocks](BookmarkManager::SortedBlocksCollection && results, BookmarkManager::SortParams::Status status)
    { sortedBlocks = std::move(results); };
    bmManager.GetSortedCategory(params);
    return sortedBlocks;
  };

  {
    kml::MarkGroupId catId = bmManager.CreateBookmarkCategory("test", false);
    fillCategory(catId, testMarksData, testTracksData);

    std::vector<BookmarkManager::SortingType> const expectedSortingTypes = {
        BookmarkManager::SortingType::ByType, BookmarkManager::SortingType::ByDistance,
        BookmarkManager::SortingType::ByTime, BookmarkManager::SortingType::ByName};

    auto const sortingTypes = bmManager.GetAvailableSortingTypes(catId, true);
    TEST(sortingTypes == expectedSortingTypes, ());

    auto const sortedByTime = getSortedBokmarks(catId, BookmarkManager::SortingType::ByTime, true, myPos);
    TEST(sortedByTime == expectedSortedByTime, ());

    auto const sortedByType = getSortedBokmarks(catId, BookmarkManager::SortingType::ByType, true, myPos);
    TEST(sortedByType == expectedSortedByType, ());

    auto const sortedByDistance = getSortedBokmarks(catId, BookmarkManager::SortingType::ByDistance, true, myPos);
    TEST(sortedByDistance == expectedSortedByDistance, ());

    auto const sortedByName = getSortedBokmarks(catId, BookmarkManager::SortingType::ByName, false, myPos);
    TEST(sortedByName == expectedSortedByName, ());
  }

  {
    kml::MarkGroupId const catId2 = bmManager.CreateBookmarkCategory("test2", false);
    fillCategory(catId2, testMarksData2, {} /* tracksData */);

    std::vector<BookmarkManager::SortingType> const expectedSortingTypes2 = {
        BookmarkManager::SortingType::ByType,
        BookmarkManager::SortingType::ByDistance,
        BookmarkManager::SortingType::ByName,
    };

    auto const sortingTypes2 = bmManager.GetAvailableSortingTypes(catId2, true);
    TEST(sortingTypes2 == expectedSortingTypes2, ());

    std::vector<BookmarkManager::SortingType> expectedSortingTypes2_2 = {
        BookmarkManager::SortingType::ByType,
        BookmarkManager::SortingType::ByName,
    };

    auto const sortingTypes2_2 = bmManager.GetAvailableSortingTypes(catId2, false);
    TEST(sortingTypes2_2 == expectedSortingTypes2_2, ());

    auto const sortedByType2 = getSortedBokmarks(catId2, BookmarkManager::SortingType::ByType, false, {});
    TEST(sortedByType2 == expectedSortedByType2, ());

    auto const sortedByDistance2 = getSortedBokmarks(catId2, BookmarkManager::SortingType::ByDistance, true, myPos2);
    TEST(sortedByDistance2 == expectedSortedByDistance2, ());
  }

  {
    kml::MarkGroupId const catId3 = bmManager.CreateBookmarkCategory("test3", false);
    fillCategory(catId3, testMarksData3, {} /* tracksData */);

    std::vector<BookmarkManager::SortingType> const expectedSortingTypes3 = {BookmarkManager::SortingType::ByName};
    auto const sortingTypes3 = bmManager.GetAvailableSortingTypes(catId3, false);
    TEST(sortingTypes3 == expectedSortingTypes3, ());
  }

  {
    kml::MarkGroupId const catId4 = bmManager.CreateBookmarkCategory("test4", false);
    fillCategory(catId4, testMarksData4, {} /* tracksData */);

    std::vector<BookmarkManager::SortingType> const expectedSortingTypes4 = {BookmarkManager::SortingType::ByType,
                                                                             BookmarkManager::SortingType::ByName};
    auto const sortingTypes4 = bmManager.GetAvailableSortingTypes(catId4, false);
    TEST(sortingTypes4 == expectedSortingTypes4, ());

    auto const sortedByType4 = getSortedBokmarks(catId4, BookmarkManager::SortingType::ByType, false, {});
    TEST(sortedByType4 == expectedSortedByType4, ());
  }

  {
    kml::MarkGroupId const catId5 = bmManager.CreateBookmarkCategory("test5", false);
    fillCategory(catId5, {} /* marksData */, testTracksData5);
    std::vector<BookmarkManager::SortingType> const expectedSortingTypes5 = {BookmarkManager::SortingType::ByTime,
                                                                             BookmarkManager::SortingType::ByName};

    auto const sortingTypes5 = bmManager.GetAvailableSortingTypes(catId5, false);
    TEST(sortingTypes5 == expectedSortingTypes5, ());

    auto const sortedByTime5 = getSortedBokmarks(catId5, BookmarkManager::SortingType::ByTime, false, {});
    TEST(sortedByTime5 == expectedSortedByTime5, ());
  }

  {
    kml::MarkGroupId const catId6 = bmManager.CreateBookmarkCategory("test6", false);
    fillCategory(catId6, {} /* marksData */, testTracksData6);
    std::vector<BookmarkManager::SortingType> const expectedSortingTypes6 = {BookmarkManager::SortingType::ByName};

    auto const sortingTypes6 = bmManager.GetAvailableSortingTypes(catId6, false);
    TEST(sortingTypes6 == expectedSortingTypes6, ());

    BookmarkManager::SortedBlocksCollection const expectedSortedByName6 = {
        {BookmarkManager::GetTracksSortedBlockName(), {}, {51, 50, 52}}};
    TEST(getSortedBokmarks(catId6, BookmarkManager::SortingType::ByName, false, {}) == expectedSortedByName6, ());
  }
}

UNIT_TEST(Bookmarks_NameSortUsesPolishLocale)
{
  ScopedBookmarksDir scopedDir;
  Framework fm({} /* params */, false /* loadMaps */);
  fm.RegisterMap(platform::LocalCountryFile::MakeForTesting("World"));

  BookmarkManager & bmManager = fm.GetBookmarkManager();
  bmManager.EnableTestMode(true);
  auto const categoryId = bmManager.CreateBookmarkCategory("Polish sort", false /* autoSave */);

  std::array<kml::MarkId, 3> bookmarkIds;
  std::array<kml::TrackId, 3> trackIds;
  {
    auto session = bmManager.GetEditSession();
    std::array<std::string, 3> const names = {"Łódź", "Mazury", "Lublin"};
    for (size_t i = 0; i < names.size(); ++i)
    {
      kml::BookmarkData bookmark;
      bookmark.m_point = m2::PointD(0.0, 0.0);
      kml::SetDefaultStr(bookmark.m_name, names[i]);
      bookmarkIds[i] = session.CreateBookmark(std::move(bookmark))->GetId();
      session.AttachBookmark(bookmarkIds[i], categoryId);

      kml::TrackData track;
      kml::SetDefaultStr(track.m_name, names[i]);
      track.m_geometry.AddLine({{{0.0, 0.0}, 1}, {{1.0, 0.0}, 2}});
      track.m_geometry.AddTimestamps({});
      trackIds[i] = session.CreateTrack(std::move(track))->GetId();
      session.AttachTrack(trackIds[i], categoryId);
    }
  }

  BookmarkManager::SortedBlocksCollection sortedBlocks;
  BookmarkManager::SortParams params;
  params.m_groupId = categoryId;
  params.m_sortingType = BookmarkManager::SortingType::ByName;
  params.m_locale = "pl";
  params.m_onResults =
      [&sortedBlocks](BookmarkManager::SortedBlocksCollection && results, BookmarkManager::SortParams::Status status)
  {
    TEST(status == BookmarkManager::SortParams::Status::Completed, ());
    sortedBlocks = std::move(results);
  };
  bmManager.GetSortedCategory(params);

  BookmarkManager::SortedBlocksCollection const expected = {
      {BookmarkManager::GetTracksSortedBlockName(), {}, {trackIds[2], trackIds[0], trackIds[1]}},
      {BookmarkManager::GetBookmarksSortedBlockName(), {bookmarkIds[2], bookmarkIds[0], bookmarkIds[1]}, {}}};
  TEST(sortedBlocks == expected, ());
}

UNIT_CLASS_TEST(Runner, Bookmarks_LastSortingTypeIsSavedAfterFailedWrite)
{
  WritableDirChanger const writableDirChanger("bookmarks_last_sorting_type_test");

  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);
  auto const groupId = bmManager.CreateBookmarkCategory("Sorted", false /* autoSave */);
  bmManager.SaveBookmarks({groupId});
  TEST(!bmManager.GetCategoryFileName(groupId).empty(), ());

  auto const metadataPath = base::JoinPath(GetPlatform().WritableDir(), "bm.json");
  {
    // A directory in place of the metadata file makes the write fail.
    platform::tests_support::ScopedDir const blocker("bm.json");
    bmManager.SetLastSortingType(groupId, BookmarkManager::SortingType::ByName);
  }
  TEST(!Platform::IsFileExistsByFullPath(metadataPath), ());

  bmManager.SetLastSortingType(groupId, BookmarkManager::SortingType::ByName);
  std::string json;
  FileReader(metadataPath).ReadAsString(json);
  TEST(json.find("ByName") != std::string::npos, (json));
}

UNIT_TEST(Bookmarks_GetBookmarkMatchInfo)
{
  classificator::Load();
  auto const & cl = classif();

  uint32_t const type = cl.GetTypeByPath({"aeroway", "aerodrome", "international"});
  TEST(GetBookmarkMatchInfo(type) == BookmarkMatchInfo(kml::BookmarkIcon::Airport, BookmarkBaseType::None), ());
}

namespace
{
char const * kmlString2 =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
    "<kml xmlns=\"http://earth.google.com/kml/2.1\">"
    "<Document>"
    "<name>busparkplatz</name>"
    "<Folder>"
    "<name>Waypoint</name>"
    "<Style id=\"poiIcon37\">"
    "<IconStyle>"
    "<scale>1</scale>"
    "<Icon><href>http://maps.google.com/mapfiles/kml/shapes/placemark_circle.png</href></Icon>"
    "<hotSpot x=\"0.5\" y=\"0\" xunits=\"fraction\" yunits=\"fraction\"/>"
    "</IconStyle>"
    "</Style>"
    "<Placemark>"
    "<name>[P] Silvrettastrae[Bieler Hhe]</name>"
    "<description></description>"
    "<styleUrl>#poiIcon37</styleUrl>"
    "<Point>"
    "<coordinates>10.09237,46.91741,0</coordinates>"
    "</Point>"
    "</Placemark>"
    "</Folder>"
    "</Document>"
    "</kml>";
}

UNIT_CLASS_TEST(Runner, Bookmarks_InnerFolder)
{
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  BookmarkManager::KMLDataCollection kmlDataCollection;

  kmlDataCollection.emplace_back("" /* filePath */,
                                 LoadKmlData(MemReader(kmlString2, strlen(kmlString2)), FileType::Kml));
  bmManager.CreateCategories(std::move(kmlDataCollection));
  auto const & groupIds = bmManager.GetUnsortedBmGroupsIdList();
  TEST_EQUAL(groupIds.size(), 1, ());
  TEST_EQUAL(bmManager.GetUserMarkIds(groupIds.front()).size(), 1, ());
}

UNIT_CLASS_TEST(Runner, BookmarkCategory_EmptyName)
{
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  auto const catId = bmManager.CreateBookmarkCategory("", false /* autoSave */);
  kml::BookmarkData bm;
  bm.m_point = m2::PointD(0, 0);
  bmManager.GetEditSession().CreateBookmark(std::move(bm), catId);

  TEST(bmManager.SaveBookmarkCategory(catId), ());

  bmManager.GetEditSession().SetCategoryName(catId, "xxx");

  TEST(bmManager.SaveBookmarkCategory(catId), ());
}

namespace
{
// Do check for "bad" names without CDATA markers.
char const * kmlString3 =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
    "<kml xmlns=\"http://earth.google.com/kml/2.1\">"
    "<Document>"
    "<name>3663 and M <![CDATA[&]]> J Seafood Branches</name>"
    "<visibility>1</visibility>"
    "<Placemark>"
    "<name>![X1]{X2}(X3)</name>"
    "<Point>"
    "<coordinates>50, 50</coordinates>"
    "</Point>"
    "</Placemark>"
    "</Document>"
    "</kml>";

bool EqualBookmarks(Bookmark const & b1, Bookmark const & b2)
{
  if (b1.GetName() != b2.GetName())
    return false;
  if (b1.GetDescription() != b2.GetDescription())
    return false;
  if (b1.GetColor() != b2.GetColor())
    return false;
  if (b1.GetScale() != b2.GetScale())
    return false;
  if (!AlmostEqualAbs(b1.GetPivot(), b2.GetPivot(), 1e-6 /* eps*/))
    return false;

  // do not check timestamp
  return true;
}
}  // namespace

UNIT_CLASS_TEST(Runner, Bookmarks_SpecialXMLNames)
{
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  auto const fileNameFromMemory = "";
  BookmarkManager::KMLDataCollection kmlDataCollection1;
  kmlDataCollection1.emplace_back(fileNameFromMemory /* filePath */,
                                  LoadKmlData(MemReader(kmlString3, strlen(kmlString3)), FileType::Kml));
  bmManager.CreateCategories(std::move(kmlDataCollection1));

  auto const & groupIds = bmManager.GetSortedBmGroupIdList();
  TEST_EQUAL(groupIds.size(), 1, ());

  auto const catId = groupIds.front();
  TEST_EQUAL(bmManager.GetUserMarkIds(catId).size(), 1, ());

  string expectedName = "3663 and M & J Seafood Branches";
  TEST_EQUAL(bmManager.GetCategoryName(catId), expectedName, ());

  // change category name to avoid merging it with the second one
  expectedName = "test";
  bmManager.GetEditSession().SetCategoryName(catId, expectedName);

  TEST(bmManager.SaveBookmarkCategory(catId), ());

  auto const fileName = bmManager.GetCategoryFileName(catId);
  auto const fileNameTmp = fileName + ".backup";
  TEST(base::CopyFileX(fileName, fileNameTmp), ());

  bmManager.GetEditSession().DeleteBmCategory(catId, true);

  auto const fileNameOnDisk = "file1";
  BookmarkManager::KMLDataCollection kmlDataCollection2;
  kmlDataCollection2.emplace_back(fileNameOnDisk /* filePath */, LoadKmlFile(fileNameTmp, GetActiveFileType()));
  bmManager.CreateCategories(std::move(kmlDataCollection2));

  BookmarkManager::KMLDataCollection kmlDataCollection3;
  kmlDataCollection3.emplace_back(fileNameFromMemory /* filePath */,
                                  LoadKmlData(MemReader(kmlString3, strlen(kmlString3)), FileType::Kml));

  bmManager.CreateCategories(std::move(kmlDataCollection3));

  TEST_EQUAL(bmManager.GetBmGroupsCount(), 2, ());
  auto const lastModifiedCatId = bmManager.GetSortedBmGroupIdList().front();
  auto const olderCatId = bmManager.GetSortedBmGroupIdList().back();

  TEST_EQUAL(bmManager.GetUserMarkIds(lastModifiedCatId).size(), 1, ());
  TEST_EQUAL(bmManager.GetCategoryName(olderCatId), expectedName, ());
  TEST_EQUAL(bmManager.GetCategoryFileName(lastModifiedCatId), fileNameFromMemory, ());
  TEST_EQUAL(bmManager.GetCategoryFileName(olderCatId), fileNameOnDisk, ());

  auto const bmId1 = *bmManager.GetUserMarkIds(lastModifiedCatId).begin();
  auto const * bm1 = bmManager.GetBookmark(bmId1);
  auto const bmId2 = *bmManager.GetUserMarkIds(olderCatId).begin();
  auto const * bm2 = bmManager.GetBookmark(bmId2);
  TEST(EqualBookmarks(*bm1, *bm2), ());
  TEST_EQUAL(kml::GetDefaultStr(bm1->GetName()), "![X1]{X2}(X3)", ());

  TEST(base::DeleteFileX(fileNameTmp), ());
}

UNIT_CLASS_TEST(Runner, TrackParsingTest_1)
{
  string const kmlFile = GetPlatform().TestsDataPathForFile("test_data/kml/track.kml");
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  BookmarkManager::KMLDataCollection kmlDataCollection;
  kmlDataCollection.emplace_back(kmlFile, LoadKmlFile(kmlFile, FileType::Kml));
  TEST(kmlDataCollection.back().second, ("KML can't be loaded"));

  bmManager.CreateCategories(std::move(kmlDataCollection));
  TEST_EQUAL(bmManager.GetBmGroupsCount(), 1, ());

  auto catId = bmManager.GetUnsortedBmGroupsIdList().front();
  TEST_EQUAL(bmManager.GetTrackIds(catId).size(), 4, ());

  array<string, 4> const names = {{"Option1", "Pakkred1", "Pakkred2", "Pakkred3"}};
  array<dp::Color, 4> constexpr col = {{dp::Color(230, 0, 0, 255), dp::Color(171, 230, 0, 255),
                                        dp::Color(0, 230, 117, 255), dp::Color(0, 59, 230, 255)}};
  array<double, 4> constexpr length = {{3525.46839061, 27172.44338132, 27046.0456586, 23967.35765800}};
  array<geometry::Altitude, 4> constexpr altitudes = {{0, 27, -3, -2}};
  size_t i = 0;
  for (auto const trackId : bmManager.GetTrackIds(catId))
  {
    auto const * track = bmManager.GetTrack(trackId);
    auto const & geom = track->GetGeometry();

    TEST_EQUAL(geom[0].GetAltitude(), altitudes[i], ());
    TEST_EQUAL(names[i], track->GetName(), ());
    TEST_ALMOST_EQUAL_ABS(track->GetLengthMeters(), length[i], 1.0E-6, ());
    TEST_GREATER(track->GetLayerCount(), 0, ());
    TEST_EQUAL(col[i], track->GetColor(0), ());
    ++i;
  }
}

UNIT_CLASS_TEST(Runner, FillEmptyTrackNames)
{
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  // Copy fixtures to paths with native separators, including backslashes on Windows.
  string const kmlFile1 = base::JoinPath(GetPlatform().SettingsDir(), "empty_names1.gpx");
  TEST(base::CopyFileX(GetPlatform().TestsDataPathForFile("test_data/gpx/empty_names1.gpx"), kmlFile1), ());
  SCOPE_GUARD(deleteFile1, [&] { base::DeleteFileX(kmlFile1); });
  auto fileData1 = LoadKmlFile(kmlFile1, FileType::Gpx);
  TEST(fileData1 != nullptr, ());
  TEST_EQUAL(fileData1->m_categoryData.m_name[kml::kDefaultLangCode], "empty_names1", ());
  TEST_EQUAL(fileData1->m_tracksData[0].m_name[kml::kDefaultLangCode], "empty_names1 1", ());
  TEST_EQUAL(fileData1->m_tracksData[1].m_name[kml::kDefaultLangCode], "empty_names1 2", ());

  string const kmlFile2 = base::JoinPath(GetPlatform().SettingsDir(), "empty_names2.gpx");
  TEST(base::CopyFileX(GetPlatform().TestsDataPathForFile("test_data/gpx/empty_names2.gpx"), kmlFile2), ());
  SCOPE_GUARD(deleteFile2, [&] { base::DeleteFileX(kmlFile2); });
  auto fileData2 = LoadKmlFile(kmlFile2, FileType::Gpx);
  TEST(fileData2 != nullptr, ());
  TEST_EQUAL(fileData2->m_categoryData.m_name[kml::kDefaultLangCode], "empty_names2", ());
  TEST_EQUAL(fileData2->m_tracksData[0].m_name[kml::kDefaultLangCode], "empty_names2", ());
}

UNIT_CLASS_TEST(Runner, TrackParsingTest_2)
{
  string const kmlFile = GetPlatform().TestsDataPathForFile("test_data/kml/track-from-google-earth.kml");
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  BookmarkManager::KMLDataCollection kmlDataCollection;
  kmlDataCollection.emplace_back(kmlFile, LoadKmlFile(kmlFile, FileType::Kml));

  TEST(kmlDataCollection.back().second, ("KML can't be loaded"));
  bmManager.CreateCategories(std::move(kmlDataCollection));
  TEST_EQUAL(bmManager.GetBmGroupsCount(), 1, ());

  auto catId = bmManager.GetUnsortedBmGroupsIdList().front();
  TEST_EQUAL(bmManager.GetTrackIds(catId).size(), 1, ());
  auto const trackId = *bmManager.GetTrackIds(catId).begin();
  auto const * track = bmManager.GetTrack(trackId);
  TEST_EQUAL(track->GetName(), "XY", ());
  TEST_GREATER(track->GetLayerCount(), 0, ());
  TEST_EQUAL(track->GetColor(0), dp::Color(57, 255, 32, 255), ());
  // The width comes from the normal style of the StyleMap, like the color.
  TEST_EQUAL(track->GetWidth(0), 2, ());
}

UNIT_CLASS_TEST(Runner, Bookmarks_Listeners)
{
  struct Changes
  {
    set<kml::MarkId> m_createdMarks;
    set<kml::MarkId> m_updatedMarks;
    set<kml::MarkId> m_deletedMarks;
    map<kml::MarkGroupId, kml::MarkIdSet> m_attachedMarks;
    map<kml::MarkGroupId, kml::MarkIdSet> m_detachedMarks;
  };

  Changes resultChanges;
  auto const checkNotifications = [&resultChanges](Changes & changes)
  {
    TEST_EQUAL(changes.m_createdMarks, resultChanges.m_createdMarks, ());
    TEST_EQUAL(changes.m_updatedMarks, resultChanges.m_updatedMarks, ());
    TEST_EQUAL(changes.m_deletedMarks, resultChanges.m_deletedMarks, ());
    TEST_EQUAL(changes.m_attachedMarks, resultChanges.m_attachedMarks, ());
    TEST_EQUAL(changes.m_detachedMarks, resultChanges.m_detachedMarks, ());
    changes = Changes();
    resultChanges = Changes();
  };

  bool bookmarksChanged = false;
  auto const checkBookmarksChanges = [&bookmarksChanged](bool expected)
  {
    TEST_EQUAL(bookmarksChanged, expected, ());
    bookmarksChanged = false;
  };

  auto const onCreate = [&resultChanges](vector<BookmarkInfo> const & marks)
  {
    for (auto const & mark : marks)
      resultChanges.m_createdMarks.insert(mark.m_bookmarkId);
  };
  auto const onUpdate = [&resultChanges](vector<BookmarkInfo> const & marks)
  {
    for (auto const & mark : marks)
      resultChanges.m_updatedMarks.insert(mark.m_bookmarkId);
  };
  auto const onDelete = [&resultChanges](vector<kml::MarkId> const & marks)
  { resultChanges.m_deletedMarks.insert(marks.begin(), marks.end()); };
  auto const onAttach = [&resultChanges](vector<BookmarkGroupInfo> const & groupMarksCollection)
  {
    for (auto const & group : groupMarksCollection)
      resultChanges.m_attachedMarks[group.m_groupId].insert(group.m_bookmarkIds.begin(), group.m_bookmarkIds.end());
  };
  auto const onDetach = [&resultChanges](vector<BookmarkGroupInfo> const & groupMarksCollection)
  {
    for (auto const & group : groupMarksCollection)
      resultChanges.m_detachedMarks[group.m_groupId].insert(group.m_bookmarkIds.begin(), group.m_bookmarkIds.end());
  };

  BookmarkManager::Callbacks callbacks(
      []() -> StringsBundle const &
  {
    static StringsBundle const dummyBundle;
    return dummyBundle;
  }, static_cast<BookmarkManager::Callbacks::GetSeacrhAPIFn>(nullptr), onCreate, onUpdate, onDelete, onAttach,
      onDetach);

  BookmarkManager bmManager(std::move(callbacks));
  bmManager.SetBookmarksChangedCallback([&bookmarksChanged]() { bookmarksChanged = true; });
  bmManager.EnableTestMode(true);
  Changes expectedChanges;

  auto const catId = bmManager.CreateBookmarkCategory("Default", false /* autoSave */);

  {
    auto editSession = bmManager.GetEditSession();
    kml::BookmarkData data0;
    kml::SetDefaultStr(data0.m_name, "name 0");
    data0.m_point = m2::PointD(0.0, 0.0);
    auto * bookmark0 = editSession.CreateBookmark(std::move(data0));
    editSession.AttachBookmark(bookmark0->GetId(), catId);
    expectedChanges.m_createdMarks.insert(bookmark0->GetId());
    expectedChanges.m_attachedMarks[catId].insert(bookmark0->GetId());

    kml::BookmarkData data1;
    kml::SetDefaultStr(data1.m_name, "name 1");
    data1.m_point = m2::PointD(1.0, 1.0);
    auto * bookmark1 = editSession.CreateBookmark(std::move(data1));
    editSession.AttachBookmark(bookmark1->GetId(), catId);

    editSession.DeleteBookmark(bookmark1->GetId());
  }
  checkNotifications(expectedChanges);
  checkBookmarksChanges(true);

  auto const markId0 = *bmManager.GetUserMarkIds(catId).begin();
  bmManager.GetEditSession().GetBookmarkForEdit(markId0)->SetName("name 3", kml::kDefaultLangCode);
  expectedChanges.m_updatedMarks.insert(markId0);

  checkNotifications(expectedChanges);
  checkBookmarksChanges(true);

  {
    auto editSession = bmManager.GetEditSession();
    editSession.GetBookmarkForEdit(markId0)->SetName("name 4", kml::kDefaultLangCode);
    editSession.DeleteBookmark(markId0);
    expectedChanges.m_deletedMarks.insert(markId0);
    expectedChanges.m_detachedMarks[catId].insert(markId0);

    kml::BookmarkData data;
    kml::SetDefaultStr(data.m_name, "name 5");
    data.m_point = m2::PointD(0.0, 0.0);
    auto * bookmark1 = editSession.CreateBookmark(std::move(data));
    expectedChanges.m_createdMarks.insert(bookmark1->GetId());
  }
  checkNotifications(expectedChanges);
  checkBookmarksChanges(true);

  // Test postponed notifications.
  bmManager.SetNotificationsEnabled(false);

  Changes postponedChanges;
  {
    auto editSession = bmManager.GetEditSession();
    kml::BookmarkData data;
    kml::SetDefaultStr(data.m_name, "name 6");
    data.m_point = m2::PointD(0.0, 0.0);
    auto * bookmark = editSession.CreateBookmark(std::move(data));
    editSession.AttachBookmark(bookmark->GetId(), catId);
    postponedChanges.m_createdMarks.insert(bookmark->GetId());
    postponedChanges.m_attachedMarks[catId].insert(bookmark->GetId());
  }
  checkNotifications(expectedChanges);
  checkBookmarksChanges(true);

  {
    auto editSession = bmManager.GetEditSession();
    kml::BookmarkData data;
    kml::SetDefaultStr(data.m_name, "name 7");
    data.m_point = m2::PointD(0.0, 0.0);
    auto * bookmark = editSession.CreateBookmark(std::move(data));
    editSession.AttachBookmark(bookmark->GetId(), catId);
    postponedChanges.m_createdMarks.insert(bookmark->GetId());
    postponedChanges.m_attachedMarks[catId].insert(bookmark->GetId());
  }
  checkNotifications(expectedChanges);
  checkBookmarksChanges(true);

  bmManager.SetNotificationsEnabled(true);
  checkNotifications(postponedChanges);
  checkBookmarksChanges(false);
}

UNIT_CLASS_TEST(Runner, Bookmarks_AutoSave)
{
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  kml::MarkId bmId0;
  auto const catId = bmManager.CreateBookmarkCategory("test");
  {
    kml::BookmarkData data0;
    data0.m_point = m2::PointD(0.0, 0.0);
    kml::SetDefaultStr(data0.m_name, "name 0");
    auto editSession = bmManager.GetEditSession();
    bmId0 = editSession.CreateBookmark(std::move(data0))->GetId();
    editSession.AttachBookmark(bmId0, catId);
  }
  auto const fileName = bmManager.GetCategoryFileName(catId);

  auto kmlData = LoadKmlFile(fileName, GetActiveFileType());
  TEST(kmlData != nullptr, ());
  TEST_EQUAL(kmlData->m_bookmarksData.size(), 1, ());
  TEST_EQUAL(kml::GetDefaultStr(kmlData->m_bookmarksData.front().m_name), "name 0", ());

  {
    auto editSession = bmManager.GetEditSession();
    editSession.GetBookmarkForEdit(bmId0)->SetName("name 0 renamed", kml::kDefaultLangCode);

    kml::BookmarkData data1;
    data1.m_point = m2::PointD(1.0, 1.0);
    kml::SetDefaultStr(data1.m_name, "name 1");
    auto bmId = editSession.CreateBookmark(std::move(data1))->GetId();
    editSession.AttachBookmark(bmId, catId);

    kml::BookmarkData data2;
    data2.m_point = m2::PointD(2.0, 2.0);
    kml::SetDefaultStr(data2.m_name, "name 2");
    bmId = editSession.CreateBookmark(std::move(data2))->GetId();
    editSession.AttachBookmark(bmId, catId);

    kml::BookmarkData data3;
    data3.m_point = m2::PointD(3.0, 3.0);
    kml::SetDefaultStr(data3.m_name, "name 3");
    bmId = editSession.CreateBookmark(std::move(data3))->GetId();
    editSession.AttachBookmark(bmId, catId);

    kmlData = LoadKmlFile(fileName, GetActiveFileType());
    TEST(kmlData != nullptr, ());
    TEST_EQUAL(kmlData->m_bookmarksData.size(), 1, ());
    TEST_EQUAL(kml::GetDefaultStr(kmlData->m_bookmarksData.front().m_name), "name 0", ());
  }

  kmlData = LoadKmlFile(fileName, GetActiveFileType());
  TEST(kmlData != nullptr, ());
  TEST_EQUAL(kmlData->m_bookmarksData.size(), 4, ());
  TEST_EQUAL(kml::GetDefaultStr(kmlData->m_bookmarksData.front().m_name), "name 0 renamed", ());

  bmManager.GetEditSession().DeleteBookmark(bmId0);

  kmlData = LoadKmlFile(fileName, GetActiveFileType());
  TEST(kmlData != nullptr, ());
  TEST_EQUAL(kmlData->m_bookmarksData.size(), 3, ());
  TEST_EQUAL(kml::GetDefaultStr(kmlData->m_bookmarksData.front().m_name), "name 1", ());

  auto const catId2 = bmManager.CreateBookmarkCategory("test 2");
  auto const movedBmId = *bmManager.GetUserMarkIds(catId).begin();
  bmManager.GetEditSession().MoveBookmark(movedBmId, catId, catId2);

  kmlData = LoadKmlFile(fileName, GetActiveFileType());
  TEST(kmlData != nullptr, ());
  TEST_EQUAL(kmlData->m_bookmarksData.size(), 2, ());
  TEST_EQUAL(kml::GetDefaultStr(kmlData->m_bookmarksData.front().m_name), "name 1", ());

  auto const fileName2 = bmManager.GetCategoryFileName(catId2);
  auto kmlData2 = LoadKmlFile(fileName2, GetActiveFileType());
  TEST(kmlData2 != nullptr, ());
  TEST_EQUAL(kmlData2->m_bookmarksData.size(), 1, ());
  TEST_EQUAL(kml::GetDefaultStr(kmlData2->m_bookmarksData.front().m_name), "name 3", ());
}

UNIT_CLASS_TEST(Runner, ExportAll)
{
  std::string const gpxFiles[] = {GetPlatform().TestsDataPathForFile("test_data/gpx/route.gpx"),
                                  GetPlatform().TestsDataPathForFile("test_data/gpx/points.gpx"),
                                  GetPlatform().TestsDataPathForFile("test_data/gpx/Üφήが1.gpx"),
                                  GetPlatform().TestsDataPathForFile("test_data/gpx/Üφήが2.gpx")};
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  BookmarkManager::KMLDataCollection kmlDataCollection;
  for (auto const & file : gpxFiles)
    kmlDataCollection.emplace_back(file, LoadKmlFile(file, FileType::Gpx));

  bmManager.CreateCategories(std::move(kmlDataCollection));
  TEST_EQUAL(bmManager.GetBmGroupsCount(), 4, ());

  auto categories = bmManager.GetUnsortedBmGroupsIdList();
  auto const checker = [](BookmarkManager::SharingResult const & result)
  {
    auto kmz = result.m_sharingPath;
    ZipFileReader::FileList files;
    ZipFileReader::FilesList(kmz, files);
    TEST_EQUAL(files.size(), 5, ("5 files are expected in kmz"));
    auto index = "doc.kml";
    std::vector<std::string> expectedFiles = {"doc.kml", "files/new.kml", "files/Some random route.kml",
                                              "files/OrganicMaps_1.kml", "files/OrganicMaps_2.kml"};
    for (auto const & file : files)
      TEST(std::find(expectedFiles.begin(), expectedFiles.end(), file.first) != expectedFiles.end(), ());
    auto indexPath = base::JoinPath(GetPlatform().TmpDir(), index);
    ZipFileReader::UnzipFile(kmz, index, indexPath);
    std::string indexContent;
    FileReader(indexPath).ReadAsString(indexContent);
    std::string expectedIndexContent;
    FileReader(GetPlatform().TestsDataPathForFile("test_data/kml/kmz_index.kml")).ReadAsString(expectedIndexContent);
    TEST_EQUAL(expectedIndexContent, indexContent, ("Index content doesnt match expected value"));
    auto tmpPath = base::JoinPath(GetPlatform().TmpDir(), "tmp.xml");
    for (auto const & file : files)
    {
      base::DeleteFileX(tmpPath);
      ZipFileReader::UnzipFile(kmz, file.first, tmpPath);
    }
    TEST(base::DeleteFileX(kmz), ());
    TEST(base::DeleteFileX(indexPath), ());
    TEST(base::DeleteFileX(tmpPath), ());
  };
  // We use FileType::Kml for both single and all tracks export. File structure is determined based on categories
  // size
  bmManager.PrepareFileForSharing(std::move(categories), checker, FileType::Kml);
}

UNIT_CLASS_TEST(Runner, ExportSingleUnicode)
{
  string file = GetPlatform().TestsDataPathForFile("test_data/gpx/Üφήが1.gpx");
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);
  BookmarkManager::KMLDataCollection kmlDataCollection;
  kmlDataCollection.emplace_back(file, LoadKmlFile(file, FileType::Gpx));
  bmManager.CreateCategories(std::move(kmlDataCollection));
  auto categories = bmManager.GetUnsortedBmGroupsIdList();
  auto const checker = [](BookmarkManager::SharingResult const & result)
  {
    auto kmz = result.m_sharingPath;
    ZipFileReader::FileList files;
    ZipFileReader::FilesList(kmz, files);
    TEST_EQUAL(1, files.size(), ());
    TEST_EQUAL("OrganicMaps.kml", files.at(0).first, ());
    auto tmpPath = base::JoinPath(GetPlatform().TmpDir(), "tmp.xml");
    ZipFileReader::UnzipFile(kmz, files.at(0).first, tmpPath);
    TEST(base::DeleteFileX(kmz), ());
    TEST(base::DeleteFileX(tmpPath), ());
  };
  bmManager.PrepareFileForSharing(std::move(categories), checker, FileType::Kml);
}

UNIT_CLASS_TEST(Runner, ExportSingleMultilingualCategoryName)
{
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  kml::CategoryData category;
  category.m_name[StringUtf8Multilang::GetLangIndex("ru")] = "Категория";
  category.m_name[StringUtf8Multilang::GetLangIndex("de")] = "Kategorie";
  auto const categoryId = bmManager.CreateBookmarkCategory(std::move(category), false /* autoSave */);

  kml::BookmarkData bookmark;
  bookmark.m_point = m2::PointD(0.0, 0.0);
  kml::SetDefaultStr(bookmark.m_name, "Bookmark");
  bmManager.GetEditSession().CreateBookmark(std::move(bookmark), categoryId);

  auto const checker = [](BookmarkManager::SharingResult const & result)
  {
    TEST(result.m_code == BookmarkManager::SharingResult::Code::Success, (result.m_errorString));
    TEST_EQUAL(base::FileNameFromFullPath(result.m_sharingPath), "Kategorie.geojson", ());
    TEST(base::DeleteFileX(result.m_sharingPath), ());
  };
  bmManager.PrepareFileForSharing(kml::GroupIdCollection{categoryId}, checker, FileType::GeoJson);
}

UNIT_CLASS_TEST(Runner, ExportSingleTrackKmz)
{
  std::string const file = GetPlatform().TestsDataPathForFile("test_data/gpx/export_test.gpx");
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);
  BookmarkManager::KMLDataCollection kmlDataCollection;
  kmlDataCollection.emplace_back(file, LoadKmlFile(file, FileType::Gpx));
  bmManager.CreateCategories(std::move(kmlDataCollection));

  auto const kmzChecker = [](BookmarkManager::SharingResult const & result)
  {
    auto filePath = result.m_sharingPath;
    TEST(filePath.find("Some random route.kmz") != std::string::npos, ());
    ZipFileReader::FileList files;
    ZipFileReader::FilesList(filePath, files);
    std::string kmlFileName = "Some random route.kml";
    auto kmlFilePath = base::JoinPath(GetPlatform().TmpDir(), kmlFileName);
    ZipFileReader::UnzipFile(filePath, kmlFileName, kmlFilePath);
    auto fileData = LoadKmlFile(kmlFilePath, FileType::Kml);
    TEST_EQUAL(1, fileData->m_tracksData.size(), ());
    TEST(base::DeleteFileX(filePath), ());
    TEST(base::DeleteFileX(kmlFilePath), ());
  };

  auto category = bmManager.GetUnsortedBmGroupsIdList()[0];
  auto tracks = bmManager.GetTrackIds(category);
  for (auto const & trackId : tracks)
  {
    auto track = bmManager.GetTrack(trackId);
    if (track->GetName().find("Some random route") != std::string::npos)
      bmManager.PrepareTrackFileForSharing(track->GetId(), kmzChecker, FileType::Kml);
  }
}

UNIT_CLASS_TEST(Runner, ExportSingleTrackGpx)
{
  std::string const file = GetPlatform().TestsDataPathForFile("test_data/gpx/export_test.gpx");
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);
  BookmarkManager::KMLDataCollection kmlDataCollection;
  kmlDataCollection.emplace_back(file, LoadKmlFile(file, FileType::Gpx));
  bmManager.CreateCategories(std::move(kmlDataCollection));

  auto const gpxChecker = [](BookmarkManager::SharingResult const & result)
  {
    auto filePath = result.m_sharingPath;
    TEST(filePath.find("Some random route.gpx") != std::string::npos, ());
    auto fileData = LoadKmlFile(filePath, FileType::Gpx);
    TEST_EQUAL(1, fileData->m_tracksData.size(), ());
    TEST(base::DeleteFileX(filePath), ());
  };

  auto category = bmManager.GetUnsortedBmGroupsIdList()[0];
  auto tracks = bmManager.GetTrackIds(category);
  for (auto const & trackId : tracks)
  {
    auto track = bmManager.GetTrack(trackId);
    if (track->GetName().find("Some random route") != std::string::npos)
      bmManager.PrepareTrackFileForSharing(track->GetId(), gpxChecker, FileType::Gpx);
  }
}

UNIT_CLASS_TEST(Runner, ExportSingleGpx)
{
  std::string const file = GetPlatform().TestsDataPathForFile("test_data/gpx/route.gpx");
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);
  BookmarkManager::KMLDataCollection kmlDataCollection;
  kmlDataCollection.emplace_back(file, LoadKmlFile(file, FileType::Gpx));
  bmManager.CreateCategories(std::move(kmlDataCollection));
  auto categories = bmManager.GetUnsortedBmGroupsIdList();
  auto const checker = [](BookmarkManager::SharingResult const & result)
  {
    auto const filePath = result.m_sharingPath;
    TEST(filePath.find("Some random route.gpx") != std::string::npos, ());
    TEST(base::DeleteFileX(filePath), ());
  };
  bmManager.PrepareFileForSharing(std::move(categories), checker, FileType::Gpx);
}

UNIT_CLASS_TEST(Runner, Bookmarks_MM_BrokenFile)
{
  string const fileName = GetPlatform().TestsDataPathForFile("test_data/broken_bookmarks.kmb.test");
  auto kmlData = LoadKmlFile(fileName, FileType::Kmb);
  TEST(kmlData == nullptr, ());
}

UNIT_CLASS_TEST(Runner, Tracks_MM)
{
  // Both fixtures are gx:MultiTrack exports captured inside MapsMe with three segments of
  // 5 / 4 / 4 points. The "withts" variant carries per-point capture times; the "nots" variant
  // omits them. The per-segment size assertions below guard the V11 timestamp-distribution path
  // in TrackDataV9MM::ConvertToLatestVersion against regressions.
  std::vector<size_t> const kExpectedLineSizes = {5, 4, 4};

  {
    string const fileName = GetPlatform().TestsDataPathForFile("test_data/track_MM_nots.kmb.test");
    auto kmlData = LoadKmlFile(fileName, FileType::Kmb);
    TEST(kmlData && kmlData->m_tracksData.size() == 1, ());

    auto const & geometry = kmlData->m_tracksData.front().m_geometry;
    TEST_EQUAL(geometry.m_lines.size(), kExpectedLineSizes.size(), ());
    TEST_EQUAL(geometry.m_timestamps.size(), kExpectedLineSizes.size(), ());
    for (size_t i = 0; i < kExpectedLineSizes.size(); ++i)
    {
      TEST_EQUAL(geometry.m_lines[i].size(), kExpectedLineSizes[i], ("line", i));
      TEST(geometry.m_timestamps[i].empty(), ("line", i, "should have no per-point times"));
    }
    TEST(!geometry.HasTimestamps(), ());
  }
  {
    string const fileName = GetPlatform().TestsDataPathForFile("test_data/track_MM_withts.kmb.test");
    auto kmlData = LoadKmlFile(fileName, FileType::Kmb);
    TEST(kmlData && kmlData->m_tracksData.size() == 1, ());

    auto const & geometry = kmlData->m_tracksData.front().m_geometry;
    TEST_EQUAL(geometry.m_lines.size(), kExpectedLineSizes.size(), ());
    TEST_EQUAL(geometry.m_timestamps.size(), kExpectedLineSizes.size(), ());

    // Each segment carries exactly one timestamp per point, and timestamps increase
    // monotonically by a second both within a segment and across the flattened sequence — confirming that
    // the deserializer split the flat V11 timestamps vector across lines in the right order.
    time_t timestamp = base::StringToTimestamp("2026-04-20T00:00:00Z");
    for (size_t i = 0; i < kExpectedLineSizes.size(); ++i)
    {
      TEST_EQUAL(geometry.m_lines[i].size(), kExpectedLineSizes[i], ("line", i));
      TEST_EQUAL(geometry.m_timestamps[i].size(), kExpectedLineSizes[i], ("timestamps", i));
      for (size_t j = 0; j < geometry.m_timestamps[i].size(); ++j)
      {
        TEST_EQUAL(geometry.m_timestamps[i][j], timestamp, ("line", i, "point", j));
        timestamp += 1;
      }
    }
  }
}

UNIT_CLASS_TEST(Runner, Bookmarks_RecentlyDeleted)
{
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  std::string const filePath = base::JoinPath(GetBookmarksDirectory(), "file" + std::string{kKmlExtension});
  BookmarkManager::KMLDataCollection kmlDataCollection;
  kmlDataCollection.emplace_back(filePath, LoadKmlData(MemReader(kmlString, std::strlen(kmlString)), FileType::Kml));

  // Closed before the manager moves the file, Windows refuses to move open files.
  FileWriter(filePath).Write(kmlString, std::strlen(kmlString));

  TEST(kmlDataCollection.back().second, ());
  bmManager.CreateCategories(std::move(kmlDataCollection));
  TEST_EQUAL(bmManager.GetBmGroupsCount(), 1, ());
  TEST_EQUAL(bmManager.GetRecentlyDeletedCategoriesCount(), 0, ());

  auto const groupId = bmManager.GetUnsortedBmGroupsIdList().front();

  bmManager.GetEditSession().DeleteBmCategory(groupId, false /* permanently */);
  TEST_EQUAL(bmManager.GetBmGroupsCount(), 0, ());

  auto const deletedCategories = bmManager.GetRecentlyDeletedCategories();
  TEST_EQUAL(deletedCategories->size(), 1, ());
  TEST_EQUAL(bmManager.GetRecentlyDeletedCategoriesCount(), 1, ());

  auto const & deletedCategory = deletedCategories->front();
  auto const deletedFilePath = deletedCategory.first;
  TEST_EQUAL(base::FileNameFromFullPath(deletedCategory.first), base::FileNameFromFullPath(filePath), ());

  bmManager.DeleteRecentlyDeletedCategoriesAtPaths({deletedFilePath});
  TEST_EQUAL(bmManager.GetBmGroupsCount(), 0, ());
  TEST_EQUAL(bmManager.GetRecentlyDeletedCategoriesCount(), 0, ());
  TEST_EQUAL(bmManager.GetRecentlyDeletedCategories()->size(), 0, ());

  TEST(!Platform::IsFileExistsByFullPath(filePath), ());
  TEST(!Platform::IsFileExistsByFullPath(deletedFilePath), ());
}

UNIT_CLASS_TEST(Runner, Bookmarks_EditReloadedTrackWithMissingAltitude)
{
  kml::FileData source;
  auto & data = source.m_tracksData.emplace_back();
  kml::SetDefaultStr(data.m_name, "Recording");
  data.m_layers.emplace_back().m_color.m_rgba = kml::kDefaultTrackColor;
  data.m_geometry.AddLine({{{19, 0}, 100}, {{19.001, 0}, geometry::kInvalidAltitude}, {{19.002, 0}, 110}});
  data.m_geometry.AddTimestamps({100, 160, 220});

  auto const path = base::JoinPath(GetBookmarksDirectory(), "Recording.kml");
  TEST(SaveKmlFileSafe(source, path, FileType::Kml), ());
  auto checkFile = [&](std::string const & file)
  {
    std::string text;
    FileReader(file).ReadAsString(text);
    TEST(text.contains("<gx:coord>19.001 0</gx:coord>"), (text));
    auto reloaded = LoadKmlData(MemReader(text), FileType::Kml);
    TEST(reloaded, (file));
    TEST_EQUAL(reloaded->m_tracksData.size(), 1, (file));
    TEST_EQUAL(reloaded->m_tracksData.front().m_geometry, data.m_geometry, (file));
    return reloaded;
  };

  BookmarkManager manager(BM_CALLBACKS);
  manager.EnableTestMode(true);
  BookmarkManager::KMLDataCollection collection;
  collection.emplace_back(path, checkFile(path));
  manager.CreateCategories(std::move(collection), true /* autoSave */);
  auto const group = manager.GetUnsortedBmGroupsIdList().front();
  auto const trackId = *manager.GetTrackIds(group).begin();
  dp::Color const color(10, 20, 30, 255);
  {
    auto edit = manager.GetEditSession();
    auto * track = edit.GetTrackForEdit(trackId);
    track->SetName("Edited recording");
    track->SetDescription("With a gap in altitude");
    edit.ChangeTrackColor(trackId, color);
  }
  auto const checkMetadata = [&](kml::FileData const & file)
  {
    Track const track(kml::TrackData{file.m_tracksData.front()});
    TEST_EQUAL(track.GetName(), "Edited recording", ());
    TEST_EQUAL(track.GetDescription(), "With a gap in altitude", ());
    TEST_EQUAL(track.GetColor(0), color, ());
    TEST(!track.GetElevationInfo(), ());
  };
  checkMetadata(*checkFile(path));

  manager.PrepareTrackFileForSharing(trackId, [&](BookmarkManager::SharingResult const & result)
  {
    TEST(result.m_code == BookmarkManager::SharingResult::Code::Success, (result.m_errorString));
    SCOPE_GUARD(deleteArchive, [&] { base::DeleteFileX(result.m_sharingPath); });
    auto const files = GetKMLOrGPXFilesPathsToLoad(result.m_sharingPath);
    TEST_EQUAL(files.size(), 1, ());
    checkMetadata(*checkFile(files.front()));
  }, FileType::Kml);
}

void WaitForFileTasks()
{
  std::promise<void> finished;
  GetPlatform().RunTask(Platform::Thread::File, [&]() { finished.set_value(); });
  finished.get_future().wait();
}

// Pump only this fixture's callbacks, not GUI work left by other Framework instances.
class BookmarkTestGuiThread final : public base::TaskLoop
{
public:
  PushResult Push(Task && task) override
  {
    m_tasks.Push(std::move(task));
    return {true, kNoId};
  }
  PushResult Push(Task const & task) override { return Push(Task(task)); }

  void RunNext()
  {
    Task task;
    m_tasks.WaitAndPop(task);
    task();
  }

private:
  threads::ThreadSafeQueue<Task> m_tasks;
};

class ScopedFileThreadBlocker
{
public:
  ScopedFileThreadBlocker()
  {
    GetPlatform().RunTask(Platform::Thread::File, [this]()
    {
      m_started.set_value();
      m_release.get_future().wait();
    });
    m_started.get_future().wait();
  }

  ~ScopedFileThreadBlocker()
  {
    m_release.set_value();
    WaitForFileTasks();
  }

private:
  std::promise<void> m_started;
  std::promise<void> m_release;
};

class ScopedBookmarkFileObstruction
{
public:
  explicit ScopedBookmarkFileObstruction(std::string const & path)
    : m_path(path)
    , m_backup(path + ".backup")
    , m_marker(base::JoinPath(path, "keep"))
  {
    TEST(base::RenameFileX(m_path, m_backup), ());
    SCOPE_GUARD(undo, [&]() { (void)Restore(); });
    TEST(Platform::MkDirChecked(m_path), ());
    FileWriter(m_marker).Write("x", 1);
    undo.release();
  }

  ~ScopedBookmarkFileObstruction() { (void)Restore(); }

  bool Restore()
  {
    if (m_backup.empty())
      return true;
    Platform::RemoveFileIfExists(m_marker);
    (void)Platform::RmDir(m_path);
    if (!base::RenameFileX(m_backup, m_path))
      return false;
    m_backup.clear();
    return true;
  }

private:
  std::string const m_path;
  std::string m_backup;
  std::string const m_marker;
};

void DeleteCategoryWithPendingSave(bool permanently)
{
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);
  auto const groupId = bmManager.CreateBookmarkCategory("PendingSave");
  AddBookmark(bmManager, groupId, 10);
  auto const filePath = bmManager.GetCategoryFileName(groupId);
  TEST(Platform::IsFileExistsByFullPath(filePath), ());

  {
    ScopedFileThreadBlocker blocker;
    bmManager.EnableTestMode(false);
    bmManager.GetEditSession().SetCategoryName(groupId, "Edited before deletion");
    TEST(bmManager.IsCategorySaving(groupId), ());
    TEST(bmManager.GetEditSession().DeleteBmCategory(groupId, permanently), ());
  }
  bmManager.EnableTestMode(true);
  TEST(!bmManager.HasBmCategory(groupId), ());
  TEST(!Platform::IsFileExistsByFullPath(filePath), ("An earlier autosave must not recreate a deleted file"));
  if (!permanently)
  {
    auto const trashedFile = base::JoinPath(GetTrashDirectory(), base::FileNameFromFullPath(filePath));
    SCOPE_GUARD(trashFileGuard, [&]() { (void)base::DeleteFileX(trashedFile); });
    auto const data = LoadKmlFile(trashedFile, FileType::Kml);
    TEST(data, ());
    TEST_EQUAL(kml::GetDefaultStr(data->m_categoryData.m_name), "Edited before deletion",
               ("The trash must preserve the edit that had not reached disk"));
  }
}

UNIT_CLASS_TEST(Runner, Bookmarks_DeletedCategoryIsNotRecreatedByPendingSave)
{
  DeleteCategoryWithPendingSave(true /* permanently */);
}

UNIT_CLASS_TEST(Runner, Bookmarks_TrashedCategoryPreservesPendingChanges)
{
  DeleteCategoryWithPendingSave(false /* permanently */);
}

UNIT_CLASS_TEST(Runner, Bookmarks_TrashPreservesEditsAfterFailedAutosave)
{
  base::ScopedLogAbortLevelChanger const expectedError;
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);
  auto const groupId = bmManager.CreateBookmarkCategory("Original");
  AddBookmark(bmManager, groupId, 10);
  auto const filePath = bmManager.GetCategoryFileName(groupId);
  ScopedBookmarkFileObstruction obstruction(filePath);

  bmManager.EnableTestMode(false);
  bmManager.GetEditSession().SetCategoryName(groupId, "Edited after saving");
  WaitForFileTasks();
  bmManager.EnableTestMode(true);

  TEST(!bmManager.GetEditSession().DeleteBmCategory(groupId, false /* permanently */), ());
  TEST(bmManager.HasBmCategory(groupId), ());
  TEST_EQUAL(bmManager.GetCategoryName(groupId), "Edited after saving", ());
  TEST_EQUAL(bmManager.GetRecentlyDeletedCategoriesCount(), 0, ());

  TEST(obstruction.Restore(), ());
  TEST(bmManager.GetEditSession().DeleteBmCategory(groupId, false /* permanently */), ());
  TEST(!bmManager.HasBmCategory(groupId), ());

  auto const deleted = bmManager.GetRecentlyDeletedCategories();
  TEST_EQUAL(deleted->size(), 1, ());
  TEST_EQUAL(kml::GetDefaultStr(deleted->front().second->m_categoryData.m_name), "Edited after saving", ());
}

UNIT_CLASS_TEST(Runner, Bookmarks_TrashPreservesEditsAfterSavePreparationFails)
{
  base::ScopedLogAbortLevelChanger const expectedError;
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);
  auto const groupId = bmManager.CreateBookmarkCategory("Original");
  AddBookmark(bmManager, groupId, 10);
  auto const filePath = bmManager.GetCategoryFileName(groupId);

  bmManager.EnableTestMode(false);
  {
    ScopedFileThreadBlocker blocker;
    bmManager.GetEditSession().SetCategoryName(groupId, "First edit");
    auto const settingsDir = base::GetDirectory(GetBookmarksDirectory());
    auto const backupDir = settingsDir + ".backup";
    TEST(base::RenameFileX(settingsDir, backupDir), ());
    SCOPE_GUARD(restoreSettingsDir, [&]()
    {
      (void)Platform::RemoveFileIfExists(settingsDir);
      (void)base::RenameFileX(backupDir, settingsDir);
    });
    FileWriter(settingsDir).Write("x", 1);
    bmManager.GetEditSession().SetCategoryName(groupId, "Latest edit");
    TEST(Platform::RemoveFileIfExists(settingsDir), ());
    TEST(base::RenameFileX(backupDir, settingsDir), ());
    restoreSettingsDir.release();
  }
  bmManager.EnableTestMode(true);

  auto const previous = LoadKmlFile(filePath, FileType::Kml);
  TEST(previous, ());
  TEST_EQUAL(kml::GetDefaultStr(previous->m_categoryData.m_name), "First edit", ());
  TEST(bmManager.GetEditSession().DeleteBmCategory(groupId, false /* permanently */), ());

  auto const deleted = bmManager.GetRecentlyDeletedCategories();
  TEST_EQUAL(deleted->size(), 1, ());
  TEST_EQUAL(kml::GetDefaultStr(deleted->front().second->m_categoryData.m_name), "Latest edit", ());
}

UNIT_CLASS_TEST(Runner, Bookmarks_TrashPreservesFileAfterReloadFollowingFailedAutosave)
{
  base::ScopedLogAbortLevelChanger const expectedError;
  auto guiThread = std::make_unique<BookmarkTestGuiThread>();
  auto * gui = guiThread.get();
  GetPlatform().SetGuiThread(std::move(guiThread));
  SCOPE_GUARD(restoreGui, [] { GetPlatform().SetGuiThread(std::make_unique<platform::GuiThread>()); });

  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);
  bmManager.LoadBookmarks();
  WaitForFileTasks();
  gui->RunNext();

  auto const groupId = bmManager.GetUnsortedBmGroupsIdList().front();
  AddBookmark(bmManager, groupId, 10);
  auto const filePath = bmManager.GetCategoryFileName(groupId);
  {
    ScopedBookmarkFileObstruction obstruction(filePath);
    bmManager.EnableTestMode(false);
    bmManager.GetEditSession().SetCategoryName(groupId, "Unsaved edit");
    WaitForFileTasks();
    TEST(obstruction.Restore(), ());
  }
  bmManager.EnableTestMode(true);

  std::string const contents = R"(<kml xmlns="http://www.opengis.net/kml/2.2"><Document><name>Synced list</name>)"
                               R"(<!-- Content from an external KML writer --></Document></kml>)";
  FileWriter(filePath).Write(contents.data(), contents.size());
  bmManager.ReloadBookmark(filePath);
  WaitForFileTasks();
  gui->RunNext();
  TEST_EQUAL(bmManager.GetCategoryName(groupId), "Synced list", ());

  TEST(bmManager.GetEditSession().DeleteBmCategory(groupId, false /* permanently */), ());
  auto const deleted = bmManager.GetRecentlyDeletedCategories();
  TEST_EQUAL(deleted->size(), 1, ());
  std::string trashed;
  FileReader(deleted->front().first).ReadAsString(trashed);
  TEST_EQUAL(trashed, contents, ());
}

UNIT_CLASS_TEST(Runner, Bookmarks_FailedDeletionRetainsCategoryAndAutosaves)
{
  base::ScopedLogAbortLevelChanger const expectedError;
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);
  auto const groupId = bmManager.CreateBookmarkCategory("DeleteFailure");
  auto const bookmarkId = AddBookmark(bmManager, groupId, 10);
  auto const filePath = bmManager.GetCategoryFileName(groupId);
  ScopedBookmarkFileObstruction obstruction(filePath);

  TEST(!bmManager.GetEditSession().DeleteBmCategory(groupId, true /* permanently */), ());
  TEST(bmManager.HasBmCategory(groupId), ());
  TEST(bmManager.HasBookmark(bookmarkId), ());
  TEST_EQUAL(bmManager.GetUserMarkIds(groupId).size(), 1, ());

  TEST(obstruction.Restore(), ());
  bmManager.EnableTestMode(false);
  bmManager.GetEditSession().SetCategoryName(groupId, "Edited after failure");
  WaitForFileTasks();
  bmManager.EnableTestMode(true);
  auto const saved = LoadKmlFile(filePath, FileType::Kml);
  TEST(saved, ());
  TEST_EQUAL(kml::GetDefaultStr(saved->m_categoryData.m_name), "Edited after failure", ());
  TEST(bmManager.GetEditSession().DeleteBmCategory(groupId, true /* permanently */), ());
  TEST(!bmManager.HasBmCategory(groupId), ());
  TEST(!Platform::IsFileExistsByFullPath(filePath), ());
}

UNIT_CLASS_TEST(Runner, Bookmarks_FailedTrashCreationRetainsCategory)
{
  base::ScopedLogAbortLevelChanger const expectedError;
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);
  auto const groupId = bmManager.CreateBookmarkCategory("TrashFailure");
  auto const bookmarkId = AddBookmark(bmManager, groupId, 10);
  auto const filePath = bmManager.GetCategoryFileName(groupId);
  auto const trashDir = GetTrashDirectory();
  if (Platform::IsFileExistsByFullPath(trashDir))
    TEST_EQUAL(Platform::RmDir(trashDir), Platform::ERR_OK, ());
  FileWriter(trashDir).Write("x", 1);
  SCOPE_GUARD(trashGuard, [&]() { (void)base::DeleteFileX(trashDir); });

  TEST(!bmManager.GetEditSession().DeleteBmCategory(groupId, false /* permanently */), ());
  TEST(bmManager.HasBmCategory(groupId), ());
  TEST(bmManager.HasBookmark(bookmarkId), ());
  TEST(Platform::IsFileExistsByFullPath(filePath), ());
  TEST(base::DeleteFileX(trashDir), ());
  trashGuard.release();
  TEST(bmManager.GetEditSession().DeleteBmCategory(groupId, false /* permanently */), ());
  TEST(!bmManager.HasBmCategory(groupId), ());
  TEST(!Platform::IsFileExistsByFullPath(filePath), ());
  auto const trashed = base::JoinPath(trashDir, base::FileNameFromFullPath(filePath));
  TEST(base::DeleteFileX(trashed), ());
}

UNIT_CLASS_TEST(Runner, Bookmarks_FailedPendingSaveRetainsCategory)
{
  base::ScopedLogAbortLevelChanger const expectedError;
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);
  auto const groupId = bmManager.CreateBookmarkCategory("PendingFailure");
  AddBookmark(bmManager, groupId, 10);
  auto const filePath = bmManager.GetCategoryFileName(groupId);
  std::ostringstream threadId;
  threadId << std::this_thread::get_id();
  auto const temporaryFile = filePath + ".tmp" + threadId.str();

  {
    ScopedFileThreadBlocker blocker;
    bmManager.EnableTestMode(false);
    bmManager.GetEditSession().SetCategoryName(groupId, "Still pending");
    TEST(Platform::MkDirChecked(temporaryFile), ());
    SCOPE_GUARD(temporaryGuard, [&]()
    {
      if (Platform::IsFileExistsByFullPath(temporaryFile))
        (void)Platform::RmDir(temporaryFile);
    });
    TEST(!bmManager.GetEditSession().DeleteBmCategory(groupId, false /* permanently */), ());
    TEST(bmManager.HasBmCategory(groupId), ());
    TEST(bmManager.IsCategorySaving(groupId), ());
  }
  bmManager.EnableTestMode(true);
  auto const saved = LoadKmlFile(filePath, FileType::Kml);
  TEST(saved, ());
  TEST_EQUAL(kml::GetDefaultStr(saved->m_categoryData.m_name), "Still pending", ());
}

UNIT_CLASS_TEST(Runner, Bookmarks_UnparsedTrashCanBeListedRecoveredAndDeleted)
{
  auto guiThread = std::make_unique<BookmarkTestGuiThread>();
  auto * gui = guiThread.get();
  GetPlatform().SetGuiThread(std::move(guiThread));
  SCOPE_GUARD(restoreGui, [] { GetPlatform().SetGuiThread(std::make_unique<platform::GuiThread>()); });
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);
  bmManager.LoadBookmarks();
  WaitForFileTasks();
  gui->RunNext();
  auto const filePath = base::JoinPath(GetBookmarksDirectory(), "Unparsed.kml");
  std::string const contents = "Unsupported KML content";
  FileWriter(filePath).Write(contents.data(), contents.size());
  auto const checkContents = [&](std::string const & path)
  {
    std::string restored;
    FileReader(path).ReadAsString(restored);
    TEST_EQUAL(restored, contents, ());
  };
  TEST(MoveBookmarkFileToTrash(filePath), ());
  TEST(MoveBookmarkFileToTrash(filePath), ("An absent file is already deleted"));
  auto const trashed = bmManager.GetRecentlyDeletedCategories();
  TEST_EQUAL(trashed->size(), 1, ());
  TEST_EQUAL(bmManager.GetRecentlyDeletedCategoriesCount(), 1, ());
  TEST_EQUAL(kml::GetDefaultStr(trashed->front().second->m_categoryData.m_name), "Unparsed", ());
  auto const trashPath = trashed->front().first;
  checkContents(trashPath);

  bmManager.RecoverRecentlyDeletedCategoriesAtPaths({trashPath});
  WaitForFileTasks();
  gui->RunNext();
  checkContents(filePath);
  TEST(MoveBookmarkFileToTrash(filePath), ());
  bmManager.DeleteRecentlyDeletedCategoriesAtPaths({trashPath});
  TEST_EQUAL(bmManager.GetRecentlyDeletedCategoriesCount(), 0, ());
  TEST(bmManager.GetRecentlyDeletedCategories()->empty(), ());
}

UNIT_CLASS_TEST(Runner, Bookmarks_LoadingStateIsReportedSynchronously)
{
  auto guiThread = std::make_unique<BookmarkTestGuiThread>();
  auto * gui = guiThread.get();
  GetPlatform().SetGuiThread(std::move(guiThread));
  SCOPE_GUARD(restoreGui, [] { GetPlatform().SetGuiThread(std::make_unique<platform::GuiThread>()); });
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);
  bool started = false;
  size_t finished = 0;
  bmManager.SetAsyncLoadingCallbacks({[&]() { started = true; }, [&]() { ++finished; }, nullptr, nullptr});
  bmManager.LoadBookmarks();
  bool const initialLoadReported = started && bmManager.IsAsyncLoadingInProgress();
  WaitForFileTasks();
  gui->RunNext();
  TEST(initialLoadReported, ());
  TEST_EQUAL(finished, 1, ());
  TEST(!bmManager.IsAsyncLoadingInProgress(), ());

  auto const groupId = bmManager.GetUnsortedBmGroupsIdList().front();
  bmManager.GetEditSession().SetCategoryName(groupId, "Reload state");
  started = false;
  bmManager.ReloadBookmark(bmManager.GetCategoryFileName(groupId));
  bool const reloadReported = started && bmManager.IsAsyncLoadingInProgress();
  WaitForFileTasks();
  gui->RunNext();
  TEST(reloadReported, ());
  TEST_EQUAL(finished, 2, ());
  TEST(!bmManager.IsAsyncLoadingInProgress(), ());
  TEST(bmManager.HasBmCategory(groupId), ());
}

UNIT_CLASS_TEST(Runner, Bookmarks_TestSaveRoute)
{
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);
  kml::TrackGeometry const points = {{{19, 0}, 0}, {{19.001, 0}, geometry::kInvalidAltitude}, {{19.002, 0}, 110}};
  std::vector<kml::TrackStopData> const stops = {{{19.001, 0}, "Calais"}};
  auto const trackId = bmManager.SaveRoute(points, "London", "Paris", stops, "bicycle");
  auto const * track = bmManager.GetTrack(trackId);
  TEST(track, ());
  TEST_EQUAL(track->GetName(), "London - Paris", ());
  TEST_EQUAL(track->GetGeometry(), points, ());
  TEST(!track->GetElevationInfo(), ());

  auto const reloaded = LoadKmlFile(bmManager.GetCategoryFileName(track->GetGroupId()), FileType::Kml);
  TEST(reloaded, ());
  TEST_EQUAL(reloaded->m_tracksData.size(), 1, ());
  auto const & saved = reloaded->m_tracksData.front();
  TEST_EQUAL(saved.m_geometry, track->GetData().m_geometry, ());
  TEST_EQUAL(saved.m_stops, stops, ());
  TEST_EQUAL(saved.m_routerType, "bicycle", ());
}

// Regression test for the iOS crash in MWMPlacePageManager addBookmark: when adding a bookmark on
// a track that doesn't belong to any user category (e.g. an OSM relation track). The iOS bridge
// would pass groupId == 0 to CreateBookmark, which then aborts in GetBmCategory. The fallback path
// relies on HasBmCategory rejecting invalid ids and on LastEditedBMCategory always returning a
// valid category — pin both contracts here.
UNIT_TEST(Bookmarks_LastEditedCategoryIsAlwaysValid)
{
  ScopedBookmarksDir scopedDir;
  Framework fm(kFrameworkParams);
  BookmarkManager & bmManager = fm.GetBookmarkManager();
  bmManager.EnableTestMode(true);

  TEST(!bmManager.HasBmCategory(0), ("0 is the iOS Obj-C default for groupId and must be invalid"));
  TEST(!bmManager.HasBmCategory(kml::kInvalidMarkGroupId), ());

  auto const lastEdited = fm.LastEditedBMCategory();
  TEST(bmManager.HasBmCategory(lastEdited), ("LastEditedBMCategory must always return a valid category"));
}

UNIT_CLASS_TEST(Runner, Bookmarks_TrackVisibilityPersistence)
{
  string const dir = GetBookmarksDirectory();
  bool const delDirOnExit = Platform::MkDir(dir) == Platform::ERR_OK;
  SCOPE_GUARD(dirDeleter, [&]()
  {
    if (delDirOnExit)
      (void)Platform::RmDir(dir);
  });
  string const fileName = base::JoinPath(dir, "UnitTestBookmarks.kml");
  SCOPE_GUARD(fileDeleter, [&]() { (void)base::DeleteFileX(fileName); });

  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  // Import file with a single visible track

  string const kmlFile = GetPlatform().TestsDataPathForFile("test_data/kml/single_track.kml");
  BookmarkManager::KMLDataCollection kmlDataCollection1;
  kmlDataCollection1.emplace_back("", LoadKmlData(FileReader(kmlFile), GetActiveFileType()));
  bmManager.CreateCategories(std::move(kmlDataCollection1));

  auto const groupId1 = bmManager.GetUnsortedBmGroupsIdList().front();
  auto const trackId1 = *bmManager.GetTrackIds(groupId1).begin();

  TEST_EQUAL(true, bmManager.GetTrack(trackId1)->IsVisible(), ());

  // Change visibility and save
  bmManager.GetEditSession().SetTrackVisibility(trackId1, false);

  {
    FileWriter writer(fileName);
    bmManager.SaveBookmarkCategory(groupId1, writer, GetActiveFileType());
  }

  // Reload file and verify track visibility
  bmManager.GetEditSession().DeleteBmCategory(groupId1, true);

  BookmarkManager::KMLDataCollection kmlDataCollection2;
  kmlDataCollection2.emplace_back("", LoadKmlData(FileReader(fileName), GetActiveFileType()));

  bmManager.CreateCategories(std::move(kmlDataCollection2));

  auto const groupId2 = bmManager.GetUnsortedBmGroupsIdList().front();
  auto const trackId2 = *bmManager.GetTrackIds(groupId2).begin();
  TEST_EQUAL(false, bmManager.GetTrack(trackId2)->IsVisible(), ());
}

// Verify SetTrackVisibility via EditSession toggles individual track visibility
// and that the change survives a save/load round-trip.
UNIT_CLASS_TEST(Runner, Bookmarks_SetTrackVisibilityRoundTrip)
{
  string const dir = GetBookmarksDirectory();
  bool const delDirOnExit = Platform::MkDir(dir) == Platform::ERR_OK;
  SCOPE_GUARD(dirDeleter, [&]()
  {
    if (delDirOnExit)
      (void)Platform::RmDir(dir);
  });
  string const fileName = base::JoinPath(dir, "UnitTestTrackVisibility.kml");
  SCOPE_GUARD(fileDeleter, [&]() { (void)base::DeleteFileX(fileName); });

  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  string const kmlFile = GetPlatform().TestsDataPathForFile("test_data/kml/single_track.kml");
  BookmarkManager::KMLDataCollection kmlDataCollection1;
  kmlDataCollection1.emplace_back("", LoadKmlData(FileReader(kmlFile), GetActiveFileType()));
  bmManager.CreateCategories(std::move(kmlDataCollection1));

  auto const groupId = bmManager.GetUnsortedBmGroupsIdList().front();
  auto const trackId = *bmManager.GetTrackIds(groupId).begin();

  TEST(bmManager.GetTrack(trackId)->IsVisible(), ());

  bmManager.GetEditSession().SetTrackVisibility(trackId, false);
  TEST(!bmManager.GetTrack(trackId)->IsVisible(), ());

  bmManager.GetEditSession().SetTrackVisibility(trackId, true);
  TEST(bmManager.GetTrack(trackId)->IsVisible(), ());

  // Hide and save.
  bmManager.GetEditSession().SetTrackVisibility(trackId, false);
  {
    FileWriter writer(fileName);
    bmManager.SaveBookmarkCategory(groupId, writer, GetActiveFileType());
  }

  // Reload and verify hidden state persisted.
  bmManager.GetEditSession().DeleteBmCategory(groupId, true);

  BookmarkManager::KMLDataCollection kmlDataCollection2;
  kmlDataCollection2.emplace_back("", LoadKmlData(FileReader(fileName), GetActiveFileType()));
  bmManager.CreateCategories(std::move(kmlDataCollection2));

  auto const groupId2 = bmManager.GetUnsortedBmGroupsIdList().front();
  auto const trackId2 = *bmManager.GetTrackIds(groupId2).begin();
  TEST(!bmManager.GetTrack(trackId2)->IsVisible(), ());
}

// Verify that FindTracksInRect skips hidden tracks.
UNIT_CLASS_TEST(Runner, Bookmarks_FindTracksInRectFiltersHidden)
{
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  string const kmlFile = GetPlatform().TestsDataPathForFile("test_data/kml/single_track.kml");
  BookmarkManager::KMLDataCollection kmlDataCollection;
  kmlDataCollection.emplace_back("", LoadKmlData(FileReader(kmlFile), GetActiveFileType()));
  bmManager.CreateCategories(std::move(kmlDataCollection));

  auto const groupId = bmManager.GetUnsortedBmGroupsIdList().front();
  auto const trackId = *bmManager.GetTrackIds(groupId).begin();

  // Make the group visible so tracks can be found.
  bmManager.GetEditSession().SetIsVisible(groupId, true);

  // Build a large touch rect that should include the track.
  auto const trackRect = bmManager.GetTrack(trackId)->GetLimitRect();
  auto const bigRect = mercator::RectByCenterXYAndSizeInMeters(trackRect.Center(), 1e5);

  // Visible track should be findable.
  auto const tracks1 = bmManager.FindTracksInRect(bigRect);
  TEST(!tracks1.empty(), ());
  TEST_EQUAL(tracks1.front().m_trackId, trackId, ());

  // Hide the track.
  bmManager.GetEditSession().SetTrackVisibility(trackId, false);

  // Hidden track should NOT be findable.
  auto const tracks2 = bmManager.FindTracksInRect(bigRect);
  TEST(tracks2.empty(), ());
}

// Verify that group visibility and individual track visibility are independent.
// Hiding a group does not change individual track m_visible flags.
UNIT_CLASS_TEST(Runner, Bookmarks_GroupAndIndividualVisibilityIndependent)
{
  BookmarkManager bmManager(BM_CALLBACKS);
  bmManager.EnableTestMode(true);

  string const kmlFile = GetPlatform().TestsDataPathForFile("test_data/kml/single_track.kml");
  BookmarkManager::KMLDataCollection kmlDataCollection;
  kmlDataCollection.emplace_back("", LoadKmlData(FileReader(kmlFile), GetActiveFileType()));
  bmManager.CreateCategories(std::move(kmlDataCollection));

  auto const groupId = bmManager.GetUnsortedBmGroupsIdList().front();
  auto const trackId = *bmManager.GetTrackIds(groupId).begin();

  // Initially both group and track are visible.
  TEST(bmManager.IsVisible(groupId), ());
  TEST(bmManager.GetTrack(trackId)->IsVisible(), ());

  // Hide the group — individual track m_visible should remain true.
  bmManager.GetEditSession().SetIsVisible(groupId, false);
  TEST(!bmManager.IsVisible(groupId), ());
  TEST(bmManager.GetTrack(trackId)->IsVisible(), ("Group hide must not change individual track visibility"));

  // Show the group — track should still be individually visible.
  bmManager.GetEditSession().SetIsVisible(groupId, true);
  TEST(bmManager.IsVisible(groupId), ());
  TEST(bmManager.GetTrack(trackId)->IsVisible(), ());

  // Now hide the individual track — group should remain visible.
  bmManager.GetEditSession().SetTrackVisibility(trackId, false);
  TEST(bmManager.IsVisible(groupId), ("Individual track hide must not change group visibility"));
  TEST(!bmManager.GetTrack(trackId)->IsVisible(), ());

  // Show the group again after hiding it — individually hidden track should stay hidden.
  bmManager.GetEditSession().SetIsVisible(groupId, false);
  bmManager.GetEditSession().SetIsVisible(groupId, true);
  TEST(!bmManager.GetTrack(trackId)->IsVisible(),
       ("Individually hidden track must stay hidden after group show/hide cycle"));
}

}  // namespace bookmarks_test
