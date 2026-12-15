#include "platform/http_request.hpp"

#include "platform/chunks_download_strategy.hpp"
#include "platform/gui_thread.hpp"
#include "platform/http_client.hpp"
#include "platform/platform.hpp"

#include "coding/file_writer.hpp"
#include "coding/internal/file_data.hpp"

#include "base/logging.hpp"
#include "base/thread_checker.hpp"

#include <algorithm>
#include <list>
#include <memory>
#include <utility>

#include "defines.hpp"

namespace downloader
{
using std::string;

namespace non_http_error_code
{
string DebugPrint(long errorCode)
{
  switch (errorCode)
  {
  case kIOException: return "IO exception";
  case kWriteException: return "Write exception";
  case kInconsistentFileSize: return "Inconsistent file size";
  case kNonHttpResponse: return "Non-http response";
  case kInvalidURL: return "Invalid URL";
  case kCancelled: return "Cancelled";
  default: return std::to_string(errorCode);
  }
}
}  // namespace non_http_error_code

////////////////////////////////////////////////////////////////////////////////////////////////
/// Downloads file using chunked strategy, backed by HttpClient async API.
/// Each chunk is streamed directly to disk via SetReceivedFileSegment — the chunk body
/// is never materialized in RAM on the transport side, so Android's Large Object Space
/// is not churned by per-chunk 512 KB byte[] allocations.
class FileHttpRequest final : public HttpRequest
{
  ChunksDownloadStrategy m_strategy;

  struct ChunkInfo
  {
    platform::HttpClient::RequestHandle m_handle;
    int64_t m_begRange;
  };
  std::list<ChunkInfo> m_chunks;

  // A running GUI task keeps the callbacks alive. Destroying the request detaches it immediately.
  struct Callbacks
  {
    FileHttpRequest * m_request;
    Callback m_onFinish;
    Callback m_onProgress;

    [[nodiscard]] bool NotifyProgress() const
    {
      if (m_onProgress)
        m_onProgress(*m_request);
      return m_request != nullptr;
    }
  };
  std::shared_ptr<Callbacks> const m_callbacks;
  string m_filePath;
  string m_downloadingPath;  // m_filePath + DOWNLOADING_FILE_EXTENSION, cached.
  bool m_hadNon404Failure = false;
  size_t m_goodChunksCount = 0;
  bool m_doCleanOnCancel;

#ifdef DEBUG
  ThreadChecker m_threadChecker;
#endif

  static auto PostToGui(std::weak_ptr<Callbacks> const & weak, auto task)
  {
    return platform::GuiThread().Push([weak, task]
    {
      auto const callbacks = weak.lock();
      if (!callbacks || !callbacks->m_request)
        return;
      ASSERT(callbacks->m_request->m_threadChecker.CalledOnOriginalThread(), ());
      task(*callbacks->m_request);
    });
  }

  ChunksDownloadStrategy::ResultT StartChunks()
  {
    string url;
    std::pair<int64_t, int64_t> range;
    ChunksDownloadStrategy::ResultT result;
    while ((result = m_strategy.NextChunk(url, range)) == ChunksDownloadStrategy::ENextChunk)
    {
      auto const [begRange, endRange] = range;

      platform::HttpClient client(url);
      client.SetRange(begRange, endRange);
      // The transport validates HTTP 206 and Content-Range before writing the segment.
      client.SetReceivedFileSegment({m_downloadingPath, begRange, endRange - begRange + 1, m_progress.m_bytesTotal});

      auto handle = client.RunHttpRequestAsync(
          [weak = std::weak_ptr(m_callbacks), range](platform::HttpClient::Result const & result)
      {
        if (weak.expired())
          return;
        PostToGui(weak, [range, success = result.m_success, code = result.m_errorCode](FileHttpRequest & request)
        { request.OnChunkFinished(range, success, code); });
      });

      m_chunks.push_back({std::move(handle), begRange});
    }
    return result;
  }

