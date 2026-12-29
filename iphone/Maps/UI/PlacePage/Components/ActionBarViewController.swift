protocol ActionBarViewControllerDelegate: AnyObject {
  func actionBar(_ actionBar: ActionBarViewController, didPressButton type: ActionBarButtonType)
}

final class ActionBarViewController: UIViewController {
  @IBOutlet var stackView: UIStackView!
  private(set) var downloadButton: ActionBarButton?

  var placePageData: PlacePageData!
  var isTrackRouting = false
  var usesDirtRoamActions = false
  private var usesRows: Bool {
    guard usesDirtRoamActions, UIDevice.current.userInterfaceIdiom == .phone, let placePageData else { return false }
    return placePageData.objectType == .POI || placePageData.objectType == .bookmark
  }

  private var showsShortcuts = false
  private weak var downloadRow: DirtRoamActionRow?
  private var pendingProgress: CGFloat?

  var canAddStop = false
  var canReplaceStop = false
  var shouldAppendNewPoints = false

  private var visibleButtons: [ActionBarButtonType] = []
  private var additionalButtons: [ActionBarButtonType] = []
  private var canRouteToAndFrom: Bool { !canReplaceStop && !shouldAppendNewPoints }

  var usesPlannerShortcuts: Bool {
    usesRows && !isTrackRouting && !canAddStop && canRouteToAndFrom &&
      visibleButtons.contains(.routeTo) && visibleButtons.contains(.routeFrom) && !MWMRouter.isRoutingActive()
  }

  weak var delegate: ActionBarViewControllerDelegate?

  override func viewDidLoad() {
    super.viewDidLoad()
    configureButtons()
  }

  override func viewWillLayoutSubviews() {
    super.viewWillLayoutSubviews()
    // The storyboard's initial width need not match the actual sheet width.
    guard usesRows, showsShortcuts != canFitShortcuts else { return }
    resetButtons()
  }

  override func traitCollectionDidChange(_ previousTraitCollection: UITraitCollection?) {
    super.traitCollectionDidChange(previousTraitCollection)
    guard usesRows, isViewLoaded, previousTraitCollection?.preferredContentSizeCategory != traitCollection.preferredContentSizeCategory else { return }
    view.setNeedsLayout()
  }

  private var canFitShortcuts: Bool {
    // Planning always has four shortcuts. The optional download gets a separate full-width row.
    let count = usesPlannerShortcuts ? 4 : visibleButtons.count
    guard (2 ... 4).contains(count), additionalButtons.isEmpty, !visibleButtons.contains(.more),
          traitCollection.preferredContentSizeCategory <= .large else { return false }
    let available = view.bounds.width - view.safeAreaInsets.left - view.safeAreaInsets.right
    return available >= max(340, 32 + CGFloat(count) * 72 + CGFloat(count - 1) * 8)
  }

  // MARK: - Private methods

  private func configureButtons() {
    if placePageData.isRoutePoint, !isTrackRouting {
      visibleButtons.append(.routeRemoveStop)
    } else if placePageData.roadType != .none, !isTrackRouting {
      let options = RoutingOptions(routerType: MWMRouter.type())
      let avoidance: (RoutingAvoidance, ActionBarButtonType)
      switch placePageData.roadType {
      case .toll:
        avoidance = (.toll, .avoidToll)
      case .ferry:
        avoidance = (.ferry, .avoidFerry)
      case .dirty:
        avoidance = (.dirty, .avoidDirty)
      case .steps:
        avoidance = (.steps, .avoidSteps)
      case .difficultTrail:
        avoidance = (.difficultTrail, .avoidDifficultTrails)
      default:
        fatalError()
      }
      if options.supportedOptions.contains(avoidance.0) {
        visibleButtons.append(avoidance.1)
      }
    } else {
      configDefaultButtons()
    }

    setupButtonsState()
  }

