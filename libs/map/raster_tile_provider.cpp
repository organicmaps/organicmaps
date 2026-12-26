#include "map/raster_tile_provider.hpp"

#include "platform/http_client.hpp"
#include "platform/platform.hpp"

#include "coding/blake3.hpp"
#include "coding/file_writer.hpp"
#include "coding/hex.hpp"
#include "coding/internal/file_data.hpp"

#include "geometry/mercator.hpp"

#include "base/assert.hpp"
#include "base/exception.hpp"
#include "base/logging.hpp"
#include "base/thread_checker.hpp"

#include "3party/stb_image/stb_image.h"

#include <algorithm>
#include <atomic>
#include <list>
#include <mutex>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace
{
double constexpr kRequestTimeoutSec = 10.0;

// XYZ raster PNGs store row 0 = north (image top). The tile-background shader maps the quad's
// south edge (mercator minY) to texture v = 0, and a sampler's v = 0 returns the first uploaded
// row on both GL and Metal. So we reverse rows here to make uploaded row 0 == tile south edge.
bool constexpr kFlipVertically = true;

std::string SubstituteZXY(std::string tmpl, int z, int x, int y)
{
  auto const replace = [&tmpl](std::string_view from, int value)
  {
    auto const pos = tmpl.find(from);
    if (pos != std::string::npos)
      tmpl.replace(pos, from.size(), std::to_string(value));
  };
  replace("{z}", z);
  replace("{x}", x);
  replace("{y}", y);
  return tmpl;
}

df::TileKey CoordinateKey(df::TileKey const & key)
{
  return {key.m_x, key.m_y, key.m_zoomLevel};
}

// Packs an stb-decoded (top-first) RGBA buffer into a tightly-packed buffer, reversing rows when
// kFlipVertically so uploaded row 0 == the tile's south edge. Takes ownership of and frees `data`.
bool FlipAndPack(stbi_uc * data, int w, int h, std::vector<uint8_t> & rgba, uint32_t & width, uint32_t & height)
{
  if (data == nullptr || w <= 0 || h <= 0)
  {
    if (data != nullptr)
      stbi_image_free(data);
    return false;
  }

  width = static_cast<uint32_t>(w);
  height = static_cast<uint32_t>(h);
  size_t const rowBytes = static_cast<size_t>(w) * 4;
  rgba.resize(rowBytes * static_cast<size_t>(h));
  for (int row = 0; row < h; ++row)
  {
    int const srcRow = kFlipVertically ? (h - 1 - row) : row;
    std::copy_n(data + static_cast<size_t>(srcRow) * rowBytes, rowBytes,
                rgba.data() + static_cast<size_t>(row) * rowBytes);
  }
  stbi_image_free(data);
  return true;
}

// Cache-hit path: decode a cached tile (PNG/JPEG) straight from disk (false if absent/unreadable).
bool DecodeFileToRGBA(std::string const & path, std::vector<uint8_t> & rgba, uint32_t & width, uint32_t & height)
{
  int w = 0, h = 0, comp = 0;
  stbi_uc * data = stbi_load(path.c_str(), &w, &h, &comp, 4 /* desired RGBA channels */);
  return FlipAndPack(data, w, h, rgba, width, height);
}

// Freshly-downloaded path: decode encoded PNG/JPEG bytes held in memory.
bool DecodeMemoryToRGBA(char const * bytes, size_t size, std::vector<uint8_t> & rgba, uint32_t & width,
                        uint32_t & height)
{
  int w = 0, h = 0, comp = 0;
  stbi_uc * data =
      stbi_load_from_memory(reinterpret_cast<stbi_uc const *>(bytes), static_cast<int>(size), &w, &h, &comp, 4);
  return FlipAndPack(data, w, h, rgba, width, height);
}

// Stage downloaded bytes before publishing the cache entry.
std::string StageTileCache(std::string const & cachePath, char const * bytes, size_t size)
{
  static std::atomic<uint64_t> counter{0};
  auto const tmp = cachePath + ".tmp" + std::to_string(counter.fetch_add(1));
  try
  {
    FileWriter writer(tmp);
    writer.Write(bytes, size);
    return tmp;
  }
  catch (RootException const & e)
  {
    LOG(LWARNING, ("RasterTileProvider: cache write failed", cachePath, e.what()));
    base::DeleteFileX(tmp);
    return {};
  }
}
}  // namespace

