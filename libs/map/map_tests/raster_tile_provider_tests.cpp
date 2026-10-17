#include "testing/testing.hpp"

#include "map/framework.hpp"
#include "map/raster_tile_provider.hpp"

#include "drape_frontend/tile_key.hpp"
#include "drape_frontend/tile_utils.hpp"

#include "platform/platform.hpp"
#include "platform/platform_tests_support/scoped_dir.hpp"

#include "coding/file_reader.hpp"
#include "coding/file_writer.hpp"

#include "geometry/mercator.hpp"

#include "base/file_name_utils.hpp"
#include "base/math.hpp"
#include "base/scope_guard.hpp"

#include <chrono>
#include <cmath>
#include <condition_variable>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include <QCoreApplication>
#include <QTimer>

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

void DrainRasterGui()
{
  QTimer timeout;
  timeout.setSingleShot(true);
  QObject::connect(&timeout, &QTimer::timeout, QCoreApplication::instance(), &QCoreApplication::quit);
  auto drained = std::make_shared<bool>(false);
  TEST(GetPlatform()
           .RunTask(Platform::Thread::Gui,
                    [drained]
  {
    *drained = true;
    QCoreApplication::quit();
  }).m_isSuccess,
       ());
  timeout.start(5000);
  QCoreApplication::exec();
  TEST(*drained, ());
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
  DrainRasterGui();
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
  DrainRasterGui();
  TEST_EQUAL(ready.Count(), size_t{0}, ("The cancelled request must not consume its replacement"));

  downloader.Complete(1, FailedDownload());
  DrainRasterGui();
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
  DrainRasterGui();

  TEST_EQUAL(ready.Count(), kRequestCount, ());
  for (auto const & key : keys)
    TEST_EQUAL(ready.Count(key), size_t{1}, (key));
}

namespace raster_tile_provider_tests
{
namespace
{
using namespace std::chrono_literals;
using HttpClient = platform::HttpClient;
auto constexpr kMode = dp::BackgroundMode::Satellite;
df::TileKey const kTile(1, 1, 10);

// A red RGBA pixel, encoded as PNG. Both the HTTP and disk-cache paths must decode it.
uint8_t constexpr kPng[] = {0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48,
                            0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00,
                            0x00, 0x1f, 0x15, 0xc4, 0x89, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x44, 0x41, 0x54, 0x78,
                            0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0xf0, 0x1f, 0x00, 0x05, 0x00, 0x01, 0xff, 0x89, 0x99,
                            0x3d, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};

HttpClient::Result Success()
{
  HttpClient::Result result;
  result.m_success = true;
  result.m_errorCode = 200;
  result.m_serverResponse.assign(reinterpret_cast<char const *>(kPng), sizeof(kPng));
  return result;
}

void DrainFile()
{
  auto done = std::make_shared<std::promise<void>>();
  auto finished = done->get_future();
  TEST(GetPlatform().RunTask(Platform::Thread::File, [done] { done->set_value(); }).m_isSuccess, ());
  TEST(finished.wait_for(5s) == std::future_status::ready, ());
}

void CompleteOnTransportThread(HttpClient::CompletionHandler handler)
{
  std::thread worker([handler = std::move(handler)] { handler(Success()); });
  worker.join();
}

struct Delivery
{
  df::TileKey m_tile;
  uint32_t m_width;
  uint32_t m_height;
  std::vector<uint8_t> m_rgba;
  std::thread::id m_thread;
};

class Fixture
{
public:
  explicit Fixture(std::string const & name)
    : m_subdir("raster_lifetime_" + name)
    , m_cleanup(base::JoinPath(GetPlatform().WritableDir(), m_subdir))
  {}

  RasterTileProvider::Params Params(uint64_t maxCacheBytes = 1024) const
  {
    RasterTileProvider::Params params;
    params.m_urlTemplate = "https://tiles.test/{z}/{x}/{y}.png";
    params.m_cacheSubdir = m_subdir;
    params.m_maxCacheBytes = maxCacheBytes;
    return params;
  }

