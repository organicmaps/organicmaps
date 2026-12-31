@testable import Organic_Maps__Debug_
import XCTest

final class BottomTabBarTests: XCTestCase {
  func testAboutButtonIcon() {
    let cases: [(isCrowdfunding: Bool, isNY: Bool, iconWithDonateUrl: Organic_Maps__Debug_.ImageResource)] = [
      (false, false, .logo),
      (false, true, .icChristmasTree),
      (true, false, .icCrowdfunding),
      (true, true, .icCrowdfunding),
    ]

    for (isCrowdfunding, isNY, iconWithDonateUrl) in cases {
      let flags = "crowdfunding=\(isCrowdfunding), NY=\(isNY)"
      XCTAssertEqual(BottomTabBarInteractor.aboutButtonIcon(hasDonateUrl: false, isCrowdfunding: isCrowdfunding, isNY: isNY),
                     .logo, flags)
      XCTAssertEqual(BottomTabBarInteractor.aboutButtonIcon(hasDonateUrl: true, isCrowdfunding: isCrowdfunding, isNY: isNY),
                     iconWithDonateUrl, flags)
    }
  }
}
