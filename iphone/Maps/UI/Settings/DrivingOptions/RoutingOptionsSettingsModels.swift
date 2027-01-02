enum RoutingOptionsSettingsSection: String {
  case options
  case speedLimit
  case optimization
}

enum RoutingOption: String {
  case routeOptimization
  case tollRoads
  case unpavedRoads
  case ferryCrossings
  case motorways
  case steps
  case difficultTrails
  case maxSpeed
  case maxSpeedError
}

extension RoutingOption {
  static let avoidanceOptions: [RoutingOption] = [.tollRoads, .unpavedRoads, .ferryCrossings, .motorways, .steps, .difficultTrails]

  func isSupported(in options: RoutingOptions) -> Bool {
    switch self {
    case .routeOptimization: return true
    case .tollRoads: return options.supportedOptions.contains(.toll)
    case .unpavedRoads: return options.supportedOptions.contains(.dirty)
    case .ferryCrossings: return options.supportedOptions.contains(.ferry)
    case .motorways: return options.supportedOptions.contains(.motorway)
    case .steps: return options.supportedOptions.contains(.steps)
    case .difficultTrails: return options.supportedOptions.contains(.difficultTrail)
    case .maxSpeed, .maxSpeedError: return options.routerType == .vehicle
    }
  }

  var title: String {
    switch self {
    case .routeOptimization: return L("route_optimization")
    case .tollRoads: return L("avoid_tolls")
    case .unpavedRoads: return L("avoid_unpaved")
    case .ferryCrossings: return L("avoid_ferry")
    case .motorways: return L("avoid_motorways")
    case .steps: return L("avoid_steps")
    case .difficultTrails: return L("avoid_difficult_trails")
    case .maxSpeed: return L("maximum_speed_limit")
    case .maxSpeedError: return ""
    }
  }

  func isEnabled(in options: RoutingOptions) -> Bool {
    switch self {
    case .maxSpeed, .maxSpeedError: return options.maxSpeedKMpH > 0
    default: return options[keyPath: routingOptionsKeyPath]
    }
  }

  func setEnabled(_ enabled: Bool, in options: RoutingOptions) {
    switch self {
    case .maxSpeed, .maxSpeedError: break
    default: options[keyPath: routingOptionsKeyPath] = enabled
    }
  }

  private var routingOptionsKeyPath: ReferenceWritableKeyPath<RoutingOptions, Bool> {
    switch self {
    case .routeOptimization: return \.routeOptimizationEnabled
    case .tollRoads: return \.avoidToll
    case .unpavedRoads: return \.avoidDirty
    case .ferryCrossings: return \.avoidFerry
    case .motorways: return \.avoidMotorway
    case .steps: return \.avoidSteps
    case .difficultTrails: return \.avoidDifficultTrails
    case .maxSpeed, .maxSpeedError: fatalError("maxSpeed is not a boolean option")
    }
  }
}

enum MaxSpeedLimitInput {
  static let kmPerMile = 1.609344

  enum ParseResult: Equatable {
    case noLimit
    case valid(kmph: Double)
    case invalid
  }

  static func validRange(for units: Units) -> ClosedRange<Int> {
    switch units {
    case .imperial:
      let minMph = Int((RoutingOptions.minMaxSpeedKMpH / kmPerMile).rounded(.up))
      let maxMph = Int((RoutingOptions.maxMaxSpeedKMpH / kmPerMile).rounded(.down))
      return minMph ... maxMph
    case .metric:
      return Int(RoutingOptions.minMaxSpeedKMpH) ... Int(RoutingOptions.maxMaxSpeedKMpH)
    @unknown default:
      return Int(RoutingOptions.minMaxSpeedKMpH) ... Int(RoutingOptions.maxMaxSpeedKMpH)
    }
  }

  static func unitLabel(for units: Units) -> String {
    units == .imperial ? L("miles_per_hour") : L("kilometers_per_hour")
  }

  static func format(speedKMpH: Double, units: Units) -> String {
    guard speedKMpH > 0 else { return "" }
    let displayValue = units == .imperial ? lround(speedKMpH / kmPerMile) : lround(speedKMpH)
    return "\(displayValue)"
  }

  static func parse(_ text: String, units: Units) -> ParseResult {
    let trimmed = text.trimmingCharacters(in: .whitespacesAndNewlines)
    if trimmed.isEmpty {
      return .noLimit
    }
    guard let value = Int(trimmed), validRange(for: units).contains(value) else {
      return .invalid
    }
    let kmph = units == .imperial ? Double(value) * kmPerMile : Double(value)
    return .valid(kmph: kmph)
  }
}

struct RoutingOptionsSettingsState {
  let options: RoutingOptions
  let canChangeOptimization: Bool
  var maxSpeedText: String
  var isMaxSpeedValid: Bool
  let measurementUnits: Units

  init(options: RoutingOptions,
       canChangeOptimization: Bool,
       maxSpeedText: String? = nil,
       isMaxSpeedValid: Bool = true,
       measurementUnits: Units = Settings.measurementUnits()) {
    self.options = options
    self.canChangeOptimization = canChangeOptimization
    self.measurementUnits = measurementUnits
    self.maxSpeedText = maxSpeedText ?? MaxSpeedLimitInput.format(speedKMpH: options.maxSpeedKMpH,
                                                                  units: measurementUnits)
    self.isMaxSpeedValid = isMaxSpeedValid
  }
}

typealias RoutingOptionsSettingsViewController = SettingsViewController<RoutingOptionsSettingsSection, RoutingOption>
typealias RoutingOptionsSettingsSectionViewModel = SettingsSectionViewModel<RoutingOptionsSettingsSection, RoutingOption>
typealias RoutingOptionsSettingsItemViewModel = SettingsItemViewModel<RoutingOption>

extension MWMRouterType {
  var hasRoutingSettings: Bool {
    // Transit exposes global optimization without introducing road avoidances.
    self != .ruler
  }

  var routingOptionsTitle: String {
    switch self {
    case .vehicle: return L("routing_options_driving")
    case .bicycle: return L("routing_options_cycling")
    case .pedestrian: return L("routing_options_walking")
    default: return L("driving_options_title")
    }
  }
}
