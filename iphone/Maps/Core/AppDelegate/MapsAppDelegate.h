#import "MWMNavigationController.h"

@class MapViewController;

NS_ASSUME_NONNULL_BEGIN

@interface MapsAppDelegate : UIResponder <UIApplicationDelegate>

// The connected main window, or nil before MainSceneDelegate attaches it (e.g. a CarPlay-first
// cold launch, where only the CarPlay scene exists).
@property(nonatomic, strong, nullable) UIWindow * window;

// The Main storyboard's root navigation controller. Lazily instantiated so a single shared
// MapViewController exists even before the phone window scene connects.
@property(nonatomic, readonly) UINavigationController * mainNavigationController;
@property(nonatomic, readonly) MapViewController * mapViewController;
@property(nonatomic, readonly) BOOL isDrapeEngineCreated;
@property(nonatomic, readonly) BOOL isStorageReady;

+ (MapsAppDelegate *)theApp;

// Runs on the main thread once app initialization has finished.
- (void)performWhenStorageReady:(dispatch_block_t)action NS_SWIFT_NAME(performWhenStorageReady(_:));

- (void)enableStandby;
- (void)disableStandby;
- (void)completeOAuth2Authorization;

+ (void)customizeAppearance;
+ (void)customizeAppearanceForNavigationBar:(UINavigationBar *)navigationBar;

// User activities and quick actions are delivered to MainSceneDelegate; their handling lives here
// because it needs the app-wide search and map plumbing.
- (BOOL)handleUserActivity:(NSUserActivity *)userActivity NS_SWIFT_NAME(handleUserActivity(_:));
- (void)handleShortcutItem:(UIApplicationShortcutItem *)shortcutItem
         completionHandler:(void (^)(BOOL))completionHandler NS_SWIFT_NAME(handleShortcutItem(_:completionHandler:));

- (void)showMap;

- (NSUInteger)badgeNumber;

+ (BOOL)isTestsEnvironment;

@end

NS_ASSUME_NONNULL_END
