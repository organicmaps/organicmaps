#pragma once

#include "kml/type_utils.hpp"
#include "kml/types.hpp"

#include <chrono>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace storage_sync
{
constexpr int64_t kTombstoneTtlMs = 90LL * 24 * 60 * 60 * 1000;

inline int64_t GetSyncLastChangedMs(kml::Properties const & props)
{
  auto const ts = kml::GetSyncLastChanged(props);
  if (ts == kml::Timestamp{})
    return 0;
  return std::chrono::duration_cast<std::chrono::milliseconds>(ts.time_since_epoch()).count();
}

struct DeletedCategoryEntry
{
  std::string syncId;
  int64_t deletedAt = 0;  // UTC ms
};

struct DeletedItemEntry
{
  std::string categorySyncId;
  std::string itemSyncId;
  int64_t deletedAt = 0;  // UTC ms
};

struct SyncTombstones
{
  std::vector<DeletedCategoryEntry> deletedCategories;
  std::vector<DeletedItemEntry> deletedItems;

  void PruneExpired(int64_t nowMs, int64_t ttlMs = kTombstoneTtlMs);
  bool IsCategoryDeleted(std::string const & categorySyncId, int64_t itemLastChangedMs) const;
  bool IsItemDeleted(std::string const & categorySyncId, std::string const & itemSyncId,
                     int64_t itemLastChangedMs) const;
  void RecordDeletedCategory(std::string const & categorySyncId, int64_t deletedAtMs);
  void RecordDeletedItem(std::string const & categorySyncId, std::string const & itemSyncId, int64_t deletedAtMs);
};

struct CategoryIndexEntry
{
  std::string syncId;
  std::string fileName;
  std::string fingerprint;
};

// Server-side state manifest (.om_sync_index.json) for skipping unchanged folders
struct RemoteSyncIndex
{
  std::vector<CategoryIndexEntry> categories;

  CategoryIndexEntry const * FindBySyncId(std::string const & syncId) const;
  CategoryIndexEntry const * FindByFileName(std::string const & fileName) const;
};

struct CategorySnapshot
{
  std::string syncId;
  std::string remoteFileName;
  std::string fingerprint;
  std::vector<std::string> itemSyncIds;
};

// Local snapshot of the previous synchronization (<SettingsDir>/sync_state_<profileId>.json)
struct LocalSyncSnapshot
{
  std::string lastSyncedStateId;
  std::vector<CategorySnapshot> categories;

  CategorySnapshot const * FindCategory(std::string const & syncId) const;
};

struct MergeCategoryResult
{
  kml::FileData mergedData;
  bool localChanged = false;
  bool remoteChanged = false;
  bool remoteMetadataChanged = false;
};

// Generates a safe filename "<CategoryName>.kmz"
std::string MakeSafeKmzFileName(std::string const & categoryName);

// Calculates a deterministic fingerprint of a category's state based on the syncId and syncLastChanged of all its items
std::string ComputeCategoryFingerprint(kml::FileData const & data);

// Checks whether the category is empty (0 bookmarks and 0 tracks)
bool IsCategoryEmpty(kml::FileData const & data);

// Merges the local and remote versions of a single category based on syncId and syncLastChanged
MergeCategoryResult MergeCategoryData(kml::FileData const & localData, kml::FileData const & remoteData,
                                      SyncTombstones & tombstones, CategorySnapshot const * prevSnapshot,
                                      int64_t nowMs);

// Filters items of a new category based on tombstones
bool FilterNewCategoryByTombstones(kml::FileData & data, SyncTombstones const & tombstones, bool isRemoteSource);
}  // namespace storage_sync