struct RasterTileProvider::State : std::enable_shared_from_this<State>
{
  State(Params params, TReadyFn onReady, TDownloadFn downloadFn);
  void Shutdown();
  bool RequestTile(df::TileKey const & tileKey, dp::BackgroundMode mode);
  void CancelTile(df::TileKey const & tileKey);
  bool Reconfigure(std::string urlTemplate, uint64_t maxCacheBytes);
  void Deliver(df::TileKey const & tileKey, uint64_t requestId, dp::BackgroundMode mode, std::string uid,
               uint32_t width, uint32_t height, m2::RectF const & rect, std::vector<uint8_t> && rgba);

  void ReadTile(df::TileKey const & tileKey, dp::BackgroundMode mode, std::string const & url, SourceTile const & src,
                std::string const & sourceId, uint64_t sourceEpoch, uint64_t requestId);
  void StartDownload(df::TileKey const & tileKey, dp::BackgroundMode mode, std::string const & url,
                     SourceTile const & src, std::string const & sourceId, uint64_t sourceEpoch, uint64_t requestId);

  bool IsActive(df::TileKey const & tileKey, uint64_t requestId) const;
  // Removes a specific request instance. An older completion must not remove a replacement request
  // for the same coordinate.
  bool DropActive(df::TileKey const & tileKey, uint64_t requestId);
  void AttachCancel(df::TileKey const & tileKey, uint64_t requestId, TCancelFn cancelFn);

  // Scans the cache dir (posted to the File thread from the constructor, ahead of any cache read)
  // and seeds the LRU order by file time.
  void InitDiskCache();
  bool IsCurrentSource(uint64_t sourceEpoch) const;
  void TouchCacheEntry(std::string const & name);
  void CacheTile(std::string const & name, std::string const & bytes, uint64_t sourceEpoch);
  void AddCacheEntry(std::string const & name, uint64_t size);
  void EvictDiskCache();

  static void LogConfig(std::string const & urlTemplate, uint64_t maxCacheBytes);

  // Reconfigure() changes the URL and cache cap under m_activeMutex.
  // The other fields are immutable.
  Params m_params;
  TReadyFn const m_onReady;
  TDownloadFn const m_downloadFn;
  std::string m_cacheDir;

  ThreadChecker const m_guiThread;
  // Serializes source changes and shutdown with cache publication and File queue submissions.
  bool m_stopped = false;
  uint64_t m_sourceEpoch = 0;
  mutable std::mutex m_activeMutex;
  std::string m_sourceId;
  struct ActiveRequest
  {
    uint64_t m_id = 0;
    uint64_t m_clientGeneration = 0;
    TCancelFn m_cancelFn;
  };
  std::unordered_map<df::TileKey, ActiveRequest> m_active;
  uint64_t m_nextRequestId = 0;

  // The serial File queue owns the on-disk cache and its index. m_lru orders names from oldest to newest.
  std::list<std::string> m_lru;

  // One on-disk cache file: its byte size and its node in the LRU list (front == least recent).
  struct CacheEntry
  {
    uint64_t m_size = 0;
    std::list<std::string>::iterator m_lruIt;
  };
  std::unordered_map<std::string, CacheEntry> m_cacheIndex;

  uint64_t m_cacheBytes = 0;
};

