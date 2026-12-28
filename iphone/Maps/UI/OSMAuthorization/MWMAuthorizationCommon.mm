#import "MWMAuthorizationCommon.h"
#import "MWMNetworkPolicy+UI.h"
#import "MWMSettings.h"

#include "base/assert.hpp"
#include "base/logging.hpp"
#include "editor/server_api.hpp"

NSNotificationName const MWMOSMUserProfileDidChangeNotification = @"MWMOSMUserProfileDidChange";

namespace osm_auth_ios
{

NSString * const kOSMRequestToken = @"OSMRequestToken";    // Unused after migration from OAuth1 to OAuth2
NSString * const kOSMRequestSecret = @"OSMRequestSecret";  // Unused after migration from OAuth1 to OAuth2
NSString * const kAuthNeedCheck = @"AuthNeedCheck";
NSString * const kOSMAuthToken = @"OSMAuthToken";
NSString * const kOSMUserName = @"UDOsmUserName";
NSString * const kOSMChangesetsCount = @"OSMUserChangesetsCount";

// Only the latest browser callback may finish sign-in. Credential changes invalidate it on main.
static std::string g_pendingCode;

using LoadPreferences = osm::UserPreferences (^)(NSString *);

static LoadPreferences const kLoadOSMPreferences =
    ^(NSString * token) { return osm::ServerApi06(osm::OsmOAuth::ServerAuth(token.UTF8String)).GetUserPreferences(); };

void RefreshOSMUserProfile(NSUserDefaults * defaults, MWMNetworkPolicy * policy, LoadPreferences load)
{
  NSString * token = [defaults stringForKey:kOSMAuthToken];
  if (!token.length)
    return;

  // Serialize refreshes so a slow request cannot overwrite a more recent count.
  static dispatch_queue_t const queue = dispatch_queue_create("app.organicmaps.osm-profile", DISPATCH_QUEUE_SERIAL);
  MWMBoolBlock refresh = ^(BOOL permitted) {
    if (!permitted)
      return;

    dispatch_async(queue, ^{
      if (![token isEqualToString:[defaults stringForKey:kOSMAuthToken]])
        return;
      try
      {
        auto const preferences = load(token);
        dispatch_async(dispatch_get_main_queue(), ^{
          if (![token isEqualToString:[defaults stringForKey:kOSMAuthToken]])
            return;
          [defaults setObject:@(preferences.m_displayName.c_str()) forKey:kOSMUserName];
          [defaults setInteger:preferences.m_changesets forKey:kOSMChangesetsCount];
          [NSNotificationCenter.defaultCenter postNotificationName:MWMOSMUserProfileDidChangeNotification
                                                            object:defaults];
        });
      }
      catch (std::exception const &)
      {
        // The exception can include the user's full profile.
        LOG(LWARNING, ("Can't load user preferences from OSM server"));
      }
    });
  };

  if (policy)
    [policy callOnlineApi:refresh];
  else
    refresh(YES);  // Part of the online sign-in flow.
}

void RefreshOSMUserProfile()
{
  RefreshOSMUserProfile(NSUserDefaults.standardUserDefaults, MWMNetworkPolicy.sharedPolicy, kLoadOSMPreferences);
}

void AuthorizationStoreCredentials(std::string const & oauthToken)
{
  ASSERT(NSThread.isMainThread, ());
  g_pendingCode.clear();
  NSUserDefaults * ud = NSUserDefaults.standardUserDefaults;
  [ud setObject:@(oauthToken.c_str()) forKey:kOSMAuthToken];
  [ud removeObjectForKey:kOSMUserName];
  [ud removeObjectForKey:kOSMChangesetsCount];
  // The profile can be reopened while the sign-in request is in flight.
  [NSNotificationCenter.defaultCenter postNotificationName:MWMOSMUserProfileDidChangeNotification object:ud];
  RefreshOSMUserProfile(ud, nil, kLoadOSMPreferences);
}

void ExchangeOAuth2Code(std::string code, std::string (^exchange)(std::string const &), void (^completion)(BOOL))
{
  ASSERT(NSThread.isMainThread, ());
  if (g_pendingCode == code)
    return;
  g_pendingCode = code;
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    std::string token;
    try
    {
      token = exchange(code);
    }
    catch (osm::OsmOAuth::OsmOAuthException const &)
    {
      // The exception can contain the server response.
      LOG(LWARNING, ("OpenStreetMap sign-in failed"));
    }
    dispatch_async(dispatch_get_main_queue(), ^{
      if (code != g_pendingCode)
        return;
      if (token.empty())
        g_pendingCode.clear();
      else
        AuthorizationStoreCredentials(token);
      completion(!token.empty());
    });
  });
}

void AuthorizationStoreCredentialsWithOauth2Code(std::string code, void (^completion)(BOOL))
{
  ExchangeOAuth2Code(std::move(code),
                     ^(std::string const & value) { return osm::OsmOAuth::ServerAuth().FinishAuthorization(value); },
                     completion);
}

BOOL AuthorizationHaveOAuth1Credentials()
{
  NSUserDefaults * ud = NSUserDefaults.standardUserDefaults;
  NSString * requestToken = [ud stringForKey:kOSMRequestToken];
  NSString * requestSecret = [ud stringForKey:kOSMRequestSecret];
  return requestToken.length && requestSecret.length;
}

void AuthorizationClearOAuth1Credentials()
{
  NSUserDefaults * ud = NSUserDefaults.standardUserDefaults;
  [ud removeObjectForKey:kOSMRequestToken];
  [ud removeObjectForKey:kOSMRequestSecret];
}

BOOL AuthorizationHaveCredentials()
{
  NSUserDefaults * ud = NSUserDefaults.standardUserDefaults;
  NSString * oauthToken = [ud stringForKey:kOSMAuthToken];
  return oauthToken.length;
}

void AuthorizationClearCredentials()
{
  ASSERT(NSThread.isMainThread, ());
  g_pendingCode.clear();
  NSUserDefaults * ud = NSUserDefaults.standardUserDefaults;
  [ud removeObjectForKey:kOSMAuthToken];
  [ud removeObjectForKey:kOSMRequestToken];
  [ud removeObjectForKey:kOSMRequestSecret];
  [ud removeObjectForKey:kOSMUserName];
  [ud removeObjectForKey:kOSMChangesetsCount];
}

std::string AuthorizationGetCredentials()
{
  NSUserDefaults * ud = NSUserDefaults.standardUserDefaults;
  NSString * oauthToken = [ud stringForKey:kOSMAuthToken];
  if (oauthToken)
    return std::string(oauthToken.UTF8String);
  return {};
}

void AuthorizationSetNeedCheck(BOOL needCheck)
{
  NSUserDefaults * ud = NSUserDefaults.standardUserDefaults;
  [ud setBool:needCheck forKey:kAuthNeedCheck];
}

BOOL AuthorizationIsNeedCheck()
{
  return [NSUserDefaults.standardUserDefaults boolForKey:kAuthNeedCheck];
}

NSString * OSMUserName()
{
  return [NSUserDefaults.standardUserDefaults stringForKey:kOSMUserName];
}

NSNumber * OSMUserChangesetsCount()
{
  return [NSUserDefaults.standardUserDefaults objectForKey:kOSMChangesetsCount];
}

}  // namespace osm_auth_ios
