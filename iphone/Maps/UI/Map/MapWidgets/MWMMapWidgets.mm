#import "MWMMapWidgets.h"
#import "EAGLView.h"
#import "MWMSideButtons.h"
#import "MapViewController.h"
#import "SwiftBridge.h"

@interface MWMMapWidgets ()

@property(nonatomic) float visualScale;
@property(nonatomic) CGRect availableArea;

@end

@implementation MWMMapWidgets
{
  std::unique_ptr<gui::Skin> m_skin;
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
  m_skin->ForEach([&](gui::EWidget w, gui::Position const & pos)
  {
    m2::PointF pivot = pos.m_pixelPivot;
    switch (w)
    {
    case gui::WIDGET_RULER:
    case gui::WIDGET_COPYRIGHT: pivot += rulerOffset; break;
    case gui::WIDGET_COMPASS:
      pivot += compassOffset;
      if (!isCarPlay && [MapViewController sharedController].mapView.effectiveUserInterfaceLayoutDirection ==
                            UIUserInterfaceLayoutDirectionRightToLeft)
        pivot.x = m_skin->GetWidth() - pos.m_pixelPivot.x + frame.origin.x * vs;
      break;
    case gui::WIDGET_SCALE_FPS_LABEL:
    case gui::WIDGET_CHOOSE_POSITION_MARK: break;
    }
    layout[w] = pivot;
  });
  GetFramework().SetWidgetLayout(std::move(layout));
}

@end
