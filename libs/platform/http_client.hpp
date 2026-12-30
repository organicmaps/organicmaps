/*******************************************************************************
The MIT License (MIT)

Copyright (c) 2015 Alexander Borsuk <me@alex.bio> from Minsk, Belarus

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*******************************************************************************/
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace platform
{
class HttpClient
{
public:
  static auto constexpr kNoError = -1;
  static auto constexpr kWriteException = -2;
  static auto constexpr kInconsistentFileSize = -3;
  static auto constexpr kCancelled = -6;
  // A status line arrived, but transport or content processing did not complete.
  static auto constexpr kIncompleteResponse = -7;

  using Headers = std::unordered_map<std::string, std::string>;

  // Self-contained result delivered asynchronously. Copyable and moveable.
  struct Result
  {
    bool m_success = false;
    int m_errorCode = kNoError;
    std::string m_urlReceived;
    std::string m_serverResponse;
    Headers m_headers;
  };

  // Sink config for streaming a ranged response into an existing file at a specific offset.
  // Used by the chunked downloader to write each chunk directly to disk without accumulating
  // the body in memory. Transport validates 206 Partial Content and Content-Range before
  // writing any bytes; mismatch yields kInconsistentFileSize.
  struct ReceivedFileSegment
  {
    std::string m_path;
    int64_t m_offset = 0;
    int64_t m_expectedBytes = 0;
    int64_t m_expectedTotalBytes = -1;  // -1 means do not validate the total file size.
  };

  struct ReceivedFileSegmentValidation
  {
    bool m_ok = false;
    int m_errorCode = kNoError;
  };

  using CompletionHandler = std::function<void(Result)>;
  using ProgressHandler = std::function<void(int64_t bytesTransferred, int64_t totalBytes)>;
  // Streaming data handler. Returns false to abort the request.
  using DataHandler = std::function<bool(void const * buffer, size_t size)>;
  using CancelChecker = std::function<bool()>;
  using SuccessChecker = std::function<bool(HttpClient const & request)>;

  // Cancellation handle. Copyable, thread-safe.
  class RequestHandle
  {
  public:
    RequestHandle() = default;
    void Cancel();
    bool IsCancelled() const;
    // Returns a lightweight cancel-checker bound to this handle via weak_ptr.
    CancelChecker MakeCancelChecker() const;

  private:
    friend class HttpClient;

    struct Impl
    {
      std::atomic<bool> m_cancelled{false};
      std::function<void()> m_platformCancel;
      std::mutex m_mu;
    };

    std::shared_ptr<Impl> m_impl;
  };

  HttpClient() = default;
  explicit HttpClient(std::string const & url);

  HttpClient(HttpClient const &) = delete;
  HttpClient & operator=(HttpClient const &) = delete;
  HttpClient(HttpClient &&) = default;
  HttpClient & operator=(HttpClient &&) = default;

  // Asynchronous (non-blocking) request. Copies all config internally, so HttpClient
  // can be destroyed immediately after this call returns.
  // CompletionHandler is called on a transport-owned callback thread/queue.
  // Callers that need GUI/main-thread affinity should dispatch explicitly.
  // Implemented for each platform.
  RequestHandle RunHttpRequestAsync(CompletionHandler handler);

  // Synchronous (blocking) wrapper over RunHttpRequestAsync.
  // @returns true if connection was made and server returned something (200, 404, etc.).
  bool RunHttpRequest();
  // Returns true and copy of server response into [response] in case when RunHttpRequest() and
  // [checker] return true. When [checker] is equal to nullptr then default checker will be used.
  // Check by default: ErrorCode() == 200
  bool RunHttpRequest(std::string & response, SuccessChecker checker = nullptr);

  HttpClient & SetUrlRequested(std::string const & url);
  HttpClient & SetHttpMethod(std::string const & method);
  // This method is mutually exclusive with SetBodyData().
  HttpClient & SetBodyFile(std::string const & body_file, std::string const & content_type,
                           std::string const & http_method = "POST", std::string const & content_encoding = "");
  // If set, stores server reply in file specified.
  HttpClient & SetReceivedFile(std::string const & received_file);
  // If set, streams a ranged response body directly into the specified file at the given
  // offset. The transport validates 206 + Content-Range before the first byte is written.
  // Mutually exclusive with SetReceivedFile(): if both are configured, segment mode wins.
  // Mutually exclusive with SetDataHandler() (CHECK-enforced).
  // In segment mode, Result::m_serverResponse remains empty.
  HttpClient & SetReceivedFileSegment(ReceivedFileSegment segment);
  // This method is mutually exclusive with SetBodyFile().
  template <typename StringT>
  HttpClient & SetBodyData(StringT && body_data, std::string const & content_type,
                           std::string const & http_method = "POST", std::string const & content_encoding = {})
  {
    m_bodyData = std::forward<StringT>(body_data);
    m_inputFile.clear();
    m_headers.emplace("Content-Type", content_type);
    m_httpMethod = http_method;
    if (!content_encoding.empty())
      m_headers.emplace("Content-Encoding", content_encoding);
    return *this;
  }
  // HTTP Basic Auth.
  HttpClient & SetUserAndPassword(std::string const & user, std::string const & password);
  // Set HTTP Cookie header.
  HttpClient & SetCookies(std::string const & cookies);
  // When set to false (default), clients never get 3XX codes from servers, redirects are handled automatically.
  HttpClient & SetFollowRedirects(bool follow_redirects);
  HttpClient & SetRawHeader(std::string const & key, std::string const & value);
  HttpClient & SetRawHeaders(Headers const & headers);
  // Maximum wait in seconds for a connection or for progress during a transfer.
  HttpClient & SetTimeout(double timeoutSec);
  HttpClient & SetProgressHandler(ProgressHandler handler);
  // Streaming data callback. When set, response data is delivered through this callback
  // instead of being accumulated in Result::m_serverResponse.
  HttpClient & SetDataHandler(DataHandler handler);
  // HTTP Range header for partial downloads (e.g., "bytes=begin-end").
  // If end is -1, requests from begin to the end of the resource.
  HttpClient & SetRange(int64_t begin, int64_t end = -1);
  void LoadHeaders(bool loadHeaders);

  std::string const & UrlRequested() const;
  // @returns empty string in the case of error
  std::string const & UrlReceived() const;
  bool WasRedirected() const;
  // Mix of HTTP errors (in case of successful connection) and system-dependent error codes,
  // in the simplest success case use 'if (200 == client.error_code())' // 200 means OK in HTTP
  int ErrorCode() const;
  std::string const & ServerResponse() const;
  std::string const & HttpMethod() const;
  // Pass this getter's value to the SetCookies() method for easier cookies support in the next request.
  std::string CombinedCookies() const;
  // Returns cookie value or empty string if it's not present.
  std::string CookieByName(std::string name) const;
  Headers const & GetHeaders() const;

  // Internal helper, used by platform implementations.
  static std::string NormalizeServerCookies(std::string && cookies);

  // Parses a Content-Range header value ("bytes <start>-<end>/<total|*>" per RFC 7233 §4.2).
  // On success returns true and fills start/end/total; total is set to -1 if the server sent "*".
  // Used by native HTTP backends to validate ranged responses in segment mode.
  static bool ParseContentRange(std::string_view header, int64_t & start, int64_t & end, int64_t & total);

  // Validates HTTP status + Content-Range for a ranged response targeting |segment|.
  // On success returns {true, 206}. On failure returns {false, finalErrorCode}, where
  // finalErrorCode is either kInconsistentFileSize for protocol violations or the original
  // HTTP status for genuine HTTP errors such as 404.
  static ReceivedFileSegmentValidation ValidateReceivedFileSegmentResponse(int httpCode, std::string_view contentRange,
                                                                           ReceivedFileSegment const & segment);

private:
  std::string m_urlRequested;
  // Contains final content's url taking redirects (if any) into an account.
  std::string m_urlReceived;
  int m_errorCode = kNoError;
  std::string m_inputFile;
  // Used instead of m_serverResponse if set.
  std::string m_outputFile;
  // If set, the response body is streamed into an existing file at a validated segment.
  // Takes precedence over m_outputFile.
  std::optional<ReceivedFileSegment> m_receivedFileSegment;
  // Data we received from the server if m_outputFile wasn't initialized.
  std::string m_serverResponse;
  std::string m_bodyData;
  std::string m_httpMethod = "GET";
  // Cookies set by the client before request is run.
  std::string m_cookies;
  Headers m_headers;
  bool m_followRedirects = false;
  bool m_loadHeaders = false;
  double m_timeoutSec = 10.0;
  ProgressHandler m_progressHandler;
  DataHandler m_dataHandler;
};

std::string DebugPrint(HttpClient const & request);
}  // namespace platform
