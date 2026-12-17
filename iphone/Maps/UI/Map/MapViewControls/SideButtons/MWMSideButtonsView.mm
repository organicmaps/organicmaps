#import "MWMSideButtonsView.h"
#import "MWMButton.h"
#import "MWMMapViewControlsCommon.h"
#import "SwiftBridge.h"

#include "base/math.hpp"

namespace
{
CGFloat const kLocationButtonSpacingMax = 52;
CGFloat const kLocationButtonSpacingMin = 8;
CGFloat const kButtonsTopOffset = 6;
CGFloat const kButtonsBottomOffset = 6;
CGFloat const kRecordingButtonDiameter = 48;
// Align with the layers button, whose btn_layers image draws its background 4 pt inside the view.
CGFloat const kRecordingButtonTopOffset = kButtonsTopOffset + 4;
}  // namespace

@interface MWMSideButtonsView ()

@property(weak, nonatomic) IBOutlet UIView * stack;
@property(weak, nonatomic) IBOutlet MWMButton * zoomIn;
@property(weak, nonatomic) IBOutlet MWMButton * zoomOut;
@property(weak, nonatomic) IBOutlet MWMButton * location;
@property(nonatomic, readwrite) TrackRecordingButton * trackRecordingButton;

@property(nonatomic) CGRect availableArea;

@end

@implementation MWMSideButtonsView

- (void)awakeFromNib
{
  [super awakeFromNib];
  self.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
  CGRect const frame = {{}, {kRecordingButtonDiameter, kRecordingButtonDiameter}};
  self.trackRecordingButton = [[TrackRecordingButton alloc] initWithFrame:frame];
  [self addSubview:self.trackRecordingButton];
}

// Pass touches on the full-screen view and gaps in the button stack through to the map.
- (UIView *)hitTest:(CGPoint)point withEvent:(UIEvent *)event
{
  UIView * const view = [super hitTest:point withEvent:event];
  return view == self || view == self.stack ? nil : view;
}

- (void)layoutSubviews
{
  [self layoutRecordingButton];
  CGFloat spacing = self.availableHeight - self.zoomOut.maxY - self.location.height;
  spacing = math::Clamp(spacing, kLocationButtonSpacingMin, kLocationButtonSpacingMax);

  self.location.minY = self.zoomOut.maxY + spacing;
  self.stack.height = self.zoomHidden ? self.location.height : self.location.maxY;
  self.location.maxY = self.stack.height;

  [self animate];
  [super layoutSubviews];
}

- (void)layoutXPosition:(BOOL)hidden
{
  if (self.effectiveUserInterfaceLayoutDirection == UIUserInterfaceLayoutDirectionRightToLeft)
  {
    if (hidden)
      self.stack.maxX = 0;
    else
      self.stack.minX = self.availableArea.origin.x + kViewControlsOffsetToBounds;
  }
  else
  {
    auto const availableAreaMaxX = self.availableArea.origin.x + self.availableArea.size.width;
    if (hidden)
      self.stack.minX = self.width;
    else
      self.stack.maxX = availableAreaMaxX - kViewControlsOffsetToBounds;
  }
}

- (void)layoutYPosition
{
  CGFloat const centerShift = (self.stack.height - self.zoomIn.midY - self.zoomOut.midY) / 2;
  [UIView animateWithDuration:AppConstants.defaultAnimationDuration
                   animations:^{
                     self.stack.midY = centerShift + self.height / 2;
                     if (self.stack.minY < self.topBound)
                       self.stack.minY = self.topBound;
                     if (self.stack.maxY > self.bottomBound)
                       self.stack.maxY = self.bottomBound;
                   }];
}