RasterTileProvider::State::State(Params params, TReadyFn onReady, TDownloadFn downloadFn)
  : m_params(std::move(params))
  , m_onReady(std::move(onReady))
  , m_downloadFn(std::move(downloadFn))
  , m_sourceId(ToHex(coding::Blake3::CalculateForString(m_params.m_urlTemplate)))
{
  CHECK(m_onReady != nullptr, ());

  m_cacheDir = GetPlatform().WritableDir() + m_params.m_cacheSubdir + "/";
  if (!Platform::MkDirRecursively(m_cacheDir))
    LOG(LWARNING, ("Failed to create cache dir", m_cacheDir));

  LogConfig(m_params.m_urlTemplate, m_params.m_maxCacheBytes);
}

RasterTileProvider::RasterTileProvider(Params params, TReadyFn onReady, TDownloadFn downloadFn)
  : m_state(std::make_shared<State>(std::move(params), std::move(onReady), std::move(downloadFn)))
{
  // The serial File queue scans existing entries before any per-tile cache reads.
  GetPlatform().RunTask(Platform::Thread::File, [state = m_state] { state->InitDiskCache(); });
}

RasterTileProvider::~RasterTileProvider()
{
  Shutdown();
}

void RasterTileProvider::Shutdown()
{
  m_state->Shutdown();
}

bool RasterTileProvider::RequestTile(df::TileKey const & tileKey, dp::BackgroundMode mode)
{
  return m_state->RequestTile(tileKey, mode);
}

void RasterTileProvider::CancelTile(df::TileKey const & tileKey, dp::BackgroundMode /* mode */)
{
  m_state->CancelTile(tileKey);
}

bool RasterTileProvider::Reconfigure(std::string urlTemplate, uint64_t maxCacheBytes)
{
  return m_state->Reconfigure(std::move(urlTemplate), maxCacheBytes);
}

void RasterTileProvider::State::Shutdown()
{
  CHECK_THREAD_CHECKER(m_guiThread, ());
  decltype(m_active) requests;
  {
    std::lock_guard lock(m_activeMutex);
    m_stopped = true;
    requests.swap(m_active);
  }
  for (auto const & [key, request] : requests)
    if (request.m_cancelFn)
      request.m_cancelFn();
}

std::string RasterTileProvider::SourceTile::GetUid() const
{
  return std::to_string(m_z) + "/" + std::to_string(m_x) + "/" + std::to_string(m_y);
}

std::string RasterTileProvider::SourceTile::GetFileName() const
{
  // Format-neutral extension: the bytes may be PNG or JPEG depending on the endpoint, and stb_image
  // sniffs the actual content on decode.
  return std::to_string(m_z) + "_" + std::to_string(m_x) + "_" + std::to_string(m_y) + ".tile";
}

RasterTileProvider::SourceTile RasterTileProvider::ToSourceTile(df::TileKey const & tileKey, int minZoom, int maxZoom)
{
  SourceTile src;

  // OM splits the world into 2^(Z-1) tiles per axis at zoomLevel Z (the "-1" is scales::INITIAL_LEVEL,
  // see scales.cpp), so the 0-based web-mercator zoom is Z-1.
  int const z = static_cast<int>(tileKey.m_zoomLevel) - 1;
  if (z < 1 || z < minZoom)
    return src;  // degenerate or below the configured minimum zoom

  int const n = 1 << z;
  // OM tile (0,0) corner sits at mercator (0,0) == lon 0 / lat 0; X grows east, Y grows north.
  // XYZ origin is the NW world corner with Y growing south, so shift X by a half-world and flip Y.
  int const webX = ((tileKey.m_x + n / 2) % n + n) % n;  // wrap antimeridian copies into [0, n)
  int const webY = n / 2 - 1 - tileKey.m_y;
  if (webY < 0 || webY >= n)
    return src;  // outside the vertical world extent

  src.m_z = z;
  src.m_x = webX;
  src.m_y = webY;

  // Over-zoom: the server has no tiles deeper than maxZoom, so sample a sub-rect of the
  // ancestor tile at maxZoom. Many child OM tiles then share one downloaded image (deduped by uid).
  if (z > maxZoom)
  {
    int const k = z - maxZoom;
    int const f = 1 << k;
    int const subX = webX & (f - 1);
    int const subY = webY & (f - 1);  // subY == 0 is the northern-most child
    src.m_z = maxZoom;
    src.m_x = webX >> k;
    src.m_y = webY >> k;
    float const inv = 1.0f / static_cast<float>(f);
    // Rows are flipped to south-first, so v grows north; subY == 0 (north) maps to the high-v band.
    src.m_rect = m2::RectF(static_cast<float>(subX) * inv, 1.0f - static_cast<float>(subY + 1) * inv,
                           static_cast<float>(subX + 1) * inv, 1.0f - static_cast<float>(subY) * inv);
  }

  return src;
}

