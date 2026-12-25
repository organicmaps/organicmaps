#pragma once

#include "map/storage_profiles.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

class BookmarkManager;

namespace storage_sync
{
enum class SyncStatus
{
  Success,
  ConflictRequired,
  Error
};

enum class NameConflictResolution
{
  AskUser,           // Return ConflictRequired if a non-empty folder with the same name exists
  MergeIntoRemote,   // Move local points/tracks to the server folder, then delete the local ones
  ReplaceWithRemote  // Delete the local folder and keep only the server-side one
};

enum class AutoSyncTrigger
{
  Startup,
  LocalChange,
  Periodic
};

struct NameConflictInfo
{
  std::string folderName;
  std::string localSyncId;
  std::string remoteSyncId;
  size_t localBookmarksCount = 0;
  size_t localTracksCount = 0;
};

struct SyncExecutionResult
{
  SyncStatus status = SyncStatus::Error;
  bool isStorageReadOnly = false;
  size_t totalCheckedCount = 0;
  size_t updatedCount = 0;
  int64_t newLastSyncMs = 0;
  std::string errorMessage;
  std::vector<NameConflictInfo> conflicts;
};

class StorageSyncEngine
{
public:
  // Performs profile synchronization.
  // IMPORTANT: Must be called from a background (non-UI) thread, as it internally uses
  // synchronous task dispatching in Platform::Thread::Gui for working with BookmarkManager.
  static SyncExecutionResult SyncProfile(BookmarkManager & bmManager, StorageProfile const & profile,
                                         NameConflictResolution conflictResolution = NameConflictResolution::AskUser);

  // Silent background synchronization of all eligible profiles (autoSync == true && lastSync > 0).
  // Returns true if at least one profile was successfully synchronized.
  // IMPORTANT: Must be called from a background (non-UI) thread.
  static bool TryAutoSyncAll(
      BookmarkManager & bmManager, AutoSyncTrigger trigger, bool isAutoSyncAllowed = true,
      std::function<void(std::string const & profileName)> const & onProfileSyncStarted = nullptr);
};
}  // namespace storage_sync
