#import <XCTest/XCTest.h>

#import "MWMSearch.h"

#include <CoreApi/Framework.h>

#include "map/search_api.hpp"

@interface MWMSearchViewportTests : XCTestCase
@end

@implementation MWMSearchViewportTests

- (void)testSwitchingToEverywhereStopsViewportSearch
{
  auto & searchAPI = GetFramework().GetSearchAPI();
  auto const previousMode = [MWMSearch searchMode];
  [self addTeardownBlock:^{
    [MWMSearch clear];
    [MWMSearch setSearchMode:previousMode];
  }];
  [MWMSearch setSearchMode:SearchModeEverywhereAndViewport];
  search::ViewportSearchParams params{};
  params.m_query = "cafe";
  params.m_inputLocale = "en";
  params.m_onCompleted = [](search::Results) {};
  XCTAssertTrue(searchAPI.SearchInViewport(std::move(params)));
  XCTAssertTrue(searchAPI.IsViewportSearchActive());

  [MWMSearch setSearchMode:SearchModeEverywhere];

  XCTAssertFalse(searchAPI.IsViewportSearchActive());
  searchAPI.OnViewportChanged(GetFramework().GetCurrentViewport());
  XCTAssertFalse(searchAPI.IsViewportSearchActive());
}

@end
