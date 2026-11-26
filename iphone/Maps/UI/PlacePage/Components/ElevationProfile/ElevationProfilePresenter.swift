import Chart
import CoreApi

protocol TrackActivePointPresenter: AnyObject {
  func updateActivePointDistance(_ distance: Double)
  func updateMyPositionDistance(_ distance: Double)
}

protocol ElevationProfilePresenterProtocol:
  UICollectionViewDataSource,
  UICollectionViewDelegateFlowLayout,
  TrackActivePointPresenter {
  func configure()
  func update(with state: ElevationProfileState)
  func onSelectedPointChanged(_ distance: Double)
  func onSelectionFinished(_ distance: Double)
  func onSelectionCancelled()
}

protocol ElevationProfileViewControllerDelegate: AnyObject {
  func routeElevationSection(atDistance distance: Double) -> (entry: Double, finish: Int)?
  func updateMapPoint(distance: Double)
  func didFinishSelectingPoint(distance: Double)
  func didCancelSelectingPoint()
}

extension ElevationProfileViewControllerDelegate {
  func routeElevationSection(atDistance _: Double) -> (entry: Double, finish: Int)? { nil }
  func didFinishSelectingPoint(distance _: Double) {}
  func didCancelSelectingPoint() {}
}

enum ElevationProfileState {
  case track(ElevationProfileDisplayData)
  case trackRecording(ElevationProfileDisplayData)
  case routePreview(ElevationProfileDisplayData)
}

struct ElevationProfileDisplayData {
  let trackInfo: TrackInfo
  var chartData: ElevationProfileChartData
  var activePointDistance: Double
  let myPositionDistance: Double
}

private struct DescriptionsViewModel {
  let title: String
  let value: String
  let imageName: String
}

final class ElevationProfilePresenter: NSObject {
  private weak var view: ElevationProfileViewProtocol?
  private var state: ElevationProfileState?
  private weak var delegate: ElevationProfileViewControllerDelegate?

  private let cellSpacing: CGFloat = 8
  private var descriptionModels: [DescriptionsViewModel]
  private let formatter: ElevationProfileFormatter

  init(view: ElevationProfileViewProtocol,
       state: ElevationProfileState?,
       formatter: ElevationProfileFormatter = ElevationProfileFormatter(),
       delegate: ElevationProfileViewControllerDelegate?) {
    self.view = view
    self.delegate = delegate
    self.formatter = formatter
    self.state = state
    descriptionModels = []
    super.init()
    if let state {
      apply(state: state, configureView: false)
    }
  }

  private static func descriptionModels(for trackInfo: TrackInfo) -> [DescriptionsViewModel] {
    [
      DescriptionsViewModel(title: L("elevation_profile_ascent"),
                            value: trackInfo.ascent,
                            imageName: "ic_em_ascent_24"),
      DescriptionsViewModel(title: L("elevation_profile_descent"),
                            value: trackInfo.descent,
                            imageName: "ic_em_descent_24"),
      DescriptionsViewModel(title: L("elevation_profile_max_elevation"),
                            value: trackInfo.maxElevation,
                            imageName: "ic_em_max_attitude_24"),
      DescriptionsViewModel(title: L("elevation_profile_min_elevation"),
                            value: trackInfo.minElevation,
                            imageName: "ic_em_min_attitude_24"),
    ]
  }
}

extension ElevationProfilePresenter: ElevationProfilePresenterProtocol {
  func update(with state: ElevationProfileState) {
    apply(state: state, configureView: true)
  }

  private func apply(state: ElevationProfileState, configureView: Bool) {
    self.state = state
    switch state {
    case .track(let data), .trackRecording(let data), .routePreview(let data):
      descriptionModels = Self.descriptionModels(for: data.trackInfo)
    }
    if configureView {
      configure()
    }
  }

  private func recordActivePointDistance(_ distance: Double) -> (entry: Double, finish: Int)? {
    guard case .routePreview(var data)? = state else { return nil }
    data.activePointDistance = distance
    if let section = delegate?.routeElevationSection(atDistance: distance) {
      data.chartData.highlightedSection = section
    }
    state = .routePreview(data)
    return data.chartData.highlightedSection
  }

  func updateActivePointDistance(_ distance: Double) {
    let section = recordActivePointDistance(distance)
    guard let view, view.canReceiveUpdates else { return }
    if let section {
      view.setHighlightedSection(entry: section.entry, finish: section.finish)
    }
    view.setActivePointDistance(distance)
  }

  func updateMyPositionDistance(_ distance: Double) {
    guard let view, view.canReceiveUpdates else { return }
    view.setMyPositionDistance(distance)
  }

  func configure() {
    guard let state else { return }
    view?.isChartViewHidden = false

    switch state {
    case .track(let data), .routePreview(let data):
      configureInteractiveProfile(data)
    case .trackRecording(let data):
      configureTrackRecording(data)
    }
  }

  private func configureInteractiveProfile(_ data: ElevationProfileDisplayData) {
    view?.setChartData(ChartPresentationData(data.chartData, formatter: formatter))
    view?.setChartAccessibility(data.chartData, interactive: true)
    reloadDescription()
    view?.userInteractionEnabled = true
    view?.isChartViewInfoHidden = false
    updateActivePointDistance(data.activePointDistance)
    view?.setMyPositionDistance(data.myPositionDistance)
  }

  private func configureTrackRecording(_ data: ElevationProfileDisplayData) {
    view?.setChartData(ChartPresentationData(data.chartData, formatter: formatter))
    view?.setChartAccessibility(data.chartData, interactive: false)
    reloadDescription()
    view?.userInteractionEnabled = false
    view?.isChartViewInfoHidden = true
  }

