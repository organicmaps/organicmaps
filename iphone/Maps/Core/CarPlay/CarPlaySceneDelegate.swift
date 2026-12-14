import CarPlay

@objc(CarPlaySceneDelegate)
final class CarPlaySceneDelegate: UIResponder,
  CPTemplateApplicationSceneDelegate,
  CPTemplateApplicationDashboardSceneDelegate {
  private weak var connectedScene: UIScene?

  /// Background transitions are handled app-wide by MapsAppDelegate through the UIApplication
  /// notifications; the activation callbacks are forwarded because the shared map follows the
  /// CarPlay display the driver is looking at.
  func sceneDidBecomeActive(_ scene: UIScene) {
    guard MapsAppDelegate.theApp().isStorageReady else { return }
    CarPlayService.shared.sceneDidBecomeActive(scene)
  }

  func sceneWillEnterForeground(_ scene: UIScene) {
    guard MapsAppDelegate.theApp().isStorageReady else { return }
    CarPlayService.shared.sceneWillEnterForeground(scene)
  }

  /// The Dashboard opens an internal URL to bring the map back to the main CarPlay screen.
  func scene(_ scene: UIScene, openURLContexts URLContexts: Set<UIOpenURLContext>) {
    MapsAppDelegate.theApp().performWhenStorageReady { [weak self, weak scene] in
      guard let scene, self?.connectedScene === scene else { return }
      for context in URLContexts {
        _ = CarPlayService.shared.handleOpenCarPlayURL(context.url)
      }
    }
  }

  func templateApplicationScene(_ scene: CPTemplateApplicationScene,
                                didConnect interfaceController: CPInterfaceController,
                                to window: CPWindow) {
    connectedScene = scene
    MapsAppDelegate.theApp().performWhenStorageReady { [weak self, weak scene, weak window, weak interfaceController] in
      guard let self, let scene, let window, let interfaceController, self.connectedScene === scene else { return }
      CarPlayService.shared.setup(window: window, interfaceController: interfaceController)
      self.reconcileMapIfAlreadyActive(scene)
    }
  }

  func templateApplicationScene(_: CPTemplateApplicationScene,
                                didDisconnect _: CPInterfaceController,
                                from window: CPWindow) {
    connectedScene = nil
    if MapsAppDelegate.theApp().isStorageReady {
      CarPlayService.shared.destroy(window: window)
    }
  }

  func templateApplicationDashboardScene(_ scene: CPTemplateApplicationDashboardScene,
                                         didConnect dashboardController: CPDashboardController,
                                         to window: UIWindow) {
    connectedScene = scene
    MapsAppDelegate.theApp().performWhenStorageReady { [weak self, weak scene, weak window, weak dashboardController] in
      guard let self, let scene, let window, let dashboardController, self.connectedScene === scene else { return }
      CarPlayService.shared.setupDashboard(scene: scene, window: window, dashboardController: dashboardController)
      self.reconcileMapIfAlreadyActive(scene)
    }
  }

  func templateApplicationDashboardScene(_: CPTemplateApplicationDashboardScene,
                                         didDisconnect _: CPDashboardController,
                                         from window: UIWindow) {
    connectedScene = nil
    if MapsAppDelegate.theApp().isStorageReady {
      CarPlayService.shared.destroyDashboard(window: window)
    }
  }

  private func reconcileMapIfAlreadyActive(_ scene: UIScene) {
    guard scene.activationState == .foregroundActive else { return }
    CarPlayService.shared.sceneDidBecomeActive(scene)
  }
}