bool RasterTileProvider::State::RequestTile(df::TileKey const & tileKey, dp::BackgroundMode mode)
{
  SourceTile const src = ToSourceTile(tileKey, m_params.m_minZoom, m_params.m_maxZoom);
  if (!src.IsValid())
    return false;

  // Skip tiles that don't intersect the configured coverage box. Use the wrapped rect: extended
  // world copies past the antimeridian have lon outside [-180, 180] and would fail the box test
  // otherwise, although ToSourceTile maps them onto valid source tiles.
  // Unclipped: background tiles use the real zoom (vector data clamps at GetUpperScale(), which would
  // misplace the lat/lon box test above that zoom).
  m2::RectD const ll = mercator::ToLatLon(tileKey.GetWrappedDataRect(false /* clipByDataMaxZoom */));
  if (ll.maxX() < m_params.m_minLon || ll.minX() > m_params.m_maxLon || ll.maxY() < m_params.m_minLat ||
      ll.minY() > m_params.m_maxLat)
    return false;

  bool accepted = false;
  TCancelFn supersededCancel;
  {
    std::lock_guard lock(m_activeMutex);
    if (m_stopped || m_params.m_urlTemplate.empty())
      return false;  // not configured

    auto const activeKey = CoordinateKey(tileKey);
    auto const activeIt = m_active.find(activeKey);
    if (activeIt != m_active.end())
    {
      if (activeIt->second.m_clientGeneration == tileKey.m_generation)
        return true;  // this exact request is already in flight
      supersededCancel = std::move(activeIt->second.m_cancelFn);
      m_active.erase(activeIt);
    }

    auto const requestId = ++m_nextRequestId;
    m_active.emplace(activeKey, ActiveRequest{requestId, tileKey.m_generation, {}});
    // The File queue always runs asynchronously. Keep submission serialized with Shutdown().
    auto const posted = GetPlatform().RunTask(
        Platform::Thread::File,
        [state = shared_from_this(), tileKey, mode, src, sourceId = m_sourceId, sourceEpoch = m_sourceEpoch, requestId,
         url = SubstituteZXY(m_params.m_urlTemplate, src.m_z, src.m_x, src.m_y)]
    { state->ReadTile(tileKey, mode, url, src, sourceId, sourceEpoch, requestId); });
    accepted = posted.m_isSuccess;
    if (!accepted)
      m_active.erase(activeKey);
  }
  if (supersededCancel)
    supersededCancel();
  return accepted;
}

void RasterTileProvider::State::ReadTile(df::TileKey const & tileKey, dp::BackgroundMode mode, std::string const & url,
                                         SourceTile const & src, std::string const & sourceId, uint64_t sourceEpoch,
                                         uint64_t requestId)
{
  if (!IsActive(tileKey, requestId))
    return;

  std::vector<uint8_t> rgba;
  uint32_t width = 0, height = 0;
  auto const fileName = sourceId + "_" + src.GetFileName();
  if (!DecodeFileToRGBA(m_cacheDir + fileName, rgba, width, height))
  {
    StartDownload(tileKey, mode, url, src, sourceId, sourceEpoch, requestId);
    return;
  }
  if (!IsCurrentSource(sourceEpoch))
    return;

  TouchCacheEntry(fileName);
  Deliver(tileKey, requestId, mode, sourceId + "/" + src.GetUid(), width, height, src.m_rect, std::move(rgba));
}

