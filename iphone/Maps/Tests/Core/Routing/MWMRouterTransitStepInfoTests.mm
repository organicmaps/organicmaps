#import <XCTest/XCTest.h>

#import "MWMRouterTransitStepInfo+Core.h"

#include "map/transit/transit_display.hpp"

@interface MWMRouterTransitStepInfoTests : XCTestCase
@end

@implementation MWMRouterTransitStepInfoTests

- (void)testSupportedTransitModesKeepTheirPresentationTypeAndMetadata
{
  struct Case
  {
    TransitType m_coreType;
    MWMRouterTransitType m_expectedType;
  };
  Case const cases[] = {
      {TransitType::IntermediatePoint, MWMRouterTransitTypeIntermediatePoint},
      {TransitType::Pedestrian, MWMRouterTransitTypePedestrian},
      {TransitType::Subway, MWMRouterTransitTypeSubway},
      {TransitType::Train, MWMRouterTransitTypeTrain},
      {TransitType::LightRail, MWMRouterTransitTypeLightRail},
      {TransitType::Monorail, MWMRouterTransitTypeMonorail},
      {TransitType::Tram, MWMRouterTransitTypeTram},
      {TransitType::Bus, MWMRouterTransitTypeBus},
      {TransitType::Ferry, MWMRouterTransitTypeFerry},
      {TransitType::CableTram, MWMRouterTransitTypeCableTram},
      {TransitType::AerialLift, MWMRouterTransitTypeAerialLift},
      {TransitType::Funicular, MWMRouterTransitTypeFunicular},
      {TransitType::Trolleybus, MWMRouterTransitTypeBus},
      {TransitType::AirService, MWMRouterTransitTypeAirService},
      {TransitType::WaterService, MWMRouterTransitTypeWaterService},
  };
  for (auto const & test : cases)
  {
    bool const ride = test.m_coreType != TransitType::Pedestrian && test.m_coreType != TransitType::IntermediatePoint;
    TransitStepInfo info{.m_type = test.m_coreType,
                         .m_distanceStr = "42",
                         .m_distanceUnitsSuffix = "m",
                         .m_number = ride ? "12" : "",
                         .m_intermediateIndex = test.m_coreType == TransitType::IntermediatePoint ? 2 : 0};
    auto step = [[MWMRouterTransitStepInfo alloc] initWithStepInfo:info];

    XCTAssertEqual(step.type, test.m_expectedType, @"%s", DebugPrint(test.m_coreType).c_str());
    XCTAssertEqualObjects(step.number, ride ? @"12" : @"");
    XCTAssertEqualObjects(step.distance, @"42");
    XCTAssertEqualObjects(step.distanceUnits, @"m");
    XCTAssertEqual(step.intermediateIndex, info.m_intermediateIndex);
  }
}

@end
