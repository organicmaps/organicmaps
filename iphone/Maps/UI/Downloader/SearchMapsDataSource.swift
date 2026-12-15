class SearchMapsDataSource {
  typealias SearchCallback = (Bool) -> Void

  private var searchResults: [MapSearchResult] = []
  private var searchId = 0
}

extension SearchMapsDataSource: IDownloaderDataSource {
  var isEmpty: Bool {
    searchResults.isEmpty
  }

  var title: String {
    ""
  }

  var isRoot: Bool {
    true
  }

  var isSearching: Bool {
    true
  }

  func numberOfSections() -> Int {
    1
  }

  func getParentCountryId() -> String {
    Storage.shared().getRootId()
  }

  func parentAttributes() -> MapNodeAttributes {
    Storage.shared().attributesForRoot()
  }

  func numberOfItems(in _: Int) -> Int {
    searchResults.count
  }

  func item(at indexPath: IndexPath) -> MapNodeAttributes {
    Storage.shared().attributes(forCountry: searchResults[indexPath.item].countryId)
  }

  func matchedName(at indexPath: IndexPath) -> String? {
    searchResults[indexPath.item].matchedName
  }

  func title(for _: Int) -> String {
    L("downloader_search_results")
  }

  func indexTitles() -> [String]? {
    nil
  }

  func dataSourceFor(_ childId: String) -> IDownloaderDataSource {
    AvailableMapsDataSource(childId)
  }

  func reload() -> Bool {
    false
  }

  func search(_ query: String, locale: String, update: @escaping SearchCallback) {
    searchId += 1
    FrameworkHelper.search(inDownloader: query, inputLocale: locale) { [weak self, searchId] results, finished in
      // The table still displays the previous rows until the finished update.
      guard finished, let self, self.searchId == searchId else { return }
      self.searchResults = results
      update(true)
    }
  }

  func cancelSearch() {
    searchId += 1
    searchResults = []
  }
}
