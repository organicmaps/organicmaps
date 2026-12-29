#import <CoreLocation/CoreLocation.h>
#import <XCTest/XCTest.h>

#import "MWMCarPlaySearchResultObject.h"
#import "MWMSearch.h"
#import "SearchResult.h"

#include "search/result.hpp"

@interface MWMSearch (Tests)
+ (MWMSearch *)manager;
- (void)publishEverywhereResults:(search::Results)results;
@end

@interface MWMSearchTests : XCTestCase
@end

@implementation MWMSearchTests

- (void)tearDown
{
  [MWMSearch clear];
  [super tearDown];
}

- (void)testBookmarkPreview
{
  m2::PointD const point(0.5, 0.75);
  search::Results results;
  results.AddResultNoChecks(search::Result("Suggestion", "Suggestion "));
  results.InsertBookmarks(0, {search::Result(42, point, "Home", "Family")});
  [[MWMSearch manager] publishEverywhereResults:std::move(results)];

  NSArray<SearchResult *> * rows = [MWMSearch getResults];
  XCTAssertEqualObjects([rows valueForKey:@"index"], (@[@0, @1]));
  XCTAssertTrue(rows.firstObject.isBookmark);
  XCTAssertEqualObjects(rows.firstObject.addressText, @"Family");
  XCTAssertFalse(rows.lastObject.isBookmark);
  MWMCarPlaySearchResultObject * car = [[MWMCarPlaySearchResultObject alloc] initForRow:0];
  XCTAssertEqualObjects(car.address, @"Family");
  XCTAssertEqualObjects(car.title, @"Home");
  XCTAssertTrue(CGPointEqualToPoint(car.mercatorPoint, CGPointMake(point.x, point.y)));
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

@end