  private func configDefaultButtons() {
    if let mapNodeAttributes = placePageData.mapNodeAttributes {
      switch mapNodeAttributes.mapStatus {
      case .onDiskOutOfDate, .onDisk, .undefined:
        break
      case .downloading, .applying, .inQueue, .error, .notDownloaded, .partly:
        visibleButtons.append(.download)
      @unknown default:
        fatalError()
      }
    }

    var buttons: [ActionBarButtonType] = []
    let routePointButton: ActionBarButtonType = canReplaceStop ? .routeReplaceStop :
      (shouldAppendNewPoints ? .routeAddDestination : .routeAddStop)
    switch placePageData.objectType {
    case .POI, .bookmark, .track, .relationTrack:
      if canRouteToAndFrom {
        buttons.append(.routeFrom)
      }
      if canReplaceStop || shouldAppendNewPoints || canAddStop {
        buttons.append(routePointButton)
      }
      buttons.append(.bookmark)
      if canRouteToAndFrom {
        buttons.append(.routeTo)
      }
      if placePageData.objectType == .track || placePageData.objectType == .relationTrack {
        buttons.append(.routeAlongTrack)
      }
      if placePageData.objectType == .track {
        buttons.append(.track)
      }
    case .trackRecording:
      buttons.append(.deleteTrackRecording)
      buttons.append(.saveTrackRecording)
    @unknown default:
      fatalError()
    }

    guard !buttons.isEmpty else { return }
    let buttonLimit = 5
    let availableSlots = buttonLimit - visibleButtons.count
    if buttons.count > availableSlots {
      let visibleActionCount = availableSlots - 1
      if let index = buttons.firstIndex(of: .routeAlongTrack), index >= visibleActionCount {
        buttons.remove(at: index)
        buttons.insert(.routeAlongTrack, at: visibleActionCount - 1)
      }
      visibleButtons.append(contentsOf: buttons.prefix(visibleActionCount))
      visibleButtons.append(.more)
      additionalButtons.append(contentsOf: buttons.suffix(from: visibleActionCount))
    } else {
      visibleButtons.append(contentsOf: buttons)
    }
  }

  private func setupButtonsState() {
    if usesRows {
      setupActionRows()
      return
    }
    // Download takes priority over routing actions.
    let primaryButton: ActionBarButtonType? = [.download, .routeAlongTrack, .routeTo, .routeAddDestination, .routeReplaceStop]
      .first { visibleButtons.contains($0) }
    for buttonType in visibleButtons {
      let selected = isButtonSelected(buttonType)
      let button = ActionBarButton(delegate: self,
                                   buttonType: buttonType,
                                   isSelected: selected,
                                   isPrimary: buttonType == primaryButton)
      stackView.addArrangedSubview(button)
      switch buttonType {
      case .download:
        downloadButton = button
        updateDownloadButton()
      default:
        break
      }
    }
  }

  private func setupActionRows() {
    view.styleName = TrailStyle.native
    view.backgroundColor = TrailStyle.bg
    showsShortcuts = canFitShortcuts
    let planning = usesPlannerShortcuts
    let shortcuts: UIStackView
    if showsShortcuts && planning {
      shortcuts = UIStackView()
      stackView.addArrangedSubview(shortcuts)
    } else {
      shortcuts = stackView
    }
    stackView.axis = .vertical
    stackView.alignment = .fill
    stackView.distribution = .fill
    stackView.spacing = 0
    stackView.insetsLayoutMarginsFromSafeArea = false
    stackView.isLayoutMarginsRelativeArrangement = false
    stackView.directionalLayoutMargins = .zero
    if showsShortcuts {
      shortcuts.axis = .horizontal
      shortcuts.distribution = .fillEqually
      shortcuts.spacing = 8
      shortcuts.insetsLayoutMarginsFromSafeArea = false
      shortcuts.isLayoutMarginsRelativeArrangement = true
      shortcuts.directionalLayoutMargins = .init(top: 6, leading: 16, bottom: 6, trailing: 16)
    }
    // Keep the existing route, stop and download eligibility rules.
    let available = visibleButtons.filter { $0 != .more } + additionalButtons
    let priority: [ActionBarButtonType] = planning ? [.routeTo, .bookmark, .routeFrom] :
      [.routeTo, .routeReplaceStop, .routeAddDestination, .bookmark]
    let actions = priority.filter { available.contains($0) } + available.filter { !priority.contains($0) }
    view.isHidden = actions.isEmpty
    for (index, type) in actions.enumerated() {
      let shortcut = showsShortcuts && !(planning && type == .download)
      let container: UIStackView = shortcut ? shortcuts : stackView
      let row = DirtRoamActionRow(type: type, selected: isButtonSelected(type),
                                  node: placePageData.mapNodeAttributes, divider: index > 0,
                                  shortcut: shortcut, planning: planning)
      row.addAction(UIAction { [weak self] _ in
        guard let self else { return }
        if type == .download {
          // A node may finish while the finger is down. Never forward an ineligible action.
          guard let node = self.placePageData.mapNodeAttributes,
                Self.canDownload(node.mapStatus), Self.canDownload(node.nodeStatus) else {
            self.resetButtons()
            return
          }
        }
        self.tapOnButton(with: type)
      }, for: .touchUpInside)
      container.addArrangedSubview(row)
      if planning && type == .routeFrom {
        let measure = DirtRoamActionRow(measureShortcut: shortcut)
        measure.addAction(UIAction { [weak self] _ in
          guard let self, self.usesPlannerShortcuts else { return }
          DirtRoamPlanner.start(at: self.placePageData.locationCoordinate, measure: true)
        }, for: .touchUpInside)
        container.addArrangedSubview(measure)
      }
      if type == .download {
        downloadRow = row
        updateDownloadButton()
      }
    }
  }

