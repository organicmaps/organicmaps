#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

class BookmarkManager;

namespace storage_sync
{
struct StorageProfile
{
  std::string id;
  std::string name;
  std::string type = "SFTP";
  bool autoSync = true;
  uint32_t autoSyncIntervalMinutes = 60;
  std::string host;
  uint16_t port = 22;
  std::string username;
  std::string password;
  std::string remotePath = "/";
  bool syncAllFolders = true;
  std::vector<std::string> folderIds;
  int64_t lastSync = 0;
};

class ISecretStorage
{
public:
  virtual ~ISecretStorage() = default;
  virtual bool SaveSecret(std::string const & key, std::string const & secret) = 0;
  virtual std::string LoadSecret(std::string const & key) const = 0;
  virtual void DeleteSecret(std::string const & key) = 0;
};

class StorageProfilesManager
{
public:
  static StorageProfilesManager & Instance();

  void SetSecretStorage(std::unique_ptr<ISecretStorage> storage);

  void Load();
  std::vector<StorageProfile> GetProfiles() const;
  bool FindById(std::string const & id, StorageProfile & outProfile) const;

  void SaveProfile(StorageProfile profile);
  void UpdateLastSync(std::string const & id, int64_t lastSyncMs);
  void DeleteProfile(std::string const & id);
  void SetProfilesOrderAndVisibility(std::vector<StorageProfile> const & profiles);

  std::string SerializeAllToJson(bool includeSecrets) const;
  void SaveProfileFromJson(std::string const & profileJson);
  void SaveAllFromJson(std::string const & profilesJson);
  std::string TestConnectionFromJson(std::string const & profileJson) const;
  std::string SyncProfileFromJson(BookmarkManager & bmManager, std::string const & profileId,
                                  std::string const & resolution);

private:
  StorageProfilesManager() = default;
  void PersistToDiskLocked() const;
  std::string SerializeAllToJsonLocked(bool includeSecrets) const;
  std::string GetConfigFilePath() const;

  mutable std::mutex m_mutex;
  std::unique_ptr<ISecretStorage> m_secretStorage;
  std::vector<StorageProfile> m_profiles;
};
}  // namespace storage_sync
