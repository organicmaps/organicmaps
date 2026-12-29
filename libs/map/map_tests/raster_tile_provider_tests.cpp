#include "testing/testing.hpp"

#include "map/raster_tile_provider.hpp"

#include "drape_frontend/tile_key.hpp"
#include "drape_frontend/tile_utils.hpp"

#include "platform/platform.hpp"
#include "platform/platform_tests_support/scoped_dir.hpp"

#include "geometry/mercator.hpp"

#include "base/file_name_utils.hpp"
#include "base/math.hpp"

#include "3party/stb_image/stb_image_write.h"

#include <chrono>
#include <cmath>
#include <condition_variable>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <vector>

namespace
{
using RTP = RasterTileProvider;
using namespace std::chrono_literals;

// Reference: the standard web-mercator (XYZ / "slippy map") tile index for a geographic point.
void StandardWebTile(double lat, double lon, int z, int & x, int & y)
{
  double const n = std::ldexp(1.0, z);  // 2^z
  x = static_cast<int>(std::floor((lon + 180.0) / 360.0 * n));
  double const latRad = lat * math::pi / 180.0;
  y = static_cast<int>(std::floor((1.0 - std::asinh(std::tan(latRad)) / math::pi) / 2.0 * n));
}

// The OM tile that contains the point at the given OM zoomLevel (m_x/m_y in the 2^(zoom-1) grid,
// matching m_zoomLevel — which is exactly the contract ToSourceTile relies on).
df::TileKey OmTileAt(double lat, double lon, int omZoom)
{
  return df::GetTileKeyByPoint(mercator::FromLatLon(lat, lon), omZoom);
}

platform::HttpClient::Result FailedDownload()
{
  platform::HttpClient::Result result;
  result.m_errorCode = 500;
  return result;
}

class ControlledDownloader
{
public:
  RTP::TDownloadFn GetDownloadFn()
  {
    return [this](std::string const & url, platform::HttpClient::CompletionHandler handler)
    {
      auto request = std::make_shared<Request>();
      request->m_url = url;
      request->m_handler = std::move(handler);
      {
        std::lock_guard lock(m_mutex);
        m_requests.push_back(request);
      }
      m_cv.notify_all();

      return [this, request]
      {
        {
          std::lock_guard lock(m_mutex);
          request->m_cancelled = true;
        }
        m_cv.notify_all();
      };
    };
  }

  bool WaitForRequests(size_t count)
  {
    std::unique_lock lock(m_mutex);
    return m_cv.wait_for(lock, 5s, [this, count] { return m_requests.size() >= count; });
  }

  bool WaitCancelled(size_t index)
  {
    std::unique_lock lock(m_mutex);
    return m_cv.wait_for(lock, 5s,
                         [this, index] { return index < m_requests.size() && m_requests[index]->m_cancelled; });
  }

  std::vector<std::string> RequestedUrls()
  {
    std::lock_guard lock(m_mutex);
    std::vector<std::string> urls;
    for (auto const & request : m_requests)
      urls.push_back(request->m_url);
    return urls;
  }

  void Complete(size_t index, platform::HttpClient::Result result)
  {
    platform::HttpClient::CompletionHandler handler;
    {
      std::lock_guard lock(m_mutex);
      TEST_LESS(index, m_requests.size(), ());
      handler = m_requests[index]->m_handler;
    }
    // Invoke even after cancellation: a real transport callback may already be queued when Cancel runs.
    handler(std::move(result));
  }

private:
  struct Request
  {
    std::string m_url;
    platform::HttpClient::CompletionHandler m_handler;
    bool m_cancelled = false;
  };

  std::mutex m_mutex;
  std::condition_variable m_cv;
  std::vector<std::shared_ptr<Request>> m_requests;
};

class ReadyRecorder
{
public:
  RTP::TReadyFn GetReadyFn()
  {
    return [this](df::TileKey const & key, dp::BackgroundMode, std::string const &, uint32_t, uint32_t,
                  m2::RectF const &, std::vector<uint8_t> &&)
    {
      std::lock_guard lock(m_mutex);
      ++m_deliveries[key];
    };
  }

  size_t Count() const
  {
    std::lock_guard lock(m_mutex);
    size_t count = 0;
    for (auto const & [key, deliveries] : m_deliveries)
      count += deliveries;
    return count;
  }

