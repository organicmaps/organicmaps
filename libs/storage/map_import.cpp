#include "storage/map_import.hpp"

#include "storage/storage.hpp"
#include "storage/storage_helpers.hpp"

#include "terrain/terrain_serdes.hpp"
#include "terrain/twm_set.hpp"

#include "platform/local_country_file_utils.hpp"
#include "platform/mwm_version.hpp"
#include "platform/platform.hpp"

#include "coding/blake3.hpp"
#include "coding/file_reader.hpp"
#include "coding/internal/file_data.hpp"

#include "base/file_name_utils.hpp"
#include "base/scope_guard.hpp"
#include "base/timer.hpp"

#include "defines.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <string_view>
#include <utility>

namespace storage
{
char const * MapImportResult::GetMessageKey() const
{
  using enum MapImportStatus;
  switch (m_status)
  {
  case Imported: return "map_import_imported";
  case AlreadyInstalled: return "map_import_already_installed";
  case NewerInstalled: return "map_import_newer_installed";
  case FileTooOld: return "map_import_file_too_old";
  case AppTooOld: return "map_import_app_too_old";
  case TerrainMismatch: return "map_import_terrain_mismatch";
  case InvalidFile: return "map_import_invalid_file";
  case ReadError: return "map_import_read_error";
  case WriteError: return "map_import_write_error";
  case NoSpace: return "map_import_no_space";
  case Busy: return "map_import_busy";
  case RoutingActive: return "map_import_routing_active";
  case Cancelled: return "map_import_cancelled";
  }
  UNREACHABLE();
}

bool CopyMapFile(std::string const & path, MapImportSink const & sink)
{
  Platform::EFileType type;
  if (Platform::GetFileType(path, type) != Platform::ERR_OK || type != Platform::EFileType::Regular)
    return false;
  auto * file = std::fopen(path.c_str(), "rb");
  if (!file)
    return false;
  SCOPE_GUARD(close, [&] { std::fclose(file); });
  std::array<char, 64 * 1024> buffer;
  while (auto const count = std::fread(buffer.data(), 1, buffer.size(), file))
    if (!sink(buffer.data(), count))
      return false;
  return std::feof(file) && !std::ferror(file);
}

namespace
{
// Only for rejection messages. The full readers trust directory counts, strings and varints.
bool ReadImportUint(std::string_view & bytes, uint32_t & value)
{
  value = 0;
  for (int shift = 0; shift < 32 && !bytes.empty(); shift += 7)
  {
    auto const byte = static_cast<uint8_t>(bytes.front());
    bytes.remove_prefix(1);
    if (shift == 28 && byte > 15)
      return false;
    value |= static_cast<uint32_t>(byte & 127) << shift;
    if (byte < 128)
      return true;
  }
  return false;
}

MapImportStatus DiagnoseMismatch(FileReader const & file, int64_t version, bool oversized)
{
  using enum MapImportStatus;
  if (file.Size() < sizeof(uint64_t))
    return InvalidFile;
  uint64_t directory;
  file.Read(0, &directory, sizeof(directory));
  if (directory <= sizeof(directory) || (!oversized && directory >= file.Size()))
    return InvalidFile;

  // The generator writes the MWM version first, immediately after the directory offset.
  char prefix[14];  // "MWM\0" and two uint32 varints.
  auto const count = std::min<uint64_t>({sizeof(prefix), file.Size() - 8, directory - 8});
  file.Read(8, prefix, count);
  std::string_view data(prefix, count);
  if (data.starts_with(std::string_view("MWM", 4)))
  {
    data.remove_prefix(4);
    uint32_t format, seconds;
    if (!ReadImportUint(data, format) || !ReadImportUint(data, seconds) || seconds < 1293840000u ||
        seconds >= 4102444800u)  // MWM dates in 2011–2099.
      return InvalidFile;
    auto const date = base::GenerateYYMMDD(seconds);
    if (format > static_cast<uint32_t>(version::Format::lastFormat) || date > version)
      return AppTooOld;
    return date < version ? FileTooOld : InvalidFile;
  }

  // Terrain has no data date. Locate its header by tag and distinguish it from other containers.
  std::array<char, 4096> buffer;
  if (oversized || file.Size() - directory > buffer.size())
    return InvalidFile;
  file.Read(directory, buffer.data(), file.Size() - directory);
  data = {buffer.data(), static_cast<size_t>(file.Size() - directory)};
  uint32_t entries;
  if (!ReadImportUint(data, entries))
    return InvalidFile;
  uint32_t header = 0;
  bool grid = false;
  for (uint32_t i = 0; i < entries; ++i)
  {
    uint32_t length, offset, size;
    if (!ReadImportUint(data, length) || length > data.size())
      return InvalidFile;
    auto const tag = data.substr(0, length);
    data.remove_prefix(length);
    if (!ReadImportUint(data, offset) || !ReadImportUint(data, size) || offset < 8 || offset > directory ||
        size > directory - offset)
      return InvalidFile;
    if (tag == terrain::kHeaderTag && size > 0)
      header = offset;
    if (tag == terrain::kGridTag)
      grid = true;
  }
  if (!header || !grid || !data.empty())
    return InvalidFile;
  uint8_t format;
  file.Read(header, &format, 1);
  if ((format & 15) > terrain::kTinVersion || (format >> 4) > terrain::kRasterVersion)
    return AppTooOld;
  return TerrainMismatch;
}

struct StagedFile
{
  ~StagedFile()
  {
    if (!m_path.empty())
      Platform::RemoveFileIfExists(m_path);
  }

