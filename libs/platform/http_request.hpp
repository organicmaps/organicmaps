#pragma once

#include "platform/downloader_defines.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace downloader
{
namespace non_http_error_code
{
auto constexpr kIOException = -1;
auto constexpr kWriteException = -2;
auto constexpr kInconsistentFileSize = -3;
auto constexpr kNonHttpResponse = -4;
auto constexpr kInvalidURL = -5;
auto constexpr kCancelled = -6;
}  // namespace non_http_error_code

/// .resume is flushed every Nth completed chunk; a hard crash can lose at most N-1.
inline constexpr size_t kPeriodicResumeSaveInterval = 10;

/// Create and destroy requests on the GUI thread. Deleting an active request cancels it.
class HttpRequest
{
public:
  using Callback = std::function<void(HttpRequest & request)>;

protected:
  DownloadStatus m_status = DownloadStatus::InProgress;
  Progress m_progress = Progress::Unknown();

  HttpRequest() = default;

public:
  virtual ~HttpRequest() = default;

  DownloadStatus GetStatus() const { return m_status; }
  Progress const & GetProgress() const { return m_progress; }
  /// File path where downloaded data is written.
  virtual std::string const & GetFilePath() const = 0;

  /// Download file to filePath.
  /// Both callbacks run on the GUI thread and may destroy the request.
  /// @param[in]  fileSize  Correct file size (needed for resuming and reserving).
  static HttpRequest * GetFile(std::vector<std::string> const & urls, std::string const & filePath, int64_t fileSize,
                               Callback && onFinish, Callback && onProgress = Callback(), bool doCleanOnCancel = true,
                               int64_t chunkSize = 512 * 1024);
};
}  // namespace downloader