  private static func canDownload(_ status: MapNodeStatus) -> Bool {
    switch status {
    case .downloading, .applying, .inQueue, .error, .notDownloaded, .partly: return true
    default: return false
    }
  }

  private func isButtonSelected(_ buttonType: ActionBarButtonType) -> Bool {
    switch buttonType {
    case .bookmark:
      return placePageData.bookmarkData != nil
    case .track:
      return placePageData.trackData != nil
    default:
      return false
    }
  }

  private func showMore() {
    let actionSheet = UIAlertController(title: placePageData.previewData.title,
                                        message: placePageData.previewData.subtitle,
                                        preferredStyle: .actionSheet)
    for button in additionalButtons {
      let selected = isButtonSelected(button)
      let action = UIAlertAction(title: titleForButton(button, selected),
                                 style: .default,
                                 handler: { [weak self] _ in
                                   guard let self = self else { return }
                                   self.delegate?.actionBar(self, didPressButton: button)
                                 })
      actionSheet.addAction(action)
    }
    actionSheet.addAction(UIAlertAction(title: L("cancel"), style: .cancel))
    if let popover = actionSheet.popoverPresentationController, let sourceView = stackView.arrangedSubviews.last {
      popover.sourceView = sourceView
      popover.sourceRect = sourceView.bounds
    }
    present(actionSheet, animated: true)
  }

  // MARK: - Public methods

  func resetButtons() {
    // Outlets are not connected before the view loads; viewDidLoad builds the buttons from current data.
    guard isViewLoaded else { return }
    for arrangedSubview in stackView.arrangedSubviews {
      stackView.removeArrangedSubview(arrangedSubview)
      arrangedSubview.removeFromSuperview()
    }
    visibleButtons.removeAll()
    additionalButtons.removeAll()
    downloadButton = nil
    downloadRow = nil
    configureButtons()
  }

  /// Every place page layout with this action bar has to follow the node status: the download button
  /// disappears with the map's own download, and a tap on a stale one has nothing to do.
  func updateMapNodeStatus() {
    if usesRows {
      if placePageData.mapNodeAttributes?.nodeStatus != .downloading { pendingProgress = nil }
      resetButtons()
      return
    }
    updateDownloadButton()
    guard let mapNodeAttributes = placePageData.mapNodeAttributes else { return }
    switch mapNodeAttributes.mapStatus {
    case .onDisk, .onDiskOutOfDate, .undefined, .inQueue:
      resetButtons()
    default:
      break
    }
  }

  /// Progress may arrive before the storyboard connects the outlets.
  func updateDownloadProgress(_ fraction: CGFloat) {
    guard fraction.isFinite else { return }
    let value = max(0, min(1, fraction))
    if usesRows {
      pendingProgress = value
      downloadRow?.setProgress(value)
    } else {
      downloadButton?.mapDownloadProgress?.progress = CGFloat(AppConstants.maxProgress) * value
    }
  }