  size_t Count(df::TileKey const & key) const
  {
    std::lock_guard lock(m_mutex);
    auto const it = m_deliveries.find(key);
    return it == m_deliveries.end() ? 0 : it->second;
  }

private:
  mutable std::mutex m_mutex;
  std::unordered_map<df::TileKey, size_t> m_deliveries;
};

RTP::Params TestParams(std::string cacheSubdir)
{
  RTP::Params params;
  params.m_urlTemplate = "https://tiles.test/{z}/{x}/{y}.png";
  params.m_cacheSubdir = std::move(cacheSubdir);
  return params;
}
}  // namespace

// A correctly-built OM tile (grid resolution matches m_zoomLevel) must map to the geographically
// correct web-mercator tile across the whole zoom range, for points in every hemisphere.
UNIT_TEST(RasterTileProvider_ToSourceTile_MatchesWebMercator)
{
  double const pts[][2] = {
      {50.584312, 33.724862},  // the "z18 desert tile" bug report point
      {0.1, 0.1},
      {-33.8688, 151.2093},
      {64.5, -147.0},
      {-54.8, -68.3},
  };
  int const kMaxZoom = 30;  // high enough that no tile is over-zoomed: each maps to a full web tile

  for (auto const & p : pts)
  {
    double const lat = p[0], lon = p[1];
    for (int omZoom = 2; omZoom <= 21; ++omZoom)
    {
      auto const src = RTP::ToSourceTile(OmTileAt(lat, lon, omZoom), 0 /* minZoom */, kMaxZoom);
      TEST(src.IsValid(), (lat, lon, omZoom));

      int const z = omZoom - 1;
      int ex = 0, ey = 0;
      StandardWebTile(lat, lon, z, ex, ey);
      TEST_EQUAL(src.m_z, z, (lat, lon, omZoom));
      TEST_EQUAL(src.m_x, ex, (lat, lon, omZoom));
      TEST_EQUAL(src.m_y, ey, (lat, lon, omZoom));
      // Full tile, no sub-rect when not over-zoomed.
      TEST_EQUAL(src.m_rect, m2::RectF(0.0f, 0.0f, 1.0f, 1.0f), (lat, lon, omZoom));
    }
  }
}

// The OM tile grid must match m_zoomLevel, including above the vector data zoom.
// These known XYZ coordinates verify the conversion at the reported location.
UNIT_TEST(RasterTileProvider_ToSourceTile_BugReportCoords)
{
  double const lat = 50.584312, lon = 33.724862;
  struct
  {
    int omZoom, z, x, y;
  } const expected[] = {
      {17, 16, 38907, 22059},
      {18, 17, 77814, 44119},
      {19, 18, 155629, 88238},
  };

  for (auto const & e : expected)
  {
    auto const src = RTP::ToSourceTile(OmTileAt(lat, lon, e.omZoom), 0 /* minZoom */, 30 /* maxZoom */);
    TEST(src.IsValid(), (e.omZoom));
    TEST_EQUAL(src.m_z, e.z, (e.omZoom));
    TEST_EQUAL(src.m_x, e.x, (e.omZoom));
    TEST_EQUAL(src.m_y, e.y, (e.omZoom));
  }
}

// Beyond maxZoom the source is the maxZoom ancestor tile plus a sub-rect within it.
UNIT_TEST(RasterTileProvider_ToSourceTile_OverZoom)
{
  int const kMaxZoom = 19;
  double const lat = 50.584312, lon = 33.724862;
  int const omZoom = 22;  // web z = 21, k = 21 - 19 = 2, so a 4x4 grid of children share the ancestor

  auto const src = RTP::ToSourceTile(OmTileAt(lat, lon, omZoom), 0 /* minZoom */, kMaxZoom);
  TEST(src.IsValid(), ());
  TEST_EQUAL(src.m_z, kMaxZoom, ());

  int ax = 0, ay = 0;
  StandardWebTile(lat, lon, kMaxZoom, ax, ay);  // the maxZoom ancestor contains the point
  TEST_EQUAL(src.m_x, ax, ());
  TEST_EQUAL(src.m_y, ay, ());

  // The sub-rect is one of the 4x4 = 0.25-sized cells, fully inside the unit square.
  TEST(src.m_rect.minX() >= 0.0f && src.m_rect.maxX() <= 1.0f, (src.m_rect));
  TEST(src.m_rect.minY() >= 0.0f && src.m_rect.maxY() <= 1.0f, (src.m_rect));
  TEST_ALMOST_EQUAL_ABS(src.m_rect.SizeX(), 0.25f, 1e-5f, ());
  TEST_ALMOST_EQUAL_ABS(src.m_rect.SizeY(), 0.25f, 1e-5f, ());
}

