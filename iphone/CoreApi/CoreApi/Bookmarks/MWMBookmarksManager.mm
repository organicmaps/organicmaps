#import "MWMBookmarksManager.h"

#import "MWMArea.h"
#import "MWMBookmark+Core.h"
#import "MWMBookmarkGroup.h"
#import "MWMBookmarksSection.h"
#import "MWMCarPlayBookmarkObject.h"
#import "MWMTrack+Core.h"
#import "RecentlyDeletedCategory+Core.h"

#include "Framework.h"

#include "map/bookmark_helpers.hpp"
#include "map/bookmarks_search_params.hpp"

#include "coding/internal/file_data.hpp"

#include "platform/preferred_languages.hpp"

#include "base/stl_helpers.hpp"
#include "base/string_utils.hpp"

#include <cmath>
#include <memory>
#include <string_view>
#include <utility>

static constexpr char kWaypointRole[] = "dirtroam.collection";
static constexpr char kWaypoints[] = "waypoints";
static constexpr char kWaypointKind[] = "dirtroam.kind";
static constexpr char kWaypointAltitude[] = "dirtroam.altitude";
static constexpr char kWaypointDifficulty[] = "dirtroam.difficulty";
static constexpr char kWaypointDepth[] = "dirtroam.depthCM";
static constexpr char kWaypointDepthObservedAt[] = "dirtroam.depthObservedAt";
static constexpr char kRouteOrigin[] = "dirtroam.gpx";
static constexpr char kLegacyUnbound[] = "dirtroam.unbound";

static bool CanRateWaypoint(std::string_view kind)
{
  return kind == "ford" || kind == "mud" || kind == "rocks" || kind == "sand" || kind == "ruts" ||
         kind == "washout" || kind == "climb" || kind == "descent" || kind == "narrow" || kind == "gate" ||
         kind == "blocked" || kind == "obstacle" || kind == "crossing" || kind == "bridge";
}

static bool IsWaypointDifficulty(std::string_view difficulty)
{
  return difficulty == "easy" || difficulty == "moderate" || difficulty == "hard" || difficulty == "extreme";
}

static bool AreValidObservations(std::string_view kind, NSString * difficulty, NSNumber * depthCM)
{
  if (difficulty && (!CanRateWaypoint(kind) || !IsWaypointDifficulty(difficulty.UTF8String)))
    return false;
  if (!depthCM)
    return true;
  double const depth = depthCM.doubleValue;
  return kind == "ford" && CFGetTypeID((__bridge CFTypeRef)depthCM) != CFBooleanGetTypeID() &&
         std::isfinite(depth) && depth >= 0 && depth <= 999 && std::trunc(depth) == depth;
}

static void SetWaypointObservations(kml::BookmarkData & point, std::string_view kind, NSString * difficulty,
                                    NSNumber * depthCM, bool replace)
{
  auto & values = point.m_properties;
  if (!CanRateWaypoint(kind) || (replace && !difficulty))
    values.erase(kWaypointDifficulty);
  else if (replace)
    values[kWaypointDifficulty] = difficulty.UTF8String;

  if (kind != "ford" || (replace && !depthCM))
  {
    values.erase(kWaypointDepth);
    values.erase(kWaypointDepthObservedAt);
  }
  else if (replace)
  {
    auto const depth = std::to_string(depthCM.intValue);
    // Editing a name, note or difficulty must not make an old measurement appear current.
    if (auto const old = values.find(kWaypointDepth); old == values.end() || old->second != depth)
    {
      values[kWaypointDepth] = depth;
      values[kWaypointDepthObservedAt] = std::to_string(static_cast<int64_t>([NSDate date].timeIntervalSince1970));
    }
  }
}

static bool IsWaypointCategory(kml::CategoryData const & data)
{
  auto const role = data.m_properties.find(kWaypointRole);
  return data.m_accessRules == kml::AccessRules::Local && role != data.m_properties.end() &&
         role->second == kWaypoints;
}

enum class TrailPointAccess { None, Personal, Imported };

static TrailPointAccess GetTrailPointAccess(BookmarkManager const & bm, MWMMarkID bookmarkId)
{
  auto const * point = bm.GetBookmark(bookmarkId);
  if (!point || !bm.HasBmCategory(point->GetGroupId()))
    return TrailPointAccess::None;
  auto const group = point->GetGroupId();
  auto const & category = bm.GetCategoryData(group);
  if (category.m_accessRules != kml::AccessRules::Local)
    return TrailPointAccess::None;
  if (IsWaypointCategory(category))
    return TrailPointAccess::Personal;
  // A GPX can contain only waypoints or span several tracks. Editing a point alone
  // requires permission on its local collection, not exclusive ownership by a track.
  if (!bm.GetTrackIds(group).empty() || point->GetData().m_properties.contains(kRouteOrigin))
    return TrailPointAccess::Imported;
  return TrailPointAccess::None;
}

// The vector map has a smaller icon set than the DirtRoam overlays. Store the precise
// kind separately and replace both fallback attributes, including any previous custom RGBA.
static void SetWaypointKind(kml::BookmarkData & point, std::string const & kind)
{
  using Color = kml::PredefinedColor;
  using Icon = kml::BookmarkIcon;
  auto style = [&](Color color, Icon icon = Icon::None)
  {
    point.m_color = {color};
    point.m_icon = icon;
  };

  if (!kind.empty())
    point.m_properties[kWaypointKind] = kind;
  if (kind == "ford" || kind == "water" || kind == "river" || kind == "waterfall")
    style(Color::Blue, Icon::Water);
  else if (kind == "lookout")
    style(Color::Teal, Icon::Viewpoint);
  else if (kind == "summit")
    style(Color::Brown, Icon::Mountain);
  else if (kind == "parking")
    style(Color::Blue, Icon::Parking);
  else if (kind == "fuel")
    style(Color::Blue, Icon::Gas);
  else if (kind == "shelter")
    style(Color::Green, Icon::Building);
  else if (kind == "camp")
    style(Color::Green, Icon::Park);
  else if (kind == "worship")
    style(Color::Purple, Icon::Building);
  else if (kind == "obstacle" || kind == "blocked" || kind == "recovery" || kind == "finish")
    style(Color::Red);
  else if (kind == "mud" || kind == "ruts" || kind == "gate" || kind == "bridge")
    style(Color::Brown);
  else if (kind == "rocks" || kind == "free")
    style(Color::BlueGray);
  else if (kind == "sand")
    style(Color::Yellow);
  else if (kind == "climb" || kind == "descent" || kind == "washout")
    style(Color::DeepOrange);
  else if (kind == "regroup" || kind == "turnaround")
    style(Color::DeepPurple);
  else if (kind == "air" || kind == "repair" || kind == "signal")
    style(Color::Blue);
  else if (kind == "start")
    style(Color::Green);
  else
    style(Color::Orange);
}

static MWMBookmarksSortingType convertSortingType(BookmarkManager::SortingType const & sortingType)
{
  switch (sortingType)
  {
  case BookmarkManager::SortingType::ByType: return MWMBookmarksSortingTypeByType;
  case BookmarkManager::SortingType::ByDistance: return MWMBookmarksSortingTypeByDistance;
  case BookmarkManager::SortingType::ByTime: return MWMBookmarksSortingTypeByTime;
  case BookmarkManager::SortingType::ByName: return MWMBookmarksSortingTypeByName;
  }
}

static BookmarkManager::SortingType convertSortingTypeToCore(MWMBookmarksSortingType sortingType)
{
  switch (sortingType)
  {
  case MWMBookmarksSortingTypeByType: return BookmarkManager::SortingType::ByType;
  case MWMBookmarksSortingTypeByDistance: return BookmarkManager::SortingType::ByDistance;
  case MWMBookmarksSortingTypeByTime: return BookmarkManager::SortingType::ByTime;
  case MWMBookmarksSortingTypeByName: return BookmarkManager::SortingType::ByName;
  }
}

