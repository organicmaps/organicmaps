#pragma once

#include "drape/pointers.hpp"
#include "drape_frontend/gui/skin.hpp"
#include "drape_frontend/user_event_stream.hpp"
#include "shaders/program_params.hpp"

#include "qt/qt_common/qtoglcontextfactory.hpp"

#include <QOpenGLWidget>

#include <QtCore/QTimer>

#include <memory>

class Framework;
class QMouseEvent;
class QWidget;
class ScreenBase;

namespace qt::common
{
class FrameBlit;
class ScaleSlider;

class MapWidget : public QOpenGLWidget
{
  Q_OBJECT

public:
  MapWidget(Framework & framework, bool isScreenshotMode, QWidget * parent);
  ~MapWidget() override;

  void BindHotkeys(QWidget & parent);
  void BindSlider(ScaleSlider & slider);
  void grabGestures(QList<Qt::GestureType> const & gestures);
  // Exposed area in this widget's logical coordinates.
  void SetVisibleViewport(QRect const & viewport);

signals:
  void OnContextMenuRequested(QPoint const & p);

public slots:
  void ScalePlus();
  void ScaleMinus();
  void ScalePlusLight();
  void ScaleMinusLight();
  void LightRotateCW();
  void LightRotateCCW();
  void LightHigher();
  void LightLower();
  void ShadowSofter();
  void ShadowHarder();
  void MoveRight();
  void MoveRightSmooth();
  void MoveLeft();
  void MoveLeftSmooth();
  void MoveUp();
  void MoveUpSmooth();
  void MoveDown();
  void MoveDownSmooth();

  void ScaleChanged(int action);
  void SliderPressed();
  void SliderReleased();

public:
  Q_SIGNAL void BeforeEngineCreation();

protected:
  // The terrain hillshade light state (ALT + SHIFT + arrows / , / .), see ApplyTerrainLight.
  void ApplyTerrainLight();
  double m_lightAzimuthDeg = gpu::kDefaultTerrainLightAzimuthDeg;
  double m_lightAltitudeDeg = gpu::kDefaultTerrainLightAltitudeDeg;
  double m_shadowGamma = gpu::kDefaultTerrainShadowGamma;

  enum class SliderState
  {
    Pressed,
    Released
  };

  int L2D(int px) const { return px * m_ratio; }
  m2::PointD GetDevicePoint(QMouseEvent * e) const;
  df::Touch GetDfTouchFromQMouseEvent(QMouseEvent * e) const;
  df::TouchEvent GetDfTouchEventFromQMouseEvent(QMouseEvent * e, df::TouchEvent::ETouchType type) const;
  df::Touch GetSymmetrical(df::Touch const & touch) const;

  void UpdateScaleControl();
  void ShowInfoPopup(QMouseEvent * e, m2::PointD const & pt);

  void OnViewportChanged(ScreenBase const & screen);
  void UpdateVisibleViewport();

  // QOpenGLWidget overrides:
  void initializeGL() override;
  void paintGL() override;
  void resizeGL(int width, int height) override;

  void mouseDoubleClickEvent(QMouseEvent * e) override;
  void mousePressEvent(QMouseEvent * e) override;
  void mouseMoveEvent(QMouseEvent * e) override;
  void mouseReleaseEvent(QMouseEvent * e) override;
  void wheelEvent(QWheelEvent * e) override;

  Framework & m_framework;
  bool m_screenshotMode;
  ScaleSlider * m_slider;
  SliderState m_sliderState;

  float m_ratio;
  QRect m_visibleViewport;
  drape_ptr<QtOGLContextFactory> m_contextFactory;
  std::unique_ptr<gui::Skin> m_skin;

  std::unique_ptr<QTimer> m_updateTimer;

private:
  double GetSurfaceRatio() const { return m_screenshotMode ? 1.0 : m_ratio; }
  void CreateEngine(QSize const & surfaceSize);

  std::unique_ptr<FrameBlit> m_frameBlit;
};

}  // namespace qt::common
