#include "testing/testing.hpp"

#include "storage/queued_country.hpp"
#include "storage/storage.hpp"
#include "storage/storage_tests/helpers.hpp"

#include "terrain/terrain_serdes.hpp"

#include "platform/local_country_file_utils.hpp"
#include "platform/mwm_version.hpp"
#include "platform/platform.hpp"
#include "platform/platform_tests_support/scoped_dir.hpp"
#include "platform/platform_tests_support/scoped_file.hpp"
#include "platform/platform_tests_support/writable_dir_changer.hpp"

#include "coding/blake3.hpp"
#include "coding/file_reader.hpp"
#include "coding/files_container.hpp"
#include "coding/point_coding.hpp"

#include "base/file_name_utils.hpp"
#include "base/timer.hpp"

#include "defines.hpp"

#include <chrono>
#include <future>

namespace map_import_tests
{
using namespace storage;
using namespace platform::tests_support;
using enum MapImportStatus;

std::string MapBytes(uint32_t date, std::string const & payload = {})
{
  ScopedFile file("generated.mwm", ScopedFile::Mode::Create);
  {
    FilesContainerW container(file.GetFullPath());
    {
      auto writer = container.GetWriter(VERSION_FILE_TAG);
      version::WriteVersion(*writer, base::YYMMDDToSecondsSinceEpoch(date));
    }
    if (!payload.empty())
      container.Write(payload.data(), payload.size(), "payload");
  }
  std::string data;
  FileReader(file.GetFullPath()).ReadAsString(data);
  return data;
}

std::string TerrainBytes(int lon)
{
  ScopedFile file("generated.twm", ScopedFile::Mode::Create);
  {
    terrain::TwmHeader header;
    header.m_geometries = {{17, 0}};
    auto const rect = terrain::GridBlock{lon, 45, 3, 2}.GetRectMercator();
    header.m_limitLB = PointDToPointU(rect.LeftBottom(), header.m_coordBits);
    header.m_limitRT = PointDToPointU(rect.RightTop(), header.m_coordBits);
    FilesContainerW container(file.GetFullPath());
    {
      auto writer = container.GetWriter(terrain::kHeaderTag);
      header.Serialize(*writer);
    }
    container.Write("x", 1, terrain::kGridTag);
  }
  std::string data;
  FileReader(file.GetFullPath()).ReadAsString(data);
  return data;
}

std::string Metadata(std::string const & data)
{
  coding::Blake3 hash;
  hash.Update(data.data(), data.size());
  return R"("s":)" + std::to_string(data.size()) + R"(,"h":")" +
         hash.FinalizeToBase64(coding::Blake3::kMwmHashSizeInBytes) + "\"";
}

MapImportSource Stream(std::string data)
{
  return {{},
          [data = std::move(data)](MapImportSink const & write)
  {
    auto const split = data.size() / 2;
    return write(data.data(), split) && write(data.data() + split, data.size() - split);
  }};
}

class ImportTest
{
protected:
  WritableDirChanger m_writable{"import-tests", WritableDirChanger::SettingsDirPolicy::UseWritableDir};
  Platform::ThreadRunner m_threads;
  std::string const m_map = MapBytes(261104);
  std::string const m_block = TerrainBytes(8);
  std::string const m_orphan = TerrainBytes(11);
  std::string const m_split = MapBytes(261104, "Macau");
  std::string const m_unsigned = MapBytes(261104, "unsigned");
  // A disputed region has several parents but only one file. A split can retain the predecessor ID.
  std::string const m_west = R"({"id":"West",)" + Metadata(m_map) + "}";
  ScopedFile m_countries{
      "test.json",
      R"({"id":"Countries","v":261104,"g":[{"id":"China_Guangdong","s":1},{"id":"Macau","old":["China_Guangdong"],)" +
          Metadata(m_split) + R"(},{"id":"A","g":[)" + m_west + R"(]},{"id":"B","g":[)" + m_west +
          R"(]},{"id":"East","s":)" + std::to_string(m_unsigned.size()) + "}]}"};
  ScopedFile m_grid{TERRAIN_GRID_FILE, R"({"v":261104,"blocks":[{"id":"N45E008","sx":3,"sy":2,"v":260729,)" +
                                           Metadata(m_block) + R"(},{"id":"N45E011","sx":3,"sy":2,)" +
                                           Metadata(m_orphan) +
                                           R"(}],"mwms":{"West":["N45E008"],"East":["N45E008"]}})"};
  Storage m_storage{"test.json"};
  bool m_routing = false;
  bool m_register = true;
  size_t m_registrations = 0;
  std::vector<MapImportResult> m_results;