void RasterTileProvider::State::StartDownload(df::TileKey const & tileKey, dp::BackgroundMode mode,
                                              std::string const & url, SourceTile const & src,
                                              std::string const & sourceId, uint64_t sourceEpoch, uint64_t requestId)
{
  platform::HttpClient::CompletionHandler handler = [weak = weak_from_this(), tileKey, mode, src, sourceId, sourceEpoch,
                                                     requestId](platform::HttpClient::Result result)
  {
    auto const state = weak.lock();
    if (!state || !state->IsActive(tileKey, requestId))
      return;

    if (!result.m_success || result.m_errorCode != 200)
    {
      LOG(LWARNING, ("Failed to download", src.GetUid(), "code", result.m_errorCode));
      // An empty uid reports a failed read to the renderer.
      state->Deliver(tileKey, requestId, mode, {} /* imageUid */, 0, 0, {}, {});
      return;
    }

    auto const & body = result.m_serverResponse;
    std::vector<uint8_t> rgba;
    uint32_t width = 0, height = 0;
    if (body.empty() || !DecodeMemoryToRGBA(body.data(), body.size(), rgba, width, height))
    {
      LOG(LWARNING, ("Failed to decode", src.GetUid()));
      // Same terminal-failure report as the download path above.
      state->Deliver(tileKey, requestId, mode, {} /* imageUid */, 0, 0, {}, {});
      return;
    }

    {
      std::lock_guard lock(state->m_activeMutex);
      if (!state->m_stopped && sourceEpoch == state->m_sourceEpoch && body.size() <= state->m_params.m_maxCacheBytes)
      {
        VERIFY(GetPlatform()
                   .RunTask(Platform::Thread::File,
                            [state, sourceEpoch, name = sourceId + "_" + src.GetFileName(),
                             bytes = std::move(result.m_serverResponse)]
        {
          state->CacheTile(name, bytes, sourceEpoch);
        }).m_isSuccess,
               (tileKey));
      }
    }

    state->Deliver(tileKey, requestId, mode, sourceId + "/" + src.GetUid(), width, height, src.m_rect, std::move(rgba));
  };

  TCancelFn cancelFn;
  if (m_downloadFn)
  {
    cancelFn = m_downloadFn(url, std::move(handler));
  }
  else
  {
    platform::HttpClient request(url);
    request.SetTimeout(kRequestTimeoutSec);
    request.SetFollowRedirects(true);
    auto handle = request.RunHttpRequestAsync(std::move(handler));
    cancelFn = [handle = std::move(handle)]() mutable { handle.Cancel(); };
  }
  AttachCancel(tileKey, requestId, std::move(cancelFn));
}

void RasterTileProvider::State::Deliver(df::TileKey const & tileKey, uint64_t requestId, dp::BackgroundMode mode,
                                        std::string uid, uint32_t width, uint32_t height, m2::RectF const & rect,
                                        std::vector<uint8_t> && rgba)
{
  // A custom GUI loop can run the callback inline, so keep m_activeMutex unlocked here.
  auto const posted = GetPlatform().RunTask(Platform::Thread::Gui,
                                            [state = shared_from_this(), tileKey, requestId, mode, uid = std::move(uid),
                                             width, height, rect, rgba = std::move(rgba)]() mutable
  {
    CHECK_THREAD_CHECKER(state->m_guiThread, ());
    if (state->DropActive(tileKey, requestId))
      state->m_onReady(tileKey, mode, uid, width, height, rect, std::move(rgba));
  });
  if (!posted.m_isSuccess)
    VERIFY(!DropActive(tileKey, requestId), ("GUI queue rejected a live raster tile", tileKey));
}