static FileType convertFileTypeToCore(MWMFileType fileType)
{
  switch (fileType)
  {
  case MWMFileTypeKml: return FileType::Kml;
  case MWMFileTypeKmz: return FileType::Kmz;
  case MWMFileTypeKmb: return FileType::Kmb;
  case MWMFileTypeGpx: return FileType::Gpx;
  case MWMFileTypeGeoJson: return FileType::GeoJson;
  case MWMFileTypeJson: return FileType::Json;
  }
}

static kml::PredefinedColor convertPredefinedColor(MWMPredefinedColor predefinedColor)
{
  return static_cast<kml::PredefinedColor>(predefinedColor);
}

static MWMPredefinedColor convertPredefinedColor(kml::PredefinedColor predefinedColor)
{
  return static_cast<MWMPredefinedColor>(predefinedColor);
}

template <typename IdCollection>
static IdCollection convertIdsToCore(NSArray<NSNumber *> * ids)
{
  IdCollection result;
  result.reserve(ids.count);
  for (NSNumber * value in ids)
    result.push_back(value.unsignedLongLongValue);
  return result;
}

static UIColor * UIColorFromCoreColor(dp::Color const & color)
{
  return [UIColor colorWithRed:color.GetRedF() green:color.GetGreenF() blue:color.GetBlueF() alpha:color.GetAlphaF()];
}

static std::string GetMapLanguageNorm()
{
  return languages::Normalize(languages::GetCurrentMapLanguage());
}

static MWMArea * MakeAreaSnapshot(kml::AreaData const & area, MWMMarkGroupID groupId, std::string const & languageNorm)
{
  auto const color = GetAreaColor(area.m_style);
  return [[MWMArea alloc] initWithAreaId:area.m_id
                                 groupId:groupId
                                    name:@(kml::GetPreferredBookmarkStr(area.m_name, languageNorm).c_str())
                                   notes:@(kml::GetPreferredBookmarkStr(area.m_description, languageNorm).c_str())
                                   color:UIColorFromCoreColor(color)
                                 visible:area.m_visible];
}

static void DeleteTemporaryBookmarksFile(std::string const & filePath)
{
  NSError * error;
  NSString * path = [NSString stringWithUTF8String:filePath.c_str()];
  if ([[NSFileManager defaultManager] removeItemAtPath:path error:&error])
  {
    LOG(LINFO, ("Temporary bookmarks file is deleted:", filePath));
    [[NSFileManager defaultManager] removeItemAtPath:path.stringByDeletingLastPathComponent error:nil];
  }
  else
  {
    LOG(LWARNING, ("Failed to delete temporary bookmarks file:", filePath, error));
  }
}

@interface MWMBookmarksManager ()

@property(nonatomic, readonly) BookmarkManager & bm;

@property(nonatomic) NSHashTable<id<MWMBookmarksObserver>> * observers;
@property(nonatomic) BOOL areBookmarksLoaded;
@property(nonatomic) NSURL * shareCategoryURL;
@property(nonatomic) NSInteger lastSearchId;
@property(nonatomic) NSInteger lastSortId;

@end

@implementation MWMBookmarksManager

+ (instancetype)sharedManager
{
  static MWMBookmarksManager * manager;
  static dispatch_once_t onceToken;
  dispatch_once(&onceToken, ^{ manager = [[self alloc] initManager]; });
  return manager;
}

+ (NSArray<NSNumber *> *)predefinedColors
{
  NSMutableArray<NSNumber *> * result = [[NSMutableArray alloc] initWithCapacity:kml::kOrderedPredefinedColors.size()];
  for (auto const predefinedColor : kml::kOrderedPredefinedColors)
    if (predefinedColor != kml::PredefinedColor::None)
      [result addObject:@(convertPredefinedColor(predefinedColor))];
  return result;
}

+ (UIColor *)colorFromPredefinedColor:(MWMPredefinedColor)predefinedColor
{
  return UIColorFromCoreColor(kml::ColorFromPredefinedColor(convertPredefinedColor(predefinedColor)));
}

- (BookmarkManager &)bm
{
  return GetFramework().GetBookmarkManager();
}

- (void)addObserver:(id<MWMBookmarksObserver>)observer
{
  [self.observers addObject:observer];
}

- (void)removeObserver:(id<MWMBookmarksObserver>)observer
{
  [self.observers removeObject:observer];
}

- (instancetype)initManager
{
  self = [super init];
  if (self)
  {
    _observers = [NSHashTable<id<MWMBookmarksObserver>> weakObjectsHashTable];
    [self registerBookmarksObserver];
  }
  return self;
}

- (void)registerBookmarksObserver
{
  BookmarkManager::AsyncLoadingCallbacks bookmarkCallbacks;
  {
    __weak auto wSelf = self;
    bookmarkCallbacks.m_onStarted = [wSelf]() { wSelf.areBookmarksLoaded = NO; };
  }
  {
    __weak auto wSelf = self;
    bookmarkCallbacks.m_onFinished = [wSelf]()
    {
      __strong auto self = wSelf;
      if (!self)
        return;
      self.areBookmarksLoaded = YES;
      [self loopObservers:^(id<MWMBookmarksObserver> observer) {
        if ([observer respondsToSelector:@selector(onBookmarksLoadFinished)])
          [observer onBookmarksLoadFinished];
      }];
    };
  }
  {
    __weak auto wSelf = self;
    bookmarkCallbacks.m_onFileSuccess = [wSelf](std::string const & filePath, bool isTemporaryFile)
    {
      __strong __typeof(self) self = wSelf;
      [self loopObservers:^(id<MWMBookmarksObserver> observer) {
        if ([observer respondsToSelector:@selector(onBookmarksFileLoadSuccess)])
          [observer onBookmarksFileLoadSuccess];
      }];
      if (isTemporaryFile)
        DeleteTemporaryBookmarksFile(filePath);
    };
  }
  {
    __weak auto wSelf = self;
    bookmarkCallbacks.m_onFileError = [wSelf](std::string const & filePath, bool isTemporaryFile)
    {
      __strong __typeof(self) self = wSelf;
      [self loopObservers:^(id<MWMBookmarksObserver> observer) {
        if ([observer respondsToSelector:@selector(onBookmarksFileLoadError)])
          [observer onBookmarksFileLoadError];
      }];
      if (isTemporaryFile)
        DeleteTemporaryBookmarksFile(filePath);
    };
  }
  self.bm.SetAsyncLoadingCallbacks(std::move(bookmarkCallbacks));

  __weak auto wSelf = self;
  self.bm.SetBookmarksChangedCallback([wSelf]()
  {
    [wSelf loopObservers:^(id<MWMBookmarksObserver> observer) {
      if ([observer respondsToSelector:@selector(onBookmarksChanged)])
        [observer onBookmarksChanged];
    }];
  });
}

#pragma mark - Bookmarks loading

- (BOOL)areBookmarksLoaded
{
  return _areBookmarksLoaded;
}

- (void)loadBookmarks
{
  self.bm.LoadBookmarks();
}

- (void)loadBookmarkFile:(NSURL *)url
{
  self.bm.LoadBookmark(url.path.UTF8String, false /* isTemporaryFile */);
}

- (void)reloadCategoryAtFilePath:(NSString *)filePath
{
  self.bm.ReloadBookmark(filePath.UTF8String);
}

- (void)deleteCategoryAtFilePath:(NSString *)filePath
{
  auto const groupId = self.bm.GetCategoryByFileName(filePath.UTF8String);
  if (groupId != kml::kInvalidMarkGroupId)
    [self deleteCategory:groupId];
}

#pragma mark - Categories

- (BOOL)areAllCategoriesEmpty
{
  return self.bm.AreAllCategoriesEmpty();
}

- (BOOL)isCategoryEmpty:(MWMMarkGroupID)groupId
{
  return self.bm.HasBmCategory(groupId) && self.bm.IsCategoryEmpty(groupId);
}