- (void)layoutRecordingButton
{
  CGRect const area = self.availableArea;
  CGSize const size = self.trackRecordingButton.bounds.size;
  BOOL const isRTL = self.effectiveUserInterfaceLayoutDirection == UIUserInterfaceLayoutDirectionRightToLeft;
  // Center the recording button on the stack's axis.
  CGFloat const inset = kViewControlsOffsetToBounds + (self.stack.width - size.width) / 2;
  CGFloat const x = isRTL ? CGRectGetMinX(area) + inset : CGRectGetMaxX(area) - inset - size.width;
  CGRect const frame = {{x, CGRectGetMinY(area) + kRecordingButtonTopOffset}, size};
  [UIView animateWithDuration:AppConstants.defaultAnimationDuration
                   animations:^{ self.trackRecordingButton.frame = frame; }];
}

- (void)fadeZoomButtonsShow:(BOOL)show
{
  CGFloat const alpha = show ? 1.0 : 0.0;
  [UIView animateWithDuration:AppConstants.defaultAnimationDuration
                   animations:^{
                     self.zoomIn.alpha = alpha;
                     self.zoomOut.alpha = alpha;
                   }];
}

- (void)fadeLocationButtonShow:(BOOL)show
{
  [UIView animateWithDuration:AppConstants.defaultAnimationDuration
                   animations:^{ self.location.alpha = show ? 1.0 : 0.0; }];
}

- (void)animate
{
  [self layoutYPosition];

  CGFloat const availableHeight = self.availableHeight;
  BOOL const showZoom = self.location.maxY <= availableHeight;
  if (showZoom != (self.zoomIn.alpha != 0.0))
    [self fadeZoomButtonsShow:showZoom];

  BOOL const showLocation = self.location.height <= availableHeight;
  if (showLocation != (self.location.alpha != 0.0))
    [self fadeLocationButtonShow:showLocation];
}

#pragma mark - Properties

- (void)setZoomHidden:(BOOL)zoomHidden
{
  _zoomHidden = zoomHidden;
  self.zoomIn.hidden = zoomHidden;
  self.zoomOut.hidden = zoomHidden;
  [self setNeedsLayout];
}

// The target alpha is the only visibility state, so a reversal during the animation is not lost.
- (BOOL)areButtonsHidden
{
  return self.stack.alpha == 0;
}

- (void)setButtonsHidden:(BOOL)hidden
{
  if (self.areButtonsHidden == hidden)
    return;
  [UIView animateWithDuration:AppConstants.defaultAnimationDuration
                        delay:0
                      options:UIViewAnimationOptionBeginFromCurrentState
                   animations:^{
                     self.stack.alpha = hidden ? 0 : 1;
                     [self layoutXPosition:hidden];
                   }
                   completion:nil];
}

- (void)setCompassMaxY:(CGFloat)compassMaxY
{
  if (_compassMaxY == compassMaxY)
    return;
  _compassMaxY = compassMaxY;
  [self setNeedsLayout];
}

- (void)updateAvailableArea:(CGRect)frame
{
  if (CGRectIsEmpty(frame))
    return;
  if (CGRectEqualToRect(self.availableArea, frame))
    return;
  // Avoid interrupting the stack's show/hide animation when only the vertical bounds change.
  if (self.availableArea.origin.x != frame.origin.x || self.availableArea.size.width != frame.size.width)
  {
    self.availableArea = frame;
    [self layoutXPosition:self.areButtonsHidden];
  }
  else
    self.availableArea = frame;
  [self setNeedsLayout];
}

- (CGFloat)availableHeight
{
  return self.bottomBound - self.topBound;
}

- (CGFloat)topBound
{
  UIView * const recordingButton = self.trackRecordingButton;
  CGFloat const top = recordingButton.hidden ? CGRectGetMinY(self.availableArea) : recordingButton.maxY;
  // The core draws the compass in the stack's column, so a visible one takes the top slot.
  return MAX(top, self.compassMaxY) + kButtonsTopOffset;
}

- (CGFloat)bottomBound
{
  auto const area = self.availableArea;
  return area.origin.y + area.size.height - kButtonsBottomOffset;
}

@end
