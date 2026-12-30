@testable import Organic_Maps__Debug_
import XCTest

final class BookmarksListSortingTests: XCTestCase {
  private var view: MockBookmarksListView!
  private var interactor: MockBookmarksSortingInteractor!
  private var presenter: BookmarksListPresenter!
  private var router: MockBookmarksSortingRouter!
  private let cafeZ = MockSortingBookmark(id: 1, name: "Zulu cafe")
  private let museum = MockSortingBookmark(id: 2, name: "Museum")
  private let cafeA = MockSortingBookmark(id: 3, name: "Alpha cafe")

  override func setUp() {
    super.setUp()
    view = MockBookmarksListView()
    interactor = MockBookmarksSortingInteractor(bookmarks: [cafeZ, museum, cafeA])
    router = MockBookmarksSortingRouter()
    presenter = BookmarksListPresenter(view: view, router: router, interactor: interactor)
    presenter.viewDidLoad()
  }

  override func tearDown() {
    presenter = nil
    interactor = nil
    view = nil
    super.tearDown()
  }

  func testAreaOnlyListSupportsSelectionAndAppliesSavedSorting() {
    let meadow = area(id: 1, name: "Meadow")
    interactor = MockBookmarksSortingInteractor(bookmarks: [], tracks: [])
    interactor.setAreas([meadow])
    interactor.availableTypes = [.name]
    interactor.sortingType = .name
    presenter = BookmarksListPresenter(view: view, router: MockBookmarksSortingRouter(), interactor: interactor)
    presenter.viewDidLoad()

    XCTAssertTrue(view.editingEnabled)
    XCTAssertTrue(view.sortingEnabled)
    XCTAssertEqual(interactor.sortCompletions.count, 1)
    let sorted = [BookmarksSection(title: L("areas_title"), bookmarks: nil, tracks: nil, areas: [meadow])]
    interactor.sortCompletions[0](sorted)
    XCTAssertEqual(view.sections.map(\.sectionTitle), [L("areas_title")])
    XCTAssertEqual(view.sections.flatMap(\.editableItems).map(\.itemId), [.area(1)])
    presenter.sort()
    XCTAssertEqual(view.menu.map(\.title), [L("sort_name"), L("sort_default")])
  }

  func testSortedAreasFollowCoreOrderAndReturnAfterClearingSearch() {
    let zulu = area(id: 3, name: "Zulu area")
    let unnamed = area(id: 4, name: "")
    interactor.setAreas([unnamed, zulu])
    presenter.viewDidAppear()
    XCTAssertTrue(view.sortingEnabled)
    presenter.sort()
    view.menu[0].action()
    let sorted = [bookmarksSection("A–Z", [cafeA, museum, cafeZ]),
                  BookmarksSection(title: L("areas_title"), bookmarks: nil, tracks: nil, areas: [zulu, unnamed])]
    interactor.sortCompletions[0](sorted)
    XCTAssertEqual(view.sections.last?.editableItems.map(\.itemId), [.area(3), .area(4)])
    XCTAssertEqual(view.sections.last?.editableItems.map(\.name), ["Zulu area", L("unnamed_area")])

    presenter.search("cafe")
    interactor.searchCompletions[0]([cafeZ])
    XCTAssertEqual(view.sections.flatMap(\.editableItems).map(\.itemId), [.bookmark(1)])

    presenter.cancelSearch()
    interactor.searchCompletions[0]([cafeA])
    interactor.sortCompletions[1](sorted)
    XCTAssertEqual(view.sections.last?.editableItems.map(\.itemId), [.area(3), .area(4)])
  }

  func testAreaSwatchRecolorsOnlyTheAreaWithThatID() throws {
    interactor.setAreas([area(id: 1, name: "Meadow")])
    presenter.viewDidAppear()
    let item = try XCTUnwrap(view.sections.last?.editableItems.first)
    try XCTUnwrap(item.colorDidTapAction)(nil)
    try XCTUnwrap(view.colorCompletion)(.blue)

    XCTAssertEqual(interactor.recoloredIDs, [.area(1)])
  }

  func testAreaEyeUpdatesTheIndividualVisibility() throws {
    interactor.setAreas([area(id: 1, name: "Meadow"), area(id: 2, name: "Field")])
    presenter.viewDidAppear()
    let section = try XCTUnwrap(view.sections.last as? IAreasSectionViewModel)
    section.areas[0].visibilityDidTapAction()

    let updated = try XCTUnwrap(view.sections.last as? IAreasSectionViewModel)
    XCTAssertEqual(updated.areas.map(\.isVisible), [false, true])
    updated.areas[0].visibilityDidTapAction()
    let shown = try XCTUnwrap(view.sections.last as? IAreasSectionViewModel)
    XCTAssertEqual(shown.areas.map(\.isVisible), [true, true])
  }

