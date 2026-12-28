#import "DeepLinkParser.h"
#include <CoreApi/Framework.h>
#import "DeepLinkSearchData.h"

#import "map/mwm_url.hpp"

static inline DeeplinkUrlType deeplinkUrlType(url_scheme::ParsedMapApi::UrlType type)
{
  using namespace url_scheme;
  switch (type)
  {
  case ParsedMapApi::UrlType::Incorrect: return DeeplinkUrlTypeIncorrect;
  case ParsedMapApi::UrlType::Map: return DeeplinkUrlTypeMap;
  case ParsedMapApi::UrlType::Route: return DeeplinkUrlTypeRoute;
  case ParsedMapApi::UrlType::Search: return DeeplinkUrlTypeSearch;
  case ParsedMapApi::UrlType::Crosshair: return DeeplinkUrlTypeCrosshair;
  case ParsedMapApi::UrlType::OAuth2: return DeeplinkUrlTypeOAuth2;
  case ParsedMapApi::UrlType::Menu: return DeeplinkUrlTypeMenu;
  case ParsedMapApi::UrlType::Settings: return DeeplinkUrlTypeSettings;
  }
}

static bool IsLegacyRouteURL(NSURL * url)
{
  if ([url.host isEqualToString:@"route"])
    return true;
  // The parser also accepts route as the first path component after extra slashes.
  NSArray<NSString *> * path = url.pathComponents;
  return path.count > 1 && [path[1] isEqualToString:@"route"];
}

@implementation DeepLinkParser

+ (DeeplinkUrlType)parseAndSetApiURL:(NSURL *)url
{
  Framework & f = GetFramework();
  auto const type = deeplinkUrlType(f.ParseAndSetApiURL(url.absoluteString.UTF8String));
  // Legacy callers use the first query item and expect a literal '+' to survive.
  if (type == DeeplinkUrlTypeMap || type == DeeplinkUrlTypeSearch ||
      (type == DeeplinkUrlTypeRoute && IsLegacyRouteURL(url)))
  {
    NSURLComponents * components = [NSURLComponents componentsWithURL:url resolvingAgainstBaseURL:NO];
    NSString * backURL = @"";
    for (NSURLQueryItem * item in components.queryItems)
    {
      if ([item.name isEqualToString:@"backurl"])
      {
        backURL = item.value ?: @"";
        break;
      }
    }
    f.SetParsedBackUrl(backURL.UTF8String);
  }
  return type;
}

+ (void)executeMapApiRequest
{
  GetFramework().ExecuteMapApiRequest();
}

+ (void)addBookmarksFile:(NSURL *)url isTemporaryFile:(BOOL)isTemporaryFile
{
  GetFramework().AddBookmarksFile(url.path.UTF8String, isTemporaryFile);
}

@end
