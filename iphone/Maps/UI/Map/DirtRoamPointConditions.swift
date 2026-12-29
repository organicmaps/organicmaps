import UIKit

extension PointKind {
  var supportsDifficulty: Bool {
    switch self {
    case .ford, .mud, .rocks, .sand, .ruts, .washout, .climb, .descent, .narrow, .gate, .blocked,
         .obstacle, .crossing, .bridge: return true
    default: return false
    }
  }
}

enum TrailDifficulty: String, CaseIterable {
  case easy, moderate, hard, extreme

  var title: String {
    switch self {
    case .easy: return DRL("dirtroam_w_easy")
    case .moderate: return DRL("dirtroam_w_moderate")
    case .hard: return DRL("dirtroam_w_hard")
    case .extreme: return DRL("dirtroam_w_extreme")
    }
  }

  var color: UIColor {
    switch self {
    case .easy: return UIColor(red: 0.05, green: 0.44, blue: 0.34, alpha: 1)
    case .moderate: return UIColor(red: 0.59, green: 0.35, blue: 0.04, alpha: 1)
    case .hard: return UIColor(red: 0.76, green: 0.24, blue: 0.10, alpha: 1)
    case .extreme: return UIColor(red: 0.57, green: 0.09, blue: 0.24, alpha: 1)
    }
  }
}

/// A rating describes this particular passage, independent of the water level or the vehicle.
struct TrailConditions: Equatable {
  static let validDepth = 0...999
  var difficulty: TrailDifficulty?
  var depthCM: Int?
  private(set) var observedAt: Date?

  init(difficulty: TrailDifficulty? = nil, depthCM: Int? = nil) {
    self.difficulty = difficulty
    self.depthCM = depthCM
  }

  init(properties: [String: String]) {
    guard let kind = properties["kind"].flatMap(PointKind.init(rawValue:)), kind.supportsDifficulty else { return }
    difficulty = properties["difficulty"].flatMap(TrailDifficulty.init(rawValue:))
    guard kind == .ford, let raw = properties["depthCM"], let value = Int(raw), Self.validDepth.contains(value) else {
      return
    }
    depthCM = value
    if let seconds = properties["depthObservedAt"].flatMap(Double.init), seconds.isFinite, seconds > 0,
       seconds < 253402300800 {
      observedAt = Date(timeIntervalSince1970: seconds)
    }
  }

  private static let formatter: DateFormatter = {
    let date = DateFormatter()
    date.locale = .autoupdatingCurrent
    date.setLocalizedDateFormatFromTemplate("d MMM yyyy")
    return date
  }()

  var dateText: String? { observedAt.map(Self.formatter.string(from:)) }

  var observedDepthText: String? {
    guard let depthCM else { return nil }
    return [DRL("dirtroam_w_depth_cm", depthCM), dateText].compactMap { $0 }.joined(separator: " · ")
  }

  var summary: String? {
    let parts = [difficulty?.title, depthCM.map { DRL("dirtroam_w_depth_cm", $0) }].compactMap { $0 }
    return parts.isEmpty ? nil : parts.joined(separator: " · ")
  }

  var details: String? {
    let parts = [difficulty?.title, observedDepthText].compactMap { $0 }
    return parts.isEmpty ? nil : parts.joined(separator: " · ")
  }
}

/// Keep a draft when switching categories, but only save the fields applicable to the final kind.
final class TrailConditionsView: UIStackView, UITextFieldDelegate {
  private let initial: TrailConditions
  private var rating: TrailDifficulty?
  private var kind: PointKind = .free
  private let levels = UIStackView()
  private let depthSection = UIStackView()
  private let field = UITextField()
  private let unit = UILabel()
  private let hint = UILabel()
  private let minus = UIButton(type: .system)
  private let plus = UIButton(type: .system)
  private let clearDepth = UIButton(type: .system)
  private let clearRating = UIButton(type: .system)
  private var buttons: [TrailDifficulty: UIButton] = [:]
  private var depth: Int? { field.text.flatMap(Int.init) }

  var value: TrailConditions {
    TrailConditions(difficulty: kind.supportsDifficulty ? rating : nil, depthCM: kind == .ford ? depth : nil)
  }

  var hasChanges: Bool { value.depthCM != initial.depthCM || value.difficulty != initial.difficulty }

