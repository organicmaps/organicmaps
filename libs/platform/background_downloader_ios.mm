#import "platform/background_downloader_ios.h"

#include "base/logging.hpp"
#include "platform/downloader_utils.hpp"

// How many seconds to wait before the request fails.
static constexpr NSTimeInterval kTimeoutIntervalInSeconds = 10;

NSErrorDomain const BackgroundDownloaderHttpErrorDomain = @"app.omaps.http";

@interface TaskInfo : NSObject

@property(nonatomic, strong) NSURLSessionTask * task;
@property(nonatomic, copy) DownloadCompleteBlock completion;
@property(nonatomic, copy) DownloadProgressBlock progress;

- (instancetype)initWithTask:(NSURLSessionTask *)task
                  completion:(DownloadCompleteBlock)completion
                    progress:(DownloadProgressBlock)progress;

@end

@implementation TaskInfo

- (instancetype)initWithTask:(NSURLSessionTask *)task
                  completion:(DownloadCompleteBlock)completion
                    progress:(DownloadProgressBlock)progress
{
  self = [super init];
  if (self)
  {
    _task = task;
    _completion = completion;
    _progress = progress;
  }

  return self;
}

@end

// The app container can move between launches. Resolve restored tasks under the current writable directory.
static NSURL * RestoredFileURL(NSURLSessionTask * task)
{
  NSString * path = task.originalRequest.URL.path;
  if (!path || !downloader::IsUrlSupported(path.UTF8String))
    return nil;
  return [NSURL fileURLWithPath:@(downloader::GetFilePathByUrl(path.UTF8String).c_str())];
}

@interface MapDownloadResumeInfo : NSObject
@property(nonatomic, strong) NSURL * url;
@property(nonatomic, strong) NSData * data;
@end

@implementation MapDownloadResumeInfo
@end

@interface BackgroundDownloader () <NSURLSessionDownloadDelegate>

@property(nonatomic, strong) NSURLSession * session;
@property(nonatomic, strong) NSMutableDictionary<NSNumber *, TaskInfo *> * tasks;
/// Only one restored task can own a destination, even if several mirrors serve it.
@property(nonatomic, strong) NSMutableDictionary<NSString *, NSURLSessionTask *> * restoredTasks;
/// A system cancellation can leave only resume data for a destination. Resuming reissues the original URL.
@property(nonatomic, strong) NSMutableDictionary<NSString *, MapDownloadResumeInfo *> * resumeInfo;
/// Identifiers of the tasks cancelled in this session, until their final callback: such a task may still
/// deliver its file after a newer attempt has taken over (and maybe already finished) the destination.
@property(nonatomic, strong) NSMutableSet<NSNumber *> * cancelledTasks;
/// The destination paths requested in this session. A task of the previous app session that isn't attached
/// must not write there, even after the requested attempt has finished and Storage validates its file.
/// Never removed: the downloader doesn't know when Storage is done with the file, and only the tasks missing
/// from |tasks| are checked, so the requests of this session are never blocked.
@property(nonatomic, strong) NSMutableSet<NSString *> * claimedPaths;

@end

@implementation BackgroundDownloader

+ (BackgroundDownloader *)sharedBackgroundMapDownloader
{
  static dispatch_once_t dispatchOnce;
  static BackgroundDownloader * backgroundDownloader;
  dispatch_once(&dispatchOnce, ^{ backgroundDownloader = [[BackgroundDownloader alloc] init]; });

  return backgroundDownloader;
}

- (instancetype)init
{
  self = [super init];
  if (self)
  {
    NSURLSessionConfiguration * configuration =
        [NSURLSessionConfiguration backgroundSessionConfigurationWithIdentifier:@"background_map_downloader"];
    configuration.sessionSendsLaunchEvents = YES;
    configuration.timeoutIntervalForRequest = kTimeoutIntervalInSeconds;
    // The main delegate queue serializes the session callbacks with the requests and cancellations.
    _session = [NSURLSession sessionWithConfiguration:configuration
                                             delegate:self
                                        delegateQueue:NSOperationQueue.mainQueue];
    _tasks = [NSMutableDictionary dictionary];
    _restoredTasks = [NSMutableDictionary dictionary];
    _resumeInfo = [NSMutableDictionary dictionary];
    _cancelledTasks = [NSMutableSet set];
    _claimedPaths = [NSMutableSet set];

    [_session getAllTasksWithCompletionHandler:^(NSArray<__kindof NSURLSessionTask *> * _Nonnull downloadTasks) {
      dispatch_async(dispatch_get_main_queue(), ^{ [self restoreTasks:downloadTasks]; });
    }];
  }

  return self;
}

