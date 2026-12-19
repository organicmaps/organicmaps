#include "testing/testing.hpp"

#include "search-v2/feature_id.hpp"
#include "search-v2/prediction_index.hpp"

#include "coding/reader.hpp"
#include "coding/writer.hpp"

#include "geometry/mercator.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

namespace search_v2_prediction_index_tests
{
using search::v2::geom::PredictionIndex;

// The bounds of a map of the whole world.
m2::RectD const kWorld = mercator::Bounds::FullRect();

std::vector<uint8_t> Serialize(std::vector<m2::RectD> const & bounds, m2::RectD const & domain = kWorld)
{
  std::vector<uint8_t> bytes;
  MemWriter writer(bytes);
  PredictionIndex::Builder builder(static_cast<uint32_t>(bounds.size()), domain, writer);
  for (auto const & rect : bounds)
    builder.Add(rect);
  builder.Finish();
  return bytes;
}

UNIT_TEST(SearchV2_PredictionIndex_LocalIdBlocks)
{
  auto const empty = Serialize({});
  TEST_EQUAL(empty, std::vector<uint8_t>{0}, ());
  PredictionIndex const emptyIndex(MemReader(empty.data(), empty.size()), kWorld);
  TEST_EQUAL(emptyIndex.GetFeatureCount(), 0, ());

  std::vector<m2::RectD> bounds(129, {-51.0, -51.0, -49.0, -49.0});
  for (size_t i = 64; i < 128; ++i)
    bounds[i] = {49.0, 49.0, 51.0, 51.0};
  bounds.back() = {-1.0, 79.0, 1.0, 81.0};
  auto const bytes = Serialize(bounds);
  TEST_EQUAL(bytes.size(), 26, ("Feature count and three 8-byte bounds"));
  // Check the serialized bounds and conservative rounding, including a partial block.
  std::vector<uint8_t> const expected{129, 1,  186, 91, 186, 91, 40,  93, 40,  93,  215, 162, 215,
                                      162, 69, 164, 69, 164, 72, 127, 44, 184, 183, 128, 154, 185};
  TEST_EQUAL(bytes, expected, ());
  PredictionIndex const index(MemReader(bytes.data(), bytes.size()), kWorld);
  TEST_EQUAL(index.GetFeatureCount(), bounds.size(), ());

  TEST(index.MayIntersect(0, bounds[0]), ());
  TEST(index.MayIntersect(63, bounds[0]), ());
  TEST(!index.MayIntersect(64, bounds[0]), ());
  TEST(index.MayIntersect(64, bounds[64]), ());
  TEST(index.MayIntersect(127, bounds[64]), ());
  TEST(!index.MayIntersect(128, bounds[64]), ());
  TEST(index.MayIntersect(128, bounds[128]), ());
  TEST(!index.MayIntersect(0, m2::RectD()), ());
  TEST_EQUAL(index.EncodeBounds(kWorld), PredictionIndex::kAnywhere, ());
}

UNIT_TEST(SearchV2_PredictionIndex_IndependentFeatureGroups)
{
  feature::DataHeader header;
  // Neither POIs nor places start at a native 64-feature block boundary.
  header.SetFeatureOffsets({3, 68, 133, 134});
  for (auto const type : {search::v2::Type::POI, search::v2::Type::PLACE})
  {
    std::vector<m2::RectD> bounds(search::v2::GetFeatureCount(header, type), {-80.0, -80.0, -79.0, -79.0});
    bounds.back() = {79.0, 79.0, 80.0, 80.0};
    auto const bytes = Serialize(bounds);
    PredictionIndex const index(MemReader(bytes.data(), bytes.size()), kWorld);
    auto const [begin, end] = search::v2::GetFeatureRange(header, type);
    auto const first = search::v2::GetLocalFeatureId(header, type, begin);
    auto const last = search::v2::GetLocalFeatureId(header, type, end - 1);
    TEST_EQUAL(first, 0, (type));
    TEST_EQUAL(last, 64, (type));
    TEST(index.MayIntersect(first, bounds.front()), (type));
    TEST(!index.MayIntersect(first, bounds.back()), (type));
    TEST(index.MayIntersect(last, bounds.back()), (type));
    TEST(!index.MayIntersect(last, bounds.front()), (type));
  }
}

UNIT_TEST(SearchV2_PredictionIndex_EntireStreet)
{
  std::vector<m2::RectD> bounds(65, {80.0, 80.0, 81.0, 81.0});
  // Native sorting uses a street's mean input vertex position, which can be far from its ends.
  bounds.back() = {-120.0, -40.0, 120.0, 40.0};
  auto const bytes = Serialize(bounds);
  PredictionIndex const index(MemReader(bytes.data(), bytes.size()), kWorld);
  for (auto const point : {m2::PointD{-120.0, -40.0}, m2::PointD{0.0, 0.0}, m2::PointD{120.0, 40.0}})
  {
    m2::RectD const query(point, point);
    TEST(index.MayIntersect(64, query), (point));
    TEST(!index.MayIntersect(0, query), (point));
  }
}

UNIT_TEST(SearchV2_PredictionIndex_QuantizationIsConservative)
{
  // The bounds of the world, of a region, of a line and of a point.
  for (auto const & domain : {kWorld, m2::RectD(30.0, 59.0, 30.5, 59.25), m2::RectD(30.0, 59.0, 30.0, 59.25),
                              m2::RectD(30.0, 59.0, 30.0, 59.0)})
  {
    std::mt19937 rng(0);
    std::uniform_real_distribution<double> part(0.0, 1.0);
    auto const randomPoint = [&](m2::RectD const & rect)
    { return m2::PointD(rect.minX() + rect.SizeX() * part(rng), rect.minY() + rect.SizeY() * part(rng)); };
    // A rect around the point, up to a tenth of the domain and never empty.
    auto const randomRect = [&](m2::PointD const & point)
    {
      m2::PointD const size(0.1 * domain.SizeX() + 1e-6, 0.1 * domain.SizeY() + 1e-6);
      return m2::RectD(point.x - size.x * part(rng), point.y - size.y * part(rng), point.x + size.x * part(rng),
                       point.y + size.y * part(rng));
    };

    // The features are in the domain.
    std::vector<m2::RectD> bounds;
    m2::RectD blockBounds;
    for (size_t i = 0; i < 4097; ++i)
    {
      if (i % PredictionIndex::kBlockSize == 0)
      {
        blockBounds = randomRect(randomPoint(domain));
        blockBounds.Intersect(domain);
      }
      bounds.push_back(blockBounds);
    }
    bounds.front() = domain;
    auto const bytes = Serialize(bounds, domain);
    PredictionIndex const index(MemReader(bytes.data(), bytes.size()), domain);
    for (size_t i = 0; i < bounds.size(); i += PredictionIndex::kBlockSize)
    {
      auto const id = static_cast<uint32_t>(i);
      auto const & rect = bounds[i];
      for (auto const point : {rect.LeftBottom(), rect.RightBottom(), rect.LeftTop(), rect.RightTop(), rect.Center()})
        TEST(index.MayIntersect(id, m2::RectD(point, point)), (domain, i, point));
      // The rects which intersect the block, also across the edges of the domain, intersect its bounds:
      // by MayIntersect and as a join does.
      for (size_t j = 0; j < 20; ++j)
      {
        auto const query = randomRect(randomPoint(rect));
        TEST(index.MayIntersect(id, query), (domain, i, query));
        auto const a = index.GetBounds(id), b = index.EncodeBounds(query);
        TEST(a[0] <= b[2] && b[0] <= a[2] && a[1] <= b[3] && b[1] <= a[3], (domain, i, query));
      }
    }
  }
}

// The steps of the bounds of a region are meters: two blocks of a street are told apart.
UNIT_TEST(SearchV2_PredictionIndex_RegionSteps)
{
  m2::RectD const domain(30.0, 59.0, 30.5, 59.25);
  // About 100 m between the blocks.
  std::vector<m2::RectD> bounds(64, {30.1000, 59.1000, 30.1010, 59.1010});
  bounds.resize(128, {30.1020, 59.1000, 30.1030, 59.1010});
  auto const bytes = Serialize(bounds, domain);
  TEST_EQUAL(bytes.size(), 18, ("Feature count and two 8-byte bounds"));
  PredictionIndex const index(MemReader(bytes.data(), bytes.size()), domain);

  m2::RectD const first(bounds[0].Center(), bounds[0].Center());
  m2::RectD const second(bounds[64].Center(), bounds[64].Center());
  TEST(index.MayIntersect(0, first), ());
  TEST(!index.MayIntersect(0, second), ());
  TEST(index.MayIntersect(64, second), ());
  TEST(!index.MayIntersect(64, first), ());

  // The same blocks in the bounds of the world: a step is more than the distance between them.
  auto const worldBytes = Serialize(bounds);
  PredictionIndex const worldIndex(MemReader(worldBytes.data(), worldBytes.size()), kWorld);
  TEST(worldIndex.MayIntersect(0, second), ());
  TEST(worldIndex.MayIntersect(64, first), ());

  // No feature is beyond the bounds of the map: the bounds of a rect there, like the ones of no rect, meet only a
  // feature which may be anywhere.
  m2::RectD const beyond(30.51, 59.26, 30.52, 59.27);
  TEST(!index.MayIntersect(0, beyond), ());
  TEST(!index.MayIntersect(64, beyond), ());
  TEST_EQUAL(index.EncodeBounds(beyond), PredictionIndex::kNowhere, ());
  TEST_EQUAL(index.EncodeBounds(m2::RectD()), PredictionIndex::kNowhere, ());
  TEST(!PredictionIndex::IsIntersect(index.GetBounds(0), PredictionIndex::kNowhere), ());
  TEST(!PredictionIndex::IsIntersect(index.GetBounds(64), PredictionIndex::kNowhere), ());
  TEST(PredictionIndex::IsIntersect(PredictionIndex::kAnywhere, PredictionIndex::kNowhere), ());
  // The bounds of a rect in the map meet the ones of its block only.
  TEST(PredictionIndex::IsIntersect(index.GetBounds(0), index.EncodeBounds(first)), ());
  TEST(!PredictionIndex::IsIntersect(index.GetBounds(0), index.EncodeBounds(second)), ());
  TEST_EQUAL(index.EncodeBounds(domain), PredictionIndex::kAnywhere, ());
}

// The distance to the bounds of the block of a feature: zero inside them, not more than to the feature.
UNIT_TEST(SearchV2_PredictionIndex_Distance)
{
  m2::RectD const domain(0.0, 0.0, 100.0, 100.0);
  // Two blocks: the features of the first one around (10, 10), of the second one around (60, 80).
  std::vector<m2::RectD> bounds(PredictionIndex::kBlockSize, {9.0, 9.0, 11.0, 11.0});
  bounds.resize(2 * PredictionIndex::kBlockSize, {59.0, 79.0, 61.0, 81.0});
  bounds[1] = {9.5, 9.5, 12.0, 10.0};
  auto const bytes = Serialize(bounds, domain);
  PredictionIndex const index(MemReader(bytes.data(), bytes.size()), domain);

  // A step of the bounds is 100 / 65535 of the domain, and the bounds are a step wider.
  double constexpr kEps = 0.01;
  auto const distance = [&index](uint32_t id, m2::PointD const & point)
  { return std::sqrt(index.GetSquaredDistance(id, point)); };

  // The block has the bounds of all its features: (9, 9) - (12, 11).
  TEST_EQUAL(distance(0, {10.0, 10.0}), 0.0, ());
  TEST_EQUAL(distance(5, {11.9, 9.1}), 0.0, ());
  TEST_ALMOST_EQUAL_ABS(distance(0, {15.0, 10.0}), 3.0, kEps, ());
  TEST_ALMOST_EQUAL_ABS(distance(63, {10.0, 5.0}), 4.0, kEps, ());
  TEST_ALMOST_EQUAL_ABS(distance(1, {15.0, 15.0}), 5.0, kEps, ());
  TEST_ALMOST_EQUAL_ABS(distance(64, {10.0, 10.0}), std::hypot(49.0, 69.0), kEps, ());
  TEST_EQUAL(distance(100, {60.0, 80.0}), 0.0, ());

  // Not more than the distance to the bounds of a feature itself.
  m2::PointD const point(40.0, 30.0);
  for (uint32_t id = 0; id < bounds.size(); ++id)
  {
    double const dx = std::max({bounds[id].minX() - point.x, 0.0, point.x - bounds[id].maxX()});
    double const dy = std::max({bounds[id].minY() - point.y, 0.0, point.y - bounds[id].maxY()});
    TEST_LESS_OR_EQUAL(distance(id, point), std::hypot(dx, dy), (id));
  }
}
// The bounds of a block grown by the margin of a distance hold the bounds of everything within the distance of its
// features, anywhere in the map.
UNIT_TEST(SearchV2_PredictionIndex_Margin)
{
  m2::RectD const domain(30.0, 59.0, 30.5, 59.25);
  std::vector<m2::RectD> const bounds(64, {30.1000, 59.1000, 30.1010, 59.1010});
  auto const bytes = Serialize(bounds, domain);
  PredictionIndex const index(MemReader(bytes.data(), bytes.size()), domain);

  for (double const meters : {1.0, 10.0, 20.0, 300.0})
  {
    auto const margin = index.GetMargin(meters);
    for (auto const & point : {domain.LeftBottom(), domain.RightTop(), domain.Center(), m2::PointD(30.2, 59.2)})
    {
      auto const feature = index.EncodeBounds(m2::RectD(point, point));
      auto const grown = PredictionIndex::Inflate(feature, margin);
      auto const around = index.EncodeBounds(mercator::RectByCenterXYAndSizeInMeters(point, meters));
      TEST_LESS_OR_EQUAL(grown[0], around[0], (meters, point));
      TEST_LESS_OR_EQUAL(grown[1], around[1], (meters, point));
      TEST_GREATER_OR_EQUAL(grown[2], around[2], (meters, point));
      TEST_GREATER_OR_EQUAL(grown[3], around[3], (meters, point));
    }
    // The margin is not of the whole map.
    TEST_LESS(margin.m_x, 0x8000, (meters));
    TEST_LESS(margin.m_y, 0x8000, (meters));
  }

  // The grown bounds stay in the range. No margin is known without an index: anywhere.
  TEST_EQUAL(PredictionIndex::Inflate({1, 2, 0xFFFD, 0xFFFE}, {5, 5}), PredictionIndex::kAnywhere, ());
  TEST_EQUAL(PredictionIndex::Inflate({100, 200, 300, 400}, {5, 7}), PredictionIndex::Bounds({95, 193, 305, 407}), ());
  TEST_EQUAL(PredictionIndex::Inflate({100, 200, 300, 400}, PredictionIndex::Margin()), PredictionIndex::kAnywhere, ());
}
}  // namespace search_v2_prediction_index_tests
