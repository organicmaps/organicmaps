#include "map/external_storage.hpp"

#include "map/sftp_external_storage.hpp"
#include "map/webdav_external_storage.hpp"

namespace storage_sync
{
std::unique_ptr<IExternalStorage> IExternalStorage::Create(StorageProfile const & profile)
{
  if (profile.type == "SFTP")
    return std::make_unique<SftpExternalStorage>(profile);

  if (profile.type == "WEBDAV")
    return std::make_unique<WebDavExternalStorage>(profile);

  return nullptr;
}
}  // namespace storage_sync
