#import "CLLocation+Mercator.h"
#import "MWMLocationManager.h"
#import "SearchResult+Core.h"
#import "SwiftBridge.h"

#import <CoreApi/MWMBookmark.h>
#import <CoreApi/MWMBookmarksManager.h>

#import "platform/distance.hpp"
#import "platform/localization.hpp"

#include "map/bookmark_helpers.hpp"

#import "geometry/mercator.hpp"

#include <string>

@implementation SearchResult

- (NSString *)subtitleText
{
  // Keep the display label out of addressText because route points save it.
  return _isBookmark ? [NSString stringWithFormat:@"%@ • %@", _infoText, _addressText] : _addressText;
}

- (instancetype)initWithTitleText:(NSString *)titleText type:(SearchItemType)type suggestion:(NSString *)suggestion
{
  self = [super init];
  if (self)
  {
    _titleText = titleText;
    _itemType = type;
    _suggestion = suggestion;
  };
  return self;
}

@end

@implementation SearchResult (Core)

- (instancetype)initWithResult:(search::Result const &)result index:(NSUInteger)index
{
  self = [super init];
  if (self)
  {
    _index = index;
    std::string const localizedFeatureType = result.GetLocalizedFeatureType();
    _titleText = result.GetString().empty() ? @(localizedFeatureType.c_str()) : @(result.GetString().c_str());
    _addressText = @(result.GetAddress().c_str());
    _infoText = @(result.GetFeatureDescription(localizedFeatureType).c_str());
    bool const isSuggest = result.IsSuggest();
    _itemType = isSuggest ? SearchItemTypeSuggestion : SearchItemTypeRegular;
    if (isSuggest)
      _suggestion = @(result.GetSuggestionString().c_str());

    _distanceText = nil;
    if (result.HasPoint())
    {
      auto const center = result.GetFeatureCenter();
      _point = CGPointMake(center.x, center.y);
      auto const [centerLat, centerLon] = mercator::ToLatLon(center);
      _coordinate = CLLocationCoordinate2DMake(centerLat, centerLon);

      CLLocation * lastLocation = [MWMLocationManager lastLocation];
      if (lastLocation)
      {
        double const distanceM = mercator::DistanceOnEarth(lastLocation.mercator, center);
        std::string const distanceStr = platform::Distance::CreateFormatted(distanceM).ToString();
        _distanceText = @(distanceStr.c_str());
      }
    }

    switch (result.IsOpenNow())
    {
    case osm::Yes:
    {
      int const minutes = result.GetMinutesUntilClosed();
      if (minutes < 60)
      {  // less than 1 hour
        _openStatusColor = UIColor.systemYellowColor;
        NSString * time = [NSString stringWithFormat:@"%d %@", minutes, L(@"minute")];
        _openStatusText = [NSString stringWithFormat:L(@"closes_in"), time];
      }
      else
      {
        _openStatusColor = UIColor.systemGreenColor;
        _openStatusText = L(@"editor_time_open");
      }
      break;
    }
    case osm::No:
    {
      int const minutes = result.GetMinutesUntilOpen();
      if (minutes < 60)
      {  // less than 1 hour
        NSString * time = [NSString stringWithFormat:@"%d %@", minutes, L(@"minute")];
        _openStatusText = [NSString stringWithFormat:L(@"opens_in"), time];
      }
      else
      {
        _openStatusText = L(@"closed");
      }
      _openStatusColor = UIColor.systemRedColor;
      break;
    }
    case osm::Unknown:
    {
      _openStatusText = nil;
      _openStatusColor = UIColor.clearColor;
      break;
    }
    }

    _isPopularHidden = YES;  // Restore logic in the future when popularity is available.
    _isPureSuggest = result.GetResultType() == search::Result::Type::PureSuggest;

    NSMutableArray<NSValue *> * ranges = [NSMutableArray array];
    size_t const rangesCount = result.GetHighlightRangesCount();
    for (size_t i = 0; i < rangesCount; ++i)
    {
      auto const & range = result.GetHighlightRange(i);
      NSRange nsRange = NSMakeRange(range.first, range.second);
      [ranges addObject:[NSValue valueWithRange:nsRange]];
    }
    _highlightRanges = [ranges copy];

    _isBookmark = result.GetResultType() == search::Result::Type::Bookmark;
    if (_isBookmark)
    {
      // A later batch can still contain a bookmark deleted since the first results.
      auto const bookmarkId = result.GetBookmarkId();
      MWMBookmarksManager * manager = MWMBookmarksManager.sharedManager;
      MWMBookmark * bookmark = [manager hasBookmark:bookmarkId] ? [manager bookmarkWithId:bookmarkId] : nil;
      _iconImageName = bookmark.bookmarkIconName ?: @"ic_bm_none";
      _bookmarkColor = bookmark.bookmarkColor;
    }
    else if (result.GetResultType() == search::Result::Type::Feature)
    {
      auto const bookmarkImage = GetBookmarkMatchInfo(result.GetFeatureType()).m_icon;
      _iconImageName =
          [NSString stringWithFormat:@"%@%@", @"ic_bm_", [@(kml::ToString(bookmarkImage).c_str()) lowercaseString]];
    }
  }
  return self;
}

@end
