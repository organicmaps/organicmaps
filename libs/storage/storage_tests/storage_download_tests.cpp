#include "testing/testing.hpp"

#include "storage/storage_tests/helpers.hpp"
#include "storage/storage_tests/test_map_files_downloader.hpp"

#include "storage/queued_country.hpp"
#include "storage/storage.hpp"

#include "platform/chunks_download_strategy.hpp"
#include "platform/local_country_file_utils.hpp"
#include "platform/mwm_version.hpp"
#include "platform/platform.hpp"
#include "platform/platform_tests_support/writable_dir_changer.hpp"
#include "platform/settings.hpp"

#include "coding/blake3.hpp"
#include "coding/file_writer.hpp"

#include "base/logging.hpp"
#include "base/scope_guard.hpp"
#include "base/string_utils.hpp"

#include "defines.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace storage_download_tests
{
using namespace platform;
using namespace storage;

std::string const kTestDir = "storage-download-tests";

std::string const kGroup = "Wonderland";
std::string const kWest = "Wonderland_West";
std::string const kEast = "Wonderland_East";
// Listed in the countries JSON with a hash that does not match what the server serves.
std::string const kCorrupted = "Neverland";

// Synthetic stand-ins for map files. tools/python/test_server serves exactly these bytes
// under /unit_tests/maps/<version>/<name>.mwm; here they only produce the size and the hash
// that go into the countries JSON, so both generators must stay identical - a mismatch
// surfaces as a map integrity failure rather than as a server error.
// Sizes are 2.00-2.25 MB, i.e. 4-5 of the downloader's 512 KB chunks.
size_t constexpr kSyntheticBaseSize = 2 * 1024 * 1024;

uint8_t SyntheticSeed(CountryId const & countryId)
{
  uint32_t sum = 0;
  for (unsigned char const c : countryId + DATA_FILE_EXTENSION)
    sum += c;
  return static_cast<uint8_t>(sum % 256);
}

size_t SyntheticSize(CountryId const & countryId)
{
  return kSyntheticBaseSize + 1024 * SyntheticSeed(countryId);
}

std::string SyntheticContent(CountryId const & countryId)
{
  auto const seed = SyntheticSeed(countryId);
  std::string content(SyntheticSize(countryId), '\0');
  for (size_t i = 0; i < content.size(); ++i)
    content[i] = static_cast<char>((i + seed) % 256);
  return content;
}

std::string SyntheticHash(CountryId const & countryId)
{
  auto const content = SyntheticContent(countryId);
  coding::Blake3 hasher;
  hasher.Update(content.data(), content.size());
  return hasher.FinalizeToBase64(coding::Blake3::kMwmHashSizeInBytes);
}

std::string MakeLeaf(CountryId const & countryId, std::string const & hash)
{
  return R"({"id": ")" + countryId + R"(", "s": )" + strings::to_string(SyntheticSize(countryId)) + R"(, "h": ")" +
         hash + R"("})";
}

std::string const & CountriesJson()
{
  static std::string const json = R"({"id": "Countries", "v": )" + strings::to_string(version::FOR_TESTING_MWM1) +
                                  R"(, "g": [{"id": ")" + kGroup + R"(", "g": [)" +
                                  MakeLeaf(kWest, SyntheticHash(kWest)) + ", " + MakeLeaf(kEast, SyntheticHash(kEast)) +
                                  "]}, " + MakeLeaf(kCorrupted, SyntheticHash(kWest)) + "]}";
  return json;
}

std::string DownloadPath(Storage const & storage, CountryId const & countryId)
{
  return GetFileDownloadPath(storage.GetCurrentDataVersion(), countryId, MapFileType::Map);
}

