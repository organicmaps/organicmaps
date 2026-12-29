#include "testing/testing.hpp"

#include "qt/qt_common/map_widget_container.hpp"

#include <QtCore/QEventLoop>
#include <QtCore/QTimer>
#include <QtGui/QMouseEvent>
#include <QtWidgets/QApplication>
#include <QtWidgets/QDockWidget>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMainWindow>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStatusBar>
#include <QtWidgets/QToolBar>

namespace map_widget_container_tests
{
namespace
{
class Application
{
  int m_argc = 1;
  char m_name[sizeof("map_widget_container_tests")] = "map_widget_container_tests";
  char * m_argv[2] = {m_name, nullptr};
  QApplication m_app{m_argc, m_argv};
};

void ProcessLayout()
{
  // A layout request can post the container's update, which can post another layout request.
  for (int i = 0; i < 4; ++i)
    QApplication::processEvents();
}

class Map : public QWidget
{
public:
  using QWidget::QWidget;
  int m_resizes = 0;

protected:
  void resizeEvent(QResizeEvent *) override { ++m_resizes; }
};

class Window : public QMainWindow
{
public:
  Window()
  {
    resize(1000, 700);
    setAnimated(false);
    addToolBar("Toolbar")->addAction("Action");
    statusBar()->showMessage("Status");
    m_map = new Map(this);
    m_container = new qt::common::MapWidgetContainer(*this, *m_map);
    setCentralWidget(m_container);
    connect(m_container, &qt::common::MapWidgetContainer::VisibleViewportChanged, this,
            [this](QRect const & viewport) { m_viewport = viewport; });
    m_left = AddDock(Qt::LeftDockWidgetArea);
    m_right = AddDock(Qt::RightDockWidgetArea);
    m_top = AddDock(Qt::TopDockWidgetArea);
  }

  QDockWidget * AddDock(Qt::DockWidgetArea area)
  {
    auto * dock = new QDockWidget("Panel", this);
    dock->setWidget(new QLabel("Contents"));
    addDockWidget(area, dock);
    dock->hide();
    return dock;
  }

