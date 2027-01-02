import CarPlay

/// Match Drape's visual scale to the current display and restore the phone scale on return.
enum CarPlayWindowScaleAdjuster {
  private static var appliedCarPlayScale: CGFloat?

  static func applyCarPlayScale(_ window: UIWindow) {
    guard let mapView else { return }
    // An unresolved trait collection reports zero. There is no retry for this window.
    let carPlayScale = window.traitCollection.displayScale
    guard carPlayScale >= 1.0 else {
      LOG(.warning, "Unresolved CarPlay display scale, the map is left at the phone scale.")
      return
    }
    // EAGLView creates the engine with the phone's native scale. The view already belongs to CarPlay here.
    guard abs(carPlayScale - UIScreen.main.nativeScale) > 0.1 else {
      // The previous car display may have required a different scale.
      restorePhoneScale()
      return
    }

    // CarPlay can connect before Drape creates its graphics context.
    if mapView.graphicContextInitialized {
      apply(carPlayScale, to: mapView)
    } else {
      mapView.graphicContextDidInitializeHandler = { [weak mapView] in
        guard let mapView else { return }
        apply(carPlayScale, to: mapView)
      }
    }
  }

  static func restorePhoneScale() {
    guard let mapView else { return }
    // Cancel a CarPlay-scale update that is still waiting for the graphics context.
    mapView.graphicContextDidInitializeHandler = nil
    guard appliedCarPlayScale != nil else { return }
    appliedCarPlayScale = nil
    mapView.updateVisualScale(withContentScaleFactor: UIScreen.main.nativeScale)
  }

  private static func apply(_ carPlayScale: CGFloat, to mapView: EAGLView) {
    // Updating the visual scale restarts rendering, even when both car displays have the same density.
    guard appliedCarPlayScale != carPlayScale else { return }
    appliedCarPlayScale = carPlayScale
    mapView.updateVisualScale(withContentScaleFactor: carPlayScale)
  }

  private static var mapView: EAGLView? {
    MapViewController.shared()?.mapView
  }
}