// Tiles below the configured minimum source zoom are skipped (reported invalid, never requested).
UNIT_TEST(RasterTileProvider_ToSourceTile_BelowMinZoomInvalid)
{
  // OM zoom 6 -> web z5, below minZoom 7.
  auto const src = RTP::ToSourceTile(OmTileAt(50.584312, 33.724862, 6), 7 /* minZoom */, 19 /* maxZoom */);
  TEST(!src.IsValid(), ());
}

// The antimeridian copies (OM x outside the base [-n/2, n/2) range) wrap onto valid [0, n) web tiles.
UNIT_TEST(RasterTileProvider_ToSourceTile_AntimeridianWrap)
{
  int const omZoom = 5;  // web z4, n = 16
  int const n = 1 << (omZoom - 1);
  df::TileKey const base(3, 2, static_cast<uint8_t>(omZoom));
  auto const src0 = RTP::ToSourceTile(base, 0, 30);
  // A whole-world shift east must land on the same web tile.
  df::TileKey const shifted(3 + n, 2, static_cast<uint8_t>(omZoom));
  auto const src1 = RTP::ToSourceTile(shifted, 0, 30);
  TEST(src0.IsValid() && src1.IsValid(), ());
  TEST_EQUAL(src0.m_x, src1.m_x, ());
  TEST_EQUAL(src0.m_y, src1.m_y, ());
  TEST(src0.m_x >= 0 && src0.m_x < n, (src0.m_x, n));
}

