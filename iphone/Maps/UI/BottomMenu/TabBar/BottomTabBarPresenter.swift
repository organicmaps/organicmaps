@MainActor
protocol BottomTabBarPresenterProtocol: AnyObject {
  func didTap(_ action: BottomTabBarAction)
}

@MainActor
final class BottomTabBarPresenter: BottomTabBarPresenterProtocol {
  private let interactor: BottomTabBarInteractorProtocol

  init(interactor: BottomTabBarInteractorProtocol) {
    self.interactor = interactor
  }

  func didTap(_ action: BottomTabBarAction) {
    interactor.open(action)
  }
}
