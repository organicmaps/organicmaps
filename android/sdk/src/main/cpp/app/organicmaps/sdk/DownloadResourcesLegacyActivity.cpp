#include "Framework.hpp"

#include "defines.hpp"

#include "storage/downloader.hpp"
#include "storage/storage.hpp"
#include "storage/storage_helpers.hpp"

#include "platform/downloader_defines.hpp"
#include "platform/http_request.hpp"
#include "platform/platform.hpp"

#include "coding/internal/file_data.hpp"
#include "coding/reader_streambuf.hpp"

#include "base/file_name_utils.hpp"
#include "base/logging.hpp"
#include "base/string_utils.hpp"

#include "app/organicmaps/sdk/core/jni_helper.hpp"

#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

/// Special error codes to notify GUI about free space
//@{
#define ERR_DOWNLOAD_SUCCESS      0
#define ERR_DISK_ERROR            -1
#define ERR_NOT_ENOUGH_FREE_SPACE -2
#define ERR_STORAGE_DISCONNECTED  -3
#define ERR_DOWNLOAD_ERROR        -4
#define ERR_NO_MORE_FILES         -5
#define ERR_FILE_IN_PROGRESS      -6
//@}

namespace
{

static std::vector<platform::CountryFile> g_filesToDownload;
static uint64_t g_totalDownloadedBytes;
static uint64_t g_totalBytesToDownload;
static std::shared_ptr<downloader::HttpRequest> g_currentRequest;
// Reserve the destination also while waiting for the servers or verifying a staged file.
static std::shared_ptr<jobject> g_pendingRequest;

std::string WorldStagingPath(std::string const & finalPath)
{
  // Keep the setup transfer separate from Storage's regular downloader.
  return finalPath + ".setup" READY_FILE_EXTENSION;
}

bool HasStagedWorldFile(std::string const & path, uint64_t expectedSize)
{
  uint64_t size = 0;
  return base::GetFileSize(path, size) && size == expectedSize;
}

}  // namespace

