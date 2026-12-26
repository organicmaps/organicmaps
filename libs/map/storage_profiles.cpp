#include "map/storage_profiles.hpp"
#include "map/external_storage.hpp"
#include "map/storage_sync_engine.hpp"

#include "platform/platform.hpp"

#include "coding/file_reader.hpp"
#include "coding/file_writer.hpp"

#include "base/file_name_utils.hpp"
#include "base/logging.hpp"

#include <algorithm>
#include <glaze/glaze.hpp>

namespace storage_sync
{
struct SyncConflictResponseItem
{
  std::string folderName;
  size_t bookmarksCount = 0;
  size_t tracksCount = 0;
};

struct SyncProfileResponse
{
  std::string status = "error";  // "success", "conflict", "error"
  bool isReadOnly = false;
  size_t totalCount = 0;
  size_t updatedCount = 0;
  int64_t lastSync = 0;
  std::string error;
  std::vector<SyncConflictResponseItem> conflicts;
};

struct ConnectionTestResult
{
  bool ok = false;
  bool readOnly = false;
  std::string error;
};

struct PublicStorageProfile
{
  std::string id;
  std::string name;
  std::string type;
  bool autoSync = true;
  uint32_t autoSyncIntervalMinutes = 60;
  std::string host;
  uint16_t port = 22;
  std::string username;
  std::string remotePath;
  bool syncAllFolders = true;
  std::vector<std::string> folderIds;
  int64_t lastSync = 0;
};

namespace
{
constexpr char const * kProfilesFileName = "storage_profiles.json";
constexpr uint32_t kMinAutoSyncIntervalMinutes = 15;
constexpr uint32_t kMaxAutoSyncIntervalMinutes = 600;
constexpr uint32_t kDefaultAutoSyncIntervalMinutes = 60;

uint32_t NormalizeAutoSyncIntervalMinutes(uint32_t minutes)
{
  if (minutes == 0)
    return kDefaultAutoSyncIntervalMinutes;
  return std::clamp(minutes, kMinAutoSyncIntervalMinutes, kMaxAutoSyncIntervalMinutes);
}

PublicStorageProfile ToPublic(StorageProfile const & p)
{
  return {p.id,        p.name,    p.type,     p.autoSync,   p.autoSyncIntervalMinutes,
          p.host,      p.port,    p.username, p.remotePath, p.syncAllFolders,
          p.folderIds, p.lastSync};
}

StorageProfile FromPublic(PublicStorageProfile const & pub)
{
  StorageProfile p;
  p.id = pub.id;
  p.name = pub.name;
  p.type = pub.type;
  p.autoSync = pub.autoSync;
  p.autoSyncIntervalMinutes = NormalizeAutoSyncIntervalMinutes(pub.autoSyncIntervalMinutes);
  p.host = pub.host;
  p.port = pub.port;
  p.username = pub.username;
  p.remotePath = pub.remotePath;
  p.syncAllFolders = pub.syncAllFolders;
  p.folderIds = pub.folderIds;
  p.lastSync = pub.lastSync;
  return p;
}
}  // namespace

StorageProfilesManager & StorageProfilesManager::Instance()
{
  static StorageProfilesManager instance;
  return instance;
}

void StorageProfilesManager::SetSecretStorage(std::unique_ptr<ISecretStorage> storage)
{
  std::lock_guard lock(m_mutex);
  m_secretStorage = std::move(storage);
}

std::string StorageProfilesManager::GetConfigFilePath() const
{
  return base::JoinPath(GetPlatform().SettingsDir(), kProfilesFileName);
}

void StorageProfilesManager::Load()
{
  std::lock_guard lock(m_mutex);
  m_profiles.clear();

  std::string const path = GetConfigFilePath();
  if (!GetPlatform().IsFileExistsByFullPath(path))
    return;

  try
  {
    std::string content;
    FileReader(path).ReadAsString(content);

    std::vector<PublicStorageProfile> publicList;
    auto const err = glz::read<glz::opts{.error_on_missing_keys = false}>(publicList, content);
    if (err)
    {
      LOG(LERROR, ("Failed to parse storage_profiles.json:", glz::format_error(err, content)));
      return;
    }

    for (auto const & pub : publicList)
    {
      StorageProfile p = FromPublic(pub);
      if (!p.id.empty() && m_secretStorage)
        p.password = m_secretStorage->LoadSecret(p.id);
      m_profiles.push_back(std::move(p));
    }
  }
  catch (RootException const & ex)
  {
    LOG(LERROR, ("Failed to load storage profiles:", ex.Msg()));
  }
}

std::vector<StorageProfile> StorageProfilesManager::GetProfiles() const
{
  std::lock_guard lock(m_mutex);
  return m_profiles;
}

bool StorageProfilesManager::FindById(std::string const & id, StorageProfile & outProfile) const
{
  std::lock_guard lock(m_mutex);
  for (auto const & p : m_profiles)
  {
    if (p.id == id)
    {
      outProfile = p;
      return true;
    }
  }
  return false;
}

void StorageProfilesManager::SaveProfile(StorageProfile profile)
{
  profile.autoSyncIntervalMinutes = NormalizeAutoSyncIntervalMinutes(profile.autoSyncIntervalMinutes);

  std::lock_guard lock(m_mutex);
  if (m_secretStorage && !profile.id.empty())
    m_secretStorage->SaveSecret(profile.id, profile.password);

  bool updated = false;
  for (auto & existing : m_profiles)
  {
    if (existing.id == profile.id)
    {
      existing = std::move(profile);
      updated = true;
      break;
    }
  }
  if (!updated)
    m_profiles.push_back(std::move(profile));

  PersistToDiskLocked();
}

void StorageProfilesManager::UpdateLastSync(std::string const & id, int64_t lastSyncMs)
{
  std::lock_guard lock(m_mutex);
  for (auto & existing : m_profiles)
  {
    if (existing.id == id)
    {
      existing.lastSync = lastSyncMs;
      PersistToDiskLocked();
      return;
    }
  }
}

void StorageProfilesManager::DeleteProfile(std::string const & id)
{
  std::lock_guard lock(m_mutex);
  for (auto it = m_profiles.begin(); it != m_profiles.end(); ++it)
  {
    if (it->id == id)
    {
      if (m_secretStorage)
        m_secretStorage->DeleteSecret(id);
      m_profiles.erase(it);
      PersistToDiskLocked();
      return;
    }
  }
}

void StorageProfilesManager::SetProfilesOrderAndVisibility(std::vector<StorageProfile> const & profiles)
{
  std::lock_guard lock(m_mutex);
  m_profiles = profiles;
  for (auto & p : m_profiles)
    p.autoSyncIntervalMinutes = NormalizeAutoSyncIntervalMinutes(p.autoSyncIntervalMinutes);
  PersistToDiskLocked();
}

std::string StorageProfilesManager::SerializeAllToJson(bool includeSecrets) const
{
  std::lock_guard lock(m_mutex);
  return SerializeAllToJsonLocked(includeSecrets);
}

std::string StorageProfilesManager::SerializeAllToJsonLocked(bool includeSecrets) const
{
  if (includeSecrets)
    return glz::write_json(m_profiles).value_or("[]");

  std::vector<PublicStorageProfile> publicList;
  publicList.reserve(m_profiles.size());
  for (auto const & p : m_profiles)
    publicList.push_back(ToPublic(p));

  return glz::write<glz::opts{.prettify = true}>(publicList).value_or("[]");
}

void StorageProfilesManager::SaveProfileFromJson(std::string const & profileJson)
{
  StorageProfile profile;
  auto const err = glz::read<glz::opts{.error_on_missing_keys = false}>(profile, profileJson);
  if (err)
  {
    LOG(LERROR, ("Failed to parse profile JSON:", glz::format_error(err, profileJson)));
    return;
  }
  SaveProfile(std::move(profile));
}

void StorageProfilesManager::SaveAllFromJson(std::string const & profilesJson)
{
  std::vector<StorageProfile> list;
  auto const err = glz::read<glz::opts{.error_on_missing_keys = false}>(list, profilesJson);
  if (err)
  {
    LOG(LERROR, ("Failed to parse profiles list JSON:", glz::format_error(err, profilesJson)));
    return;
  }
  SetProfilesOrderAndVisibility(list);
}

void StorageProfilesManager::PersistToDiskLocked() const
{
  std::string const json = SerializeAllToJsonLocked(false);
  try
  {
    FileWriter writer(GetConfigFilePath());
    writer.Write(json.data(), json.size());
  }
  catch (RootException const & ex)
  {
    LOG(LERROR, ("Failed to save storage profiles:", ex.Msg()));
  }
}

std::string StorageProfilesManager::TestConnectionFromJson(std::string const & profileJson) const
{
  ConnectionTestResult response;

  StorageProfile profile;
  auto const err = glz::read<glz::opts{.error_on_missing_keys = false}>(profile, profileJson);
  if (err)
  {
    response.error = "Invalid profile data: " + glz::format_error(err, profileJson);
    return glz::write_json(response).value_or(R"({"ok":false,"error":"Serialization error"})");
  }

  auto storage = IExternalStorage::Create(profile);
  if (!storage)
  {
    response.error = "Unsupported storage type: " + profile.type;
    return glz::write_json(response).value_or(R"({"ok":false,"error":"Serialization error"})");
  }

  auto res = storage->Connect();
  if (!res)
  {
    response.error = std::move(res.errorMessage);
    return glz::write_json(response).value_or(R"({"ok":false,"error":"Serialization error"})");
  }

  bool isReadOnly = false;
  res = storage->IsStorageReadOnly(isReadOnly);
  storage->Disconnect();

  if (!res)
  {
    response.error = std::move(res.errorMessage);
    return glz::write_json(response).value_or(R"({"ok":false,"error":"Serialization error"})");
  }

  response.ok = true;
  response.readOnly = isReadOnly;
  return glz::write_json(response).value_or(R"({"ok":true})");
}

std::string StorageProfilesManager::SyncProfileFromJson(BookmarkManager & bmManager, std::string const & profileId,
                                                        std::string const & resolution)
{
  SyncProfileResponse response;

  StorageProfile profile;
  if (!FindById(profileId, profile))
  {
    response.error = "Storage profile not found";
    return glz::write_json(response).value_or(R"({"status":"error","error":"Profile not found"})");
  }

  NameConflictResolution conflictRes = NameConflictResolution::AskUser;
  if (resolution == "merge")
    conflictRes = NameConflictResolution::MergeIntoRemote;
  else if (resolution == "replace")
    conflictRes = NameConflictResolution::ReplaceWithRemote;

  auto execRes = StorageSyncEngine::SyncProfile(bmManager, profile, conflictRes);

  if (execRes.status == SyncStatus::ConflictRequired)
  {
    response.status = "conflict";
    for (auto const & c : execRes.conflicts)
      response.conflicts.push_back({c.folderName, c.localBookmarksCount, c.localTracksCount});
    return glz::write_json(response).value_or(R"({"status":"conflict"})");
  }

  if (execRes.status != SyncStatus::Success)
  {
    response.status = "error";
    response.error = std::move(execRes.errorMessage);
    return glz::write_json(response).value_or(R"({"status":"error","error":"Sync failed"})");
  }

  UpdateLastSync(profile.id, execRes.newLastSyncMs);

  response.status = "success";
  response.isReadOnly = execRes.isStorageReadOnly;
  response.totalCount = execRes.totalCheckedCount;
  response.updatedCount = execRes.updatedCount;
  response.lastSync = execRes.newLastSyncMs;

  return glz::write_json(response).value_or(R"({"status":"success"})");
}
}  // namespace storage_sync
