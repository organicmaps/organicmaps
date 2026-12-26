#import "ElevationProfileData+Core.h"

static ElevationDifficulty convertDifficulty(uint8_t difficulty)
{
  switch (difficulty)
  {
  case ElevationInfo::Difficulty::Easy: return ElevationDifficulty::ElevationDifficultyEasy;
  case ElevationInfo::Difficulty::Medium: return ElevationDifficulty::ElevationDifficultyMedium;
  case ElevationInfo::Difficulty::Hard: return ElevationDifficulty::ElevationDifficultyHard;
  case ElevationInfo::Difficulty::Unknown: return ElevationDifficulty::ElevationDifficultyDisabled;
  }
  return ElevationDifficulty::ElevationDifficultyDisabled;
}

@implementation ElevationProfileData

@end

@implementation ElevationProfileData (Core)

- (instancetype)initWithTrackId:(MWMTrackID)trackId elevationInfo:(ElevationInfo const &)elevationInfo
{
  self = [super init];
  if (self)
  {
    _trackId = trackId;
    _difficulty = convertDifficulty(elevationInfo.GetDifficulty());
    [ElevationProfileData fillPoints:&_points segmentDistances:&_segmentDistances fromElevationInfo:elevationInfo];
    _isTrackRecording = false;
  }
  return self;
}

- (instancetype)initWithElevationInfo:(ElevationInfo const &)elevationInfo
{
  self = [super init];
  if (self)
  {
    _difficulty = convertDifficulty(elevationInfo.GetDifficulty());
    [ElevationProfileData fillPoints:&_points segmentDistances:&_segmentDistances fromElevationInfo:elevationInfo];
    _isTrackRecording = true;
  }
  return self;
}

+ (void)fillPoints:(NSArray<ElevationHeightPoint *> * __strong *)outPoints
     segmentDistances:(NSArray<NSNumber *> * __strong *)outSegmentDistances
    fromElevationInfo:(ElevationInfo const &)elevationInfo
{
  NSMutableArray<ElevationHeightPoint *> * points = [NSMutableArray arrayWithCapacity:elevationInfo.GetSize()];
  elevationInfo.ForEachPoint([&](double distance, geometry::Altitude altitude)
  { [points addObject:[[ElevationHeightPoint alloc] initWithDistance:distance altitude:altitude]]; });

  NSMutableArray<NSNumber *> * distances = [NSMutableArray array];
  size_t firstPoint = 0;
  for (auto const & line : elevationInfo.GetLines())
  {
    if (firstPoint > 0)
      [distances addObject:@(points[firstPoint].distance)];
    firstPoint += line.size();
  }

  *outPoints = points;
  *outSegmentDistances = distances;
}

@end