// Terminal per-country notifications distinguish a registered map from an integrity failure,
// including completion of the asynchronous file validation.
void InitStorage(Storage & storage, Storage::UpdateCallback didDownload,
                 Storage::ChangeCountryFunction changeCountry = [](CountryId const &) {},
                 Storage::ProgressFunction progress = [](CountryId const &, storage::Progress const &) {})
{
  storage.Init(std::move(didDownload), [](CountryId const &, LocalFilePtr const) { return false; });
  storage.RegisterAllLocalMaps();
  storage.Subscribe(std::move(changeCountry), std::move(progress));
}

void TestDownloadedMap(Storage const & storage, CountryId const & countryId)
{
  auto const localFile = storage.GetLatestLocalFile(countryId);
  TEST(localFile, (countryId));
  TEST_EQUAL(coding::Blake3::CalculateMwmBase64(localFile->GetPath(MapFileType::Map)), SyntheticHash(countryId),
             (countryId));
}

void SeedReadyFile(Storage const & storage, CountryId const & countryId = kWest, bool corrupt = false)
{
  TEST(!PrepareDirToDownloadCountry(storage.GetCurrentDataVersion(), {}).empty(), ());
  auto content = SyntheticContent(countryId);
  if (corrupt)
    content[0] ^= 1;
  FileWriter writer(DownloadPath(storage, countryId));
  writer.Write(content.data(), content.size());
}

void QueueValidation(Storage & storage, CountryId const & countryId = kWest)
{
  QueuedCountry country(storage.GetCountryFile(countryId), countryId, MapFileType::Map, storage.GetCurrentDataVersion(),
                        {}, std::make_shared<diffs::DiffsDataSource>());
  country.Subscribe(storage);
  country.OnStartDownloading();
  auto const size = static_cast<int64_t>(SyntheticSize(countryId));
  country.OnDownloadProgress({size, size});
  country.OnDownloadFinished(downloader::DownloadStatus::Completed);
}

class StorageDownloadTest
{
protected:
  // Storage::OnDownloadFinished validates the downloaded file on Platform::Thread::File, and
  // Platform starts with its thread pools shut down. Declared after the dir changer so the
  // pools are joined before the test directory is removed.
  WritableDirChanger const m_writableDirChanger{kTestDir};
  Platform::ThreadRunner m_threadRunner;
};

UNIT_CLASS_TEST(StorageDownloadTest, DownloadNode)
{
  Storage storage(CountriesJson(), std::make_unique<TestMapFilesDownloader>());
  InitStorage(storage, [](CountryId const &, LocalFilePtr const) { testing::StopEventLoop(); });

  TEST(!storage.IsDownloadInProgress(), ());
  storage.DownloadNode(kWest);
  TEST(storage.IsDownloadInProgress(), ());
  testing::RunEventLoop();

  NodeAttrs attrs;
  storage.GetNodeAttrs(kWest, attrs);
  TEST_EQUAL(NodeStatus::OnDisk, attrs.m_status, ());
  TestDownloadedMap(storage, kWest);

  // The per-leaf download gate skips an up-to-date map.
  storage.DownloadNode(kWest);
  TEST(!storage.IsDownloadInProgress(), ());
}