  func onSelectedPointChanged(_ distance: Double) {
    if let section = recordActivePointDistance(distance), let view, view.canReceiveUpdates {
      view.setHighlightedSection(entry: section.entry, finish: section.finish)
    }
    delegate?.updateMapPoint(distance: distance)
  }

  func onSelectionFinished(_ distance: Double) {
    delegate?.didFinishSelectingPoint(distance: distance)
  }

  func onSelectionCancelled() {
    delegate?.didCancelSelectingPoint()
  }

  private func reloadDescription() {
    view?.reloadDescription()
    let summary = descriptionModels.map { "\($0.title): \($0.value)" }.joined(separator: ", ")
    view?.setDescriptionAccessibility(summary)
  }
}

// MARK: - UICollectionDataSource

extension ElevationProfilePresenter {
  func collectionView(_: UICollectionView, numberOfItemsInSection _: Int) -> Int {
    descriptionModels.count
  }

  func collectionView(_ collectionView: UICollectionView, cellForItemAt indexPath: IndexPath) -> UICollectionViewCell {
    let cell = collectionView.dequeueReusableCell(cell: ElevationProfileDescriptionCell.self, indexPath: indexPath)
    let model = descriptionModels[indexPath.row]
    cell.configure(subtitle: model.title, value: model.value, imageName: model.imageName)
    return cell
  }
}

// MARK: - UICollectionViewDelegateFlowLayout

extension ElevationProfilePresenter {
  func collectionView(_ collectionView: UICollectionView,
                      layout _: UICollectionViewLayout,
                      sizeForItemAt _: IndexPath) -> CGSize {
    let width = collectionView.width
    let cellHeight = collectionView.height
    let modelsCount = CGFloat(descriptionModels.count)
    let horizontalSpacing = cellSpacing * (modelsCount - 1)
    let horizontalInsets = collectionView.contentInset.right + collectionView.contentInset.left
    let cellWidth = (width - horizontalSpacing - horizontalInsets) / modelsCount
    return CGSize(width: cellWidth, height: cellHeight)
  }

  func collectionView(_: UICollectionView,
                      layout _: UICollectionViewLayout,
                      minimumInteritemSpacingForSectionAt _: Int) -> CGFloat {
    cellSpacing
  }
}

struct ElevationProfileChartData {
  struct Line: ChartLine {
    var values: [ChartValue]
    var color: UIColor
    var type: ChartLineType
  }

  var highlightedSection: (entry: Double, finish: Int)?
  let chartValues: [ChartValue]
  let chartLines: [Line]
  let distances: [Double]
  let altitudes: [Double]
  let segmentBoundaryDistances: [Double]
  let maxDistance: Double
  let pointsCount: Int
  let isPlaceholder: Bool

  static func placeholder(altitude: Double) -> ElevationProfileChartData {
    // Keep the placeholder invisible while giving the chart a non-degenerate Y range.
    let values = [
      ChartValue(xValues: 0, y: CGFloat(altitude)),
      ChartValue(xValues: 1, y: CGFloat(altitude + 1)),
    ]
    return ElevationProfileChartData(chartValues: values,
                                     chartLines: [Line(values: values, color: .clear, type: .line)],
                                     distances: [0, 1],
                                     altitudes: [altitude, altitude + 1],
                                     segmentBoundaryDistances: [],
                                     isPlaceholder: true)
  }

  init(_ elevationData: ElevationProfileData) {
    let points = elevationData.points
    let chartValues = points.map { ChartValue(xValues: $0.distance, y: $0.altitude) }
    self.chartValues = chartValues
    chartLines = [Line(values: chartValues, color: .chartLine, type: .line),
                  Line(values: chartValues, color: .chartShadow, type: .lineArea)]
    distances = points.map(\.distance)
    altitudes = points.map(\.altitude)
    segmentBoundaryDistances = elevationData.segmentDistances.map(\.doubleValue)
    isPlaceholder = false
    maxDistance = distances.last ?? 0
    pointsCount = chartValues.count
  }

  private init(chartValues: [ChartValue],
               chartLines: [Line],
               distances: [Double],
               altitudes: [Double],
               segmentBoundaryDistances: [Double],
               isPlaceholder: Bool) {
    self.chartValues = chartValues
    self.chartLines = chartLines
    self.distances = distances
    self.altitudes = altitudes
    self.segmentBoundaryDistances = segmentBoundaryDistances
    self.isPlaceholder = isPlaceholder
    maxDistance = distances.last ?? 0
    pointsCount = chartValues.count
  }

  func altitude(at distance: Double) -> Double? {
    guard !isPlaceholder else { return nil }
    guard let upperIndex = distances.firstIndexAtOrAfter(distance, by: \.self) else {
      return altitudes.last
    }
    guard upperIndex > 0 else { return altitudes.first }
    let lowerIndex = upperIndex - 1
    let span = distances[upperIndex] - distances[lowerIndex]
    guard span > 0 else { return altitudes[upperIndex] }
    let progress = (distance - distances[lowerIndex]) / span
    return altitudes[lowerIndex] + progress * (altitudes[upperIndex] - altitudes[lowerIndex])
  }
}

extension ElevationProfileChartData: ChartData {
  var xAxisValues: [Double] { distances }
  var lines: [ChartLine] { chartLines }
  var segmentDistances: [Double] { segmentBoundaryDistances.filter { $0 > 0 && $0 < maxDistance } }
}
