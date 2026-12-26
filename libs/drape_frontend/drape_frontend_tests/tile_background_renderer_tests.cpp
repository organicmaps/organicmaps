#include "testing/testing.hpp"

#include "drape_frontend/message_queue.hpp"
#include "drape_frontend/message_subclasses.hpp"
#include "drape_frontend/tile_background_renderer.hpp"
#include "drape_frontend/tile_key.hpp"
#include "drape_frontend/tile_utils.hpp"

#include "drape/drape_global.hpp"
#include "drape/drape_tests/testing_graphics_context.hpp"
#include "drape/pointers.hpp"
#include "drape/texture_manager.hpp"

#include "geometry/rect2d.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace tile_background_renderer_tests
{
using df::CoverageResult;
using df::TileBackgroundRenderer;
using df::TileKey;

// A level handover spans an asynchronous read, decode, and delivery. These tests
// drive the tile lifecycle and verify that retained imagery covers that interval.
class TestTexturePool : public dp::TexturePool
{
public:
  explicit TestTexturePool(uint32_t tilePx = 256)
    : dp::TexturePool(dp::TexturePoolDesc{
          .m_textureWidth = tilePx, .m_textureHeight = tilePx, .m_format = dp::TextureFormat::RGBA8})
  {}

  size_t GetAvailableCount() const override { return 1024; }
  TextureId AcquireTexture(ref_ptr<dp::GraphicsContext>) override { return ++m_lastId; }
  void ReleaseTexture(ref_ptr<dp::GraphicsContext>, TextureId id) override { m_released.push_back(id); }
  void UpdateTextureData(ref_ptr<dp::GraphicsContext>, TextureId, uint32_t, uint32_t, uint32_t, uint32_t,
                         ref_ptr<void>) override
  {}
  ref_ptr<dp::Texture> GetTexture(TextureId) override { return nullptr; }

  std::vector<TextureId> m_released;
  TextureId m_lastId = 0;
};

// The three coverages span the same ground: 2x2 tiles at z16 == 4x4 at z17 == 8x8 at z18.
CoverageResult constexpr kCoverageZ16{.m_minTileX = 0, .m_maxTileX = 2, .m_minTileY = 0, .m_maxTileY = 2};
CoverageResult constexpr kCoverageZ17{.m_minTileX = 0, .m_maxTileX = 4, .m_minTileY = 0, .m_maxTileY = 4};
CoverageResult constexpr kCoverageZ18{.m_minTileX = 0, .m_maxTileX = 8, .m_minTileY = 0, .m_maxTileY = 8};

class TileBackgroundRendererTest
{
public:
  TileBackgroundRendererTest()
    : m_renderer(
          [this](TileKey const & key, dp::BackgroundMode)
  {
    m_reads.push_back(key);
    return true;
  }, [this](TileKey const & key, dp::BackgroundMode mode)
  {
    m_cancels.push_back(key);
    m_cancelModes.push_back(mode);
  }, dp::BackgroundMode::Satellite)
  {}

  ref_ptr<dp::GraphicsContext> GetContext() { return make_ref<dp::GraphicsContext>(&m_contextImpl); }

  TileKey ResolveRequest(TileKey const & key) const
  {
    if (key.m_generation != 0)
      return key;
    auto const it =
        std::find_if(m_reads.rbegin(), m_reads.rend(), [&key](TileKey const & requested) { return requested == key; });
    return it == m_reads.rend() ? key : *it;
  }

  void UpdateViewport(CoverageResult const & coverage, int zoomLevel)
  {
    m_renderer.OnUpdateViewport(GetContext(), coverage, zoomLevel);
  }

  dp::TexturePool::TextureId DeliverTile(TileKey const & key, std::string const & imageUid = {})
  {
    auto const requestKey = ResolveRequest(key);
    auto const textureId = m_pool.AcquireTexture(GetContext());
    m_renderer.AssignTileBackgroundImage(GetContext(), requestKey,
                                         imageUid.empty() ? requestKey.Coord2String() : imageUid,
                                         make_ref<dp::TexturePool>(&m_pool), textureId, dp::BackgroundMode::Satellite,
                                         m2::RectF(0.0f, 0.0f, 1.0f, 1.0f));
    return textureId;
  }

  std::vector<TileBackgroundRenderer::TileRect> GetTileRects(TileKey const & key,
                                                             m2::RectF const & textureRect = {0, 0, 1, 1}) const
  {
    std::vector<TileBackgroundRenderer::TileRect> rects;
    m_renderer.GetTileRects(key, textureRect, rects);
    return rects;
  }

  bool IsCoveredByCurrentZoom(TileKey const & key) const { return GetTileRects(key).empty(); }

  // For a coverage without failed reads, re-entering it requests exactly the tiles no longer bound.
  std::vector<TileKey> ProbeUnboundTiles(CoverageResult const & coverage, int zoomLevel)
  {
    m_reads.clear();
    UpdateViewport(coverage, zoomLevel);
    return m_reads;
  }

  std::vector<TileKey> LoadZ16()
  {
    UpdateViewport(kCoverageZ16, 16);
    TEST_EQUAL(m_reads.size(), size_t{4}, ());
    auto const tiles = m_reads;
    for (auto const & key : tiles)
      DeliverTile(key);
    return tiles;
  }

  std::vector<TileKey> m_reads, m_cancels;
  std::vector<dp::BackgroundMode> m_cancelModes;
  TestingGraphicsContext m_contextImpl;
  TestTexturePool m_pool;
  TileBackgroundRenderer m_renderer;
};

// The probe itself: a bound tile is never re-requested. Everything below depends on this.
UNIT_CLASS_TEST(TileBackgroundRendererTest, BoundTilesAreNotReRequested)
{
  LoadZ16();
  TEST(ProbeUnboundTiles(kCoverageZ16, 16).empty(), ("Re-entering the same viewport must request nothing"));
}

// The level being left keeps covering the viewport until the replacement level resolves completely.
UNIT_CLASS_TEST(TileBackgroundRendererTest, ZoomChangeKeepsPreviousLevelUntilLoaded)
{
  LoadZ16();

  m_reads.clear();
  UpdateViewport(kCoverageZ17, 17);
  TEST_EQUAL(m_reads.size(), size_t{16}, ("The new level must still be requested"));

  // One z17 tile lands, 15 are still in flight.
  DeliverTile(m_reads.front());

  TEST(ProbeUnboundTiles(kCoverageZ16, 16).empty(), ("The previous level must stay bound while z17 loads"));
}

// ... but only until the new level is complete, otherwise the layer would keep paying for a second
// set of tiles (memory and overdraw) forever.
UNIT_CLASS_TEST(TileBackgroundRendererTest, FallbackIsRetiredOnceNewLevelIsLoaded)
{
  LoadZ16();

  m_reads.clear();
  UpdateViewport(kCoverageZ17, 17);
  auto const z17Tiles = m_reads;
  for (auto const & key : z17Tiles)
    DeliverTile(key);

  TEST_EQUAL(ProbeUnboundTiles(kCoverageZ16, 16).size(), size_t{4},
             ("The fallback must be released once the new level covers the viewport"));
}

// A pinch crosses several levels quickly. Levels that were passed through without ever being drawn
// must not evict the last level that actually was on screen.
UNIT_CLASS_TEST(TileBackgroundRendererTest, FastMultiLevelZoomKeepsLastDrawnLevel)
{
  LoadZ16();

  UpdateViewport(kCoverageZ17, 17);  // nothing delivered: z17 never reaches the screen
  UpdateViewport(kCoverageZ18, 18);

  TEST(ProbeUnboundTiles(kCoverageZ16, 16).empty(), ("A level that never loaded must not evict the drawn one"));
}

// The realistic pinch: the intermediate level is *partly* loaded when the gesture crosses into the
// next one. A level abandoned mid-load covers only a fraction of the viewport, so it must not
// displace the complete level that is still covering the whole screen.
UNIT_CLASS_TEST(TileBackgroundRendererTest, PartlyLoadedLevelDoesNotEvictCompleteOne)
{
  LoadZ16();

  m_reads.clear();
  UpdateViewport(kCoverageZ17, 17);
  DeliverTile(m_reads.front());  // one z17 tile arrives; 15 are still in flight

  UpdateViewport(kCoverageZ18, 18);  // the gesture crosses into z18

  TEST(ProbeUnboundTiles(kCoverageZ16, 16).empty(),
       ("One tile of a half-loaded level must not evict the complete level covering the screen"));
}

// ... but "not complete" must not mean "discard": a level is dropped when it loses the fallback slot,
// so demanding completeness would blank the layer whenever nothing covers the viewport fully.
// Here a pan leaves reads in flight, and the level still covers most of the screen.
UNIT_CLASS_TEST(TileBackgroundRendererTest, LevelWithReadsInFlightIsStillKept)
{
  LoadZ16();

  // Pan: the four loaded tiles stay in view, two new ones are requested and never arrive.
  CoverageResult constexpr widened{.m_minTileX = 0, .m_maxTileX = 3, .m_minTileY = 0, .m_maxTileY = 2};
  m_reads.clear();
  UpdateViewport(widened, 16);
  TEST_EQUAL(m_reads.size(), size_t{2}, ("Only the newly exposed tiles are requested"));

  // Zoom in over the panned viewport while z16 is still incomplete.
  CoverageResult constexpr widenedZ17{.m_minTileX = 0, .m_maxTileX = 6, .m_minTileY = 0, .m_maxTileY = 4};
  UpdateViewport(widenedZ17, 17);

  TEST(ProbeUnboundTiles(kCoverageZ16, 16).empty(), ("A level with reads in flight still covers the screen"));
}

// Same reasoning zooming out: the old level can never cover the larger viewport (its edges are
// ground nothing has ever loaded), yet it is still the best thing to show while z15 loads.
UNIT_CLASS_TEST(TileBackgroundRendererTest, PartialCoverageIsKeptWhenZoomingOut)
{
  LoadZ16();

  // 2x2 tiles at z15 span four times the ground of the loaded z16 set, which covers only its corner.
  CoverageResult constexpr kCoverageZ15{.m_minTileX = 0, .m_maxTileX = 2, .m_minTileY = 0, .m_maxTileY = 2};
  UpdateViewport(kCoverageZ15, 15);

  TEST(ProbeUnboundTiles(kCoverageZ16, 16).empty(), ("Partial cover beats no cover while zooming out"));
}

// Zooming out and back in again is the common gesture; it must not re-fetch anything.
UNIT_CLASS_TEST(TileBackgroundRendererTest, ZoomingBackToARetainedLevelNeedsNoReads)
{
  LoadZ16();

  UpdateViewport(kCoverageZ17, 17);
  TEST(ProbeUnboundTiles(kCoverageZ16, 16).empty(), ("Returning to a retained level must be instant"));
  // And the abandoned z17 reads are cancelled rather than left dangling.
  TEST_EQUAL(m_cancels.size(), size_t{16}, ());
}

// Tiles of the retained level that the viewport has left behind must still be released, so the
// fallback cannot accumulate while panning.
UNIT_CLASS_TEST(TileBackgroundRendererTest, RetainedLevelIsClippedToViewport)
{
  LoadZ16();

  // Zoom onto the single z17 tile (0, 0), which lies strictly inside the z16 tile (0, 0). Strictly:
  // a coverage spanning the whole z16 tile would also retain its three neighbours, since rects that
  // merely share an edge count as intersecting (m2::Rect::IsIntersect) -- the same inclusive test
  // Render() clips with, so such a tile is an off-screen sliver rather than a wrong one.
  CoverageResult constexpr coverageCorner{.m_minTileX = 0, .m_maxTileX = 1, .m_minTileY = 0, .m_maxTileY = 1};
  UpdateViewport(coverageCorner, 17);

  // Only the still-overlapping z16 tile is kept; the three off-screen ones are gone.
  auto const unbound = ProbeUnboundTiles(kCoverageZ16, 16);
  TEST_EQUAL(unbound.size(), size_t{3}, ("Off-viewport tiles of the retained level must be released"));
}

// A fallback tile disappears once all its current-level cells are bound.
UNIT_CLASS_TEST(TileBackgroundRendererTest, FallbackCoveredOnlyWhenAllCellsBound)
{
  LoadZ16();
  UpdateViewport(kCoverageZ17, 17);

  TileKey const fallback(0, 0, 16);
  DeliverTile(TileKey(0, 0, 17));
  DeliverTile(TileKey(1, 0, 17));
  DeliverTile(TileKey(0, 1, 17));
  TEST(!IsCoveredByCurrentZoom(fallback), ("One of four cells is still missing"));

  DeliverTile(TileKey(1, 1, 17));
  TEST(IsCoveredByCurrentZoom(fallback), ("All four cells are bound"));
  TEST(!IsCoveredByCurrentZoom(TileKey(1, 0, 16)), ("Sibling fallback tiles stay visible"));
  // A current-level tile is never subject to the fallback occlusion check.
  TEST(!IsCoveredByCurrentZoom(TileKey(0, 0, 17)), ());
}

// Zooming out, the finer fallback tile is hidden by the single current-level ancestor above it.
UNIT_CLASS_TEST(TileBackgroundRendererTest, FinerFallbackCoveredByBoundAncestor)
{
  CoverageResult constexpr covZ17{.m_minTileX = 0, .m_maxTileX = 2, .m_minTileY = 0, .m_maxTileY = 2};
  UpdateViewport(covZ17, 17);
  for (auto const & key : std::vector<TileKey>(m_reads))
    DeliverTile(key);

  CoverageResult constexpr covZ16{.m_minTileX = 0, .m_maxTileX = 1, .m_minTileY = 0, .m_maxTileY = 1};
  UpdateViewport(covZ16, 16);

  TileKey const finer(0, 0, 17);
  TEST(!IsCoveredByCurrentZoom(finer), ("The z16 ancestor is not bound yet"));
  DeliverTile(TileKey(0, 0, 16));
  TEST(IsCoveredByCurrentZoom(finer), ("The bound ancestor hides the finer tile"));
}

// Only cells inside the coverage are required: cells beyond it lie outside the inflated viewport
// and cannot be seen. A fallback tile entirely outside the coverage is invisible and trivially
// hidden; a visible one still needs every visible cell.
UNIT_CLASS_TEST(TileBackgroundRendererTest, CellsOutsideCoverageNotRequired)
{
  LoadZ16();

  // Zoom onto the ground of z16 (0, 0) only: its four z17 cells are the whole coverage.
  CoverageResult constexpr cornerZ17{.m_minTileX = 0, .m_maxTileX = 2, .m_minTileY = 0, .m_maxTileY = 2};
  UpdateViewport(cornerZ17, 17);

  TEST(IsCoveredByCurrentZoom(TileKey(1, 0, 16)), ("No visible cell -> trivially hidden"));
  TEST(!IsCoveredByCurrentZoom(TileKey(0, 0, 16)), ("All four visible cells are unbound"));
}

// The ancestor lookup must use floor division: round-toward-zero would map the negative-coordinate
// children onto tile (0, 0) instead of (-1, -1).
UNIT_CLASS_TEST(TileBackgroundRendererTest, AncestorLookupUsesFloorForNegativeCoords)
{
  CoverageResult constexpr covZ16{.m_minTileX = -1, .m_maxTileX = 0, .m_minTileY = -1, .m_maxTileY = 0};
  UpdateViewport(covZ16, 16);
  DeliverTile(TileKey(-1, -1, 16));

  TEST(IsCoveredByCurrentZoom(TileKey(-1, -1, 17)), ("floor(-1 / 2) == -1"));
  TEST(IsCoveredByCurrentZoom(TileKey(-2, -2, 17)), ("floor(-2 / 2) == -1"));
  TEST(!IsCoveredByCurrentZoom(TileKey(0, 0, 17)), ("Ancestor (0, 0) is not bound"));
}

// Failed reads deliver no image. The previous level still covers the missing imagery.
UNIT_CLASS_TEST(TileBackgroundRendererTest, FailureKeepsFallback)
{
  LoadZ16();

  m_reads.clear();
  UpdateViewport(kCoverageZ17, 17);
  auto const z17Tiles = m_reads;
  TEST_EQUAL(z17Tiles.size(), size_t{16}, ());
  for (size_t i = 0; i + 1 < z17Tiles.size(); ++i)
    DeliverTile(z17Tiles[i]);
  // The last request delivers no image.

  auto const rects = GetTileRects(TileKey(1, 1, 16));
  TEST_EQUAL(rects.size(), size_t{1}, ("Only the failed cell needs fallback imagery"));
  TEST_EQUAL(rects.front().m_tileKey, z17Tiles.back(), ());
  TEST(ProbeUnboundTiles(kCoverageZ16, 16).empty(), ("The failed cell must keep the previous level bound"));
}

UNIT_CLASS_TEST(TileBackgroundRendererTest, FailingAllNewTilesKeepsFallback)
{
  LoadZ16();
  m_reads.clear();
  UpdateViewport(kCoverageZ17, 17);
  // No image is delivered for any requested tile.

  m_reads.clear();
  for (size_t frame = 0; frame < 60; ++frame)
    UpdateViewport(kCoverageZ17, 17);
  TEST(m_reads.empty(), ("Failed cells must not restart while offline"));
  TEST(ProbeUnboundTiles(kCoverageZ16, 16).empty(), ("All four fallback tiles must remain bound"));
}

UNIT_CLASS_TEST(TileBackgroundRendererTest, FallbackRetiresAfterFailedCellLeavesCoverage)
{
  CoverageResult constexpr parent{.m_minTileX = 0, .m_maxTileX = 1, .m_minTileY = 0, .m_maxTileY = 1};
  UpdateViewport(parent, 16);
  DeliverTile(m_reads.back());

  CoverageResult constexpr children{.m_minTileX = 0, .m_maxTileX = 2, .m_minTileY = 0, .m_maxTileY = 2};
  m_reads.clear();
  UpdateViewport(children, 17);
  auto const requested = m_reads;
  TEST_EQUAL(requested.size(), size_t{4}, ());
  for (size_t i = 0; i + 1 < requested.size(); ++i)
    DeliverTile(requested[i]);
  // The last request delivers no image.

  CoverageResult constexpr remaining{.m_minTileX = 0, .m_maxTileX = 1, .m_minTileY = 0, .m_maxTileY = 2};
  UpdateViewport(remaining, 17);
  TEST_EQUAL(ProbeUnboundTiles(parent, 16).size(), size_t{1},
             ("The loaded cells cover the new viewport, so the fallback must be released"));
}

UNIT_CLASS_TEST(TileBackgroundRendererTest, FailedTileIsNotRetriedOnViewportUpdates)
{
  CoverageResult constexpr coverage{.m_minTileX = 0, .m_maxTileX = 2, .m_minTileY = 0, .m_maxTileY = 2};
  UpdateViewport(coverage, 17);
  auto const requested = m_reads;
  TEST_EQUAL(requested.size(), size_t{4}, ());
  for (size_t i = 1; i < requested.size(); ++i)
    DeliverTile(requested[i]);
  // The first request delivers no image.

  m_reads.clear();
  for (size_t frame = 0; frame < 60; ++frame)
    UpdateViewport(coverage, 17);
  TEST(m_reads.empty(), ("A failed read must not restart on every frame"));
}

UNIT_CLASS_TEST(TileBackgroundRendererTest, FailedTileIsRetriedAfterLeavingCoverage)
{
  CoverageResult constexpr coverage{.m_minTileX = 0, .m_maxTileX = 1, .m_minTileY = 0, .m_maxTileY = 1};
  UpdateViewport(coverage, 17);
  auto const failedRequest = m_reads.back();

  UpdateViewport({}, 17);
  m_reads.clear();
  UpdateViewport(coverage, 17);
  TEST_EQUAL(m_reads.size(), size_t{1}, ("A newly exposed tile must be retried"));
  TEST_EQUAL(m_reads.front(), failedRequest, ());
  TEST_NOT_EQUAL(m_reads.front().m_generation, failedRequest.m_generation, ());
  auto const newRequest = m_reads.front();

  DeliverTile(newRequest);
  TEST(ProbeUnboundTiles(coverage, 17).empty(), ("The new request must bind normally"));
}

UNIT_CLASS_TEST(TileBackgroundRendererTest, FailedTileIsRetriedAfterModeChange)
{
  CoverageResult constexpr coverage{.m_minTileX = 0, .m_maxTileX = 1, .m_minTileY = 0, .m_maxTileY = 1};
  UpdateViewport(coverage, 17);
  auto const failedRequest = m_reads.back();

  m_reads.clear();
  m_renderer.SetBackgroundMode(GetContext(), dp::BackgroundMode::Default);
  m_renderer.SetBackgroundMode(GetContext(), dp::BackgroundMode::Satellite);
  TEST_EQUAL(m_reads.size(), size_t{1}, ("Changing the source must clear failed reads"));
  TEST_NOT_EQUAL(m_reads.front().m_generation, failedRequest.m_generation, ());

  DeliverTile(m_reads.front());
  TEST(ProbeUnboundTiles(coverage, 17).empty(), ("The new source request must bind normally"));
}

UNIT_CLASS_TEST(TileBackgroundRendererTest, FailedTileIsRetriedAfterContextReset)
{
  CoverageResult constexpr coverage{.m_minTileX = 0, .m_maxTileX = 1, .m_minTileY = 0, .m_maxTileY = 1};
  UpdateViewport(coverage, 17);
  auto const failedRequest = m_reads.back();

  m_renderer.ClearContextDependentResources(GetContext());
  m_reads.clear();
  UpdateViewport(coverage, 17);
  TEST_EQUAL(m_reads.size(), size_t{1}, ("A context reset must clear failed reads"));
  TEST_NOT_EQUAL(m_reads.front().m_generation, failedRequest.m_generation, ());

  DeliverTile(m_reads.front());
  TEST(ProbeUnboundTiles(coverage, 17).empty(), ("The new context request must bind normally"));
}

// A provider request can outlive its cancellation. If the tile is requested again before the old
// request completes, the old completion must not consume the new request's awaiting state. Without
// a per-request generation, the following viewport update starts a third, duplicate request while
// the second one is still in flight.
UNIT_CLASS_TEST(TileBackgroundRendererTest, StaleCompletionDoesNotConsumeReRequest)
{
  CoverageResult constexpr first{.m_minTileX = 0, .m_maxTileX = 1, .m_minTileY = 0, .m_maxTileY = 1};
  CoverageResult constexpr second{.m_minTileX = 1, .m_maxTileX = 2, .m_minTileY = 0, .m_maxTileY = 1};
  UpdateViewport(first, 17);  // Request A for |key|.
  TileKey const requestA = m_reads.back();
  UpdateViewport(second, 17);  // Cancel A.
  UpdateViewport(first, 17);   // Request B for the same key.
  TEST_EQUAL(m_cancels.size(), size_t{2}, ());

  TileKey const requestB = m_reads.back();
  DeliverTile(requestA);  // Late completion of A, while B is still in flight.
  TileKey const child(0, 0, 18);
  TEST(!IsCoveredByCurrentZoom(child), ("A stale completion must not restore the tile"));

  m_reads.clear();
  UpdateViewport(first, 17);
  TEST(m_reads.empty(), ("The current request must remain awaited after an older request completes"));
  DeliverTile(requestB);
  TEST(IsCoveredByCurrentZoom(child), ("The replacement must still bind normally"));
}

UNIT_CLASS_TEST(TileBackgroundRendererTest, ContinuousPanningBoundsUnreferencedImages)
{
  for (int x = 0; x < 200; ++x)
  {
    UpdateViewport({.m_minTileX = x, .m_maxTileX = x + 2, .m_minTileY = 0, .m_maxTileY = 1}, 17);
    DeliverTile(TileKey(x, 0, 17));  // The next tile stays awaiting throughout the pan.
  }

  TEST_EQUAL(size_t{m_pool.m_lastId} - m_pool.m_released.size(), size_t{17},
             ("One bound image and at most 16 unused images may remain"));
}

UNIT_CLASS_TEST(TileBackgroundRendererTest, CancellingSiblingKeepsSharedImageBound)
{
  CoverageResult constexpr coverage{.m_minTileX = 0, .m_maxTileX = 2, .m_minTileY = 0, .m_maxTileY = 1};
  CoverageResult constexpr remaining{.m_minTileX = 1, .m_maxTileX = 2, .m_minTileY = 0, .m_maxTileY = 1};
  std::string const uid = "shared-ancestor";
  UpdateViewport(coverage, 17);
  auto const cancelled = m_reads.front();
  DeliverTile(m_reads.back(), uid);

  UpdateViewport(remaining, 17);
  DeliverTile(cancelled, uid);
  for (int x = 10; x < 30; ++x)
    DeliverTile(TileKey(x, 0, 17));
  TEST(m_renderer.HasImage(uid), ("The visible sibling still owns its image"));
  TEST(ProbeUnboundTiles(remaining, 17).empty(), ());
}

UNIT_CLASS_TEST(TileBackgroundRendererTest, ModeChangeDiscardsLateUploads)
{
  UpdateViewport(kCoverageZ16, 16);
  auto const oldRequest = m_reads.front();
  m_renderer.SetBackgroundMode(GetContext(), dp::BackgroundMode::Default);
  TEST_EQUAL(m_cancelModes, std::vector<dp::BackgroundMode>(4, dp::BackgroundMode::Satellite),
             ("Cancellation must target the source that received the requests"));
  DeliverTile(oldRequest, "old-mode");
  TEST(!m_renderer.HasImage("old-mode"), ());
  TEST_EQUAL(m_pool.m_released.size(), size_t{1}, ());
}

UNIT_CLASS_TEST(TileBackgroundRendererTest, BurstDeliveriesPinEveryVisibleImage)
{
  CoverageResult constexpr coverage{.m_minTileX = 0, .m_maxTileX = 5, .m_minTileY = 0, .m_maxTileY = 4};
  UpdateViewport(coverage, 17);
  auto const requested = m_reads;
  TEST_EQUAL(requested.size(), size_t{20}, ());
  for (auto it = requested.rbegin(); it != requested.rend(); ++it)
    DeliverTile(*it);

  TEST(m_pool.m_released.empty(), ("Visible images must not consume the 16-image unused cache"));
  TEST(ProbeUnboundTiles(coverage, 17).empty(), ("Every accepted delivery must bind its image"));
}

UNIT_CLASS_TEST(TileBackgroundRendererTest, SameModeSourceResetReleasesImagesAndRerequestsTiles)
{
  CoverageResult constexpr coverage{.m_minTileX = 0, .m_maxTileX = 3, .m_minTileY = 0, .m_maxTileY = 1};
  UpdateViewport(coverage, 17);
  auto const bound = DeliverTile(TileKey(0, 0, 17), "source-a/bound");
  auto const cached = DeliverTile(TileKey(10, 0, 17), "source-a/cached");
  auto const queued = DeliverTile(TileKey(1, 0, 17), "source-a/queued");
  m_reads.clear();
  m_renderer.SetBackgroundMode(GetContext(), dp::BackgroundMode::Satellite, true /* resetImages */);

  TEST_EQUAL(m_pool.m_released.size(), size_t{3}, ());
  for (auto const id : {bound, cached, queued})
    TEST(std::ranges::find(m_pool.m_released, id) != m_pool.m_released.end(), (id));
  TEST_EQUAL(m_cancels, std::vector<TileKey>{TileKey(2, 0, 17)}, ());
  TEST_EQUAL(m_reads.size(), size_t{3}, ("The reset must start new reads for bound and awaited tiles"));
  for (auto const & key : m_reads)
    DeliverTile(key, "source-b/bound");
  TEST(ProbeUnboundTiles(coverage, 17).empty(), ());
}

UNIT_CLASS_TEST(TileBackgroundRendererTest, SameModeAndOpacityUpdatesPreserveImagery)
{
  CoverageResult constexpr coverage{.m_minTileX = 0, .m_maxTileX = 1, .m_minTileY = 0, .m_maxTileY = 1};
  UpdateViewport(coverage, 17);
  DeliverTile(TileKey(0, 0, 17), "source-a/bound");
  DeliverTile(TileKey(10, 0, 17), "source-a/cached");
  for (float const opacity : {0.5f, 0.9f})
  {
    df::SetTileBackgroundModeMessage const message(dp::BackgroundMode::Satellite, opacity);
    m_renderer.SetBackgroundMode(GetContext(), message.GetMode(), message.NeedResetImages());
    TEST(m_pool.m_released.empty(), ());
    TEST(ProbeUnboundTiles(coverage, 17).empty(), ());
  }
}

UNIT_CLASS_TEST(TileBackgroundRendererTest, ResetReleasesBoundCachedAndQueuedTextures)
{
  UpdateViewport(kCoverageZ16, 16);
  DeliverTile(m_reads.front());
  DeliverTile(TileKey(20, 0, 16));

  df::MessageQueue queue;
  auto const queued = m_pool.AcquireTexture(GetContext());
  queue.PushMessage(make_unique_dp<df::AssignTileBackgroundImageMessage>(
                        GetContext(), m_reads.back(), "queued", make_ref<dp::TexturePool>(&m_pool), queued,
                        dp::BackgroundMode::Satellite, m2::RectF(0, 0, 1, 1)),
                    df::MessagePriority::Normal);

  m_renderer.ClearContextDependentResources(GetContext());
  TEST_EQUAL(m_cancels.size(), size_t{3}, ("Only unresolved reads need cancellation"));
  TEST_EQUAL(m_pool.m_released.size(), size_t{2}, ("The undelivered message still owns its texture"));
  queue.InstantFilter([](ref_ptr<df::Message> message) { return message->IsGraphicsContextDependent(); });
  TEST_EQUAL(m_pool.m_released.size(), size_t{3}, ("Context reset must discard queued uploads"));

  m_renderer.ClearContextDependentResources(GetContext());
  TEST_EQUAL(m_pool.m_released.size(), size_t{3}, ("Repeated cleanup must not release textures twice"));
  TEST_EQUAL(ProbeUnboundTiles(kCoverageZ16, 16).size(), size_t{4}, ());
}

UNIT_CLASS_TEST(TileBackgroundRendererTest, FallbackQuadsDoNotOverlapLoadedChildren)
{
  LoadZ16();
  UpdateViewport(kCoverageZ17, 17);
  DeliverTile(TileKey(0, 0, 17));

  auto rects = GetTileRects(TileKey(0, 0, 16));
  TEST_EQUAL(rects.size(), size_t{3}, ());
  TileKey const expectedKeys[] = {{0, 1, 17}, {1, 0, 17}, {1, 1, 17}};
  m2::RectF const expectedUVs[] = {{0, 0.5f, 0.5f, 1}, {0.5f, 0, 1, 0.5f}, {0.5f, 0.5f, 1, 1}};
  for (size_t i = 0; i < rects.size(); ++i)
  {
    TEST_EQUAL(rects[i].m_tileKey, expectedKeys[i], ());
    TEST_EQUAL(rects[i].m_textureRect, expectedUVs[i], ());
  }

  m_renderer.GetTileRects(TileKey(0, 0, 17), {0, 0, 1, 1}, rects);
  for (int x = 0; x < 2; ++x)
  {
    for (int y = 0; y < 2; ++y)
    {
      auto const center = TileKey(x, y, 17).GetGlobalRect(false).Center();
      auto const count = std::count_if(rects.begin(), rects.end(), [&](auto const & rect)
      { return rect.m_tileKey.GetGlobalRect(false).IsPointInside(center); });
      TEST_EQUAL(count, 1, ("Transparent imagery must be drawn exactly once", x, y));
    }
  }
}

UNIT_CLASS_TEST(TileBackgroundRendererTest, FallbackPreservesCroppedUVsAtNegativeCoordinates)
{
  CoverageResult constexpr parentCoverage{.m_minTileX = -1, .m_maxTileX = 0, .m_minTileY = -1, .m_maxTileY = 0};
  UpdateViewport(parentCoverage, 16);
  DeliverTile(TileKey(-1, -1, 16));
  CoverageResult constexpr childCoverage{.m_minTileX = -2, .m_maxTileX = 0, .m_minTileY = -2, .m_maxTileY = 0};
  UpdateViewport(childCoverage, 17);
  DeliverTile(TileKey(-2, -2, 17));
  DeliverTile(TileKey(-2, -1, 17));
  DeliverTile(TileKey(-1, -2, 17));

  auto const rects = GetTileRects(TileKey(-1, -1, 16), {0.25f, 0.5f, 0.5f, 0.75f});
  TEST_EQUAL(rects.size(), size_t{1}, ());
  TEST_EQUAL(rects.front().m_tileKey, TileKey(-1, -1, 17), ());
  TEST_EQUAL(rects.front().m_textureRect, m2::RectF(0.375f, 0.625f, 0.5f, 0.75f), ());
}

UNIT_CLASS_TEST(TileBackgroundRendererTest, LargeZoomJumpSplitsOnlyVisibleFallbackCells)
{
  CoverageResult constexpr parentCoverage{.m_minTileX = 0, .m_maxTileX = 1, .m_minTileY = 0, .m_maxTileY = 1};
  UpdateViewport(parentCoverage, 4);
  DeliverTile(TileKey(0, 0, 4));
  CoverageResult constexpr childCoverage{.m_minTileX = 42, .m_maxTileX = 44, .m_minTileY = 52, .m_maxTileY = 54};
  UpdateViewport(childCoverage, 20);

  auto const rects = GetTileRects(TileKey(0, 0, 4));
  TEST_EQUAL(rects.size(), size_t{4}, ());
  for (auto const & rect : rects)
  {
    TEST_GREATER_OR_EQUAL(rect.m_tileKey.m_x, 42, ());
    TEST_LESS(rect.m_tileKey.m_x, 44, ());
    TEST_GREATER_OR_EQUAL(rect.m_tileKey.m_y, 52, ());
    TEST_LESS(rect.m_tileKey.m_y, 54, ());
    TEST_EQUAL(rect.m_tileKey.m_zoomLevel, 20, ());
  }
}
}  // namespace tile_background_renderer_tests