  ImportTest()
  {
    m_storage.Init([](auto const &, auto const &) { TEST(false, ("Import triggered download callback")); },
                   [](auto const &, auto const &) { return false; });
    m_storage.SetTerrainCallbacks([](auto const &) {}, [this](auto const & files)
    {
      for (auto const & file : files)
        m_storage.OnTerrainFileDeregistered(file);
    });
  }

  MapImportCancel Start(std::vector<MapImportSource> sources)
  {
    m_results.clear();
    Storage::ImportCallbacks callbacks;
    callbacks.m_routingActive = [this] { return m_routing; };
    callbacks.m_isLoaded = [](auto const &) { return true; };
    callbacks.m_registerMap = [this](auto const & local)
    {
      ++m_registrations;
      TEST(local->OnDisk(MapFileType::Map), ());
      TEST_EQUAL(m_storage.GetLatestLocalFile(local->GetCountryName()), local, ());
      return m_register;
    };
    callbacks.m_complete = [this](auto results)
    {
      m_results = std::move(results);
      testing::StopEventLoop();
    };
    return m_storage.ImportMaps(std::move(sources), std::move(callbacks));
  }

  void Expect(std::initializer_list<MapImportStatus> statuses)
  {
    RunEventLoopOrFail();
    TEST_EQUAL(m_results.size(), statuses.size(), ());
    size_t i = 0;
    for (auto const status : statuses)
    {
      auto const & item = m_results[i++];
      TEST(item.m_status == status, (i, item.GetMessageKey()));
    }
    TEST(!m_storage.IsImporting(), ());
    TEST(!m_storage.IsDownloadInProgress(), ());
  }
};

UNIT_CLASS_TEST(ImportTest, MixedBatch)
{
  ScopedFile renamed("My map (1).MWM", m_map);
  auto damaged = m_map;
  damaged.back() ^= 1;
  m_storage.SetEnabledIntegrityValidationForTesting(false);
  Start({{renamed.GetFullPath(), {}}, Stream(damaged), Stream(m_map), {"missing", {}}, Stream(m_block)});
  Expect({Imported, InvalidFile, AlreadyInstalled, ReadError, Imported});
  TEST(renamed.Exists(), ());
  TEST_EQUAL(m_registrations, 1, ());
  TEST_EQUAL(m_results[0].m_id, "West", ());
  TEST_EQUAL(m_results[4].m_id, "N45E008", ());
  TEST_EQUAL(m_results[4].m_version, 260729, ());
  TEST_EQUAL(m_results[4].m_type, MapFileType::Terrain, ());
  m_storage.SetLocaleForTesting(R"({"West":"Ouest"})", "fr");
  TEST_EQUAL(m_storage.GetImportMapName(m_results[0]), "Ouest", ());
  TEST(m_storage.GetImportMapName(m_results[1]).empty(), ());
  TEST(m_storage.GetImportMapName(m_results[4]).empty(), ());
  TEST(Platform::IsFileExistsByFullPath(m_storage.GetFilePath("West", MapFileType::Map)), ());
  TEST(Platform::IsFileExistsByFullPath(platform::GetFilePath(260729, {}, "N45E008", MapFileType::Terrain)), ());
  TEST(m_storage.GetUnusedTerrain().m_paths.empty(), ());
}

UNIT_CLASS_TEST(ImportTest, RejectOtherRevisions)
{
  auto changed = m_block;
  changed[10] ^= 1;
  Start({Stream(MapBytes(261103)),
         Stream(MapBytes(261105)),
         Stream(changed),
         Stream("truncated"),
         Stream(std::string(100, '\xff')),
         Stream(""),
         {{},
          [](auto const & sink)
  {
    sink("x", 1);
    return false;
  }}});
  Expect({FileTooOld, AppTooOld, InvalidFile, InvalidFile, InvalidFile, InvalidFile, ReadError});
  TEST_EQUAL(m_results.front().m_version, 261104, ());
  TEST_EQUAL(m_registrations, 0, ());
  TEST(m_storage.GetLocalTerrainFiles().empty(), ());
}

UNIT_CLASS_TEST(ImportTest, RejectMissingHash)
{
  m_storage.SetEnabledIntegrityValidationForTesting(false);
  Start({Stream(m_unsigned)});
  Expect({InvalidFile});
  TEST_EQUAL(m_registrations, 0, ());
}

UNIT_CLASS_TEST(ImportTest, RejectUnrelatedStreamBeforeCopyingPayload)
{
  bool readPayload = false;
  Start({{{},
          [&](auto const & write)
  {
    if (!write("\x89PNG\r\n\x1a\n", 8))
      return false;
    readPayload = true;
    return write("payload", 7);
  }}});
  Expect({InvalidFile});
  TEST(!readPayload, ());
}

