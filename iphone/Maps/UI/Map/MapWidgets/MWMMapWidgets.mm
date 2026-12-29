#import "MWMMapWidgets.h"
#import "EAGLView.h"
#import "MWMFrameworkListener.h"
#import "MWMFrameworkObservers.h"
#import "MWMSideButtons.h"
#import "MapViewController.h"
#import "SwiftBridge.h"

#include "geometry/angles.hpp"

#include "base/math.hpp"

namespace
{
// Half of the compass symbol size, see data/styles/default/*/symbols/compass.svg.
CGFloat constexpr kCompassRadius = 20;
// The angles that gui::Compass shows the compass within.
double constexpr kCompassVisibleStartAngle = math::DegToRad(5.0);
double constexpr kCompassVisibleEndAngle = math::DegToRad(355.0);

// iPhone has a permanent map attribution link. Keep the timed widget alive outside the phone viewport:
// its fade releases the ruler, and the same Drape surface can move to CarPlay during that interval.
m2::PointF CopyrightPivot(m2::PointF pivot, gui::Skin const & skin, BOOL isCarPlay)
{
  if (!isCarPlay && UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPhone)
    pivot.y = -static_cast<float>(skin.GetHeight());
  return pivot;
}
}  // namespace

@interface MWMMapWidgets () <MWMFrameworkDrapeObserver>

@property(nonatomic) float visualScale;
@property(nonatomic) CGRect availableArea;
@property(nonatomic) BOOL compassVisible;
@property(nonatomic) CGFloat compassMaxY;

@end

@implementation MWMMapWidgets
{
  std::unique_ptr<gui::Skin> m_skin;
}

- (instancetype)init
{
  self = [super init];
  if (self)
    [MWMFrameworkListener addObserver:self];
  return self;
}

+ (MWMMapWidgets *)widgetsManager
{
  return [MapViewController sharedController].mapView.widgetsManager;
}

- (void)setupWidgets:(Framework::DrapeCreationParams &)p
{
  self.visualScale = p.m_visualScale;
  m_skin.reset(new gui::Skin(gui::ResolveGuiSkinFile("default"), p.m_visualScale));
  m_skin->Resize(p.m_surfaceWidth, p.m_surfaceHeight);
  m_skin->ForEach([&p](gui::EWidget widget, gui::Position const & pos) { p.m_widgetsInitInfo[widget] = pos; });
  if (auto it = p.m_widgetsInitInfo.find(gui::WIDGET_COPYRIGHT); it != p.m_widgetsInitInfo.end())
    it->second.m_pixelPivot =
        CopyrightPivot(it->second.m_pixelPivot, *m_skin, [MWMCarPlayService shared].isCarplayActivated);
  p.m_widgetsInitInfo[gui::WIDGET_SCALE_FPS_LABEL] =
      gui::Position(m2::PointF(self.visualScale * 10, self.visualScale * 45), dp::LeftTop);
}

- (CGRect)carPlayLayout
{
  CGRect const bounds = [MapViewController sharedController].mapView.bounds;
  UIEdgeInsets const insets = [MWMCarPlayService shared].carplayLayoutMargins;
  CGRect const frame = UIEdgeInsetsInsetRect(bounds, insets);
  return (CGRectIsNull(frame) || CGRectIsEmpty(frame)) ? bounds : frame;
}

- (void)resize:(CGSize)size
{
  if (m_skin != nullptr)
    m_skin->Resize(size.width, size.height);
  dispatch_async(dispatch_get_main_queue(), ^{ [self updateLayoutForAvailableArea]; });
}

- (void)updateAvailableArea:(CGRect)frame
{
  if ([MWMCarPlayService shared].isCarplayActivated)
  {
    [self updateLayout:[self carPlayLayout]];
    return;
  }

  if (CGRectEqualToRect(self.availableArea, frame))
    return;
  self.availableArea = frame;
  [self updateLayout:frame];
}

- (void)updateLayoutForAvailableArea
{
  CGRect const frame = [MWMCarPlayService shared].isCarplayActivated ? [self carPlayLayout] : self.availableArea;
  [self updateLayout:frame];
}

- (void)updateLayout:(CGRect)frame
{
  if (m_skin == nullptr)
    return;
  gui::TWidgetsLayoutInfo layout;
  auto const vs = self.visualScale;
  auto const viewHeight = [MapViewController sharedController].mapView.height;
  auto const viewWidth = [MapViewController sharedController].mapView.width;
  auto const kRulerAdditionalYOffset = 4.0;
  auto const rulerOffset =
      m2::PointF(frame.origin.x * vs, (frame.origin.y + frame.size.height - viewHeight - kRulerAdditionalYOffset) * vs);
  BOOL const isCarPlay = [MWMCarPlayService shared].isCarplayActivated;
  auto const recordingButtonHeight = isCarPlay ? 0 : [MWMSideButtons buttons].visibleTrackRecordingButtonHeight;
  auto const kCompassRecordingButtonSpacing = 2.0;
  auto const compassAdditionalYOffset =
      recordingButtonHeight > 0 ? recordingButtonHeight + kCompassRecordingButtonSpacing : 0;
  auto const compassOffset = m2::PointF((frame.origin.x + frame.size.width - viewWidth) * vs,
                                        (frame.origin.y + compassAdditionalYOffset) * vs);
  CGFloat compassMaxY = 0;
  m_skin->ForEach([&](gui::EWidget w, gui::Position const & pos)
  {
    m2::PointF pivot = pos.m_pixelPivot;
    switch (w)
    {
    case gui::WIDGET_RULER: pivot += rulerOffset; break;
    case gui::WIDGET_COPYRIGHT: pivot = CopyrightPivot(pivot + rulerOffset, *m_skin, isCarPlay); break;
    case gui::WIDGET_COMPASS:
      pivot += compassOffset;
      if (!isCarPlay && [MapViewController sharedController].mapView.effectiveUserInterfaceLayoutDirection ==
                            UIUserInterfaceLayoutDirectionRightToLeft)
        pivot.x = m_skin->GetWidth() - pos.m_pixelPivot.x + frame.origin.x * vs;
      if (!isCarPlay)
        compassMaxY = pivot.y / vs + kCompassRadius;
      break;
    case gui::WIDGET_SCALE_FPS_LABEL:
    case gui::WIDGET_CHOOSE_POSITION_MARK: break;
    }
    layout[w] = pivot;
  });
  GetFramework().SetWidgetLayout(std::move(layout));
  self.compassMaxY = compassMaxY;
  [self updateSideButtonsCompass];
}

// Let the side buttons treat the visible compass as the top of their stack.
- (void)updateSideButtonsCompass
{
  [MWMSideButtons buttons].compassMaxY = self.compassVisible ? self.compassMaxY : 0;
}

#pragma mark - MWMFrameworkDrapeObserver

- (void)processViewportChangedEvent:(ScreenBase const &)screen
{
  // Mirrors gui::Compass::Update and the core hiding the compass while following a route.
  double const angle = ang::AngleIn2PI(screen.GetAngle());
  BOOL const visible = angle > kCompassVisibleStartAngle && angle < kCompassVisibleEndAngle &&
                       !GetFramework().GetRoutingManager().IsRoutingFollowing();
  if (self.compassVisible == visible)
    return;
  self.compassVisible = visible;
  [self updateSideButtonsCompass];
}

@end
