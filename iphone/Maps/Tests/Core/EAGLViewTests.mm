#import <XCTest/XCTest.h>

#import "EAGLView.h"

// Exercise the renderer's completion without creating a second Drape engine in the test host.
@interface EAGLView (Testing)
- (void)didCreateDrapeEngine;
@end

@interface EAGLViewTests : XCTestCase
@end

@implementation EAGLViewTests

- (void)testPendingActionsRunAfterRendererCreationAndLateActionsRunImmediately
{
  EAGLView * map = [[EAGLView alloc] initWithFrame:CGRectZero];
  NSMutableArray<NSString *> * events = [NSMutableArray array];
  XCTestExpectation * drained = [self expectationWithDescription:@"Pending actions run after renderer creation"];
  [map whenDrapeEngineCreated:^{ [events addObject:@"restore"]; }];
  [map whenDrapeEngineCreated:^{ [events addObject:@"search"]; }];
  XCTAssertEqual(events.count, 0u);

  [map didCreateDrapeEngine];
  XCTAssertTrue(map.drapeEngineCreated);
  XCTAssertFalse(map.drapeEngineReadyForActions);
  XCTAssertEqual(events.count, 0u);
  [map whenDrapeEngineCreated:^{
    [events addObject:@"preview"];
    [drained fulfill];
  }];
  [self waitForExpectationsWithTimeout:1.0 handler:nil];
  XCTAssertTrue(map.drapeEngineReadyForActions);
  XCTAssertEqualObjects(events, (@[@"restore", @"search", @"preview"]));

  [map whenDrapeEngineCreated:^{ [events addObject:@"late"]; }];
  XCTAssertEqualObjects(events, (@[@"restore", @"search", @"preview", @"late"]));
}

@end
