@testable import Organic_Maps__Debug_
import XCTest

final class PlacePageInteractorTests: XCTestCase {
  @MainActor
  func test_DeleteInvalidRecordingDiscardsImmediately() {
    FrameworkHelper.discardTrackRecording()
    defer { FrameworkHelper.discardTrackRecording() }
    FrameworkHelper.startTrackRecording()
    XCTAssertTrue(FrameworkHelper.isTrackRecordingEnabled())

    let data = PlacePageData(trackInfo: .empty(), elevationInfo: nil)
    let interactor = PlacePageInteractor(data: data)
    interactor.actionBar(ActionBarViewController(), didPressButton: .deleteTrackRecording)

    XCTAssertFalse(FrameworkHelper.isTrackRecordingEnabled())
  }

  @MainActor
  func test_RecordingHeadersUseCurrentProgressBeforeAndAfterPinning() throws {
    let data = PlacePageData(trackInfo: .empty(), elevationInfo: nil)
    let layout = PlacePageTrackRecordingLayout(interactor: PlacePageInteractor(data: data),
                                               storyboard: .instance(.placePage), data: data)
    let pinned = try XCTUnwrap(layout.navigationBar)
    layout.headerViewController.loadViewIfNeeded()
    _ = layout.bodyViewControllers
    XCTAssertFalse(pinned.isViewLoaded)

    data.update(with: RecordingInfo(), elevationInfo: nil)
    let title = try XCTUnwrap(data.previewData.title)
    XCTAssertEqual(titleView(in: pinned.view)?.text, title)
    XCTAssertEqual(titleView(in: layout.headerViewController.view)?.text, title)

    data.update(with: .empty(), elevationInfo: nil)
    XCTAssertNotEqual(data.previewData.title, title)
    XCTAssertEqual(titleView(in: pinned.view)?.text, data.previewData.title)
    XCTAssertEqual(titleView(in: layout.headerViewController.view)?.text, data.previewData.title)
  }

  @MainActor
  private func titleView(in view: UIView) -> UITextView? {
    if let title = view as? UITextView { return title }
    for child in view.subviews {
      if let title = titleView(in: child) { return title }
    }
    return nil
  }
}

private final class RecordingInfo: TrackInfo {
  override var duration: String { "00:20" }
  override var distance: String { "100 m" }
}
