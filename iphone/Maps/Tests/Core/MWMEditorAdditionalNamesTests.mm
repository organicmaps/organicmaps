#import <XCTest/XCTest.h>

#import "MWMEditorAdditionalNamesTableViewController.h"

@interface MWMEditorAdditionalNamesTests : XCTestCase <MWMEditorAdditionalNamesProtocol>
@end

@implementation MWMEditorAdditionalNamesTests
{
  NSInteger m_selectedLanguage;
}

- (void)addAdditionalName:(NSInteger)languageIndex
{
  m_selectedLanguage = languageIndex;
}

- (void)testPickerFiltersExistingAndPendingNamesAndSelectsByLanguage
{
  osm::FeatureNames names;
  names.Add("en", "English name");
  std::vector<NSInteger> const pending = {StringUtf8Multilang::GetLangIndex("fr")};
  auto * picker = [[MWMEditorAdditionalNamesTableViewController alloc] init];
  [picker configWithDelegate:self name:names additionalSkipLanguageCodes:pending];

  UITableView * table = picker.tableView;
  NSMutableArray<NSString *> * codes = [NSMutableArray array];
  for (NSInteger row = 0; row < [picker tableView:table numberOfRowsInSection:0]; ++row)
  {
    NSIndexPath * path = [NSIndexPath indexPathForRow:row inSection:0];
    UITableViewCell * cell = [picker tableView:table cellForRowAtIndexPath:path];
    [codes addObject:cell.detailTextLabel.text];
    if ([cell.textLabel.text isEqualToString:@"Bahasa Indonesia"])
      [picker tableView:table didSelectRowAtIndexPath:path];
  }

  XCTAssertFalse([codes containsObject:@"en"]);
  XCTAssertFalse([codes containsObject:@"fr"]);
  XCTAssertFalse([codes containsObject:@"default"]);
  XCTAssertTrue([codes containsObject:@"de"]);
  // Bahasa Indonesia precedes Deutsch even though their codes sort in the opposite order.
  XCTAssertLessThan([codes indexOfObject:@"id"], [codes indexOfObject:@"de"]);
  XCTAssertEqual(m_selectedLanguage, StringUtf8Multilang::GetLangIndex("id"));
}

@end
