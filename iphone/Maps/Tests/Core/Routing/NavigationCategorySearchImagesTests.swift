import UIKit
import XCTest

final class NavigationCategorySearchImagesTests: XCTestCase {
  func testActiveCategoryImagesFillTheButtonAndKeepTheirColorsInBothThemes() throws {
    let scale = UIScreen.main.scale
    for style: UIUserInterfaceStyle in [.light, .dark] {
      let traits = UITraitCollection(traitsFrom: [
        UITraitCollection(userInterfaceStyle: style),
        UITraitCollection(displayScale: scale),
      ])

      for category in ["parking", "fuel", "eat", "food", "atm"] {
        let name = "ic_routing_\(category)_off"
        let variant = "\(name), \(style), \(scale)×"
        let image = try XCTUnwrap(UIImage(named: name, in: .main, compatibleWith: traits), variant)
        XCTAssertEqual(image.size, CGSize(width: 56, height: 56), variant)
        XCTAssertEqual(image.scale, scale, variant)
        XCTAssertNotEqual(image.renderingMode, .alwaysTemplate, variant)
      }
    }
  }
}