- (void)prepareForSearch:(MWMMarkGroupID)groupId
{
  self.bm.PrepareForSearch(groupId);
}

- (NSString *)getCategoryName:(MWMMarkGroupID)groupId
{
  return @(self.bm.GetCategoryName(groupId).c_str());
}

- (uint64_t)getCategoryMarksCount:(MWMMarkGroupID)groupId
{
  return self.bm.GetUserMarkIds(groupId).size();
}

- (uint64_t)getCategoryTracksCount:(MWMMarkGroupID)groupId
{
  return self.bm.GetTrackIds(groupId).size();
}

- (uint64_t)getCategoryAreasCount:(MWMMarkGroupID)groupId
{
  return self.bm.GetAreaIds(groupId).size();
}

- (MWMBookmarkGroupAccessStatus)getCategoryAccessStatus:(MWMMarkGroupID)groupId
{
  switch (self.bm.GetCategoryData(groupId).m_accessRules)
  {
  case kml::AccessRules::Local: return MWMBookmarkGroupAccessStatusLocal;
  case kml::AccessRules::Public: return MWMBookmarkGroupAccessStatusPublic;
  case kml::AccessRules::DirectLink: return MWMBookmarkGroupAccessStatusPrivate;
  case kml::AccessRules::AuthorOnly: return MWMBookmarkGroupAccessStatusAuthorOnly;
  case kml::AccessRules::P2P:
  case kml::AccessRules::Paid:
  case kml::AccessRules::Count: return MWMBookmarkGroupAccessStatusOther;
  }
}

- (NSString *)getCategoryAnnotation:(MWMMarkGroupID)groupId
{
  return @(GetPreferredBookmarkStr(self.bm.GetCategoryData(groupId).m_annotation).c_str());
}

- (NSString *)getCategoryDescription:(MWMMarkGroupID)groupId
{
  return @(GetPreferredBookmarkStr(self.bm.GetCategoryData(groupId).m_description).c_str());
}

- (NSString *)getCategoryAuthorName:(MWMMarkGroupID)groupId
{
  return @(self.bm.GetCategoryData(groupId).m_authorName.c_str());
}

- (NSString *)getCategoryAuthorId:(MWMMarkGroupID)groupId
{
  return @(self.bm.GetCategoryData(groupId).m_authorId.c_str());
}

- (nullable NSURL *)getCategoryImageUrl:(MWMMarkGroupID)groupId
{
  NSString * urlString = @(self.bm.GetCategoryData(groupId).m_imageUrl.c_str());
  return [NSURL URLWithString:urlString];
}

- (BOOL)hasExtraInfo:(MWMMarkGroupID)groupId
{
  auto data = self.bm.GetCategoryData(groupId);
  return !data.m_description.empty() || !data.m_annotation.empty();
}

- (BOOL)isHtmlDescription:(MWMMarkGroupID)groupId
{
  auto const description = GetPreferredBookmarkStr(self.bm.GetCategoryData(groupId).m_description);
  return strings::IsHTML(description);
}

- (MWMMarkGroupID)createCategoryWithName:(NSString *)name
{
  auto groupId = self.bm.CreateBookmarkCategory(name.UTF8String);
  self.bm.SetLastEditedBmCategory(groupId);
  return groupId;
}

- (void)setCategory:(MWMMarkGroupID)groupId name:(NSString *)name
{
  self.bm.GetEditSession().SetCategoryName(groupId, name.UTF8String);
}

- (void)setCategory:(MWMMarkGroupID)groupId description:(NSString *)name
{
  self.bm.GetEditSession().SetCategoryDescription(groupId, name.UTF8String);
}

- (BOOL)isCategoryVisible:(MWMMarkGroupID)groupId
{
  return self.bm.IsVisible(groupId);
}

- (void)setCategory:(MWMMarkGroupID)groupId isVisible:(BOOL)isVisible
{
  self.bm.GetEditSession().SetIsVisible(groupId, isVisible);
}

- (void)setUserCategoriesVisible:(BOOL)isVisible
{
  self.bm.SetAllCategoriesVisibility(isVisible);
}

- (void)setCatalogCategoriesVisible:(BOOL)isVisible
{
  self.bm.SetAllCategoriesVisibility(isVisible);
}

- (void)setTrack:(MWMTrackID)trackId isVisible:(BOOL)isVisible
{
  GetFramework().SetTrackVisibility(trackId, isVisible);
}

- (void)setArea:(MWMAreaID)areaId isVisible:(BOOL)isVisible
{
  self.bm.GetEditSession().SetAreaVisibility(areaId, isVisible);
}

- (void)deleteCategory:(MWMMarkGroupID)groupId
{
  self.bm.GetEditSession().DeleteBmCategory(groupId, false /* move to the Trash */);
  [self loopObservers:^(id<MWMBookmarksObserver> observer) {
    if ([observer respondsToSelector:@selector(onBookmarksCategoryDeleted:)])
      [observer onBookmarksCategoryDeleted:groupId];
  }];
}

- (BOOL)checkCategoryName:(NSString *)name
{
  return !self.bm.IsUsedCategoryName(name.UTF8String);
}

- (BOOL)hasCategory:(MWMMarkGroupID)groupId
{
  return self.bm.HasBmCategory(groupId);
}

- (BOOL)hasBookmark:(MWMMarkID)bookmarkId
{
  return self.bm.HasBookmark(bookmarkId);
}

- (BOOL)hasTrack:(MWMTrackID)trackId
{
  return self.bm.HasTrack(trackId);
}

- (NSArray<NSNumber *> *)availableSortingTypes:(MWMMarkGroupID)groupId hasMyPosition:(BOOL)hasMyPosition
{
  auto const availableTypes = self.bm.GetAvailableSortingTypes(groupId, hasMyPosition);
  NSMutableArray * result = [NSMutableArray array];
  for (auto const & sortingType : availableTypes)
    [result addObject:[NSNumber numberWithInteger:convertSortingType(sortingType)]];
  return [result copy];
}

- (void)sortBookmarks:(MWMMarkGroupID)groupId
          sortingType:(MWMBookmarksSortingType)sortingType
             location:(CLLocation *)location
           completion:(SortBookmarksCompletionBlock)completion
{
  self.bm.SetLastSortingType(groupId, convertSortingTypeToCore(sortingType));
  m2::PointD myPosition = m2::PointD::Zero();

  if (sortingType == MWMBookmarksSortingTypeByDistance)
  {
    if (!location)
    {
      completion(nil);
      return;
    }
    myPosition = mercator::FromLatLon(location.coordinate.latitude, location.coordinate.longitude);
  }

  auto const sortId = ++self.lastSortId;
  __weak auto weakSelf = self;

  BookmarkManager::SortParams sortParams;
  sortParams.m_groupId = groupId;
  sortParams.m_sortingType = convertSortingTypeToCore(sortingType);
  sortParams.m_hasMyPosition = location != nil;
  sortParams.m_myPosition = myPosition;
  sortParams.m_onResults =
      [weakSelf, sortId, groupId, completion](BookmarkManager::SortedBlocksCollection && sortedBlocks,
                                              BookmarkManager::SortParams::Status status)
  {
    __strong auto self = weakSelf;
    if (!self || sortId != self.lastSortId)
      return;

    switch (status)
    {
    case BookmarkManager::SortParams::Status::Completed:
    {
      NSMutableArray * result = [NSMutableArray array];
      auto const languageNorm = GetMapLanguageNorm();
      for (auto const & sortedBlock : sortedBlocks)
      {
        NSMutableArray * bookmarks = nil;
        if (sortedBlock.m_markIds.size() > 0)
        {
          bookmarks = [NSMutableArray array];
          for (auto const & markId : sortedBlock.m_markIds)
            [bookmarks addObject:[[MWMBookmark alloc] initWithMarkId:markId bookmarkData:self.bm.GetBookmark(markId)]];
        }
        NSMutableArray * tracks = nil;
        if (sortedBlock.m_trackIds.size() > 0)
        {
          tracks = [NSMutableArray array];
          for (auto const & trackId : sortedBlock.m_trackIds)
            [tracks addObject:[[MWMTrack alloc] initWithTrackId:trackId trackData:self.bm.GetTrack(trackId)]];
        }
        NSMutableArray * areas = nil;
        if (sortedBlock.m_areaIds.size() > 0)
        {
          areas = [NSMutableArray array];
          for (auto const & areaId : sortedBlock.m_areaIds)
            [areas addObject:MakeAreaSnapshot(*self.bm.GetArea(areaId), groupId, languageNorm)];
        }
        [result addObject:[[MWMBookmarksSection alloc] initWithTitle:@(sortedBlock.m_blockName.c_str())
                                                           bookmarks:bookmarks
                                                              tracks:tracks
                                                               areas:areas]];
      }
      completion([result copy]);
      break;
    }
    case BookmarkManager::SortParams::Status::Cancelled: completion(nil); break;
    }
  };

  self.bm.GetSortedCategory(sortParams);
}

