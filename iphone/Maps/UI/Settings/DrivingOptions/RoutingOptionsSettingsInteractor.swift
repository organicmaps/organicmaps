final class RoutingOptionsSettingsInteractor {
  var presenter: RoutingOptionsSettingsPresenter?

  private let routingOptionsProvider: () -> RoutingOptions
  private let measurementUnitsProvider: () -> Units
  private var state: RoutingOptionsSettingsState?
  private var optimizationEnabledOnLoad = false

  init(routerType: MWMRouterType,
       routingOptionsProvider: (() -> RoutingOptions)? = nil,
       measurementUnitsProvider: @escaping () -> Units = { Settings.measurementUnits() }) {
    self.routingOptionsProvider = routingOptionsProvider ?? { RoutingOptions(routerType: routerType) }
    self.measurementUnitsProvider = measurementUnitsProvider
  }

  /// The router type outlives a closed Ruler route, so only an active one blocks the switch.
  private var canChangeOptimization: Bool {
    !MWMRouter.isOnRoute() && (!MWMRouter.isRoutingActive() || MWMRouter.type() != .ruler)
  }

  func loadSettings() {
    let options = routingOptionsProvider()
    let units = measurementUnitsProvider()
    let state = RoutingOptionsSettingsState(options: options,
                                            canChangeOptimization: canChangeOptimization,
                                            measurementUnits: units)
    optimizationEnabledOnLoad = state.options.routeOptimizationEnabled
    self.state = state
    present(state, animatingDifferences: false)
  }

  private func set(_ option: RoutingOption, enabled: Bool) {
    guard let currentState = state else { return }
    // CarPlay can change avoidance options while this screen is open. Preserve those changes when saving.
    let options = routingOptionsProvider()
    // Navigation can start while the screen is open (e.g. from CarPlay): recheck it and refresh the switch.
    let state = RoutingOptionsSettingsState(options: options,
                                            canChangeOptimization: canChangeOptimization,
                                            maxSpeedText: currentState.maxSpeedText,
                                            isMaxSpeedValid: currentState.isMaxSpeedValid,
                                            measurementUnits: currentState.measurementUnits)
    if option != .routeOptimization || state.canChangeOptimization {
      option.setEnabled(enabled, in: options)
      // Optimization persists in its setter; only avoidance options need saving.
      if option != .routeOptimization {
        options.save()
      }
    }
    self.state = state
    present(state, animatingDifferences: false)
  }

  private func updateMaxSpeedText(_ text: String, trim: Bool, updateRoute: Bool) {
    guard var state else { return }
    let normalizedText = trim ? text.trimmingCharacters(in: .whitespacesAndNewlines) : text
    let result = MaxSpeedLimitInput.parse(normalizedText, units: state.measurementUnits)
    let isValid = result != .invalid

    switch result {
    case .noLimit:
      state.options.maxSpeedKMpH = 0.0
    case .valid(let kmph):
      state.options.maxSpeedKMpH = kmph
    case .invalid:
      break
    }

    let textChanged = state.maxSpeedText != normalizedText
    let validityChanged = state.isMaxSpeedValid != isValid
    state.maxSpeedText = normalizedText
    state.isMaxSpeedValid = isValid
    self.state = state

    if textChanged || validityChanged {
      present(state, reconfiguredItems: [.maxSpeed], animatingDifferences: false)
    }
    if updateRoute && isValid {
      MWMRouter.updateRoute()
    }
  }

  /// Optimizes the route once after leaving the screen, if the final selection turned optimization on.
  private func applyOptimization() {
    guard let options = state?.options, options.routeOptimizationEnabled, !optimizationEnabledOnLoad else { return }
    MWMRouter.optimizeRoutePointsAndRebuild()
  }

  private func present(_ state: RoutingOptionsSettingsState,
                       reconfiguredItems: [RoutingOption] = [],
                       animatingDifferences: Bool = true) {
    presenter?.present(state,
                       reconfiguredItems: reconfiguredItems,
                       animatingDifferences: animatingDifferences)
  }
}

extension RoutingOptionsSettingsInteractor: SettingsViewControllerInteractor {
  typealias Section = RoutingOptionsSettingsSection
  typealias Item = RoutingOption

  func handle(_ action: SettingsViewControllerAction<RoutingOption>) {
    switch action {
    case .didLoad:
      loadSettings()
    case .didChangeSwitch(let item, isOn: let isOn):
      set(item, enabled: isOn)
    case .didChangeText(.maxSpeed, text: let text):
      updateMaxSpeedText(text, trim: false, updateRoute: false)
    case .didEndEditingText(.maxSpeed, text: let text):
      updateMaxSpeedText(text, trim: true, updateRoute: true)
    case .didDisappear:
      MWMRouter.updateRoute()
      applyOptimization()
    default:
      break
    }
  }
}
