#import "MWMEditorHelper.h"
#import "MWMAuthorizationCommon.h"

#import <CoreApi/AppInfo.h>

#include "editor/osm_editor.hpp"

@implementation MWMEditorHelper

+ (BOOL)startUpload:(dispatch_block_t)completion
{
  auto const token = osm_auth_ios::AuthorizationGetCredentials();
  if (token.empty() || !Platform::IsConnected())
    return NO;

  auto const result = osm::Editor::Instance().UploadChanges(
      token,
      {{"created_by", std::string("Organic Maps " OMIM_OS_NAME " ") + AppInfo.sharedInfo.bundleVersion.UTF8String},
       {"bundle_id", NSBundle.mainBundle.bundleIdentifier.UTF8String}},
      [completion](osm::Editor::UploadResult) { completion(); });
  return result == osm::Editor::UploadStart::Started;
}

+ (void)uploadEditsInBackground:(UIApplication *)application
{
  // Expiration and upload completion both run on main. Each background entry owns its own identifier.
  __block UIBackgroundTaskIdentifier task = UIBackgroundTaskInvalid;
  dispatch_block_t finish = ^{
    if (task != UIBackgroundTaskInvalid)
    {
      [application endBackgroundTask:task];
      task = UIBackgroundTaskInvalid;
    }
  };

  task = [application beginBackgroundTaskWithName:@"Edits upload" expirationHandler:finish];
  if (task != UIBackgroundTaskInvalid && ![self startUpload:finish])
    finish();
}

@end
