@testable import Organic_Maps__Debug_
import XCTest

final class RoutePointsViewTests: XCTestCase {
  func test_GivenRouteStops_WhenPanelWidens_ThenFirstRowFillsThePanel() throws {
    let view = RoutePointsView()
    view.frame = CGRect(x: 0, y: 0, width: 318, height: view.contentHeight)
    view.layoutIfNeeded()

    let collection = try XCTUnwrap(view.subviews.first as? UICollectionView)
    collection.layoutIfNeeded()
    let firstRow = IndexPath(item: 0, section: 0)
    let initialLayout = try XCTUnwrap(collection.layoutAttributesForItem(at: firstRow))
    XCTAssertEqual(initialLayout.frame.width, 318, accuracy: 0.5)

    view.frame.size.width = 398
    view.layoutIfNeeded()
    collection.layoutIfNeeded()

    let resizedLayout = try XCTUnwrap(collection.layoutAttributesForItem(at: firstRow))
    XCTAssertEqual(resizedLayout.frame.minX, 0, accuracy: 0.5)
    XCTAssertEqual(resizedLayout.frame.width, 398, accuracy: 0.5)
  }
}

final class RoutePointCollectionViewCellTests: XCTestCase {
  private let cellSize = CGSize(width: 320, height: 50)

  func test_GivenFinishAndAddCells_WhenSiblingOrderChanges_ThenDotsStayVisibleInLTRAndRTL() throws {
    for direction in [UISemanticContentAttribute.forceLeftToRight, .forceRightToLeft] {
      let finishFirst = try renderPair(direction: direction, finishFirst: true)
      let addFirst = try renderPair(direction: direction, finishFirst: false)
      XCTAssertEqual(finishFirst, addFirst, "Connector changed with cell order in \(direction)")
    }
  }

  func testFixedTrackRowsKeepNativeGeometryTypographyAndConnectorAppearance() throws {
    for appearance in [UIUserInterfaceStyle.light, .dark] {
      for direction in [UISemanticContentAttribute.forceLeftToRight, .forceRightToLeft] {
        let size = CGSize(width: 320, height: RoutePointCollectionViewCell.height())
        let ordinary = RoutePointCollectionViewCell(frame: CGRect(origin: .zero, size: size))
        let fixed = RoutePointCollectionViewCell(frame: CGRect(origin: .zero, size: size))
        var model = try RoutePointCollectionViewCell.PointViewModel(title: "A long track name that should use the space of both hidden controls",
                                                                    accessibilityRole: nil,
                                                                    image: XCTUnwrap(UIImage(named: "route-point-1")),
                                                                    usesCurrentPositionIcon: false, showCloseButton: false,
                                                                    maskedCorners: [], isPlaceholder: false, showSeparator: false,
                                                                    onCloseHandler: nil)
        ordinary.configure(with: .point(model), topConnector: .solid, bottomConnector: .solid)
        model.showReorderButton = false
        fixed.configure(with: .point(model), topConnector: .solid, bottomConnector: .solid)
        for cell in [ordinary, fixed] {
          cell.overrideUserInterfaceStyle = appearance
          func apply(_ view: UIView) {
            view.semanticContentAttribute = direction
            view.subviews.forEach(apply)
            view.applyTheme()
          }
          apply(cell)
          cell.layoutIfNeeded()
        }
        let ordinaryBackground = try XCTUnwrap(ordinary.contentView.subviews.first)
        let fixedBackground = try XCTUnwrap(fixed.contentView.subviews.first)
        XCTAssertEqual(fixedBackground.frame, ordinaryBackground.frame)
        XCTAssertEqual(fixedBackground.backgroundColor, ordinaryBackground.backgroundColor)
        XCTAssertEqual(fixedBackground.layer.cornerRadius, ordinaryBackground.layer.cornerRadius)
        let ordinaryIcon = try XCTUnwrap(ordinaryBackground.subviews.compactMap { $0 as? UIImageView }.first)
        let fixedIcon = try XCTUnwrap(fixedBackground.subviews.compactMap { $0 as? UIImageView }.first)
        XCTAssertEqual(fixedIcon.frame, ordinaryIcon.frame)
        XCTAssertEqual(fixedIcon.bounds.size, CGSize(width: 28, height: 28))
        let ordinaryText = try XCTUnwrap(ordinaryBackground.subviews.compactMap { $0 as? UIStackView }.first)
        let fixedText = try XCTUnwrap(fixedBackground.subviews.compactMap { $0 as? UIStackView }.first)
        XCTAssertEqual(fixedText.arrangedSubviews.count, 1)
        XCTAssertGreaterThan(fixedText.frame.width, ordinaryText.frame.width)
        let ordinaryTitle = try XCTUnwrap(ordinaryText.arrangedSubviews.first as? UILabel)
        let fixedTitle = try XCTUnwrap(fixedText.arrangedSubviews.first as? UILabel)
        XCTAssertEqual(fixedTitle.font, ordinaryTitle.font)
        XCTAssertEqual(fixedTitle.textColor, ordinaryTitle.textColor)
        XCTAssertEqual(try iconColumnImage(fixed, direction: direction), try iconColumnImage(ordinary, direction: direction))
        XCTAssertTrue(fixedBackground.subviews.compactMap { $0 as? UIButton }.allSatisfy(\.isHidden))
        XCTAssertEqual(fixed.accessibilityLabel, model.title)
        XCTAssertTrue(fixed.isAccessibilityElement)
        XCTAssertEqual(fixed.accessibilityTraits, .staticText)
        XCTAssertFalse(fixed.accessibilityActivate())
        model.showReorderButton = true
        fixed.configure(with: .point(model), topConnector: .solid, bottomConnector: .solid)
        XCTAssertEqual(fixedBackground.subviews.compactMap { $0 as? UIButton }.filter { !$0.isHidden }.count, 1)
      }
    }
  }