  func testEditingAnAreaRoutesToItsEditor() throws {
    interactor.setAreas([area(id: 1, name: "Meadow")])
    presenter.viewDidAppear()
    let section = try XCTUnwrap(view.sections.last as? IAreasSectionViewModel)
    presenter.editItem(in: section, at: 0)
    XCTAssertEqual(router.editedAreaID, 1)
  }

  func testMixedDeleteRemovesBookmarksTracksAndAreasImmediately() {
    interactor = MockBookmarksSortingInteractor(bookmarks: [cafeZ], tracks: [MockSortingTrack(id: 1)])
    interactor.setAreas([area(id: 1, name: "Meadow")])
    presenter = BookmarksListPresenter(view: view, router: router, interactor: interactor)
    presenter.viewDidLoad()
    let ids = Set(view.sections.flatMap(\.editableItems).map(\.itemId))
    XCTAssertEqual(ids, [.bookmark(1), .track(1), .area(1)])

    presenter.deleteItems(with: ids)

    XCTAssertEqual(interactor.deletedIDs, ids)
    XCTAssertFalse(view.sections.map(\.sectionTitle).contains(L("areas_title")))
  }

  func testTappingAnAreaOnlyNavigatesWhenItStillExists() throws {
    interactor.setAreas([area(id: 1, name: "Meadow")])
    presenter.viewDidAppear()
    let section = try XCTUnwrap(view.sections.last)

    presenter.selectItem(in: section, at: 0)
    XCTAssertEqual(router.mapVisits, 1)

    interactor.setAreas([])
    presenter.selectItem(in: section, at: 0)
    XCTAssertEqual(router.mapVisits, 1)
    XCTAssertFalse(view.sections.map(\.sectionTitle).contains(L("areas_title")))
  }

  private func area(id: MWMAreaID, name: String) -> Area {
    Area(areaId: id, groupId: 1, name: name, notes: "", color: .red, visible: true)
  }

  private func bookmarksSection(_ title: String, _ bookmarks: [Bookmark]) -> BookmarksSection {
    BookmarksSection(title: title, bookmarks: bookmarks, tracks: nil, areas: nil)
  }

  func testSortingKeepsOnlyMatchingBookmarksInSortedOrder() {
    presenter.search("cafe")
    interactor.searchCompletions[0]([cafeZ, cafeA])
    presenter.sort()
    view.menu[0].action()
    interactor.sortCompletions[0]([bookmarksSection("A–Z", [cafeA, museum, cafeZ])])

    XCTAssertEqual(view.sections.flatMap(\.editableItems).map(\.itemId), [.bookmark(3), .bookmark(1)])
    XCTAssertEqual(view.sections.map(\.sectionTitle), ["A–Z"])
  }

  func testResettingSortIgnoresPendingSortAndKeepsSearchRelevance() throws {
    presenter.search("cafe")
    interactor.searchCompletions[0]([cafeZ, cafeA])
    presenter.sort()
    view.menu[0].action()
    try XCTUnwrap(view.menu.last).action()
    interactor.sortCompletions[0]([bookmarksSection("A–Z", [cafeA, museum, cafeZ])])

    XCTAssertEqual(view.sections.flatMap(\.editableItems).map(\.itemId), [.bookmark(1), .bookmark(3)])
  }

  func testSearchUsesSelectedSortingAndOmitsUnmatchedSectionsAndTracks() {
    presenter.sort()
    view.menu[2].action()
    interactor.sortCompletions[0]([
      bookmarksSection("Cafes", [cafeA, cafeZ]),
      bookmarksSection("Museums", [museum]),
      BookmarksSection(title: "Tracks", bookmarks: nil, tracks: [MockSortingTrack()], areas: nil),
    ])
    presenter.search("cafe")
    interactor.searchCompletions[0]([cafeZ, cafeA])

    XCTAssertEqual(view.sections.flatMap(\.editableItems).map(\.itemId), [.bookmark(3), .bookmark(1)])
    XCTAssertEqual(view.sections.map(\.sectionTitle), ["Cafes"])
  }

