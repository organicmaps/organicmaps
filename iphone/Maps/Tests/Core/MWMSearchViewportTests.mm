#import <CoreApi/CoreApi.h>
#import <XCTest/XCTest.h>

#import "MWMSearch.h"
#import "SearchResult.h"
#import "SwiftBridge.h"

#include <CoreApi/Framework.h>

#include "map/search_api.hpp"

@interface MWMSearchViewportTests : XCTestCase <MWMSearchObserver>
@property(nonatomic) XCTestExpectation * resultsUpdated;
@end

@implementation MWMSearchViewportTests

- (void)onSearchResultsUpdated
{
  if ([MWMSearch resultsCount] > 0)
  {
    [self.resultsUpdated fulfill];
    self.resultsUpdated = nil;
  }
}

- (void)testSwitchingToEverywhereStopsViewportSearch
{
  auto & searchAPI = GetFramework().GetSearchAPI();
  auto const previousMode = [MWMSearch searchMode];
  auto const viewport = GetFramework().GetCurrentViewport();
  searchAPI.OnViewportChanged(m2::RectD(1.50, 47.0, 1.55, 47.1));
  [self addTeardownBlock:^{
    [MWMSearch clear];
    GetFramework().GetSearchAPI().OnViewportChanged(viewport);
    [MWMSearch setSearchMode:previousMode];
  }];
  [MWMSearch setSearchMode:SearchModeEverywhereAndViewport];
  NSString * const text = @"42.5063, 1.5218";
  XCTAssertTrue([SearchTestQuery submit:text]);
  XCTAssertTrue(searchAPI.IsViewportSearchActive());

  self.resultsUpdated = [self expectationWithDescription:@"Everywhere returned the coordinate"];
  [MWMSearch addObserver:self];
  [MWMSearch setSearchMode:SearchModeEverywhere];
  XCTAssertFalse(searchAPI.IsViewportSearchActive());
  searchAPI.OnViewportChanged(m2::RectD(2.0, 47.0, 2.05, 47.1));
  [self waitForExpectationsWithTimeout:5 handler:nil];
  [MWMSearch removeObserver:self];
  XCTAssertFalse(searchAPI.IsViewportSearchActive());
  XCTAssertEqualObjects([MWMSearch query], text);
  auto const point = [MWMSearch getResults].firstObject.coordinate;
  XCTAssertEqualWithAccuracy(point.latitude, 42.5063, 1e-5);
  XCTAssertEqualWithAccuracy(point.longitude, 1.5218, 1e-5);

  [MWMSearch setSearchMode:SearchModeViewport];
  XCTAssertTrue(searchAPI.IsViewportSearchActive());
}

@end
