#import <CoreLocation/CoreLocation.h>
#import <XCTest/XCTest.h>

#import "MWMCarPlaySearchResultObject.h"
#import "MWMSearch.h"
#import "SearchResult.h"

#import <CoreApi/Framework.h>
#import <CoreApi/MWMBookmark.h>
#import <CoreApi/MWMBookmarksManager.h>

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
  auto & manager = GetFramework().GetBookmarkManager();
  auto const group = manager.CreateBookmarkCategory(NSUUID.UUID.UUIDString.UTF8String, false /* autoSave */);
  m2::PointD const point(0.5, 0.75);
  kml::BookmarkData data{};
  data.m_point = point;
  data.m_icon = kml::BookmarkIcon::Shop;
  data.m_color.m_predefinedColor = kml::PredefinedColor::Red;
  kml::SetDefaultStr(data.m_name, "Home");
  auto edit = manager.GetEditSession();
  auto const markId = edit.CreateBookmark(std::move(data))->GetId();
  edit.AttachBookmark(markId, group);
  MWMBookmark * bookmark = [MWMBookmarksManager.sharedManager bookmarkWithId:markId];
  search::Results results;
  results.AddResultNoChecks(search::Result(markId, point, "Home", "Family"));
  results.AddResultNoChecks(search::Result("Suggestion", "Suggestion "));
  [[MWMSearch manager] publishEverywhereResults:std::move(results)];

  NSArray<SearchResult *> * rows = [MWMSearch getResults];
  XCTAssertEqualObjects([rows valueForKey:@"index"], (@[@0, @1]));
  XCTAssertTrue(rows.firstObject.isBookmark);
  XCTAssertEqualObjects(rows.firstObject.iconImageName, bookmark.bookmarkIconName);
  XCTAssertEqualObjects(rows.firstObject.bookmarkColor, bookmark.bookmarkColor);
  XCTAssertEqualObjects(rows.firstObject.addressText, @"Family");
  XCTAssertEqualObjects(rows.firstObject.subtitleText,
                        ([NSString stringWithFormat:@"%@ • Family", rows.firstObject.infoText]));
  XCTAssertFalse(rows.lastObject.isBookmark);
  MWMCarPlaySearchResultObject * car = [[MWMCarPlaySearchResultObject alloc] initForRow:0];
  XCTAssertEqualObjects(car.address, @"Family");
  XCTAssertEqualObjects(car.subtitle, rows.firstObject.subtitleText);
  XCTAssertEqualObjects(car.title, @"Home");
  XCTAssertTrue(CGPointEqualToPoint(car.mercatorPoint, CGPointMake(point.x, point.y)));
  edit.DeleteBmCategory(group, true /* permanently */);
  SearchResult * deleted = [MWMSearch getResults].firstObject;
  XCTAssertEqualObjects(deleted.iconImageName, @"ic_bm_none");
  XCTAssertNil(deleted.bookmarkColor);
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