UNIT_TEST(RasterTileProvider_DirtRoamNightPalette)
{
  std::vector<uint8_t> const original = {
      242, 239, 233, 255,  // land
      255, 255, 255, 255,  // street
      51,  51,  51,  255,  // text
      170, 211, 223, 255,  // water
      173, 209, 158, 255,  // forest
      249, 178, 156, 128,  // primary road
      255, 255, 255, 0,    // fully transparent
  };
  auto day = original;
  std::string const uid = "14/5000/6000";
  TEST_EQUAL(RTP::PrepareDirtRoamImage(uid, false, day), uid, ());
  TEST_EQUAL(day, original, ());

  auto night = original;
  TEST_NOT_EQUAL(RTP::PrepareDirtRoamImage(uid, true, night), uid, ());
  TEST_EQUAL(night.size(), original.size(), ());
  for (size_t i = 3; i < night.size(); i += 4)
    TEST_EQUAL(night[i], original[i], ());
  TEST_LESS(std::abs(int(night[1]) - int(night[0])), 6, ("Neutral land"));
  TEST_GREATER(night[2], night[1], ("Cool graphite"));
  TEST_GREATER(night[14], night[13], ("Blue water"));
  TEST_GREATER(night[17], night[1], ("Forest against land"));
  TEST_LESS(std::abs(int(night[17]) - int(night[18])), 6, ("Muted forest"));
  TEST_GREATER(night[20], night[21], ("Warm arterial"));
  TEST_EQUAL(night[24], original[24], ("Transparent pixel"));

  auto luminance = [&](size_t i)
  {
    auto linear = [](double value)
    {
      value /= 255;
      return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(night[i]) + 0.7152 * linear(night[i + 1]) + 0.0722 * linear(night[i + 2]) + 0.05;
  };
  TEST_GREATER(luminance(4) / luminance(0), 3.0, ("Street against land"));
  TEST_GREATER(luminance(8) / luminance(4), 4.5, ("Text against street"));
  TEST_GREATER(luminance(8) / luminance(12), 4.5, ("Text against water"));

  std::vector<uint8_t> missing;
  TEST(RTP::PrepareDirtRoamImage({}, true, missing).empty(), ("Keep failed reads unbound"));
}

UNIT_TEST(RasterTileProvider_DirtRoamPreviewAvoidsDuplicateTransfersAndStopsOnDisable)
{
  auto params = RTP::DirtRoamOnlineParams();
  TEST_NOT_EQUAL(params.m_cacheSubdir, RTP::Params{}.m_cacheSubdir, ());
  TEST(params.m_cacheLifetime > std::chrono::days(7), ());
  TEST_EQUAL(params.m_userAgent, "DirtRoam/0.1 (+https://github.com/SeaWar741/DirtRoam)", ());
  params.m_cacheSubdir = "dirtroam_preview_test";
  platform::tests_support::ScopedDirCleanup cleanup(base::JoinPath(GetPlatform().WritableDir(), params.m_cacheSubdir));
  ControlledDownloader downloader;
  ReadyRecorder ready;
  std::optional<RTP> providerStorage;
  Platform::ThreadRunner runner;
  auto & provider = providerStorage.emplace(params, ready.GetReadyFn(), downloader.GetDownloadFn());
  dp::BackgroundMode constexpr mode = dp::BackgroundMode::Satellite;
  df::TileKey const key(0, 0, 10);
  TEST(!provider.RequestTile(df::TileKey(0, 0, 9), mode), ("Use the bundled World map at low zoom"));
  TEST(provider.RequestTile(key, mode), ());
  TEST(downloader.WaitForRequests(1), ());
  TEST(provider.RequestTile(key, mode), ());
  provider.SetRequestsEnabled(false);
  TEST(downloader.WaitCancelled(0), ());
  TEST(!provider.RequestTile(key, mode), ());
  TEST_EQUAL(downloader.RequestedUrls(), std::vector<std::string>{"https://tile.openstreetmap.org/9/256/255.png"}, ());

  provider.SetRequestsEnabled(true);
  TEST(provider.RequestTile(key, mode), ());
  TEST(downloader.WaitForRequests(2), ());
  downloader.Complete(0, FailedDownload());
  TEST_EQUAL(ready.Count(), size_t{0}, ());
  downloader.Complete(1, FailedDownload());
  TEST_EQUAL(ready.Count(key), size_t{1}, ());
}

UNIT_TEST(RasterTileProvider_DirtRoamTopoFallsBackWithinTheSameGeneration)
{
  auto osmParams = RTP::DirtRoamOnlineParams();
  auto const baseCache = osmParams.m_cacheSubdir;
  osmParams.m_cacheSubdir = "dirtroam_test_standard";
  platform::tests_support::ScopedDirCleanup osmCleanup(base::JoinPath(GetPlatform().WritableDir(), osmParams.m_cacheSubdir));
  platform::tests_support::ScopedDirCleanup topoCleanup(base::JoinPath(GetPlatform().WritableDir(), "dirtroam_test_topo"));
  ControlledDownloader downloader;
  ReadyRecorder ready;
  std::optional<RTP> osmStorage, topoStorage;
  Platform::ThreadRunner runner;
  auto & osm = osmStorage.emplace(osmParams, ready.GetReadyFn(), downloader.GetDownloadFn());
  auto topoParams = RTP::DirtRoamTopoParams(osm);
  TEST_NOT_EQUAL(topoParams.m_cacheSubdir, baseCache, ());
  TEST_NOT_EQUAL(topoParams.m_imageUidPrefix, osmParams.m_imageUidPrefix, ());
  TEST_EQUAL(topoParams.m_minZoom, 9, ());
  TEST_EQUAL(topoParams.m_maxZoom, 17, ());
  topoParams.m_cacheSubdir = "dirtroam_test_topo";
  auto & topo = topoStorage.emplace(topoParams, ready.GetReadyFn(), downloader.GetDownloadFn());
  auto constexpr mode = dp::BackgroundMode::Satellite;
  df::TileKey const tile(0, 0, 18);
  df::TileKey const first(tile, 1, 0);
  df::TileKey const second(tile, 2, 0);
  TEST(!topo.RequestTile(df::TileKey(0, 0, 9), mode), ("World covers lower zooms"));
  TEST(topo.RequestTile(first, mode), ());
  TEST(downloader.WaitForRequests(1), ());
  downloader.Complete(0, FailedDownload());
  TEST(downloader.WaitForRequests(2), ());
  TEST_EQUAL(ready.Count(), size_t{0}, ("Topo failure cannot finish the renderer request yet"));
  topo.CancelTile(first, mode);
  TEST(downloader.WaitCancelled(1), ());
  TEST(topo.RequestTile(second, mode), ());
  TEST(downloader.WaitForRequests(3), ());
  downloader.Complete(1, FailedDownload());
  TEST_EQUAL(ready.Count(), size_t{0}, ("Old OSM completion must not finish the new topo request"));
  platform::HttpClient::Result broken;
  broken.m_success = true;
  broken.m_errorCode = 200;
  broken.m_serverResponse = "invalid PNG";
  downloader.Complete(2, std::move(broken));
  TEST(downloader.WaitForRequests(4), ());
  topo.CancelTile(first, mode);
  downloader.Complete(3, FailedDownload());
  TEST_EQUAL(ready.Count(second), size_t{1}, ("The fallback owns the final failure"));

  // XYZ 18 reuses the corresponding quarter of XYZ 17. UV rows start at the southern edge.
  df::TileKey const closeUp(0, 0, 19);
  auto const southWest = RTP::ToSourceTile(closeUp, topoParams.m_minZoom, topoParams.m_maxZoom);
  auto const northEast = RTP::ToSourceTile(df::TileKey(1, 1, 19), topoParams.m_minZoom, topoParams.m_maxZoom);
  TEST_EQUAL(southWest.GetUid(), "17/65536/65535", ());
  TEST_EQUAL(northEast.GetUid(), southWest.GetUid(), ());
  TEST_EQUAL(southWest.m_rect, m2::RectF(0.0f, 0.0f, 0.5f, 0.5f), ());
  TEST_EQUAL(northEast.m_rect, m2::RectF(0.5f, 0.5f, 1.0f, 1.0f), ());

  TEST(topo.RequestTile(closeUp, mode), ());
  TEST(downloader.WaitForRequests(5), ());
  downloader.Complete(4, FailedDownload());
  TEST(downloader.WaitForRequests(6), ());
  TEST_EQUAL(ready.Count(closeUp), size_t{0}, ("A failed topo parent hands off to OSM at the original zoom"));
  topo.CancelTile(closeUp, mode);
  TEST(downloader.WaitCancelled(5), ());
  std::string const topoUrl = "https://a.tile.opentopomap.org/17/65536/65535.png";
  std::string const osmUrl = "https://tile.openstreetmap.org/17/65536/65535.png";
  std::vector<std::string> const expected{topoUrl, osmUrl, topoUrl, osmUrl, topoUrl,
                                          "https://tile.openstreetmap.org/18/131072/131071.png"};
  TEST_EQUAL(downloader.RequestedUrls(), expected, ());
  topo.SetRequestsEnabled(false);
  TEST(!topo.RequestTile(closeUp, mode), ());
}

UNIT_TEST(RasterTileProvider_DirtRoamTopoUsesCachedParentBeforeOSM)
{
  auto osmParams = RTP::DirtRoamOnlineParams();
  osmParams.m_cacheSubdir = "dirtroam_osm_parent_test";
  std::string const topoDir = "dirtroam_topo_parent_test";
  auto const path = base::JoinPath(GetPlatform().WritableDir(), topoDir);
  platform::tests_support::ScopedDirCleanup osmCleanup(base::JoinPath(GetPlatform().WritableDir(), osmParams.m_cacheSubdir));
  platform::tests_support::ScopedDirCleanup topoCleanup(path);
  // Only the XYZ 16 parent is cached. The XYZ 17 child is the north-east quadrant.
  auto const png = base::JoinPath(path, "16_32768_32767.tile");
  std::vector<uint8_t> const pixels(256 * 256, 128);
  TEST(stbi_write_png(png.c_str(), 256, 256, 1, pixels.data(), 256), ());

  ControlledDownloader downloader;
  std::promise<std::pair<std::string, m2::RectF>> delivery;
  auto result = delivery.get_future();
  auto const onReady = [&delivery](df::TileKey const &, dp::BackgroundMode, std::string const & uid, uint32_t,
                                   uint32_t, m2::RectF const & rect, std::vector<uint8_t> &&)
  { delivery.set_value({uid, rect}); };
  std::optional<RTP> osmStorage, topoStorage;
  Platform::ThreadRunner runner;
  auto & osm = osmStorage.emplace(osmParams, onReady, downloader.GetDownloadFn());
  auto topoParams = RTP::DirtRoamTopoParams(osm);
  topoParams.m_cacheSubdir = topoDir;
  auto & topo = topoStorage.emplace(topoParams, onReady, downloader.GetDownloadFn());
  TEST(topo.RequestTile(df::TileKey(1, 1, 18), dp::BackgroundMode::Satellite), ());
  TEST(downloader.WaitForRequests(1), ());
  downloader.Complete(0, FailedDownload());
  TEST(result.wait_for(5s) == std::future_status::ready, ());
  auto const [uid, rect] = result.get();
  TEST_EQUAL(uid, topoParams.m_imageUidPrefix + "16/32768/32767", ());
  TEST_EQUAL(rect, m2::RectF(0.5f, 0.5f, 1.0f, 1.0f), ());
  TEST_EQUAL(downloader.RequestedUrls().size(), size_t{1}, ("No additional download when the parent is cached"));
}

UNIT_TEST(RasterTileProvider_CancelStopsTransportAndSuppressesLateCompletion)
{
  std::string const cacheSubdir = "raster_tile_provider_cancel_test";
  platform::tests_support::ScopedDirCleanup cleanup(base::JoinPath(GetPlatform().WritableDir(), cacheSubdir));
  ControlledDownloader downloader;
  ReadyRecorder ready;
  // Stop the File thread before destroying the provider and its callback state.
  std::optional<RTP> providerStorage;
  Platform::ThreadRunner runner;
  auto & provider = providerStorage.emplace(TestParams(cacheSubdir), ready.GetReadyFn(), downloader.GetDownloadFn());
  auto const key = OmTileAt(50.584312, 33.724862, 10);

  TEST(provider.RequestTile(key, dp::BackgroundMode::Satellite), ());
  TEST(downloader.WaitForRequests(1), ());
  provider.CancelTile(key, dp::BackgroundMode::Satellite);
  TEST(downloader.WaitCancelled(0), ());

  downloader.Complete(0, FailedDownload());
  TEST_EQUAL(ready.Count(), size_t{0}, ());
}

UNIT_TEST(RasterTileProvider_CancelThenRerequestIgnoresOldCompletion)
{
  std::string const cacheSubdir = "raster_tile_provider_rerequest_test";
  platform::tests_support::ScopedDirCleanup cleanup(base::JoinPath(GetPlatform().WritableDir(), cacheSubdir));
  ControlledDownloader downloader;
  ReadyRecorder ready;
  // Stop the File thread before destroying the provider and its callback state.
  std::optional<RTP> providerStorage;
  Platform::ThreadRunner runner;
  auto & provider = providerStorage.emplace(TestParams(cacheSubdir), ready.GetReadyFn(), downloader.GetDownloadFn());
  auto const key = OmTileAt(50.584312, 33.724862, 10);

  TEST(provider.RequestTile(key, dp::BackgroundMode::Satellite), ());
  TEST(downloader.WaitForRequests(1), ());
  provider.CancelTile(key, dp::BackgroundMode::Satellite);
  TEST(downloader.WaitCancelled(0), ());

  TEST(provider.RequestTile(key, dp::BackgroundMode::Satellite), ());
  TEST(downloader.WaitForRequests(2), ());

  downloader.Complete(0, FailedDownload());
  TEST_EQUAL(ready.Count(), size_t{0}, ("The cancelled request must not consume its replacement"));

  downloader.Complete(1, FailedDownload());
  TEST_EQUAL(ready.Count(key), size_t{1}, ());
}

UNIT_TEST(RasterTileProvider_ConcurrentCompletionsDeliverEachRequestOnce)
{
  std::string const cacheSubdir = "raster_tile_provider_concurrent_test";
  platform::tests_support::ScopedDirCleanup cleanup(base::JoinPath(GetPlatform().WritableDir(), cacheSubdir));
  ControlledDownloader downloader;
  ReadyRecorder ready;
  // Stop the File thread before destroying the provider and its callback state.
  std::optional<RTP> providerStorage;
  Platform::ThreadRunner runner;
  auto & provider = providerStorage.emplace(TestParams(cacheSubdir), ready.GetReadyFn(), downloader.GetDownloadFn());

  size_t constexpr kRequestCount = 8;
  std::vector<df::TileKey> keys;
  keys.reserve(kRequestCount);
  for (size_t i = 0; i < kRequestCount; ++i)
  {
    keys.emplace_back(static_cast<int>(i) - 4, 0, 6);
    TEST(provider.RequestTile(keys.back(), dp::BackgroundMode::Satellite), (i));
  }
  TEST(downloader.WaitForRequests(kRequestCount), ());

  std::mutex gateMutex;
  std::condition_variable gateCv;
  bool start = false;
  std::vector<std::thread> threads;
  threads.reserve(kRequestCount);
  for (size_t i = 0; i < kRequestCount; ++i)
  {
    threads.emplace_back([&, i]
    {
      {
        std::unique_lock lock(gateMutex);
        gateCv.wait(lock, [&start] { return start; });
      }
      downloader.Complete(i, FailedDownload());
    });
  }
  {
    std::lock_guard lock(gateMutex);
    start = true;
  }
  gateCv.notify_all();
  for (auto & thread : threads)
    thread.join();

  TEST_EQUAL(ready.Count(), kRequestCount, ());
  for (auto const & key : keys)
    TEST_EQUAL(ready.Count(key), size_t{1}, (key));
}
