#include "testing/testing.hpp"

#include "storage/map_files_downloader_with_ping.hpp"
#include "storage/storage_tests/helpers.hpp"
#include "storage/storage_tests/test_map_files_downloader.hpp"

#include "platform/local_country_file_utils.hpp"
#include "platform/mwm_version.hpp"
#include "platform/platform.hpp"
#include "platform/platform_tests_support/writable_dir_changer.hpp"

#include "base/file_name_utils.hpp"
#include "base/logging.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <utility>

#include "defines.hpp"
#include "private.h"

namespace downloader_tests
{

class DownloaderStub : public storage::MapFilesDownloaderWithPing
{
public:
  using storage::MapFilesDownloader::MakeUrlList;

  void Download(storage::QueuedCountry &&) override {}
};

class ConfiguredDownloaderStub : public DownloaderStub
{
public:
  downloader::MetaConfig GetMetaConfig() override { return m_config; }

  void LoadConfig()
  {
    EnsureMetaConfigReady([] { testing::StopEventLoop(); });
    testing::RunEventLoop();
  }

  downloader::MetaConfig m_config;
};

UNIT_TEST(NormalizeDebugMapDownloadServer)
{
  std::string normalized;

  TEST(storage::NormalizeDebugMapDownloadServer("https://example.com", normalized), ());
  TEST_EQUAL(normalized, "https://example.com/", ());

  TEST(storage::NormalizeDebugMapDownloadServer(" http://localhost:8000/maps ", normalized), ());
  TEST_EQUAL(normalized, "http://localhost:8000/maps/", ());

  TEST(!storage::NormalizeDebugMapDownloadServer("", normalized), ());
  TEST(!storage::NormalizeDebugMapDownloadServer("http:/example.com", normalized), ());
  TEST(!storage::NormalizeDebugMapDownloadServer("https:///example.com", normalized), ());
  TEST(!storage::NormalizeDebugMapDownloadServer("ftp://example.com", normalized), ());
  TEST(!storage::NormalizeDebugMapDownloadServer("https://example.com?token=1", normalized), ());
  TEST(!storage::NormalizeDebugMapDownloadServer("https://exa mple.com", normalized), ());
}

UNIT_TEST(MapFilesDownloader_DebugServerList)
{
  DownloaderStub downloader;
  downloader.SetServersList({"https://example.com/base/"});

  auto urls = downloader.MakeUrlList("maps/1/Germany.mwm");
  TEST_EQUAL(urls.size(), 1, ());
  TEST_EQUAL(urls[0], "https://example.com/base/maps/1/Germany.mwm", ());
  urls = downloader.MakeUrlList("terrain/2/N40E040.twm");
  TEST_EQUAL(urls, (storage::MapFilesDownloader::ServersList{"https://example.com/base/terrain/2/N40E040.twm"}), ());

  downloader.ResetServersList();
  TEST(downloader.MakeUrlList("maps/1/Germany.mwm").empty(), ());
  TEST(downloader.MakeUrlList("terrain/2/N40E040.twm").empty(), ());
}

UNIT_TEST(MapFilesDownloader_TerrainServers)
{
  WritableDirChanger const dir("terrain-servers", WritableDirChanger::SettingsDirPolicy::UseWritableDir);
  Platform::ThreadRunner runner;
  ConfiguredDownloaderStub downloader;
  // A grid release can reference blocks from an older terrain version.
  downloader.SetTerrainDataVersion(3);
  downloader.m_config.servers = {"https://maps.example/"};
  downloader.m_config.terrainServers = {"https://terrain1.example/", "https://terrain2.example/"};
  downloader.LoadConfig();

  TEST_EQUAL(downloader.MakeUrlList("maps/1/Germany.mwm"),
             (storage::MapFilesDownloader::ServersList{"https://maps.example/maps/1/Germany.mwm"}), ());
  TEST_EQUAL(downloader.MakeUrlList("diffs/1/0/Germany.mwmdiff"),
             (storage::MapFilesDownloader::ServersList{"https://maps.example/diffs/1/0/Germany.mwmdiff"}), ());
  TEST_EQUAL(downloader.MakeUrlList("terrain/2/N40E040.twm"),
             (storage::MapFilesDownloader::ServersList{"https://terrain1.example/terrain/2/N40E040.twm",
                                                       "https://terrain2.example/terrain/2/N40E040.twm"}),
             ());

  downloader.SetServersList({"https://debug.example/"});
  TEST_EQUAL(downloader.MakeUrlList("terrain/2/N40E040.twm"),
             (storage::MapFilesDownloader::ServersList{"https://debug.example/terrain/2/N40E040.twm"}), ());
  downloader.ResetServersList();
  downloader.LoadConfig();
  TEST_EQUAL(downloader.MakeUrlList("terrain/2/N40E040.twm").size(), 2, ());
  TEST_EQUAL(downloader.MakeUrlList("maps/1/Germany.mwm"),
             (storage::MapFilesDownloader::ServersList{"https://maps.example/maps/1/Germany.mwm"}), ());
}

UNIT_TEST(MapFilesDownloader_LegacyTerrainServers)
{
  WritableDirChanger const dir("legacy-terrain-servers", WritableDirChanger::SettingsDirPolicy::UseWritableDir);
  Platform::ThreadRunner runner;
  ConfiguredDownloaderStub downloader;
  // An older meta server without terrain mirrors: the DEFAULT_URLS_JSON ones serve the terrain.
  downloader.m_config = *downloader::ParseMetaConfig(R"({"servers":["https://maps.example/"]})");
  downloader.LoadConfig();
  TEST_EQUAL(downloader.MakeUrlList("terrain/2/N40E040.twm"),
             (storage::MapFilesDownloader::ServersList{"https://cdn-nl1.organicmaps.app/terrain/2/N40E040.twm",
                                                       "https://cdn-uk1.organicmaps.app/terrain/2/N40E040.twm",
                                                       "https://cdn.organicmaps.app/terrain/2/N40E040.twm"}),
             ());
}

// Records the start order of the requests queued before the servers were known.
class StartOrderDownloader : public ConfiguredDownloaderStub
{
public:
  void Download(storage::QueuedCountry && country) override { m_started.push_back(country.GetCountryId()); }

  void Request(storage::CountryId const & id, MapFileType type)
  {
    DownloadMapFile(storage::QueuedCountry(platform::CountryFile(id), id, type, version::FOR_TESTING_MWM1, {},
                                           std::make_shared<storage::diffs::DiffsDataSource>()));
  }

  storage::CountriesVec m_started;
};

UNIT_TEST(MapFilesDownloader_PendingMapGoesBeforeTerrain)
{
  WritableDirChanger const dir("pending-map-order", WritableDirChanger::SettingsDirPolicy::UseWritableDir);
  Platform::ThreadRunner runner;
  StartOrderDownloader downloader;
  downloader.m_config.servers = {"https://maps.example/"};
  // Nothing is in progress while the servers are unknown, so the map overtakes the first block too.
  downloader.Request("N45E008", MapFileType::Terrain);
  downloader.Request("N45E014", MapFileType::Terrain);
  downloader.Request("Germany", MapFileType::Map);
  downloader.LoadConfig();
  TEST_EQUAL(downloader.m_started, (storage::CountriesVec{"Germany", "N45E008", "N45E014"}), ());
}

UNIT_TEST(MapFilesDownloader_SortServersByPing)
{
  downloader::MetaConfig config;
  config.servers = {"https://origin.example/", "https://mirror.example/"};
  config.terrainServers = {"https://origin.example/", "https://mirror.example/"};
  // Only the mirror answers: the origin stays as the terrain fallback for the blocks the mirror lacks.
  storage::SortServersByPing(config, {"https://mirror.example/"});
  using List = downloader::MetaConfig::ServersList;
  TEST_EQUAL(config.servers, (List{"https://mirror.example/"}), ());
  TEST_EQUAL(config.terrainServers, (List{"https://mirror.example/", "https://origin.example/"}), ());

  config.servers = config.terrainServers = {"https://a.example/", "https://b.example/", "https://c.example/"};
  storage::SortServersByPing(config, {"https://c.example/", "https://a.example/"});
  TEST_EQUAL(config.servers, (List{"https://c.example/", "https://a.example/"}), ());
  TEST_EQUAL(config.terrainServers, (List{"https://c.example/", "https://a.example/", "https://b.example/"}), ());

  // Nothing answers: both pools keep their original order.
  storage::SortServersByPing(config, {});
  TEST_EQUAL(config.servers, (List{"https://c.example/", "https://a.example/"}), ());
  TEST_EQUAL(config.terrainServers, (List{"https://c.example/", "https://a.example/", "https://b.example/"}), ());
}

UNIT_TEST(GetMetaConfig)
{
  if (std::string(METASERVER_URL).empty())
    return;

  base::ScopedLogLevelChanger logLevel(base::LDEBUG);
  Platform::ThreadRunner runner;

  auto const metaConfig = DownloaderStub().GetMetaConfig();
  TEST_GREATER(metaConfig.servers.size(), 0, ());
  for (auto const & s : metaConfig.servers)
    LOG(LINFO, (s));
}

class CallbackDownloader : public storage::TestMapFilesDownloader
{
  downloader::MetaConfig GetMetaConfig() override { return {}; }
};

class HttpDownloaderTest : public storage::QueuedCountry::Subscriber
{
public:
  ~HttpDownloaderTest() override { m_downloader.Clear(); }

  void OnCountryInQueue(storage::QueuedCountry const & country) override
  {
    if (m_onQueue)
      m_onQueue(country);
  }
  void OnStartDownloading(storage::QueuedCountry const & country) override
  {
    if (m_onStart)
      m_onStart(country);
  }
  void OnDownloadProgress(storage::QueuedCountry const &, downloader::Progress const &) override {}
  void OnDownloadFinished(storage::QueuedCountry const & country, downloader::DownloadStatus status) override
  {
    if (m_onFinish)
    {
      m_onFinish(country, status);
      return;
    }
    TEST_EQUAL(status, downloader::DownloadStatus::Failed, ());
    ++m_failures;
  }

protected:
  void Enqueue(storage::CountryId const & id, int64_t version = version::FOR_TESTING_MWM1)
  {
    TEST(!platform::PrepareDirToDownloadCountry(version, {}).empty(), ());
    storage::QueuedCountry country(platform::CountryFile(id, 1, {}), id, MapFileType::Map, version, {},
                                   std::make_shared<storage::diffs::DiffsDataSource>());
    country.Subscribe(*this);
    m_downloader.DownloadMapFile(std::move(country));
  }

  std::string DownloadingPath(storage::CountryId const & id, int64_t version = version::FOR_TESTING_MWM1) const
  {
    return platform::GetFileDownloadPath(version, id, MapFileType::Map) + DOWNLOADING_FILE_EXTENSION;
  }

  // StringStorage caches its path, so settings must stay in CTest's stable directory.
  WritableDirChanger const m_dir{"http-downloader-tests"};
  Platform::ThreadRunner m_threads;
  CallbackDownloader m_downloader;
  std::function<void(storage::QueuedCountry const &)> m_onStart;
  std::function<void(storage::QueuedCountry const &)> m_onQueue;
  std::function<void(storage::QueuedCountry const &, downloader::DownloadStatus)> m_onFinish;
  size_t m_failures = 0;
};

UNIT_CLASS_TEST(HttpDownloaderTest, CancelFromStartCallback)
{
  for (bool const clear : {false, true})
  {
    m_onStart = [&](storage::QueuedCountry const & country)
    {
      auto const id = country.GetCountryId();
      if (clear)
        m_downloader.Clear();
      else
        m_downloader.Remove(id);
    };
    Enqueue("Wonderland_West");
    TEST(m_downloader.GetQueue().IsEmpty(), (clear));
    TEST(!Platform::IsFileExistsByFullPath(DownloadingPath("Wonderland_West")), (clear));
  }
}

UNIT_CLASS_TEST(HttpDownloaderTest, ReplaceFromStartCallback)
{
  for (bool const failReplacement : {false, true})
  {
    int64_t const newVersion = version::FOR_TESTING_MWM1 + (failReplacement ? 2 : 1);
    size_t starts = 0;
    m_onStart = [&](storage::QueuedCountry const & country)
    {
      if (++starts == 1)
      {
        auto const id = country.GetCountryId();
        m_downloader.Remove(id);
        Enqueue(id, newVersion);
      }
      else if (failReplacement)
      {
        // Force request creation to fail: the old attempt must still stay cancelled.
        TEST_EQUAL(Platform::RmDir(base::GetDirectory(country.GetFileDownloadPath())), Platform::ERR_OK, ());
      }
    };
    Enqueue("Wonderland_West");
    TEST_EQUAL(starts, 2, (failReplacement));
    TEST_EQUAL(m_downloader.GetQueue().Count() + m_failures, 1, (failReplacement));
    TEST(!Platform::IsFileExistsByFullPath(DownloadingPath("Wonderland_West")), (failReplacement));
    TEST_EQUAL(Platform::IsFileExistsByFullPath(DownloadingPath("Wonderland_West", newVersion)), !failReplacement,
               (failReplacement));
    m_downloader.Clear();
  }
}

UNIT_CLASS_TEST(HttpDownloaderTest, AdvanceQueueFromStartCallback)
{
  size_t starts = 0;
  m_onStart = [&](storage::QueuedCountry const & country)
  {
    if (++starts == 1)
    {
      auto const id = country.GetCountryId();
      Enqueue("Wonderland_East");
      m_downloader.Remove(id);
    }
  };
  Enqueue("Wonderland_West");
  TEST_EQUAL(starts, 2, ());
  TEST_EQUAL(m_downloader.GetQueue().Count(), 1, ());
  TEST(m_downloader.GetQueue().Contains("Wonderland_East"), ());
  TEST(!Platform::IsFileExistsByFullPath(DownloadingPath("Wonderland_West")), ());
  TEST(Platform::IsFileExistsByFullPath(DownloadingPath("Wonderland_East")), ());
}

UNIT_CLASS_TEST(HttpDownloaderTest, RemoveQueuedCountryFromStartCallback)
{
  size_t starts = 0;
  m_onStart = [&](storage::QueuedCountry const &)
  {
    if (++starts == 1)
    {
      Enqueue("Wonderland_East");
      m_downloader.Remove("Wonderland_East");
    }
  };
  Enqueue("Wonderland_West");
  TEST_EQUAL(starts, 1, ());
  TEST_EQUAL(m_downloader.GetQueue().Count(), 1, ());
  TEST(m_downloader.GetQueue().Contains("Wonderland_West"), ());
  TEST(Platform::IsFileExistsByFullPath(DownloadingPath("Wonderland_West")), ());
  TEST(!Platform::IsFileExistsByFullPath(DownloadingPath("Wonderland_East")), ());
}

UNIT_CLASS_TEST(HttpDownloaderTest, ReplaceFromQueueCallback)
{
  for (bool const clear : {false, true})
  {
    size_t starts = 0;
    bool replaced = false;
    auto const dataVersion = version::FOR_TESTING_MWM1 + (clear ? 1 : 0);
    m_onStart = [&](storage::QueuedCountry const &) { ++starts; };
    m_onQueue = [&](storage::QueuedCountry const & country)
    {
      if (replaced)
        return;
      replaced = true;
      if (clear)
        m_downloader.Clear();
      else
        m_downloader.Remove(country.GetCountryId());
      Enqueue(country.GetCountryId(), dataVersion);
    };
    Enqueue("Wonderland_West", dataVersion);
    TEST(replaced, (clear));
    TEST_EQUAL(starts, 1, (clear));
    TEST_EQUAL(m_downloader.GetQueue().Count(), 1, (clear));
    TEST(m_downloader.GetQueue().Contains("Wonderland_West"), (clear));
    m_downloader.Clear();
  }
}

UNIT_CLASS_TEST(HttpDownloaderTest, ClearWhileReceivingServerList)
{
  m_downloader.ResetServersList();
  Enqueue("Wonderland_West");
  Enqueue("Wonderland_East");
  size_t notifications = 0;
  m_onQueue = [&](storage::QueuedCountry const & country)
  {
    ++notifications;
    m_downloader.Clear();
    TEST_EQUAL(country.GetCountryId(), "Wonderland_West", ());
  };
  m_downloader.SetServersList({"http://localhost:24568/unit_tests/"});
  std::promise<void> networkIdle;
  TEST(GetPlatform().RunTask(Platform::Thread::Network, [&]() { networkIdle.set_value(); }).m_isSuccess, ());
  networkIdle.get_future().wait();
  TEST_EQUAL(notifications, 1, ());
  TEST(m_downloader.GetQueue().IsEmpty(), ());
}

UNIT_CLASS_TEST(HttpDownloaderTest, AdvanceAfterFileOpenFailures)
{
  storage::CountriesVec started;
  storage::CountriesVec finished;
  m_onStart = [&](storage::QueuedCountry const & country)
  {
    started.push_back(country.GetCountryId());
    if (country.GetCountryId() == "Wonderland_East")
    {
      testing::StopEventLoop();
      return;
    }
    if (country.GetCountryId() != "Wonderland_West")
      return;
    // Lose the download directory for two queued maps. The next version is still writable.
    Enqueue("Uruguay");
    Enqueue("Wonderland_East", version::FOR_TESTING_MWM1 + 1);
    TEST_EQUAL(Platform::RmDir(base::GetDirectory(country.GetFileDownloadPath())), Platform::ERR_OK, ());
  };
  m_onFinish = [&](storage::QueuedCountry const & country, downloader::DownloadStatus status)
  {
    TEST_EQUAL(status, downloader::DownloadStatus::Failed, ());
    finished.push_back(country.GetCountryId());
  };
  Enqueue("Wonderland_West");
  storage::RunEventLoopOrFail();
  TEST_EQUAL(started, (storage::CountriesVec{"Wonderland_West", "Uruguay", "Wonderland_East"}), ());
  TEST_EQUAL(finished, (storage::CountriesVec{"Wonderland_West", "Uruguay"}), ());
  TEST_EQUAL(m_downloader.GetQueue().Count(), 1, ());
  TEST(m_downloader.GetQueue().Contains("Wonderland_East"), ());
  TEST(Platform::IsFileExistsByFullPath(DownloadingPath("Wonderland_East", version::FOR_TESTING_MWM1 + 1)), ());
}

UNIT_CLASS_TEST(HttpDownloaderTest, RetryFromFileOpenFailure)
{
  size_t failures = 0;
  m_onStart = [](storage::QueuedCountry const & country)
  { TEST_EQUAL(Platform::RmDir(base::GetDirectory(country.GetFileDownloadPath())), Platform::ERR_OK, ()); };
  m_onFinish = [&](storage::QueuedCountry const & country, downloader::DownloadStatus status)
  {
    TEST_EQUAL(status, downloader::DownloadStatus::Failed, ());
    if (++failures == 1)
    {
      Enqueue(country.GetCountryId());
      TEST_EQUAL(failures, 1, ("Retry must wait for this failure callback to return"));
    }
    else
      testing::StopEventLoop();
  };
  Enqueue("Wonderland_West");
  storage::RunEventLoopOrFail();
  TEST_EQUAL(failures, 2, ());
  TEST(m_downloader.GetQueue().IsEmpty(), ());
}

UNIT_CLASS_TEST(HttpDownloaderTest, EnqueueFromFinishCallback)
{
  size_t starts = 0;
  m_onStart = [&](storage::QueuedCountry const & country)
  {
    if (country.GetCountryId() == "Wonderland_East")
      ++starts;
  };
  m_onFinish = [&](storage::QueuedCountry const & country, downloader::DownloadStatus status)
  {
    if (country.GetCountryId() == "Wonderland_East")
      return;
    TEST_EQUAL(country.GetCountryId(), "Uruguay", ());
    TEST_EQUAL(status, downloader::DownloadStatus::FileNotFound, ());
    Enqueue("Wonderland_East");
    TEST_EQUAL(country.GetCountryId(), "Uruguay", ());
    testing::StopEventLoop();
  };
  Enqueue("Uruguay", 1234);
  testing::RunEventLoop();
  TEST_EQUAL(starts, 1, ());
}
}  // namespace downloader_tests
