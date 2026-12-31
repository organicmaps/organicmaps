enum PlacePageState {
  case closed(CGFloat)
  case preview(CGFloat)
  case previewPlus(CGFloat)
  case full

  var offset: CGFloat {
    switch self {
    case .closed(let value):
      return value
    case .preview(let value):
      return value
    case .previewPlus(let value):
      return value
    case .full:
      return .zero
    }
  }

  /// The same kind of stop among the steps for a new size. Landscape has no previewPlus, so the preview replaces it.
  /// The closed and full stops have no counterpart.
  func counterpart(in steps: [PlacePageState]) -> PlacePageState? {
    steps.last { step in
      switch (self, step) {
      case (.preview, .preview), (.previewPlus, .preview), (.previewPlus, .previewPlus):
        return true
      default:
        return false
      }
    }
  }
}

protocol IPlacePageLayout: AnyObject {
  var presenter: PlacePagePresenterProtocol? { get set }
  var headerViewControllers: [UIViewController] { get }
  var headerViewController: PlacePageHeaderViewController { get }
  var bodyViewControllers: [UIViewController] { get }
  var actionBar: ActionBarViewController { get }
  var navigationBar: UIViewController? { get }
  var sectionSpacing: CGFloat { get }
  /// The lowest section shown when the place page opens. Nil for the preview.
  var openingAnchor: UIView? { get }

  func calculateSteps(inScrollView scrollView: UIScrollView, compact: Bool) -> [PlacePageState]
}

extension IPlacePageLayout {
  var sectionSpacing: CGFloat { 12.0 }
  var openingAnchor: UIView? { nil }
}
