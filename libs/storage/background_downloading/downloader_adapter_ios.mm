#import "storage/background_downloading/downloader_adapter_ios.h"

#import "platform/background_downloader_ios.h"

#include "storage/downloader.hpp"

#include "platform/platform.hpp"

#include "base/assert.hpp"
#include "base/file_name_utils.hpp"
#include "base/logging.hpp"

#include <algorithm>
#include <memory>
#include <utility>

@interface NSError (ToDownloaderError)

- (downloader::DownloadStatus)toDownloaderError;

@end

@implementation NSError (ToDownloaderError)

- (downloader::DownloadStatus)toDownloaderError
{
  if (([self.domain isEqualToString:NSURLErrorDomain] && self.code == NSURLErrorFileDoesNotExist) ||
      ([self.domain isEqualToString:BackgroundDownloaderHttpErrorDomain] && self.code == 404))
    return downloader::DownloadStatus::FileNotFound;
  return downloader::DownloadStatus::Failed;
}

@end

namespace storage
{

void BackgroundDownloaderAdapter::Remove(CountryId const & countryId)
{
  MapFilesDownloader::Remove(countryId);

  if (!m_queue.Contains(countryId))
    return;

  BackgroundDownloader * downloader = [BackgroundDownloader sharedBackgroundMapDownloader];
  auto const taskIdentifier = m_queue.GetTaskInfoForCountryId(countryId);
  if (taskIdentifier)
    [downloader cancelTaskWithIdentifier:*taskIdentifier];
  m_queue.Remove(countryId);
}

void BackgroundDownloaderAdapter::Clear()
{
  MapFilesDownloader::Clear();

  BackgroundDownloader * downloader = [BackgroundDownloader sharedBackgroundMapDownloader];
  [downloader clear];
  m_queue.Clear();
}

QueueInterface const & BackgroundDownloaderAdapter::GetQueue() const
{
  if (m_queue.IsEmpty())
    return MapFilesDownloader::GetQueue();

  return m_queue;
}

void BackgroundDownloaderAdapter::Download(QueuedCountry && queuedCountry)
{
  auto const path = queuedCountry.GetFileDownloadPath();
  auto const countryId = queuedCountry.GetCountryId();
  // A restored task can land while we wait for mirrors. Reusing its file needs no network permission.
  bool const ready = Platform::IsFileExistsByFullPath(path);
  std::vector<std::string> urls;
  if (!ready)
  {
    if (!IsDownloadingAllowed())
    {
      queuedCountry.OnDownloadFinished(downloader::DownloadStatus::Failed);
      return;
    }
    urls = MakeUrlList(queuedCountry.GetRelativeUrl());
    if (urls.empty())
    {
      LOG(LWARNING, ("No servers for", countryId));
      queuedCountry.OnDownloadFinished(downloader::DownloadStatus::Failed);
      return;
    }
    // Ping order can change after relaunch. Keep a partial transfer only if its mirror is still allowed.
    std::reverse(urls.begin(), urls.end());
    NSURL * restored = [[BackgroundDownloader sharedBackgroundMapDownloader] restoredURLForFilePath:@(path.c_str())];
    if (restored)
    {
      auto const it = std::find(urls.begin(), urls.end(), restored.absoluteString.UTF8String);
      if (it != urls.end())
        std::rotate(it, it + 1, urls.end());
    }
  }

  // Storage needs a start event even for a ready map. Both callbacks can synchronously
  // cancel this attempt and enqueue the same country again.
  auto const lifetime = m_queue.Append(queuedCountry);
  if (lifetime.expired())
    return;
  queuedCountry.OnStartDownloading();
  if (lifetime.expired())
    return;
  if (ready)
  {
    m_queue.Remove(countryId);
    queuedCountry.OnDownloadFinished(downloader::DownloadStatus::Completed);
    return;
  }
  DownloadFromLastUrl(countryId, path, std::move(urls), lifetime);
}

void BackgroundDownloaderAdapter::DownloadFromLastUrl(CountryId const & countryId, std::string const & downloadPath,
                                                      std::vector<std::string> && urls, std::weak_ptr<int> lifetime)
{
  if (urls.empty())
    return;

  NSURL * url = [NSURL URLWithString:@(urls.back().c_str())];
  assert(url != nil);
  urls.pop_back();

  auto onFinish = [this, countryId, downloadPath, urls = std::move(urls), lifetime](NSError * error) mutable
  {
    downloader::DownloadStatus status = error ? [error toDownloaderError] : downloader::DownloadStatus::Completed;

    if (lifetime.expired())
      return;

    if ((status == downloader::DownloadStatus::Failed || status == downloader::DownloadStatus::FileNotFound) &&
        !urls.empty())
    {
      DownloadFromLastUrl(countryId, downloadPath, std::move(urls), lifetime);
    }
    else
    {
      auto const country = m_queue.GetCountryById(countryId);
      m_queue.Remove(countryId);
      country.OnDownloadFinished(status);
    }
  };

  auto onProgress = [country = m_queue.GetCountryById(countryId), lifetime](int64_t totalWritten, int64_t totalExpected)
  {
    if (!lifetime.expired())
      country.OnDownloadProgress({totalWritten, totalExpected});
  };

  BackgroundDownloader * downloader = [BackgroundDownloader sharedBackgroundMapDownloader];
  NSUInteger taskId = [downloader downloadWithUrl:url
                                         filePath:@(downloadPath.c_str())
                                       completion:onFinish
                                         progress:onProgress];

  m_queue.SetTaskInfoForCountryId(countryId, taskId);
}

std::unique_ptr<MapFilesDownloader> GetDownloader()
{
  return std::make_unique<BackgroundDownloaderAdapter>();
}

}  // namespace storage
