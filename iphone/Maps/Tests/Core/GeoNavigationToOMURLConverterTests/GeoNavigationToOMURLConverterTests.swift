@testable import Organic_Maps__Debug_
import XCTest

@available(iOS 18.4, *)
final class GeoNavigationToOMURLConverterTests: XCTestCase {
  private let converter = GeoNavigationToOMURLConverter.self

  private let coordinate1 = "1.1,2.2"
  private let coordinate2 = "3.3,4.4"

  // MARK: - Directions tests

  func testDirections_GivenSourceAndDestination_WhenNoWaypoints_ThenBuildRoute() throws {
    let geoUrl = geoURLStub("geo-navigation:///directions?source=\(coordinate1)&destination=\(coordinate2)")
    try assertRoute(geoUrl)
  }

  func test_GivenDirections_WhenSourceDestinationAnd2Waypoints_ThenBuildRouteWithoutWaypoints() throws {
    let geoUrl = geoURLStub("geo-navigation:///directions?source=\(coordinate1)&destination=\(coordinate2)&waypoint=48.0,8.0&waypoint=47.0,8.0")
    try assertRoute(geoUrl)
  }

  func test_GivenDirections_WhenSourceWithoutDestination_ThenFail() {
    let geoUrl = geoURLStub("geo-navigation:///directions?source=\(coordinate1)")
    XCTAssertNil(converter.convert(geoUrl))
  }

  func test_GivenDirections_WhenDestinationIsCoordinatesWithoutSource_ThenShowPlace() throws {
    let geoUrl = geoURLStub("geo-navigation:///directions?destination=\(coordinate1)")
    let omUrl = try XCTUnwrap(converter.convert(geoUrl))
    XCTAssertEqual(omUrl.absoluteString, "om://map?v=1&ll=\(coordinate1)")
    XCTAssertEqual(DeepLinkParser.parseAndSetApiURL(omUrl), .map)
  }

  func test_GivenDirections_WhenDestinationIsTextOrUsesDecimalCommas_ThenSearch() throws {
    let inputs = [
      ("%20PlaceName,%20Berlin%20", "PlaceName, Berlin"),
      ("12345", "12345"),
      ("10,10%2020,20", "10,10 20,20"),
      ("10,10,%2020,20", "10,10, 20,20"),
      ("-22,3534%20-42,7076", "-22,3534 -42,7076"),
      ("10115,%2010117", "10115, 10117"),
    ]
    for (destination, query) in inputs {
      let geoUrl = geoURLStub("geo-navigation:///directions?destination=\(destination)")
      let omUrl = try XCTUnwrap(converter.convert(geoUrl), destination)
      XCTAssertEqual(DeepLinkParser.parseAndSetApiURL(omUrl), .search, destination)
      let components = try XCTUnwrap(URLComponents(url: omUrl, resolvingAgainstBaseURL: false))
      XCTAssertEqual(components.queryItems?.first { $0.name == "query" }?.value, query)
      XCTAssertEqual(DeepLinkSearchData().locale, AppInfo.shared().twoLetterLanguageId)
    }
  }

  func test_GivenDirections_WhenSourceAndDestinationUseNamesInsteadOfCoordinates_ThenFail() {
    let geoUrl = geoURLStub("geo-navigation:///directions?source=StartPoint&destination=EndPoint")
    XCTAssertNil(converter.convert(geoUrl))
  }

  func test_GivenDirections_WhenEndpointHasMalformedCoordinates_ThenFail() {
    let inputs = [
      "source=1,,2&destination=3,4",
      "source=1,2&destination=3,,4",
      "destination=1,,2",
      "destination=,1,2",
      "destination=1,2,",
      "destination=1,,%202",
      "destination=1,%20,2",
      "destination=1,2,3",
    ]
    for query in inputs {
      let geoUrl = geoURLStub("geo-navigation:///directions?\(query)")
      XCTAssertNil(converter.convert(geoUrl), query)
    }
  }

  // MARK: - Place tests

  func test_GivenPlace_WhenHasCoordinatesWithoutAddress_ThenShowPlace() throws {
    let geoUrl = geoURLStub("geo-navigation:///place?coordinate=\(coordinate1)")
    let omUrl = try XCTUnwrap(converter.convert(geoUrl))
    XCTAssertEqual(omUrl.absoluteString, "om://map?v=1&ll=\(coordinate1)")
    XCTAssertEqual(DeepLinkParser.parseAndSetApiURL(omUrl), .map)
  }