  func updateDownloadButton() {
    if usesRows {
      guard let node = placePageData.mapNodeAttributes, node.nodeStatus == .downloading else { return }
      updateDownloadProgress(pendingProgress ?? CGFloat(node.downloadingProgress))
      return
    }
    guard let downloadButton = downloadButton, let mapNodeAttributes = placePageData.mapNodeAttributes else { return }
    switch mapNodeAttributes.nodeStatus {
    case .downloading:
      downloadButton.mapDownloadProgress?.progress = CGFloat(AppConstants.maxProgress * mapNodeAttributes.downloadingProgress)
    case .applying, .inQueue:
      downloadButton.mapDownloadProgress?.state = .spinner
    case .error:
      downloadButton.mapDownloadProgress?.state = .failed
    case .onDisk, .undefined, .onDiskOutOfDate:
      downloadButton.mapDownloadProgress?.state = .completed
    case .notDownloaded, .partly:
      downloadButton.mapDownloadProgress?.state = .normal
    @unknown default:
      fatalError()
    }
  }
}

extension ActionBarViewController: ActionBarButtonDelegate {
  func tapOnButton(with type: ActionBarButtonType) {
    switch type {
    case .more:
      showMore()
    default:
      delegate?.actionBar(self, didPressButton: type)
    }
  }
}

private final class DirtRoamActionRow: UIControl {
  private let progress = UIProgressView(progressViewStyle: .default)
  private let percentage = UILabel()
  private let shortcut: Bool

  override var intrinsicContentSize: CGSize {
    shortcut ? CGSize(width: UIView.noIntrinsicMetric, height: 68) : super.intrinsicContentSize
  }

  override var isHighlighted: Bool {
    didSet {
      if shortcut {
        alpha = isHighlighted ? 0.62 : 1
      } else {
        backgroundColor = isHighlighted ? TrailStyle.surface : TrailStyle.bg
      }
    }
  }

  convenience init(measureShortcut: Bool) {
    let title = NSLocalizedString("dirtroam_measure_distance", value: "Medir distancia", comment: "")
    self.init(title: title, caption: title, symbol: "ruler", primary: false, divider: true,
              shortcut: measureShortcut, planning: true)
  }

  convenience init(type: ActionBarButtonType, selected: Bool, node: MapNodeAttributes?,
                   divider: Bool, shortcut: Bool, planning: Bool) {
    let status = node?.nodeStatus
    var title = titleForButton(type, selected)
    var symbol: String
    var busy = false
    var downloading = false
    var useMark = false
    let primary = type == .routeTo || type == .routeReplaceStop || type == .routeAddDestination
    switch type {
    case .routeTo where planning:
      title = NSLocalizedString("dirtroam_go_here", value: "Ir aquí", comment: "")
      symbol = "car.fill"
    case .routeFrom where planning:
      title = NSLocalizedString("dirtroam_create_from_here", value: "Crear ruta desde aquí", comment: "")
      symbol = "point.topleft.down.curvedto.point.bottomright.up"
    case .routeTo: symbol = "location.fill"
    case .routeFrom: symbol = "flag"
    case .routeAddStop: symbol = "plus.circle"
    case .routeAddDestination: symbol = "flag.fill"
    case .routeReplaceStop: symbol = "arrow.triangle.2.circlepath"
    case .routeRemoveStop: symbol = "minus.circle"
    case .bookmark:
      if selected {
        symbol = "bookmark.slash"
        title = L("placepage_delete_bookmark_button")
      } else if BookmarksManager.shared().hasRecentlyDeletedBookmark() {
        symbol = "arrow.uturn.backward"
        title = L("restore")
      } else {
        symbol = "bookmark"
        useMark = true
      }
    case .download:
      symbol = "arrow.down.circle"
      switch status {
      case .downloading, .inQueue, .applying:
        symbol = "xmark.circle"
        title = L("cancel_download")
        downloading = status == .downloading
        busy = !downloading
      case .error:
        symbol = "arrow.clockwise"
        title = L("downloader_retry")
      default:
        if !shortcut {
          title = NSLocalizedString("dirtroam_download_map", value: "Descargar mapa sin conexión", comment: "")
          if let size = node?.downloadingSize, size > 0 { title += " · " + formattedSize(size) }
        }
      }
    case .avoidToll: symbol = "creditcard"
    case .avoidFerry: symbol = "ferry"
    case .avoidDirty, .avoidDifficultTrails: symbol = "mountain.2"
    case .avoidSteps: symbol = "figure.stairs"
    case .call: symbol = "phone"
    default: symbol = "map"
    }
    var caption = title
    if shortcut {
      switch type {
      case .routeTo where !planning: caption = "Ir"
      case .routeFrom where !planning: caption = "Desde"
      case .routeReplaceStop: caption = "Cambiar"
      case .routeAddDestination: caption = L("pick_destination")
      case .routeAddStop: caption = L("editor_add_place_title")
      case .bookmark where selected: caption = L("delete")
      case .download where downloading || busy: caption = L("cancel")
      default: break
      }
    }
    self.init(title: title, caption: caption, symbol: symbol, primary: primary, divider: divider,
              shortcut: shortcut, planning: planning, busy: busy, downloading: downloading, useMark: useMark)
  }