  std::string m_path;
  uint64_t m_size = 0;
  std::string m_hash;
  MapImportStatus m_failure = MapImportStatus::InvalidFile;
};

MapImportStatus WriteFailure()
{
  return errno == ENOSPC ? MapImportStatus::NoSpace : MapImportStatus::WriteError;
}

void StageFile(MapImportSource const & source, std::string const & directory, std::vector<uint64_t> const & sizes,
               int64_t version, base::SharedCancellable const & cancelled, StagedFile & stage)
{
  using enum MapImportStatus;
  uint64_t size = 0;
  if (!source.m_copy)
  {
    Platform::EFileType type;
    if (Platform::GetFileType(source.m_path, type) != Platform::ERR_OK || type != Platform::Regular ||
        !Platform::GetFileSizeByFullPath(source.m_path, size))
    {
      stage.m_failure = ReadError;
      return;
    }
    if (!std::binary_search(sizes.begin(), sizes.end(), size))
    {
      stage.m_failure = DiagnoseMismatch(FileReader(source.m_path), version, false);
      return;
    }
  }

  if (!Platform::IsFileExistsByFullPath(base::GetDirectory(directory)) || !Platform::MkDirRecursively(directory))
  {
    stage.m_failure = WriteError;
    return;
  }
  auto const path =
      base::JoinPath(directory, base::FileNameFromFullPath(GetPlatform().TmpPathForFile("om-import-", ".tmp")));
  std::unique_ptr<std::FILE, decltype(&std::fclose)> output(std::fopen(path.c_str(), "wbx"), std::fclose);
  if (!output)
  {
    stage.m_failure = WriteFailure();
    return;
  }
  stage.m_path = path;
  uint64_t const limit = sizes.empty() ? 0 : sizes.back();
  uint64_t checkedThrough = 0;
  bool oversized = false;
  MapImportSink const write = [&](void const * bytes, size_t count)
  {
    if (cancelled.IsCancelled())
      return false;
    if (count > limit - stage.m_size)
    {
      oversized = true;
      count = static_cast<size_t>(limit - stage.m_size);
    }
    // Providers can return a pipe of unknown length. Recheck periodically as space is consumed.
    if (stage.m_size + count > checkedThrough)
    {
      std::error_code ec;
      auto const available = std::filesystem::space(directory, ec).available;
      if (ec)
      {
        stage.m_failure = WriteError;
        return false;
      }
      auto const remaining = size > stage.m_size ? size - stage.m_size : 0;
      if (available < kMapStorageReserve + std::max<uint64_t>(count, remaining))
      {
        stage.m_failure = NoSpace;
        return false;
      }
      checkedThrough = stage.m_size + std::min<uint64_t>(available - kMapStorageReserve, 4 * 1024 * 1024);
    }
    if (std::fwrite(bytes, 1, count, output.get()) != count)
    {
      stage.m_failure = WriteFailure();
      return false;
    }
    stage.m_size += count;
    return !oversized;
  };
  bool const copied = source.m_copy ? source.m_copy(write) : CopyMapFile(source.m_path, write);
  if (std::fclose(output.release()) != 0)
    stage.m_failure = WriteFailure();
  if (cancelled.IsCancelled() || stage.m_failure != InvalidFile)
    return;
  if (!copied && !oversized)
  {
    stage.m_failure = ReadError;
    return;
  }
  FileReader const reader(path);
  if (reader.Size() != stage.m_size)
  {
    stage.m_failure = WriteError;
    return;
  }
  stage.m_failure = DiagnoseMismatch(reader, version, oversized);
  if (!oversized && std::binary_search(sizes.begin(), sizes.end(), stage.m_size))
    stage.m_hash = coding::Blake3::CalculateMwmBase64(path);
}
}  // namespace

struct Storage::ImportBatch
{
  Storage & m_storage;
  std::vector<MapImportSource> m_sources;
  ImportCallbacks m_callbacks;
  base::SharedCancellable m_cancel;
  MapImportCancel m_interrupt;

