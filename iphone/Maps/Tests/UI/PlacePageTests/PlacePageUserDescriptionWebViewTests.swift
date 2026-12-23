@testable import Organic_Maps__Debug_
import WebKit
import XCTest

final class PlacePageUserDescriptionWebViewTests: XCTestCase {
  private let width: CGFloat = 320
  private let webViewPool = PlacePageUserDescriptionWebView.WebViewPool()
  private var window: UIWindow!
  private var host: UIViewController { window.rootViewController! }

  override func setUpWithError() throws {
    try super.setUpWithError()
    let scene = try XCTUnwrap(MapsAppDelegate.theApp().window?.windowScene)
    window = UIWindow(windowScene: scene)
    window.rootViewController = UIViewController()
    window.isHidden = false
  }

  override func tearDown() {
    window?.isHidden = true
    window = nil
    super.tearDown()
  }

  func test_GivenUnmeasuredHTML_WhenHeightIsRequested_ThenReturnsNonZeroCollapsedHeight() {
    let webView = PlacePageUserDescriptionWebView(htmlString: "<b>HTML description</b>")

    let expandedHeight = webView.expandedHeight(for: width)
    XCTAssertGreaterThan(expandedHeight, 0)
    XCTAssertEqual(expandedHeight, webView.collapsedHeight(for: width))
  }

  func test_GivenFullDocumentWithoutViewport_WhenHeightIsMeasured_ThenUsesRenderedScale() {
    let html = """
      <!doctype html>
      <html>
      <head><style>html, body { margin: 0; padding: 0; }</style></head>
      <body><div style="height: 100px"></div></body>
      </html>
    """

    let measuredHeights = loadHTML(html) { $0 < 70 }

    XCTAssertTrue(measuredHeights.allSatisfy { $0 > 0 && $0 < 70 }, "Measured heights: \(measuredHeights)")
  }

  func test_GivenAlternatingPooledDocuments_WhenHeightIsMeasured_ThenIgnoresPreviousDocument() {
    let pooledWebView = webViewPool.getWebView()
    webViewPool.release(pooledWebView)
    for height in [240, 20, 240] {
      let expectedHeight: (CGFloat) -> Bool = { height > 70 ? $0 > 200 : $0 > 0 && $0 < 70 }
      let heights = loadHTML("<div style=\"height: \(height)px\"></div>", afterLoad: { webView in
        XCTAssertIdentical(webView, pooledWebView)
      }, until: expectedHeight)
      XCTAssertTrue(heights.allSatisfy(expectedHeight), "Measured heights: \(heights)")
    }
  }

  func test_GivenDifferentCreationAndHostAppearances_WhenHTMLIsLoaded_ThenUsesHostAppearance() {
    for hostStyle in [UIUserInterfaceStyle.light, .dark] {
      let creationStyle: UIUserInterfaceStyle = hostStyle == .light ? .dark : .light
      host.overrideUserInterfaceStyle = hostStyle
      loadHTML("Text<br>More text", creationStyle: creationStyle, afterLoad: { webView in
        self.assertRenderedBodyColor(in: webView, style: hostStyle)
      }) { $0 > 0 }
    }
  }

  func test_GivenLoadedFragment_WhenHostAppearanceChanges_ThenUpdatesColorWithoutReloading() {
    for initialStyle in [UIUserInterfaceStyle.light, .dark] {
      host.overrideUserInterfaceStyle = initialStyle
      loadHTML("Text<br>More text", afterLoad: { webView in
        self.assertRenderedBodyColor(in: webView, style: initialStyle)
        self.evaluateJavaScript("document.body.dataset.token = 'original'", in: webView)
        let style: UIUserInterfaceStyle = initialStyle == .light ? .dark : .light
        self.host.overrideUserInterfaceStyle = style
        self.host.view.layoutIfNeeded()
        self.assertRenderedBodyColor(in: webView, style: style)
        XCTAssertEqual(self.evaluateJavaScript("document.body.dataset.token", in: webView) as? String, "original")
      }) { $0 > 0 }
    }
  }