  private init(title: String, caption: String, symbol: String, primary: Bool, divider: Bool,
               shortcut: Bool, planning: Bool, busy: Bool = false, downloading: Bool = false, useMark: Bool = false) {
    self.shortcut = shortcut
    super.init(frame: .zero)
    styleName = TrailStyle.native
    backgroundColor = TrailStyle.bg
    isAccessibilityElement = true
    accessibilityTraits = .button
    accessibilityLabel = title
    if shortcut {
      setupShortcut(title: caption, symbol: symbol, primary: primary, busy: busy,
                    downloading: downloading, planning: planning)
      return
    }

    let icon = UIImageView(image: useMark ? TrailStyle.markPin : UIImage(systemName: symbol) ?? UIImage(systemName: "map"))
    icon.preferredSymbolConfiguration = UIImage.SymbolConfiguration(pointSize: 20, weight: .medium)
    icon.tintColor = primary ? TrailStyle.orange : TrailStyle.ink
    icon.contentMode = .scaleAspectFit
    icon.widthAnchor.constraint(equalToConstant: 24).isActive = true

    let text = UILabel()
    text.styleName = TrailStyle.native
    text.numberOfLines = 0
    text.font = .preferredFont(forTextStyle: primary ? .headline : .body)
    text.adjustsFontForContentSizeCategory = true
    text.textColor = TrailStyle.ink
    text.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
    text.text = title
    let content = UIStackView(arrangedSubviews: [text])
    content.axis = .vertical
    content.spacing = 6

    let line = UIStackView(arrangedSubviews: [icon, content])
    line.alignment = .center
    line.spacing = 16
    line.isUserInteractionEnabled = false
    line.translatesAutoresizingMaskIntoConstraints = false
    addSubview(line)
    NSLayoutConstraint.activate([
      line.leadingAnchor.constraint(equalTo: leadingAnchor, constant: 16),
      line.trailingAnchor.constraint(equalTo: trailingAnchor, constant: -16),
      line.topAnchor.constraint(equalTo: topAnchor, constant: 15),
      line.bottomAnchor.constraint(equalTo: bottomAnchor, constant: -15)
    ])
    if divider {
      let separator = UIView()
      separator.isUserInteractionEnabled = false
      separator.translatesAutoresizingMaskIntoConstraints = false
      separator.backgroundColor = TrailStyle.ink.withAlphaComponent(0.14)
      addSubview(separator)
      NSLayoutConstraint.activate([
        separator.leadingAnchor.constraint(equalTo: text.leadingAnchor),
        separator.trailingAnchor.constraint(equalTo: line.trailingAnchor),
        separator.topAnchor.constraint(equalTo: topAnchor),
        separator.heightAnchor.constraint(equalToConstant: 1 / max(1, traitCollection.displayScale))
      ])
    }
    if downloading {
      progress.progressTintColor = TrailStyle.orange
      progress.trackTintColor = TrailStyle.ink.withAlphaComponent(0.12)
      content.addArrangedSubview(progress)
      percentage.styleName = TrailStyle.native
      percentage.font = .monospacedDigitSystemFont(ofSize: 15, weight: .semibold)
      percentage.textColor = TrailStyle.ink
      line.addArrangedSubview(percentage)
    } else if busy {
      let spinner = UIActivityIndicatorView(style: .medium)
      spinner.color = TrailStyle.ink
      spinner.startAnimating()
      line.addArrangedSubview(spinner)
    }
  }