  void RemoveChunkByKey(int64_t begRange)
  {
    auto it = std::find_if(m_chunks.begin(), m_chunks.end(),
                           [begRange](ChunkInfo const & c) { return c.m_begRange == begRange; });
    if (it != m_chunks.end())
      m_chunks.erase(it);
  }

  void OnChunkFinished(std::pair<int64_t, int64_t> const & range, bool success, int errorCode)
  {
    ASSERT_GREATER(m_callbacks.use_count(), 1, ("The GUI task must retain the callbacks"));
    bool const isChunkOk = success && errorCode == 206;
    m_strategy.ChunkFinished(isChunkOk, range);
    RemoveChunkByKey(range.first);

    if (isChunkOk)
    {
      m_progress.m_bytesDownloaded += range.second - range.first + 1;
      if (!m_callbacks->NotifyProgress())
        return;
    }
    else
    {
      auto const message = non_http_error_code::DebugPrint(errorCode);
      LOG(LWARNING, (m_filePath, "HttpRequest error:", message));
      // Short reads can be network failures. Only unanimous 404s establish absence.
      m_hadNon404Failure |= errorCode != 404;
    }

    auto const result = StartChunks();
    if (result == ChunksDownloadStrategy::EDownloadSucceeded)
      FinishDownloading(DownloadStatus::Completed);
    else if (result == ChunksDownloadStrategy::EDownloadFailed)
      FinishDownloading(m_hadNon404Failure ? DownloadStatus::Failed : DownloadStatus::FileNotFound);
    else if (isChunkOk && ++m_goodChunksCount % kPeriodicResumeSaveInterval == 0)
      SaveResumeChunks();
  }

  void FinishDownloading(DownloadStatus status)
  {
    ASSERT_GREATER(m_callbacks.use_count(), 1, ("The GUI task must retain the callbacks"));
    m_status = status;
    if (status == DownloadStatus::Completed)
    {
      Platform::RemoveFileIfExists(m_filePath + RESUME_FILE_EXTENSION);
      Platform::RemoveFileIfExists(m_filePath);
      base::RenameFileX(m_downloadingPath, m_filePath);
    }
    else
      SaveResumeChunks();

    m_callbacks->m_onFinish(*this);
  }

  void CompleteLater(DownloadStatus status)
  {
    // Complete after the caller has taken ownership, like the transport callbacks.
    auto const posted =
        PostToGui(m_callbacks, [status](FileHttpRequest & request) { request.FinishDownloading(status); });
    CHECK(posted.m_isSuccess, (m_filePath));
  }

