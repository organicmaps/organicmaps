#include "map/kml_sync_merger.hpp"

#include "kml/type_utils.hpp"

#include "base/string_utils.hpp"

#include <algorithm>
#include <cstdio>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace storage_sync
{
namespace
{
template <typename TItem>
std::string GetItemSyncId(TItem const & item)
{
  return kml::GetSyncId(item.m_properties);
}

template <typename TItem>
int64_t GetItemLastChanged(TItem const & item)
{
  return GetSyncLastChangedMs(item.m_properties);
}

template <typename TItem>
bool AreItemsEqual(TItem const & a, TItem const & b)
{
  int64_t const tsA = GetItemLastChanged(a);
  int64_t const tsB = GetItemLastChanged(b);
  if (tsA != 0 || tsB != 0)
    return tsA == tsB;
  return a == b;
}

void Fnv1aUpdate(uint64_t & hash, std::string_view data)
{
  constexpr uint64_t kPrime = 1099511628211ULL;
  for (unsigned char ch : data)
  {
    hash ^= static_cast<uint64_t>(ch);
    hash *= kPrime;
  }
  hash ^= 0xFFULL;
  hash *= kPrime;
}
}  // namespace

void SyncTombstones::PruneExpired(int64_t nowMs, int64_t ttlMs)
{
  int64_t const cutoff = nowMs - ttlMs;

  std::erase_if(deletedCategories, [cutoff](DeletedCategoryEntry const & e) { return e.deletedAt < cutoff; });

  std::erase_if(deletedItems, [cutoff](DeletedItemEntry const & e) { return e.deletedAt < cutoff; });
}

bool SyncTombstones::IsCategoryDeleted(std::string const & categorySyncId, int64_t itemLastChangedMs) const
{
  for (auto const & entry : deletedCategories)
    if (entry.syncId == categorySyncId)
      return entry.deletedAt >= itemLastChangedMs;
  return false;
}

bool SyncTombstones::IsItemDeleted(std::string const & categorySyncId, std::string const & itemSyncId,
                                   int64_t itemLastChangedMs) const
{
  for (auto const & entry : deletedItems)
    if (entry.categorySyncId == categorySyncId && entry.itemSyncId == itemSyncId)
      return entry.deletedAt >= itemLastChangedMs;
  return false;
}

void SyncTombstones::RecordDeletedCategory(std::string const & categorySyncId, int64_t deletedAtMs)
{
  for (auto & entry : deletedCategories)
  {
    if (entry.syncId == categorySyncId)
    {
      entry.deletedAt = std::max(entry.deletedAt, deletedAtMs);
      return;
    }
  }
  deletedCategories.push_back({categorySyncId, deletedAtMs});
}

void SyncTombstones::RecordDeletedItem(std::string const & categorySyncId, std::string const & itemSyncId,
                                       int64_t deletedAtMs)
{
  for (auto & entry : deletedItems)
  {
    if (entry.categorySyncId == categorySyncId && entry.itemSyncId == itemSyncId)
    {
      entry.deletedAt = std::max(entry.deletedAt, deletedAtMs);
      return;
    }
  }
  deletedItems.push_back({categorySyncId, itemSyncId, deletedAtMs});
}

CategoryIndexEntry const * RemoteSyncIndex::FindBySyncId(std::string const & syncId) const
{
  for (auto const & entry : categories)
    if (entry.syncId == syncId)
      return &entry;
  return nullptr;
}

CategoryIndexEntry const * RemoteSyncIndex::FindByFileName(std::string const & fileName) const
{
  for (auto const & entry : categories)
    if (entry.fileName == fileName)
      return &entry;
  return nullptr;
}

CategorySnapshot const * LocalSyncSnapshot::FindCategory(std::string const & syncId) const
{
  for (auto const & cat : categories)
    if (cat.syncId == syncId)
      return &cat;
  return nullptr;
}

std::string MakeSafeKmzFileName(std::string const & categoryName)
{
  std::string safeName;
  safeName.reserve(categoryName.size() + 4);

  for (char ch : categoryName)
  {
    switch (ch)
    {
    case '/':
    case '\\':
    case ':':
    case '*':
    case '?':
    case '"':
    case '<':
    case '>':
    case '|': safeName.push_back('_'); break;
    default:
      if (static_cast<unsigned char>(ch) >= 32)
        safeName.push_back(ch);
      break;
    }
  }

  strings::Trim(safeName);
  while (!safeName.empty() && safeName.back() == '.')
    safeName.pop_back();

  if (safeName.empty())
    safeName = "Bookmarks";

  return safeName + ".kmz";
}

std::string ComputeCategoryFingerprint(kml::FileData const & data)
{
  uint64_t hash = 14695981039346656037ULL;

  Fnv1aUpdate(hash, kml::GetSyncId(data.m_categoryData.m_properties));
  Fnv1aUpdate(hash, std::to_string(GetSyncLastChangedMs(data.m_categoryData.m_properties)));

  auto nameIt = data.m_categoryData.m_name.find(kml::kDefaultLang);
  if (nameIt != data.m_categoryData.m_name.end())
    Fnv1aUpdate(hash, nameIt->second);

  std::vector<std::pair<std::string, int64_t>> items;
  items.reserve(data.m_bookmarksData.size() + data.m_tracksData.size());

  for (auto const & bm : data.m_bookmarksData)
    items.emplace_back("B:" + GetItemSyncId(bm), GetItemLastChanged(bm));

  for (auto const & trk : data.m_tracksData)
    items.emplace_back("T:" + GetItemSyncId(trk), GetItemLastChanged(trk));

  std::sort(items.begin(), items.end());
  for (auto const & [id, ts] : items)
  {
    Fnv1aUpdate(hash, id);
    Fnv1aUpdate(hash, std::to_string(ts));
  }

  char buf[17];
  std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(hash));
  return std::string(buf, 16);
}