  func testLateSortUsesTheCurrentQueryResults() {
    presenter.search("cafe")
    interactor.searchCompletions[0]([cafeZ, cafeA])
    presenter.sort()
    view.menu[0].action()
    presenter.search("museum")
    interactor.searchCompletions[1]([museum])
    interactor.sortCompletions[0]([bookmarksSection("A–Z", [cafeA, museum, cafeZ])])

    XCTAssertEqual(view.sections.flatMap(\.editableItems).map(\.itemId), [.bookmark(2)])
  }

  func testClearingSearchRestoresTheFullSortedCategory() {
    presenter.search("cafe")
    interactor.searchCompletions[0]([cafeZ, cafeA])
    presenter.sort()
    view.menu[0].action()
    let sorted = [bookmarksSection("A–Z", [cafeA, museum, cafeZ]),
                  BookmarksSection(title: "Tracks", bookmarks: nil, tracks: [MockSortingTrack()], areas: nil)]
    interactor.sortCompletions[0](sorted)
    presenter.cancelSearch()
    interactor.sortCompletions[1](sorted)

    XCTAssertEqual(view.sections.flatMap(\.editableItems).map(\.itemId),
                   [.bookmark(3), .bookmark(2), .bookmark(1), .track(99)])
  }

  func testSortingDoesNotReplaceEmptySearchResultsWithTheCategory() {
    presenter.search("no match")
    interactor.searchCompletions[0]([])
    presenter.sort()
    view.menu[0].action()
    interactor.sortCompletions[0]([bookmarksSection("A–Z", [cafeA, museum, cafeZ])])

    XCTAssertTrue(view.sections.isEmpty)
  }

  func testSortFinishingBeforeSearchStillFiltersTheResults() {
    presenter.sort()
    view.menu[0].action()
    presenter.search("cafe")
    interactor.sortCompletions[0]([bookmarksSection("A–Z", [cafeA, museum, cafeZ])])
    interactor.searchCompletions[0]([cafeZ, cafeA])

    XCTAssertEqual(view.sections.flatMap(\.editableItems).map(\.itemId), [.bookmark(3), .bookmark(1)])
  }

  func testLateSearchCannotReapplyFilterAfterCancellation() {
    presenter.search("cafe")
    presenter.cancelSearch()
    interactor.searchCompletions[0]([cafeZ, cafeA])

    XCTAssertEqual(view.sections.flatMap(\.editableItems).map(\.itemId),
                   [.track(99), .bookmark(1), .bookmark(2), .bookmark(3)])
  }

  func testReloadReappliesTheQueryAndSelectedSorting() {
    presenter.search("cafe")
    interactor.searchCompletions[0]([cafeZ, cafeA])
    presenter.sort()
    view.menu[0].action()
    let sorted = [bookmarksSection("A–Z", [cafeA, museum, cafeZ])]
    interactor.sortCompletions[0](sorted)
    presenter.viewDidAppear()
    // The category may have changed while the user was looking at the map.
    interactor.searchCompletions[1]([cafeZ])
    interactor.sortCompletions[1](sorted)

    XCTAssertEqual(view.sections.flatMap(\.editableItems).map(\.itemId), [.bookmark(1)])
  }

  func testReloadRefreshesCategoryMetadata() {
    XCTAssertEqual(view.info?.title, "Test")
    XCTAssertEqual(view.info?.description, "")
    XCTAssertEqual(view.info?.hasDescription, false)
    XCTAssertEqual(view.info?.imageUrl, nil)

    let imageUrl = URL(string: "https://example.com/category.png")
    interactor.updateCategoryMetadata(title: "Updated title",
                                      description: "<b>Updated description</b>",
                                      isHtmlDescription: true,
                                      imageUrl: imageUrl)
    interactor.reloadCategory()

    XCTAssertEqual(view.info?.title, "Updated title")
    XCTAssertEqual(view.info?.description, "<b>Updated description</b>")
    XCTAssertEqual(view.info?.hasDescription, true)
    XCTAssertEqual(view.info?.isHtmlDescription, true)
    XCTAssertEqual(view.info?.imageUrl, imageUrl)
  }

  func testAreaOnlyCategoryOffersKmzAndGeoJsonExport() throws {
    interactor = MockBookmarksSortingInteractor(bookmarks: [], tracks: [])
    interactor.setAreas([area(id: 1, name: "Meadow")])
    presenter = BookmarksListPresenter(view: view, router: router, interactor: interactor)
    presenter.viewDidLoad()
    presenter.more()

    XCTAssertFalse(view.menu.contains { $0.title == L("export_file_gpx") })
    for title in ["export_file", "export_file_geojson"] {
      try XCTUnwrap(view.menu.first { $0.title == L(title) }).action()
    }
    XCTAssertEqual(interactor.exportedTypes, [.kml, .geoJson])
  }

