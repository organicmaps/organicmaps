import CarPlay

final class MapTemplateBuilder {
  enum MapButtonType {
    case startPanning
    case zoomIn
    case zoomOut
    case recenter
  }

  enum BarButtonType {
    case dismissPaning
    case destination
    case settings
    case mute
    case unmute
    case redirectRoute
    case endRoute
  }

  private enum Constants {
    static let carPlayGuidanceBackgroundColor = UIColor(46, 100, 51, 1.0)
  }

  // MARK: - CPMapTemplate builders

  class func buildBaseTemplate(positionMode: MWMMyPositionMode, isOnRoute: Bool) -> CPMapTemplate {
    let mapTemplate = CPMapTemplate()
    mapTemplate.hidesButtonsWithNavigationBar = true
    configureBaseUI(mapTemplate, positionMode: positionMode, isOnRoute: isOnRoute)
    return mapTemplate
  }

  class func buildNavigationTemplate(positionMode: MWMMyPositionMode) -> CPMapTemplate {
    let mapTemplate = CPMapTemplate()
    mapTemplate.hidesButtonsWithNavigationBar = true
    configureNavigationUI(mapTemplate, positionMode: positionMode)
    return mapTemplate
  }

  class func buildTripPreviewTemplate(forTrips trips: [CPTrip]) -> CPMapTemplate {
    let mapTemplate = CPMapTemplate()
    mapTemplate.userInfo = MapInfo(type: CPConstants.TemplateType.preview, trips: trips)
    mapTemplate.mapButtons = []
    mapTemplate.leadingNavigationBarButtons = []
    let settingsButton = buildBarButton(type: .settings) { _ in
      mapTemplate.userInfo = MapInfo(type: CPConstants.TemplateType.previewSettings)
      let gridTemplate = SettingsTemplateBuilder.buildGridTemplate()
      CarPlayService.shared.pushTemplate(gridTemplate, animated: true)
    }
    mapTemplate.trailingNavigationBarButtons = [settingsButton]
    return mapTemplate
  }

  // MARK: - MapTemplate UI configs

  private class func waypointButton() -> CPBarButton {
    CPBarButton(title: L("dirtroam_mark")) { _ in
      CarPlayService.shared.markWaypoint()
    }
  }

  class func configureBaseUI(_ mapTemplate: CPMapTemplate, positionMode: MWMMyPositionMode, isOnRoute: Bool) {
    mapTemplate.userInfo = MapInfo(type: CPConstants.TemplateType.main)
    setupMapButtons(mapTemplate, positionMode: positionMode)
    setupLeadingNavigationBarButtons(mapTemplate, positionMode: positionMode, isOnRoute: isOnRoute)
    let settingsButton = buildBarButton(type: .settings) { _ in
      let gridTemplate = SettingsTemplateBuilder.buildGridTemplate()
      CarPlayService.shared.pushTemplate(gridTemplate, animated: true)
    }
    if CarPlayService.shared.isCarTrack {
      let endButton = buildBarButton(type: .endRoute) { _ in
        CarPlayService.shared.cancelCurrentTrip()
      }
      mapTemplate.trailingNavigationBarButtons = [waypointButton(), endButton]
    } else {
      mapTemplate.trailingNavigationBarButtons = [settingsButton, waypointButton()]
    }
  }

  class func configurePanUI(_ mapTemplate: CPMapTemplate) {
    let zoomInButton = buildMapButton(type: .zoomIn) { _ in
      FrameworkHelper.zoomMap(.in)
    }
    let zoomOutButton = buildMapButton(type: .zoomOut) { _ in
      FrameworkHelper.zoomMap(.out)
    }
    mapTemplate.mapButtons = [zoomInButton, zoomOutButton]

    let doneButton = buildBarButton(type: .dismissPaning) { _ in
      mapTemplate.dismissPanningInterface(animated: true)
    }
    mapTemplate.leadingNavigationBarButtons = []
    mapTemplate.trailingNavigationBarButtons = [doneButton]
  }