  std::vector<MapImportResult> m_results;
  CountriesSet m_deletedMaps;
  std::set<terrain::TerrainId> m_deletedBlocks;
  std::shared_ptr<std::vector<uint64_t> const> m_sizes;

  ImportBatch(Storage & storage, std::vector<MapImportSource> sources, ImportCallbacks callbacks)
    : m_storage(storage)
    , m_sources(std::move(sources))
    , m_callbacks(std::move(callbacks))
  {
    m_results.reserve(m_sources.size());
    auto sizes = std::make_shared<std::vector<uint64_t>>();
    m_storage.m_countries.GetRoot().ForEachInSubtree([&](CountryTree::Node const & node)
    {
      if (node.IsLeaf())
        sizes->push_back(node.Value().GetFile().GetRemoteSize());
    });
    auto const & grid = m_storage.m_terrainGrid;
    for (uint32_t i = 0; i < grid.GetBlocksCount(); ++i)
      sizes->push_back(grid.GetBlock(i).m_size);
    std::sort(sizes->begin(), sizes->end());
    m_sizes = std::move(sizes);
  }

  void Cancel()
  {
    CHECK_THREAD_CHECKER(m_storage.m_threadChecker, ());
    m_cancel.Cancel();
    if (auto interrupt = std::exchange(m_interrupt, {}))
      interrupt();
  }