  RasterTileProvider::TReadyFn Ready()
  {
    return [this](df::TileKey const & tile, dp::BackgroundMode, std::string const &, uint32_t w, uint32_t h,
                  m2::RectF const &, std::vector<uint8_t> && rgba)
    { m_deliveries.push_back({tile, w, h, std::move(rgba), std::this_thread::get_id()}); };
  }

  RasterTileProvider::TDownloadFn Download()
  {
    // Only the serial File queue appends; tests read after DrainFile synchronizes with it.
    return [this](std::string const &, HttpClient::CompletionHandler handler)
    {
      m_pending.push_back(std::move(handler));
      return RasterTileProvider::TCancelFn{};
    };
  }

  std::unique_ptr<RasterTileProvider> MakeProvider(uint64_t maxCacheBytes = 1024)
  {
    return std::make_unique<RasterTileProvider>(Params(maxCacheBytes), Ready(), Download());
  }

  std::string CachePath() const { return base::JoinPath(GetPlatform().WritableDir(), m_subdir, "9_257_254.tile"); }

  void CheckDelivery(size_t index = 0) const
  {
    TEST_LESS(index, m_deliveries.size(), ());
    auto const & delivered = m_deliveries[index];
    TEST_EQUAL(delivered.m_width, 1, ());
    TEST_EQUAL(delivered.m_height, 1, ());
    TEST_EQUAL(delivered.m_rgba, (std::vector<uint8_t>{255, 0, 0, 255}), ());
    TEST(delivered.m_thread == std::this_thread::get_id(), ());
  }

  std::vector<Delivery> m_deliveries;
  std::vector<HttpClient::CompletionHandler> m_pending;

private:
  std::string const m_subdir;
  platform::tests_support::ScopedDirCleanup m_cleanup;
};

class TestFramework : public Framework
{
public:
  TestFramework() : Framework({}, false /* loadMaps */) {}

