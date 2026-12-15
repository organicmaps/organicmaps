class DownloadedMapsDataSource {
  private let parentCountryId: String?
  private var countryIds: [String]

  private var searching = false
  private lazy var searchDataSource: IDownloaderDataSource = SearchMapsDataSource()

  init(_ parentId: String? = nil) {
    parentCountryId = parentId
    countryIds = DownloadedMapsDataSource.loadData(parentId)
  }

  private class func loadData(_ parentId: String?) -> [String] {
    let countryIds: [String]
    if let parentId = parentId {
      countryIds = Storage.shared().downloadedCountries(withParent: parentId)
    } else {
      countryIds = Storage.shared().downloadedCountries()
    }

    return countryIds.map {
      CountryIdAndName(countryId: $0, name: Storage.shared().name(forCountry: $0))
    }.sorted {
      $0.countryName.compare($1.countryName) == .orderedAscending
    }.map(\.countryId)
  }

  @discardableResult
  private func reloadData() -> Bool {
    let updatedCountryIds = DownloadedMapsDataSource.loadData(parentCountryId)
    let changed = updatedCountryIds != countryIds
    countryIds = updatedCountryIds
    return changed
  }
}

extension DownloadedMapsDataSource: IDownloaderDataSource {
  var isEmpty: Bool {
    searching ? searchDataSource.isEmpty : countryIds.isEmpty
  }

  var title: String {
    guard let parentCountryId = parentCountryId else {
      return L("download_maps")
    }
    return Storage.shared().name(forCountry: parentCountryId)
  }

  var isRoot: Bool {
    parentCountryId == nil
  }

  var isSearching: Bool {
    searching
  }

  func getParentCountryId() -> String {
    if parentCountryId != nil {
      return parentCountryId!
    }
    return Storage.shared().getRootId()
  }

  func parentAttributes() -> MapNodeAttributes {
    guard let parentId = parentCountryId else {
      return Storage.shared().attributesForRoot()
    }
    return Storage.shared().attributes(forCountry: parentId)
  }

  func numberOfSections() -> Int {
    searching ? searchDataSource.numberOfSections() : 1
  }

  func numberOfItems(in section: Int) -> Int {
    searching ? searchDataSource.numberOfItems(in: section) : countryIds.count
  }

  func item(at indexPath: IndexPath) -> MapNodeAttributes {
    if searching {
      return searchDataSource.item(at: indexPath)
    }
    guard indexPath.section == 0 else { fatalError() }
    let countryId = countryIds[indexPath.item]
    return Storage.shared().attributes(forCountry: countryId)
  }

  func matchedName(at indexPath: IndexPath) -> String? {
    searching ? searchDataSource.matchedName(at: indexPath) : nil
  }

  func title(for section: Int) -> String {
    if searching {
      return searchDataSource.title(for: section)
    }
    if let parentCountryId = parentCountryId {
      let attributes = Storage.shared().attributes(forCountry: parentCountryId)
      return Storage.shared().name(forCountry: parentCountryId) + " (\(formattedSize(attributes.downloadedSize)))"
    }
    let attributes = Storage.shared().attributesForRoot()
    return L("downloader_downloaded_subtitle") + " (\(formattedSize(attributes.downloadedSize)))"
  }

  func indexTitles() -> [String]? {
    nil
  }

  func dataSourceFor(_ childId: String) -> IDownloaderDataSource {
    searching ? searchDataSource.dataSourceFor(childId) : DownloadedMapsDataSource(childId)
  }

  func reload() -> Bool {
    if searching {
      return searchDataSource.reload()
    }
    return reloadData()
  }

  func search(_ query: String, locale: String, update: @escaping (Bool) -> Void) {
    if query.isEmpty {
      cancelSearch()
      update(true)
      return
    }
    searchDataSource.search(query, locale: locale) { [weak self] finished in
      if finished {
        self?.searching = true
        update(finished)
      }
    }
  }

  func cancelSearch() {
    searchDataSource.cancelSearch()
    if searching {
      searching = false
      reloadData()
    }
  }
}