void RasterTileProvider::State::CancelTile(df::TileKey const & tileKey)
{
  TCancelFn cancelFn;
  {
    std::lock_guard lock(m_activeMutex);
    auto const it = m_active.find(CoordinateKey(tileKey));
    if (it == m_active.end() || it->second.m_clientGeneration != tileKey.m_generation)
      return;
    cancelFn = std::move(it->second.m_cancelFn);
    m_active.erase(it);
  }
  if (cancelFn)
    cancelFn();
}

void RasterTileProvider::State::InitDiskCache()
{
  {
    std::lock_guard lock(m_activeMutex);
    if (m_stopped)
      return;
  }

  struct ScannedFile
  {
    time_t m_time;
    std::string m_name;
    uint64_t m_size;
  };

  // GetFilesByRegExp returns base names, which are exactly the cache index keys.
  Platform::FilesList names;
  Platform::GetFilesByRegExp(m_cacheDir, ".*\\.tile$", names);

  std::vector<ScannedFile> files;
  files.reserve(names.size());
  for (auto & name : names)
  {
    std::string const fullPath = m_cacheDir + name;
    uint64_t size = 0;
    if (!Platform::GetFileSizeByFullPath(fullPath, size))
      continue;
    files.push_back({Platform::GetFileCreationTime(fullPath), std::move(name), size});
  }

  // Oldest first, so least-recently-modified files sit at the front (LRU end) of the list.
  std::sort(files.begin(), files.end(),
            [](ScannedFile const & a, ScannedFile const & b) { return a.m_time < b.m_time; });

  // Downloads are started only from later tasks on the same (single-threaded) File queue, so
  // nothing can index a tile before this scan finishes.
  ASSERT(m_cacheIndex.empty(), ());
  for (auto & f : files)
  {
    m_lru.push_back(f.m_name);
    m_cacheIndex.emplace(std::move(f.m_name), CacheEntry{f.m_size, std::prev(m_lru.end())});
    m_cacheBytes += f.m_size;
  }
  EvictDiskCache();  // in case the cap was lowered between runs
  LOG(LINFO, ("Disk cache", m_cacheIndex.size(), "tiles,", m_cacheBytes / 1024, "KB"));
}

bool RasterTileProvider::State::IsCurrentSource(uint64_t sourceEpoch) const
{
  std::lock_guard lock(m_activeMutex);
  return !m_stopped && sourceEpoch == m_sourceEpoch;
}

void RasterTileProvider::State::TouchCacheEntry(std::string const & name)
{
  if (auto const it = m_cacheIndex.find(name); it != m_cacheIndex.end())
    m_lru.splice(m_lru.end(), m_lru, it->second.m_lruIt);
}

void RasterTileProvider::State::CacheTile(std::string const & name, std::string const & bytes, uint64_t sourceEpoch)
{
  if (!IsCurrentSource(sourceEpoch))
    return;

  auto const cachePath = m_cacheDir + name;
  auto const stagedFile = StageTileCache(cachePath, bytes.data(), bytes.size());
  if (stagedFile.empty())
    return;

  bool published = false;
  {
    // Order the atomic rename with source changes and shutdown. Writing and eviction are outside the lock.
    std::lock_guard lock(m_activeMutex);
    if (!m_stopped && sourceEpoch == m_sourceEpoch)
      published = base::RenameFileX(stagedFile, cachePath);
  }
  if (!published)
  {
    base::DeleteFileX(stagedFile);
    return;
  }

  AddCacheEntry(name, bytes.size());
  EvictDiskCache();
}

void RasterTileProvider::State::AddCacheEntry(std::string const & name, uint64_t size)
{
  auto const it = m_cacheIndex.find(name);
  if (it != m_cacheIndex.end())
  {
    // Overwritten (re-download): adjust the accounted size and promote to most-recently-used.
    m_cacheBytes -= it->second.m_size;
    it->second.m_size = size;
    m_cacheBytes += size;
    m_lru.splice(m_lru.end(), m_lru, it->second.m_lruIt);
  }
  else
  {
    m_lru.push_back(name);
    m_cacheIndex.emplace(name, CacheEntry{size, std::prev(m_lru.end())});
    m_cacheBytes += size;
  }
}

