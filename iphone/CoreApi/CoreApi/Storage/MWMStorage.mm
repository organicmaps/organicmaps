#import "MWMStorage.h"
#import "MWMMapNodeAttributes+Core.h"

#include <CoreApi/Framework.h>

#include "storage/country_info_getter.hpp"
#include "storage/storage_helpers.hpp"

NSErrorDomain const kStorageErrorDomain = @"com.mapswithme.storage";

NSInteger const kStorageNotEnoughSpace = 1;
NSInteger const kStorageNoConnection = 2;
NSInteger const kStorageCellularForbidden = 3;
NSInteger const kStorageRoutingActive = 4;
NSInteger const kStorageHaveUnsavedEdits = 5;

using namespace storage;

@implementation MWMMapImportFile
{
  NSURL * _url;
  NSFileCoordinator * _coordinator;
  BOOL _cancelled;
  BOOL _hasAccess;
  BOOL _isInboxCopy;
}

- (instancetype)initWithURL:(NSURL *)url openInPlace:(BOOL)openInPlace
{
  self = [super init];
  if (self)
  {
    _url = url;
    _hasAccess = [url startAccessingSecurityScopedResource];
    if (!openInPlace && !url.hasDirectoryPath)
    {
      NSURL * documents =
          [NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
      NSURL * inbox = [documents URLByAppendingPathComponent:@"Inbox" isDirectory:YES];
      _isInboxCopy = [url.URLByDeletingLastPathComponent.URLByStandardizingPath isEqual:inbox.URLByStandardizingPath];
    }
  }
  return self;
}

- (void)dealloc
{
  if (_hasAccess)
    [_url stopAccessingSecurityScopedResource];
  if (_isInboxCopy)
    [NSFileManager.defaultManager removeItemAtURL:_url error:nil];
}

- (NSString *)name
{
  return _url.lastPathComponent;
}

- (void)cancel
{
  @synchronized(self)
  {
    _cancelled = YES;
    [_coordinator cancel];
  }
}

- (BOOL)copyContentsTo:(MapImportSink const &)sink
{
  @autoreleasepool
  {
    // Cancellation can race the handoff to the worker. Never hold the lock while waiting for the provider.
    @synchronized(self)
    {
      if (_cancelled)
        return NO;
      _coordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
    }
    __block BOOL copied = NO;
    [_coordinator
        coordinateReadingItemAtURL:_url
                           options:0
                             error:nil
                        byAccessor:^(NSURL * url) { copied = CopyMapFile(url.fileSystemRepresentation, sink); }];
    return copied;
  }
}

@end

@implementation MWMMapImportResult

- (instancetype)initWithResult:(MapImportResult const &)result fileName:(NSString *)fileName
{
  self = [super init];
  if (self)
  {
    _name = result.m_id.empty() ? fileName : @(result.m_id.c_str());
    _messageKey = @(result.GetMessageKey());
    _version = result.m_version;
    switch (result.m_status)
    {
    case MapImportStatus::Imported: _outcome = MWMMapImportOutcomeImported; break;
    case MapImportStatus::AlreadyInstalled:
    case MapImportStatus::NewerInstalled:
    case MapImportStatus::Cancelled: _outcome = MWMMapImportOutcomeSkipped; break;
    case MapImportStatus::FileTooOld: _outcome = MWMMapImportOutcomeFileTooOld; break;
    case MapImportStatus::AppTooOld: _outcome = MWMMapImportOutcomeAppTooOld; break;
    case MapImportStatus::TerrainMismatch:
    case MapImportStatus::InvalidFile:
    case MapImportStatus::ReadError:
    case MapImportStatus::WriteError:
    case MapImportStatus::NoSpace:
    case MapImportStatus::Busy:
    case MapImportStatus::RoutingActive: _outcome = MWMMapImportOutcomeFailed; break;
    }
  }
  return self;
}

@end

@implementation MWMUnusedTerrain
{
  std::vector<std::string> _paths;
}

- (instancetype)initWithTerrain:(UnusedTerrain &&)terrain
{
  self = [super init];
  if (self)
  {
    _size = terrain.m_size;
    _paths = std::move(terrain.m_paths);
  }
  return self;
}

- (void)remove
{
  GetFramework().GetStorage().DeleteUnusedTerrain(_paths);
}

@end

@interface MWMStorage ()

@property(nonatomic, strong) NSHashTable<id<MWMStorageObserver>> * observers;

@end

@implementation MWMStorage

+ (instancetype)sharedStorage
{
  static MWMStorage * instance;
  static dispatch_once_t onceToken;
  dispatch_once(&onceToken, ^{ instance = [[self alloc] init]; });
  return instance;
}

- (instancetype)init
{
  self = [super init];
  if (self)
  {
    _observers = [NSHashTable weakObjectsHashTable];
    NSHashTable * observers = _observers;

    GetFramework().GetStorage().Subscribe(
        [observers](CountryId const & countryId)
    {
      // A copy is created, because MWMMapDownloadDialog is unsubscribed inside this notification with
      // NSGenericException', reason: '*** Collection <NSConcreteHashTable> was mutated while being enumerated.'
      NSHashTable * observersCopy = [observers copy];
      for (id<MWMStorageObserver> observer in observersCopy)
        [observer processCountryEvent:@(countryId.c_str())];
    }, [observers](CountryId const & countryId, storage::Progress const & progress)
    {
      MWMStorageProgress const snapshot{
          static_cast<uint64_t>(progress.m_mwmDownloaded), static_cast<uint64_t>(progress.m_mwmTotal),
          static_cast<uint64_t>(progress.m_twmDownloaded), static_cast<uint64_t>(progress.m_twmTotal)};
      NSHashTable * observersCopy = [observers copy];
      for (id<MWMStorageObserver> observer in observersCopy)
        if ([observer respondsToSelector:@selector(processCountry:progress:)])
          [observer processCountry:@(countryId.c_str()) progress:snapshot];
    });
  }
  return self;
}

- (void)addObserver:(id<MWMStorageObserver>)observer
{
  [self.observers addObject:observer];
}

- (void)removeObserver:(id<MWMStorageObserver>)observer
{
  [self.observers removeObject:observer];
}

- (MWMVoidBlock)importMapFiles:(NSArray<MWMMapImportFile *> *)files
                    completion:(void (^)(NSArray<MWMMapImportResult *> *))completion
{
  std::vector<MapImportSource> sources;
  sources.reserve(files.count);
  NSMutableArray<NSString *> * names = [NSMutableArray arrayWithCapacity:files.count];
  for (MWMMapImportFile * file in files)
  {
    [names addObject:file.name];
    sources.push_back(
        {{}, [file](MapImportSink const & sink) { return [file copyContentsTo:sink]; }, [file] { [file cancel]; }});
  }
  auto finish = [names, completion](std::vector<MapImportResult> const & results)
  {
    NSMutableArray * batch = [NSMutableArray arrayWithCapacity:results.size()];
    for (size_t i = 0; i < results.size(); ++i)
      [batch addObject:[[MWMMapImportResult alloc] initWithResult:results[i] fileName:names[i]]];
    completion(batch);
  };
  auto cancel = GetFramework().ImportMaps(std::move(sources), std::move(finish));
  return ^{ cancel(); };
}

- (nullable MWMUnusedTerrain *)unusedTerrain
{
  auto terrain = GetFramework().GetStorage().GetUnusedTerrain();
  return terrain.m_paths.empty() ? nil : [[MWMUnusedTerrain alloc] initWithTerrain:std::move(terrain)];
}

- (BOOL)downloadNode:(NSString *)countryId error:(NSError * __autoreleasing _Nullable *)error
{
  if (IsEnoughSpaceForDownload(countryId.UTF8String, GetFramework().GetStorage()))
  {
    NSError * connectionError;
    if ([self checkConnection:&connectionError])
    {
      GetFramework().GetStorage().DownloadNode(countryId.UTF8String);
      return YES;
    }
    else if (error)
    {
      *error = connectionError;
    }
  }
  else if (error)
  {
    *error = [NSError errorWithDomain:kStorageErrorDomain code:kStorageNotEnoughSpace userInfo:nil];
  }

  return NO;
}

- (uint64_t)downloadSizeForCountry:(NSString *)countryId
{
  return GetFramework().GetStorage().GetDownloadSize({countryId.UTF8String});
}

- (BOOL)retryDownloadNode:(NSString *)countryId error:(NSError * __autoreleasing _Nullable *)error
{
  auto & storage = GetFramework().GetStorage();
  CountryId const id = countryId.UTF8String;
  NodeAttrs attrs;
  storage.GetNodeAttrs(id, attrs);
  // Only the Error state reports the size of the failed transfers.
  if (attrs.m_status != NodeStatus::Error || attrs.m_downloadSize == 0)
    return YES;

  if (!IsEnoughSpaceForDownload(attrs.m_downloadSize))
  {
    if (error)
      *error = [NSError errorWithDomain:kStorageErrorDomain code:kStorageNotEnoughSpace userInfo:nil];
    return NO;
  }

  if (![self checkConnection:error])
    return NO;

  storage.RetryDownloadNode(id);
  return YES;
}

- (BOOL)updateNode:(NSString *)countryId error:(NSError * __autoreleasing _Nullable *)error
{
  if (IsEnoughSpaceForUpdate(countryId.UTF8String, GetFramework().GetStorage()))
  {
    NSError * connectionError;
    if ([self checkConnection:&connectionError])
    {
      GetFramework().GetStorage().UpdateNode(countryId.UTF8String);
      return YES;
    }
    else if (error)
    {
      *error = connectionError;
    }
  }
  else if (error)
  {
    *error = [NSError errorWithDomain:kStorageErrorDomain code:kStorageNotEnoughSpace userInfo:nil];
  }

  return NO;
}

- (BOOL)deleteNode:(NSString *)countryId
    ignoreUnsavedEdits:(BOOL)force
                 error:(NSError * __autoreleasing _Nullable *)error
{
  auto & f = GetFramework();
  if (f.GetRoutingManager().IsRoutingActive())
  {
    if (error)
      *error = [NSError errorWithDomain:kStorageErrorDomain code:kStorageRoutingActive userInfo:nil];
    return NO;
  }

  if (!force && f.HasUnsavedEdits(countryId.UTF8String))
  {
    if (error)
      *error = [NSError errorWithDomain:kStorageErrorDomain code:kStorageHaveUnsavedEdits userInfo:nil];
  }
  else
  {
    f.GetStorage().DeleteNode(countryId.UTF8String);
    return YES;
  }

  return NO;
}

- (void)cancelDownloadNode:(NSString *)countryId
{
  GetFramework().GetStorage().CancelDownloadNode(countryId.UTF8String);
}

- (void)showNode:(NSString *)countryId
{
  GetFramework().ShowNode(countryId.UTF8String);
}

- (BOOL)downloadMaps:(NSArray<NSString *> *)countryIds error:(NSError * __autoreleasing _Nullable *)error
{
  auto & s = GetFramework().GetStorage();

  CountriesVec countries;
  countries.reserve(countryIds.count);
  for (NSString * countryId in countryIds)
    countries.emplace_back(countryId.UTF8String);

  if (storage::IsEnoughSpaceForDownload(s.GetDownloadSize(countries, false /* withTerrain */)))
  {
    NSError * connectionError;
    if ([self checkConnection:&connectionError])
    {
      for (NSString * countryId in countryIds)
        s.DownloadNode(countryId.UTF8String, false /* isUpdate */, false /* withTerrain */);
      return YES;
    }
    else if (error)
    {
      *error = connectionError;
    }
  }
  else if (error)
  {
    *error = [NSError errorWithDomain:kStorageErrorDomain code:kStorageNotEnoughSpace userInfo:nil];
  }

  return NO;
}

- (BOOL)checkConnection:(NSError * __autoreleasing *)error
{
  switch (Platform::ConnectionStatus())
  {
  case Platform::EConnectionType::CONNECTION_NONE:
    if (error)
      *error = [NSError errorWithDomain:kStorageErrorDomain code:kStorageNoConnection userInfo:nil];
    return NO;
    break;
  case Platform::EConnectionType::CONNECTION_WIFI:
    if (error)
      *error = nil;
    return YES;
    break;
  case Platform::EConnectionType::CONNECTION_WWAN:
  {
    if (!GetFramework().GetDownloadingPolicy().IsCellularDownloadEnabled())
    {
      if (error)
        *error = [NSError errorWithDomain:kStorageErrorDomain code:kStorageCellularForbidden userInfo:nil];
      return NO;
    }
    else
    {
      if (error)
        *error = nil;
      return YES;
    }
    break;
  }
  }
}

- (BOOL)haveDownloadedCountries
{
  return GetFramework().GetStorage().HaveDownloadedCountries();
}

- (BOOL)downloadInProgress
{
  return GetFramework().GetStorage().IsDownloadInProgress();
}

- (void)enableCellularDownload:(BOOL)enable
{
  GetFramework().GetDownloadingPolicy().EnableCellularDownload(enable);
}

#pragma mark - Attributes

- (NSArray<NSString *> *)allCountries
{
  NSString * rootId = @(GetFramework().GetStorage().GetRootId().c_str());
  return [self allCountriesWithParent:rootId];
}

- (NSArray<NSString *> *)allCountriesWithParent:(NSString *)countryId
{
  storage::CountriesVec downloadedChildren;
  storage::CountriesVec availableChildren;
  GetFramework().GetStorage().GetChildrenInGroups(countryId.UTF8String, downloadedChildren, availableChildren,
                                                  true /* keepAvailableChildren */);

  NSMutableArray * result = [NSMutableArray arrayWithCapacity:availableChildren.size()];
  for (auto const & cid : availableChildren)
    [result addObject:@(cid.c_str())];
  return [result copy];
}

- (NSArray<NSString *> *)downloadedCountries
{
  NSString * rootId = @(GetFramework().GetStorage().GetRootId().c_str());
  return [self downloadedCountriesWithParent:rootId];
}

- (NSArray<NSString *> *)downloadedCountriesWithParent:(NSString *)countryId
{
  storage::CountriesVec downloadedChildren;
  storage::CountriesVec availableChildren;
  GetFramework().GetStorage().GetChildrenInGroups(countryId.UTF8String, downloadedChildren, availableChildren);

  NSMutableArray * result = [NSMutableArray arrayWithCapacity:downloadedChildren.size()];
  for (auto const & cid : downloadedChildren)
    [result addObject:@(cid.c_str())];
  return [result copy];
}

- (MWMMapNodeAttributes *)attributesForCountry:(NSString *)countryId
{
  auto const & s = GetFramework().GetStorage();
  storage::NodeAttrs nodeAttrs;
  s.GetNodeAttrs(countryId.UTF8String, nodeAttrs);
  storage::CountriesVec children;
  s.GetChildren(countryId.UTF8String, children);
  BOOL isParentRoot = nodeAttrs.m_parentInfo.size() == 1 && nodeAttrs.m_parentInfo[0].m_id == s.GetRootId();
  return [[MWMMapNodeAttributes alloc] initWithCoreAttributes:nodeAttrs
                                                    countryId:countryId
                                                    hasParent:!isParentRoot
                                                  hasChildren:!children.empty()];
}

- (MWMMapNodeAttributes *)attributesForRoot
{
  return [self attributesForCountry:@(GetFramework().GetStorage().GetRootId().c_str())];
}

- (NSString *)getRootId
{
  return @(GetFramework().GetStorage().GetRootId().c_str());
}

- (NSString *)nameForCountry:(NSString *)countryId
{
  return @(GetFramework().GetStorage().GetNodeLocalName(countryId.UTF8String).c_str());
}

- (NSArray<NSString *> *)nearbyAvailableCountries:(CLLocationCoordinate2D)location
{
  auto & f = GetFramework();
  storage::CountriesVec closestCoutryIds;
  f.GetCountryInfoGetter().GetRegionsCountryId(mercator::FromLatLon(location.latitude, location.longitude),
                                               closestCoutryIds);
  NSMutableArray * nearmeCountries = [NSMutableArray array];
  // An up-to-date map without terrain is not offered again.
  for (auto const & countryId : closestCoutryIds)
    if (!f.GetStorage().HasLatestVersion(countryId))
      [nearmeCountries addObject:@(countryId.c_str())];

  return nearmeCountries.count > 0 ? [nearmeCountries copy] : nil;
}

- (nullable NSString *)countryForViewportCenter
{
  auto & f = GetFramework();
  auto const country = f.GetCountryInfoGetter().GetRegionCountryId(f.GetViewportCenter());
  if (!IsCountryIdValid(country))
    return nil;
  return [NSString stringWithCString:country.c_str() encoding:NSUTF8StringEncoding];
}

@end
