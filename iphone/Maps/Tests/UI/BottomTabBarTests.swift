@testable import Organic_Maps__Debug_
import XCTest

final class BottomTabBarTests: XCTestCase {
  func testDirtRoamLocalizedMapAndWaypointLabels() throws {
    // Check each bundled table directly so an English fallback cannot mask a missing translation.
    let labels = [
      ("en", "Map", "Ford"),
      ("es-MX", "Mapa", "Vado"),
      ("fr", "Carte", "Gué"),
      ("pt-BR", "Mapa", "Vau"),
      ("zh-Hans", "地图", "涉水点")
    ]
    for (language, map, ford) in labels {
      let path = try XCTUnwrap(Bundle.main.path(forResource: language, ofType: "lproj"))
      let bundle = try XCTUnwrap(Bundle(path: path))
      XCTAssertEqual(bundle.localizedString(forKey: "dirtroam_p_map", value: nil, table: nil), map, language)
      XCTAssertEqual(bundle.localizedString(forKey: "dirtroam_w_kind_ford", value: nil, table: nil), ford, language)
    }
  }

  func testLandscapeMapCreditLeavesRoomForTheDockAndRoute() {
    for width in [532, 646, 743, 744, 796] {
      let edge = CGRect(x: 80, y: 10, width: CGFloat(width), height: 340)
      let credit = DirtRoamMapCredit(edge: edge, wide: true, dockHeight: 70, topographic: true, online: true)
      let mark = CGRect(x: edge.maxX - 118, y: edge.maxY - 49, width: 118, height: 49)
      XCTAssertEqual(credit.frame.maxX, mark.maxX)
      XCTAssertEqual(mark.minY - credit.frame.maxY, 10)
      XCTAssertFalse(credit.frame.intersects(mark))
      XCTAssertGreaterThanOrEqual(credit.frame.minX, edge.minX + max(314, credit.panelWidth) + 12)
      XCTAssertEqual(credit.lines, width >= 744 ? 1 : 2)
      XCTAssertEqual(credit.title.split(separator: "\n").count, credit.lines)
      XCTAssertTrue(credit.title.contains("OpenTopoMap (CC BY-SA)"))
    }
  }

  func testPortraitMapCreditStaysByTheRulerUnderTheRoutePreview() {
    for width in [320, 390, 440] {
      let edge = CGRect(x: 18, y: 68, width: CGFloat(width - 36), height: 640)
      let dock: CGFloat = width == 320 ? 81 : 70
      let credit = DirtRoamMapCredit(edge: edge, wide: false, dockHeight: dock, topographic: true, online: true)
      let preview = CGRect(x: edge.minX, y: edge.maxY - dock - 126, width: edge.width, height: 126)
      XCTAssertTrue(preview.contains(credit.frame))
      XCTAssertEqual(credit.frame.minX, edge.minX)
      XCTAssertLessThanOrEqual(credit.frame.maxX, edge.maxX - 118 - 8)
      let standard = DirtRoamMapCredit(edge: edge, wide: false, dockHeight: dock, topographic: false, online: true)
      XCTAssertFalse(preview.intersects(standard.frame))
      XCTAssertEqual(standard.lines, 1)
      XCTAssertFalse(standard.title.contains("OpenTopoMap"))
    }
  }