extern "C"
{
JNIEXPORT jint Java_app_organicmaps_sdk_DownloadResourcesLegacyActivity_nativeGetBytesToDownload(JNIEnv * env,
                                                                                                 jclass clazz)
{
  if (g_currentRequest || g_pendingRequest)
    return ERR_FILE_IN_PROGRESS;

  // clear all
  g_filesToDownload.clear();
  g_totalBytesToDownload = 0;
  g_totalDownloadedBytes = 0;

  auto const & storage = g_framework->GetStorage();
  auto const status = storage.GetForceDownloadWorlds(g_filesToDownload);

  uint64_t bytesNeeded = 0;
  for (auto const & cf : g_filesToDownload)
  {
    g_totalBytesToDownload += cf.GetRemoteSize();
    auto const finalPath = storage.GetFilePath(cf.GetName(), MapFileType::Map);
    if (!HasStagedWorldFile(WorldStagingPath(finalPath), cf.GetRemoteSize()))
      bytesNeeded += cf.GetRemoteSize();
  }

  // Only World and WorldCoasts are downloaded here, so the total always fits into jint.
  jint res;
  using enum storage::Storage::WorldStatus;
  if (status == ERROR_CREATE_FOLDER || status == ERROR_MOVE_FILE)
    res = ERR_DISK_ERROR;
  else
  {
    auto const & pl = GetPlatform();
    switch (pl.GetWritableStorageStatus(bytesNeeded))
    {
    case Platform::STORAGE_DISCONNECTED:
      res = ERR_STORAGE_DISCONNECTED;
      LOG(LWARNING, ("External file system is not available"));
      break;

    case Platform::NOT_ENOUGH_SPACE:
      res = ERR_NOT_ENOUGH_FREE_SPACE;
      LOG(LWARNING, ("Not enough space to download files of", bytesNeeded, "bytes"));
      break;

    default: res = static_cast<jint>(g_totalBytesToDownload);
    }
  }

  if (status == WAS_MOVED)
  {
    g_framework->ReloadWorldMaps();
    res = ERR_DOWNLOAD_SUCCESS;  // reset possible storage error if we moved files
  }

  return res;
}

static void NotifyDownloadFileFinished(jobject listener, int errorCode)
{
  if (errorCode == ERR_DOWNLOAD_SUCCESS)
  {
    CHECK(!g_filesToDownload.empty(), ());
    auto const & file = g_filesToDownload.back();
    uint64_t const sz = file.GetRemoteSize();
    LOG(LDEBUG, ("finished downloading", file.GetName(), "size", sz, "bytes"));

    g_totalDownloadedBytes += sz;
    LOG(LDEBUG, ("totalDownloadedBytes:", g_totalDownloadedBytes));

    g_filesToDownload.pop_back();
  }

  JNIEnv * env = jni::GetEnv();

  jmethodID methodID = jni::GetMethodID(env, listener, "onFinish", "(I)V");
  env->CallVoidMethod(listener, methodID, errorCode);
}

static void VerifyStagedWorldFile(std::shared_ptr<jobject> listener, std::string const & finalPath)
{
  using downloader::DownloadStatus;

  CHECK(!g_filesToDownload.empty(), ());
  auto const & hash = g_filesToDownload.back().GetHash();
  g_pendingRequest = std::move(listener);
  GetPlatform().RunTask(Platform::Thread::File, [pending = std::weak_ptr(g_pendingRequest), hash,
                                                 path = WorldStagingPath(finalPath), finalPath]()
  {
    if (pending.expired())
      return;
    auto status = DownloadStatus::FailedIntegrityCheck;
    std::string readError;
    try
    {
      status = hash.empty() ? DownloadStatus::Completed : storage::ValidateDownloadedFile(path, hash);
    }
    catch (Reader::Exception const & ex)
    {
      readError = ex.what();
    }
    GetPlatform().RunTask(Platform::Thread::Gui, [pending, path, finalPath, status, readError = std::move(readError)]()
    {
      auto const listener = pending.lock();
      if (!listener)
        return;
      g_pendingRequest.reset();
      if (status == DownloadStatus::FailedIntegrityCheck)
      {
        base::DeleteFileX(path);
        // Notify before error logging can abort a Debug build.
        NotifyDownloadFileFinished(*listener, ERR_DOWNLOAD_ERROR);
        LOG(LERROR, ("Integrity check error for", path, readError));
        return;
      }
      if (!base::RenameFileX(path, finalPath))
      {
        LOG(LWARNING, ("Cannot install World file", path, finalPath));
        NotifyDownloadFileFinished(*listener, ERR_DISK_ERROR);
        return;
      }
      NotifyDownloadFileFinished(*listener, ERR_DOWNLOAD_SUCCESS);
    });
  });
}

static void DownloadFileFinished(std::shared_ptr<jobject> listener, std::string finalPath,
                                 downloader::HttpRequest const & req)
{
  using downloader::DownloadStatus;

  auto const status = req.GetStatus();
  ASSERT_NOT_EQUAL(status, DownloadStatus::InProgress, ());
  g_currentRequest.reset();
  if (status == DownloadStatus::Completed)
    VerifyStagedWorldFile(std::move(listener), finalPath);
  else
    NotifyDownloadFileFinished(*listener, ERR_DOWNLOAD_ERROR);
}

static void DownloadFileProgress(std::shared_ptr<jobject> listener, downloader::HttpRequest const & req)
{
  JNIEnv * env = jni::GetEnv();
  static jmethodID methodID = jni::GetMethodID(env, *listener, "onProgress", "(I)V");
  env->CallVoidMethod(*listener, methodID,
                      static_cast<jint>(g_totalDownloadedBytes + req.GetProgress().m_bytesDownloaded));
}

JNIEXPORT jint Java_app_organicmaps_sdk_DownloadResourcesLegacyActivity_nativeStartNextFileDownload(JNIEnv * env,
                                                                                                    jclass clazz,
                                                                                                    jobject listener)
{
  using namespace std::placeholders;

  CHECK(!g_pendingRequest && !g_currentRequest, ());
  if (g_filesToDownload.empty())
    return ERR_NO_MORE_FILES;

  auto const & storage = g_framework->GetStorage();
  auto const & file = g_filesToDownload.back();
  auto const finalPath = storage.GetFilePath(file.GetName(), MapFileType::Map);
  auto const stagingPath = WorldStagingPath(finalPath);
  auto const ptr = jni::make_global_ref(listener);
  if (HasStagedWorldFile(stagingPath, file.GetRemoteSize()))
  {
    VerifyStagedWorldFile(ptr, finalPath);
    return ERR_FILE_IN_PROGRESS;
  }

  /// @todo One downloader instance with cached servers. All this routine will be refactored some time.
  static auto downloader = storage::GetDownloader();
  downloader->SetDataVersion(storage.GetCurrentDataVersion());

  g_pendingRequest = ptr;
  downloader->EnsureMetaConfigReady([pending = std::weak_ptr(g_pendingRequest), finalPath, stagingPath]()
  {
    auto const ptr = pending.lock();
    if (!ptr)
      return;
    g_pendingRequest.reset();
    auto const & curFile = g_filesToDownload.back();
    auto const fileName = curFile.GetFileName(MapFileType::Map);
    LOG(LINFO, ("Downloading file", fileName));

    g_currentRequest.reset(downloader::HttpRequest::GetFile(
        downloader->MakeUrlListLegacy(fileName), stagingPath, curFile.GetRemoteSize(),
        std::bind(&DownloadFileFinished, ptr, finalPath, _1), std::bind(&DownloadFileProgress, ptr, _1), false));
    // Until #14553 guarantees completion, an open failure can return null without a callback.
    if (!g_currentRequest)
      NotifyDownloadFileFinished(*ptr, ERR_DISK_ERROR);
  });

  return ERR_FILE_IN_PROGRESS;
}

JNIEXPORT void Java_app_organicmaps_sdk_DownloadResourcesLegacyActivity_nativeCancelCurrentFile(JNIEnv * env,
                                                                                                jclass clazz)
{
  LOG(LDEBUG, ("cancelCurrentFile, currentRequest=", g_currentRequest));
  g_pendingRequest.reset();
  g_currentRequest.reset();
}
}
