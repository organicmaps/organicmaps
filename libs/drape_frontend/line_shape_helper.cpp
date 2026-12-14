#include "drape_frontend/line_shape_helper.hpp"

#include "drape/glsl_func.hpp"

#include "base/assert.hpp"
#include "base/math.hpp"
#include "geometry/parametrized_segment.hpp"
#include "geometry/segment2d.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

namespace df
{
namespace
{

m2::PointD OffsetPoint(std::vector<m2::PointD> const & road, size_t index, float offset, double scale)
{
  auto const pixels = LinePixelOffset(road, index, offset);
  return road[index] + m2::PointD(pixels.x, pixels.y) / scale;
}

bool IntersectsRoad(std::vector<m2::PointD> const & road, m2::PointD const & start, m2::PointD const & end)
{
  for (size_t i = 1; i < road.size(); ++i)
    if (m2::SegmentsIntersect(start, end, road[i - 1], road[i]))
      return true;
  return false;
}

// Only the terminal segments can change. Compare them with non-adjacent
// segments, including each other when both ends of a connector move.
bool TerminalCrossesPath(std::vector<m2::PointD> const & path, m2::PointD const & first, m2::PointD const & last)
{
  size_t const n = path.size();
  if (n < 4)
    return false;
  if (m2::SegmentsIntersect(first, path[1], path[n - 2], last))
    return true;
  for (size_t i = 2; i < n - 1; ++i)
  {
    if (i > 2 && m2::SegmentsIntersect(first, path[1], path[i - 1], path[i]))
      return true;
    if (i < n - 2 && m2::SegmentsIntersect(path[n - 2], last, path[i - 1], path[i]))
      return true;
  }
  return false;
}

// Only a short, forward endpoint adjustment on the same side of the road is allowed.
bool CanJoinEndpoint(std::vector<m2::PointD> const & road, size_t segment, m2::PointD const & point,
                     m2::PointD const & endpoint, m2::PointD const & neighbor, double bound)
{
  if ((point - endpoint).SquaredLength() > bound * bound || DotProduct(point - neighbor, endpoint - neighbor) <= 0)
    return false;
  auto const & origin = road[segment - 1];
  auto const direction = road[segment] - origin;
  if (CrossProduct(direction, point - origin) * CrossProduct(direction, neighbor - origin) <= 0)
    return false;
  return !IntersectsRoad(road, point, neighbor);
}

// Return the parameter on the first segment, for a unique finite intersection.
std::optional<double> IntersectionFraction(m2::PointD const & start, m2::PointD const & finish,
                                           m2::PointD const & node, m2::PointD const & approach)
{
  auto const direction = finish - start;
  auto const ray = approach - node;
  auto const relative = node - start;
  double const cross = CrossProduct(direction, ray);
  if (cross == 0)
    return {};
  double const t = CrossProduct(relative, ray) / cross;
  double const u = CrossProduct(relative, direction) / cross;
  if (t < 0 || t > 1 || u < 0 || u > 1)
    return {};
  return t;
}
}  // namespace

std::vector<m2::PointF> ConnectorEndpointOffsets(std::vector<m2::PointD> const & path,
                                                 std::vector<ConnectorTarget> const & targets, double scaleGtoP,
                                                 double tolerance, double visualScale)
{
  if (path.size() < 2 || targets.empty() || !math::is_finite(scaleGtoP) || scaleGtoP <= 0 || !math::is_finite(tolerance) ||
      tolerance < 0)
    return {};
  if (path.size() > 2 && path.front() == path.back())
    return {};
  std::vector<m2::PointF> result;
  for (size_t end : {size_t{0}, path.size() - 1})
  {
    auto const & endpoint = path[end];
    auto const & neighbor = path[end == 0 ? 1 : end - 1];
    if ((neighbor - endpoint).SquaredLength() == 0)
      continue;
    std::vector<m2::PointD> candidates;
    std::vector<m2::PointD> terminalHits;
    std::vector<ConnectorTarget const *> incidentRoads;
    bool leaveConnected = false;
    size_t const terminal = end == 0 ? 1 : end;
    for (auto const & target : targets)
    {
      auto const & road = target.m_roadPath;
      double const offset = static_cast<float>(target.m_offsetPixels * visualScale);
      // Contacts at the other end of a long connector must not suppress this end.
      if ((endpoint - target.m_junction).Length() > tolerance || road.size() < 2 || !math::is_finite(offset) || offset == 0 ||
          !math::is_finite(4 * offset / scaleGtoP))
        continue;
      incidentRoads.push_back(&target);
      // A through connection is not a terminal merge even when its endpoint is at another arm.
      for (size_t j = 1; j < path.size(); ++j)
        if (j != terminal && IntersectsRoad(road, path[j - 1], path[j]))
          leaveConnected = true;
      double const bound = std::min(4 * std::abs(offset) / scaleGtoP, (neighbor - endpoint).Length());
      for (size_t i = 1; i < road.size(); ++i)
      {
        auto const axis = m2::ParametrizedSegment<m2::PointD>(road[i - 1], road[i]);
        if ((axis.ClosestPointTo(target.m_junction) - target.m_junction).Length() > tolerance)
          continue;
        auto const start = OffsetPoint(road, i - 1, offset, scaleGtoP);
        auto const finish = OffsetPoint(road, i, offset, scaleGtoP);
        bool intersects = false;
        for (size_t j = 1; j < path.size(); ++j)
        {
          if (!m2::SegmentsIntersect(start, finish, path[j - 1], path[j]))
            continue;
          intersects = true;
          if (j == terminal)
          {
            if (auto const hit = IntersectionFraction(endpoint, neighbor, start, finish))
            {
              auto const point = endpoint + (neighbor - endpoint) * *hit;
              // Trim a terminal overrun to the lane. Never move an endpoint that already ends at the lane.
              if ((point - endpoint).Length() > 0.5 / scaleGtoP &&
                  CanJoinEndpoint(road, i, point, endpoint, neighbor, bound))
              {
                terminalHits.push_back(point);
                continue;
              }
            }
          }
          leaveConnected = true;
        }
        if (!intersects && start != finish)
        {
          auto const point = m2::ParametrizedSegment<m2::PointD>(start, finish).ClosestPointTo(endpoint);
          if (CanJoinEndpoint(road, i, point, endpoint, neighbor, bound))
            candidates.push_back(point);
        }
      }
    }
    if (leaveConnected)
      continue;
    bool const trimming = !terminalHits.empty();
    if (trimming)
      candidates.swap(terminalHits);
    // The proposed terminal must clear every known road arm, not only the target lane's road.
    std::erase_if(candidates, [&](auto const & point)
    {
      return std::any_of(incidentRoads.begin(), incidentRoads.end(), [&](auto const * road)
      { return IntersectsRoad(road->m_roadPath, point, neighbor); });
    });
    if (!candidates.empty())
    {
      auto const distance = [&](auto const & point) { return (point - endpoint).Length(); };
      auto const candidate = std::min_element(candidates.begin(), candidates.end(),
                                              [&](auto const & a, auto const & b) { return distance(a) < distance(b); });
      double const tie = 0.5 / scaleGtoP;
      if (std::any_of(candidates.begin(), candidates.end(), [&](auto const & point)
      {
        return (trimming || distance(point) <= distance(*candidate) + tie) &&
               (point - *candidate).Length() > tie;
      }))
        continue;
      auto const pixels = (*candidate - endpoint) * scaleGtoP;
      if (result.empty())
        result.resize(path.size(), m2::PointF::Zero());
      result[end] = m2::PointF(pixels.x, pixels.y);
    }
  }
  if (result.empty())
    return {};
  if (path.size() == 2)
  {
    auto const axis = path.back() - path.front();
    auto const delta = result.back() - result.front();
    if (DotProduct(axis, axis + m2::PointD(delta.x, delta.y) / scaleGtoP) <= 0)
      return {};
  }
  else if (path.size() >= 4)
  {
    auto const adjusted = [&](size_t i) { return path[i] + m2::PointD(result[i].x, result[i].y) / scaleGtoP; };
    if (TerminalCrossesPath(path, path.front(), path.back()) ||
        TerminalCrossesPath(path, adjusted(0), adjusted(path.size() - 1)))
      return {};
  }
  return result;
}

std::vector<double> LaneContactDistances(std::vector<m2::PointD> const & road,
                                         std::vector<m2::PointD> const & junctions,
                                         std::vector<std::vector<m2::PointD>> const & approaches, float offsetPixels,
                                         double scaleGtoP, double tolerance)
{
  if (road.size() < 2 || junctions.empty() || approaches.empty() || offsetPixels == 0 || !math::is_finite(offsetPixels) ||
      !math::is_finite(scaleGtoP) || scaleGtoP <= 0 || !math::is_finite(tolerance) || tolerance < 0 ||
      !math::is_finite(4.0 * offsetPixels / scaleGtoP))
    return {};
  std::vector<double> result;
  double along = 0;
  for (size_t i = 1; i < road.size(); ++i)
  {
    double const length = (road[i] - road[i - 1]).Length();
    if (length == 0)
      continue;
    auto const axis = m2::ParametrizedSegment<m2::PointD>(road[i - 1], road[i]);
    auto const start = OffsetPoint(road, i - 1, offsetPixels, scaleGtoP);
    auto const finish = OffsetPoint(road, i, offsetPixels, scaleGtoP);
    if (start != finish)
      for (size_t j = 0; j < std::min(junctions.size(), approaches.size()); ++j)
      {
        auto const & node = junctions[j];
        if ((axis.ClosestPointTo(node) - node).Length() > tolerance)
          continue;
        for (auto const & approach : approaches[j])
        {
          // A road feature cannot know which candidate a separate connector feature chose.
          // Only fill the dash at a crossing of the mapped approach and the lane.
          if (auto const t = IntersectionFraction(start, finish, node, approach))
            result.push_back(along + *t * length);
        }
      }
    along += length;
  }
  std::sort(result.begin(), result.end());
  result.erase(std::unique(result.begin(), result.end()), result.end());
  return result;
}

glsl::vec2 InterpolateLinePixelOffset(std::vector<m2::PointD> const & path, std::vector<m2::PointF> const & offsets,
                                      size_t segment, m2::PointD const & point)
{
  ASSERT_EQUAL(path.size(), offsets.size(), ());
  segment = std::min(segment, path.size() - 2);
  double const length = (path[segment + 1] - path[segment]).Length();
  float const t = length == 0 ? 0 : std::clamp((point - path[segment]).Length() / length, 0.0, 1.0);
  return glsl::ToVec2(offsets[segment]) * (1 - t) + glsl::ToVec2(offsets[segment + 1]) * t;
}

float JunctionTaper::Scale(double distance) const
{
  double factor = 1;
  if (m_span > 0)
    for (double junction : m_distances)
      factor = std::min(factor, std::abs(distance - junction) / m_span);
  return factor * factor * (3 - 2 * factor);
}

JunctionTaper MakeJunctionTaper(m2::SharedSpline const & source, std::vector<m2::PointD> const & junctions, double span,
                                double tolerance, std::vector<std::vector<m2::PointD>> const & approaches)
{
  JunctionTaper result{source, {}, span};
  auto const & path = source->GetPath();
  if (junctions.empty() || path.size() < 2 || span <= 0 || tolerance <= 0)
    return result;
  if (approaches.size() == junctions.size() &&
      std::all_of(approaches.begin(), approaches.end(), [](auto const & points) { return !points.empty(); }))
    return result;
  std::vector<double> distances{0};
  distances.reserve(path.size());
  for (size_t i = 1; i < path.size(); ++i)
    distances.push_back(distances.back() + (path[i] - path[i - 1]).Length());
  for (size_t junctionIndex = 0; junctionIndex < junctions.size(); ++junctionIndex)
  {
    // Known connector approaches move the solid connector instead, so the
    // roadside offset line must stay straight. Maps without this metadata keep
    // the legacy taper.
    if (junctionIndex < approaches.size() && !approaches[junctionIndex].empty())
      continue;
    auto const & junction = junctions[junctionIndex];
    double best = tolerance * tolerance;
    double earliest = distances.back();
    double latest = 0;
    std::optional<double> position;
    for (size_t i = 1; i < path.size(); ++i)
    {
      auto const p = m2::ParametrizedSegment<m2::PointD>(path[i - 1], path[i]).ClosestPointTo(junction);
      double const error = (p - junction).SquaredLength();
      double const along = distances[i - 1] + (p - path[i - 1]).Length();
      if (error <= tolerance * tolerance)
      {
        earliest = std::min(earliest, along);
        latest = std::max(latest, along);
      }
      if (error <= best)
      {
        best = error;
        position = along;
      }
    }
    // The debug payload has coordinates, not a vertex identity in simplified
    // geometry. At loops/self-crossings an ambiguous match must leave a gap.
    if (position && latest - earliest <= 4 * tolerance)
      result.m_distances.push_back(*position);
  }
  if (result.m_distances.empty())
    return result;
  auto samples = distances;
  for (double junction : result.m_distances)
    for (int i = -4; i <= 4; ++i)
      samples.push_back(std::clamp(junction + span * i / 4, 0.0, distances.back()));
  std::sort(samples.begin(), samples.end());
  samples.erase(std::unique(samples.begin(), samples.end()), samples.end());
  std::vector<m2::PointD> points;
  size_t segment = 1;
  for (double distance : samples)
  {
    while (segment + 1 < distances.size() && distances[segment] < distance)
      ++segment;
    double const length = distances[segment] - distances[segment - 1];
    if (length <= 0)
      continue;
    double const t = (distance - distances[segment - 1]) / length;
    points.push_back(path[segment - 1] * (1 - t) + path[segment] * t);
  }
  if (points.size() >= 2)
    result.m_spline = m2::SharedSpline(std::move(points));
  return result;
}

double PathSymbolOffsetForClip(double first, double step, double sourceDistance)
{
  ASSERT_GREATER(step, 0.0, ());
  sourceDistance = std::max(0.0, sourceDistance);
  if (sourceDistance <= first)
    return first - sourceDistance;
  double result = std::fmod(first - sourceDistance, step);
  return result < 0 ? result + step : result;
}

glsl::vec2 LinePixelOffsetOnSegment(std::vector<m2::PointD> const & path, size_t segment, m2::PointD const & point,
                                    float offset)
{
  if (point.EqualDxDy(path[segment], 1e-12))
    return LinePixelOffset(path, segment, offset);
  if (point.EqualDxDy(path[segment + 1], 1e-12))
    return LinePixelOffset(path, segment + 1, offset);
  auto const delta = path[segment + 1] - path[segment];
  double const length = delta.Length();
  if (length == 0)
    return {0.0f, 0.0f};
  return glsl::vec2(delta.y * offset / length, -delta.x * offset / length);
}

float SideOffsetPixels(float roadWidth, float lineWidth, float gap, int side)
{
  return side * (0.5f * (roadWidth + lineWidth) + gap);
}

glsl::vec2 LinePixelOffset(std::vector<m2::PointD> const & path, size_t index, float offset)
{
  if (offset == 0)
    return {0.0f, 0.0f};
  ASSERT_GREATER(path.size(), 1, ());
  auto incoming = index == 0 ? path[1] - path[0] : path[index] - path[index - 1];
  auto outgoing = index + 1 == path.size() ? incoming : path[index + 1] - path[index];
  if (incoming.SquaredLength() == 0)
    incoming = outgoing;
  if (outgoing.SquaredLength() == 0)
    outgoing = incoming;
  if (incoming.SquaredLength() == 0)
    return {0.0f, 0.0f};
  incoming = incoming / incoming.Length();
  outgoing = outgoing / outgoing.Length();
  m2::PointD const a(incoming.y, -incoming.x), b(outgoing.y, -outgoing.x);
  double const denominator = 1.0 + DotProduct(incoming, outgoing);
  auto miter = denominator < 0.01 ? b : (a + b) / denominator;
  // Bound near-reversals rather than producing arbitrarily long spikes.
  double const length = miter.Length();
  if (length > 4.0)
    miter = miter * (4.0 / length);
  return glsl::vec2(miter.x * offset, miter.y * offset);
}

namespace
{
void UpdateNormalBetweenSegments(LineSegment * segment1, LineSegment * segment2)
{
  ASSERT(segment1 != nullptr && segment2 != nullptr, ());

  float const dotProduct = glsl::dot(segment1->m_leftNormals[EndPoint], segment2->m_leftNormals[StartPoint]);
  float const absDotProduct = fabs(dotProduct);
  float const kEps = 1e-5;

  if (fabs(absDotProduct - 1.0f) < kEps)
  {
    // change nothing
    return;
  }

  float const kMaxScalar = 5;
  float const crossProduct = glsl::cross(glsl::vec3(segment1->m_tangent, 0), glsl::vec3(segment2->m_tangent, 0)).z;
  if (crossProduct < 0)
  {
    segment1->m_hasLeftJoin[EndPoint] = true;
    segment2->m_hasLeftJoin[StartPoint] = true;

    // change right-side normals
    glsl::vec2 averageNormal =
        glsl::normalize(segment1->m_rightNormals[EndPoint] + segment2->m_rightNormals[StartPoint]);
    float const cosAngle = glsl::dot(segment1->m_tangent, averageNormal);
    float const widthScalar = 1.0f / sqrt(1.0f - cosAngle * cosAngle);
    if (widthScalar < kMaxScalar)
    {
      segment1->m_rightNormals[EndPoint] = averageNormal;
      segment2->m_rightNormals[StartPoint] = averageNormal;
      segment1->m_rightWidthScalar[EndPoint].x = widthScalar;
      segment1->m_rightWidthScalar[EndPoint].y = widthScalar * cosAngle;
      segment2->m_rightWidthScalar[StartPoint] = segment1->m_rightWidthScalar[EndPoint];
    }
    else
    {
      segment1->m_generateJoin = false;
    }
  }
  else
  {
    segment1->m_hasLeftJoin[EndPoint] = false;
    segment2->m_hasLeftJoin[StartPoint] = false;

    // change left-side normals
    glsl::vec2 averageNormal = glsl::normalize(segment1->m_leftNormals[EndPoint] + segment2->m_leftNormals[StartPoint]);
    float const cosAngle = glsl::dot(segment1->m_tangent, averageNormal);
    float const widthScalar = 1.0f / sqrt(1.0f - cosAngle * cosAngle);
    if (widthScalar < kMaxScalar)
    {
      segment1->m_leftNormals[EndPoint] = averageNormal;
      segment2->m_leftNormals[StartPoint] = averageNormal;
      segment1->m_leftWidthScalar[EndPoint].x = widthScalar;
      segment1->m_leftWidthScalar[EndPoint].y = widthScalar * cosAngle;
      segment2->m_leftWidthScalar[StartPoint] = segment1->m_leftWidthScalar[EndPoint];
    }
    else
    {
      segment1->m_generateJoin = false;
    }
  }
}
}  // namespace

void CalculateTangentAndNormals(glsl::vec2 const & pt0, glsl::vec2 const & pt1, glsl::vec2 & tangent,
                                glsl::vec2 & leftNormal, glsl::vec2 & rightNormal)
{
  tangent = glsl::normalize(pt1 - pt0);
  leftNormal = glsl::vec2(-tangent.y, tangent.x);
  rightNormal = -leftNormal;
}

void ConstructLineSegments(std::vector<m2::PointD> const & path, std::vector<glsl::vec4> const & segmentsColors,
                           std::vector<LineSegment> & segments)
{
  ASSERT_LESS(1, path.size(), ());

  if (!segmentsColors.empty())
    ASSERT_EQUAL(segmentsColors.size() + 1, path.size(), ());

  m2::PointD prevPoint = path[0];
  for (size_t i = 1; i < path.size(); ++i)
  {
    m2::PointF const p1 = m2::PointF(prevPoint.x, prevPoint.y);
    m2::PointF const p2 = m2::PointF(path[i].x, path[i].y);
    if (p1.EqualDxDy(p2, 1.0E-5))
      continue;

    // Important! Do emplace_back first and fill parameters later.
    // Fill parameters first and push_back later will cause ugly bug in clang 3.6 -O3 optimization.
    segments.emplace_back(glsl::ToVec2(p1), glsl::ToVec2(p2));
    LineSegment & segment = segments.back();

    CalculateTangentAndNormals(glsl::ToVec2(p1), glsl::ToVec2(p2), segment.m_tangent, segment.m_leftBaseNormal,
                               segment.m_rightBaseNormal);

    segment.m_leftNormals[StartPoint] = segment.m_leftNormals[EndPoint] = segment.m_leftBaseNormal;
    segment.m_rightNormals[StartPoint] = segment.m_rightNormals[EndPoint] = segment.m_rightBaseNormal;
    if (!segmentsColors.empty())
      segment.m_color = segmentsColors[i - 1];

    prevPoint = path[i];
  }
}

void UpdateNormals(LineSegment * segment, LineSegment * prevSegment, LineSegment * nextSegment)
{
  ASSERT(segment != nullptr, ());

  if (prevSegment != nullptr)
    UpdateNormalBetweenSegments(prevSegment, segment);

  if (nextSegment != nullptr)
    UpdateNormalBetweenSegments(segment, nextSegment);
}

std::vector<glsl::vec2> GenerateJoinNormals(dp::LineJoin joinType, glsl::vec2 const & normal1,
                                            glsl::vec2 const & normal2, float halfWidth, bool isLeft, float widthScalar,
                                            std::vector<glsl::vec2> * uv)
{
  std::vector<glsl::vec2> normals;
  float const eps = 1e-5;
  if (fabs(glsl::dot(normal1, normal2) - 1.0f) < eps)
    return normals;

  if (joinType == dp::LineJoin::BevelJoin)
  {
    glsl::vec2 const n1 = halfWidth * normal1;
    glsl::vec2 const n2 = halfWidth * normal2;

    normals = {glsl::vec2(0.0f, 0.0f), isLeft ? n1 : n2, isLeft ? n2 : n1};

    if (uv)
    {
      *uv = {glsl::vec2(0.5f, 0.5f), isLeft ? glsl::vec2(0.5f, 0.0f) : glsl::vec2(0.5f, 1.0f),
             isLeft ? glsl::vec2(0.5f, 0.0f) : glsl::vec2(0.5f, 1.0f)};
    }
  }
  else if (joinType == dp::LineJoin::MiterJoin)
  {
    glsl::vec2 averageNormal = halfWidth * widthScalar * glsl::normalize(normal1 + normal2);

    glsl::vec2 const n1 = halfWidth * normal1;
    glsl::vec2 const n2 = halfWidth * normal2;

    normals = {glsl::vec2(0.0f, 0.0f), isLeft ? n1 : averageNormal, isLeft ? averageNormal : n1,
               glsl::vec2(0.0f, 0.0f), isLeft ? averageNormal : n2, isLeft ? n2 : averageNormal};

    if (uv)
    {
      *uv = {glsl::vec2(0.5f, 0.5f),
             isLeft ? glsl::vec2(0.5f, 0.0f) : glsl::vec2(0.5f, 1.0f),
             isLeft ? glsl::vec2(0.5f, 0.0f) : glsl::vec2(0.5f, 1.0f),

             glsl::vec2(0.5f, 0.5f),
             isLeft ? glsl::vec2(0.5f, 0.0f) : glsl::vec2(0.5f, 1.0f),
             isLeft ? glsl::vec2(0.5f, 0.0f) : glsl::vec2(0.5f, 1.0f)};
    }
  }
  else
  {
    double const segmentAngle = math::pi / 8.0;
    double const fullAngle = acos(glsl::dot(normal1, normal2));
    int segmentsCount = static_cast<int>(fullAngle / segmentAngle);
    if (segmentsCount == 0)
      segmentsCount = 1;

    double const angle = fullAngle / segmentsCount * (isLeft ? -1.0 : 1.0);
    glsl::vec2 const normalizedNormal = glsl::normalize(normal1);
    m2::PointD const startNormal(normalizedNormal.x, normalizedNormal.y);

    normals.reserve(segmentsCount * 3);
    if (uv)
      uv->reserve(segmentsCount * 3);

    for (int i = 0; i < segmentsCount; i++)
    {
      m2::PointD n1 = m2::Rotate(startNormal, i * angle) * halfWidth;
      m2::PointD n2 = m2::Rotate(startNormal, (i + 1) * angle) * halfWidth;

      normals.push_back(glsl::vec2(0.0f, 0.0f));
      normals.push_back(isLeft ? glsl::vec2(n1.x, n1.y) : glsl::vec2(n2.x, n2.y));
      normals.push_back(isLeft ? glsl::vec2(n2.x, n2.y) : glsl::vec2(n1.x, n1.y));

      if (uv)
      {
        uv->push_back(glsl::vec2(0.5f, 0.5f));
        uv->push_back(isLeft ? glsl::vec2(0.5f, 0.0f) : glsl::vec2(0.5f, 1.0f));
        uv->push_back(isLeft ? glsl::vec2(0.5f, 0.0f) : glsl::vec2(0.5f, 1.0f));
      }
    }
  }

  return normals;
}

std::vector<glsl::vec2> GenerateCapNormals(dp::LineCap capType, glsl::vec2 const & normal1, glsl::vec2 const & normal2,
                                           glsl::vec2 const & direction, float halfWidth, bool isStart,
                                           int segmentsCount)
{
  std::vector<glsl::vec2> normals;
  if (capType == dp::ButtCap)
    return normals;

  if (capType == dp::SquareCap)
  {
    glsl::vec2 const n1 = halfWidth * normal1;
    glsl::vec2 const n2 = halfWidth * normal2;
    glsl::vec2 const n3 = halfWidth * (normal1 + direction);
    glsl::vec2 const n4 = halfWidth * (normal2 + direction);

    normals = {n2, isStart ? n4 : n1, isStart ? n1 : n4, n1, isStart ? n4 : n3, isStart ? n3 : n4};
  }
  else
  {
    double const segmentSize = math::pi / segmentsCount * (isStart ? -1.0 : 1.0);
    glsl::vec2 const normalizedNormal = glsl::normalize(normal2);
    m2::PointD const startNormal(normalizedNormal.x, normalizedNormal.y);

    normals.reserve(segmentsCount * 3);
    for (int i = 0; i < segmentsCount; i++)
    {
      m2::PointD n1 = m2::Rotate(startNormal, i * segmentSize) * halfWidth;
      m2::PointD n2 = m2::Rotate(startNormal, (i + 1) * segmentSize) * halfWidth;

      normals.push_back(glsl::vec2(0.0f, 0.0f));
      normals.push_back(isStart ? glsl::vec2(n1.x, n1.y) : glsl::vec2(n2.x, n2.y));
      normals.push_back(isStart ? glsl::vec2(n2.x, n2.y) : glsl::vec2(n1.x, n1.y));
    }
  }

  return normals;
}

glsl::vec2 GetNormal(LineSegment const & segment, bool isLeft, ENormalType normalType)
{
  if (normalType == BaseNormal)
    return isLeft ? segment.m_leftBaseNormal : segment.m_rightBaseNormal;

  int const index = (normalType == StartNormal) ? StartPoint : EndPoint;
  return isLeft ? segment.m_leftWidthScalar[index].x * segment.m_leftNormals[index]
                : segment.m_rightWidthScalar[index].x * segment.m_rightNormals[index];
}

float GetProjectionLength(glsl::vec2 const & newPoint, glsl::vec2 const & startPoint, glsl::vec2 const & endPoint)
{
  glsl::vec2 const v1 = endPoint - startPoint;
  glsl::vec2 const v2 = newPoint - startPoint;
  float const squareLen = glsl::dot(v1, v1);
  float const proj = glsl::dot(v1, v2) / squareLen;
  return sqrt(squareLen) * math::Clamp(proj, 0.0f, 1.0f);
}

double WrapDashPhase(double phase, double maskLength)
{
  ASSERT_GREATER(maskLength, 0.0, ());
  double const wrapped = std::fmod(phase, maskLength);
  return wrapped < 0.0 ? wrapped + maskLength : wrapped;
}

double AdvanceDashPhase(double phase, double distance, bool reversed)
{
  return phase + (reversed ? -distance : distance);
}
}  // namespace df