  private func setupShortcut(title: String, symbol: String, primary: Bool, busy: Bool,
                             downloading: Bool, planning: Bool) {
    let foreground = primary ? TrailStyle.pine : TrailStyle.ink
    backgroundColor = primary ? TrailStyle.orange : TrailStyle.surface
    layer.cornerRadius = 14
    layer.cornerCurve = .continuous

    let icon = UIImageView(image: UIImage(systemName: symbol) ?? UIImage(systemName: "map"))
    icon.preferredSymbolConfiguration = UIImage.SymbolConfiguration(pointSize: 20, weight: .semibold)
    icon.tintColor = foreground
    icon.contentMode = .scaleAspectFit
    let top = UIStackView()
    top.alignment = .center
    top.spacing = 3
    if busy {
      let spinner = UIActivityIndicatorView(style: .medium)
      spinner.color = foreground
      spinner.startAnimating()
      top.addArrangedSubview(spinner)
    } else {
      top.addArrangedSubview(icon)
    }

    let caption = UILabel()
    caption.styleName = TrailStyle.native
    caption.font = .systemFont(ofSize: planning ? 12 : 13, weight: .semibold)
    if planning {
      caption.numberOfLines = 2
      caption.heightAnchor.constraint(equalToConstant: ceil(caption.font.lineHeight * 2)).isActive = true
    }
    caption.textColor = foreground
    caption.textAlignment = .center
    caption.adjustsFontSizeToFitWidth = true
    caption.minimumScaleFactor = 0.83
    caption.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
    caption.text = title

    let column = UIStackView(arrangedSubviews: [top, caption])
    column.axis = .vertical
    column.alignment = .center
    column.spacing = 5
    column.isUserInteractionEnabled = false
    column.translatesAutoresizingMaskIntoConstraints = false
    addSubview(column)
    NSLayoutConstraint.activate([
      heightAnchor.constraint(greaterThanOrEqualToConstant: 68),
      column.leadingAnchor.constraint(equalTo: leadingAnchor, constant: 4),
      column.trailingAnchor.constraint(equalTo: trailingAnchor, constant: -4),
      column.centerYAnchor.constraint(equalTo: centerYAnchor),
      column.topAnchor.constraint(greaterThanOrEqualTo: topAnchor, constant: 6),
      caption.widthAnchor.constraint(equalTo: column.widthAnchor)
    ])
    if downloading {
      percentage.styleName = TrailStyle.native
      percentage.textColor = foreground
      percentage.font = .monospacedDigitSystemFont(ofSize: 11, weight: .semibold)
      top.addArrangedSubview(percentage)
      progress.trackTintColor = foreground.withAlphaComponent(0.12)
      progress.progressTintColor = TrailStyle.orange
      progress.translatesAutoresizingMaskIntoConstraints = false
      progress.isUserInteractionEnabled = false
      addSubview(progress)
      NSLayoutConstraint.activate([
        progress.leadingAnchor.constraint(equalTo: leadingAnchor, constant: 10),
        progress.trailingAnchor.constraint(equalTo: trailingAnchor, constant: -10),
        progress.bottomAnchor.constraint(equalTo: bottomAnchor, constant: -6)
      ])
    }
  }

  required init?(coder: NSCoder) { fatalError() }

  func setProgress(_ fraction: CGFloat) {
    guard progress.superview != nil else { return }
    progress.progress = Float(fraction)
    percentage.text = "\(Int(fraction * 100))%"
    accessibilityValue = percentage.text
  }
}