- (void)restoreTasks:(NSArray<NSURLSessionTask *> *)tasks
{
  // The snapshot can be older than the requests and cancellations made since it was taken.
  for (NSURLSessionTask * downloadTask in tasks)
  {
    if (self.tasks[@(downloadTask.taskIdentifier)] ||
        [self.cancelledTasks containsObject:@(downloadTask.taskIdentifier)] ||
        downloadTask.state == NSURLSessionTaskStateCanceling || downloadTask.state == NSURLSessionTaskStateCompleted)
      continue;

    NSString * path = RestoredFileURL(downloadTask).path;
    if (!path || self.restoredTasks[path] || [self isClaimedPath:path])
    {
      [self cancelTask:downloadTask];
      continue;
    }
    self.restoredTasks[path] = downloadTask;
  }
}

- (NSURL *)restoredURLForFilePath:(NSString *)filePath
{
  NSString * path = [NSURL fileURLWithPath:filePath].path;
  return self.restoredTasks[path].originalRequest.URL ?: self.resumeInfo[path].url;
}

- (NSUInteger)downloadWithUrl:(NSURL *)url
                     filePath:(NSString *)filePath
                   completion:(DownloadCompleteBlock)completion
                     progress:(DownloadProgressBlock)progress
{
  NSString * path = [NSURL fileURLWithPath:filePath].path;
  [self.claimedPaths addObject:path];
  NSURLSessionTask * task = self.restoredTasks[path];
  if (task)
  {
    [self.restoredTasks removeObjectForKey:path];
    // A redirect can change currentRequest without changing the selected mirror.
    if (![task.originalRequest.URL.absoluteString isEqualToString:url.absoluteString])
    {
      [self cancelTask:task];
      task = nil;
    }
  }

  MapDownloadResumeInfo * resume = self.resumeInfo[path];
  [self.resumeInfo removeObjectForKey:path];
  BOOL const restored = task != nil;
  if (!restored)
  {
    if ([resume.url.absoluteString isEqualToString:url.absoluteString])
      task = [self.session downloadTaskWithResumeData:resume.data];
    else
      task = [self.session downloadTaskWithURL:url];
  }
  task.taskDescription = filePath;
  self.tasks[@(task.taskIdentifier)] = [[TaskInfo alloc] initWithTask:task completion:completion progress:progress];
  if (!restored)
    [task resume];
  return task.taskIdentifier;
}

- (void)cancelTask:(NSURLSessionTask *)task
{
  [self.cancelledTasks addObject:@(task.taskIdentifier)];
  [task cancel];
}

- (void)cancelTaskWithIdentifier:(NSUInteger)taskIdentifier
{
  TaskInfo * info = self.tasks[@(taskIdentifier)];
  if (info)
  {
    [self cancelTask:info.task];
    [self.tasks removeObjectForKey:@(taskIdentifier)];
  }
}

- (void)clear
{
  for (TaskInfo * info in self.tasks.allValues)
    [self cancelTask:info.task];
  for (NSURLSessionTask * task in self.restoredTasks.allValues)
    [self cancelTask:task];

  [self.tasks removeAllObjects];
  [self.restoredTasks removeAllObjects];
  [self.resumeInfo removeAllObjects];
}

- (BOOL)isClaimedPath:(NSString *)path
{
  // Storage may already be validating a completed file without having issued a request.
  return [self.claimedPaths containsObject:path] || [[NSFileManager defaultManager] fileExistsAtPath:path];
}

- (BOOL)isSupersededTask:(NSURLSessionTask *)task
{
  if ([self.cancelledTasks containsObject:@(task.taskIdentifier)])
    return YES;
  if (self.tasks[@(task.taskIdentifier)])
    return NO;
  NSString * path = RestoredFileURL(task).path;
  return path && [self isClaimedPath:path];
}

- (void)forgetRestoredTask:(NSURLSessionTask *)task
{
  NSString * path = RestoredFileURL(task).path;
  if (path && self.restoredTasks[path] == task)
    [self.restoredTasks removeObjectForKey:path];
}

#pragma mark - NSURLSessionDownloadDelegate implementation

