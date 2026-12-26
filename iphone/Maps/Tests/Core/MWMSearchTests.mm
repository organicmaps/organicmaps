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

- (void)testSuggestionAfterPostcodePin
{
  m2::PointD const point(-0.1278, 60.123456789);
  search::Result pin(point, "SW1A 1AA");
  pin.SetType(search::Result::Type::Postcode);

  search::Results results;
  results.AddResultNoChecks(std::move(pin));
  results.AddResult(search::Result("Suggestion", "Suggestion "));
  [[MWMSearch manager] publishEverywhereResults:std::move(results)];

  NSArray<SearchResult *> * phoneResults = [MWMSearch getResults];
  XCTAssertEqual(phoneResults.count, 2u);
  if (phoneResults.count != 2)
    return;
  XCTAssertEqual(phoneResults[0].index, 0u);
  XCTAssertEqual(phoneResults[0].itemType, SearchItemTypeRegular);
  XCTAssertEqual(phoneResults[1].index, 1u);
  XCTAssertEqual(phoneResults[1].itemType, SearchItemTypeSuggestion);
  XCTAssertEqualObjects(phoneResults[1].suggestion, @"Suggestion ");

  MWMCarPlaySearchResultObject * carResult = [[MWMCarPlaySearchResultObject alloc] initForRow:0];
  XCTAssertEqualObjects(carResult.title, @"SW1A 1AA");
  XCTAssertEqualWithAccuracy(carResult.mercatorPoint.x, point.x, 1e-10);
  XCTAssertEqualWithAccuracy(carResult.mercatorPoint.y, point.y, 1e-10);
  XCTAssertNil([[MWMCarPlaySearchResultObject alloc] initForRow:1]);
}

@end
