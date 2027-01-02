#pragma once

#include "map/external_storage.hpp"
#include "map/storage_profiles.hpp"

#include <string>

namespace storage_sync
{
class WebDavExternalStorage : public IExternalStorage
{
public:
  explicit WebDavExternalStorage(StorageProfile profile);
  ~WebDavExternalStorage() override = default;

  StorageResult Connect() override;
  void Disconnect() override;
  bool IsConnected() const override;

  StorageResult TestConnection() override;

  StorageResult IsStorageReadOnly(bool & outIsReadOnly) override;
  StorageResult IsFileReadOnly(std::string const & fileName, bool & outIsReadOnly) override;

  StorageResult ListFiles(std::vector<std::string> & outFiles) override;
  StorageResult FileExists(std::string const & fileName, bool & outExists) override;
  StorageResult ReadFile(std::string const & fileName, std::string & outContent) override;
  StorageResult WriteFile(std::string const & fileName, std::string const & content) override;
  StorageResult DeleteFile(std::string const & fileName) override;

private:
  std::string BuildBaseDirectoryUrl() const;
  std::string BuildItemUrl(std::string const & relativeOrFileName) const;
  std::string EncodePathSegments(std::string const & rawPath) const;
  StorageResult EnsureDirectoryExists();

  StorageProfile m_profile;
  std::string m_baseDirUrl;
  bool m_connected = false;
};
}  // namespace storage_sync
