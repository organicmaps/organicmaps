#include "testing/testing.hpp"

#include "drape_frontend/drape_frontend_tests/visual_params_fixture.hpp"
#include "drape_frontend/path_text_handle.hpp"

#include "qt_tstfrm/test_main_loop.hpp"

#include <QtGui/QPainter>

#include <algorithm>
#include <span>
#include <string>
#include <vector>

namespace path_text_test
{
namespace
{
bool IsSmooth(m2::SplineEx const & spline)
{
  for (size_t i = 0, sz = spline.GetDirections().size(); i + 1 < sz; ++i)
    if (!df::IsValidSplineTurn(spline.GetDirections()[i], spline.GetDirections()[i + 1]))
      return false;
  return true;
}

m2::SplineEx BuildRounded(std::vector<m2::PointD> const & pts)
{
  m2::SplineEx spline;
  for (auto const & p : pts)
    df::AddPointAndRound(spline, p);
  return spline;
}

enum class Turn
{
  Gentle,
  Rounded,
  Sharp
};

struct RoundingCase
{
  std::string m_name;
  std::vector<m2::PointD> m_points;
  Turn m_expected;
  m2::SplineEx m_rounded = BuildRounded(m_points);
};

void DrawCase(QPainter & painter, QRectF const & cell, RoundingCase const & c)
{
  auto const & rounded = c.m_rounded;
  auto const & path = rounded.GetPath();

  // Combined bbox over input and rounded points so both fit in the cell.
  m2::RectD bbox;
  for (auto const & p : c.m_points)
    bbox.Add(p);
  for (auto const & p : path)
    bbox.Add(p);

  double const bw = std::max(1.0, bbox.SizeX());
  double const bh = std::max(1.0, bbox.SizeY());
  double const header = 22.0, margin = 16.0;
  double const scale = std::min((cell.width() - 2 * margin) / bw, (cell.height() - header - 2 * margin) / bh);
  double const ox = cell.left() + margin;
  double const oy = cell.top() + header + margin;
  auto const toScreen = [&](m2::PointD const & p)
  {
    return QPointF(ox + (p.x - bbox.minX()) * scale, oy + (bbox.maxY() - p.y) * scale);
  };  // flip Y (screen grows down)

  painter.setPen(QPen(QColor(210, 210, 210)));
  painter.setBrush(Qt::NoBrush);
  painter.drawRect(cell.adjusted(1, 1, -1, -1));

  bool const smooth = IsSmooth(rounded);
  std::string const info = c.m_name + "  in " + std::to_string(c.m_points.size()) + " -> out " +
                           std::to_string(rounded.GetSize()) + (smooth ? "  smooth" : "  SHARP");
  painter.setPen(Qt::black);
  painter.drawText(QPointF(cell.left() + margin, cell.top() + 16), QString::fromStdString(info));

  // Input polyline: gray dashed, vertices as hollow red circles.
  QPen inPen(QColor(160, 160, 160));
  inPen.setStyle(Qt::DashLine);
  painter.setPen(inPen);
  for (size_t i = 1; i < c.m_points.size(); ++i)
    painter.drawLine(toScreen(c.m_points[i - 1]), toScreen(c.m_points[i]));
  painter.setPen(QPen(QColor(220, 60, 60)));
  for (auto const & p : c.m_points)
    painter.drawEllipse(toScreen(p), 4, 4);

  // Rounded output: blue solid, points as filled green dots.
  QPen outPen(QColor(40, 90, 220));
  outPen.setWidthF(2.0);
  painter.setPen(outPen);
  for (size_t i = 1; i < path.size(); ++i)
    painter.drawLine(toScreen(path[i - 1]), toScreen(path[i]));
  painter.setPen(Qt::NoPen);
  painter.setBrush(QColor(30, 160, 60));
  for (auto const & p : path)
    painter.drawEllipse(toScreen(p), 2.5, 2.5);
}

void RenderRoundingCases(QPaintDevice * device, std::span<RoundingCase const> cases)
{
  QPainter painter(device);
  int const w = device->width();
  int const h = device->height();
  painter.fillRect(QRectF(0, 0, w, h), Qt::white);
  painter.setRenderHint(QPainter::Antialiasing, true);

  int const n = static_cast<int>(cases.size());
  int const cols = std::min(4, n);
  int const rows = (n + cols - 1) / cols;
  double const cellW = static_cast<double>(w) / cols;
  double const cellH = static_cast<double>(h - 18) / rows;  // bottom strip for the legend
  for (int i = 0; i < n; ++i)
    DrawCase(painter, QRectF((i % cols) * cellW, (i / cols) * cellH, cellW, cellH), cases[i]);

  painter.setPen(Qt::black);
  painter.drawText(QPointF(8, h - 8), QString::fromLatin1("gray dashed = sharp input, red = input vertices, "
                                                          "blue = AddPointAndRound output, green = output vertices"));
}
}  // namespace

using df::test_support::VisualParamsFixture;

UNIT_CLASS_TEST(VisualParamsFixture, Rounding_Spline)
{
  RoundingCase const cases[] = {
      {"90 deg corner", {{0, 200}, {0, 0}, {200, 0}}, Turn::Rounded},
      {"45 deg bends", {{-200, 0}, {0, 0}, {200, 200}, {400, 200}}, Turn::Rounded},
      {"Acute hairpin", {{200, 100}, {0, 0}, {200, 0}}, Turn::Sharp},
      {"Gentle <15 deg", {{-200, 5}, {0, 0}, {200, 5}}, Turn::Gentle},
      {"Sharp V", {{200, 5}, {0, 0}, {200, -5}}, Turn::Sharp},
      {"Zigzag", {{0, 0}, {120, 90}, {240, 0}, {360, 90}, {480, 0}}, Turn::Rounded},
      {"U-turn", {{200, 0}, {0, 0}, {0, 120}, {200, 120}}, Turn::Rounded},
      {"S-curve", {{0, 0}, {150, 0}, {220, 110}, {370, 110}}, Turn::Rounded},
  };

  for (auto const & c : cases)
  {
    TEST_EQUAL(IsSmooth(c.m_rounded), c.m_expected != Turn::Sharp, (c.m_name));
    // The exact arc point count depends on floating-point rounding near multiples of 15 degrees.
    if (c.m_expected == Turn::Rounded)
      TEST_GREATER(c.m_rounded.GetSize(), c.m_points.size(), (c.m_name));
    else
      TEST_EQUAL(c.m_rounded.GetPath(), c.m_points, (c.m_name));
  }

  RunTestPreview("PathText AddPointAndRound corner rounding",
                 [&](QPaintDevice * device) { RenderRoundingCases(device, cases); });
}
}  // namespace path_text_test