- (BOOL)hasLastSortingType:(MWMMarkGroupID)groupId
{
  BookmarkManager::SortingType st;
  return self.bm.GetLastSortingType(groupId, st);
}

- (MWMBookmarksSortingType)lastSortingType:(MWMMarkGroupID)groupId
{
  BookmarkManager::SortingType st;
  self.bm.GetLastSortingType(groupId, st);
  return convertSortingType(st);
}

- (void)resetLastSortingType:(MWMMarkGroupID)groupId
{
  self.bm.ResetLastSortingType(groupId);
}

#pragma mark - Bookmarks

- (NSArray<MWMCarPlayBookmarkObject *> *)bookmarksForCategory:(MWMMarkGroupID)categoryId limit:(NSInteger)limit
{
  CHECK_GREATER_OR_EQUAL(limit, 0, ());
  // A CarPlay list may outlive the category it was built for.
  if (!self.bm.HasBmCategory(categoryId))
    return @[];

  NSMutableArray<MWMCarPlayBookmarkObject *> * result = [NSMutableArray array];
  auto const & bookmarkIds = self.bm.GetUserMarkIds(categoryId);
  for (auto bookmarkId : bookmarkIds)
  {
    // Address lookup is expensive; rows CarPlay cannot display need no snapshot.
    if (result.count == static_cast<NSUInteger>(limit))
      break;
    MWMCarPlayBookmarkObject * bookmark = [[MWMCarPlayBookmarkObject alloc] initWithBookmarkId:bookmarkId];
    CHECK(bookmark, ("A loaded category contains a missing bookmark", categoryId, bookmarkId));
    [result addObject:bookmark];
  }
  return [result copy];
}

- (MWMMarkIDCollection)bookmarkIdsForCategory:(MWMMarkGroupID)categoryId
{
  auto const & bookmarkIds = self.bm.GetUserMarkIds(categoryId);
  NSMutableArray<NSNumber *> * collection = [[NSMutableArray alloc] initWithCapacity:bookmarkIds.size()];
  for (auto bookmarkId : bookmarkIds)
    [collection addObject:@(bookmarkId)];
  return [collection copy];
}

- (void)notifyDeletedBookmarks:(MWMMarkIDCollection)bookmarkIds
                        tracks:(MWMTrackIDCollection)trackIds
                         areas:(MWMAreaIDCollection)areaIds
{
  BOOL const hasBookmarks = bookmarkIds.count > 0;
  BOOL const hasTracks = trackIds.count > 0;
  // Report every requested id, including ones Core no longer has: subscribers such as EditBookmarkViewController
  // wait for their own id to come back to dismiss, and must not be left hanging on an already-deleted id.
  [self loopObservers:^(id<MWMBookmarksObserver> observer) {
    if (hasBookmarks && [observer respondsToSelector:@selector(onBookmarksDeleted:)])
      [observer onBookmarksDeleted:bookmarkIds];

    if (hasTracks && [observer respondsToSelector:@selector(onTracksDeleted:)])
      [observer onTracksDeleted:trackIds];

    if (areaIds.count > 0 && [observer respondsToSelector:@selector(onAreasDeleted:)])
      [observer onAreasDeleted:areaIds];
  }];
}

- (NSArray<MWMBookmarkGroup *> *)waypointCategories
{
  NSMutableArray<MWMBookmarkGroup *> * result = [NSMutableArray array];
  if (!self.areBookmarksLoaded)
    return result;

  auto & bm = self.bm;
  for (auto const id : bm.GetUnsortedBmGroupsIdList())
    if (IsWaypointCategory(bm.GetCategoryData(id)))
      [result addObject:[self categoryWithId:id]];
  return result;
}

- (NSDictionary<NSString *, NSString *> *)waypointPropertiesForBookmarkId:(MWMMarkID)bookmarkId
{
  if (!self.bm.HasBookmark(bookmarkId))
    return @{};

  auto const & values = self.bm.GetBookmark(bookmarkId)->GetData().m_properties;
  NSMutableDictionary<NSString *, NSString *> * result = [NSMutableDictionary dictionary];
  if (auto const kind = values.find(kWaypointKind); kind != values.end())
  {
    result[@"kind"] = @(kind->second.c_str());
    if (auto const rating = values.find(kWaypointDifficulty);
        rating != values.end() && CanRateWaypoint(kind->second) && IsWaypointDifficulty(rating->second))
      result[@"difficulty"] = @(rating->second.c_str());
    uint32_t cm;
    if (auto const depth = values.find(kWaypointDepth);
        kind->second == "ford" && depth != values.end() && strings::to_uint(depth->second, cm) && cm <= 999)
    {
      result[@"depthCM"] = @(cm).stringValue;
      uint64_t timestamp;
      if (auto const date = values.find(kWaypointDepthObservedAt);
          date != values.end() && strings::to_uint(date->second, timestamp))
        result[@"depthObservedAt"] = @(timestamp).stringValue;
    }
  }
  if (auto const altitude = values.find(kWaypointAltitude); altitude != values.end())
    result[@"altitude"] = @(altitude->second.c_str());
  return result;
}

