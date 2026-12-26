#include "editor/osm_auth.hpp"

namespace osm_auth_ios
{

void AuthorizationStoreCredentials(std::string const & oauthToken);
void AuthorizationStoreCredentialsWithOauth2Code(std::string const & oauth2Code);
BOOL AuthorizationHaveOAuth1Credentials();
void AuthorizationClearOAuth1Credentials();
BOOL AuthorizationHaveCredentials();
void AuthorizationClearCredentials();
// Returns an empty token when signed out.
std::string const AuthorizationGetCredentials();

void AuthorizationSetNeedCheck(BOOL needCheck);
BOOL AuthorizationIsNeedCheck();
/// Returns nil if not logged in.
NSString * OSMUserName();
/// Returns the cached count, or zero before the first successful refresh.
NSInteger OSMUserChangesetsCount();
void RefreshOSMUserProfile();

}  // namespace osm_auth_ios