  func testGpxExportRequiresConfirmationOnlyWhileListContainsAreas() throws {
    interactor.setAreas([area(id: 1, name: "Meadow")])
    presenter.more()
    try XCTUnwrap(view.menu.first { $0.title == L("export_file_gpx") }).action()
    XCTAssertTrue(interactor.exportedTypes.isEmpty)
    try XCTUnwrap(view.confirmExport)()
    XCTAssertEqual(interactor.exportedTypes, [.gpx])

    interactor.setAreas([])
    interactor.reloadCategory()
    presenter.more()

    for title in ["export_file", "export_file_gpx", "export_file_geojson"] {
      try XCTUnwrap(view.menu.first { $0.title == L(title) }).action()
    }
    XCTAssertEqual(interactor.exportedTypes, [.gpx, .kml, .gpx, .geoJson])
  }
}

private final class MockSortingBookmark: Bookmark {
  private let id: MWMMarkID
  private let name: String
  init(id: MWMMarkID, name: String) {
    self.id = id
    self.name = name
    super.init()
  }

  override var bookmarkId: MWMMarkID { id }
  override var bookmarkName: String { name }
  override var bookmarkType: String? { nil }
  override var bookmarkColor: UIColor { .red }
  override var bookmarkIconName: String { "" }
  override var locationCoordinate: CLLocationCoordinate2D { CLLocationCoordinate2D(latitude: 0, longitude: 0) }
}

private final class MockSortingTrack: Track {
  private let id: MWMTrackID

  init(id: MWMTrackID = 99) {
    self.id = id
    super.init()
  }

  override var trackId: MWMTrackID { id }
  override var trackName: String { "Test track" }
  override var trackLengthMeters: Int { 100 }
  override var trackColor: UIColor { .blue }
  override var isVisible: Bool { true }
}

private final class MockSortingBookmarkGroup: BookmarkGroup {
  private let items: [Bookmark]
  private let trackItems: [Track]
  var categoryTitle = "Test"
  var categoryDescription = ""
  var categoryDescriptionIsHtml = false
  var categoryImageUrl: URL?
  var areaItems: [Area] = []

  init(bookmarks: [Bookmark], tracks: [Track]) {
    items = bookmarks
    trackItems = tracks
    super.init(categoryId: 1, bookmarksManager: BookmarksManager.shared())
  }

  override var title: String { categoryTitle }
  override var detailedAnnotation: String { categoryDescription }
  override var hasDescription: Bool { !categoryDescription.isEmpty }
  override var isHtmlDescription: Bool { categoryDescriptionIsHtml }
  override var imageUrl: URL? { categoryImageUrl }
  override var bookmarks: [Bookmark] { items }
  override var tracks: [Track] { trackItems }
  override var areas: [Area] { areaItems }
  override var bookmarksCount: Int { items.count }
  override var trackCount: Int { trackItems.count }
  override var areaCount: Int { areaItems.count }
  override var isEmpty: Bool { items.isEmpty && trackItems.isEmpty && areaItems.isEmpty }
}

private final class MockBookmarksSortingInteractor: IBookmarksListInteractor {
  var onCategoryReload: ((GroupReloadingResult) -> Void)?
  var searchCompletions: [([Bookmark]) -> Void] = []
  var sortCompletions: [([BookmarksSection]) -> Void] = []
  var sortingType: BookmarksListSortingType?
  var availableTypes: [BookmarksListSortingType] = [.name, .date, .type]
  var exportedTypes: [FileType] = []
  var recoloredIDs: Set<BookmarksListItemId> = []
  var deletedIDs: Set<BookmarksListItemId> = []
  private let group: MockSortingBookmarkGroup
  init(bookmarks: [Bookmark], tracks: [Track] = [MockSortingTrack()]) {
    group = MockSortingBookmarkGroup(bookmarks: bookmarks, tracks: tracks)
  }

  func getBookmarkGroup() -> BookmarkGroup { group }
  func reloadCategory() { onCategoryReload?(.success) }
  func updateCategoryMetadata(title: String, description: String, isHtmlDescription: Bool, imageUrl: URL?) {
    group.categoryTitle = title
    group.categoryDescription = description
    group.categoryDescriptionIsHtml = isHtmlDescription
    group.categoryImageUrl = imageUrl
  }