UNIT_CLASS_TEST(StorageDownloadTest, RestorePartialDownload)
{
  int64_t constexpr kChunkSize = 512 * 1024;
  auto const version = version::FOR_TESTING_MWM1;
  TEST(!PrepareDirToDownloadCountry(version, {}).empty(), ());
  auto const downloadPath = GetFileDownloadPath(version, kWest, MapFileType::Map);
  auto const content = SyntheticContent(kWest);
  // Seed one completed chunk so the resume test does not depend on download timing.
  {
    FileWriter writer(downloadPath + DOWNLOADING_FILE_EXTENSION);
    writer.Write(content.data(), kChunkSize);
  }

  downloader::ChunksDownloadStrategy chunks({"test-server"});
  chunks.InitChunks(content.size(), kChunkSize);
  std::string url;
  std::pair<int64_t, int64_t> range;
  TEST_EQUAL(chunks.NextChunk(url, range), downloader::ChunksDownloadStrategy::ENextChunk, ());
  TEST_EQUAL(range, std::make_pair(int64_t{0}, kChunkSize - 1), ());
  chunks.ChunkFinished(true, range);
  chunks.SaveChunks(content.size(), downloadPath + RESUME_FILE_EXTENSION);
  settings::Set("DownloadQueue", kWest);

  int64_t firstProgress = -1;
  {
    Storage storage(CountriesJson(), std::make_unique<TestMapFilesDownloader>());
    InitStorage(storage, [](CountryId const &, LocalFilePtr const) { testing::StopEventLoop(); },
                [](CountryId const &) {},
                [&firstProgress](CountryId const & countryId, storage::Progress const & progress)
    {
      // The start of a download reports zero bytes.
      if (countryId == kWest && firstProgress < 0 && progress.m_mwmDownloaded > 0)
        firstProgress = progress.m_mwmDownloaded;
    });

    // Storage does not restore the saved queue by itself, it is an explicit application
    // startup step (see Framework::LoadMapsSync).
    storage.RestoreDownloadQueue();
    TEST(storage.IsDownloadInProgress(), ());
    testing::RunEventLoop();

    TEST_GREATER(firstProgress, kChunkSize, ());
    TestDownloadedMap(storage, kWest);
  }

  TEST(!Platform::IsFileExistsByFullPath(downloadPath + DOWNLOADING_FILE_EXTENSION), (downloadPath));
  TEST(!Platform::IsFileExistsByFullPath(downloadPath + RESUME_FILE_EXTENSION), (downloadPath));
}

UNIT_CLASS_TEST(StorageDownloadTest, ValidationCallbackAfterStorageDestruction)
{
  bool didDownload = false;
  {
    Storage storage(CountriesJson(), std::make_unique<TestMapFilesDownloader>());
    InitStorage(storage, [&didDownload](CountryId const &, LocalFilePtr const) { didDownload = true; });

    SeedReadyFile(storage);
    QueueValidation(storage);
    // Queue the GUI completion before destroying its owner, without executing it.
    WaitForFileThread();
  }

  DrainFileAndGui();
  TEST(!didDownload, ());
}

UNIT_CLASS_TEST(StorageDownloadTest, CancelDuringValidation)
{
  bool didDownload = false;
  Storage storage(CountriesJson(), std::make_unique<TestMapFilesDownloader>());
  InitStorage(storage, [&didDownload](CountryId const &, LocalFilePtr const) { didDownload = true; });
  SeedReadyFile(storage);
  FileThreadBlocker blocker;
  QueueValidation(storage);
  storage.CancelDownloadNode(kWest);
  TEST(!storage.IsDownloadInProgress(), ());
  blocker.Release();
  DrainFileAndGui();
  TEST(!didDownload, ());
  TEST_EQUAL(storage.CountryStatusEx(kWest), Status::NotDownloaded, ());
  TEST(!Platform::IsFileExistsByFullPath(DownloadPath(storage, kWest)), ());
}

UNIT_CLASS_TEST(StorageDownloadTest, ClearDuringValidation)
{
  bool didDownload = false;
  Storage storage(CountriesJson(), std::make_unique<TestMapFilesDownloader>());
  InitStorage(storage, [&didDownload](CountryId const &, LocalFilePtr const) { didDownload = true; });
  SeedReadyFile(storage);
  FileThreadBlocker blocker;
  QueueValidation(storage);
  storage.Clear();
  TEST(!storage.IsDownloadInProgress(), ());
  blocker.Release();
  DrainFileAndGui();
  TEST(!didDownload, ());
  TEST(!Platform::IsFileExistsByFullPath(DownloadPath(storage, kWest)), ());
}