  void SaveResumeChunks()
  {
    // No writer flush needed — each chunk's transport closes its own file handle
    // before the completion callback fires. Completed chunks are durable on disk
    // (modulo kernel buffer flushing, same as the historical FileWriter::Flush() path).
    m_strategy.SaveChunks(m_progress.m_bytesTotal, m_filePath + RESUME_FILE_EXTENSION);
  }

public:
  FileHttpRequest(std::vector<string> const & urls, string const & filePath, int64_t fileSize, Callback && onFinish,
                  Callback && onProgress, int64_t chunkSize, bool doCleanOnCancel)
    : m_strategy(urls)
    , m_callbacks(std::make_shared<Callbacks>(this, std::move(onFinish), std::move(onProgress)))
    , m_filePath(filePath)
    , m_downloadingPath(filePath + DOWNLOADING_FILE_EXTENSION)
    , m_doCleanOnCancel(doCleanOnCancel)
  {
    // Load resume downloading information.
    m_progress.m_bytesDownloaded = m_strategy.LoadOrInitChunks(m_filePath + RESUME_FILE_EXTENSION, fileSize, chunkSize);
    m_progress.m_bytesTotal = fileSize;

    FileWriter::Op openMode = FileWriter::OP_WRITE_TRUNCATE;
    if (m_progress.m_bytesDownloaded != 0)
    {
      uint64_t size = 0;
      // The file must exist and be large enough to cover all completed chunks.
      if (base::GetFileSize(m_downloadingPath, size) && size <= static_cast<uint64_t>(fileSize) &&
          static_cast<int64_t>(size) >= m_strategy.RequiredFileSize())
      {
        openMode = FileWriter::OP_WRITE_EXISTING;
        LOG(LINFO, ("Resuming download of", m_filePath, "from", m_progress.m_bytesDownloaded, "of", fileSize, "bytes"));
      }
      else
      {
        LOG(LWARNING, ("Restarting download: file size", size,
                       "doesn't match resume state, required >=", m_strategy.RequiredFileSize()));
        m_progress.m_bytesDownloaded = 0;
        m_strategy.InitChunks(fileSize, chunkSize);
      }
    }

    // Completed chunks are already on disk. Check actual free space before starting the next transfer.
    auto const space = GetPlatform().GetWritableStorageStatus(fileSize - m_progress.m_bytesDownloaded);
    if (space != Platform::STORAGE_OK)
    {
      CompleteLater(space == Platform::NOT_ENOUGH_SPACE ? DownloadStatus::NotEnoughSpace : DownloadStatus::Failed);
      return;
    }

    // Create/validate the .downloading file, then close it immediately. Each chunk's
    // transport opens its own random-access handle at the chunk's begin offset.
    {
      FileWriter writer(m_downloadingPath, openMode);
    }
    Platform::DisableBackupForFile(m_downloadingPath);
    auto const result = StartChunks();
    if (result == ChunksDownloadStrategy::EDownloadFailed)
      CompleteLater(DownloadStatus::Failed);
    else if (result == ChunksDownloadStrategy::EDownloadSucceeded)
      CompleteLater(DownloadStatus::Completed);
  }

  ~FileHttpRequest() override
  {
    ASSERT(m_threadChecker.CalledOnOriginalThread(), ());
    m_callbacks->m_request = nullptr;

    for (auto & chunk : m_chunks)
      chunk.m_handle.Cancel();

    if (m_status == DownloadStatus::InProgress)
    {
      if (m_doCleanOnCancel)
      {
        // Delete temp files synchronously. Any still-in-flight transport writes will land
        // on the unlinked inode (POSIX: data goes to limbo, inode reclaimed when last fd
        // closes) or fail silently (Windows) — either way, no interaction with a potential
        // new download that reuses the same path. A deferred-cleanup scheme here would
        // introduce a cancel+retry race where the cleanup deletes the NEW download's file.
        Platform::RemoveFileIfExists(m_downloadingPath);
        Platform::RemoveFileIfExists(m_filePath + RESUME_FILE_EXTENSION);
      }
      else
      {
        // Periodic SaveResumeChunks() runs only every kPeriodicResumeSaveInterval-th completed
        // chunk, so .resume may lag the .downloading file by up to N-1 chunks. Flush now so
        // those chunks aren't re-downloaded on next launch.
        LOG(LINFO, ("Preserving partial download for", m_filePath, "at", m_progress.m_bytesDownloaded, "of",
                    m_progress.m_bytesTotal, "bytes"));
        SaveResumeChunks();
      }
    }
  }

  string const & GetFilePath() const override { return m_filePath; }
};

//////////////////////////////////////////////////////////////////////////////////////////////////////////
HttpRequest * HttpRequest::GetFile(std::vector<string> const & urls, string const & filePath, int64_t fileSize,
                                   Callback && onFinish, Callback && onProgress, bool doCleanOnCancel,
                                   int64_t chunkSize)
{
  try
  {
    return new FileHttpRequest(urls, filePath, fileSize, std::move(onFinish), std::move(onProgress), chunkSize,
                               doCleanOnCancel);
  }
  catch (FileWriter::Exception const & e)
  {
    LOG(LWARNING, ("Can't create file", filePath, "with size", fileSize, e.Msg()));
  }
  return nullptr;
}
}  // namespace downloader
