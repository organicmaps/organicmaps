#pragma once

#include "drape_frontend/tile_key.hpp"

#include "drape/drape_global.hpp"

#include "platform/http_client.hpp"

#include "geometry/rect2d.hpp"

#include "base/macros.hpp"

#include <functional>
#include <memory>
#include <string>
#include <vector>

// Downloads XYZ raster tiles, caches encoded PNG/JPEG files under an LRU size cap,
// and delivers RGBA8 data to the tile-background renderer.
class RasterTileProvider
{
public:
  struct Params
  {
    // URL template that must contain the {z}, {x}, {y} placeholders.
    std::string m_urlTemplate;
    // Sub-directory under Platform::WritableDir() used for the on-disk tile cache.
    std::string m_cacheSubdir = "bg_tiles";
    // Minimum source (web-mercator) zoom to request. Tiles below it are skipped (low zooms are
    // often near-empty / look bad for this endpoint).
    int m_minZoom = 0;
    // Maximum source (web-mercator) zoom available on the server. Deeper OM tiles reuse a
    // sub-rect of the ancestor tile at this zoom.
    int m_maxZoom = 19;
    // Optional WGS84 coverage box; tiles fully outside it are skipped (avoids 404 spam).
    double m_minLat = -90.0;
    double m_maxLat = 90.0;
    double m_minLon = -180.0;
    double m_maxLon = 180.0;
    // Upper bound on the on-disk tile cache. Once exceeded, least-recently-used tiles are evicted.
    uint64_t m_maxCacheBytes = 100ull * 1024 * 1024;  // 100 MB
  };

  // GUI-thread delivery for renderer ownership. An empty image UID reports a failed read.
  using TReadyFn =
      std::function<void(df::TileKey const & tileKey, dp::BackgroundMode mode, std::string const & imageUid,
                         uint32_t width, uint32_t height, m2::RectF const & rect, std::vector<uint8_t> && rgba)>;
  using TCancelFn = std::function<void()>;
  // Injectable transport start function. Production uses HttpClient; tests keep and complete the
  // handlers in a controlled order to exercise cancellation and concurrent completion races.
  using TDownloadFn =
      std::function<TCancelFn(std::string const & url, platform::HttpClient::CompletionHandler handler)>;

  RasterTileProvider(Params params, TReadyFn onReady, TDownloadFn downloadFn = {});
  ~RasterTileProvider();

  // Stop submissions and cancel active transport before the renderer or workers are destroyed.
  void Shutdown();

  // Called on the render thread for every newly visible tile. Schedules cache reads on the File
  // thread and starts asynchronous downloads on a cache miss.
  bool RequestTile(df::TileKey const & tileKey, dp::BackgroundMode mode);

  // Called on the render thread when a tile scrolls out of view; drops a not-yet-delivered
  // request so it is neither bound nor uploaded once it finishes.
  void CancelTile(df::TileKey const & tileKey, dp::BackgroundMode mode);

  // Called on the GUI thread. A URL change invalidates pending requests and returns true so the
  // caller can reset renderer bindings. Source-specific disk entries share the same cache cap.
  bool Reconfigure(std::string urlTemplate, uint64_t maxCacheBytes);

  // Source web-mercator XYZ tile plus the UV sub-rect within it that the given OM tile maps to.
  struct SourceTile
  {
    int m_z = -1;
    int m_x, m_y;
    m2::RectF m_rect{0, 0, 1, 1};
    bool IsValid() const { return m_z >= 0; }
    // "z/x/y": image dedup key handed to drape (over-zoom siblings share their ancestor's uid).
    std::string GetUid() const;
    // "z_x_y.tile": on-disk cache key / file name (format-neutral extension; stb sniffs the content).
    std::string GetFileName() const;
  };

  // Maps an OM tile (x, y, zoomLevel) onto its web-mercator XYZ tile. Pure function (no provider
  // state) so it can be unit-tested directly. The OM tile's m_x/m_y MUST be in the 2^(m_zoomLevel-1)
  // grid; feeding indices from a coarser (clamped) grid yields a wrong web tile. Tiles below minZoom
  // or outside the vertical world extent come back with IsValid() == false; tiles deeper than maxZoom
  // sample a sub-rect of the maxZoom ancestor (m_rect).
  static SourceTile ToSourceTile(df::TileKey const & tileKey, int minZoom, int maxZoom);

private:
  struct State;
  std::shared_ptr<State> const m_state;

  DISALLOW_COPY_AND_MOVE(RasterTileProvider);
};