  func prepareForSearch() {}
  func setAreas(_ areas: [Area]) { group.areaItems = areas }

  func search(_: String, completion: @escaping ([Bookmark]) -> Void) { searchCompletions.append(completion) }
  func availableSortingTypes(hasMyPosition _: Bool) -> [BookmarksListSortingType] { availableTypes }
  func sort(_ type: BookmarksListSortingType, location _: CLLocation?, completion: @escaping ([BookmarksSection]) -> Void) {
    sortingType = type
    sortCompletions.append(completion)
  }

  func resetSort() { sortingType = nil }
  func lastSortingType() -> BookmarksListSortingType? { sortingType }
  func viewOnMap() {}
  func viewBookmarkOnMap(_: MWMMarkID) {}
  func viewTrackOnMap(_: MWMTrackID) {}
  func viewAreaOnMap(_ areaId: MWMAreaID) -> Bool {
    group.areaItems.contains { $0.areaId == areaId }
  }

  func setArea(_ areaId: MWMAreaID, visible: Bool) {
    setAreas(group.areaItems.map { area in
      area.areaId == areaId ? Area(areaId: areaId, groupId: area.groupId, name: area.name,
                                   notes: area.notes, color: area.color, visible: visible) : area
    })
  }

  func setTrack(_: MWMTrackID, visible _: Bool) {}
  func deleteItems(with ids: Set<BookmarksListItemId>) {
    deletedIDs = ids
    setAreas(group.areaItems.filter { !ids.contains(.area($0.areaId)) })
  }

  func moveItems(with _: Set<BookmarksListItemId>, toGroupId _: MWMMarkGroupID) {}
  func setColor(_: UIColor, for ids: Set<BookmarksListItemId>) { recoloredIDs = ids }
  func deleteBookmarksGroup() {}
  func canDeleteGroup() -> Bool { true }
  func exportFile(fileType: FileType, completion _: @escaping SharingResultCompletionHandler) {
    exportedTypes.append(fileType)
  }
}

final class MockBookmarksListView: IBookmarksListView {
  var sections: [IBookmarksListSectionViewModel] = []
  var menu: [IBookmarksListMenuItem] = []
  var info: IBookmarksListInfoViewModel?
  var editingEnabled = false
  var sortingEnabled = false
  var confirmExport: (() -> Void)?
  var colorCompletion: ((UIColor) -> Void)?
  func setSections(_ sections: [IBookmarksListSectionViewModel]) { self.sections = sections }
  func confirmGpxExportWithoutAreas(_ export: @escaping () -> Void) { confirmExport = export }
  func showMenu(_ items: [IBookmarksListMenuItem], from _: BookmarkToolbarButtonSource) { menu = items }
  func saveSearchStateBeforeShowingOnMap(searchText _: String?) {}
  func setInfo(_ info: IBookmarksListInfoViewModel) { self.info = info }
  func showColorPicker(anchor _: UIView?, currentColor _: UIColor?, _ completion: ((UIColor) -> Void)?) {
    colorCompletion = completion
  }

  func showBatchColorPicker(_: ((UIColor) -> Void)?) {}
  func finishEditing() {}
  func enableEditing(_ enable: Bool) { editingEnabled = enable }
  func enableSorting(_ enable: Bool) { sortingEnabled = enable }
  func share(_: BookmarkExport, displayName _: String) {}
  func showError(title _: String, message _: String) {}
}

private final class MockBookmarksSortingRouter: IBookmarksListRouter {
  var mapVisits = 0
  var editedAreaID: MWMAreaID?
  func listSettings(_: BookmarkGroup, delegate _: CategorySettingsViewControllerDelegate?) {}
  func viewOnMap(_: BookmarkGroup) { mapVisits += 1 }
  func showDescription(_: BookmarkGroup) {}
  func selectGroup(currentGroupId _: MWMMarkGroupID, delegate _: SelectBookmarkGroupViewControllerDelegate?) {}
  func editBookmark(bookmarkId _: MWMMarkID, completion _: @escaping (Bool) -> Void) {}
  func editTrack(trackId _: MWMTrackID, completion _: @escaping (Bool) -> Void) {}
  func editArea(areaId: MWMAreaID, completion _: @escaping (Bool) -> Void) { editedAreaID = areaId }
  func goBack() {}
}
