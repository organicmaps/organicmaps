#import "EAGLView.h"
#import "MWMMapWidgets.h"
#import "SwiftBridge.h"
#import "iosOGLContextFactory.h"

#include "base/assert.hpp"
#include "base/logging.hpp"

#include "drape/drape_global.hpp"
#include "drape/pointers.hpp"
#include "drape_frontend/visual_params.hpp"

#include <CoreApi/Framework.h>

#ifdef OMIM_METAL_AVAILABLE
#import <MetalKit/MetalKit.h>
#import "MetalContextFactory.h"
#endif

namespace dp
{
class GraphicsContextFactory;
}

@interface EAGLView ()
{
  dp::ApiVersion m_apiVersion;
  drape_ptr<dp::GraphicsContextFactory> m_factory;
  // Do not call onSize from layoutSubViews when real size wasn't changed.
  // It's possible when we add/remove subviews (bookmark balloons) and it hangs the map without this check
  CGRect m_lastViewSize;
  bool m_presentAvailable;
  NSMutableArray<dispatch_block_t> * m_drapeCreationActions;
}
@property(nonatomic, readwrite) BOOL graphicContextInitialized;
@end

@implementation EAGLView

+ (dp::ApiVersion)getSupportedApiVersion
{
  static dp::ApiVersion apiVersion = dp::ApiVersion::Invalid;
  if (apiVersion != dp::ApiVersion::Invalid)
    return apiVersion;

#ifdef OMIM_METAL_AVAILABLE
  if (GetFramework().LoadPreferredGraphicsAPI() == dp::ApiVersion::Metal)
  {
    id<MTLDevice> tempDevice = MTLCreateSystemDefaultDevice();
    if (tempDevice)
      apiVersion = dp::ApiVersion::Metal;
  }
#endif

  if (apiVersion == dp::ApiVersion::Invalid)
  {
    EAGLContext * tempContext = [[EAGLContext alloc] initWithAPI:kEAGLRenderingAPIOpenGLES3];
    if (tempContext != nil)
      apiVersion = dp::ApiVersion::OpenGLES3;
    else
      CHECK(false, ("OpenGL ES3 is not supported"));
  }

  return apiVersion;
}

// You must implement this method
+ (Class)layerClass
{
#ifdef OMIM_METAL_AVAILABLE
  auto const apiVersion = [EAGLView getSupportedApiVersion];
  return apiVersion == dp::ApiVersion::Metal ? [CAMetalLayer class] : [CAEAGLLayer class];
#else
  return [CAEAGLLayer class];
#endif
}

// The GL view is stored in the nib file. When it's unarchived it's sent -initWithCoder:
- (id)initWithCoder:(NSCoder *)coder
{
  NSLog(@"EAGLView initWithCoder Started");
  self = [super initWithCoder:coder];
  if (self)
    [self initialize];

  NSLog(@"EAGLView initWithCoder Ended");
  return self;
}

- (void)initialize
{
  m_presentAvailable = false;
  m_lastViewSize = CGRectZero;
  m_apiVersion = [EAGLView getSupportedApiVersion];

  // Correct retina display support in renderbuffer.
  self.contentScaleFactor = [[UIScreen mainScreen] nativeScale];

  if (m_apiVersion == dp::ApiVersion::Metal)
  {
#ifdef OMIM_METAL_AVAILABLE
    CAMetalLayer * layer = (CAMetalLayer *)self.layer;
    layer.device = MTLCreateSystemDefaultDevice();
    NSAssert(layer.device != NULL, @"Metal is not supported on this device");
    layer.opaque = YES;
#endif
  }
  else
  {
    CAEAGLLayer * layer = (CAEAGLLayer *)self.layer;
    layer.opaque = YES;
    layer.drawableProperties =
        @{kEAGLDrawablePropertyRetainedBacking: @NO, kEAGLDrawablePropertyColorFormat: kEAGLColorFormatRGBA8};
  }
  auto & f = GetFramework();
  f.SetGraphicsContextInitializationHandler([self]()
  {
    self.graphicContextInitialized = YES;
    void (^handler)(void) = self.graphicContextDidInitializeHandler;
    self.graphicContextDidInitializeHandler = nil;
    if (handler)
      handler();
  });
}