- (nullable NSString *)routeOriginForTrack:(MWMTrackID)trackId
{
  auto const * track = self.bm.GetTrack(trackId);
  if (!track)
    return nil;
  auto const & properties = track->GetData().m_properties;
  auto const found = properties.find(kRouteOrigin);
  if (found == properties.end())
    return nil;
  // LoadImportedGpx generates a local alphanumeric token. The editor generates an NSUUID.
  auto const & token = found->second;
  if (token.size() == 32 && token.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyz") == std::string::npos)
    return @(token.c_str());
  if (token.size() == 36)
    return [[NSUUID alloc] initWithUUIDString:@(token.c_str())].UUIDString;
  return nil;
}

- (nullable NSNumber *)visibleTrackIdForRouteOrigin:(NSString *)origin
{
  if (!self.areBookmarksLoaded || !origin.length)
    return nil;
  auto & bm = self.bm;
  NSNumber * result = nil;
  for (auto const group : bm.GetUnsortedBmGroupsIdList())
  {
    for (auto const trackId : bm.GetTrackIds(group))
    {
      if (![origin isEqualToString:[self routeOriginForTrack:trackId]])
        continue;
      // Duplicate imports can share an origin, even if one is hidden. Never pick the first match.
      if (result || !bm.IsVisible(group) || !bm.GetTrack(trackId)->IsVisible())
        return nil;
      result = @(trackId);
    }
  }
  return result;
}

- (NSDictionary<NSString *, NSArray<NSNumber *> *> *)routePointIdsForTrack:(MWMTrackID)trackId
{
  auto & bm = self.bm;
  if (!self.areBookmarksLoaded || !bm.HasTrack(trackId))
    return @{};
  auto const * track = bm.GetTrack(trackId);
  auto const group = track->GetGroupId();
  if (!bm.HasBmCategory(group) || IsWaypointCategory(bm.GetCategoryData(group)))
    return @{};

  auto const & source = track->GetData();
  auto const & tracks = bm.GetTrackIds(group);
  auto const owner = source.m_properties.find(kRouteOrigin);
  bool const single = tracks.size() == 1 && tracks.count(trackId) == 1;
  // Tracks moved into a common collection retain their GPX token. A shared or
  // duplicate token never authorizes bulk deletion or sharing of those points.
  bool uniqueOrigin = [self routeOriginForTrack:trackId] != nil;
  if (uniqueOrigin && !single)
  {
    for (auto const otherId : tracks)
    {
      if (otherId == trackId)
        continue;
      auto const & properties = bm.GetTrack(otherId)->GetData().m_properties;
      if (auto const other = properties.find(kRouteOrigin);
          other != properties.end() && other->second == owner->second)
      {
        uniqueOrigin = false;
        break;
      }
    }
  }
  NSMutableArray<NSNumber *> * owned = [NSMutableArray array];
  NSMutableArray<NSNumber *> * unbound = [NSMutableArray array];
  for (auto id : bm.GetUserMarkIds(group))
  {
    auto const & point = bm.GetBookmark(id)->GetData();
    // Never include personal captures, even if moved from the dedicated waypoint collection.
    if (point.m_properties.contains(kWaypointAltitude) || point.m_timestamp != kml::Timestamp{} ||
        !point.m_featureTypes.empty() || !point.m_boundTracks.empty())
      continue;

    if (auto const origin = point.m_properties.find(kRouteOrigin); origin != point.m_properties.end())
    {
      if (uniqueOrigin && owner->second == origin->second)
        [owned addObject:@(id)];
      continue;
    }
    // Legacy GPX waypoints have no binding. Do not infer ownership from KML local
    // IDs, which can collide when tracks are moved between collections.
    if (single && owner == source.m_properties.end() &&
        (point.m_properties.empty() || point.m_properties.contains(kLegacyUnbound)))
      [unbound addObject:@(id)];
  }
  return @{@"owned" : owned, @"unbound" : unbound};
}

- (nullable NSNumber *)saveWaypointAtLocation:(CLLocation *)location
                                       title:(NSString *)title
                                categoryName:(NSString *)categoryName
{
  return [self saveWaypointAtLocation:location title:title categoryName:categoryName kind:@"" note:@""];
}

- (nullable NSNumber *)saveWaypointAtLocation:(CLLocation *)location
                                       title:(NSString *)title
                                categoryName:(NSString *)categoryName
                                        kind:(NSString *)kind
                                        note:(NSString *)note
{
  return [self saveWaypointAtLocation:location title:title categoryName:categoryName kind:kind note:note
                           difficulty:nil depthCM:nil];
}

- (nullable NSNumber *)saveWaypointAtLocation:(CLLocation *)location
                                       title:(NSString *)title
                                categoryName:(NSString *)categoryName
                                        kind:(NSString *)kind
                                        note:(NSString *)note
                                  difficulty:(nullable NSString *)difficulty
                                     depthCM:(nullable NSNumber *)depthCM
{
  if (!self.areBookmarksLoaded || !CLLocationCoordinate2DIsValid(location.coordinate) || !title.length ||
      !categoryName.length || !AreValidObservations(kind.UTF8String, difficulty, depthCM))
    return nil;

  // Never add a point to the last selected (possibly imported) route. The collection marker
  // survives both a language change and the user renaming the collection.
  auto & bm = self.bm;
  auto groupId = kml::kInvalidMarkGroupId;
  for (auto const id : bm.GetUnsortedBmGroupsIdList())
  {
    if (IsWaypointCategory(bm.GetCategoryData(id)))
    {
      groupId = id;
      break;
    }
  }

  auto edit = bm.GetEditSession();
  if (groupId == kml::kInvalidMarkGroupId)
  {
    std::string const baseName = categoryName.UTF8String;
    std::string name = baseName;
    for (size_t suffix = 2; bm.IsUsedCategoryName(name); ++suffix)
      name = baseName + " " + std::to_string(suffix);
    kml::CategoryData category;
    kml::SetDefaultStr(category.m_name, name);
    category.m_accessRules = kml::AccessRules::Local;
    category.m_properties[kWaypointRole] = kWaypoints;
    groupId = bm.CreateBookmarkCategory(std::move(category));
  }

  kml::BookmarkData point;
  kml::SetDefaultStr(point.m_name, title.UTF8String);
  if (note.length > 0)
    kml::SetDefaultStr(point.m_description, note.UTF8String);
  SetWaypointKind(point, kind.UTF8String);
  SetWaypointObservations(point, kind.UTF8String, difficulty, depthCM, true);
  if (location.verticalAccuracy >= 0 && location.verticalAccuracy <= 30 && std::isfinite(location.altitude))
    point.m_properties[kWaypointAltitude] = std::to_string(location.altitude);

  point.m_point = mercator::FromLatLon(location.coordinate.latitude, location.coordinate.longitude);
  point.m_timestamp = kml::TimestampClock::from_time_t(static_cast<time_t>(location.timestamp.timeIntervalSince1970));

  // The grouped CreateBookmark overload can restore a pending Place Page deletion instead.
  // Attach explicitly so this action neither consumes that undo nor changes the default category.
  auto const markId = edit.CreateBookmark(std::move(point))->GetId();
  edit.AttachBookmark(markId, groupId);
  edit.SetIsVisible(groupId, true);
  return @(markId);
}

- (BOOL)updateWaypoint:(MWMMarkID)bookmarkId
                 title:(NSString *)title
                  kind:(NSString *)kind
                  note:(NSString *)note
{
  return [self updateWaypoint:bookmarkId title:title kind:kind note:note difficulty:nil depthCM:nil
          replaceObservations:NO allowImported:NO];
}

- (BOOL)updateWaypoint:(MWMMarkID)bookmarkId
                 title:(NSString *)title
                  kind:(NSString *)kind
                  note:(NSString *)note
            difficulty:(nullable NSString *)difficulty
               depthCM:(nullable NSNumber *)depthCM
{
  return [self updateWaypoint:bookmarkId title:title kind:kind note:note difficulty:difficulty depthCM:depthCM
          replaceObservations:YES allowImported:NO];
}

- (BOOL)canEditTrailPoint:(MWMMarkID)bookmarkId
{
  return self.areBookmarksLoaded && GetTrailPointAccess(self.bm, bookmarkId) != TrailPointAccess::None;
}

- (BOOL)deleteTrailPoint:(MWMMarkID)bookmarkId
{
  if (![self canEditTrailPoint:bookmarkId])
    return NO;
  [self deleteBookmark:bookmarkId];
  return !self.bm.HasBookmark(bookmarkId);
}

- (BOOL)updateTrailPoint:(MWMMarkID)bookmarkId
                   title:(NSString *)title
                    kind:(NSString *)kind
                    note:(NSString *)note
              difficulty:(nullable NSString *)difficulty
                 depthCM:(nullable NSNumber *)depthCM
{
  return [self updateWaypoint:bookmarkId title:title kind:kind note:note difficulty:difficulty depthCM:depthCM
          replaceObservations:YES allowImported:YES];
}

- (BOOL)updateWaypoint:(MWMMarkID)bookmarkId
                 title:(NSString *)title
                  kind:(NSString *)kind
                  note:(NSString *)note
            difficulty:(nullable NSString *)difficulty
               depthCM:(nullable NSNumber *)depthCM
   replaceObservations:(BOOL)replace
         allowImported:(BOOL)allowImported
{
  if (!self.areBookmarksLoaded || !title.length || !kind.length ||
      !AreValidObservations(kind.UTF8String, difficulty, depthCM))
    return NO;

  auto & bm = self.bm;
  auto const access = GetTrailPointAccess(bm, bookmarkId);
  if (access == TrailPointAccess::None || (!allowImported && access != TrailPointAccess::Personal))
    return NO;

  auto edit = bm.GetEditSession();
  auto * bookmark = edit.GetBookmarkForEdit(bookmarkId);
  if (!bookmark)
    return NO;
  auto data = bookmark->GetData();
  auto & properties = data.m_properties;
  if (access == TrailPointAccess::Imported)
  {
    // Preserve the source's custom icon, color, bindings and original GPX ownership.
    // A previously unbound point must still require review after adding observations.
    if (properties.empty() && data.m_boundTracks.empty() && data.m_timestamp == kml::Timestamp{} &&
        data.m_featureTypes.empty())
      properties[kLegacyUnbound] = "1";
    properties[kWaypointKind] = kind.UTF8String;
  }
  else if (auto const old = properties.find(kWaypointKind); old == properties.end() || old->second != kind.UTF8String)
    SetWaypointKind(data, kind.UTF8String);
  SetWaypointObservations(data, kind.UTF8String, difficulty, depthCM, replace);
  bookmark->SetData(data);
  bookmark->SetDescription(note.UTF8String);
  if (title.UTF8String != bookmark->GetPreferredName())
    bookmark->SetCustomName(title.UTF8String);
  return YES;
}

- (void)deleteBookmark:(MWMMarkID)bookmarkId
{
  auto & bm = self.bm;
  if (bm.HasBookmark(bookmarkId))
    bm.GetEditSession().DeleteBookmark(bookmarkId);

  [self notifyDeletedBookmarks:@[@(bookmarkId)] tracks:@[] areas:@[]];
}

- (void)deleteTrack:(MWMTrackID)trackId
{
  auto & bm = self.bm;
  if (bm.HasTrack(trackId))
    bm.GetEditSession().DeleteTrack(trackId);

  [self notifyDeletedBookmarks:@[] tracks:@[@(trackId)] areas:@[]];
}

- (void)deleteBookmarks:(MWMMarkIDCollection)bookmarkIds
                 tracks:(MWMTrackIDCollection)trackIds
                  areas:(MWMAreaIDCollection)areaIds
{
  if (bookmarkIds.count == 0 && trackIds.count == 0 && areaIds.count == 0)
    return;

  auto const marks = convertIdsToCore<kml::MarkIdCollection>(bookmarkIds);
  auto const tracks = convertIdsToCore<kml::TrackIdCollection>(trackIds);
  auto const areas = convertIdsToCore<kml::AreaIdCollection>(areaIds);
  GetFramework().DeleteBookmarksAndTracks(marks, tracks, areas);
  [self notifyDeletedBookmarks:bookmarkIds tracks:trackIds areas:areaIds];
}

- (void)moveBookmarks:(MWMMarkIDCollection)bookmarkIds
               tracks:(MWMTrackIDCollection)trackIds
                areas:(MWMAreaIDCollection)areaIds
            toGroupId:(MWMMarkGroupID)groupId
{
  if (bookmarkIds.count == 0 && trackIds.count == 0 && areaIds.count == 0)
    return;

  auto const marks = convertIdsToCore<kml::MarkIdCollection>(bookmarkIds);
  auto const tracks = convertIdsToCore<kml::TrackIdCollection>(trackIds);
  auto const areas = convertIdsToCore<kml::AreaIdCollection>(areaIds);
  self.bm.GetEditSession().MoveBookmarksAndTracks(marks, tracks, areas, groupId);
}

- (void)setColor:(UIColor *)color
    forBookmarks:(MWMMarkIDCollection)bookmarkIds
          tracks:(MWMTrackIDCollection)trackIds
           areas:(MWMAreaIDCollection)areaIds
{
  if (bookmarkIds.count == 0 && trackIds.count == 0 && areaIds.count == 0)
    return;

  auto const marks = convertIdsToCore<kml::MarkIdCollection>(bookmarkIds);
  auto const tracks = convertIdsToCore<kml::TrackIdCollection>(trackIds);
  auto const areas = convertIdsToCore<kml::AreaIdCollection>(areaIds);
  self.bm.GetEditSession().SetBookmarksAndTracksColor(marks, tracks, areas,
                                                      [MWMBookmarksManager getColorFromUIColor:color]);
}

- (MWMBookmark *)bookmarkWithId:(MWMMarkID)bookmarkId
{
  return [[MWMBookmark alloc] initWithMarkId:bookmarkId bookmarkData:self.bm.GetBookmark(bookmarkId)];
}

- (MWMTrack *)trackWithId:(MWMTrackID)trackId
{
  return [[MWMTrack alloc] initWithTrackId:trackId trackData:self.bm.GetTrack(trackId)];
}

- (MWMBookmarkGroup *)categoryForBookmarkId:(MWMMarkID)bookmarkId
{
  auto const groupId = self.bm.GetBookmark(bookmarkId)->GetGroupId();
  return [self categoryWithId:groupId];
}

- (MWMBookmarkGroup *)categoryForTrackId:(MWMTrackID)trackId
{
  auto const groupId = self.bm.GetTrack(trackId)->GetGroupId();
  return [self categoryWithId:groupId];
}

- (NSString *)descriptionForBookmarkId:(MWMMarkID)bookmarkId
{
  auto const description = self.bm.GetBookmark(bookmarkId)->GetDescription();
  return [NSString stringWithUTF8String:description.c_str()];
}

- (NSString *)descriptionForTrackId:(MWMTrackID)trackId
{
  auto const description = self.bm.GetTrack(trackId)->GetDescription();
  return [NSString stringWithUTF8String:description.c_str()];
}

- (NSArray<MWMBookmark *> *)bookmarksForGroup:(MWMMarkGroupID)groupId
{
  auto const & bookmarkIds = self.bm.GetUserMarkIds(groupId);
  NSMutableArray * result = [NSMutableArray array];
  for (auto bookmarkId : bookmarkIds)
    [result addObject:[[MWMBookmark alloc] initWithMarkId:bookmarkId bookmarkData:self.bm.GetBookmark(bookmarkId)]];
  return [result copy];
}

- (void)searchBookmarksGroup:(MWMMarkGroupID)groupId
                        text:(NSString *)text
                  completion:(SearchBookmarksCompletionBlock)completion
{
  auto const searchId = ++self.lastSearchId;
  __weak auto weakSelf = self;

  using search::BookmarksSearchParams;
  BookmarksSearchParams params{
      text.UTF8String, groupId,
      // m_onResults
      [weakSelf, searchId, completion](BookmarksSearchParams::Results results, BookmarksSearchParams::Status status)
  {
    __strong auto self = weakSelf;
    if (!self || searchId != self.lastSearchId)
      return;

    self.bm.FilterInvalidBookmarks(results);

    NSMutableArray * result = [NSMutableArray array];
    for (auto bookmarkId : results)
      [result addObject:[[MWMBookmark alloc] initWithMarkId:bookmarkId bookmarkData:self.bm.GetBookmark(bookmarkId)]];

    completion(result);
  }};

  GetFramework().GetSearchAPI().SearchInBookmarks(std::move(params));
}

#pragma mark - Tracks

- (MWMTrackIDCollection)trackIdsForCategory:(MWMMarkGroupID)categoryId
{
  auto const & trackIds = self.bm.GetTrackIds(categoryId);
  NSMutableArray<NSNumber *> * collection = [[NSMutableArray alloc] initWithCapacity:trackIds.size()];

  for (auto trackId : trackIds)
    [collection addObject:@(trackId)];
  return collection;
}

- (NSArray<MWMTrack *> *)tracksForGroup:(MWMMarkGroupID)groupId
{
  auto const & trackIds = self.bm.GetTrackIds(groupId);
  NSMutableArray * result = [[NSMutableArray alloc] initWithCapacity:trackIds.size()];

  for (auto trackId : trackIds)
    [result addObject:[[MWMTrack alloc] initWithTrackId:trackId trackData:self.bm.GetTrack(trackId)]];
  return result;
}

#pragma mark - Areas

- (MWMArea *)areaWithId:(MWMAreaID)areaId
{
  auto const & bm = self.bm;
  auto const * area = bm.GetArea(areaId);
  return area ? MakeAreaSnapshot(*area, bm.GetAreaGroupId(areaId), GetMapLanguageNorm()) : nil;
}

- (BOOL)updateArea:(MWMAreaID)areaId
           groupId:(MWMMarkGroupID)groupId
              name:(NSString *)name
             notes:(NSString *)notes
             color:(UIColor *)color
           visible:(BOOL)visible
{
  auto & bm = self.bm;
  auto const * area = bm.GetArea(areaId);
  if (!area || !bm.HasBmCategory(groupId))
    return NO;

  auto const currentGroupId = bm.GetAreaGroupId(areaId);
  bool const moveArea = groupId != currentGroupId;
  std::string const newName = name.UTF8String;
  std::string const newNotes = notes.UTF8String;
  bool const changeName = newName != GetPreferredBookmarkStr(area->m_name);
  bool const changeNotes = newNotes != GetPreferredBookmarkStr(area->m_description);
  auto const newColor = [MWMBookmarksManager getColorFromUIColor:color];
  auto const rgb = dp::Color(newColor.GetRed(), newColor.GetGreen(), newColor.GetBlue());
  bool const changeColor = rgb != GetAreaColor(area->m_style);
  bool const changeVisibility = visible != area->m_visible;
  if (!moveArea && !changeName && !changeNotes && !changeColor && !changeVisibility)
    return NO;

  auto edit = bm.GetEditSession();
  if (moveArea)
    edit.MoveBookmarksAndTracks({}, {}, {areaId}, groupId);

  if (changeName || changeNotes || changeColor)
    edit.SetAreaParams(areaId, changeName ? std::optional(newName) : std::nullopt,
                       changeNotes ? std::optional(newNotes) : std::nullopt, rgb);
  if (changeVisibility)
    edit.SetAreaVisibility(areaId, visible);

  return YES;
}

- (NSArray<MWMArea *> *)areasForGroup:(MWMMarkGroupID)groupId
{
  auto const & bm = self.bm;
  auto const & areaIds = bm.GetAreaIds(groupId);
  NSMutableArray<MWMArea *> * result = [NSMutableArray arrayWithCapacity:areaIds.size()];
  auto const languageNorm = GetMapLanguageNorm();
  for (auto areaId : areaIds)
    [result addObject:MakeAreaSnapshot(*bm.GetArea(areaId), groupId, languageNorm)];
  return [result copy];
}

#pragma mark - Category sharing

- (void)shareCategory:(MWMMarkGroupID)groupId
             fileType:(MWMFileType)fileType
           completion:(SharingResultCompletionHandler)completion
{
  self.bm.PrepareFileForSharing({groupId}, [self, completion](auto sharingResult)
  { [self handleSharingResult:sharingResult completion:completion]; }, convertFileTypeToCore(fileType));
}

- (void)shareAllCategoriesWithCompletion:(SharingResultCompletionHandler)completion
{
  self.bm.PrepareAllFilesForSharing([self, completion](auto sharingResult)
  { [self handleSharingResult:sharingResult completion:completion]; });
}

- (void)shareTrack:(MWMTrackID)trackId
          fileType:(MWMFileType)fileType
        completion:(SharingResultCompletionHandler)completion
{
  self.bm.PrepareTrackFileForSharing(trackId, [self, completion](auto sharingResult)
  { [self handleSharingResult:sharingResult completion:completion]; }, convertFileTypeToCore(fileType));
}

- (void)exportGPXForTrack:(MWMTrackID)trackId
                 pointIds:(MWMMarkIDCollection)pointIds
               completion:(void (^)(NSURL * _Nullable file))completion
{
  auto & bm = self.bm;
  if (!self.areBookmarksLoaded || !bm.HasTrack(trackId))
  {
    completion(nil);
    return;
  }

  // Snapshot just the selected objects on the core thread. Category exports can expose
  // unrelated tracks, descriptions and personal waypoints from the same collection.
  auto const ids = [self routePointIdsForTrack:trackId];
  auto const allowed = [NSMutableSet setWithArray:ids[@"owned"] ?: @[]];
  [allowed addObjectsFromArray:ids[@"unbound"] ?: @[]];
  auto const * track = bm.GetTrack(trackId);
  auto const data = std::make_shared<kml::FileData>();
  auto const name = track->GetName();
  kml::SetDefaultStr(data->m_categoryData.m_name, name);
  data->m_tracksData.push_back(track->GetData());
  for (NSNumber * pointId in pointIds)
  {
    if (![allowed containsObject:pointId])
    {
      completion(nil);
      return;
    }
    [allowed removeObject:pointId];
    data->m_bookmarksData.push_back(bm.GetBookmark(pointId.unsignedLongLongValue)->GetData());
  }

  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    NSFileManager * files = NSFileManager.defaultManager;
    NSURL * folder = [files.temporaryDirectory URLByAppendingPathComponent:NSUUID.UUID.UUIDString isDirectory:YES];
    auto filename = TruncateToValidFileName(RemoveInvalidSymbols(name));
    if (filename.empty() || filename.front() == '.')
      filename = "DirtRoam";
    filename += ".gpx";
    NSURL * file = [folder URLByAppendingPathComponent:@(filename.c_str()) isDirectory:NO];
    BOOL const created = [files createDirectoryAtURL:folder withIntermediateDirectories:NO attributes:nil error:nil];
    BOOL const saved = created && SaveKmlFileSafe(*data, file.path.UTF8String, FileType::Gpx);
    if (created && !saved)
      [files removeItemAtURL:folder error:nil];
    dispatch_async(dispatch_get_main_queue(), ^{ completion(saved ? file : nil); });
  });
}