  func testRoutePointAndAddRowExposeTheirVoiceOverActions() {
    let cell = RoutePointCollectionViewCell(frame: CGRect(origin: .zero, size: cellSize))
    var edits = 0
    var movesUp = 0
    var movesDown = 0
    var removals = 0
    cell.onAccessibilitySelect = { edits += 1 }
    cell.onAccessibilityMoveUp = { movesUp += 1 }
    cell.onAccessibilityMoveDown = { movesDown += 1 }
    var stop = RoutePointCollectionViewCell.PointViewModel(
      title: "Kraków", accessibilityRole: "Stop 1", image: .routePointFinish, usesCurrentPositionIcon: false,
      showCloseButton: true, maskedCorners: [], isPlaceholder: false, showSeparator: false,
      onCloseHandler: { removals += 1 }
    )
    stop.showReorderButton = true
    cell.configure(with: .point(stop), topConnector: .solid, bottomConnector: .solid)

    XCTAssertTrue(cell.isAccessibilityElement)
    XCTAssertEqual(cell.accessibilityTraits, .button)
    XCTAssertEqual(cell.accessibilityLabel, "Stop 1")
    XCTAssertEqual(cell.accessibilityValue, "Kraków")
    XCTAssertTrue(cell.accessibilityActivate())
    for action in cell.accessibilityCustomActions ?? [] {
      XCTAssertTrue(action.actionHandler?(action) ?? false)
    }
    XCTAssertEqual(edits, 1)
    XCTAssertEqual(movesUp, 1)
    XCTAssertEqual(movesDown, 1)
    XCTAssertEqual(removals, 1)

    cell.prepareForReuse()
    cell.onAccessibilitySelect = { edits += 1 }
    cell.configure(with: .addPoint, topConnector: .threeDots, bottomConnector: .none)
    XCTAssertTrue(cell.isAccessibilityElement)
    XCTAssertEqual(cell.accessibilityTraits, .button)
    XCTAssertEqual(cell.accessibilityLabel, L("route_add_destination"))
    XCTAssertNil(cell.accessibilityValue)
    XCTAssertTrue(cell.accessibilityActivate())
    XCTAssertEqual(edits, 2)
    XCTAssertTrue(cell.accessibilityCustomActions?.isEmpty ?? true)
  }