  func test_GivenHTMLLoadInFlight_WhenDescriptionChanges_ThenDisplaysLatestHTML() {
    loadHTML("First description", afterAttach: { descriptionView in
      descriptionView.configure(with: "Second description")
      descriptionView.configure(with: "Latest description")
    }, afterLoad: { webView in
      XCTAssertEqual(self.evaluateJavaScript("document.body.textContent.trim()", in: webView) as? String,
                     "Latest description")
    }) { $0 > 0 }
  }

  func test_GivenQueuedDescription_WhenNavigationFails_ThenLoadsLatestHTML() throws {
    let (description, webView) = attachWithControlledNavigation("First description")
    let first = try XCTUnwrap(webView.loads.first)
    description.configure(with: "Latest description")
    XCTAssertEqual(webView.loads.count, 1)
    webView.fail(first.navigation)
    XCTAssertEqual(webView.loads.count, 2)
    let latest = try XCTUnwrap(webView.loads.last)
    XCTAssertTrue(latest.html.contains("Latest description"))
    webView.finish(latest.navigation)
    XCTAssertEqual(description.expandedHeight(for: width), 40)
  }

  func test_GivenFailedNavigation_WhenViewReattaches_ThenRetriesHTMLLoad() throws {
    let (description, webView) = attachWithControlledNavigation("Text")
    let first = try XCTUnwrap(webView.loads.first)
    webView.fail(first.navigation)
    XCTAssertEqual(webView.loads.count, 1)
    description.removeFromSuperview()
    attach(description)
    XCTAssertEqual(webView.loads.count, 2)
    let retry = try XCTUnwrap(webView.loads.last)
    XCTAssertEqual(retry.html, first.html)
    webView.finish(retry.navigation)
    XCTAssertEqual(description.expandedHeight(for: width), 40)
  }

  func test_GivenFinishedDocument_WhenNilFailureArrives_ThenKeepsMeasuringContent() throws {
    let (description, webView) = attachWithControlledNavigation("Text")
    try webView.finish(XCTUnwrap(webView.loads.first).navigation)
    XCTAssertEqual(description.expandedHeight(for: width), 40)
    webView.fail(nil)
    webView.renderedHeight = 240
    description.updateContentHeight()
    XCTAssertEqual(description.expandedHeight(for: width), 240)
    XCTAssertEqual(webView.loads.count, 1)
  }

  func test_GivenWebContentProcessTerminates_WhenViewIsVisible_ThenReloadsCurrentHTML() throws {
    let (description, webView) = attachWithControlledNavigation("Text")
    let first = try XCTUnwrap(webView.loads.first)
    webView.finish(first.navigation)
    XCTAssertEqual(description.expandedHeight(for: width), 40)
    webView.renderedHeight = 240
    description.updateContentHeight()
    XCTAssertEqual(description.expandedHeight(for: width), 240)
    webView.terminate()
    XCTAssertEqual(webView.loads.count, 2)
    let reload = try XCTUnwrap(webView.loads.last)
    XCTAssertEqual(reload.html, first.html)
    webView.renderedHeight = 40
    webView.finish(reload.navigation)
    XCTAssertEqual(description.expandedHeight(for: width), 40)
  }

  private func attachWithControlledNavigation(_ html: String)
    -> (PlacePageUserDescriptionWebView, ControlledNavigationWebView) {
    let webView = ControlledNavigationWebView()
    webView.translatesAutoresizingMaskIntoConstraints = false
    webViewPool.release(webView)
    let description = PlacePageUserDescriptionWebView(htmlString: html, webViewPool: webViewPool)
    attach(description)
    description.layoutIfNeeded()
    return (description, webView)
  }

  private func attach(_ description: PlacePageUserDescriptionWebView) {
    description.frame = CGRect(x: 0, y: 0, width: width, height: description.collapsedHeight(for: width))
    host.view.addSubview(description)
  }