  MapImportStatus InstallMap(std::string const & path, platform::CountryFile const & country)
  {
    using enum MapImportStatus;
    auto & storage = m_storage;
    auto const & id = country.GetName();
    if (m_deletedMaps.contains(id))
      return Cancelled;
    if (storage.IsMapBusy(id))
      return Busy;
    auto const version = storage.m_currentVersion;
    if (auto local = storage.GetLatestLocalFile(id))
    {
      if (local->GetVersion() > version)
        return NewerInstalled;
      if (local->GetVersion() == version)
        return m_callbacks.m_isLoaded(country) ? AlreadyInstalled : Busy;
    }
    if (auto const old = storage.GetObsoleteMap(id); old && storage.IsMapBusy(old->GetCountryName()))
      return Busy;
    if (m_callbacks.m_routingActive())
      return RoutingActive;

    auto local = platform::PreparePlaceForCountryFiles(version, storage.m_dataDir, country);
    if (!local)
      return WriteError;
    auto const destination = local->GetPath(MapFileType::Map);
    // A deregistered reader may still own the final path. SyncWithDisk also prefers a pending patch.
    if (Platform::IsFileExistsByFullPath(destination) ||
        Platform::IsFileExistsByFullPath(local->GetPath(MapFileType::Diff)) ||
        Platform::IsFileExistsByFullPath(storage.GetFileDownloadPath(id, MapFileType::Diff)))
      return Busy;
    if (!base::RenameFileX(path, destination))
      return WriteError;

    Platform::DisableBackupForFile(destination);
    platform::CountryIndexes::DeleteFromDisk(*local);
    storage.RegisterCountryFiles(local);
    if (!local->OnDisk(MapFileType::Map) || !m_callbacks.m_registerMap(local))
    {
      auto it = storage.m_localFiles.find(id);
      it->second.remove(local);
      if (it->second.empty())
        storage.m_localFiles.erase(it);
      Platform::RemoveFileIfExists(destination);
      return ReadError;
    }
    platform::DeleteDownloadArtifacts(storage.GetFileDownloadPath(id, MapFileType::Map));
#ifdef OMIM_OS_ANDROID
    // The initial World download targets the final name directly.
    if (IsWorldCountryID(id))
    {
      Platform::RemoveFileIfExists(destination + RESUME_FILE_EXTENSION);
      Platform::RemoveFileIfExists(destination + DOWNLOADING_FILE_EXTENSION);
    }
#endif
    storage.m_failedCountries.erase(id);
    storage.RemoveObsoleteMap(id);
    storage.AdoptTerrain(id);
    storage.NotifyStatusChangedForHierarchy(id);
    return Imported;
  }

  MapImportStatus InstallTerrain(std::string const & path, uint32_t index)
  {
    using enum MapImportStatus;
    auto & storage = m_storage;
    auto const & block = storage.m_terrainGrid.GetBlock(index);
    if (m_deletedBlocks.contains(block.m_id))
      return Cancelled;
    bool const installed = storage.IsTerrainOnDisk(index);
    auto const destination =
        platform::GetFilePath(block.m_version, storage.m_dataDir, block.m_id, MapFileType::Terrain);
    if (!installed)
    {
      if (storage.IsTerrainQueued(index))
        return Busy;
      for (auto const & [id, local] : storage.m_localTerrainFiles)
      {
        auto const & file = local.m_file;
        if (id != block.m_id && !terrain::IsInteriorOverlap(file.m_rect, block.m_rect))
          continue;
        if (file.m_version >= block.m_version)
          return file.m_version > block.m_version ? NewerInstalled : Busy;
      }
      if (Platform::IsFileExistsByFullPath(destination))
        return Busy;
      if (!Platform::MkDirRecursively(base::GetDirectory(destination)))
        return WriteError;
    }

    auto const regions = storage.m_terrainGrid.GetRegions(index);
    bool const standalone = std::none_of(regions.begin(), regions.end(),
                                         [&](auto const & id) { return storage.GetInstalledLocalFile(id); });
    // Reopening a block left by a cancelled download explicitly retains it too.
    auto const marker = destination + TERRAIN_KEEP_EXT;
    if (standalone && !Platform::IsFileExistsByFullPath(marker))
    {
      auto * file = std::fopen(marker.c_str(), "wbx");
      if (!file || std::fclose(file) != 0)
        return WriteFailure();
      Platform::DisableBackupForFile(marker);
    }
    if (installed)
      return AlreadyInstalled;
    if (!storage.PublishTerrain(path, destination, block))
    {
      if (standalone)
        Platform::RemoveFileIfExists(marker);
      return WriteError;
    }
    platform::DeleteDownloadArtifacts(storage.GetTerrainReadyPath(block));
    storage.m_terrainRequests.erase(index);
    if (regions.empty())
      storage.NotifyStatusChanged(storage.GetRootId());
    else
      storage.NotifyStatusChangedForHierarchy(regions);
    return Imported;
  }

