#pragma once

#include "map/external_storage.hpp"

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

struct _LIBSSH2_SESSION;
struct _LIBSSH2_SFTP;

namespace storage_sync
{
class SftpExternalStorage final : public IExternalStorage
{
public:
  explicit SftpExternalStorage(StorageProfile profile);
  ~SftpExternalStorage() override;

  StorageResult Connect() override;
  void Disconnect() override;
  bool IsConnected() const override;

  StorageResult IsStorageReadOnly(bool & outIsReadOnly) override;
  StorageResult IsFileReadOnly(std::string const & fileName, bool & outIsReadOnly) override;

  StorageResult TestConnection() override;
  StorageResult FileExists(std::string const & fileName, bool & outExists) override;
  StorageResult ListFiles(std::vector<std::string> & outFileNames) override;
  StorageResult ReadFile(std::string const & fileName, std::string & outContent) override;
  StorageResult WriteFile(std::string const & fileName, std::string const & content) override;
  StorageResult DeleteFile(std::string const & fileName) override;

private:
  using NativeSocket = std::uintptr_t;
  static constexpr NativeSocket kInvalidSocket = std::numeric_limits<NativeSocket>::max();

  std::string BuildRemoteFilePath(std::string const & fileName) const;
  std::string GetLastSshError(std::string const & prefix) const;
  std::string GetLastSftpError(std::string const & prefix) const;

  StorageProfile m_profile;
  NativeSocket m_socket = kInvalidSocket;
  _LIBSSH2_SESSION * m_session = nullptr;
  _LIBSSH2_SFTP * m_sftpSession = nullptr;
  std::string m_realRemotePath;
};
}  // namespace storage_sync
