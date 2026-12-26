#include "map/storage_sync_engine.hpp"

#include "map/bookmark.hpp"
#include "map/bookmark_manager.hpp"
#include "map/external_storage.hpp"
#include "map/kml_sync_merger.hpp"
#include "map/track.hpp"

#include "kml/serdes.hpp"
#include "kml/type_utils.hpp"

#include "platform/network_policy.hpp"
#include "platform/platform.hpp"

#include "coding/file_reader.hpp"
#include "coding/file_writer.hpp"
#include "coding/reader.hpp"
#include "coding/writer.hpp"

#include "base/file_name_utils.hpp"
#include "base/logging.hpp"
#include "base/string_utils.hpp"

#include "mz.h"
#include "mz_strm.h"
#include "mz_strm_mem.h"
#include "mz_zip.h"
#include "mz_zip_rw.h"
#include "zlib.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <future>
#include <glaze/glaze.hpp>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace storage_sync
{
namespace
{
constexpr char const * kTombstonesFileName = ".om_sync_tombstones.zip";
constexpr char const * kRemoteIndexFileName = ".om_sync_index.zip";

std::mutex g_syncMutex;

bool IsNetworkAllowedForAutoSync()
{
  auto const status = GetPlatform().ConnectionStatus();
  if (status == Platform::EConnectionType::CONNECTION_NONE)
    return false;

  if (status == Platform::EConnectionType::CONNECTION_WWAN)
    return platform::GetCurrentNetworkPolicy().CanUse();

  return true;
}

// --- In-memory ZIP/KMZ compression and decompression via minizip-ng (no temporary files on disk) ---
bool CompressStringToZip(std::string const & rawData, std::string const & entryFileName, std::string & outZip)
{
  void * memStream = mz_stream_mem_create();
  if (!memStream)
    return false;

  if (mz_stream_open(memStream, nullptr, MZ_OPEN_MODE_CREATE) != MZ_OK)
  {
    mz_stream_mem_delete(&memStream);
    return false;
  }

  void * writer = mz_zip_writer_create();
  if (!writer)
  {
    mz_stream_close(memStream);
    mz_stream_mem_delete(&memStream);
    return false;
  }

  mz_zip_writer_set_compress_method(writer, MZ_COMPRESS_METHOD_DEFLATE);
  mz_zip_writer_set_compress_level(writer, MZ_COMPRESS_LEVEL_BEST);

  bool ok = false;
  if (mz_zip_writer_open(writer, memStream, 0) == MZ_OK)
  {
    mz_zip_file fileInfo{};
    fileInfo.filename = entryFileName.empty() ? "data" : entryFileName.c_str();
    fileInfo.flag = MZ_ZIP_FLAG_UTF8;
    fileInfo.compression_method = MZ_COMPRESS_METHOD_DEFLATE;
    fileInfo.modified_date = std::time(nullptr);

    if (mz_zip_writer_add_buffer(writer, const_cast<char *>(rawData.data()), static_cast<int32_t>(rawData.size()),
                                 &fileInfo) == MZ_OK)
    {
      ok = true;
    }
    mz_zip_writer_close(writer);
  }

  if (ok)
  {
    void const * bufPtr = nullptr;
    int32_t bufLen = 0;
    mz_stream_mem_get_buffer(memStream, &bufPtr);
    mz_stream_mem_get_buffer_length(memStream, &bufLen);
    if (bufPtr != nullptr && bufLen > 0)
      outZip.assign(static_cast<char const *>(bufPtr), static_cast<size_t>(bufLen));
    else
      ok = false;
  }

  mz_zip_writer_delete(&writer);
  mz_stream_close(memStream);
  mz_stream_mem_delete(&memStream);
  return ok;
}

bool ExtractFileFromZip(std::string const & zipData, std::string const & expectedExt, std::string & outContent)
{
  void * memStream = mz_stream_mem_create();
  if (!memStream)
    return false;

  mz_stream_mem_set_buffer(memStream, const_cast<char *>(zipData.data()), static_cast<int32_t>(zipData.size()));
  if (mz_stream_open(memStream, nullptr, MZ_OPEN_MODE_READ) != MZ_OK)
  {
    mz_stream_mem_delete(&memStream);
    return false;
  }

  void * reader = mz_zip_reader_create();
  if (!reader)
  {
    mz_stream_close(memStream);
    mz_stream_mem_delete(&memStream);
    return false;
  }

  bool ok = false;
  if (mz_zip_reader_open(reader, memStream) == MZ_OK)
  {
    int32_t err = mz_zip_reader_goto_first_entry(reader);
    while (err == MZ_OK)
    {
      mz_zip_file * fileInfo = nullptr;
      if (mz_zip_reader_entry_get_info(reader, &fileInfo) == MZ_OK && fileInfo != nullptr &&
          fileInfo->filename != nullptr)
      {
        std::string name(fileInfo->filename);
        bool const matches = expectedExt.empty() || strings::MakeLowerCase(name).ends_with(expectedExt);
        if (matches)
        {
          int32_t const bufSize = mz_zip_reader_entry_save_buffer_length(reader);
          if (bufSize > 0)
          {
            outContent.resize(static_cast<size_t>(bufSize));
            if (mz_zip_reader_entry_save_buffer(reader, outContent.data(), bufSize) == MZ_OK)
            {
              ok = true;
              break;
            }
          }
        }
      }
      err = mz_zip_reader_goto_next_entry(reader);
    }
    mz_zip_reader_close(reader);
  }

  mz_zip_reader_delete(&reader);
  mz_stream_close(memStream);
  mz_stream_mem_delete(&memStream);
  return ok;
}

bool IsZipSignature(std::string const & content)
{
  return content.size() >= 4 && static_cast<unsigned char>(content[0]) == 0x50 &&
         static_cast<unsigned char>(content[1]) == 0x4B && static_cast<unsigned char>(content[2]) == 0x03 &&
         static_cast<unsigned char>(content[3]) == 0x04;
}

std::string SerializeCategoryToKmzString(kml::FileData const & fileData, std::string const & kmzFileName)
{
  std::string xmlOutput;
  MemWriter<std::string> writer(xmlOutput);
  kml::SerializerKml serializer(fileData);
  serializer.Serialize(writer);

  std::string innerKmlName = kmzFileName;
  if (strings::MakeLowerCase(innerKmlName).ends_with(".kmz"))
    innerKmlName.replace(innerKmlName.size() - 4, 4, ".kml");
  else
    innerKmlName = "doc.kml";

  std::string kmzOutput;
  if (CompressStringToZip(xmlOutput, innerKmlName, kmzOutput))
    return kmzOutput;

  return xmlOutput;
}

bool DeserializeKmlOrKmzFromString(std::string const & content, kml::FileData & outFileData)
{
  try
  {
    std::string kmlXml;
    std::string const * xmlPtr = &content;

    if (IsZipSignature(content))
    {
      if (!ExtractFileFromZip(content, ".kml", kmlXml))
      {
        LOG(LWARNING, ("Failed to extract KML from KMZ archive"));
        return false;
      }
      xmlPtr = &kmlXml;
    }

    MemReader reader(xmlPtr->data(), xmlPtr->size());
    kml::DeserializerKml deserializer(outFileData);
    deserializer.Deserialize(reader);
    return true;
  }
  catch (std::exception const & ex)
  {
    LOG(LWARNING, ("Failed to deserialize remote KML/KMZ:", ex.what()));
    return false;
  }
}

template <typename Fn>
void RunOnGuiThreadAndWait(Fn && fn)
{
  std::promise<void> done;
  auto future = done.get_future();
  GetPlatform().RunTask(Platform::Thread::Gui, [&]()
  {
    fn();
    done.set_value();
  });
  future.wait();
}

std::string GetLocalSnapshotPath(std::string const & profileId)
{
  return base::JoinPath(GetPlatform().SettingsDir(), "sync_state_" + profileId + ".json");
}

LocalSyncSnapshot LoadLocalSnapshot(std::string const & profileId)
{
  LocalSyncSnapshot snapshot;
  std::string const path = GetLocalSnapshotPath(profileId);
  if (!GetPlatform().IsFileExistsByFullPath(path))
    return snapshot;

  try
  {
    std::string content;
    FileReader(path).ReadAsString(content);
    auto const err = glz::read_json(snapshot, content);
    if (err)
      LOG(LWARNING, ("Failed to parse local sync snapshot:", glz::format_error(err, content)));
  }
  catch (RootException const & ex)
  {
    LOG(LWARNING, ("Failed to read local sync snapshot:", ex.Msg()));
  }
  return snapshot;
}

void SaveLocalSnapshot(std::string const & profileId, LocalSyncSnapshot const & snapshot)
{
  std::string const json = glz::write<glz::opts{.prettify = true}>(snapshot).value_or("{}");
  try
  {
    FileWriter writer(GetLocalSnapshotPath(profileId));
    writer.Write(json.data(), json.size());
  }
  catch (RootException const & ex)
  {
    LOG(LERROR, ("Failed to save local sync snapshot:", ex.Msg()));
  }
}

std::string GetCategoryTitle(kml::CategoryData const & catData)
{
  auto it = catData.m_name.find(kml::kDefaultLang);
  if (it != catData.m_name.end() && !it->second.empty())
    return it->second;
  if (!catData.m_name.empty())
    return catData.m_name.begin()->second;
  return "Bookmarks";
}

struct LocalCategoryRecord
{
  kml::MarkGroupId groupId = kml::kInvalidMarkGroupId;
  std::string syncId;
  std::string name;
  std::string fingerprint;
  kml::FileData fileData;
};

struct RemoteCategoryRecord
{
  std::string fileName;
  std::string syncId;
  std::string name;
  kml::FileData fileData;
  bool isReadOnly = false;
};

std::vector<LocalCategoryRecord> CollectLocalCategories(BookmarkManager & bmManager)
{
  std::vector<LocalCategoryRecord> records;
  RunOnGuiThreadAndWait([&]()
  {
    auto const groupIds = bmManager.GetSortedBmGroupIdList();
    records.reserve(groupIds.size());

    for (kml::MarkGroupId groupId : groupIds)
    {
      LocalCategoryRecord rec;
      rec.groupId = groupId;
      rec.fileData.m_categoryData = bmManager.GetCategoryData(groupId);
      rec.syncId = kml::GetSyncId(rec.fileData.m_categoryData.m_properties);
      rec.name = GetCategoryTitle(rec.fileData.m_categoryData);

      for (kml::MarkId markId : bmManager.GetUserMarkIds(groupId))
      {
        auto const * bm = bmManager.GetBookmark(markId);
        if (bm != nullptr)
          rec.fileData.m_bookmarksData.push_back(bm->GetData());
      }

      for (kml::TrackId trackId : bmManager.GetTrackIds(groupId))
      {
        auto const * trk = bmManager.GetTrack(trackId);
        if (trk != nullptr)
          rec.fileData.m_tracksData.push_back(trk->GetData());
      }

      rec.fingerprint = ComputeCategoryFingerprint(rec.fileData);
      records.push_back(std::move(rec));
    }
  });
  return records;
}

bool IsCategoryAllowedByProfile(StorageProfile const & profile, std::string const & catSyncId)
{
  if (profile.syncAllFolders)
    return true;
  for (auto const & allowedId : profile.folderIds)
    if (allowedId == catSyncId)
      return true;
  return false;
}

SyncExecutionResult SyncProfileLocked(BookmarkManager & bmManager, StorageProfile const & profile,
                                      NameConflictResolution conflictResolution)
{
  SyncExecutionResult result;
  int64_t const nowMs = kml::NowUtcMillis();
  bool const isFirstSync = (profile.lastSync == 0);
  std::string const stateIdBeforeSync = bmManager.GetLocalStateId();

  auto storage = IExternalStorage::Create(profile);
  if (!storage)
  {
    result.errorMessage = "Unsupported storage type: " + profile.type;
    return result;
  }

  auto connRes = storage->Connect();
  if (!connRes)
  {
    result.errorMessage = std::move(connRes.errorMessage);
    return result;
  }

  bool isStorageReadOnly = false;
  auto roRes = storage->IsStorageReadOnly(isStorageReadOnly);
  if (!roRes)
  {
    storage->Disconnect();
    result.errorMessage = std::move(roRes.errorMessage);
    return result;
  }
  result.isStorageReadOnly = isStorageReadOnly;

  // 1. Load the server-side deletion registry (.om_sync_tombstones.zip)
  SyncTombstones tombstones;
  bool tombstonesChanged = false;
  bool hasRemoteTombstones = false;
  if (auto existsRes = storage->FileExists(kTombstonesFileName, hasRemoteTombstones); existsRes && hasRemoteTombstones)
  {
    std::string rawContent;
    if (auto readRes = storage->ReadFile(kTombstonesFileName, rawContent); readRes)
    {
      std::string tombstonesJson;
      if (IsZipSignature(rawContent) ? ExtractFileFromZip(rawContent, ".json", tombstonesJson)
                                     : (tombstonesJson = std::move(rawContent), true))
      {
        auto const err = glz::read_json(tombstones, tombstonesJson);
        if (err)
          LOG(LWARNING, ("Failed to parse remote tombstones:", glz::format_error(err, tombstonesJson)));
      }
    }
  }
  size_t const beforePruneCount = tombstones.deletedCategories.size() + tombstones.deletedItems.size();
  tombstones.PruneExpired(nowMs);
  if (tombstones.deletedCategories.size() + tombstones.deletedItems.size() != beforePruneCount)
    tombstonesChanged = true;

  // 2. Download the server-side index (.om_sync_index.zip) to save on data usage
  RemoteSyncIndex remoteIndex;
  bool hasRemoteIndex = false;
  if (auto idxExistsRes = storage->FileExists(kRemoteIndexFileName, hasRemoteIndex); idxExistsRes && hasRemoteIndex)
  {
    std::string rawContent;
    if (auto readRes = storage->ReadFile(kRemoteIndexFileName, rawContent); readRes)
    {
      std::string indexJson;
      if (IsZipSignature(rawContent) ? ExtractFileFromZip(rawContent, ".json", indexJson)
                                     : (indexJson = std::move(rawContent), true))
      {
        auto const err = glz::read_json(remoteIndex, indexJson);
        if (err)
          LOG(LWARNING, ("Failed to parse remote sync index:", glz::format_error(err, indexJson)));
      }
    }
  }

  // 3. Collect local categories from BookmarkManager and load the local snapshot
  std::vector<LocalCategoryRecord> localRecords = CollectLocalCategories(bmManager);
  LocalSyncSnapshot prevSnapshot = LoadLocalSnapshot(profile.id);

  std::unordered_map<std::string, size_t> localIndexBySyncId;
  for (size_t i = 0; i < localRecords.size(); ++i)
    localIndexBySyncId[localRecords[i].syncId] = i;

  // 4. Get a list of files on the server (.kmz and .kml)
  std::vector<std::string> remoteFiles;
  if (auto listRes = storage->ListFiles(remoteFiles); !listRes)
  {
    storage->Disconnect();
    result.errorMessage = std::move(listRes.errorMessage);
    return result;
  }

  std::unordered_set<std::string> remoteFileSet(remoteFiles.begin(), remoteFiles.end());

  // Identify unchanged categories that do not need to be downloaded from the server at all (0 bytes of traffic)
  std::unordered_set<std::string> skippedUnchangedSyncIds;
  std::unordered_set<std::string> skippedUnchangedFileNames;
  std::vector<CategoryIndexEntry> nextRemoteIndexEntries;

  if (!isFirstSync)
  {
    for (auto const & localRec : localRecords)
    {
      if (!IsCategoryAllowedByProfile(profile, localRec.syncId))
        continue;

      auto const * prevSnap = prevSnapshot.FindCategory(localRec.syncId);
      auto const * idxEntry = remoteIndex.FindBySyncId(localRec.syncId);
      if (prevSnap == nullptr || idxEntry == nullptr)
        continue;

      if (!remoteFileSet.contains(idxEntry->fileName))
        continue;

      if (!prevSnap->fingerprint.empty() && prevSnap->fingerprint == localRec.fingerprint &&
          prevSnap->fingerprint == idxEntry->fingerprint)
      {
        skippedUnchangedSyncIds.insert(localRec.syncId);
        skippedUnchangedFileNames.insert(idxEntry->fileName);
        nextRemoteIndexEntries.push_back(*idxEntry);
      }
    }
  }

  // We also save to the new index the unchanged entries from other folders (those not selected in the profile)
  for (auto const & idxEntry : remoteIndex.categories)
    if (!IsCategoryAllowedByProfile(profile, idxEntry.syncId) && remoteFileSet.contains(idxEntry.fileName))
      nextRemoteIndexEntries.push_back(idxEntry);

  // 5. Download only new or modified .kmz / .kml files from the server
  std::vector<RemoteCategoryRecord> remoteRecords;
  for (std::string const & fileName : remoteFiles)
  {
    if (fileName == kTombstonesFileName || fileName == kRemoteIndexFileName)
      continue;

    std::string const lowerFile = strings::MakeLowerCase(fileName);
    if (!lowerFile.ends_with(".kmz") && !lowerFile.ends_with(".kml"))
      continue;

    if (skippedUnchangedFileNames.contains(fileName))
      continue;

    std::string content;
    auto readRes = storage->ReadFile(fileName, content);
    if (!readRes)
    {
      storage->Disconnect();
      result.errorMessage = std::move(readRes.errorMessage);
      return result;
    }

    kml::FileData fileData;
    if (!DeserializeKmlOrKmzFromString(content, fileData))
      continue;

    std::string catSyncId = kml::GetSyncId(fileData.m_categoryData.m_properties);
    if (catSyncId.empty())
      continue;

    if (!IsCategoryAllowedByProfile(profile, catSyncId))
    {
      nextRemoteIndexEntries.push_back({catSyncId, fileName, ComputeCategoryFingerprint(fileData)});
      continue;
    }

    bool fileRo = isStorageReadOnly;
    if (!fileRo)
      storage->IsFileReadOnly(fileName, fileRo);

    RemoteCategoryRecord rec;
    rec.fileName = fileName;
    rec.syncId = std::move(catSyncId);
    rec.name = GetCategoryTitle(fileData.m_categoryData);
    rec.fileData = std::move(fileData);
    rec.isReadOnly = fileRo;
    remoteRecords.push_back(std::move(rec));
  }

  std::unordered_map<std::string, size_t> remoteIndexBySyncId;
  std::unordered_map<std::string, size_t> remoteIndexByLowerName;
  for (size_t i = 0; i < remoteRecords.size(); ++i)
  {
    remoteIndexBySyncId[remoteRecords[i].syncId] = i;
    remoteIndexByLowerName[strings::MakeLowerCase(remoteRecords[i].name)] = i;
  }

  // 6. Handling the initial synchronization (lastSync == 0): name conflicts and a default empty folder
  std::unordered_set<kml::MarkGroupId> categoriesToDeleteLocally;
  std::unordered_map<std::string, std::vector<size_t>> localIndicesToMergeIntoRemote;

  if (isFirstSync && !remoteRecords.empty())
  {
    for (size_t i = 0; i < localRecords.size(); ++i)
    {
      auto & localRec = localRecords[i];
      if (remoteIndexBySyncId.contains(localRec.syncId))
        continue;

      std::string const lowerName = strings::MakeLowerCase(localRec.name);
      auto const nameMatchIt = remoteIndexByLowerName.find(lowerName);

      if (IsCategoryEmpty(localRec.fileData))
      {
        if (profile.syncAllFolders || nameMatchIt != remoteIndexByLowerName.end())
          categoriesToDeleteLocally.insert(localRec.groupId);
        continue;
      }

      if (nameMatchIt != remoteIndexByLowerName.end())
      {
        auto const & remoteRec = remoteRecords[nameMatchIt->second];
        if (conflictResolution == NameConflictResolution::AskUser)
        {
          NameConflictInfo info;
          info.folderName = localRec.name;
          info.localSyncId = localRec.syncId;
          info.remoteSyncId = remoteRec.syncId;
          info.localBookmarksCount = localRec.fileData.m_bookmarksData.size();
          info.localTracksCount = localRec.fileData.m_tracksData.size();
          result.conflicts.push_back(std::move(info));
        }
        else if (conflictResolution == NameConflictResolution::ReplaceWithRemote)
        {
          categoriesToDeleteLocally.insert(localRec.groupId);
        }
        else if (conflictResolution == NameConflictResolution::MergeIntoRemote)
        {
          localIndicesToMergeIntoRemote[remoteRec.syncId].push_back(i);
          categoriesToDeleteLocally.insert(localRec.groupId);
        }
      }
    }

    if (!result.conflicts.empty())
    {
      storage->Disconnect();
      result.status = SyncStatus::ConflictRequired;
      return result;
    }
  }

  // 7. Record local deletions of entire categories
  if (!isFirstSync)
  {
    for (auto const & prevCat : prevSnapshot.categories)
    {
      if (!IsCategoryAllowedByProfile(profile, prevCat.syncId))
        continue;

      if (!localIndexBySyncId.contains(prevCat.syncId))
      {
        auto rIt = remoteIndexBySyncId.find(prevCat.syncId);
        if (rIt != remoteIndexBySyncId.end())
        {
          auto const & remoteRec = remoteRecords[rIt->second];
          int64_t const remoteCatTs = GetSyncLastChangedMs(remoteRec.fileData.m_categoryData.m_properties);
          if (nowMs >= remoteCatTs)
          {
            tombstones.RecordDeletedCategory(prevCat.syncId, nowMs);
            tombstonesChanged = true;

            if (!remoteRec.isReadOnly)
              storage->DeleteFile(remoteRec.fileName);

            ++result.totalCheckedCount;
            ++result.updatedCount;
          }
        }
      }
    }
  }

  // 8. Main loop for merging and exporting/importing categories
  struct PendingLocalUpsert
  {
    kml::MarkGroupId existingGroupId = kml::kInvalidMarkGroupId;
    kml::FileData fileData;
  };
  std::vector<PendingLocalUpsert> localUpserts;
  LocalSyncSnapshot nextSnapshot;
  nextSnapshot.lastSyncedStateId = stateIdBeforeSync;

  auto buildSnapshotEntry = [](kml::FileData const & data, std::string const & fileName) -> CategorySnapshot
  {
    CategorySnapshot snap;
    snap.syncId = kml::GetSyncId(data.m_categoryData.m_properties);
    snap.remoteFileName = fileName;
    snap.fingerprint = ComputeCategoryFingerprint(data);
    for (auto const & bm : data.m_bookmarksData)
    {
      std::string id = kml::GetSyncId(bm.m_properties);
      if (!id.empty())
        snap.itemSyncIds.push_back(std::move(id));
    }
    for (auto const & trk : data.m_tracksData)
    {
      std::string id = kml::GetSyncId(trk.m_properties);
      if (!id.empty())
        snap.itemSyncIds.push_back(std::move(id));
    }
    return snap;
  };

  // 8a. Move categories that were not downloaded (and thus remain unchanged) into nextSnapshot
  for (std::string const & skippedId : skippedUnchangedSyncIds)
  {
    auto const * prevSnap = prevSnapshot.FindCategory(skippedId);
    if (prevSnap != nullptr)
    {
      nextSnapshot.categories.push_back(*prevSnap);
      ++result.totalCheckedCount;
    }
  }

  // 8b. Process the categories downloaded from the server
  for (size_t rIdx = 0; rIdx < remoteRecords.size(); ++rIdx)
  {
    auto & remoteRec = remoteRecords[rIdx];
    int64_t const remoteCatTs = GetSyncLastChangedMs(remoteRec.fileData.m_categoryData.m_properties);

    if (tombstones.IsCategoryDeleted(remoteRec.syncId, remoteCatTs))
    {
      auto lIt = localIndexBySyncId.find(remoteRec.syncId);
      if (lIt != localIndexBySyncId.end())
      {
        categoriesToDeleteLocally.insert(localRecords[lIt->second].groupId);
        ++result.totalCheckedCount;
        ++result.updatedCount;
      }
      continue;
    }

    auto lIt = localIndexBySyncId.find(remoteRec.syncId);
    if (lIt != localIndexBySyncId.end())
    {
      auto const & localRec = localRecords[lIt->second];
      CategorySnapshot const * prevCatSnap = prevSnapshot.FindCategory(remoteRec.syncId);

      size_t const beforeItemsTombstones = tombstones.deletedItems.size();
      MergeCategoryResult mergeRes =
          MergeCategoryData(localRec.fileData, remoteRec.fileData, tombstones, prevCatSnap, nowMs);
      if (tombstones.deletedItems.size() != beforeItemsTombstones)
        tombstonesChanged = true;

      std::string targetFileName = MakeSafeKmzFileName(GetCategoryTitle(mergeRes.mergedData.m_categoryData));
      bool const fileNameChanged = (targetFileName != remoteRec.fileName);

      if (mergeRes.localChanged)
        localUpserts.push_back({localRec.groupId, mergeRes.mergedData});

      std::string activeFileName = remoteRec.fileName;
      bool remoteUpdated = false;
      if ((mergeRes.remoteChanged || fileNameChanged) && !remoteRec.isReadOnly)
      {
        std::string const kmzStr = SerializeCategoryToKmzString(mergeRes.mergedData, targetFileName);
        auto writeRes = storage->WriteFile(targetFileName, kmzStr);
        if (!writeRes)
        {
          storage->Disconnect();
          result.errorMessage = std::move(writeRes.errorMessage);
          return result;
        }
        if (fileNameChanged)
          storage->DeleteFile(remoteRec.fileName);
        activeFileName = targetFileName;
        remoteUpdated = true;
      }

      CategorySnapshot snap = buildSnapshotEntry(mergeRes.mergedData, activeFileName);
      nextRemoteIndexEntries.push_back({snap.syncId, activeFileName, snap.fingerprint});
      nextSnapshot.categories.push_back(std::move(snap));

      ++result.totalCheckedCount;
      if (mergeRes.localChanged || remoteUpdated)
        ++result.updatedCount;
    }
    else
    {
      kml::FileData incomingData = remoteRec.fileData;
      bool remoteNeedsUpdate = FilterNewCategoryByTombstones(incomingData, tombstones, true);

      auto mergeInIt = localIndicesToMergeIntoRemote.find(remoteRec.syncId);
      if (mergeInIt != localIndicesToMergeIntoRemote.end())
      {
        for (size_t localIdx : mergeInIt->second)
        {
          auto const & donorRec = localRecords[localIdx];
          for (auto const & bm : donorRec.fileData.m_bookmarksData)
            incomingData.m_bookmarksData.push_back(bm);
          for (auto const & trk : donorRec.fileData.m_tracksData)
            incomingData.m_tracksData.push_back(trk);
        }
        remoteNeedsUpdate = true;
      }

      std::string activeFileName = remoteRec.fileName;
      if (remoteNeedsUpdate && !remoteRec.isReadOnly)
      {
        std::string const targetFileName = MakeSafeKmzFileName(GetCategoryTitle(incomingData.m_categoryData));
        std::string const kmzStr = SerializeCategoryToKmzString(incomingData, targetFileName);
        auto writeRes = storage->WriteFile(targetFileName, kmzStr);
        if (!writeRes)
        {
          storage->Disconnect();
          result.errorMessage = std::move(writeRes.errorMessage);
          return result;
        }
        if (targetFileName != remoteRec.fileName)
          storage->DeleteFile(remoteRec.fileName);
        activeFileName = targetFileName;
      }

      localUpserts.push_back({kml::kInvalidMarkGroupId, incomingData});
      CategorySnapshot snap = buildSnapshotEntry(incomingData, activeFileName);
      nextRemoteIndexEntries.push_back({snap.syncId, activeFileName, snap.fingerprint});
      nextSnapshot.categories.push_back(std::move(snap));

      ++result.totalCheckedCount;
      ++result.updatedCount;
    }
  }

  // 8c. We process categories that are only on the device (not on the server)
  for (size_t lIdx = 0; lIdx < localRecords.size(); ++lIdx)
  {
    auto const & localRec = localRecords[lIdx];
    if (categoriesToDeleteLocally.contains(localRec.groupId))
      continue;
    if (skippedUnchangedSyncIds.contains(localRec.syncId))
      continue;
    if (remoteIndexBySyncId.contains(localRec.syncId))
      continue;
    if (!IsCategoryAllowedByProfile(profile, localRec.syncId))
      continue;

    int64_t const localCatTs = GetSyncLastChangedMs(localRec.fileData.m_categoryData.m_properties);
    if (tombstones.IsCategoryDeleted(localRec.syncId, localCatTs))
    {
      categoriesToDeleteLocally.insert(localRec.groupId);
      ++result.totalCheckedCount;
      ++result.updatedCount;
      continue;
    }

    if (profile.syncAllFolders && IsCategoryEmpty(localRec.fileData))
      continue;

    if (!isStorageReadOnly)
    {
      kml::FileData outgoingData = localRec.fileData;
      if (FilterNewCategoryByTombstones(outgoingData, tombstones, false))
        localUpserts.push_back({localRec.groupId, outgoingData});

      std::string const targetFileName = MakeSafeKmzFileName(localRec.name);
      std::string const kmzStr = SerializeCategoryToKmzString(outgoingData, targetFileName);
      auto writeRes = storage->WriteFile(targetFileName, kmzStr);
      if (!writeRes)
      {
        storage->Disconnect();
        result.errorMessage = std::move(writeRes.errorMessage);
        return result;
      }

      CategorySnapshot snap = buildSnapshotEntry(outgoingData, targetFileName);
      nextRemoteIndexEntries.push_back({snap.syncId, targetFileName, snap.fingerprint});
      nextSnapshot.categories.push_back(std::move(snap));

      ++result.totalCheckedCount;
      ++result.updatedCount;
    }
  }

  // 9. Save the updated .om_sync_tombstones.zip and .om_sync_index.zip to the server
  if (!isStorageReadOnly)
  {
    if (tombstonesChanged)
    {
      std::string const tombstonesJson = glz::write<glz::opts{.prettify = false}>(tombstones).value_or("{}");
      std::string tombstonesZip;
      if (CompressStringToZip(tombstonesJson, "tombstones.json", tombstonesZip))
        storage->WriteFile(kTombstonesFileName, tombstonesZip);
    }

    RemoteSyncIndex updatedIndex;
    updatedIndex.categories = std::move(nextRemoteIndexEntries);
    std::string const indexJson = glz::write<glz::opts{.prettify = false}>(updatedIndex).value_or("{}");
    std::string indexZip;
    if (CompressStringToZip(indexJson, "index.json", indexZip))
      storage->WriteFile(kRemoteIndexFileName, indexZip);
  }

  storage->Disconnect();

  // 10. Apply changes to BookmarkManager on the UI thread without updating m_localStateId
  if (!categoriesToDeleteLocally.empty() || !localUpserts.empty())
  {
    RunOnGuiThreadAndWait([&]()
    {
      BookmarkManager::RemoteSyncApplyScope applyScope(bmManager);
      if (!categoriesToDeleteLocally.empty())
      {
        auto session = bmManager.GetEditSession();
        for (kml::MarkGroupId delId : categoriesToDeleteLocally)
          session.DeleteBmCategory(delId, true /* permanently */);
      }

      for (auto const & upsert : localUpserts)
        bmManager.ApplySyncedCategory(upsert.existingGroupId, upsert.fileData);
    });
  }

  // 11. Save a local synchronization snapshot with the current lastSyncedStateId
  SaveLocalSnapshot(profile.id, nextSnapshot);

  result.status = SyncStatus::Success;
  result.newLastSyncMs = nowMs;
  return result;
}
}  // namespace

SyncExecutionResult StorageSyncEngine::SyncProfile(BookmarkManager & bmManager, StorageProfile const & profile,
                                                   NameConflictResolution conflictResolution)
{
  std::lock_guard lock(g_syncMutex);
  return SyncProfileLocked(bmManager, profile, conflictResolution);
}

bool StorageSyncEngine::TryAutoSyncAll(
    BookmarkManager & bmManager, AutoSyncTrigger trigger, bool isAutoSyncAllowed,
    std::function<void(std::string const & profileName)> const & onProfileSyncStarted)
{
  if (!isAutoSyncAllowed)
    return false;

  if (!bmManager.IsBookmarksLoaded())
    return false;

  if (!IsNetworkAllowedForAutoSync())
    return false;

  std::unique_lock lock(g_syncMutex, std::try_to_lock);
  if (!lock.owns_lock())
    return false;

  auto const profiles = StorageProfilesManager::Instance().GetProfiles();
  if (profiles.empty())
    return false;

  std::string const currentStateId = bmManager.GetLocalStateId();
  int64_t const nowMs = kml::NowUtcMillis();
  bool anyUpdated = false;

  for (auto const & profile : profiles)
  {
    if (!profile.autoSync || profile.lastSync <= 0)
      continue;

    if (trigger == AutoSyncTrigger::LocalChange)
    {
      LocalSyncSnapshot const prevSnapshot = LoadLocalSnapshot(profile.id);
      if (!prevSnapshot.lastSyncedStateId.empty() && prevSnapshot.lastSyncedStateId == currentStateId)
        continue;
    }
    else if (trigger == AutoSyncTrigger::Periodic)
    {
      uint32_t const rawInterval = profile.autoSyncIntervalMinutes > 0 ? profile.autoSyncIntervalMinutes : 60u;
      uint32_t const intervalMin = std::clamp(rawInterval, 15u, 600u);
      int64_t const intervalMs = static_cast<int64_t>(intervalMin) * 60 * 1000;
      if (nowMs - profile.lastSync < intervalMs)
        continue;
    }

    if (onProfileSyncStarted)
      onProfileSyncStarted(profile.name);

    SyncExecutionResult const res = SyncProfileLocked(bmManager, profile, NameConflictResolution::AskUser);

    if (res.status == SyncStatus::Success)
    {
      StorageProfilesManager::Instance().UpdateLastSync(profile.id, res.newLastSyncMs);
      anyUpdated = true;
    }
    else if (res.status == SyncStatus::Error)
    {
      LOG(LWARNING, ("Auto-sync failed for profile", profile.name, ":", res.errorMessage));
    }
  }

  return anyUpdated;
}
}  // namespace storage_sync