UNIT_CLASS_TEST(StorageDownloadTest, ClearQueuedPartialDownloads)
{
  Storage storage(CountriesJson(), std::make_unique<TestMapFilesDownloader>());
  InitStorage(storage, [](CountryId const &, LocalFilePtr const) {});
  TEST(!PrepareDirToDownloadCountry(storage.GetCurrentDataVersion(), {}).empty(), ());

  // A queued country can retain partial files from an interrupted session.
  auto const queuedPath = DownloadPath(storage, kEast);
  for (auto const extension : {DOWNLOADING_FILE_EXTENSION, RESUME_FILE_EXTENSION})
  {
    FileWriter writer(queuedPath + extension);
    writer.Write("partial", 7);
  }

  storage.DownloadNode(kWest);
  storage.DownloadNode(kEast);
  TEST_EQUAL(storage.CountryStatusEx(kEast), Status::InQueue, ());
  storage.Clear();

  TEST(!storage.IsDownloadInProgress(), ());
  std::string savedQueue;
  TEST(settings::Get("DownloadQueue", savedQueue), ());
  TEST(savedQueue.empty(), (savedQueue));
  for (auto const & country : {kWest, kEast})
  {
    TEST_EQUAL(storage.CountryStatusEx(country), Status::NotDownloaded, (country));
    auto const readyPath = DownloadPath(storage, country);
    for (auto const extension : {"", DOWNLOADING_FILE_EXTENSION, RESUME_FILE_EXTENSION})
    {
      auto const path = readyPath + extension;
      TEST(!Platform::IsFileExistsByFullPath(path), (path));
    }
  }
}

UNIT_CLASS_TEST(StorageDownloadTest, RestoreUnvalidatedReadyFile)
{
  base::ScopedLogAbortLevelChanger const ignoreErrors(LCRITICAL);
  FileThreadBlocker blocker;
  {
    Storage storage(CountriesJson(), std::make_unique<TestMapFilesDownloader>());
    InitStorage(storage, [](CountryId const &, LocalFilePtr const) {});
    SeedReadyFile(storage, kWest, true);
    QueueValidation(storage);
  }

  bool didDownload = false;
  Storage storage(CountriesJson(), std::make_unique<TestMapFilesDownloader>());
  InitStorage(storage, [&didDownload](CountryId const &, LocalFilePtr const) { didDownload = true; });
  settings::Set("DownloadQueue", kWest);
  storage.RestoreDownloadQueue();
  TEST(storage.IsDownloadInProgress(), ());
  blocker.Release();
  DrainFileAndGui();
  TEST(!didDownload, ());
  TEST_EQUAL(storage.CountryStatusEx(kWest), Status::DownloadFailed, ());
  TEST(!Platform::IsFileExistsByFullPath(DownloadPath(storage, kWest)), ());
}

UNIT_CLASS_TEST(StorageDownloadTest, ValidationFailureCleansUpBeforeLogging)
{
  // Inspect the state where Debug logging would abort, for both hash and read errors.
  static std::string readyPath;
  static bool failureNotified;
  static bool cleanedBeforeError;
  static size_t errors;
  auto const oldLogger =
      base::SetLogMessageFn([](base::LogLevel level, base::SrcPoint const & src, std::string const & message)
  {
    if (level == LERROR)
    {
      ++errors;
      cleanedBeforeError = failureNotified && !Platform::IsFileExistsByFullPath(readyPath);
      return;
    }
    base::LogMessageTests(level, src, message);
  });
  SCOPE_GUARD(restoreLogger, [&]() { base::SetLogMessageFn(oldLogger); });

  for (bool const removeFile : {false, true})
  {
    failureNotified = false;
    cleanedBeforeError = false;
    errors = 0;
    Storage storage(CountriesJson(), std::make_unique<TestMapFilesDownloader>());
    InitStorage(storage, [](CountryId const &, LocalFilePtr const) { TEST(false, ("Invalid map was registered")); },
                [&storage](CountryId const & countryId)
    {
      if (countryId == kWest && storage.CountryStatusEx(countryId) == Status::DownloadFailed)
        failureNotified = true;
    });
    SeedReadyFile(storage, kWest, true);
    readyPath = DownloadPath(storage, kWest);
    if (removeFile)
      TEST(Platform::RemoveFileIfExists(readyPath), ());
    QueueValidation(storage);
    DrainFileAndGui();
    TEST_EQUAL(errors, 1, (removeFile));
    TEST(cleanedBeforeError, (removeFile));
    TEST(!storage.IsDownloadInProgress(), (removeFile));
  }
}