  MapImportResult Publish(StagedFile const & stage)
  {
    using enum MapImportStatus;
    auto & storage = m_storage;
    auto const version = storage.m_currentVersion;
    if (stage.m_hash.empty())
      return {stage.m_failure, {}, version};

    // The same country can have multiple parents. Include the two World leaves, exclude custom files.
    platform::CountryFile const * map = nullptr;
    bool ambiguous = false;
    storage.m_countries.GetRoot().ForEachInSubtree([&](CountryTree::Node const & node)
    {
      auto const & file = node.Value().GetFile();
      if (node.IsLeaf() && file.GetRemoteSize() == stage.m_size && file.GetHash() == stage.m_hash)
      {
        if (map && map->GetName() != file.GetName())
          ambiguous = true;
        map = &file;
      }
    });
    auto const & grid = storage.m_terrainGrid;
    std::optional<uint32_t> index;
    for (uint32_t i = 0; i < grid.GetBlocksCount(); ++i)
    {
      auto const & block = grid.GetBlock(i);
      if (block.m_size == stage.m_size && block.m_hash == stage.m_hash)
      {
        if (map || index)
          return {InvalidFile, {}};
        index = i;
      }
    }
    if (ambiguous)
      return {InvalidFile, {}};

    storage.m_isImporting = true;
    SCOPE_GUARD(reset, [&] { storage.m_isImporting = false; });
    if (map)
      return {InstallMap(stage.m_path, *map), map->GetName(), version};
    if (index)
    {
      auto const & block = grid.GetBlock(*index);
      return {InstallTerrain(stage.m_path, *index), block.m_id, block.m_version, MapFileType::Terrain};
    }
    return {stage.m_failure, {}, version};
  }

  void FinishItem(StagedFile const & stage)
  {
    auto & storage = m_storage;
    CHECK_THREAD_CHECKER(storage.m_threadChecker, ());
    m_interrupt = {};
    if (!m_cancel.IsCancelled())
      m_results.push_back(Publish(stage));
    if (m_cancel.IsCancelled())
      m_results.resize(m_sources.size(), {MapImportStatus::Cancelled, {}});
    bool const done = m_results.size() == m_sources.size();
    if (done)
      storage.m_imports.pop_front();
    if (!storage.m_imports.empty())
      storage.StartNextImport();
    if (done)
      m_callbacks.m_complete(std::move(m_results));
  }
};

Storage::~Storage()
{
  if (!m_imports.empty())
    CancelMapImports();
}

void Storage::StartNextImport()
{
  auto & batch = *m_imports.front();
  auto & source = batch.m_sources[batch.m_results.size()];
  batch.m_interrupt = std::move(source.m_cancel);
  auto const posted = m_importWorker->Push(
      [weak = std::weak_ptr(m_imports.front()), source = std::move(source), directory = GetImportDir(),
       sizes = batch.m_sizes, version = m_currentVersion, cancel = batch.m_cancel]
  {
    auto stage = std::make_shared<StagedFile>();
    if (!cancel.IsCancelled())
    {
      try
      {
        StageFile(source, directory, *sizes, version, cancel, *stage);
      }
      catch (Reader::Exception const &)
      {
        stage->m_failure = MapImportStatus::ReadError;
      }
    }
    GetPlatform().RunTask(Platform::Thread::Gui, [weak, stage]
    {
      // Storage owns the only persistent reference, including while a provider is blocked.
      if (auto batch = weak.lock())
        batch->FinishItem(*stage);
    });
  });
  CHECK(posted.m_isSuccess, ());
}

MapImportCancel Storage::ImportMaps(std::vector<MapImportSource> sources, ImportCallbacks callbacks)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  ASSERT(!sources.empty() && callbacks.m_routingActive && callbacks.m_isLoaded && callbacks.m_registerMap &&
             callbacks.m_complete,
         ());
  auto batch = std::make_shared<ImportBatch>(*this, std::move(sources), std::move(callbacks));
  // A slow file provider must not serialize unrelated bookmark saves and download validation.
  if (!m_importWorker)
    m_importWorker = std::make_unique<base::DelayedThreadPool>();
  m_imports.push_back(batch);
  if (m_imports.size() == 1)
    StartNextImport();
  return [weak = std::weak_ptr(batch)]
  {
    if (auto active = weak.lock())
      active->Cancel();
  };
}