  @discardableResult
  private func loadHTML(_ html: String,
                        creationStyle: UIUserInterfaceStyle = .unspecified,
                        afterAttach: (PlacePageUserDescriptionWebView) -> Void = { _ in },
                        afterLoad: (WKWebView) -> Void = { _ in },
                        until isExpectedHeight: @escaping (CGFloat) -> Bool) -> [CGFloat] {
    // Drain UIKit's temporary references so the next document can take the same WKWebView from the pool.
    autoreleasepool {
      let measured = XCTestExpectation(description: "HTML height measured")
      let webView = webViewPool.getWebView()
      webViewPool.release(webView)
      var description: PlacePageUserDescriptionWebView!
      UITraitCollection(userInterfaceStyle: creationStyle).performAsCurrent {
        description = PlacePageUserDescriptionWebView(htmlString: html, webViewPool: webViewPool)
      }
      var heights = [CGFloat]()
      var fulfilled = false
      description.onContentHeightChanged = { [weak description] in
        guard let description else { return }
        let height = description.expandedHeight(for: self.width)
        heights.append(height)
        if !fulfilled, isExpectedHeight(height) {
          fulfilled = true
          measured.fulfill()
        }
      }
      attach(description)
      defer { description.removeFromSuperview() }
      afterAttach(description)
      description.layoutIfNeeded()
      // Launching a cold WebContent process on the hosted simulator can take over 30 seconds.
      guard XCTWaiter.wait(for: [measured], timeout: 60) == .completed else {
        XCTFail("Expected HTML height was never measured. Received: \(heights)")
        return heights
      }
      description.onContentHeightChanged = nil
      afterLoad(webView)
      return heights
    }
  }

  private func assertRenderedBodyColor(in webView: WKWebView,
                                       style: UIUserInterfaceStyle,
                                       file: StaticString = #filePath,
                                       line: UInt = #line) {
    let color = UIColor.blackPrimaryText.resolvedColor(with: UITraitCollection(userInterfaceStyle: style)).hexString
    let script = """
    (async () => {
      const media = matchMedia('(prefers-color-scheme: dark)');
      if (media.matches !== \(style == .dark)) {
        await new Promise(resolve => media.addEventListener('change', resolve, { once: true }));
      }
      const expected = document.createElement('span');
      expected.style.color = '\(color)';
      return [getComputedStyle(document.body).color, expected.style.color];
    })()
    """
    let colors = evaluateJavaScript(script, in: webView, file: file, line: line) as? [String]
    XCTAssertEqual(colors?.count, 2, file: file, line: line)
    XCTAssertEqual(colors?.first, colors?.last, file: file, line: line)
  }

  @discardableResult
  private func evaluateJavaScript(_ script: String,
                                  in webView: WKWebView,
                                  file: StaticString = #filePath,
                                  line: UInt = #line) -> Any? {
    let expectation = expectation(description: "JavaScript evaluated")
    var value: Any?
    webView.callAsyncJavaScript("return \(script)", in: nil, in: .page) { result in
      switch result {
      case .success(let result): value = result
      case .failure(let error): XCTFail("JavaScript failed: \(error)", file: file, line: line)
      }
      expectation.fulfill()
    }
    wait(for: [expectation], timeout: 5)
    return value
  }
}

private final class ControlledNavigationWebView: WKWebView {
  private(set) var loads: [(html: String, navigation: WKNavigation)] = []
  var renderedHeight: CGFloat = 40

  override func loadHTMLString(_ string: String, baseURL _: URL?) -> WKNavigation? {
    let navigation = WKNavigation()
    loads.append((string, navigation))
    return navigation
  }

  override func evaluateJavaScript(_: String,
                                   completionHandler: (@MainActor @Sendable (Any?, (any Error)?) -> Void)? = nil) {
    completionHandler?(NSNumber(value: Double(renderedHeight / bounds.width)), nil)
  }

  func finish(_ navigation: WKNavigation) {
    navigationDelegate?.webView?(self, didFinish: navigation)
  }

  func fail(_ navigation: WKNavigation?) {
    navigationDelegate?.webView?(self, didFailProvisionalNavigation: navigation, withError: NSError(domain: "Test", code: 1))
  }

  func terminate() {
    navigationDelegate?.webViewWebContentProcessDidTerminate?(self)
  }
}