  init(initial: TrailConditions) {
    self.initial = initial
    rating = initial.difficulty
    super.init(frame: .zero)
    styleName = TrailStyle.native
    axis = .vertical
    spacing = 4
    addArrangedSubview(header(DRL("dirtroam_w_difficulty"), clear: clearRating, handler: { [weak self] in
      self?.rate(nil)
    }))
    levels.axis = .vertical
    levels.spacing = 6
    addArrangedSubview(levels)
    for level in TrailDifficulty.allCases {
      let button = UIButton(type: .custom)
      button.styleName = TrailStyle.native
      button.accessibilityLabel = level.title
      button.accessibilityIdentifier = "point.difficulty.\(level.rawValue)"
      button.addAction(UIAction { [weak self] _ in self?.rate(level) }, for: .touchUpInside)
      button.titleLabel?.adjustsFontForContentSizeCategory = true
      button.heightAnchor.constraint(greaterThanOrEqualToConstant: 58).isActive = true
      buttons[level] = button
    }
    arrangeLevels()
    setCustomSpacing(10, after: levels)
    depthSection.axis = .vertical
    depthSection.spacing = 6
    addArrangedSubview(depthSection)
    depthSection.addArrangedSubview(header(DRL("dirtroam_w_depth"), clear: clearDepth, handler: { [weak self] in
      self?.setDepth(nil)
    }))
    makeDepthField()
    setDepth(initial.depthCM)
  }

  @available(*, unavailable)
  required init(coder: NSCoder) { fatalError() }

  func show(for kind: PointKind) {
    self.kind = kind
    isHidden = !kind.supportsDifficulty
    depthSection.isHidden = kind != .ford
  }

  private func header(_ text: String, clear: UIButton, handler: @escaping () -> Void) -> UIStackView {
    let title = UILabel()
    title.styleName = TrailStyle.native
    title.text = text
    title.textColor = TrailStyle.ink
    title.font = .preferredFont(forTextStyle: .headline)
    title.adjustsFontForContentSizeCategory = true
    title.numberOfLines = 0
    title.accessibilityTraits = .header
    clear.styleName = TrailStyle.native
    clear.setTitle(DRL("dirtroam_w_clear"), for: .normal)
    clear.setTitleColor(.secondaryLabel, for: .normal)
    clear.titleLabel?.font = .preferredFont(forTextStyle: .subheadline)
    clear.titleLabel?.adjustsFontForContentSizeCategory = true
    clear.accessibilityLabel = clear === clearRating ? DRL("dirtroam_w_clear_rating") : DRL("dirtroam_w_clear_depth")
    clear.contentHorizontalAlignment = .right
    clear.addAction(UIAction { _ in handler() }, for: .touchUpInside)
    clear.setContentCompressionResistancePriority(.required, for: .horizontal)
    clear.setContentHuggingPriority(.required, for: .horizontal)
    clear.widthAnchor.constraint(greaterThanOrEqualToConstant: 48).isActive = true
    let row = UIStackView(arrangedSubviews: [title, clear])
    row.spacing = 6
    row.heightAnchor.constraint(greaterThanOrEqualToConstant: 44).isActive = true
    return row
  }

  private func rate(_ level: TrailDifficulty?) {
    rating = rating == level ? nil : level
    updateLevels()
    UISelectionFeedbackGenerator().selectionChanged()
  }

  private func updateLevels() {
    clearRating.alpha = rating == nil ? 0 : 1
    for (index, level) in TrailDifficulty.allCases.enumerated() {
      guard let button = buttons[level] else { continue }
      let selected = rating == level
      var config = UIButton.Configuration.filled()
      config.title = level.title
      config.cornerStyle = .fixed
      config.background.cornerRadius = 13
      config.baseBackgroundColor = selected ? level.color : TrailStyle.surface
      config.baseForegroundColor = selected ? .white : TrailStyle.ink
      config.imagePlacement = .top
      config.imagePadding = 5
      config.image = Self.gradeIcon(bars: index + 1, selected: selected, color: level.color)
      config.titleTextAttributesTransformer = UIConfigurationTextAttributesTransformer { source in
        var result = source
        result.font = UIFontMetrics(forTextStyle: .footnote).scaledFont(for: .systemFont(ofSize: 13, weight: .semibold))
        return result
      }
      config.contentInsets = NSDirectionalEdgeInsets(top: 10, leading: 1, bottom: 10, trailing: 1)
      button.configuration = config
      button.accessibilityTraits = selected ? [.button, .selected] : .button
    }
  }

  private static func gradeIcon(bars: Int, selected: Bool, color: UIColor) -> UIImage {
    UIGraphicsImageRenderer(size: CGSize(width: 26, height: 18)).image { _ in
      for index in 0..<4 {
        let height = CGFloat(5 + 4 * index)
        let rect = CGRect(x: 1 + CGFloat(index) * 6.5, y: 18 - height, width: 4.5, height: height)
        let fill = selected ? UIColor.white : color
        fill.withAlphaComponent(index < bars ? 1 : 0.23).setFill()
        UIBezierPath(roundedRect: rect, cornerRadius: 1.5).fill()
      }
    }.withRenderingMode(.alwaysOriginal)
  }

  private var columns = 0