  @MainActor
  func testTrailControls() throws {
    let controller = BottomTabBarViewController(nibName: nil, bundle: nil)
    controller.loadViewIfNeeded()
    let dock = try XCTUnwrap((controller.view as? BottomTabBarView)?.mainButtonsView)
    let material = try XCTUnwrap(dock.subviews.compactMap { $0 as? UIVisualEffectView }.first)
    XCTAssertFalse(material.isUserInteractionEnabled)
    if UIAccessibility.isReduceTransparencyEnabled {
      XCTAssertNil(material.effect)
    } else if #available(iOS 26.0, *) {
      XCTAssertTrue(material.effect is UIGlassEffect)
    } else {
      XCTAssertTrue(material.effect is UIBlurEffect)
    }
    let stack = try XCTUnwrap(dock.subviews.compactMap { $0 as? UIStackView }.first)
    let buttons = stack.arrangedSubviews.compactMap { $0 as? UIButton }
    XCTAssertEqual(buttons.compactMap(\.accessibilityIdentifier),
                   ["bookmarksButton", "mapButton", "recordTrackButton", "pointsButton", "settingsButton"])
    let recording = TrackRecordingManager.shared.isActive()
    let recordTitle = recording ? DRL("dirtroam_recording") : DRL("dirtroam_record")
    XCTAssertEqual(buttons.compactMap(\.accessibilityLabel),
                   [DRL("dirtroam_m_tab_routes"), DRL("dirtroam_p_map"), recordTitle,
                    DRL("dirtroam_m_tab_points"), DRL("dirtroam_w_settings")])
    XCTAssertTrue(buttons.allSatisfy { $0.configuration?.image != nil && $0.accessibilityLabel?.isEmpty == false })
    for width in [320, 393, 844] {
      controller.view.frame = CGRect(x: 0, y: 0, width: CGFloat(width), height: 84)
      controller.view.layoutIfNeeded()
      XCTAssertEqual(dock.frame.minX, 18, accuracy: 0.5)
      XCTAssertEqual(controller.view.bounds.maxX - dock.frame.maxX, 18, accuracy: 0.5)
      XCTAssertEqual(dock.frame.height, 64, accuracy: 0.5)
      XCTAssertEqual(material.frame, dock.bounds)
      XCTAssertFalse(controller.view.point(inside: CGPoint(x: 15, y: 20), with: nil))
      for button in buttons {
        XCTAssertEqual(button.bounds.width, stack.bounds.width / 5, accuracy: 1)
        XCTAssertGreaterThanOrEqual(button.bounds.width, 44)
        XCTAssertGreaterThanOrEqual(button.bounds.height, 44)
      }
    }
  }

  @MainActor
  func testSectionDockSharesTheMapLayoutAndSelectsTheVisiblePage() throws {
    let sections: [(DirtRoamTabs.Section, String)] = [
      (.routes, "bookmarksButton"), (.points, "pointsButton"), (.settings, "settingsButton")
    ]
    for (selection, expected) in sections {
      let page = UIViewController()
      page.view.frame = CGRect(x: 0, y: 0, width: 393, height: 852)
      DirtRoamTabs.attach(to: page, selected: selection)
      DirtRoamTabs.attach(to: page, selected: selection)
      page.view.layoutIfNeeded()
      XCTAssertEqual(page.children.count, 1)
      let bar = try XCTUnwrap(page.children.first as? BottomTabBarViewController)
      XCTAssertEqual(bar.view.alpha, 1)
      let dock = try XCTUnwrap((bar.view as? BottomTabBarView)?.mainButtonsView)
      let stack = try XCTUnwrap(dock.subviews.compactMap { $0 as? UIStackView }.first)
      let selected = stack.arrangedSubviews.filter {
        $0.accessibilityIdentifier != "recordTrackButton" && $0.accessibilityTraits.contains(.selected)
      }
      XCTAssertEqual(selected.compactMap(\.accessibilityIdentifier), [expected])
      XCTAssertEqual(dock.frame.height, 64, accuracy: 0.5)
      XCTAssertEqual(page.additionalSafeAreaInsets.bottom, 80, accuracy: 0.5)
    }
  }

  @MainActor
  func testSettingsDockDoesNotScrollWithTable() throws {
    let page = DirtRoamSettings()
    let window = UIWindow(frame: CGRect(x: 0, y: 0, width: 393, height: 852))
    window.rootViewController = page
    window.isHidden = false
    defer { window.isHidden = true }
    window.layoutIfNeeded()
    let table = try XCTUnwrap(page.children.compactMap { ($0 as? UITableViewController)?.tableView }.first)
    let bar = try XCTUnwrap(page.children.compactMap { $0 as? BottomTabBarViewController }.first)
    let frame = bar.view.convert(bar.view.bounds, to: page.view)
    XCTAssertTrue(page.view.bounds.contains(frame))
    XCTAssertGreaterThanOrEqual(frame.minY, table.frame.maxY)
    table.contentOffset.y += 100
    page.view.layoutIfNeeded()
    XCTAssertEqual(bar.view.convert(bar.view.bounds, to: page.view), frame)
  }

  @MainActor
  func testTabActions() throws {
    final class TestInteractor: BottomTabBarInteractorProtocol {
      var values = [String]()
      func open(_ action: BottomTabBarAction) {
        XCTAssertTrue(Thread.isMainThread)
        values.append(action.rawValue)
      }
    }
    let interactor = TestInteractor()
    let controller = BottomTabBarViewController(nibName: nil, bundle: nil)
    controller.presenter = BottomTabBarPresenter(interactor: interactor)
    controller.loadViewIfNeeded()
    let dock = try XCTUnwrap((controller.view as? BottomTabBarView)?.mainButtonsView)
    let stack = try XCTUnwrap(dock.subviews.compactMap { $0 as? UIStackView }.first)
    let buttons = stack.arrangedSubviews.compactMap { $0 as? UIButton }
    for button in buttons { button.sendActions(for: .touchUpInside) }
    controller.isHidden = true
    for button in buttons { button.sendActions(for: .touchUpInside) }
    XCTAssertEqual(interactor.values, ["library", "map", "record", "points", "settings"])
  }
}