- (void)handleSharingResult:(BookmarkManager::SharingResult)sharingResult
                 completion:(SharingResultCompletionHandler)completion
{
  NSURL * urlToALocalFile = nil;
  MWMBookmarksShareStatus status;
  switch (sharingResult.m_code)
  {
  case BookmarkManager::SharingResult::Code::Success:
  {
    urlToALocalFile = [NSURL fileURLWithPath:@(sharingResult.m_sharingPath.c_str()) isDirectory:NO];
    ASSERT(urlToALocalFile, ("Invalid share category URL"));
    self.shareCategoryURL = urlToALocalFile;
    status = MWMBookmarksShareStatusSuccess;
    break;
  }
  case BookmarkManager::SharingResult::Code::EmptyCategory: status = MWMBookmarksShareStatusEmptyCategory; break;
  case BookmarkManager::SharingResult::Code::ArchiveError: status = MWMBookmarksShareStatusArchiveError; break;
  case BookmarkManager::SharingResult::Code::FileError: status = MWMBookmarksShareStatusFileError; break;
  }
  completion(status, urlToALocalFile);
}

- (void)finishSharing
{
  if (!self.shareCategoryURL)
    return;

  base::DeleteFileX(self.shareCategoryURL.path.UTF8String);
  self.shareCategoryURL = nil;
}