  private func arrangeLevels() {
    let size = traitCollection.preferredContentSizeCategory
    let count = size.isAccessibilityCategory ? 1 : (size >= .extraLarge || (bounds.width > 0 && bounds.width < 330) ? 2 : 4)
    guard count != columns else { return }
    columns = count
    levels.arrangedSubviews.forEach { $0.removeFromSuperview() }
    var row = UIStackView()
    for (index, level) in TrailDifficulty.allCases.enumerated() {
      if index % count == 0 {
        row = UIStackView()
        row.distribution = .fillEqually
        row.spacing = 6
        levels.addArrangedSubview(row)
      }
      if let button = buttons[level] { row.addArrangedSubview(button) }
    }
    updateLevels()
  }

  override func layoutSubviews() {
    super.layoutSubviews()
    arrangeLevels()
  }

  private func makeDepthField() {
    for (button, step) in [(minus, -5), (plus, 5)] {
      button.styleName = TrailStyle.native
      button.tintColor = PointKind.ford.ink
      button.setImage(UIImage(systemName: step < 0 ? "minus" : "plus"), for: .normal)
      button.accessibilityLabel = step < 0 ? DRL("dirtroam_w_subtract") : DRL("dirtroam_w_add")
      button.widthAnchor.constraint(equalToConstant: 54).isActive = true
      button.addAction(UIAction { [weak self] _ in
        guard let self else { return }
        self.setDepth((self.depth ?? 0) + step)
      }, for: .touchUpInside)
    }
    field.styleName = TrailStyle.native
    field.keyboardType = .numberPad
    field.textAlignment = .center
    field.textColor = TrailStyle.ink
    field.tintColor = PointKind.ford.ink
    field.placeholder = DRL("dirtroam_w_unmeasured")
    field.accessibilityIdentifier = "point.depthCM"
    field.accessibilityLabel = DRL("dirtroam_w_depth_label")
    field.font = UIFontMetrics(forTextStyle: .title3).scaledFont(for: .monospacedDigitSystemFont(ofSize: 20, weight: .semibold))
    field.adjustsFontForContentSizeCategory = true
    field.adjustsFontSizeToFitWidth = true
    field.minimumFontSize = 14
    field.delegate = self
    field.addTarget(self, action: #selector(depthChanged), for: .editingChanged)
    let toolbar = UIToolbar()
    toolbar.items = [UIBarButtonItem(barButtonSystemItem: .flexibleSpace, target: nil, action: nil),
                     UIBarButtonItem(title: DRL("dirtroam_w_done"), style: .done, target: self, action: #selector(finishDepth))]
    toolbar.sizeToFit()
    field.inputAccessoryView = toolbar
    unit.styleName = TrailStyle.native
    unit.text = DRL("dirtroam_w_cm")
    unit.textColor = .secondaryLabel
    unit.font = .preferredFont(forTextStyle: .body)
    unit.adjustsFontForContentSizeCategory = true
    unit.sizeToFit()
    field.rightView = unit
    field.leftView = UIView(frame: unit.bounds)
    let row = UIStackView(arrangedSubviews: [minus, field, plus])
    row.styleName = TrailStyle.native
    row.backgroundColor = TrailStyle.surface
    row.layer.cornerCurve = .continuous
    row.layer.cornerRadius = 14
    row.heightAnchor.constraint(greaterThanOrEqualToConstant: 54).isActive = true
    depthSection.addArrangedSubview(row)
    hint.styleName = TrailStyle.native
    hint.numberOfLines = 0
    hint.textColor = .secondaryLabel
    hint.font = .preferredFont(forTextStyle: .footnote)
    hint.adjustsFontForContentSizeCategory = true
    depthSection.addArrangedSubview(hint)
  }

  func textField(_ textField: UITextField, shouldChangeCharactersIn range: NSRange, replacementString text: String) -> Bool {
    let next = ((textField.text ?? "") as NSString).replacingCharacters(in: range, with: text)
    guard next.utf8.count <= 3, next.utf8.allSatisfy({ (48...57).contains($0) }) else {
      hint.text = DRL("dirtroam_w_depth_invalid")
      UIAccessibility.post(notification: .announcement, argument: hint.text)
      return false
    }
    return true
  }

  @objc private func finishDepth() { field.resignFirstResponder() }

  private func setDepth(_ value: Int?) {
    if let value, !TrailConditions.validDepth.contains(value) { return }
    field.text = value.map(String.init)
    depthChanged()
  }

  @objc private func depthChanged() {
    minus.isEnabled = (depth ?? 0) >= 5
    plus.isEnabled = (depth ?? 0) <= TrailConditions.validDepth.upperBound - 5
    clearDepth.alpha = depth == nil ? 0 : 1
    field.rightViewMode = depth == nil ? .never : .always
    field.leftViewMode = field.rightViewMode
    let date = depth != nil && depth == initial.depthCM ? initial.dateText : nil
    if let date {
      hint.text = DRL("dirtroam_w_measured_date", date)
    } else {
      hint.text = depth == nil ? DRL("dirtroam_w_measured_empty") : DRL("dirtroam_w_measured_manual")
    }
  }
}
