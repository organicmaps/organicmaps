import CarPlay
@testable import Organic_Maps__Debug_
import XCTest

final class CarPlayLaneMapperTests: XCTestCase {
  func testLaneDirections() {
    let cases: [([RouteLaneDirection], RouteLaneDirection, [RouteLaneDirection])] = [
      ([], .none, [.through]),
      ([.none], .none, [.through]),
      // An untagged lane shows the direction recommended by the core.
      ([.none], .right, [.right]),
      ([.left, .through], .through, [.left, .through]),
      ([.reverseLeft, .reverseRight], .none, [.reverseLeft]),
      ([.reverseLeft, .reverseRight], .reverseRight, [.reverseRight]),
    ]
    for (directions, recommended, expected) in cases {
      let lane = RouteLane(directions: directions, recommendedDirection: recommended)
      XCTAssertEqual(lane.directions, expected)
      XCTAssertEqual(lane.isRecommended, recommended != .none)
    }
  }

  func testLaneManeuver() throws {
    XCTAssertNil(CarPlayLaneMapper.maneuver(for: []))

    let lanes = [RouteLane(directions: [.left], recommendedDirection: .none),
                 RouteLane(directions: [.through, .right], recommendedDirection: .right)]
    let maneuver = try XCTUnwrap(CarPlayLaneMapper.maneuver(for: lanes))
    XCTAssertEqual(maneuver.userInfo as? String, CPConstants.Maneuvers.lanes)
    XCTAssertTrue(maneuver.instructionVariants.isEmpty)
    XCTAssertEqual(maneuver.symbolImage?.size, CGSize(width: 120, height: 18))
  }

  @available(iOS 18.0, *)
  func testLaneGuidance() {
    let lanes = [RouteLane(directions: [.slightLeft, .mergeToLeft], recommendedDirection: .none),
                 RouteLane(directions: [.through, .right], recommendedDirection: .right)]
    let guidance = CarPlayLaneMapper.guidance(for: lanes, instructionVariants: ["Main Street"])

    XCTAssertEqual(guidance.instructionVariants, ["Main Street"])
    XCTAssertEqual(guidance.lanes.count, 2)
    XCTAssertEqual(guidance.lanes[0].status, .notGood)
    XCTAssertEqual(guidance.lanes[0].angles.map(\.value), [-45])
    XCTAssertNil(guidance.lanes[0].highlightedAngle)
    XCTAssertEqual(guidance.lanes[1].status, .preferred)
    XCTAssertEqual(guidance.lanes[1].angles.map(\.value), [0])
    XCTAssertEqual(guidance.lanes[1].highlightedAngle?.value, 90)
  }

  @available(iOS 18.0, *)
  func testPreferredLaneGuidance() {
    let lanes = [RouteLane(directions: [.through], recommendedDirection: .none),
                 RouteLane(directions: [.right], recommendedDirection: .right),
                 RouteLane(directions: [.right], recommendedDirection: .right, isPreferred: true)]
    let guidance = CarPlayLaneMapper.guidance(for: lanes, instructionVariants: [])
    XCTAssertEqual(guidance.lanes.map(\.status), [.notGood, .good, .preferred])
  }
}
