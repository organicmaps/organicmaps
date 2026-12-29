@objc(MWMThemeManager)
final class ThemeManager: NSObject {
  private static let instance = ThemeManager()
  private var isNightMode = false
  private var carPlayTrackTerrainActive = false

  override private init() {
    super.init()
    NotificationCenter.default.addObserver(self,
                                           selector: #selector(contentSizeCategoryDidChange),
                                           name: UIContentSizeCategory.didChangeNotification,
                                           object: nil)
  }

  private func update(theme: MWMTheme) {
    // CarPlay may override the user preference with its own light/dark style.
    var effectivePreference = theme
    switch CarPlayService.shared.interfaceStyle() {
    case .light: effectivePreference = .day
    case .dark: effectivePreference = .night
    default: break
    }

    updateSystemUserInterfaceStyle(effectivePreference)

    // The road style suppresses both hillshade and contours. Keep the user's terrain-capable
    // Default/Outdoors family across track handoffs, without changing the vehicle routing profile.
    let hasTrack = MWMRouter.hasTrackNavigationSession()
    let useTrackTerrain = hasTrack && CarPlayService.shared.isCarplayActivated && MWMRouter.renderType() == .vehicle
    let actualTheme: MWMTheme = { theme in
      let isVehicleRouting = !hasTrack && MWMRouter.isRoutingActive() && MWMRouter.renderType() == .vehicle
      switch theme {
      case .day: fallthrough
      case .vehicleDay: return isVehicleRouting ? .vehicleDay : .day
      case .night: fallthrough
      case .vehicleNight: return isVehicleRouting ? .vehicleNight : .night
      case .auto:
        let isDarkModeEnabled = UIScreen.main.traitCollection.userInterfaceStyle == .dark
        guard isVehicleRouting else { return isDarkModeEnabled ? .night : .day }
        return isDarkModeEnabled ? .vehicleNight : .vehicleDay
      @unknown default:
        fatalError()
      }
    }(effectivePreference)

    let newNightMode = actualTheme == .night || actualTheme == .vehicleNight

    FrameworkHelper.setTheme(actualTheme)
    if useTrackTerrain != carPlayTrackTerrainActive {
      carPlayTrackTerrainActive = useTrackTerrain
      MapOverlayManager.setCarPlayTrackTerrainActive(useTrackTerrain)
    }

    if !StyleManager.shared.hasTheme() {
      isNightMode = newNightMode
      StyleManager.shared.setTheme(MainTheme())
    } else if isNightMode != newNightMode {
      // Re-apply styles for non-dynamic properties (CGColor, themed images).
      isNightMode = newNightMode
      StyleManager.shared.update()
    }
  }

  @objc static func invalidate() {
    // On macOS, UIKit keeps delivering appearance/trait changes while the app terminates,
    // after applicationWillTerminate: has destroyed the C++ Framework. Skip theming to avoid
    // calling GetFramework() on a destroyed singleton (which trips its CHECK and aborts).
    guard !FrameworkHelper.isFrameworkDestroyed() else { return }
    instance.update(theme: Settings.theme())
  }

  @objc private func contentSizeCategoryDidChange() {
    StyleManager.shared.update()
  }

  private func updateSystemUserInterfaceStyle(_ theme: MWMTheme) {
    let userInterfaceStyle: UIUserInterfaceStyle = { theme in
      switch theme {
      case .day: fallthrough
      case .vehicleDay: return .light
      case .night: fallthrough
      case .vehicleNight: return .dark
      case .auto: return .unspecified
      @unknown default:
        fatalError()
      }
    }(theme)
    UIApplication.shared.delegate?.window??.overrideUserInterfaceStyle = userInterfaceStyle
  }
}