UNIT_CLASS_TEST(StorageDownloadTest, ValidationIsDownloadInProgress)
{
  Storage storage(CountriesJson(), std::make_unique<TestMapFilesDownloader>());
  InitStorage(storage, [](CountryId const &, LocalFilePtr const) {});
  SeedReadyFile(storage);
  FileThreadBlocker blocker;
  QueueValidation(storage);
  TEST(storage.IsDownloadInProgress(), ());
  TEST_EQUAL(storage.CountryStatusEx(kWest), Status::Downloading, ());
  blocker.Release();
  DrainFileAndGui();
  TEST(!storage.IsDownloadInProgress(), ());
  TestDownloadedMap(storage, kWest);
}

UNIT_CLASS_TEST(StorageDownloadTest, CancelThenNewValidation)
{
  size_t downloaded = 0;
  Storage storage(CountriesJson(), std::make_unique<TestMapFilesDownloader>());
  InitStorage(storage, [&downloaded](CountryId const &, LocalFilePtr const) { ++downloaded; });
  SeedReadyFile(storage);
  QueueValidation(storage);
  WaitForFileThread();
  storage.CancelDownloadNode(kWest);
  SeedReadyFile(storage);
  QueueValidation(storage);
  DrainFileAndGui();
  TEST_EQUAL(downloaded, 1, ());
  TEST_EQUAL(storage.CountryStatusEx(kWest), Status::OnDisk, ());
  TestDownloadedMap(storage, kWest);
}

UNIT_CLASS_TEST(StorageDownloadTest, FailedValidationCallbackAfterRetry)
{
  for (bool const removeFile : {false, true})
  {
    size_t downloaded = 0;
    Storage storage(CountriesJson(), std::make_unique<TestMapFilesDownloader>());
    InitStorage(storage, [&downloaded](CountryId const &, LocalFilePtr const) { ++downloaded; });
    SeedReadyFile(storage, kWest, true);
    if (removeFile)
      TEST(Platform::RemoveFileIfExists(DownloadPath(storage, kWest)), ());
    QueueValidation(storage);
    WaitForFileThread();
    storage.CancelDownloadNode(kWest);
    SeedReadyFile(storage);
    QueueValidation(storage);
    DrainFileAndGui();
    TEST_EQUAL(downloaded, 1, (removeFile));
    TestDownloadedMap(storage, kWest);
    storage.DeleteNode(kWest);
  }
}

UNIT_CLASS_TEST(StorageDownloadTest, DuplicateDownloadDuringValidation)
{
  size_t started = 0;
  size_t downloaded = 0;
  Storage storage(CountriesJson(), std::make_unique<TestMapFilesDownloader>());
  InitStorage(storage, [&downloaded](CountryId const &, LocalFilePtr const) { ++downloaded; });
  storage.SetStartDownloadingCallback([&started]() { ++started; });
  SeedReadyFile(storage);
  FileThreadBlocker blocker;
  QueueValidation(storage);
  storage.DownloadNode(kWest);
  TEST_EQUAL(started, 1, ());
  blocker.Release();
  DrainFileAndGui();
  TEST_EQUAL(downloaded, 1, ());
  TestDownloadedMap(storage, kWest);
}

