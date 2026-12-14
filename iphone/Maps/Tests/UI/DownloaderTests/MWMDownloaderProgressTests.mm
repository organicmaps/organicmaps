#import <CoreApi/MWMMapNodeAttributes.h>
#import <CoreApi/MWMStorage.h>
#import <CoreApi/PlacePageData.h>
#import <CoreApi/PlacePageOSMContributionData.h>
#import <CoreApi/TrackInfo.h>
#import <XCTest/XCTest.h>

#import "MWMCircularProgress.h"
#import "MWMMapDownloadDialog.h"

#include "map/place_page_info.hpp"

#import "platform/background_downloader_ios.h"
#include "platform/downloader_utils.hpp"

@interface BackgroundDownloader (RestorationTesting)
@property(nonatomic, readonly) NSURLSession * session;
- (void)restoreTasks:(NSArray<NSURLSessionTask *> *)tasks;
- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task didCompleteWithError:(NSError *)error;
@end

@interface PlacePageOSMContributionData (ContributionTesting)
- (instancetype)initWithRawData:(place_page::Info const &)rawData mapStatus:(storage::Status)mapStatus;
@end

@interface PlacePageData (ProgressTesting)
- (void)processCountry:(NSString *)countryId progress:(MWMStorageProgress)progress;
@end

@interface MWMMapDownloadDialog (ProgressTesting)
- (void)configDialog;
- (void)showDownloading:(CGFloat)progress;
- (void)processCountry:(NSString *)countryId progress:(MWMStorageProgress)progress;
@end

@interface MapDownloadProgressSpy : MWMMapDownloadDialog
@property(nonatomic) NSMutableArray<NSNumber *> * received;
@end

@implementation MapDownloadProgressSpy
- (MWMCircularProgress *)progress
{
  // This callback spy is not loaded from the nib and has no progress wrapper.
  return nil;
}
- (void)configDialog
{}
- (void)showDownloading:(CGFloat)progress
{
  [self.received addObject:@(progress)];
}
@end

@interface MWMDownloaderProgressTests : XCTestCase
@end

@implementation MWMDownloaderProgressTests

- (void)testContributionOffersMapUpdateWhenEditingNeedsAnUpdate
{
  place_page::Info info;
  info.SetCountryId("Slovenia_East");
  for (auto const status :
       {storage::Status::NotDownloaded, storage::Status::OnDiskOutOfDate, storage::Status::DownloadFailed})
  {
    auto data = [[PlacePageOSMContributionData alloc] initWithRawData:info mapStatus:status];
    XCTAssertNotNil(data);
    XCTAssertEqual(data.state, PlacePageOSMContributionStateShouldUpdateMap);
  }
}

- (void)testContributionWaitsWhileTheMapIsDownloading
{
  place_page::Info info;
  info.SetCountryId("Slovenia_East");
  for (bool const canEdit : {false, true})
  {
    info.SetCanEditOrAdd(canEdit);
    for (auto const status : {storage::Status::Downloading, storage::Status::Applying, storage::Status::InQueue})
    {
      auto data = [[PlacePageOSMContributionData alloc] initWithRawData:info mapStatus:status];
      XCTAssertEqual(data.state, PlacePageOSMContributionStateMapIsDownloading);
    }
  }
}

- (void)testContributionKeepsEditingAnEditableOutdatedMap
{
  place_page::Info info;
  info.SetCountryId("Slovenia_East");
  info.SetCanEditOrAdd(true);
  for (auto const status : {storage::Status::OnDisk, storage::Status::OnDiskOutOfDate, storage::Status::DownloadFailed})
  {
    auto data = [[PlacePageOSMContributionData alloc] initWithRawData:info mapStatus:status];
    XCTAssertEqual(data.state, PlacePageOSMContributionStateCanAddOrEditPlace);
    XCTAssertTrue(data.canEditPlace);
    XCTAssertTrue(data.showAddPlace);
  }
}

- (void)testSystemCancellationOfRestoredMap
{
  auto * downloader = [BackgroundDownloader sharedBackgroundMapDownloader];
  NSString * path = [NSString stringWithFormat:@"/maps/991215/%@.mwm", NSUUID.UUID.UUIDString];
  NSURL * url = [NSURL URLWithString:[@"https://mirror.invalid" stringByAppendingString:path]];
  NSString * destination = @(downloader::GetFilePathByUrl(path.UTF8String).c_str());
  NSURLSessionDownloadTask * task = [downloader.session downloadTaskWithURL:url];
  task.taskDescription = @"/old-container/map.mwm.ready";
  [downloader restoreTasks:@[task]];
  XCTAssertEqualObjects([downloader restoredURLForFilePath:destination], url);

  XCTestExpectation * finished = [self expectationWithDescription:@"Restored transfer finished"];
  NSUInteger const identifier = [downloader downloadWithUrl:url
                                                   filePath:destination
                                                 completion:^(NSError * error) {
                                                   XCTAssertEqual(error.code, NSURLErrorCancelled);
                                                   [finished fulfill];
                                                 }
                                                   progress:^(int64_t, int64_t){}];
  XCTAssertEqual(identifier, task.taskIdentifier);
  // Bypass the downloader's explicit cancel path, as happens when the system cancels a task.
  [task cancel];
  [self waitForExpectationsWithTimeout:5 handler:nil];
}

