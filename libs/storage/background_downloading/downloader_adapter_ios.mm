#import "storage/background_downloading/downloader_adapter_ios.h"

#import "platform/background_downloader_ios.h"

#include <cerrno>

#include "storage/downloader.hpp"

#include "platform/platform.hpp"

#include "base/assert.hpp"
#include "base/file_name_utils.hpp"
#include "base/logging.hpp"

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
  // NSURLSession can wrap ENOSPC in a generic file write error.
  for (NSError * error = self; error; error = error.userInfo[NSUnderlyingErrorKey])
    if (([error.domain isEqualToString:NSCocoaErrorDomain] && error.code == NSFileWriteOutOfSpaceError) ||
        ([error.domain isEqualToString:NSPOSIXErrorDomain] && error.code == ENOSPC))
      return downloader::DownloadStatus::NotEnoughSpace;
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
  if (!IsDownloadingAllowed())
  {
    queuedCountry.OnDownloadFinished(downloader::DownloadStatus::Failed);
    return;
  }

  auto const path = queuedCountry.GetFileDownloadPath();
  // A task of the previous session can land while the request waits for the servers list.
  if (queuedCountry.GetFileType() == MapFileType::Terrain && Platform::IsFileExistsByFullPath(path))
  {
    queuedCountry.OnDownloadFinished(downloader::DownloadStatus::Completed);
    return;
  }

  auto const countryId = queuedCountry.GetCountryId();
  auto urls = MakeUrlList(queuedCountry.GetRelativeUrl());
  // Without a task nothing would ever finish a queued item.
  if (urls.empty())
  {
    LOG(LWARNING, ("No servers for", countryId));
    queuedCountry.OnDownloadFinished(downloader::DownloadStatus::Failed);
    return;
  }
  // Get urls order from worst to best.
  std::reverse(urls.begin(), urls.end());

  // MWMStorage delivers queue and start events inline, before a task ID exists. A retry can reuse the country ID.
  auto const lifetime = m_queue.Append(queuedCountry);
  if (lifetime.expired())
    return;

  queuedCountry.OnStartDownloading();
  if (lifetime.expired())
    return;

  DownloadFromLastUrl(countryId, path, std::move(urls), lifetime);
}

void BackgroundDownloaderAdapter::DownloadFromLastUrl(CountryId const & countryId, std::string const & downloadPath,
                                                      std::vector<std::string> && urls, std::weak_ptr<int> lifetime,
                                                      bool hadTransientFailure)
{
  ASSERT(!urls.empty(), (countryId));
  auto const & queued = m_queue.GetCountryById(countryId);
  auto const space = GetPlatform().GetWritableStorageStatus(queued.GetDownloadSize());
  if (space != Platform::STORAGE_OK)
  {
    auto const country = queued;
    m_queue.Remove(countryId);
    country.OnDownloadFinished(space == Platform::NOT_ENOUGH_SPACE ? downloader::DownloadStatus::NotEnoughSpace
                                                                   : downloader::DownloadStatus::Failed);
    return;
  }

  NSURL * url = [NSURL URLWithString:@(urls.back().c_str())];
  assert(url != nil);
  urls.pop_back();

  auto onFinish =
      [this, countryId, downloadPath, urls = std::move(urls), lifetime, hadTransientFailure](NSError * error) mutable
  {
    downloader::DownloadStatus status = error ? [error toDownloaderError] : downloader::DownloadStatus::Completed;

    if (lifetime.expired())
      return;

    if (status == downloader::DownloadStatus::Failed || status == downloader::DownloadStatus::FileNotFound)
    {
      hadTransientFailure |= status == downloader::DownloadStatus::Failed;
      if (!urls.empty())
      {
        DownloadFromLastUrl(countryId, downloadPath, std::move(urls), lifetime, hadTransientFailure);
        return;
      }
      if (hadTransientFailure)
        status = downloader::DownloadStatus::Failed;
    }

    auto const country = m_queue.GetCountryById(countryId);
    m_queue.Remove(countryId);
    country.OnDownloadFinished(status);
  };

  auto onProgress = [country = queued, lifetime](int64_t totalWritten, int64_t totalExpected)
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