UNIT_CLASS_TEST(StorageDownloadTest, GroupProgressIncludesValidatedCountry)
{
  Storage storage(CountriesJson(), std::make_unique<TestMapFilesDownloader>());
  InitStorage(storage, [](CountryId const &, LocalFilePtr const) {});
  SeedReadyFile(storage);
  SeedReadyFile(storage, kEast);
  FileThreadBlocker beforeFirstValidation;
  QueueValidation(storage);
  int64_t bytesTotal = 0;
  std::string savedQueue;
  GetPlatform().RunTask(Platform::Thread::File, [&storage, &bytesTotal, &savedQueue]()
  {
    GetPlatform().RunTask(Platform::Thread::Gui, [&storage, &bytesTotal, &savedQueue]()
    {
      NodeAttrs attrs;
      storage.GetNodeAttrs(kGroup, attrs);
      bytesTotal = attrs.m_downloadingProgress.m_bytesTotal;
      settings::TryGet("DownloadQueue", savedQueue);
      testing::StopEventLoop();
    });
  });
  FileThreadBlocker beforeSecondValidation;
  QueueValidation(storage, kEast);
  beforeFirstValidation.Release();
  testing::RunEventLoop();
  beforeSecondValidation.Release();
  DrainFileAndGui();
  TEST_EQUAL(bytesTotal, static_cast<int64_t>(SyntheticSize(kWest) + SyntheticSize(kEast)), ());
  TEST_EQUAL(savedQueue, kEast, ());
}

UNIT_CLASS_TEST(StorageDownloadTest, CancelRestoredFileFromStartCallback)
{
  bool didDownload = false;
  Storage storage(CountriesJson(), std::make_unique<TestMapFilesDownloader>());
  InitStorage(storage, [&didDownload](CountryId const &, LocalFilePtr const) { didDownload = true; });
  SeedReadyFile(storage);
  storage.SetStartDownloadingCallback([&storage]() { storage.CancelDownloadNode(kWest); });
  storage.DownloadNode(kWest);
  DrainFileAndGui();
  TEST(!didDownload, ());
  TEST(!storage.IsDownloadInProgress(), ());
  TEST_EQUAL(storage.CountryStatusEx(kWest), Status::NotDownloaded, ());
}

UNIT_CLASS_TEST(StorageDownloadTest, RetryRestoredFileFromStartCallback)
{
  for (bool const integrityValidation : {false, true})
  {
    size_t started = 0;
    size_t downloaded = 0;
    Storage storage(CountriesJson(), std::make_unique<TestMapFilesDownloader>());
    InitStorage(storage, [&](CountryId const &, LocalFilePtr const)
    {
      ++downloaded;
      testing::StopEventLoop();
    });
    storage.SetEnabledIntegrityValidationForTesting(integrityValidation);
    SeedReadyFile(storage);
    storage.SetStartDownloadingCallback([&]()
    {
      if (++started == 1)
      {
        storage.CancelDownloadNode(kWest);
        storage.DownloadNode(kWest);
      }
    });
    storage.DownloadNode(kWest);
    TEST_EQUAL(started, 2, (integrityValidation));
    TEST_EQUAL(storage.CountryStatusEx(kWest), Status::Downloading, (integrityValidation));
    testing::RunEventLoop();
    TEST_EQUAL(downloaded, 1, (integrityValidation));
    TestDownloadedMap(storage, kWest);
    storage.DeleteNode(kWest);
  }
}

