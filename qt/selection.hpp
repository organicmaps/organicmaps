#pragma once

namespace qt
{
enum class SelectionMode
{
  Features,
  CityBoundaries,
  CityRoads,
  CrossMwmSegments,

  MwmsBordersByPolyFiles,
  MwmsBordersWithVerticesByPolyFiles,

  MwmsBordersByPackedPolygon,
  MwmsBordersWithVerticesByPackedPolygon,

  BoundingBoxByPolyFiles,
  BoundingBoxByPackedPolygon,
};
}  // namespace qt
