@testable import Organic_Maps__Debug_
import XCTest

final class LanesViewTests: XCTestCase {
  private static let directions: [RouteLaneDirection] = [
    .reverseLeft, .sharpLeft, .left, .mergeToLeft, .slightLeft, .through,
    .slightRight, .mergeToRight, .right, .sharpRight, .reverseRight,
  ]

  private func lanes(_ count: Int) -> [RouteLane] {
    (0 ..< count).map { RouteLane(directions: [.through], recommendedDirection: $0 == 0 ? .through : .none) }
  }

  /// Opacity of every pixel, from the top left corner.
  private func alpha(_ lanes: [RouteLane], width: Int, height: Int) throws -> [[UInt8]] {
    try alpha(LanesRenderer.image(for: lanes, size: CGSize(width: width, height: height), color: .white),
              width: width, height: height)
  }

  private func alpha(_ image: UIImage, width: Int, height: Int) throws -> [[UInt8]] {
    var pixels = [UInt8](repeating: 0, count: width * height)
    let context = try XCTUnwrap(CGContext(data: &pixels, width: width, height: height, bitsPerComponent: 8,
                                          bytesPerRow: width, space: CGColorSpaceCreateDeviceGray(),
                                          bitmapInfo: CGImageAlphaInfo.none.rawValue))
    try context.draw(XCTUnwrap(image.cgImage), in: CGRect(x: 0, y: 0, width: width, height: height))
    return (0 ..< height).map { Array(pixels[$0 * width ..< ($0 + 1) * width]) }
  }

  func testVisibility() {
    let view = LanesView(frame: .zero)
    XCTAssertTrue(view.isHidden)
    view.lanes = lanes(2)
    XCTAssertFalse(view.isHidden)
    view.lanes = []
    XCTAssertTrue(view.isHidden)
  }

  func testWidthGrowsWithLanes() {
    let view = LanesView(frame: .zero)
    view.lanes = lanes(2)
    let two = view.intrinsicContentSize
    view.lanes = lanes(5)
    let five = view.intrinsicContentSize
    XCTAssertGreaterThan(five.width, two.width)
    XCTAssertEqual(five.height, two.height)
  }

  func testEveryDirectionIsDrawn() throws {
    for direction in Self.directions {
      let recommended = try alpha([RouteLane(directions: [direction], recommendedDirection: direction)], width: 48, height: 48)
      let other = try alpha([RouteLane(directions: [direction], recommendedDirection: .none)], width: 48, height: 48)
      let recommendedMax = try XCTUnwrap(recommended.joined().max())
      let otherMax = try XCTUnwrap(other.joined().max())
      XCTAssertGreaterThan(recommendedMax, 240, "\(direction)")
      XCTAssertGreaterThan(otherMax, 0, "\(direction)")
      XCTAssertLessThan(otherMax, recommendedMax, "\(direction)")
    }
  }

  func testPreferredLaneHasTile() throws {
    // The tile covers the corner, which no arrow reaches.
    for (isPreferred, showsPreferred) in [(false, true), (true, false), (true, true)] {
      let lane = RouteLane(directions: [.through], recommendedDirection: .through, isPreferred: isPreferred)
      let image = LanesRenderer.image(for: [lane], size: CGSize(width: 48, height: 48), color: .white,
                                      showsPreferred: showsPreferred)
      let pixels = try alpha(image, width: 48, height: 48)
      XCTAssertEqual(pixels[6][6] > 100, isPreferred && showsPreferred)
    }
  }

  func testWideRoadFitsImage() throws {
    for count in [1, 2, 6, 8, 12, 20] {
      let rows = try alpha((0 ..< count).map { _ in
        RouteLane(directions: [.through], recommendedDirection: .through)
      }, width: 240, height: 36)
      // The middle row crosses the stem of every lane.
      let row = rows[18].map { $0 > 60 }
      let stems = zip([false] + row, row).filter { !$0 && $1 }.count
      XCTAssertEqual(stems, count)
      XCTAssertFalse(row[0])
      XCTAssertFalse(row[239])
    }
  }

  func testAnglesAreSymmetric() {
    for (left, right) in zip(Self.directions, Self.directions.reversed()) {
      XCTAssertEqual(left.angle, -right.angle)
    }
  }
}
