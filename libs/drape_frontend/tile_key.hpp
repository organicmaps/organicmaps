#pragma once

#include "drape_frontend/batcher_bucket.hpp"

#include "geometry/rect2d.hpp"

#include "base/matrix.hpp"

#include "std/boost_container_hash.hpp"

#include <functional>
#include <string>

class ScreenBase;

namespace df
{
struct TileKey
{
  static constexpr int kNoCoord = -1;
  static constexpr uint8_t kNoZoom = 0;
  static m2::PointI NoCoordinates() { return {kNoCoord, kNoCoord}; }

  TileKey() : m_x(kNoCoord), m_y(kNoCoord), m_zoomLevel(kNoZoom), m_generation(0), m_userMarksGeneration(0) {}
  TileKey(int x, int y, uint8_t zoomLevel);
  TileKey(TileKey const & key, uint64_t generation, uint64_t userMarksGeneration);

  // Coordinate identity groups geometry across generations, including user marks.
  bool operator<(TileKey const & other) const;
  bool operator==(TileKey const & other) const;

  // Batches must not merge geometry from different generations.
  bool LessStrict(TileKey const & other) const;
  bool EqualStrict(TileKey const & other) const;

  m2::RectD GetGlobalRect(bool clipByDataMaxZoom = true) const;

  /// Returns the tile rect wrapped to [-180, 180] X range for data queries.
  /// The Y range is unchanged. Used when querying the feature index for wrapped tiles.
  m2::RectD GetWrappedDataRect(bool clipByDataMaxZoom = true) const;

  math::Matrix<float, 4, 4> GetTileBasedModelView(ScreenBase const & screen) const;

  m2::PointI GetTileCoords() const;

  /// Returns a TileKey with X wrapped to the canonical range for this zoom level.
  /// Used to map extended tiles back to their canonical equivalents for index lookups.
  TileKey GetCanonicalTileKey() const;

  /// Returns the X offset between the extended tile center and the wrapped tile center.
  /// 0 for canonical tiles, +-360 for extended tiles past the antimeridian.
  double GetTileXOffset(bool clipByDataMaxZoom = true) const;

  // GPU batching identity includes generations and bucket; world copies share data.
  uint64_t GetHashValue(BatcherBucket bucket) const;

  std::string Coord2String() const;

  int m_x;
  int m_y;
  uint8_t m_zoomLevel;

  uint64_t m_generation;
  uint64_t m_userMarksGeneration;
};

struct TileKeyStrictComparator
{
  bool operator()(TileKey const & lhs, TileKey const & rhs) const { return lhs.LessStrict(rhs); }
};

std::string DebugPrint(TileKey const & key);
}  // namespace df

namespace std
{
template <>
struct hash<df::TileKey>
{
  size_t operator()(df::TileKey const & key) const
  {
    size_t seed = 0;
    boost::hash_combine(seed, key.m_x);
    boost::hash_combine(seed, key.m_y);
    boost::hash_combine(seed, key.m_zoomLevel);
    return seed;
  }
};
}  // namespace std
