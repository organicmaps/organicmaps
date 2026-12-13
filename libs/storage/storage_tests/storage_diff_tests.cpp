#include "testing/testing.hpp"

#include "storage/storage.hpp"
#include "storage/storage_tests/helpers.hpp"

#include "platform/local_country_file_utils.hpp"
#include "platform/platform.hpp"
#include "platform/platform_tests_support/writable_dir_changer.hpp"

#include "coding/blake3.hpp"
#include "coding/file_writer.hpp"

namespace storage_diff_tests
{
using namespace storage;

class HoldingDownloader : public MapFilesDownloader
{
public:
  Queue m_queue;

  QueueInterface const & GetQueue() const override { return m_queue; }
  void Remove(CountryId const & id) override { m_queue.Remove(id); }
  void Clear() override { m_queue.Clear(); }

private:
  void Download(QueuedCountry && country) override { m_queue.Append(std::move(country)); }
};

std::string Hash(std::string const & bytes)
{
  coding::Blake3 hasher;
  hasher.Update(bytes.data(), bytes.size());
  return hasher.FinalizeToBase64(coding::Blake3::kMwmHashSizeInBytes);
}

std::string Catalog(int64_t version, uint64_t size, std::string const & hash)
{
  return "{\"id\":\"Countries\",\"v\":" + std::to_string(version) +
         ",\"g\":[{\"id\":\"A\",\"s\":" + std::to_string(size) + ",\"h\":\"" + hash +
         "\"},{\"id\":\"B\",\"s\":16384}]}";
}

void Write(std::string const & path, std::string const & bytes)
{
  FileWriter writer(path);
  writer.Write(bytes.data(), bytes.size());
}

class StorageDiffTest
{
public:
  StorageDiffTest()
    : m_dir("storage-diff-tests", WritableDirChanger::SettingsDirPolicy::UseWritableDir)
    , m_downloader(std::make_unique<HoldingDownloader>())
    , m_queue(m_downloader->m_queue)
    , m_storage(Catalog(180103, m_new.size(), Hash(m_new)), std::move(m_downloader))
  {
    m_storage.Init([this](CountryId const &, LocalFilePtr const) { ++m_registered; },
                   [](CountryId const &, LocalFilePtr const) { return false; });
    m_storage.SetDownloadingServersForTesting({"http://127.0.0.1/"});
  }

  ~StorageDiffTest() { DrainFileAndGui(); }

protected:
  LocalFilePtr MakeMap(int64_t version, std::string const & bytes)
  {
    auto file = platform::PreparePlaceForCountryFiles(version, m_storage.GetCountryFile("A"));
    CHECK(file, ());
    Write(file->GetPath(MapFileType::Map), bytes);
    file->SyncWithDisk();
    return file;
  }

  void RegisterOldMap()
  {
    MakeMap(180102, m_old);
    m_storage.RegisterAllLocalMaps();
  }

  WritableDirChanger m_dir;
  Platform::ThreadRunner m_threads;
  std::string const m_old = std::string(8192, 'a');
  std::string const m_new = std::string(8192, 'b');
  std::unique_ptr<HoldingDownloader> m_downloader;
  Queue & m_queue;
  Storage m_storage;
  size_t m_registered = 0;
};

UNIT_CLASS_TEST(StorageDiffTest, UpdateSkipsFailuresAndDeleteRevokesRetry)
{
  RegisterOldMap();
  auto const b = platform::PreparePlaceForCountryFiles(180102, m_storage.GetCountryFile("B"));
  Write(b->GetPath(MapFileType::Map), m_old);
  m_storage.RegisterAllLocalMaps();
  m_storage.UpdateNode("B");
  auto failed = m_queue.GetFirstCountry();
  failed.OnStartDownloading();
  m_queue.PopFront();
  failed.OnDownloadFinished(downloader::DownloadStatus::Failed);

  Storage::UpdateInfo info;
  auto const root = m_storage.GetRootId();
  TEST(m_storage.GetUpdateInfo(root, info), ());
  m_storage.UpdateNode(root);
  TEST_EQUAL(m_storage.GetDownloadingProgress(root).m_mwmTotal, static_cast<int64_t>(info.m_totalDownloadSizeInBytes),
             ());
  TEST(!m_queue.Contains("B"), ());
  m_storage.DeleteNode("B");
  m_storage.RetryDownloadNode(root);
  TEST_EQUAL(m_storage.CountryStatusEx("B"), Status::NotDownloaded, ());
  TEST(!m_queue.Contains("B"), ());
}
}  // namespace storage_diff_tests
