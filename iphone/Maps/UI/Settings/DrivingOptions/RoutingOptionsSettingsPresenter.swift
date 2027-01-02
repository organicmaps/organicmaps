final class RoutingOptionsSettingsPresenter {
  private weak var viewController: RoutingOptionsSettingsViewController?

  init(viewController: RoutingOptionsSettingsViewController) {
    self.viewController = viewController
  }

  func present(_ state: RoutingOptionsSettingsState,
               reconfiguredItems: [RoutingOption] = [],
               animatingDifferences: Bool = true) {
    viewController?.display(SettingsViewModel(title: state.options.routerType.routingOptionsTitle,
                                              sections: sections(from: state),
                                              reconfiguredItems: reconfiguredItems,
                                              animatingDifferences: animatingDifferences))
  }

  func sections(from state: RoutingOptionsSettingsState) -> [RoutingOptionsSettingsSectionViewModel] {
    let avoidances = RoutingOption.avoidanceOptions.filter { $0.isSupported(in: state.options) }
    var sections: [RoutingOptionsSettingsSectionViewModel] = []
    if !avoidances.isEmpty {
      sections.append(SettingsSectionViewModel(section: .options,
                                               items: avoidances.map { item($0, state: state) }))
    }

    if state.options.routerType == .vehicle {
      let unitLabel = MaxSpeedLimitInput.unitLabel(for: state.measurementUnits)
      let header = "\(L("maximum_speed_limit")) (\(unitLabel))"
      var speedItems = [
        SettingsItemViewModel<RoutingOption>(item: .maxSpeed,
                                             kind: .textField(text: state.maxSpeedText,
                                                              placeholder: L("speed_limit_none"),
                                                              isEnabled: true,
                                                              isValid: state.isMaxSpeedValid,
                                                              keyboardType: .numberPad)),
      ]
      if !state.isMaxSpeedValid {
        let range = MaxSpeedLimitInput.validRange(for: state.measurementUnits)
        let errorText = String(format: L("speed_limit_invalid_range"),
                               "\(range.lowerBound)",
                               "\(range.upperBound)",
                               unitLabel)
        speedItems.append(SettingsItemViewModel(item: .maxSpeedError, kind: .message(text: errorText)))
      }
      sections.append(SettingsSectionViewModel(section: .speedLimit,
                                               header: header,
                                               footer: L("speed_limit_description"),
                                               items: speedItems))
    }

    sections.append(SettingsSectionViewModel(section: .optimization,
                                             header: L("routing_options_all_modes"),
                                             footer: L("route_optimization_description"),
                                             items: [item(.routeOptimization, state: state)]))
    return sections
  }

  private func item(_ option: RoutingOption,
                    state: RoutingOptionsSettingsState) -> RoutingOptionsSettingsItemViewModel {
    SettingsItemViewModel(item: option,
                          title: option.title,
                          kind: .switcher(isOn: option.isEnabled(in: state.options),
                                          isEnabled: option != .routeOptimization || state.canChangeOptimization))
  }
}
