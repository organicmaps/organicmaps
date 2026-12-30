#include "storage/http_map_files_downloader.hpp"

#include "storage/downloader.hpp"

#include "platform/downloader_defines.hpp"

#include "base/scope_guard.hpp"

#include <functional>

namespace storage
{
HttpMapFilesDownloader::~HttpMapFilesDownloader()
{
  CHECK_THREAD_CHECKER(m_checker, ());
}

void HttpMapFilesDownloader::Download(QueuedCountry && queuedCountry)
{
  CHECK_THREAD_CHECKER(m_checker, ());

  bool const wasEmpty = m_queue.IsEmpty();
  m_queue.Append(std::move(queuedCountry));

  if (wasEmpty)
    ProcessQueue();
}

void HttpMapFilesDownloader::ProcessQueue()
{
  CHECK_THREAD_CHECKER(m_checker, ());

  // A start or failure callback can change the queue. Let the outer loop handle the new front.
  if (m_processingQueue || m_request)
    return;
  m_processingQueue = true;
  SCOPE_GUARD(reset, [this] { m_processingQueue = false; });

  while (!m_queue.IsEmpty())
  {
    auto const queuedCountry = m_queue.GetFirstCountry();
    if (IsDownloadingAllowed())
    {
      auto const generation = m_downloadGeneration;
      queuedCountry.OnStartDownloading();
      // The same country may have been cancelled and queued again.
      if (generation != m_downloadGeneration)
        continue;

      using namespace std::placeholders;
      // Preserve partial files on shutdown. Storage removes them on explicit cancellation.
      m_request.reset(downloader::HttpRequest::GetFile(
          MakeUrlList(queuedCountry.GetRelativeUrl()), queuedCountry.GetFileDownloadPath(),
          queuedCountry.GetDownloadSize(),
          std::bind(&HttpMapFilesDownloader::OnMapFileDownloaded, this, queuedCountry, _1),
          std::bind(&HttpMapFilesDownloader::OnMapFileDownloadingProgress, this, queuedCountry, _1),
          false /* doCleanOnCancel */));
      if (m_request)
        return;
    }

    m_queue.PopFront();
    queuedCountry.OnDownloadFinished(downloader::DownloadStatus::Failed);
  }
}

void HttpMapFilesDownloader::Remove(CountryId const & id)
{
  CHECK_THREAD_CHECKER(m_checker, ());

  MapFilesDownloader::Remove(id);

  if (!m_queue.IsEmpty() && m_queue.GetFirstId() == id)
  {
    ++m_downloadGeneration;
    m_request.reset();
    m_queue.PopFront();
    ProcessQueue();
  }
  else
    m_queue.Remove(id);
}

void HttpMapFilesDownloader::Clear()
{
  CHECK_THREAD_CHECKER(m_checker, ());

  ++m_downloadGeneration;
  MapFilesDownloader::Clear();

  m_request.reset();
  m_queue.Clear();
}

QueueInterface const & HttpMapFilesDownloader::GetQueue() const
{
  CHECK_THREAD_CHECKER(m_checker, ());

  if (m_queue.IsEmpty())
    return MapFilesDownloader::GetQueue();

  return m_queue;
}

void HttpMapFilesDownloader::OnMapFileDownloaded(QueuedCountry const & queuedCountry, downloader::HttpRequest & request)
{
  CHECK_THREAD_CHECKER(m_checker, ());
  ASSERT_EQUAL(m_request.get(), &request, (queuedCountry.GetCountryId()));

  auto const status = request.GetStatus();
  m_queue.PopFront();
  m_request.reset();
  queuedCountry.OnDownloadFinished(status);

  ProcessQueue();
}

void HttpMapFilesDownloader::OnMapFileDownloadingProgress(QueuedCountry const & queuedCountry,
                                                          downloader::HttpRequest & request)
{
  CHECK_THREAD_CHECKER(m_checker, ());
  ASSERT_EQUAL(m_request.get(), &request, (queuedCountry.GetCountryId()));

  // An Android SDK StorageCallback can call MapManager.cancel() during onProgress().
  auto const progress = request.GetProgress();
  queuedCountry.OnDownloadProgress(progress);
}

std::unique_ptr<MapFilesDownloader> GetDownloader()
{
  return std::make_unique<HttpMapFilesDownloader>();
}
}  // namespace storage