  void SetProvider(std::unique_ptr<RasterTileProvider> provider) { m_rasterTileProvider = std::move(provider); }
};
}  // namespace

UNIT_TEST(RasterTileProvider_HeldHttpSuccessAfterDestruction)
{
  Fixture f("late_http");
  auto runner = std::make_unique<Platform::ThreadRunner>();
  auto provider = f.MakeProvider();
  TEST(provider->RequestTile(kTile, kMode), ());
  DrainFile();
  TEST_EQUAL(f.m_pending.size(), 1, ());

  provider.reset();
  runner.reset();
  CompleteOnTransportThread(std::move(f.m_pending[0]));
  DrainRasterGui();
  TEST(f.m_deliveries.empty(), ());
  TEST(!GetPlatform().IsFileExistsByFullPath(f.CachePath()), ());
}

UNIT_TEST(RasterTileProvider_StoppedHttpCannotOverwriteReplacementCache)
{
  Fixture f("replacement_cache");
  Platform::ThreadRunner runner;
  auto oldProvider = f.MakeProvider(0 /* maxCacheBytes */);
  TEST(oldProvider->RequestTile(kTile, kMode), ());
  DrainFile();
  TEST_EQUAL(f.m_pending.size(), 1, ());
  oldProvider.reset();

  auto replacement = f.MakeProvider();
  TEST(replacement->RequestTile(kTile, kMode), ());
  DrainFile();
  TEST_EQUAL(f.m_pending.size(), 2, ());
  auto newImage = Success();
  // Extra encoded bytes distinguish the new cache entry while preserving the decoded pixel.
  newImage.m_serverResponse += "replacement";
  f.m_pending[1](newImage);
  DrainRasterGui();
  TEST_EQUAL(f.m_deliveries.size(), 1, ());
  f.CheckDelivery();

  CompleteOnTransportThread(std::move(f.m_pending[0]));
  DrainRasterGui();
  std::string cached;
  FileReader(f.CachePath()).ReadAsString(cached);
  TEST_EQUAL(cached, newImage.m_serverResponse, ());
  TEST_EQUAL(f.m_deliveries.size(), 1, ());
}

UNIT_TEST(RasterTileProvider_QueuedFileWorkAfterDestruction)
{
  Fixture f("queued_file");
  Platform::ThreadRunner runner;
  auto release = std::make_shared<std::promise<void>>();
  auto released = release->get_future().share();
  TEST(GetPlatform().RunTask(Platform::Thread::File, [released] { released.wait(); }).m_isSuccess, ());
  SCOPE_GUARD(unblock, [release] { release->set_value(); });

  auto oldProvider = f.MakeProvider(0 /* maxCacheBytes */);
  TEST(oldProvider->RequestTile(kTile, kMode), ());
  oldProvider.reset();
  auto replacement = f.MakeProvider();
  {
    FileWriter writer(f.CachePath());
    writer.Write(kPng, sizeof(kPng));
  }
  TEST(replacement->RequestTile(kTile, kMode), ());
  release->set_value();
  unblock.release();
  DrainFile();
  DrainRasterGui();

  TEST(f.m_pending.empty(), ());
  TEST_EQUAL(f.m_deliveries.size(), 1, ());
  f.CheckDelivery();
  TEST(GetPlatform().IsFileExistsByFullPath(f.CachePath()), ());
}

UNIT_TEST(RasterTileProvider_RunningFileWorkRetainsState)
{
  Fixture f("running_file");
  Platform::ThreadRunner runner;
  auto entered = std::make_shared<std::promise<void>>();
  auto started = entered->get_future();
  auto release = std::make_shared<std::promise<void>>();
  auto released = release->get_future().share();
  SCOPE_GUARD(unblock, [release] { release->set_value(); });
  auto provider =
      std::make_unique<RasterTileProvider>(f.Params(), f.Ready(), [entered, released](auto const &, auto handler)
  {
    entered->set_value();
    released.wait();
    // StartDownload is still on the File stack when the wrapper is destroyed.
    handler(Success());
    return RasterTileProvider::TCancelFn{};
  });
  TEST(provider->RequestTile(kTile, kMode), ());
  TEST(started.wait_for(5s) == std::future_status::ready, ());
  provider.reset();
  release->set_value();
  unblock.release();
  DrainFile();
  DrainRasterGui();
  TEST(f.m_deliveries.empty(), ());
  TEST(!GetPlatform().IsFileExistsByFullPath(f.CachePath()), ());
}

UNIT_TEST(RasterTileProvider_QueuedGuiDeliveryDroppedAfterShutdown)
{
  Fixture f("queued_gui");
  auto runner = std::make_unique<Platform::ThreadRunner>();
  auto provider = f.MakeProvider();
  TEST(provider->RequestTile(kTile, kMode), ());
  DrainFile();
  TEST_EQUAL(f.m_pending.size(), 1, ());
  CompleteOnTransportThread(std::move(f.m_pending[0]));
  TEST(f.m_deliveries.empty(), ());

  provider->Shutdown();
  TEST(!provider->RequestTile(kTile, kMode), ("Stopped providers reject work even while worker queues are running"));
  runner.reset();
  // Render callbacks retain the wrapper until engine teardown and must reject new submissions.
  bool accepted = true;
  std::thread render([&]
  {
    accepted = provider->RequestTile(kTile, kMode);
    provider->CancelTile(kTile, kMode);
  });
  render.join();
  TEST(!accepted, ());
  provider.reset();
  DrainRasterGui();
  TEST(f.m_deliveries.empty(), ());
}

UNIT_TEST(RasterTileProvider_GuiAffinityAndReentrantDestruction)
{
  for (bool const completeOnGui : {false, true})
  {
    Fixture f(completeOnGui ? "gui_completion" : "transport_completion");
    Platform::ThreadRunner runner;
    std::unique_ptr<RasterTileProvider> provider;
    auto ready = f.Ready();
    provider = std::make_unique<RasterTileProvider>(f.Params(), [&](auto &&... args)
    {
      ready(std::forward<decltype(args)>(args)...);
      provider.reset();
    }, f.Download());
    TEST(provider->RequestTile(kTile, kMode), ());
    DrainFile();
    TEST_EQUAL(f.m_pending.size(), 1, ());
    if (completeOnGui)
      f.m_pending[0](Success());
    else
      CompleteOnTransportThread(std::move(f.m_pending[0]));
    DrainRasterGui();
    TEST(!provider, ());
    TEST_EQUAL(f.m_deliveries.size(), 1, ());
    f.CheckDelivery();
  }
}

UNIT_TEST(RasterTileProvider_CancelRerequestRejectsOldHttpCompletion)
{
  for (uint64_t const generation : {0, 42})
  {
    Fixture f(generation == 0 ? "cancel_http_same_generation" : "cancel_http_new_generation");
    Platform::ThreadRunner runner;
    RasterTileProvider provider(f.Params(), f.Ready(), f.Download());
    TEST(provider.RequestTile(kTile, kMode), ());
    DrainFile();
    provider.CancelTile(kTile, kMode);
    df::TileKey const newTile(kTile, generation, 0);
    TEST(provider.RequestTile(newTile, kMode), ());
    DrainFile();
    TEST_EQUAL(f.m_pending.size(), 2, ());

    CompleteOnTransportThread(std::move(f.m_pending[0]));
    DrainRasterGui();
    TEST(f.m_deliveries.empty(), ());
    CompleteOnTransportThread(std::move(f.m_pending[1]));
    DrainRasterGui();
    TEST_EQUAL(f.m_deliveries.size(), 1, ());
    TEST_EQUAL(f.m_deliveries[0].m_tile.m_generation, generation, ());
  }
}

UNIT_TEST(RasterTileProvider_CancelRerequestRejectsQueuedGuiDelivery)
{
  Fixture f("cancel_gui");
  Platform::ThreadRunner runner;
  auto provider = f.MakeProvider();
  TEST(provider->RequestTile(kTile, kMode), ());
  DrainFile();
  TEST_EQUAL(f.m_pending.size(), 1, ());
  CompleteOnTransportThread(std::move(f.m_pending[0]));
  provider->CancelTile(kTile, kMode);
  df::TileKey const newTile(kTile, 42, 0);
  TEST(provider->RequestTile(newTile, kMode), ());
  DrainFile();
  DrainRasterGui();

  TEST_EQUAL(f.m_deliveries.size(), 1, ());
  TEST_EQUAL(f.m_deliveries[0].m_tile.m_generation, 42, ());
  TEST_EQUAL(f.m_pending.size(), 1, ("The new request should hit the cache"));
  f.CheckDelivery();
}

UNIT_TEST(RasterTileProvider_FrameworkStopsProviderBeforeWorkers)
{
  Fixture f("framework_shutdown");
  auto framework = std::make_unique<TestFramework>();
  auto provider = f.MakeProvider();
  auto * rawProvider = provider.get();
  framework->SetProvider(std::move(provider));
  TEST(rawProvider->RequestTile(kTile, kMode), ());
  DrainFile();
  TEST_EQUAL(f.m_pending.size(), 1, ());
  framework.reset();
  CompleteOnTransportThread(std::move(f.m_pending[0]));
  DrainRasterGui();
  TEST(f.m_deliveries.empty(), ());
  TEST(!GetPlatform().IsFileExistsByFullPath(f.CachePath()), ());
}

UNIT_TEST(RasterTileProvider_FrameworkRecreationDropsOldGuiDelivery)
{
  Fixture f("framework_recreation");
  TestFramework framework;
  auto oldProvider = f.MakeProvider();
  TEST(oldProvider->RequestTile(kTile, kMode), ());
  framework.SetProvider(std::move(oldProvider));
  DrainFile();
  TEST_EQUAL(f.m_pending.size(), 1, ());
  CompleteOnTransportThread(std::move(f.m_pending[0]));

  framework.DestroyDrapeEngine();
  auto replacement = f.MakeProvider();
  TEST(replacement->RequestTile(df::TileKey(kTile, 42, 0), kMode), ());
  framework.SetProvider(std::move(replacement));
  DrainFile();
  DrainRasterGui();

  TEST_EQUAL(f.m_deliveries.size(), 1, ());
  TEST_EQUAL(f.m_deliveries[0].m_tile.m_generation, 42, ());
  f.CheckDelivery();
}
}  // namespace raster_tile_provider_tests