  class func configureNavigationUI(_ mapTemplate: CPMapTemplate, positionMode: MWMMyPositionMode) {
    mapTemplate.userInfo = MapInfo(type: CPConstants.TemplateType.navigation)
    setupMapButtons(mapTemplate, positionMode: positionMode)
    setupLeadingNavigationBarButtons(mapTemplate, positionMode: positionMode, isOnRoute: true)
    let endButton = buildBarButton(type: .endRoute) { _ in
      CarPlayService.shared.cancelCurrentTrip()
    }
    mapTemplate.trailingNavigationBarButtons = [waypointButton(), endButton]
    mapTemplate.guidanceBackgroundColor = Constants.carPlayGuidanceBackgroundColor
  }

  // MARK: - Conditional navigation buttons

  class func setupMapButtons(_ mapTemplate: CPMapTemplate, positionMode: MWMMyPositionMode) {
    guard !mapTemplate.isPanningInterfaceVisible else { return }
    let positionButton: CPMapButton
    if positionMode == .notFollow {
      positionButton = buildMapButton(type: .recenter) { [weak mapTemplate] _ in
        mapTemplate?.hidesButtonsWithNavigationBar = true
        CarPlayMapOrientation.recenter()
      }
    } else {
      positionButton = buildMapButton(type: .startPanning) { [weak mapTemplate] _ in
        mapTemplate?.showPanningInterface(animated: true)
      }
    }
    let orientationButton = CPMapButton { button in
      CarPlayMapOrientation.toggle()
      updateOrientationIcon(button)
    }
    updateOrientationIcon(orientationButton)
    let zoomInButton = buildMapButton(type: .zoomIn) { _ in
      FrameworkHelper.zoomMap(.in)
    }
    let zoomOutButton = buildMapButton(type: .zoomOut) { _ in
      FrameworkHelper.zoomMap(.out)
    }
    mapTemplate.mapButtons = [positionButton, orientationButton, zoomInButton, zoomOutButton]
  }

  private class func updateOrientationIcon(_ button: CPMapButton) {
    // Show the active orientation. Keep normal and focused variants legible on either map theme.
    let northUp = CarPlayMapOrientation.isNorthUp
    let dark = CarPlayService.shared.templateTraitCollection.userInterfaceStyle == .dark
    let renderer = UIGraphicsImageRenderer(size: CGSize(width: 56, height: 56))
    func icon(darkDisc: Bool) -> UIImage {
      renderer.image { _ in
        (darkDisc ? UIColor.black : UIColor.white).setFill()
        UIBezierPath(ovalIn: CGRect(x: 2, y: 2, width: 52, height: 52)).fill()
        let symbol = UIImage(systemName: northUp ? "n.circle" : "location.north.fill")
        let tint: UIColor = darkDisc ? .white : .black
        symbol?.withTintColor(tint, renderingMode: .alwaysOriginal).draw(in: CGRect(x: 13, y: 13, width: 30, height: 30))
      }.withRenderingMode(.alwaysOriginal)
    }
    button.image = icon(darkDisc: dark)
    button.focusedImage = icon(darkDisc: !dark)
  }

