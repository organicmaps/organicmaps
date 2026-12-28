#import "MWMSearch.h"
#import "MWMFrameworkListener.h"
#import "MWMFrameworkObservers.h"
#import "MWMLocationManager.h"
#import "MWMSettings.h"
#import "SearchResult+Core.h"
#import "SwiftBridge.h"

#include <CoreApi/Framework.h>
#include <CoreApi/MWMTypes.h>

#include "platform/network_policy.hpp"

namespace
{
using Observer = id<MWMSearchObserver>;
using Observers = NSHashTable<Observer>;

BOOL HandleIOSDebugCommand(NSString * query)
{
  NSString * command = [query stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
  if ([command isEqualToString:@"?nav-other"])
  {
    [MWMLocationManager setUseNavigationOtherLocationActivity:YES];
    return YES;
  }

  if ([command isEqualToString:@"?no-nav-other"])
  {
    [MWMLocationManager setUseNavigationOtherLocationActivity:NO];
    return YES;
  }

  return NO;
}
}  // namespace

@interface MWMSearch () <MWMFrameworkDrapeObserver>

@property(nonatomic) SearchMode searchMode;
@property(nonatomic) Observers * observers;
@property(nonatomic) NSUInteger lastSearchTimestamp;
@property(nonatomic) NSInteger searchCount;

@end

@implementation MWMSearch
{
  std::string m_query;
  std::string m_locale;
  bool m_isCategory;
  search::Results m_everywhereResults;
}

#pragma mark - Instance

+ (MWMSearch *)manager
{
  static MWMSearch * manager;
  static dispatch_once_t onceToken;
  dispatch_once(&onceToken, ^{ manager = [[self alloc] initManager]; });
  return manager;
}

- (instancetype)initManager
{
  self = [super init];
  if (self)
  {
    _observers = [Observers weakObjectsHashTable];
    [MWMFrameworkListener addObserver:self];
  }
  return self;
}

- (BOOL)searchEverywhere
{
  self.lastSearchTimestamp += 1;
  NSUInteger const timestamp = self.lastSearchTimestamp;
  // A debug command starts no search, yet some commands still report results with an end marker.
  auto const isStarted = std::make_shared<bool>(false);

  search::EverywhereSearchParams params{m_query,
                                        m_locale,
                                        {} /* default timeout */,
                                        m_isCategory,
                                        // m_onResults
                                        [self, timestamp, isStarted](search::Results results)
  {
    // Store the flag first, because we will make move next.
    bool const isEndMarker = results.IsEndMarker();

    if (timestamp == self.lastSearchTimestamp)
      [self publishEverywhereResults:std::move(results)];

    if (isEndMarker && *isStarted)
      self.searchCount -= 1;
  }};

  // Results arrive on the main thread only after this method returns.
  *isStarted = GetFramework().GetSearchAPI().SearchEverywhere(std::move(params));
  if (*isStarted)
    self.searchCount += 1;
  return *isStarted;
}

- (BOOL)searchInViewport
{
  search::ViewportSearchParams params{m_query,
                                      m_locale,
                                      {} /* default timeout */,
                                      m_isCategory,
                                      // m_onStarted
                                      {},
                                      // m_onCompleted
                                      {}};

  return GetFramework().GetSearchAPI().SearchInViewport(std::move(params));
}

- (BOOL)update
{
  if (m_query.empty())
    return NO;

  BOOL isStarted = NO;
  switch (self.searchMode)
  {
  case SearchModeEverywhere: isStarted = [self searchEverywhere]; break;
  case SearchModeViewport: isStarted = [self searchInViewport]; break;
  case SearchModeEverywhereAndViewport:
    isStarted = [self searchEverywhere];
    [self searchInViewport];
    break;
  }
  return isStarted;
}

#pragma mark - Add/Remove Observers

+ (void)addObserver:(id<MWMSearchObserver>)observer
{
  [[MWMSearch manager].observers addObject:observer];
}

+ (void)removeObserver:(id<MWMSearchObserver>)observer
{
  [[MWMSearch manager].observers removeObject:observer];
}

#pragma mark - Methods

+ (void)saveQuery:(SearchQuery *)query
{
  if (!query.text || query.text.length == 0)
    return;
  if (HandleIOSDebugCommand(query.text))
    return;
  if (![MWMSettings searchHistoryEnabled])
    return;

  std::string locale = (!query.locale || query.locale == 0) ? [MWMSearch manager]->m_locale : query.locale.UTF8String;
  std::string text = query.text.UTF8String;
  GetFramework().GetSearchAPI().SaveSearchQuery({std::move(locale), std::move(text)});
}

+ (BOOL)searchQuery:(SearchQuery *)query
{
  if (!query.text)
    return NO;

  MWMSearch * manager = [MWMSearch manager];
  if (query.locale.length != 0)
    manager->m_locale = query.locale.UTF8String;

  // Pass input query as-is without any normalization (precomposedStringWithCompatibilityMapping).
  // Otherwise № -> No, and it's unexpectable for the search index.
  manager->m_query = query.text.UTF8String;
  manager->m_isCategory = (query.source == SearchTextSourceCategory);

  [manager reset];
  return [manager update];
}

+ (void)showResultAtIndex:(NSUInteger)index
{
  auto const & result = [MWMSearch manager]->m_everywhereResults[index];
  GetFramework().SelectSearchResult(result, true);
}

+ (void)updateViewportWithResults
{
  GetFramework().UpdateViewport([MWMSearch manager]->m_everywhereResults);
}

+ (SearchResult *)regularResultAtIndex:(NSUInteger)index
{
  auto const & result = [MWMSearch manager]->m_everywhereResults[index];
  if (result.IsSuggest())
    return nil;
  return [[SearchResult alloc] initWithResult:result index:index];
}

+ (NSArray<SearchResult *> *)getResults
{
  auto const & snapshot = [MWMSearch manager]->m_everywhereResults;
  NSUInteger const count = snapshot.GetCount();
  NSMutableArray<SearchResult *> * results = [[NSMutableArray alloc] initWithCapacity:count];
  for (NSUInteger i = 0; i < count; ++i)
    [results addObject:[[SearchResult alloc] initWithResult:snapshot[i] index:i]];
  return [results copy];
}

- (void)reset
{
  self.lastSearchTimestamp += 1;
  GetFramework().GetSearchAPI().CancelAllSearches();

  [self publishEverywhereResults:search::Results{}];
}

+ (void)clear
{
  auto manager = [MWMSearch manager];
  manager->m_query.clear();
  [manager reset];
}

+ (SearchMode)searchMode
{
  return [MWMSearch manager].searchMode;
}

+ (void)setSearchMode:(SearchMode)mode
{
  MWMSearch * manager = [MWMSearch manager];
  if (manager.searchMode == mode)
    return;
  manager.searchMode = mode;
  if (mode == SearchModeEverywhere)
    GetFramework().GetSearchAPI().CancelSearch(search::Mode::Viewport);
  [manager update];
}

+ (NSUInteger)resultsCount
{
  return [MWMSearch manager]->m_everywhereResults.GetCount();
}

+ (NSString *)query
{
  return @([MWMSearch manager]->m_query.c_str());
}

#pragma mark - Notifications

- (void)onSearchStarted
{
  for (Observer observer in self.observers)
    if ([observer respondsToSelector:@selector(onSearchStarted)])
      [observer onSearchStarted];
}

- (void)onSearchCompleted
{
  for (Observer observer in self.observers)
    if ([observer respondsToSelector:@selector(onSearchCompleted)])
      [observer onSearchCompleted];
}

- (void)publishEverywhereResults:(search::Results)results
{
  m_everywhereResults = std::move(results);

  for (Observer observer in self.observers)
    if ([observer respondsToSelector:@selector(onSearchResultsUpdated)])
      [observer onSearchResultsUpdated];
}

#pragma mark - MWMFrameworkDrapeObserver

- (void)processViewportChangedEvent:(ScreenBase const &)screen
{
  if (!GetFramework().GetSearchAPI().IsViewportSearchActive())
    return;

  BOOL const isSearchCompleted = self.searchCount == 0;
  if (!isSearchCompleted)
    return;

  if (self.searchMode == SearchModeEverywhereAndViewport)
    [self searchEverywhere];
}

#pragma mark - Properties

- (void)setSearchCount:(NSInteger)searchCount
{
  NSAssert((searchCount >= 0) && ((_searchCount == searchCount - 1) || (_searchCount == searchCount + 1)),
           @"Invalid search count update");
  if (searchCount > 0)
    [self onSearchStarted];
  else if (searchCount == 0)
    [self onSearchCompleted];
  _searchCount = searchCount;
}

@end