UNIT_CLASS_TEST(StorageDownloadTest, RetryRestoredFileFromInitialProgress)
{
  Storage storage(CountriesJson(), std::make_unique<TestMapFilesDownloader>());
  bool retried = false;
  size_t downloadingEvents = 0;
  InitStorage(storage, [](CountryId const &, LocalFilePtr const) {},
              [&](CountryId const & id)
  {
    if (id == kWest && storage.CountryStatusEx(id) == Status::Downloading)
      ++downloadingEvents;
  }, [&](CountryId const & id, Progress const &)
  {
    if (id != kWest || retried)
      return;
    retried = true;
    storage.CancelDownloadNode(id);
    storage.DownloadNode(id);
  });
  // Complete restored files synchronously so a stale completion would fail the replacement immediately.
  storage.SetEnabledIntegrityValidationForTesting(false);
  SeedReadyFile(storage);
  storage.DownloadNode(kWest);
  TEST(retried, ());
  TEST_EQUAL(downloadingEvents, 1, ("Only the retry should announce its start"));
  TEST_EQUAL(storage.CountryStatusEx(kWest), Status::Downloading, ());
  storage.Clear();
}

UNIT_CLASS_TEST(StorageDownloadTest, GroupProgressCountsDisputedMapOnce)
{
  auto const west = MakeLeaf(kWest, SyntheticHash(kWest));
  auto const json = R"({"id":"Countries","v":)" + strings::to_string(version::FOR_TESTING_MWM1) +
                    R"(,"g":[{"id":"Wonderland","g":[)" + west + "," + MakeLeaf(kEast, SyntheticHash(kEast)) +
                    R"(]},{"id":"Otherland","g":[)" + west + "]}]}";
  Storage storage(json, std::make_unique<TestMapFilesDownloader>());
  downloader::Progress progress;
  int64_t leafDownloaded = 0;
  InitStorage(storage, [](CountryId const &, LocalFilePtr const) {}, [](CountryId const &) {},
              [&](CountryId const & countryId, Progress const & leafProgress)
  {
    if (countryId != kWest || leafProgress.m_mwmDownloaded <= 0 || leafDownloaded != 0)
      return;
    leafDownloaded = leafProgress.m_mwmDownloaded;
    NodeAttrs attrs;
    storage.GetNodeAttrs(storage.GetRootId(), attrs);
    progress = attrs.m_downloadingProgress;
    testing::StopEventLoop();
  });
  storage.DownloadNode(storage.GetRootId());
  testing::RunEventLoop();
  storage.Clear();
  TEST_GREATER(leafDownloaded, 0, ());
  TEST_EQUAL(progress.m_bytesDownloaded, leafDownloaded, ());
  TEST_EQUAL(progress.m_bytesTotal, static_cast<int64_t>(SyntheticSize(kWest) + SyntheticSize(kEast)), ());
}

UNIT_CLASS_TEST(StorageDownloadTest, CancelFromProgressObserver)
{
  for (auto const & cancelId : {kWest, kGroup})
  {
    for (bool const retry : {false, true})
    {
      Storage storage(CountriesJson(), std::make_unique<TestMapFilesDownloader>());
      bool cancelled = false;
      InitStorage(storage, [](CountryId const &, LocalFilePtr const) {}, [](CountryId const &) {},
                  [&](CountryId const & countryId, Progress const & progress)
      {
        if (countryId != cancelId || progress.m_mwmDownloaded <= 0 || cancelled)
          return;
        cancelled = true;
        storage.CancelDownloadNode(cancelId);
        if (retry)
        {
          // A missing file keeps the replacement from adding any downloaded bytes.
          storage.SetDownloadingServersForTesting({"http://localhost:24568/not-found/"});
          storage.DownloadNode(kWest);
        }
      });
      CountriesVec notified;
      bool sawRootAfterCancellation = false;
      storage.Subscribe([](CountryId const &) {}, [&](CountryId const & countryId, Progress const & progress)
      {
        if (cancelled && countryId != cancelId)
        {
          auto const current = storage.GetDownloadingProgress(countryId);
          TEST_EQUAL(progress.m_mwmDownloaded, current.m_mwmDownloaded, (countryId, retry));
          TEST_EQUAL(progress.m_mwmTotal, current.m_mwmTotal, (countryId, retry));
        }
        if (countryId == storage.GetRootId())
        {
          if (!notified.empty() && notified.back() == cancelId)
            sawRootAfterCancellation = true;
          return;
        }
        if (progress.m_mwmDownloaded <= 0)
          return;
        TEST_GREATER(progress.m_mwmTotal, 0, (countryId, retry));
        notified.push_back(countryId);
        if (countryId == cancelId)
          testing::StopEventLoop();
      });
      storage.DownloadNode(kWest);
      testing::RunEventLoop();
      storage.Clear();
      TEST(cancelled, (cancelId, retry));
      TEST(sawRootAfterCancellation, (cancelId, retry));
      auto const expected = cancelId == kWest ? CountriesVec{kWest} : CountriesVec{kWest, kGroup};
      TEST_EQUAL(notified, expected, (cancelId, retry));
    }
  }
}