  class func setupLeadingNavigationBarButtons(_ mapTemplate: CPMapTemplate, positionMode: MWMMyPositionMode, isOnRoute: Bool) {
    let muteButton = buildBarButton(type: MWMTextToSpeech.tts().active ? .mute : .unmute) { _ in
      CarPlayService.shared.toggleNavigationSpeech()
    }
    if MWMRouter.hasTrackNavigationSession() {
      if isOnRoute, CarPlayService.shared.isCarTrack {
        let altitude = CPBarButton(title: L("dirtroam_altitude")) { _ in
          CarPlayService.shared.showAltitude()
        }
        mapTemplate.leadingNavigationBarButtons = [muteButton, altitude]
      } else {
        mapTemplate.leadingNavigationBarButtons = isOnRoute ? [muteButton] : []
      }
      return
    }
    let redirectButton = buildBarButton(type: .redirectRoute) { _ in
      let listTemplate = ListTemplateBuilder.buildListTemplate(for: .history)
      CarPlayService.shared.pushTemplate(listTemplate, animated: true)
    }
    let tracksButton = CPBarButton(title: L("dirtroam_routes")) { _ in
      CarPlayService.shared.pushTemplate(CarPlayTracks.list(), animated: true)
    }
    let destinationButton = buildBarButton(type: .destination) { _ in
      let listTemplate = ListTemplateBuilder.buildListTemplate(for: .history)
      CarPlayService.shared.pushTemplate(listTemplate, animated: true)
    }
    if isOnRoute {
      mapTemplate.leadingNavigationBarButtons = [muteButton, redirectButton]
      return
    }
    switch positionMode {
    case .follow, .followAndRotate, .notFollow:
      if !mapTemplate.isPanningInterfaceVisible {
        mapTemplate.leadingNavigationBarButtons = [tracksButton, destinationButton]
      }
    case .pendingPosition, .notFollowNoPosition:
      mapTemplate.leadingNavigationBarButtons = [tracksButton]
    }
  }

  // MARK: - CPMapButton builder

  private class func buildMapButton(type: MapButtonType, action: ((CPMapButton) -> Void)?) -> CPMapButton {
    let (image, focusedImage): (UIImage, UIImage) = switch type {
    case .startPanning: (.btnCarplayPan, .btnCarplayPanFocused)
    case .zoomIn: (.btnZoomIn, .btnCarplayZoomInFocused)
    case .zoomOut: (.btnZoomOut, .btnCarplayZoomOutFocused)
    case .recenter: (.btnGetPosition, .btnCarplayGetPositionFocused)
    }
    let button = CPMapButton(handler: action)
    // Original rendering keeps the artwork's own contrast; CarPlay would otherwise tint both states.
    // The focused variants swap the disc and glyph colours so the button stands out when selected.
    button.image = image.withRenderingMode(.alwaysOriginal)
    button.focusedImage = resolveFocusedImage(focusedImage, for: CarPlayService.shared.templateTraitCollection)
    return button
  }

  /// CarPlay sends the image of a map button in both appearances, but the focused image only as given,
  /// so it must be resolved for the car: CarPlayService rebuilds the buttons when its appearance changes.
  class func resolveFocusedImage(_ image: UIImage, for traits: UITraitCollection) -> UIImage {
    (image.imageAsset?.image(with: traits) ?? image).withRenderingMode(.alwaysOriginal)
  }

  // MARK: - CPBarButton builder

  private class func buildBarButton(type: BarButtonType, action: ((CPBarButton) -> Void)?) -> CPBarButton {
    switch type {
    case .dismissPaning:
      CPBarButton(title: L("done"), handler: action)
    case .destination:
      CPBarButton(title: L("pick_destination"), handler: action)
    case .settings:
      CPBarButton(image: UIImage.icCarplaySettings, handler: action)
    case .mute:
      CPBarButton(image: UIImage.icCarplayUnmuted, handler: action)
    case .unmute:
      CPBarButton(image: UIImage.icCarplayMuted, handler: action)
    case .redirectRoute:
      CPBarButton(image: UIImage.icCarplayRedirectRoute, handler: action)
    case .endRoute:
      CPBarButton(title: L("navigation_stop_button").capitalized, handler: action)
    }
  }
}

// MARK: - CarPlay camera

enum CarPlayMapOrientation {
  private static let key = "DirtRoam.CarPlay.northUp"

  static var isNorthUp: Bool { UserDefaults.standard.bool(forKey: key) }

  static func apply() {
    FrameworkHelper.setCarPlayNorthUp(isNorthUp, recenter: false)
  }

  static func recenter() {
    FrameworkHelper.setCarPlayNorthUp(isNorthUp, recenter: true)
  }

  static func toggle() {
    UserDefaults.standard.set(!isNorthUp, forKey: key)
    recenter()
  }

  static func clear() {
    FrameworkHelper.clearCarPlayOrientation()
  }
}
