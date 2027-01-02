import CarPlay

enum CarPlayLaneMapper {
  /// The maximum size of a maneuver symbol shown without an instruction.
  private static let symbolSize = CGSize(width: 120, height: 18)

  /// CarPlay has no API to show lanes on the main screen, so they are a symbol in an extra maneuver row.
  static func maneuver(for lanes: [RouteLane]) -> CPManeuver? {
    guard !lanes.isEmpty else { return nil }
    let symbol = LanesRenderer.image(for: lanes, size: symbolSize, color: .white)
    let maneuver = CPManeuver()
    maneuver.userInfo = CPConstants.Maneuvers.lanes
    maneuver.instructionVariants = []
    maneuver.symbolImage = symbol.withRenderingMode(.alwaysOriginal) // always white on green
    let template = LanesRenderer.image(for: lanes, size: symbolSize, color: .white, showsPreferred: false)
    maneuver.dashboardSymbolImage = template.withRenderingMode(.alwaysTemplate) // black/white on transparent
    return maneuver
  }

  /// Lane metadata for the vehicle's instrument cluster and HUD.
  @available(iOS 18.0, *)
  static func guidance(for lanes: [RouteLane], instructionVariants: [String]) -> CPLaneGuidance {
    let guidance = CPLaneGuidance()
    // Without preferred lanes all recommended ones are equally good.
    let hasPreferred = lanes.contains { $0.isPreferred }
    guidance.lanes = lanes.map { makeLane($0, isPreferred: $0.isPreferred || !hasPreferred) }
    guidance.instructionVariants = instructionVariants
    return guidance
  }

  @available(iOS 18.0, *)
  private static func makeLane(_ lane: RouteLane, isPreferred: Bool) -> CPLane {
    let highlighted = lane.isRecommended ? lane.recommendedDirection.angle : nil
    var angles = [Double]()
    for angle in lane.directions.map(\.angle) where angle != highlighted && !angles.contains(angle) {
      angles.append(angle)
    }
    let measurements = angles.map(measurement)
    guard let highlighted else { return CPLane(angles: measurements) }
    return CPLane(angles: measurements, highlightedAngle: measurement(highlighted), isPreferred: isPreferred)
  }

  private static func measurement(_ degrees: Double) -> Measurement<UnitAngle> {
    Measurement(value: degrees, unit: .degrees)
  }
}
