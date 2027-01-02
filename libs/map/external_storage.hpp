#pragma once

#include "map/storage_profiles.hpp"

#include <memory>
#include <string>
#include <vector>

namespace storage_sync
{
struct StorageResult
{
  bool ok = false;
  std::string errorMessage;

  static StorageResult Success() { return {true, {}}; }
  static StorageResult Error(std::string msg) { return {false, std::move(msg)}; }

  explicit operator bool() const noexcept { return ok; }
};

class IExternalStorage
{
public:
  virtual ~IExternalStorage() = default;

  // Establishing a network connection, SSH handshake, authentication, and starting an SFTP session
  virtual StorageResult Connect() = 0;
  virtual void Disconnect() = 0;
  virtual bool IsConnected() const = 0;

  // Checks for the existence of the base directory (remotePath) and for permissions to create files within it.
  // Returns an error if the folder does not exist, is inaccessible, or a network failure occurs.
  virtual StorageResult IsStorageReadOnly(bool & outIsReadOnly) = 0;

  // Checks whether writing to a specific existing file on the server is prohibited
  // (for example, a shared file from the organizer in a folder where you are permitted to add your own files)
  virtual StorageResult IsFileReadOnly(std::string const & fileName, bool & outIsReadOnly) = 0;

  // Checking server availability, authorization, and the existence of the base remotePath
  virtual StorageResult TestConnection() = 0;

  // Checking for the existence of a file in the target storage directory
  virtual StorageResult FileExists(std::string const & fileName, bool & outExists) = 0;

  // Retrieve a list of filenames (excluding directories, "." and "..") in the base remotePath
  virtual StorageResult ListFiles(std::vector<std::string> & outFileNames) = 0;

  // Downloading the entire file from the base remotePath into a memory buffer
  virtual StorageResult ReadFile(std::string const & fileName, std::string & outContent) = 0;

  // Write the memory buffer to a file at the base remotePath
  virtual StorageResult WriteFile(std::string const & fileName, std::string const & content) = 0;

  // Deleting a file from the base remotePath
  virtual StorageResult DeleteFile(std::string const & fileName) = 0;

  // Factory for creating a client based on profile.type ("SFTP", "WEBDAV", etc.)
  static std::unique_ptr<IExternalStorage> Create(StorageProfile const & profile);
};
}  // namespace storage_sync