  Map * m_map;
  qt::common::MapWidgetContainer * m_container;
  QDockWidget * m_left;
  QDockWidget * m_right;
  QDockWidget * m_top;
  QRect m_viewport;
};
}  // namespace

UNIT_TEST(MapContainer_DocksKeepSurfaceAndInputCoordinates)
{
  Application app;
  Window window;
  window.show();
  ProcessLayout();
  auto const size = window.m_map->size();
  auto const origin = window.m_map->mapTo(&window, QPoint());
  auto const resizes = window.m_map->m_resizes;
  QPoint const landmark(500, 300);
  auto const position = window.m_map->mapTo(&window, landmark);

  auto const check = [&]
  {
    ProcessLayout();
    TEST(window.m_map->size() == size, ());
    TEST(window.m_map->mapTo(&window, QPoint()) == origin, ());
    TEST_EQUAL(window.m_map->m_resizes, resizes, ());
    TEST(window.m_map->mapTo(&window, landmark) == position, ());
    TEST(window.m_viewport == QRect(window.m_map->mapFrom(window.m_container, QPoint()), window.m_container->size()),
         ());
    TEST(window.m_viewport.contains(landmark), ());
    QPoint const input = window.m_map->mapTo(window.m_container, landmark);
    TEST(window.m_container->childAt(input) == window.m_map, ());
    TEST(window.m_map->mapFrom(window.m_container, input) == landmark, ());
  };

  for (int i = 0; i < 3; ++i)
  {
    window.m_left->show();
    check();
    window.resizeDocks({window.m_left}, {250}, Qt::Horizontal);
    check();
    window.m_right->show();
    check();
    window.resizeDocks({window.m_right}, {200}, Qt::Horizontal);
    check();
    window.m_top->show();
    check();
    window.m_top->hide();
    window.m_left->hide();
    check();
    window.m_right->hide();
    check();
  }
}

UNIT_TEST(MapContainer_WindowResizeAndFloatingDocks)
{
  Application app;
  Window window;
  window.m_left->show();
  window.show();
  ProcessLayout();
  auto const size = window.m_map->size();
  auto const origin = window.m_map->mapTo(&window, QPoint());
  TEST_GREATER(window.m_viewport.x(), 0, ());

  window.resize(window.width() + 200, window.height() + 100);
  ProcessLayout();
  TEST(window.m_map->size() == size + QSize(200, 100), ());
  TEST(window.m_map->mapTo(&window, QPoint()) == origin, ());

  auto const resized = window.m_map->size();
  auto const resizes = window.m_map->m_resizes;
  window.m_left->setFloating(true);
  ProcessLayout();
  TEST(window.m_map->size() == resized, ());
  TEST_EQUAL(window.m_map->m_resizes, resizes, ());
  TEST_EQUAL(window.m_viewport.x(), 0, ());

  window.m_left->setFloating(false);
  window.addDockWidget(Qt::RightDockWidgetArea, window.m_left);
  ProcessLayout();
  TEST(window.m_map->size() == resized, ());
  TEST(window.m_map->mapTo(&window, QPoint()) == origin, ());
  TEST_LESS(window.m_viewport.width(), resized.width(), ());
  TEST_EQUAL(window.m_viewport.x(), 0, ());
}

UNIT_TEST(MapContainer_OverlayControlsStayInVisibleArea)
{
  Application app;
  Window window;
  auto * layout = new QHBoxLayout(window.m_container);
  auto * button = new QPushButton("Download");
  layout->addWidget(button, 0, Qt::AlignHCenter);
  window.show();
  ProcessLayout();
  window.m_left->show();
  window.resizeDocks({window.m_left}, {300}, Qt::Horizontal);
  ProcessLayout();
  TEST_ALMOST_EQUAL_ABS(button->geometry().center().x(), window.m_container->rect().center().x(), 1, ());
  TEST(window.m_viewport.contains(window.m_map->mapFrom(window.m_container, button->geometry().center())), ());
}

UNIT_TEST(MapContainer_DockMoveWithoutVisibleAreaResize)
{
  Application app;
  Window window;
  window.m_left->show();
  window.show();
  window.resizeDocks({window.m_left}, {300}, Qt::Horizontal);
  ProcessLayout();
  auto const visibleSize = window.m_container->size();
  auto const visibleOrigin = window.m_container->pos();
  auto const mapSize = window.m_map->size();
  auto const mapOrigin = window.m_map->mapTo(&window, QPoint());
  auto const resizes = window.m_map->m_resizes;
  TEST_GREATER(window.m_viewport.x(), 0, ());

  window.addDockWidget(Qt::RightDockWidgetArea, window.m_left);
  window.resizeDocks({window.m_left}, {300}, Qt::Horizontal);
  ProcessLayout();
  TEST(window.m_container->size() == visibleSize, ());
  TEST(window.m_container->pos() != visibleOrigin, ());
  TEST_EQUAL(window.m_viewport.x(), 0, ());
  TEST(window.m_map->size() == mapSize, ());
  TEST(window.m_map->mapTo(&window, QPoint()) == mapOrigin, ());
  TEST_EQUAL(window.m_map->m_resizes, resizes, ());
}

UNIT_TEST(MapContainer_DockChangeWhileUpdatePending)
{
  Application app;
  Window window;
  window.m_left->show();
  window.show();
  ProcessLayout();
  auto const resizes = window.m_map->m_resizes;

  // Hide the dock while the update queued by an earlier layout is still pending.
  window.resizeDocks({window.m_left}, {300}, Qt::Horizontal);
  QApplication::sendPostedEvents(&window, QEvent::LayoutRequest);
  window.m_left->hide();
  ProcessLayout();
  TEST_EQUAL(window.m_map->m_resizes, resizes, ());
}

UNIT_TEST(MapContainer_DockDragKeepsSurface)
{
  Application app;
  Window window;
  window.m_left->show();
  window.show();
  ProcessLayout();
  auto const size = window.m_map->size();
  auto const resizes = window.m_map->m_resizes;

  auto const send = [&](QEvent::Type type, QPoint const & global, Qt::MouseButton button, Qt::MouseButtons buttons)
  {
    QMouseEvent event(type, window.m_left->mapFromGlobal(global), global, button, buttons, Qt::NoModifier);
    QApplication::sendEvent(window.m_left, &event);
    ProcessLayout();
  };
  auto const start = window.m_left->mapToGlobal(QPoint(40, 8));
  auto const middle = window.mapToGlobal(QPoint(500, 350));
  auto const edge = window.mapToGlobal(QPoint(20, 350));
  send(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
  send(QEvent::MouseMove, middle, Qt::NoButton, Qt::LeftButton);
  send(QEvent::MouseMove, middle, Qt::NoButton, Qt::LeftButton);
  TEST(window.m_left->isFloating(), ());
  // Hovering a drop area opens a gap, and the drop fills it without another central widget resize.
  send(QEvent::MouseMove, edge, Qt::NoButton, Qt::LeftButton);
  TEST_GREATER(window.m_container->x(), 0, ());
  send(QEvent::MouseButtonRelease, edge, Qt::LeftButton, Qt::NoButton);
  TEST(!window.m_left->isFloating(), ());
  TEST(window.m_map->size() == size, ());
  TEST_EQUAL(window.m_map->m_resizes, resizes, ());
}

UNIT_TEST(MapContainer_AnimatedDocksKeepSurface)
{
  Application app;
  Window window;
  window.show();
  ProcessLayout();
  auto const size = window.m_map->size();
  auto const origin = window.m_map->mapTo(&window, QPoint());
  auto const resizes = window.m_map->m_resizes;
  window.setAnimated(true);
  for (int i = 0; i < 12; ++i)
  {
    window.m_left->setVisible(i % 2 == 0);
    window.m_right->setVisible(i % 3 == 0);
    window.resizeDocks({window.m_left, window.m_right}, {300, 200}, Qt::Horizontal);
    ProcessLayout();
    QEventLoop loop;
    QTimer::singleShot(250, &loop, &QEventLoop::quit);
    loop.exec();
    ProcessLayout();
    TEST(window.m_map->size() == size, (i));
    TEST_EQUAL(window.m_map->m_resizes, resizes, (i));
    TEST(window.m_map->mapTo(&window, QPoint()) == origin, (i));
  }
}
}  // namespace map_widget_container_tests
