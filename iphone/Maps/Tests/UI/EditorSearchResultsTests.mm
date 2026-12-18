#import <XCTest/XCTest.h>

#import "MWMCuisineEditorViewController.h"
#import "MWMObjectsCategorySelectorController.h"

#include <CoreApi/Framework.h>

#include "indexer/cuisines.hpp"

#include "platform/settings.hpp"

#include "base/scope_guard.hpp"

@interface MockCuisineEditorDelegate : NSObject <MWMCuisineEditorProtocol>
@end

@implementation MockCuisineEditorDelegate

- (std::vector<std::string>)selectedCuisines
{
  return {"om_test_untranslated_cuisine"};
}

- (void)setSelectedCuisines:(std::vector<std::string> const &)cuisines
{}

@end

@interface EditorSearchResultsTests : XCTestCase
@end

@implementation EditorSearchResultsTests

- (void)assertSearchSurvivesRefocusIn:(MWMTableViewController *)controller query:(NSString *)query
{
  [controller loadViewIfNeeded];
  UISearchBar * searchBar = controller.navigationItem.searchController.searchBar;
  id<UISearchBarDelegate> searchDelegate = searchBar.delegate;
  UITableView * table = controller.tableView;
  id<UITableViewDataSource> dataSource = table.dataSource;

  XCTAssertEqual([dataSource numberOfSectionsInTableView:table], 2);

  searchBar.text = query;
  [searchDelegate searchBar:searchBar textDidChange:query];
  XCTAssertEqual([dataSource numberOfSectionsInTableView:table], 1);
  NSInteger const resultCount = [dataSource tableView:table numberOfRowsInSection:0];
  XCTAssertGreaterThan(resultCount, 0);

  if ([searchDelegate respondsToSelector:@selector(searchBarTextDidEndEditing:)])
    [searchDelegate searchBarTextDidEndEditing:searchBar];
  if ([searchDelegate respondsToSelector:@selector(searchBarShouldBeginEditing:)])
    XCTAssertTrue([searchDelegate searchBarShouldBeginEditing:searchBar]);

  XCTAssertEqual([dataSource numberOfSectionsInTableView:table], 1);
  XCTAssertEqual([dataSource tableView:table numberOfRowsInSection:0], resultCount);
}

- (void)testObjectCategorySearchSurvivesRefocusWithRecentCategories
{
  std::string_view constexpr kRecentCategoriesKey = "RecentCategory";
  std::string savedCategories;
  bool const hadSavedCategories = settings::Get(kRecentCategoriesKey, savedCategories);
  SCOPE_GUARD(restoreRecentCategories, [&]
  {
    if (hadSavedCategories)
      settings::Set(kRecentCategoriesKey, savedCategories);
    else
      settings::Delete(kRecentCategoriesKey);
  });
  GetFramework().GetEditorCategories().AddToRecentCategories("amenity-cafe");

  auto * controller = [[MWMObjectsCategorySelectorController alloc] initWithStyle:UITableViewStylePlain];
  [self assertSearchSurvivesRefocusIn:controller query:@"library"];
}

- (void)testCuisineSearchSurvivesRefocusWithAnUntranslatedCuisine
{
  auto * delegate = [[MockCuisineEditorDelegate alloc] init];
  auto * controller = [[MWMCuisineEditorViewController alloc] initWithStyle:UITableViewStylePlain];
  controller.delegate = delegate;

  auto const & query = osm::Cuisines::Instance().Translate("italian");
  XCTAssertFalse(query.empty());
  [self assertSearchSurvivesRefocusIn:controller query:@(query.c_str())];
}

@end