- (void)createDrapeEngine
{
  CGSize const objcSize = [self pixelSize];
  m2::PointU const s = m2::PointU(static_cast<uint32_t>(objcSize.width), static_cast<uint32_t>(objcSize.height));

  if (m_apiVersion == dp::ApiVersion::Metal)
  {
#ifdef OMIM_METAL_AVAILABLE
    m_factory = make_unique_dp<MetalContextFactory>((CAMetalLayer *)self.layer, s);
#endif
  }
  else
  {
    m_factory = make_unique_dp<dp::ThreadSafeFactory>(
        new iosOGLContextFactory((CAEAGLLayer *)self.layer, m_apiVersion, m_presentAvailable));
  }
  [self createDrapeEngineWithWidth:s.x height:s.y];
}

- (void)createDrapeEngineWithWidth:(int)width height:(int)height
{
  LOG(LINFO, ("CreateDrapeEngine Started", width, height, m_apiVersion));
  CHECK(m_factory != nullptr, ());

  Framework::DrapeCreationParams p;
  p.m_apiVersion = m_apiVersion;
  p.m_surfaceWidth = width;
  p.m_surfaceHeight = height;
  p.m_visualScale = df::CSF2VS(self.contentScaleFactor);
  p.m_hints.m_isFirstLaunch = [FirstSession isFirstSession];
  // Custom-scheme and universal links alike: the pending link sets the viewport, so Drape must not
  // start following the current position.
  p.m_hints.m_isLaunchByDeepLink = DeepLinkHandler.shared.hasPendingColdLaunchDeepLink;

  [self.widgetsManager setupWidgets:p];
  GetFramework().CreateDrapeEngine(make_ref(m_factory), std::move(p));

  LOG(LINFO, ("CreateDrapeEngine Finished"));
  [self didCreateDrapeEngine];
}

- (BOOL)drapeEngineReadyForActions
{
  return self.drapeEngineCreated && !m_drapeCreationActions;
}

- (void)whenDrapeEngineCreated:(dispatch_block_t)action
{
  ASSERT(NSThread.isMainThread, ());
  if (self.drapeEngineReadyForActions)
  {
    action();
    return;
  }

  if (!m_drapeCreationActions)
    m_drapeCreationActions = [NSMutableArray array];
  [m_drapeCreationActions addObject:[action copy]];
}

- (void)didCreateDrapeEngine
{
  ASSERT(NSThread.isMainThread, ());
  _drapeEngineCreated = YES;
  if (!m_drapeCreationActions)
    return;

  // Keep the queue open until layout completes so new callers follow the saved-point restore.
  dispatch_async(dispatch_get_main_queue(), ^{
    NSArray<dispatch_block_t> * actions = m_drapeCreationActions;
    m_drapeCreationActions = nil;
    for (dispatch_block_t action in actions)
      action();
  });
}

- (CGSize)pixelSize
{
  CGSize const s = self.bounds.size;

  CGFloat const w = s.width * self.contentScaleFactor;
  CGFloat const h = s.height * self.contentScaleFactor;
  return CGSizeMake(w, h);
}

- (void)layoutSubviews
{
  if (!CGRectEqualToRect(m_lastViewSize, self.frame))
  {
    m_lastViewSize = self.frame;
    CGSize const objcSize = [self pixelSize];
    GetFramework().OnSize(static_cast<int>(objcSize.width), static_cast<int>(objcSize.height));
    [self.widgetsManager resize:objcSize];
  }
  [super layoutSubviews];
}

- (void)deallocateNative
{
  GetFramework().PrepareToShutdown();
  m_factory.reset();
}

- (void)setPresentAvailable:(BOOL)available
{
  m_presentAvailable = available;
  if (m_factory != nullptr)
    m_factory->SetPresentAvailable(m_presentAvailable);
}

- (MWMMapWidgets *)widgetsManager
{
  if (!_widgetsManager)
    _widgetsManager = [[MWMMapWidgets alloc] init];
  return _widgetsManager;
}

- (void)updateVisualScaleWithContentScaleFactor:(CGFloat)contentScaleFactor
{
  // Convert and clamp like createDrapeEngine: an external display may report a scale below kMinVisualScale.
  double const vs = df::CSF2VS(contentScaleFactor);
  LOG(LINFO, ("The visual scale is being updated to:", vs));
  GetFramework().UpdateVisualScale(vs);
}

@end
