#import <CoreLocation/CoreLocation.h>
#import <Foundation/Foundation.h>

#import "MWMTypes.h"

@class MWMMapNodeAttributes;

NS_ASSUME_NONNULL_BEGIN

extern NSErrorDomain const kStorageErrorDomain;

extern NSInteger const kStorageNotEnoughSpace;
extern NSInteger const kStorageNoConnection;
extern NSInteger const kStorageCellularForbidden;
extern NSInteger const kStorageRoutingActive;
extern NSInteger const kStorageHaveUnsavedEdits;

typedef struct
{
  uint64_t mwmDownloaded;
  uint64_t mwmTotal;
  uint64_t twmDownloaded;
  uint64_t twmTotal;
} MWMStorageProgress NS_SWIFT_NAME(StorageProgress);

NS_SWIFT_NAME(StorageObserver)
@protocol MWMStorageObserver <NSObject>

- (void)processCountryEvent:(NSString *)countryId;

@optional

- (void)processCountry:(NSString *)countryId progress:(MWMStorageProgress)progress;

@end

NS_SWIFT_NAME(MapImportFile)
@interface MWMMapImportFile : NSObject

/// Acquire the grant while the scene is still delivering the URL.
- (instancetype)initWithURL:(NSURL *)url openInPlace:(BOOL)openInPlace;
- (instancetype)init NS_UNAVAILABLE;

@end

typedef NS_ENUM(NSInteger, MWMMapImportOutcome) {
  MWMMapImportOutcomeImported,
  MWMMapImportOutcomeSkipped,
  MWMMapImportOutcomeFailed,
  MWMMapImportOutcomeAppTooOld,
  MWMMapImportOutcomeFileTooOld
} NS_SWIFT_NAME(MapImportOutcome);

NS_SWIFT_NAME(MapImportResult)
@interface MWMMapImportResult : NSObject

@property(nonatomic, readonly) MWMMapImportOutcome outcome;
@property(nonatomic, readonly) NSString * name;
@property(nonatomic, readonly) NSString * messageKey;
@property(nonatomic, readonly) int64_t version;

@end

NS_SWIFT_NAME(UnusedTerrain)
@interface MWMUnusedTerrain : NSObject

@property(nonatomic, readonly) uint64_t size;
/// Only remove files from this snapshot which are still unused.
- (void)remove;

@end

NS_SWIFT_NAME(Storage)
@interface MWMStorage : NSObject

+ (instancetype)sharedStorage;

/// Returns a cancellation block. Results arrive in input order on the main thread.
- (MWMVoidBlock)importMapFiles:(NSArray<MWMMapImportFile *> *)files
                    completion:(void (^)(NSArray<MWMMapImportResult *> * results))completion;
- (nullable MWMUnusedTerrain *)unusedTerrain;

- (BOOL)downloadNode:(NSString *)countryId error:(NSError * __autoreleasing _Nullable *)error;
/// Retries failed transfers with disk space and connection checks.
- (BOOL)retryDownloadNode:(NSString *)countryId error:(NSError * __autoreleasing _Nullable *)error;
- (BOOL)updateNode:(NSString *)countryId error:(NSError * __autoreleasing _Nullable *)error;
- (BOOL)deleteNode:(NSString *)countryId
    ignoreUnsavedEdits:(BOOL)force
                 error:(NSError * __autoreleasing _Nullable *)error;
- (void)cancelDownloadNode:(NSString *)countryId;
- (void)showNode:(NSString *)countryId;
/// Downloads routing maps without terrain.
- (BOOL)downloadMaps:(NSArray<NSString *> *)countryIds error:(NSError * __autoreleasing _Nullable *)error;

- (BOOL)haveDownloadedCountries;
- (BOOL)downloadInProgress;
- (void)enableCellularDownload:(BOOL)enable;

- (void)addObserver:(id<MWMStorageObserver>)observer;
- (void)removeObserver:(id<MWMStorageObserver>)observer;

#pragma mark - Attributes

- (NSArray<NSString *> *)allCountries;
- (NSArray<NSString *> *)allCountriesWithParent:(NSString *)countryId;
- (NSArray<NSString *> *)downloadedCountries;
- (NSArray<NSString *> *)downloadedCountriesWithParent:(NSString *)countryId;
- (MWMMapNodeAttributes *)attributesForCountry:(NSString *)countryId;
- (uint64_t)downloadSizeForCountry:(NSString *)countryId NS_SWIFT_NAME(downloadSize(forCountry:));
- (MWMMapNodeAttributes *)attributesForRoot;
- (NSString *)getRootId;
- (NSString *)nameForCountry:(NSString *)countryId;
- (nullable NSArray<NSString *> *)nearbyAvailableCountries:(CLLocationCoordinate2D)location;
- (nullable NSString *)countryForViewportCenter;

@end

NS_ASSUME_NONNULL_END