void RasterTileProvider::State::EvictDiskCache()
{
  uint64_t cap = 0;
  {
    std::lock_guard lock(m_activeMutex);
    if (m_stopped)
      return;
    cap = m_params.m_maxCacheBytes;
  }

  while (m_cacheBytes > cap)
  {
    ASSERT(!m_lru.empty(), (m_cacheBytes, cap));
    std::string const victim = std::move(m_lru.front());
    m_lru.pop_front();

    auto const it = m_cacheIndex.find(victim);
    ASSERT(it != m_cacheIndex.end(), (victim));
    ASSERT_GREATER_OR_EQUAL(m_cacheBytes, it->second.m_size, (victim));
    m_cacheBytes -= it->second.m_size;
    m_cacheIndex.erase(it);

    if (!base::DeleteFileX(m_cacheDir + victim))
      LOG(LWARNING, ("Failed to evict cache file", victim));
  }
}

void RasterTileProvider::State::LogConfig(std::string const & urlTemplate, uint64_t maxCacheBytes)
{
  LOG(LINFO, ("URL =", urlTemplate.substr(0, urlTemplate.find('?')), "; cache size =", maxCacheBytes / 1024, "KB"));
}

bool RasterTileProvider::State::Reconfigure(std::string urlTemplate, uint64_t maxCacheBytes)
{
  CHECK_THREAD_CHECKER(m_guiThread, ());
  LogConfig(urlTemplate, maxCacheBytes);

  decltype(m_active) requests;
  bool urlChanged = false;
  {
    std::lock_guard lock(m_activeMutex);
    if (m_stopped)
      return false;
    urlChanged = urlTemplate != m_params.m_urlTemplate;
    if (urlChanged)
    {
      m_params.m_urlTemplate = std::move(urlTemplate);
      m_sourceId = ToHex(coding::Blake3::CalculateForString(m_params.m_urlTemplate));
      ++m_sourceEpoch;
      requests.swap(m_active);
    }
    if (m_params.m_maxCacheBytes != maxCacheBytes)
    {
      m_params.m_maxCacheBytes = maxCacheBytes;
      VERIFY(GetPlatform().RunTask(Platform::Thread::File,
                                   [state = shared_from_this()]
      {
        state->EvictDiskCache();
      }).m_isSuccess,
             ());
    }
  }
  for (auto const & [key, request] : requests)
    if (request.m_cancelFn)
      request.m_cancelFn();
  return urlChanged;
}

bool RasterTileProvider::State::IsActive(df::TileKey const & tileKey, uint64_t requestId) const
{
  std::lock_guard lock(m_activeMutex);
  auto const it = m_active.find(CoordinateKey(tileKey));
  return it != m_active.end() && it->second.m_id == requestId;
}

bool RasterTileProvider::State::DropActive(df::TileKey const & tileKey, uint64_t requestId)
{
  std::lock_guard lock(m_activeMutex);
  auto const it = m_active.find(CoordinateKey(tileKey));
  if (it == m_active.end() || it->second.m_id != requestId)
    return false;
  m_active.erase(it);
  return true;
}

void RasterTileProvider::State::AttachCancel(df::TileKey const & tileKey, uint64_t requestId, TCancelFn cancelFn)
{
  bool cancelImmediately = false;
  {
    std::lock_guard lock(m_activeMutex);
    auto const it = m_active.find(CoordinateKey(tileKey));
    if (it == m_active.end() || it->second.m_id != requestId)
      cancelImmediately = true;
    else
      it->second.m_cancelFn = std::move(cancelFn);
  }
  if (cancelImmediately && cancelFn)
    cancelFn();
}