- (void)finishDownloading:(NSURLSessionTask *)downloadTask error:(nullable NSError *)error
{
  [self forgetRestoredTask:downloadTask];

  NSData * data = error.userInfo[NSURLSessionDownloadTaskResumeData];
  NSURL * url = downloadTask.originalRequest.URL;
  if (data && url)
  {
    NSString * path = [self destinationForTask:downloadTask].path;
    if (path)
    {
      auto * resume = [[MapDownloadResumeInfo alloc] init];
      resume.url = url;
      resume.data = data;
      self.resumeInfo[path] = resume;
    }
  }

  TaskInfo * info = self.tasks[@(downloadTask.taskIdentifier)];
  if (!info)
    return;
  info.completion(error);

  [self.tasks removeObjectForKey:@(downloadTask.taskIdentifier)];
}

- (void)URLSession:(NSURLSession *)session
                 downloadTask:(NSURLSessionDownloadTask *)downloadTask
    didFinishDownloadingToURL:(NSURL *)location
{
  // The downloaded file is deleted when this method returns.
  if ([self isSupersededTask:downloadTask])
  {
    [[NSFileManager defaultManager] removeItemAtURL:location.filePathURL error:nil];
    [self forgetRestoredTask:downloadTask];
    return;
  }

  // Check for HTTP errors.
  // TODO: Check and prevent redirects.
  NSInteger statusCode = ((NSHTTPURLResponse *)downloadTask.response).statusCode;
  // 206 for resumed downloads.
  NSError * error = nil;
  if (statusCode != 200 && statusCode != 206)
  {
    LOG(LWARNING, ("Failed to download", downloadTask.originalRequest.URL.absoluteString.UTF8String,
                   "HTTP statusCode:", statusCode));
    error = [[NSError alloc] initWithDomain:BackgroundDownloaderHttpErrorDomain code:statusCode userInfo:nil];
    [[NSFileManager defaultManager] removeItemAtURL:location.filePathURL error:nil];
  }
  else
  {
    error = [self saveDownloadedFile:location forTask:downloadTask];
  }
  [self finishDownloading:downloadTask error:error];
}

- (nullable NSURL *)destinationForTask:(NSURLSessionTask *)task
{
  // Only an attached task has a destination supplied by this session, including custom server paths.
  return self.tasks[@(task.taskIdentifier)] ? [NSURL fileURLWithPath:task.taskDescription] : RestoredFileURL(task);
}

- (nullable NSError *)saveDownloadedFile:(NSURL *)location forTask:(NSURLSessionTask *)downloadTask
{
  NSURL * destinationUrl = [self destinationForTask:downloadTask];
  if (destinationUrl == nil)
  {
    LOG(LWARNING, ("Can't resolve a save path for a restored download:",
                   downloadTask.originalRequest.URL.absoluteString.UTF8String));
    [[NSFileManager defaultManager] removeItemAtURL:location.filePathURL error:nil];
    return [[NSError alloc] initWithDomain:BackgroundDownloaderHttpErrorDomain code:500 userInfo:nil];
  }

  // A restored file may arrive after Storage checks for an existing .ready file.
  // Allow the accepted task to publish its completed download.
  NSError * error = nil;
  [[NSFileManager defaultManager] removeItemAtURL:destinationUrl error:nil];
  [[NSFileManager defaultManager] moveItemAtURL:location.filePathURL toURL:destinationUrl error:&error];
  return error;
}

- (void)URLSession:(NSURLSession *)session
                 downloadTask:(NSURLSessionDownloadTask *)downloadTask
                 didWriteData:(int64_t)bytesWritten
            totalBytesWritten:(int64_t)totalBytesWritten
    totalBytesExpectedToWrite:(int64_t)totalBytesExpectedToWrite
{
  TaskInfo * info = [self.tasks objectForKey:@(downloadTask.taskIdentifier)];
  if (info)
    info.progress(totalBytesWritten, totalBytesExpectedToWrite);
}

- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)downloadTask didCompleteWithError:(NSError *)error
{
  // The final callback of a task (after didFinishDownloadingToURL): a cancelled one can't save anymore.
  BOOL const superseded = [self isSupersededTask:downloadTask];
  [self.cancelledTasks removeObject:@(downloadTask.taskIdentifier)];
  if (superseded)
    [self forgetRestoredTask:downloadTask];
  // Only our own cancellations suppress completion. iOS can cancel a task and return resume data.
  else if (error)
    [self finishDownloading:downloadTask error:error];
}

- (void)URLSessionDidFinishEventsForBackgroundURLSession:(NSURLSession *)session
{
  if (self.backgroundCompletionHandler != nil)
    self.backgroundCompletionHandler();
}

@end