UNIT_CLASS_TEST(ImportTest, ConcurrentDownloadKeepsItsFile)
{
  Start({Stream(m_map)});
  QueuedCountry request(m_storage.GetCountryFile("West"), "West", MapFileType::Map, m_storage.GetCurrentDataVersion(),
                        {}, std::make_shared<diffs::DiffsDataSource>());
  request.Subscribe(m_storage);
  request.OnStartDownloading();
  ScopedDir dir("261104");
  ScopedFile ready("261104/West.mwm.ready", "download");
  RunEventLoopOrFail();
  TEST_EQUAL(m_results.size(), 1, ());
  TEST(m_results[0].m_status == Busy, (m_results[0].GetMessageKey()));
  TEST(m_storage.IsDownloadInProgress(), ());
  TEST(ready.Exists(), ());
  TEST(!m_storage.GetLatestLocalFile("West"), ());
  ready.Reset();
  m_storage.CancelDownloadNode("West");
  TEST(!m_storage.IsDownloadInProgress(), ());
}

UNIT_CLASS_TEST(ImportTest, FailedReplacementAndRetry)
{
  ScopedDir older("260401");
  ScopedFile installed("260401/West.mwm", "previous version");
  m_storage.RegisterAllLocalMaps();
  m_register = false;
  Start({Stream(m_map)});
  Expect({ReadError});
  TEST(installed.Exists(), ());
  TEST_EQUAL(m_storage.GetVersion("West"), 260401, ());
  TEST(!Platform::IsFileExistsByFullPath(m_storage.GetFilePath("West", MapFileType::Map)), ());
  m_register = true;
  {
    ScopedFile patch("261104/West.mwmdiff", "pending");
    Start({Stream(m_map)});
    Expect({Busy});
    TEST(patch.Exists(), ());
  }
  Start({Stream(m_map)});
  Expect({Imported});
  TEST_EQUAL(m_storage.GetVersion("West"), 261104, ());
}

UNIT_CLASS_TEST(ImportTest, CancelAndRecheckBeforePublication)
{
  auto token = Start({Stream(m_map), Stream(m_block)});
  token();
  Expect({Cancelled, Cancelled});
  Start({Stream(m_map), Stream(m_block), Stream(m_orphan)});
  m_storage.DeleteNode("West");
  Expect({Cancelled, Cancelled, Imported});
  Start({Stream(m_map)});
  m_routing = true;
  Expect({RoutingActive});
  m_routing = false;
  Start({Stream(m_map)});
  m_storage.Clear();
  Expect({Cancelled});
  TEST_EQUAL(m_registrations, 0, ());
  Start({Stream(m_map)});
  Expect({Imported});
}

UNIT_CLASS_TEST(ImportTest, DeleteNeighborKeepsSharedTerrainImport)
{
  Start({Stream(m_map)});
  Expect({Imported});
  Start({Stream(m_block)});
  m_storage.DeleteNode("East");
  Expect({Imported});
  TEST_EQUAL(m_storage.GetTerrainAttrs("West").m_status, Storage::TerrainStatus::OnDisk, ());
}

UNIT_CLASS_TEST(ImportTest, StandaloneTerrainSurvivesCancelAndRestart)
{
  Start({Stream(m_block), Stream(m_orphan), Stream(m_block)});
  Expect({Imported, Imported, AlreadyInstalled});
  m_storage.RegisterAllLocalTerrain();
  m_storage.CancelDownloadNode(m_storage.GetRootId());
  auto const before = m_storage.GetUnusedTerrain();
  TEST_EQUAL(before.m_size, m_block.size() + m_orphan.size(), ());
  TEST_EQUAL(before.m_paths.size(), 2, ());
  Start({Stream(m_map)});
  Expect({Imported});
  m_storage.DeleteUnusedTerrain(before.m_paths);
  TEST(m_storage.GetUnusedTerrain().m_paths.empty(), ());
  TEST_EQUAL(m_storage.GetLocalTerrainFiles().size(), 1, ());
  TEST_EQUAL(m_storage.GetTerrainAttrs("West").m_status, Storage::TerrainStatus::OnDisk, ());
  m_storage.DeleteNode("West");
  TEST(m_storage.GetLocalTerrainFiles().empty(), ());
}