  func test_GivenPlace_WhenHasCoordinatesAndAddress_ThenShowPlace() throws {
    let address = "Address"
    let geoUrl = geoURLStub("geo-navigation:///place?coordinate=\(coordinate1)&address=\(address)")
    let omUrl = try XCTUnwrap(converter.convert(geoUrl))
    XCTAssertEqual(omUrl.absoluteString, "om://map?v=1&ll=\(coordinate1)&n=\(address)")
  }

  func test_GivenPlace_WhenNoAddressNoCoordinates_ThenFail() {
    let geoUrl = geoURLStub("geo-navigation:///place?coordinate=&address=")
    XCTAssertNil(converter.convert(geoUrl))
  }

  func test_GivenPlace_WhenBrokenCoordinates_ThenFail() {
    let geoUrl = geoURLStub("geo-navigation:///place?coordinate=1.1")
    XCTAssertNil(converter.convert(geoUrl))
  }

  func test_GivenPlace_WhenCoordinateHasEmptyComponent_ThenFail() {
    for coordinate in ["1,,2", ",1,2", "1,2,"] {
      let geoUrl = geoURLStub("geo-navigation:///place?coordinate=\(coordinate)")
      XCTAssertNil(converter.convert(geoUrl), coordinate)
    }
  }

  func test_GivenPlace_WhenHasAddressWithoutCoordinates_ThenSearch() throws {
    let address = "Address"
    let geoUrl = geoURLStub("geo-navigation:///place?address=\(address)")
    let omUrl = try XCTUnwrap(converter.convert(geoUrl))
    let locale = AppInfo.shared().twoLetterLanguageId
    XCTAssertEqual(omUrl.absoluteString, "om://search?locale=\(locale)&query=\(address)")
    let urlType = DeepLinkParser.parseAndSetApiURL(omUrl)
    switch urlType {
    case .search:
      let sd = DeepLinkSearchData()
      XCTAssertEqual(sd.query.trimmingCharacters(in: .whitespacesAndNewlines), address)
      XCTAssertEqual(sd.locale, AppInfo.shared().twoLetterLanguageId)
    default:
      XCTFail("Unexpected url type")
    }
  }

  private func assertRoute(_ geoURL: URL) throws {
    let originalRoutingType = MWMRouter.type()
    defer { MWMRouter.setType(originalRoutingType) }

    let routingTypes: [(MWMRouterType, MWMRouterType)] = [
      (.vehicle, .vehicle),
      (.pedestrian, .pedestrian),
      (.publicTransport, .publicTransport),
      (.bicycle, .bicycle),
      (.ruler, .vehicle),
    ]
    for (routingType, expectedRoutingType) in routingTypes {
      let mode = MWMRouter.string(from: routingType)
      MWMRouter.setType(routingType)
      let omURL = try XCTUnwrap(converter.convert(geoURL), mode)
      XCTAssertEqual(MWMRouter.type(), routingType, mode)
      XCTAssertEqual(omURL.absoluteString, "om://route?sll=\(coordinate1)&saddr=&dll=\(coordinate2)&daddr=&type=\(MWMRouter.string(from: expectedRoutingType))", mode)
      guard DeepLinkParser.parseAndSetApiURL(omURL) == .route else {
        XCTFail("Unexpected url type for \(mode)")
        continue
      }
      let adapter = try XCTUnwrap(DeepLinkRouteStrategyAdapter(omURL), mode)
      XCTAssertEqual(adapter.p1.latitude, 1.1, accuracy: 1e-6, mode)
      XCTAssertEqual(adapter.p1.longitude, 2.2, accuracy: 1e-6, mode)
      XCTAssertEqual(adapter.p1.type, .start, mode)
      XCTAssertFalse(adapter.p1.isMyPosition, mode)
      XCTAssertEqual(adapter.p2.latitude, 3.3, accuracy: 1e-6, mode)
      XCTAssertEqual(adapter.p2.longitude, 4.4, accuracy: 1e-6, mode)
      XCTAssertFalse(adapter.p2.isMyPosition, mode)
      XCTAssertEqual(adapter.type, expectedRoutingType, mode)
    }
  }

  private func geoURLStub(_ s: String) -> URL {
    guard let url = URL(string: s) else {
      XCTFail("Bad URL: \(s)")
      fatalError()
    }
    return url
  }
}
