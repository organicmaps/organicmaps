#import <CoreApi/CoreApi.h>
#import <CoreLocation/CoreLocation.h>
#import <XCTest/XCTest.h>

#import "MWMCarPlaySearchResultObject.h"
#import "MWMSearch.h"
#import "SearchResult.h"
#import "SwiftBridge.h"

#include <CoreApi/Framework.h>

#include "map/search_api.hpp"

#include "search/result.hpp"

@interface MWMSearch (Tests)
+ (MWMSearch *)manager;
- (void)publishEverywhereResults:(search::Results)results;
@end

@interface MWMSearchTests : XCTestCase <MWMSearchObserver>
@property(nonatomic) XCTestExpectation * resultsUpdated;
@end

@implementation MWMSearchTests

- (void)tearDown
{
  [MWMSearch clear];
  [super tearDown];
}

- (void)testSuggestionAfterPostcodePin
{
  m2::PointD const point(-0.1278, 60.123456789);
  search::Result pin(point, "SW1A 1AA");
  pin.SetType(search::Result::Type::Postcode);

  search::Results results;
  results.AddResultNoChecks(std::move(pin));
  XCTAssertTrue(results.AddResult(search::Result("Suggestion", "Suggestion ")));
  [[MWMSearch manager] publishEverywhereResults:std::move(results)];

  NSArray<SearchResult *> * phoneResults = [MWMSearch getResults];
  XCTAssertEqualObjects([phoneResults valueForKey:@"index"], (@[@0, @1]));
  XCTAssertEqualObjects([phoneResults valueForKey:@"itemType"],
                        (@[@(SearchItemTypeRegular), @(SearchItemTypeSuggestion)]));

  MWMCarPlaySearchResultObject * carResult = [[MWMCarPlaySearchResultObject alloc] initForRow:0];
  XCTAssertEqualObjects(carResult.title, @"SW1A 1AA");
  XCTAssertTrue(CGPointEqualToPoint(carResult.mercatorPoint, CGPointMake(point.x, point.y)));
  XCTAssertNil([[MWMCarPlaySearchResultObject alloc] initForRow:1]);
}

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

  [MWMSearch setSearchMode:SearchModeViewport];
  XCTAssertTrue(searchAPI.IsViewportSearchActive());
}

@end
