#include "editor/osm_auth.hpp"

namespace osm_auth_ios
{

void AuthorizationStoreCredentials(std::string const & oauthToken);
void AuthorizationStoreCredentialsWithOauth2Code(std::string code, void (^completion)(BOOL));
BOOL AuthorizationHaveOAuth1Credentials();
void AuthorizationClearOAuth1Credentials();
BOOL AuthorizationHaveCredentials();
void AuthorizationClearCredentials();
// Returns an empty token when signed out.
std::string AuthorizationGetCredentials();

void AuthorizationSetNeedCheck(BOOL needCheck);
BOOL AuthorizationIsNeedCheck();
/// Cached values are absent until the first successful profile request.
NSString * OSMUserName();
NSNumber * OSMUserChangesetsCount();
void RefreshOSMUserProfile();

}  // namespace osm_auth_ios
