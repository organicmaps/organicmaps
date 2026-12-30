#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

typedef void (^MWMVoidBlock)(void);
typedef void (^MWMStringBlock)(NSString *);
typedef void (^MWMURLBlock)(NSURL *);
typedef BOOL (^MWMCheckStringBlock)(NSString *);
typedef void (^MWMBoolBlock)(BOOL);

typedef NS_ENUM(NSUInteger, MWMDayTime) {
  MWMDayTimeDay,
  MWMDayTimeNight
} NS_SWIFT_NAME(DayTime);

typedef NS_ENUM(NSUInteger, MWMUnits) {
  MWMUnitsMetric,
  MWMUnitsImperial
} NS_SWIFT_NAME(Units);

typedef NS_ENUM(NSUInteger, MWMPlacement) {
  MWMPlacementNone,
  MWMPlacementRight,
  MWMPlacementBottom
} NS_SWIFT_NAME(Placement);

typedef NS_ENUM(NSUInteger, MWMTheme) {
  MWMThemeDay,
  MWMThemeNight,
  MWMThemeVehicleDay,
  MWMThemeVehicleNight,
  MWMThemeAuto
};

typedef NS_ENUM(NSUInteger, MWMFileType) {
  MWMFileTypeKml,
  MWMFileTypeKmz,
  MWMFileTypeKmb,
  /// List exports omit areas. Warn the user before exporting a mixed list.
  MWMFileTypeGpx,
  MWMFileTypeGeoJson,
  MWMFileTypeJson
} NS_SWIFT_NAME(FileType);

typedef uint64_t MWMMarkID;
typedef uint64_t MWMTrackID;
typedef uint64_t MWMAreaID;
typedef uint64_t MWMMarkGroupID;
typedef NSArray<NSNumber *> * MWMMarkIDCollection;
typedef NSArray<NSNumber *> * MWMTrackIDCollection;
typedef NSArray<NSNumber *> * MWMAreaIDCollection;

typedef NS_CLOSED_ENUM(NSUInteger, MWMBookmarksShareStatus) {
  MWMBookmarksShareStatusSuccess,
  MWMBookmarksShareStatusEmptyCategory,
  MWMBookmarksShareStatusArchiveError,
  MWMBookmarksShareStatusFileError
} NS_SWIFT_NAME(BookmarksShareStatus);

typedef NS_ENUM(NSUInteger, MWMBookmarkGroupAccessStatus) {
  MWMBookmarkGroupAccessStatusLocal,
  MWMBookmarkGroupAccessStatusPublic,
  MWMBookmarkGroupAccessStatusPrivate,
  MWMBookmarkGroupAccessStatusAuthorOnly,
  MWMBookmarkGroupAccessStatusOther
} NS_SWIFT_NAME(BookmarkGroupAccessStatus);

typedef NS_ENUM(NSUInteger, MWMBookmarkGroupAuthorType) {
  MWMBookmarkGroupAuthorTypeLocal,
  MWMBookmarkGroupAuthorTypeTraveler
} NS_SWIFT_NAME(BookmarkGroupAuthorType);

NS_ASSUME_NONNULL_END