#pragma mark - Notifications

- (void)setNotificationsEnabled:(BOOL)enabled
{
  self.bm.SetNotificationsEnabled(enabled);
}

- (BOOL)areNotificationsEnabled
{
  return self.bm.AreNotificationsEnabled();
}

#pragma mark - Catalog

- (NSArray<MWMBookmarkGroup *> *)sortedUserCategories
{
  auto const & list = self.bm.GetSortedBmGroupIdList();
  NSMutableArray<MWMBookmarkGroup *> * result = [[NSMutableArray alloc] initWithCapacity:list.size()];

  for (auto const & groupId : list)
    [result addObject:[self categoryWithId:groupId]];
  return result;
}

- (MWMBookmarkGroup *)categoryWithId:(MWMMarkGroupID)groupId
{
  return [[MWMBookmarkGroup alloc] initWithCategoryId:groupId bookmarksManager:self];
}

- (size_t)userCategoriesCount
{
  return self.bm.GetBmGroupsCount();
}

- (void)updateBookmark:(MWMMarkID)bookmarkId
            setGroupId:(MWMMarkGroupID)groupId
                 title:(NSString *)title
                 color:(UIColor *)color
           description:(NSString *)description
{
  ASSERT_NOT_EQUAL(groupId, kml::kInvalidMarkGroupId, ());
  auto const currentGroupId = self.bm.GetBookmark(bookmarkId)->GetGroupId();
  auto editSession = self.bm.GetEditSession();
  if (currentGroupId != groupId)
    editSession.MoveBookmark(bookmarkId, currentGroupId, groupId);

  auto bookmark = editSession.GetBookmarkForEdit(bookmarkId);
  ASSERT(bookmark, ("Invalid bookmark id:", bookmarkId));

  auto const newColor = [MWMBookmarksManager getColorFromUIColor:color];
  if (newColor != bookmark->GetColorForRendering())
    self.bm.SetLastEditedBmColor(kml::MakeCustomBookmarkColorData(newColor));

  bookmark->SetColor(newColor);
  bookmark->SetDescription(description.UTF8String);
  if (title.UTF8String != bookmark->GetPreferredName())
    bookmark->SetCustomName(title.UTF8String);
}