UNIT_CLASS_TEST(StorageDownloadTest, DownloadWithoutHash)
{
  auto const json = R"({"id": "Countries", "v": )" + strings::to_string(version::FOR_TESTING_MWM1) + R"(, "g": [)" +
                    MakeLeaf(kWest, {}) + "]}";
  bool didDownload = false;
  Storage storage(json, std::make_unique<TestMapFilesDownloader>());
  InitStorage(storage, [&didDownload](CountryId const &, LocalFilePtr const) { didDownload = true; });
  SeedReadyFile(storage);
  storage.DownloadNode(kWest);
  DrainFileAndGui();
  TEST(didDownload, ());
  TestDownloadedMap(storage, kWest);
}

UNIT_CLASS_TEST(StorageDownloadTest, DownloadAndDeleteGroup)
{
  Storage storage(CountriesJson(), std::make_unique<TestMapFilesDownloader>());

  size_t downloaded = 0;
  InitStorage(storage, [&downloaded](CountryId const &, LocalFilePtr const)
  {
    if (++downloaded == 2)
      testing::StopEventLoop();
  });

  storage.DownloadNode(kGroup);
  testing::RunEventLoop();

  NodeAttrs attrs;
  storage.GetNodeAttrs(kGroup, attrs);
  TEST_EQUAL(NodeStatus::OnDisk, attrs.m_status, ());
  for (auto const & leaf : {kWest, kEast})
    TestDownloadedMap(storage, leaf);

  storage.DeleteNode(kGroup);

  storage.GetNodeAttrs(kGroup, attrs);
  TEST_EQUAL(NodeStatus::NotDownloaded, attrs.m_status, ());
  for (auto const & leaf : {kWest, kEast})
  {
    TEST_EQUAL(Status::NotDownloaded, storage.CountryStatusEx(leaf), (leaf));
    TEST(!Platform::IsFileExistsByFullPath(GetFilePath(storage.GetCurrentDataVersion(), {}, leaf, MapFileType::Map)),
         (leaf));
  }
}

UNIT_CLASS_TEST(StorageDownloadTest, FailedIntegrityCheck)
{
  // Rejecting the map is logged as an error, which aborts the test binary by default.
  base::ScopedLogAbortLevelChanger const ignoreErrors(LCRITICAL);

  Storage storage(CountriesJson(), std::make_unique<TestMapFilesDownloader>());
  InitStorage(storage, [](CountryId const &, LocalFilePtr const) { TEST(false, ("Corrupted map was registered")); },
              [&storage](CountryId const & countryId)
  {
    NodeAttrs attrs;
    storage.GetNodeAttrs(countryId, attrs);
    if (attrs.m_status == NodeStatus::Error)
      testing::StopEventLoop();
  });

  storage.DownloadNode(kCorrupted);
  testing::RunEventLoop();

  // The hash is verified only after the transfer completes, so the fully downloaded file has
  // to be dropped instead of being registered as a map.
  TEST(!storage.GetLatestLocalFile(kCorrupted), ());
  TEST(!Platform::IsFileExistsByFullPath(DownloadPath(storage, kCorrupted)), ());
}
}  // namespace storage_download_tests