UNIT_CLASS_TEST(ImportTest, SplitRegionCannotCancelPredecessorUpdate)
{
  ScopedDir older("260401");
  ScopedFile predecessor("260401/China_Guangdong.mwm", "pre-split");
  m_storage.RegisterAllLocalMaps();
  QueuedCountry request(m_storage.GetCountryFile("China_Guangdong"), "China_Guangdong", MapFileType::Map,
                        m_storage.GetCurrentDataVersion(), {}, std::make_shared<diffs::DiffsDataSource>());
  request.Subscribe(m_storage);
  request.OnStartDownloading();
  Start({Stream(m_split)});
  RunEventLoopOrFail();
  TEST_EQUAL(m_results.size(), 1, ());
  TEST(m_results[0].m_status == Busy, (m_results[0].GetMessageKey()));
  TEST(predecessor.Exists() && m_storage.IsDownloadInProgress(), ());
  TEST(!m_storage.GetLatestLocalFile("Macau"), ());
  m_storage.CancelDownloadNode("China_Guangdong");

  predecessor.Reset();
  Start({Stream(m_split)});
  Expect({Imported});
  TEST(!predecessor.Exists(), ());
}

UNIT_CLASS_TEST(ImportTest, StandaloneTerrainSurvivesStorageSwitch)
{
  Start({Stream(m_block)});
  Expect({Imported});
  ScopedDir other("alternative");
  auto & platform = GetPlatform();
  auto const initial = platform.WritableDir();
  m_storage.Clear();
  platform.SetWritableDirForTests(other.GetFullPath());
  m_storage.RegisterAllLocalTerrain();
  platform.SetWritableDirForTests(initial);
  m_storage.RegisterAllLocalTerrain();
  m_storage.CancelDownloadNode(m_storage.GetRootId());
  TEST_EQUAL(m_storage.GetLocalTerrainFiles().size(), 1, ());
}

UNIT_CLASS_TEST(ImportTest, ReopeningUnownedBlockRetainsIt)
{
  ScopedDir root("terrain");
  ScopedDir sub(root, "260729");
  ScopedFile block("terrain/260729/N45E008.twm", m_block);
  block.Reset();
  sub.Reset();
  root.Reset();
  m_storage.RegisterAllLocalTerrain();
  Start({Stream(m_block)});
  Expect({AlreadyInstalled});
  m_storage.CancelDownloadNode(m_storage.GetRootId());
  TEST(block.Exists(), ());
}

UNIT_CLASS_TEST(ImportTest, RemoveOnlyInactiveMapTransferAfterPublication)
{
  ScopedDir maps("261104");
  maps.Reset();
  ScopedFile partial("261104/West.mwm.ready.downloading", "partial");
  ScopedFile resume("261104/West.mwm.ready.resume", "resume");
  ScopedFile other("261104/East.mwm.ready.downloading", "other");
  ScopedFile diff("261104/West.mwmdiff.ready.resume", "diff");
  partial.Reset();
  resume.Reset();
  m_register = false;
  Start({Stream(m_map)});
  Expect({ReadError});
  TEST(partial.Exists() && resume.Exists(), ());
  m_register = true;
  Start({Stream(m_map)});
  Expect({Imported});
  TEST(!partial.Exists() && !resume.Exists(), ());
  TEST(other.Exists() && diff.Exists(), ());
}

UNIT_CLASS_TEST(ImportTest, CannotPrepareDestination)
{
  ScopedFile collision("261104", "user data");
  ScopedFile incoming("region.mwm", m_map);
  Start({{incoming.GetFullPath(), {}}});
  Expect({WriteError});
  TEST(collision.Exists() && incoming.Exists(), ());
  TEST_EQUAL(m_registrations, 0, ());
}

UNIT_CLASS_TEST(ImportTest, CleanupOnlyAbandonedImports)
{
  ScopedDir folder("map-imports");
  ScopedFile user("map-imports/my-note.tmp", "unrelated");
  ScopedFile staged("map-imports/om-import-1234abcd.tmp", "stage");
  staged.Reset();
  m_storage.RegisterAllLocalMaps();
  TEST(staged.Exists() && user.Exists(), ());
  m_storage.CleanupMapImports();
  TEST(!staged.Exists() && user.Exists(), ());
}

UNIT_CLASS_TEST(ImportTest, CancellationReleasesStalledProvider)
{
  using namespace std::chrono_literals;
  std::promise<void> entered, interrupt, saved;
  auto ready = entered.get_future();
  auto released = interrupt.get_future().share();
  auto savedFuture = saved.get_future();
  MapImportSource blocked;
  blocked.m_copy = [&](auto const &)
  {
    entered.set_value();
    released.wait_for(5s);
    return false;
  };
  blocked.m_cancel = [&] { interrupt.set_value(); };
  auto cancel = Start({std::move(blocked)});
  TEST(ready.wait_for(5s) == std::future_status::ready, ());
  GetPlatform().RunTask(Platform::Thread::File, [&] { saved.set_value(); });
  bool const progressed = savedFuture.wait_for(2s) == std::future_status::ready;
  cancel();
  cancel();
  Expect({Cancelled});
  TEST(progressed && released.wait_for(0s) == std::future_status::ready, ());
}
}  // namespace map_import_tests