- (void)testCancelledTransferKeepsItsMirrorWithoutALiveTask
{
  auto * downloader = [BackgroundDownloader sharedBackgroundMapDownloader];
  NSString * path = [NSString stringWithFormat:@"/maps/991215/%@.mwm", NSUUID.UUID.UUIDString];
  NSURL * url = [NSURL URLWithString:[@"https://mirror.invalid" stringByAppendingString:path]];
  NSURLSessionDownloadTask * task = [downloader.session downloadTaskWithURL:url];
  NSString * destination = @(downloader::GetFilePathByUrl(path.UTF8String).c_str());
  // A completed task can deliver resume data without appearing in the session snapshot.
  NSData * data = [@"opaque" dataUsingEncoding:NSUTF8StringEncoding];
  NSError * error = [NSError errorWithDomain:NSURLErrorDomain
                                        code:NSURLErrorCancelled
                                    userInfo:@{NSURLSessionDownloadTaskResumeData: data}];
  [downloader URLSession:downloader.session task:task didCompleteWithError:error];
  XCTAssertEqualObjects([downloader restoredURLForFilePath:destination], url);
  [task cancel];
}

- (void)testRemovedMirrorCancelsTheRestoredTransfer
{
  auto * downloader = [BackgroundDownloader sharedBackgroundMapDownloader];
  NSString * path = [NSString stringWithFormat:@"/maps/991215/%@.mwm", NSUUID.UUID.UUIDString];
  NSString * destination = @(downloader::GetFilePathByUrl(path.UTF8String).c_str());
  NSURL * original = [NSURL URLWithString:[@"https://old.invalid" stringByAppendingString:path]];
  NSURLSessionDownloadTask * task = [downloader.session downloadTaskWithURL:original];
  [downloader restoreTasks:@[task]];
  NSURL * replacement = [NSURL URLWithString:[@"https://new.invalid" stringByAppendingString:path]];
  NSUInteger const identifier = [downloader downloadWithUrl:replacement
                                                   filePath:destination
                                                 completion:^(NSError *) {}
                                                   progress:^(int64_t, int64_t){}];
  XCTAssertNotEqual(identifier, task.taskIdentifier);
  XCTAssertNil([downloader restoredURLForFilePath:destination]);
  XCTAssertNotEqual(task.state, NSURLSessionTaskStateSuspended);
  [downloader cancelTaskWithIdentifier:identifier];
}

- (void)testOnMapDialogShowsOnlyMapProgress
{
  auto dialog = [[MapDownloadProgressSpy alloc] initWithFrame:CGRectZero];
  dialog.received = [NSMutableArray array];
  [dialog processViewportCountryEvent:"Slovenia_East"];
  [dialog processCountry:@"Slovenia_East" progress:MWMStorageProgress{1, 10, 2, 20}];
  auto parent = [[UIView alloc] initWithFrame:CGRectZero];
  [parent addSubview:dialog];
  [dialog processCountry:@"Other" progress:MWMStorageProgress{1, 10, 2, 20}];
  [dialog processCountry:@"Slovenia_East" progress:MWMStorageProgress{0, 0, 0, 0}];
  [dialog processCountry:@"Slovenia_East" progress:MWMStorageProgress{5, 10, 100, 100}];
  [dialog processCountry:@"Slovenia_East" progress:MWMStorageProgress{10, 10, 0, 999}];
  [dialog processCountry:@"Slovenia_East" progress:MWMStorageProgress{0, 0, 15, 20}];
  XCTAssertEqualObjects(dialog.received, (@[@0.5, @1]));
  XCTAssertEqual(dialog.superview, parent);
}

- (void)testPlacePageShowsMapProgress
{
  auto data = [[PlacePageData alloc] initWithTrackInfo:TrackInfo.emptyInfo elevationInfo:nil];
  auto attrs = [[MWMStorage sharedStorage] attributesForCountry:@"Slovenia_East"];
  [data setValue:attrs forKey:@"mapNodeAttributes"];
  NSMutableArray<NSArray<NSNumber *> *> * received = [NSMutableArray array];
  data.onMapNodeProgressUpdate =
      ^(uint64_t downloaded, uint64_t total) { [received addObject:@[@(downloaded), @(total)]]; };
  [data processCountry:@"Other" progress:MWMStorageProgress{1, 10, 2, 20}];
  [data processCountry:@"Slovenia_East" progress:MWMStorageProgress{0, 0, 0, 0}];
  [data processCountry:@"Slovenia_East" progress:MWMStorageProgress{5, 10, 0, 20}];
  // The map finishes while its terrain still downloads: the button completes with the map.
  [data processCountry:@"Slovenia_East" progress:MWMStorageProgress{10, 10, 5, 20}];
  [data processCountry:@"Slovenia_East" progress:MWMStorageProgress{0, 0, 15, 20}];
  XCTAssertEqualObjects(received, (@[@[@5, @10], @[@10, @10]]));
}

@end
