#import <XCTest/XCTest.h>

#import "MWMEditorAdditionalNamesTableViewController.h"
#import "MWMEditorHelper.h"
#import "MWMEditorTextTableViewCell.h"
#import "MWMEditorViewController.h"
#import "MapsAppDelegate.h"

#include "indexer/classificator.hpp"
#include "indexer/editable_map_object.hpp"

@interface EditorTaskHost : NSObject
@property(nonatomic) UIBackgroundTaskIdentifier nextIdentifier;
@property(nonatomic, copy) dispatch_block_t expire;
@property(nonatomic) NSMutableArray<NSNumber *> * ended;
@end

@implementation EditorTaskHost

- (UIBackgroundTaskIdentifier)beginBackgroundTaskWithName:(NSString *)name expirationHandler:(dispatch_block_t)handler
{
  if (self.nextIdentifier != UIBackgroundTaskInvalid)
    self.expire = handler;
  return self.nextIdentifier;
}

- (void)endBackgroundTask:(UIBackgroundTaskIdentifier)identifier
{
  [self.ended addObject:@(identifier)];
  self.expire = nil;
}

@end

@interface MockEditorUpload : MWMEditorHelper
@end

static dispatch_block_t s_finishUpload;

@implementation MockEditorUpload

+ (BOOL)startUpload:(dispatch_block_t)completion
{
  if (s_finishUpload)
    return NO;
  s_finishUpload = completion;
  return YES;
}

@end

@interface MWMEditorViewController (Testing) <MWMEditorAdditionalNamesProtocol>
@property(nonatomic) BOOL showAdditionalNames;
- (BOOL)validateForm;
@end

@interface MWMEditorTests : XCTestCase
@end

@implementation MWMEditorTests

- (void)tearDown
{
  s_finishUpload = nil;
  [super tearDown];
}

- (void)testBackgroundUploadOwnsOnlyItsTask
{
  EditorTaskHost * host = [EditorTaskHost new];
  host.ended = [NSMutableArray array];
  host.nextIdentifier = UIBackgroundTaskInvalid;
  [MockEditorUpload uploadEditsInBackground:(id)host];
  XCTAssertNil(s_finishUpload);
  XCTAssertEqual(host.ended.count, 0u);

  host.nextIdentifier = 1;
  [MockEditorUpload uploadEditsInBackground:(id)host];
  dispatch_block_t expire = host.expire;
  host.nextIdentifier = 2;
  [MockEditorUpload uploadEditsInBackground:(id)host];
  XCTAssertEqualObjects(host.ended, @[@2]);

  expire();
  s_finishUpload();
  XCTAssertEqualObjects(host.ended, (@[@2, @1]));
}

- (void)testCompletionBeforeExpiration
{
  EditorTaskHost * host = [EditorTaskHost new];
  host.ended = [NSMutableArray array];
  host.nextIdentifier = 3;
  [MockEditorUpload uploadEditsInBackground:(id)host];
  dispatch_block_t expire = host.expire;
  s_finishUpload();
  expire();
  XCTAssertEqualObjects(host.ended, @[@3]);
}

- (void)testInvalidEditorDraftsSurviveAddingAndCollapsingNames
{
  osm::EditableMapObject cafe;
  cafe.SetID({MwmId(std::make_shared<MwmInfo>()), 0});
  cafe.SetType(classif().GetTypeByPath({"amenity", "cafe"}));
  cafe.SetEditableProperties({{feature::Metadata::FMD_EMAIL}, true, false, false});

  MWMEditorViewController * editor = [[MWMEditorViewController alloc] initWithStyle:UITableViewStyleGrouped];
  editor.isCreating = YES;
  [editor setEditableMapObject:cafe];
  UINavigationController * navigation = MapsAppDelegate.theApp.mainNavigationController;
  [navigation pushViewController:editor animated:NO];
  [self addTeardownBlock:^{ [navigation popViewControllerAnimated:NO]; }];
  [navigation.view layoutIfNeeded];
  UITableView * table = editor.tableView;
  table.frame = CGRectMake(0, 0, table.bounds.size.width, 180);

  NSIndexPath * email = [NSIndexPath indexPathForRow:0 inSection:2];
  [table scrollToRowAtIndexPath:email atScrollPosition:UITableViewScrollPositionMiddle animated:NO];
  [table layoutIfNeeded];
  MWMEditorTextFieldCell * emailCell = [table cellForRowAtIndexPath:email];
  XCTAssertTrue([emailCell.textField becomeFirstResponder]);
  emailCell.textField.text = @"bad";
  [table scrollToRowAtIndexPath:[NSIndexPath indexPathForRow:0 inSection:0]
               atScrollPosition:UITableViewScrollPositionTop
                       animated:NO];
  [table layoutIfNeeded];
  XCTAssertFalse([table.visibleCells containsObject:emailCell]);
  XCTAssertFalse([editor validateForm]);
  [editor addAdditionalName:StringUtf8Multilang::kEnglishCode];
  [table layoutIfNeeded];

  NSIndexPath * name = [NSIndexPath indexPathForRow:1 inSection:1];
  MWMEditorTextFieldCell * nameCell = [table cellForRowAtIndexPath:name];
  XCTAssertTrue([nameCell.textField becomeFirstResponder]);
  nameCell.textField.text = @"Cafe<";
  editor.showAdditionalNames = NO;
  XCTAssertFalse([editor validateForm]);
  XCTAssertTrue(editor.showAdditionalNames);
  nameCell = [table cellForRowAtIndexPath:name];
  XCTAssertEqualObjects(nameCell.textField.text, @"Cafe<");
  nameCell.textField.text = @"Cafe";

  XCTAssertFalse([editor validateForm]);
  emailCell = [table cellForRowAtIndexPath:email];
  XCTAssertEqualObjects(emailCell.textField.text, @"bad");
  emailCell.textField.text = @"info@example.com";
  XCTAssertTrue([editor validateForm]);
}

@end