bool IsCategoryEmpty(kml::FileData const & data)
{
  return data.m_bookmarksData.empty() && data.m_tracksData.empty();
}

MergeCategoryResult MergeCategoryData(kml::FileData const & localData, kml::FileData const & remoteData,
                                      SyncTombstones & tombstones, CategorySnapshot const * prevSnapshot, int64_t nowMs)
{
  MergeCategoryResult result;
  std::string const catSyncId = kml::GetSyncId(localData.m_categoryData.m_properties);

  int64_t const localCatTs = GetSyncLastChangedMs(localData.m_categoryData.m_properties);
  int64_t const remoteCatTs = GetSyncLastChangedMs(remoteData.m_categoryData.m_properties);

  if (remoteCatTs > localCatTs)
  {
    result.mergedData.m_categoryData = remoteData.m_categoryData;
    result.mergedData.m_categoryData.m_id = localData.m_categoryData.m_id;
    result.localChanged = true;
  }
  else
  {
    result.mergedData.m_categoryData = localData.m_categoryData;
    if (localCatTs > remoteCatTs)
    {
      result.remoteChanged = true;
      result.remoteMetadataChanged = true;
    }
  }

  std::unordered_set<std::string> prevItemIds;
  if (prevSnapshot != nullptr)
    prevItemIds.insert(prevSnapshot->itemSyncIds.begin(), prevSnapshot->itemSyncIds.end());

  auto mergeCollection = [&]<typename TItem>(std::vector<TItem> const & localItems,
                                             std::vector<TItem> const & remoteItems, std::vector<TItem> & outMerged)
  {
    std::unordered_map<std::string, TItem const *> localById;
    std::unordered_map<std::string, TItem const *> remoteById;

    for (auto const & item : localItems)
    {
      std::string const id = GetItemSyncId(item);
      if (!id.empty())
        localById[id] = &item;
    }

    for (auto const & item : remoteItems)
    {
      std::string const id = GetItemSyncId(item);
      if (!id.empty())
        remoteById[id] = &item;
    }

    for (auto const & [rId, rItemPtr] : remoteById)
    {
      if (localById.find(rId) == localById.end() && prevItemIds.contains(rId))
      {
        int64_t const remoteTs = GetItemLastChanged(*rItemPtr);
        if (nowMs >= remoteTs)
          tombstones.RecordDeletedItem(catSyncId, rId, nowMs);
      }
    }

    std::unordered_set<std::string> processedIds;

    for (auto const & lItem : localItems)
    {
      std::string const id = GetItemSyncId(lItem);
      if (id.empty())
      {
        outMerged.push_back(lItem);
        result.remoteChanged = true;
        continue;
      }

      processedIds.insert(id);
      int64_t const localTs = GetItemLastChanged(lItem);

      if (tombstones.IsItemDeleted(catSyncId, id, localTs))
      {
        result.localChanged = true;
        continue;
      }

      auto const rIt = remoteById.find(id);
      if (rIt == remoteById.end())
      {
        outMerged.push_back(lItem);
        result.remoteChanged = true;
      }
      else
      {
        TItem const & rItem = *(rIt->second);
        int64_t const remoteTs = GetItemLastChanged(rItem);
        if (remoteTs > localTs)
        {
          outMerged.push_back(rItem);
          result.localChanged = true;
        }
        else
        {
          outMerged.push_back(lItem);
          if (localTs > remoteTs || !AreItemsEqual(lItem, rItem))
            result.remoteChanged = true;
        }
      }
    }

    for (auto const & rItem : remoteItems)
    {
      std::string const id = GetItemSyncId(rItem);
      if (!id.empty() && processedIds.contains(id))
        continue;

      int64_t const remoteTs = GetItemLastChanged(rItem);
      if (!id.empty() && tombstones.IsItemDeleted(catSyncId, id, remoteTs))
      {
        result.remoteChanged = true;
        continue;
      }

      outMerged.push_back(rItem);
      result.localChanged = true;
    }
  };

  mergeCollection(localData.m_bookmarksData, remoteData.m_bookmarksData, result.mergedData.m_bookmarksData);
  mergeCollection(localData.m_tracksData, remoteData.m_tracksData, result.mergedData.m_tracksData);

  return result;
}

bool FilterNewCategoryByTombstones(kml::FileData & data, SyncTombstones const & tombstones, bool isRemoteSource)
{
  std::string const catSyncId = kml::GetSyncId(data.m_categoryData.m_properties);
  if (catSyncId.empty())
    return false;

  bool changed = false;

  auto filterVec = [&]<typename TItem>(std::vector<TItem> & items)
  {
    size_t const before = items.size();
    std::erase_if(items, [&](TItem const & item)
    {
      std::string const id = GetItemSyncId(item);
      if (id.empty())
        return false;
      return tombstones.IsItemDeleted(catSyncId, id, GetItemLastChanged(item));
    });
    if (items.size() != before)
      changed = true;
  };

  filterVec(data.m_bookmarksData);
  filterVec(data.m_tracksData);

  static_cast<void>(isRemoteSource);
  return changed;
}
}  // namespace storage_sync