- (void)setCategory:(MWMMarkGroupID)groupId bookmarksColor:(UIColor *)color
{
  auto editSession = self.bm.GetEditSession();
  // SetCategoryBookmarksColor(dp::Color) also updates the last-edited color.
  editSession.SetCategoryBookmarksColor(groupId, [MWMBookmarksManager getColorFromUIColor:color]);
}

- (void)setCategory:(MWMMarkGroupID)groupId tracksColor:(UIColor *)color
{
  auto editSession = self.bm.GetEditSession();
  editSession.SetCategoryTracksColor(groupId, [MWMBookmarksManager getColorFromUIColor:color]);
}

- (void)updateTrack:(MWMTrackID)trackId
         setGroupId:(MWMMarkGroupID)groupId
              color:(UIColor *)color
              title:(NSString *)title
        description:(NSString *)description
{
  ASSERT_NOT_EQUAL(groupId, kml::kInvalidMarkGroupId, ());
  auto const currentGroupId = self.bm.GetTrack(trackId)->GetGroupId();
  auto editSession = self.bm.GetEditSession();
  if (currentGroupId != groupId)
    editSession.MoveTrack(trackId, currentGroupId, groupId);

  auto track = editSession.GetTrackForEdit(trackId);
  ASSERT(track, ("Invalid track id:", trackId));

  auto const currentColor = track->GetColor(0);
  auto const newColor = [MWMBookmarksManager getColorFromUIColor:color];

  if (newColor != currentColor)
    track->SetColor(newColor);

  track->SetName(title.UTF8String);
  track->SetDescription(description.UTF8String);
}

- (BOOL)hasRecentlyDeletedBookmark
{
  return self.bm.HasRecentlyDeletedBookmark();
}

- (void)setCategory:(MWMMarkGroupID)groupId authorType:(MWMBookmarkGroupAuthorType)author
{
  switch (author)
  {
  case MWMBookmarkGroupAuthorTypeLocal:
    self.bm.GetEditSession().SetCategoryCustomProperty(groupId, @"author_type".UTF8String, @"local".UTF8String);
    break;
  case MWMBookmarkGroupAuthorTypeTraveler:
    self.bm.GetEditSession().SetCategoryCustomProperty(groupId, @"author_type".UTF8String, @"tourist".UTF8String);
  }
}

// MARK: - RecentlyDeletedCategoriesManager
- (uint64_t)recentlyDeletedCategoriesCount
{
  return self.bm.GetRecentlyDeletedCategoriesCount();
}

- (NSArray<RecentlyDeletedCategory *> *)getRecentlyDeletedCategories
{
  auto const categoriesCollection = self.bm.GetRecentlyDeletedCategories();
  NSMutableArray<RecentlyDeletedCategory *> * recentlyDeletedCategories =
      [[NSMutableArray alloc] initWithCapacity:categoriesCollection->size()];

  for (auto const & [filePath, categoryPtr] : *categoriesCollection)
  {
    ASSERT(categoryPtr, ("Recently deleted category shouldn't be nil."));
    RecentlyDeletedCategory * category =
        [[RecentlyDeletedCategory alloc] initWithCategoryData:categoryPtr->m_categoryData filePath:filePath];
    [recentlyDeletedCategories addObject:category];
  }
  return recentlyDeletedCategories;
}

- (void)deleteRecentlyDeletedCategoryAtURLs:(NSArray<NSURL *> *)urls
{
  std::vector<std::string> filePaths;
  for (NSURL * url in urls)
    filePaths.push_back(url.filePathURL.path.UTF8String);
  self.bm.DeleteRecentlyDeletedCategoriesAtPaths(filePaths);
}

- (void)recoverRecentlyDeletedCategoriesAtURLs:(NSArray<NSURL *> *)urls
{
  std::vector<std::string> filePaths;
  for (NSURL * url in urls)
    filePaths.push_back(url.filePathURL.path.UTF8String);
  self.bm.RecoverRecentlyDeletedCategoriesAtPaths(filePaths);
}

#pragma mark - Helpers

- (void)loopObservers:(void (^)(id<MWMBookmarksObserver> observer))block
{
  for (id<MWMBookmarksObserver> observer in [self.observers copy])
    if (observer)
      block(observer);
}

- (void)setElevationActivePointDistance:(double)distance trackId:(uint64_t)trackId
{
  self.bm.SetElevationActivePoint(trackId, distance);
}

- (void)setElevationActivePointChanged:(uint64_t)trackId callback:(ElevationPointChangedBlock)callback
{
  self.bm.SetElevationActivePointChangedCallback([callback, trackId](kml::TrackId changedTrackId, double distance)
  {
    if (changedTrackId != trackId)
      return;
    callback(distance);
  });
}

- (void)resetElevationActivePointChanged
{
  self.bm.SetElevationActivePointChangedCallback(nullptr);
}

- (void)setElevationMyPositionChanged:(uint64_t)trackId callback:(ElevationPointChangedBlock)callback
{
  self.bm.SetElevationMyPositionChangedCallback([callback, trackId](kml::TrackId changedTrackId, double distance)
  {
    if (changedTrackId != trackId)
      return;
    callback(distance);
  });
}

- (void)resetElevationMyPositionChanged
{
  self.bm.SetElevationMyPositionChangedCallback(nullptr);
}

+ (dp::Color)getColorFromUIColor:(UIColor *)color
{
  CGFloat fRed, fGreen, fBlue, fAlpha;
  [color getRed:&fRed green:&fGreen blue:&fBlue alpha:&fAlpha];

  uint8_t const red = [self convertColorComponentToHex:fRed];
  uint8_t const green = [self convertColorComponentToHex:fGreen];
  uint8_t const blue = [self convertColorComponentToHex:fBlue];
  uint8_t const alpha = [self convertColorComponentToHex:fAlpha];

  return dp::Color(red, green, blue, alpha);
}

+ (uint8_t)convertColorComponentToHex:(CGFloat)color
{
  ASSERT_LESS_OR_EQUAL(color, 1.f, ("Extended sRGB color space is not supported"));
  ASSERT_GREATER_OR_EQUAL(color, 0.f, ("Extended sRGB color space is not supported"));
  static constexpr uint8_t kMaxChannelValue = 255;
  return color * kMaxChannelValue;
}

@end
