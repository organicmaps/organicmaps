#include "testing/testing.hpp"

#include "editor/osm_auth.hpp"

#include "platform/http_client.hpp"

#include <string>

namespace osm_auth
{
using osm::OsmOAuth;

char const * kValidOsmUser = "OrganicMapsTestUser";
char const * kValidOsmPassword = "12345678";
static constexpr char const * kInvalidOsmPassword = "123";

UNIT_TEST(OSM_Auth_InvalidLogin)
{
  OsmOAuth auth = OsmOAuth::DevServerAuth();
  bool result;
  TEST_NO_THROW(result = auth.AuthorizePassword(kValidOsmUser, kInvalidOsmPassword), ());
  TEST_EQUAL(result, false, ("invalid password"));
  TEST(!auth.IsAuthorized(), ("Should not be authorized."));
}

UNIT_TEST(OSM_Auth_Login)
{
  OsmOAuth auth = OsmOAuth::DevServerAuth();
  bool result;
  TEST_NO_THROW(result = auth.AuthorizePassword(kValidOsmUser, kValidOsmPassword), ());
  TEST_EQUAL(result, true, ("login to test server"));
  TEST(auth.IsAuthorized(), ("Should be authorized."));
  OsmOAuth::Response const perm = auth.Request("/permissions");
  TEST_EQUAL(perm.first, OsmOAuth::HTTP::OK, ("permission request ok"));
  TEST_NOT_EQUAL(perm.second.find("write_api"), std::string::npos, ("can write to api"));
}

UNIT_TEST(OSM_Auth_ForgotPassword)
{
  // The app opens this page in a browser. Submitting the form would send a reset email.
  platform::HttpClient request(OsmOAuth::DevServerAuth().GetResetPasswordURL());
  TEST(request.RunHttpRequest(), (request.UrlRequested(), request.ErrorCode()));
  TEST_EQUAL(request.ErrorCode(), OsmOAuth::HTTP::OK, (request.UrlRequested()));

  auto const & html = request.ServerResponse();
  auto const action = html.find(R"(action="/user/forgot-password")");
  auto const formEnd = html.find("</form>", action);
  TEST_NOT_EQUAL(formEnd, std::string::npos, ("Missing password reset form"));
  TEST_LESS(html.find(R"(name="email")", action), formEnd, ("Missing email field"));
}
}  // namespace osm_auth
