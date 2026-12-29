import Foundation

enum BottomTabBarAction: String {
  case library, map, record, points, settings
}

@MainActor
protocol BottomTabBarInteractorProtocol: AnyObject {
  func open(_ action: BottomTabBarAction)
}

@MainActor
final class BottomTabBarInteractor: BottomTabBarInteractorProtocol {
  func open(_ action: BottomTabBarAction) {
    NotificationCenter.default.post(name: Notification.Name("DirtRoam.action"), object: action.rawValue)
  }
}