void Storage::CleanupMapImports() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  ASSERT(m_imports.empty(), ());
  auto const dir = GetImportDir();
  if (!Platform::IsFileExistsByFullPath(dir))
    return;
  Platform::FilesList files;
  Platform::GetFilesByRegExp(dir, R"(^om-import-[a-z0-9]{8}\.tmp$)", files);
  for (auto const & name : files)
    Platform::RemoveFileIfExists(base::JoinPath(dir, name));
}

void Storage::CancelMapImports()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  for (auto const & batch : m_imports)
    batch->Cancel();
}

void Storage::InvalidateImports(CountryId const & countryId)
{
  if (m_imports.empty())
    return;
  ForEachInSubtree(countryId, [&](CountryId const & id, bool group)
  {
    if (group)
      return;
    for (auto const & batch : m_imports)
    {
      batch->m_deletedMaps.insert(id);
      if (auto const * coverage = m_terrainGrid.FindCoverage(id))
        for (auto index : *coverage)
          batch->m_deletedBlocks.insert(m_terrainGrid.GetBlock(index).m_id);
    }
  });
}

UnusedTerrain Storage::GetUnusedTerrain()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  UnusedTerrain unused;
  if (m_localTerrainFiles.empty() || m_terrainGrid.IsEmpty())
    return unused;

  auto wanted = GetWantedTerrainBlocks({});
  for (auto const & id : GetPendingTerrainQueue())
    if (auto const * indices = m_terrainGrid.FindCoverage(id))
      wanted.insert(indices->begin(), indices->end());

  for (auto const & [id, local] : m_localTerrainFiles)
  {
    auto const index = m_terrainGrid.FindIndex(id);
    if (index && m_terrainGrid.GetBlock(*index).m_version == local.m_file.m_version)
    {
      if (wanted.contains(*index))
        continue;
    }
    else if (std::any_of(wanted.begin(), wanted.end(), [&](uint32_t i)
    { return terrain::IsInteriorOverlap(local.m_file.m_rect, m_terrainGrid.GetBlock(i).m_rect); }))
      continue;
    unused.m_paths.push_back(local.m_file.m_path);
    unused.m_size += local.m_size;
  }
  return unused;
}

void Storage::DeleteUnusedTerrain(std::vector<std::string> const & paths)
{
  // Both the installed regions and the chosen block versions can change during confirmation.
  std::set<std::string> const confirmed(paths.begin(), paths.end());
  std::vector<terrain::TerrainId> ids;
  CountriesSet affected{GetRootId()};
  for (auto const & path : GetUnusedTerrain().m_paths)
  {
    if (!confirmed.contains(path))
      continue;
    auto const id = base::GetNameFromFullPathWithoutExt(path);
    ids.push_back(id);
    for (auto const & batch : m_imports)
      batch->m_deletedBlocks.insert(id);
    if (auto const index = m_terrainGrid.FindIndex(id))
      affected.merge(m_terrainGrid.GetRegions(*index));
  }
  if (ids.empty())
    return;
  m_isImporting = true;
  SCOPE_GUARD(reset, [&] { m_isImporting = false; });
  DeleteTerrainFiles(ids);
  NotifyStatusChangedForHierarchy(affected);
}
}  // namespace storage
