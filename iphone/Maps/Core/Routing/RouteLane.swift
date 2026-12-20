/// > Warning: The order of cases must match the native ``routing::turns::lanes::LaneWay`` enum.
@objc(MWMRouteLaneDirection)
enum RouteLaneDirection: Int {
  case none
  case reverseLeft
  case sharpLeft
  case left
  case mergeToLeft
  case slightLeft
  case through
  case slightRight
  case mergeToRight
  case right
  case sharpRight
  case reverseRight

  /// Degrees clockwise from the driving direction.
  var angle: Double {
    switch self {
    case .none, .through: return 0
    case .slightRight, .mergeToRight: return 45
    case .right: return 90
    case .sharpRight: return 135
    case .reverseRight: return 180
    case .slightLeft, .mergeToLeft: return -45
    case .left: return -90
    case .sharpLeft: return -135
    case .reverseLeft: return -180
    }
  }
}

@objc(MWMRouteLane)
final class RouteLane: NSObject {
  /// All directions to show, never empty.
  let directions: [RouteLaneDirection]
  /// The direction to take from this lane, or `.none` if the lane should not be used.
  let recommendedDirection: RouteLaneDirection
  /// The best of the recommended lanes if another turn follows closely.
  let isPreferred: Bool

  var isRecommended: Bool { recommendedDirection != .none }

  init(directions: [RouteLaneDirection], recommendedDirection: RouteLaneDirection, isPreferred: Bool = false) {
    var directions = directions.filter { $0 != .none }
    if recommendedDirection != .none, !directions.contains(recommendedDirection) {
      directions.append(recommendedDirection)
    }
    // OSM doesn't specify the side of a U-turn, so the core reports both until one is recommended.
    if directions.contains(.reverseLeft), directions.contains(.reverseRight) {
      directions.removeAll { $0 == (recommendedDirection == .reverseRight ? .reverseLeft : .reverseRight) }
    }
    self.directions = directions.isEmpty ? [.through] : directions
    self.recommendedDirection = recommendedDirection
    self.isPreferred = isPreferred
  }

  @objc convenience init(rawDirections: [NSNumber], recommendedDirection: RouteLaneDirection, isPreferred: Bool) {
    self.init(directions: rawDirections.compactMap { RouteLaneDirection(rawValue: $0.intValue) },
              recommendedDirection: recommendedDirection,
              isPreferred: isPreferred)
  }

  override func isEqual(_ object: Any?) -> Bool {
    guard let other = object as? RouteLane else { return false }
    return directions == other.directions && recommendedDirection == other.recommendedDirection &&
      isPreferred == other.isPreferred
  }

  override var hash: Int {
    var hasher = Hasher()
    hasher.combine(directions)
    hasher.combine(recommendedDirection)
    hasher.combine(isPreferred)
    return hasher.finalize()
  }
}
