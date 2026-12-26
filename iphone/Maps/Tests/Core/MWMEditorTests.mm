#import <XCTest/XCTest.h>

#import "MWMEditorAdditionalNameTableViewCell.h"
#import "MWMEditorCommon.h"
#import "MWMEditorHelper.h"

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

@interface MWMEditorTests : XCTestCase
@property(nonatomic) NSUInteger validationChanges;
@property(nonatomic) NSString * committedText;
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

- (void)tryToChangeInvalidStateForCell:(MWMTableViewCell *)cell
{
  self.validationChanges++;
}

- (void)cell:(MWMTableViewCell *)cell changedText:(NSString *)text
{
  self.committedText = text;
}

- (void)testInvalidEditorFieldsClearValidationOnceAndCommitOnEnd
{
  for (Class cellClass in @[MWMEditorTextTableViewCell.class, MWMEditorAdditionalNameTableViewCell.class])
  {
    self.validationChanges = 0;
    self.committedText = nil;
    MWMEditorTextFieldCell * cell =
        [NSBundle.mainBundle loadNibNamed:NSStringFromClass(cellClass) owner:nil options:nil].firstObject;
    [cell configWithDelegate:(id)self
                        text:@"bad"
                errorMessage:@"invalid"
                     isValid:NO
                keyboardType:UIKeyboardTypeDefault];
    UITextField * field = cell.textField;
    id<UITextFieldDelegate> delegate = field.delegate;
    XCTAssertEqualObjects(delegate, cell);
    [delegate textFieldShouldClear:field];
    [delegate textField:field shouldChangeCharactersInRange:NSMakeRange(0, 0) replacementString:@"fixed"];
    XCTAssertEqual(self.validationChanges, 1u);
    field.text = @"fixed";
    [delegate textFieldDidEndEditing:field];
    XCTAssertEqualObjects(self.committedText, @"fixed");
  }
}

@end
