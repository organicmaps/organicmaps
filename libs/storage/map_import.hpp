#pragma once

#include "platform/country_defines.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace storage
{
// The producer runs synchronously on the import worker. Stop when the sink returns false.
using MapImportSink = std::function<bool(void const *, size_t)>;
bool CopyMapFile(std::string const & path, MapImportSink const & sink);

struct MapImportSource
{
  // Local path or provider, never both. The display name stays in the UI.
  std::string m_path;
  std::function<bool(MapImportSink const &)> m_copy;
  // Called on the owner thread to interrupt an active provider read.
  std::function<void()> m_cancel = {};
};

enum class MapImportStatus
{
  Imported,
  AlreadyInstalled,
  NewerInstalled,
  FileTooOld,
  AppTooOld,
  TerrainMismatch,
  InvalidFile,
  ReadError,
  WriteError,
  NoSpace,
  Busy,
  RoutingActive,
  Cancelled
};

struct MapImportResult
{
  MapImportStatus m_status;
  std::string m_id;
  int64_t m_version = 0;
  MapFileType m_type = MapFileType::Map;

  char const * GetMessageKey() const;
};

using MapImportCancel = std::function<void()>;
using MapImportCallback = std::function<void(std::vector<MapImportResult>)>;

struct UnusedTerrain
{
  std::vector<std::string> m_paths;
  uint64_t m_size = 0;
};
}  // namespace storage
