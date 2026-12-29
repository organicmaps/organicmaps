class MainTheme: Theme {
  override func register() {
    // These controls define their own dynamic colors. Skip the default table and bar styles.
    add(styleName: TrailStyle.native) { _ in }
    registerStyleSheet(GlobalStyleSheet.self)
    registerStyleSheet(PlacePageStyleSheet.self)
    registerStyleSheet(MapStyleSheet.self)
    registerStyleSheet(BookmarksStyleSheet.self)
    registerStyleSheet(SearchStyleSheet.self)
    registerStyleSheet(FontStyleSheet.self)
    registerStyleSheet(TextColorStyleSheet.self)
  }
}