  private func iconColumnImage(_ cell: RoutePointCollectionViewCell, direction: UISemanticContentAttribute) throws -> Data {
    let originX: CGFloat = direction == .forceRightToLeft ? cell.bounds.width - 52 : 0
    let size = CGSize(width: 52, height: cell.bounds.height)
    let format = UIGraphicsImageRendererFormat.default()
    format.scale = 2
    let image = UIGraphicsImageRenderer(size: size, format: format).image { context in
      context.cgContext.translateBy(x: -originX, y: 0)
      cell.layer.render(in: context.cgContext)
    }
    return try XCTUnwrap(image.pngData())
  }

  private func renderPair(direction: UISemanticContentAttribute, finishFirst: Bool) throws -> Data {
    let container = UIView(frame: CGRect(x: 0, y: 0, width: cellSize.width, height: cellSize.height * 2))
    container.backgroundColor = .white
    container.semanticContentAttribute = direction

    let finish = RoutePointCollectionViewCell(frame: CGRect(origin: .zero, size: cellSize))
    let finishModel = RoutePointCollectionViewCell.PointViewModel(
      title: "Finish",
      accessibilityRole: nil,
      image: UIImage.routePointFinish,
      usesCurrentPositionIcon: false,
      showCloseButton: false,
      maskedCorners: [],
      isPlaceholder: false,
      showSeparator: true,
      onCloseHandler: nil
    )
    finish.configure(with: .point(finishModel), topConnector: .solid, bottomConnector: .threeDots)

    let add = RoutePointCollectionViewCell(frame: CGRect(x: 0, y: cellSize.height,
                                                         width: cellSize.width, height: cellSize.height))
    add.configure(with: .addPoint, topConnector: .threeDots, bottomConnector: .none)
    finish.semanticContentAttribute = direction
    add.semanticContentAttribute = direction
    finish.contentView.semanticContentAttribute = direction
    add.contentView.semanticContentAttribute = direction
    finish.contentView.subviews.forEach { $0.semanticContentAttribute = direction }
    add.contentView.subviews.forEach { $0.semanticContentAttribute = direction }

    if finishFirst {
      container.addSubview(finish)
      container.addSubview(add)
    } else {
      container.addSubview(add)
      container.addSubview(finish)
    }
    container.layoutIfNeeded()
    finish.layoutIfNeeded()
    add.layoutIfNeeded()

    try assertConnectorAligned(in: finish, direction: direction)
    try assertConnectorAligned(in: add, direction: direction)

    let format = UIGraphicsImageRendererFormat.default()
    format.scale = 2
    format.opaque = true
    let image = UIGraphicsImageRenderer(bounds: container.bounds, format: format).image { context in
      container.layer.render(in: context.cgContext)
    }
    return try XCTUnwrap(image.pngData())
  }

  private func assertConnectorAligned(in cell: RoutePointCollectionViewCell,
                                      direction: UISemanticContentAttribute) throws {
    let background = try XCTUnwrap(cell.contentView.subviews.first)
    let icon = try XCTUnwrap(background.subviews.compactMap { $0 as? UIImageView }.first)
    let connector = try XCTUnwrap(background.layer.sublayers?.compactMap { $0 as? CAShapeLayer }.first)
    let path = try XCTUnwrap(connector.path)

    XCTAssertTrue(connector.masksToBounds)
    XCTAssertEqual(path.boundingBoxOfPath.midX, icon.frame.midX, accuracy: 0.5)
    if direction == .forceRightToLeft {
      XCTAssertGreaterThan(icon.frame.midX, cell.bounds.midX)
    } else {
      XCTAssertLessThan(icon.frame.midX, cell.bounds.midX)
    }
  }
}
