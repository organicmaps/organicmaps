import UIKit

/// Keep existing recordings and the inclinometer compatible with the original vehicle-name preference.
private struct TrailVehicle {
  enum Model: String, CaseIterable {
    case jimny = "Suzuki Jimny"
    case rubicon = "Jeep Wrangler Rubicon"
    case sahara = "Jeep Wrangler Sahara"
    case gladiator = "Jeep Gladiator"
    case grenadier = "INEOS Grenadier"
    case bronco = "Ford Bronco"
    case defender = "Land Rover Defender clásico"

    var displayName: String {
      self == .defender ? DRL("dirtroam_p_defender") : rawValue
    }

    var doors: [Int] {
      switch self {
      case .jimny, .defender: return [3, 5]
      case .rubicon, .sahara, .bronco: return [2, 4]
      case .gladiator: return [4]
      case .grenadier: return [5]
      }
    }

    var detail: String {
      switch self {
      case .gladiator: return DRL("dirtroam_p_gladiator_doors")
      case .grenadier: return DRL("dirtroam_p_grenadier_doors")
      case .defender: return DRL("dirtroam_p_defender_doors")
      case .sahara: return DRL("dirtroam_p_sahara_doors")
      case .jimny: return DRL("dirtroam_p_doors_35")
      case .rubicon, .bronco: return DRL("dirtroam_p_doors_24")
      }
    }

    var paint: Int {
      switch self {
      case .jimny: return 0xD9C8A0
      case .rubicon: return 0xD7523B
      case .sahara: return 0xE7E3D9
      case .gladiator: return 0xE77A3D
      case .grenadier: return 0x829095
      case .bronco: return 0x6594A8
      case .defender: return 0x819582
      }
    }
  }

  let model: Model
  let doors: Int
  var short: Bool { doors < 4 }
  var name: String { "\(model.rawValue) \(doors) puertas" }

  init(_ model: Model, doors: Int? = nil) {
    self.model = model
    let options = model.doors
    self.doors = doors.flatMap { options.contains($0) ? $0 : nil } ?? options[options.count - 1]
  }

  init(savedName: String?) {
    for model in Model.allCases {
      if model.rawValue == savedName { self.init(model); return }
      for doors in model.doors where "\(model.rawValue) \(doors) puertas" == savedName {
        self.init(model, doors: doors)
        return
      }
    }
    self.init(.jimny)
  }
}

final class DirtRoamVehicles: DirtRoamTablePage {
  static let didChange = Notification.Name("DirtRoam.vehicleChanged")
  private static let nameKey = "DirtRoam.vehicle"
  private static let markerKey = "DirtRoam.vehicleMarker"
  private static var vehicle: TrailVehicle { TrailVehicle(savedName: UserDefaults.standard.string(forKey: nameKey)) }
  private static var usesVehicle: Bool { UserDefaults.standard.bool(forKey: markerKey) }
  // Keep names used by existing recordings, drawings and calibration independent of language.
  static var vehicleStorageName: String { vehicle.name }
  static var vehicleName: String {
    let current = vehicle
    return DRL("dirtroam_p_vehicle_name", current.model.displayName, current.doors)
  }
  static var illustration: UIImage { art(vehicle) }
  /// Nil leaves the native arrow in place. Vehicle images point north before heading rotation.
  static var mapMarker: UIImage? { usesVehicle ? art(vehicle, overhead: true) : nil }

  private static let cache = NSCache<NSString, UIImage>()
  private static func art(_ vehicle: TrailVehicle, overhead: Bool = false) -> UIImage {
    let key = "\(vehicle.name)-\(overhead)" as NSString
    if let existing = cache.object(forKey: key) { return existing }
    let size = overhead ? CGSize(width: 48, height: 48) : CGSize(width: 260, height: 110)
    let image = UIGraphicsImageRenderer(size: size).image { renderer in
      let drawing = VehicleArtwork(ctx: renderer.cgContext, vehicle: vehicle)
      if overhead { drawing.marker() } else { drawing.profile() }
    }.withRenderingMode(.alwaysOriginal)
    cache.setObject(image, forKey: key)
    return image
  }

  private static let canvas = UIColor { UIColor(white: $0.userInterfaceStyle == .dark ? 0.075 : 0.95, alpha: 1) }
  private static let panel = UIColor { $0.userInterfaceStyle == .dark ? UIColor(white: 0.135, alpha: 1) : .white }
  private static let accent = UIColor(red: 1, green: 0.46, blue: 0.17, alpha: 1)
  private let models = TrailVehicle.Model.allCases

  init() { super.init(style: .insetGrouped) }
  required init?(coder: NSCoder) { fatalError() }

  override func viewDidLoad() {
    super.viewDidLoad()
    title = DRL("dirtroam_p_vehicle")
    navigationItem.largeTitleDisplayMode = .never
    tableView.styleName = TrailStyle.native
    tableView.backgroundColor = Self.canvas
    tableView.tintColor = Self.accent
    tableView.sectionHeaderTopPadding = 0
    tableView.tableHeaderView = UIView(frame: CGRect(x: 0, y: 0, width: 1, height: 1))
    tableView.rowHeight = UITableView.automaticDimension
    tableView.estimatedRowHeight = 78
  }

  override func numberOfSections(in tableView: UITableView) -> Int { 2 }

  override func tableView(_ tableView: UITableView, numberOfRowsInSection section: Int) -> Int {
    section == 0 ? 2 : models.count
  }

  override func tableView(_ tableView: UITableView, titleForHeaderInSection section: Int) -> String? {
    section == 0 ? nil : DRL("dirtroam_p_model")
  }

  override func tableView(_ tableView: UITableView, titleForFooterInSection section: Int) -> String? {
    section == 1 ? DRL("dirtroam_p_model_info") : nil
  }

  override func tableView(_ tableView: UITableView, cellForRowAt indexPath: IndexPath) -> UITableViewCell {
    let current = Self.vehicle
    if indexPath.section == 0 {
      let cell = UITableViewCell(style: .default, reuseIdentifier: nil)
      cell.styleName = TrailStyle.native
      cell.backgroundColor = Self.panel
      cell.selectionStyle = .none
      let stack = UIStackView()
      stack.axis = .vertical
      stack.spacing = 10
      stack.translatesAutoresizingMaskIntoConstraints = false
      let margins = cell.contentView.layoutMarginsGuide
      cell.contentView.addSubview(stack)
      NSLayoutConstraint.activate([
        stack.leadingAnchor.constraint(equalTo: margins.leadingAnchor),
        stack.trailingAnchor.constraint(equalTo: margins.trailingAnchor),
        stack.topAnchor.constraint(equalTo: margins.topAnchor, constant: 3),
        stack.bottomAnchor.constraint(equalTo: margins.bottomAnchor, constant: -3)
      ])
      if indexPath.row == 0 {
        let image = UIImageView(image: Self.illustration)
        image.contentMode = .scaleAspectFit
        image.heightAnchor.constraint(equalToConstant: 110).isActive = true
        stack.addArrangedSubview(image)
        stack.addArrangedSubview(label(current.model.displayName, centered: true))
        let doors = current.model.doors
        if doors.count > 1 {
          let options = doors.map { count in
            current.model == .sahara && count == 2 ? DRL("dirtroam_p_jk_doors") : DRL("dirtroam_p_doors_count", count)
          }
          let control = segmented(options, selected: doors.firstIndex(of: current.doors) ?? 0,
                                  action: #selector(changeDoors(_:)))
          control.accessibilityLabel = DRL("dirtroam_p_doors")
          stack.addArrangedSubview(control)
        } else {
          stack.addArrangedSubview(label(current.model.detail, centered: true, secondary: true))
        }
      } else {
        let preview = UIImageView(image: Self.mapMarker ?? UIImage(systemName: "location.north.fill"))
        preview.contentMode = .scaleAspectFit
        preview.preferredSymbolConfiguration = UIImage.SymbolConfiguration(pointSize: 25, weight: .bold)
        preview.tintColor = Self.accent
        preview.widthAnchor.constraint(equalToConstant: 44).isActive = true
        preview.heightAnchor.constraint(equalToConstant: 44).isActive = true
        let heading = UIStackView(arrangedSubviews: [label(DRL("dirtroam_p_marker")), preview])
        heading.alignment = .center
        stack.addArrangedSubview(heading)
        let control = segmented([DRL("dirtroam_p_arrow"), DRL("dirtroam_p_vehicle")], selected: Self.usesVehicle ? 1 : 0, action: #selector(changeMarker(_:)))
        control.accessibilityLabel = DRL("dirtroam_p_marker")
        stack.addArrangedSubview(control)
      }
      return cell
    }
    let model = models[indexPath.row]
    let selected = current.model == model
    let cell = tableView.dequeueReusableCell(withIdentifier: "model") ?? UITableViewCell(style: .subtitle, reuseIdentifier: "model")
    cell.styleName = TrailStyle.native
    cell.backgroundColor = Self.panel
    var content = UIListContentConfiguration.subtitleCell()
    content.image = Self.art(selected ? current : remembered(model))
    content.imageProperties.maximumSize = CGSize(width: 79, height: 40)
    content.imageProperties.reservedLayoutSize = CGSize(width: 79, height: 40)
    content.imageToTextPadding = 12
    content.text = model.displayName
    content.textProperties.font = .preferredFont(forTextStyle: .headline)
    content.textProperties.numberOfLines = 0
    content.secondaryText = model.detail
    content.secondaryTextProperties.color = .secondaryLabel
    content.secondaryTextProperties.numberOfLines = 0
    cell.contentConfiguration = content
    cell.accessoryType = selected ? .checkmark : .none
    cell.accessibilityTraits = selected ? [.button, .selected] : .button
    return cell
  }

  private func label(_ text: String, centered: Bool = false, secondary: Bool = false) -> UILabel {
    let label = UILabel()
    label.text = text
    label.font = .preferredFont(forTextStyle: secondary ? .subheadline : .headline)
    label.adjustsFontForContentSizeCategory = true
    label.textAlignment = centered ? .center : .natural
    label.numberOfLines = 0
    label.textColor = secondary ? .secondaryLabel : .label
    return label
  }

  private func segmented(_ items: [String], selected: Int, action: Selector) -> UISegmentedControl {
    let control = UISegmentedControl(items: items)
    control.selectedSegmentIndex = selected
    control.selectedSegmentTintColor = Self.accent
    control.setTitleTextAttributes([.foregroundColor: UIColor.black], for: .selected)
    control.heightAnchor.constraint(greaterThanOrEqualToConstant: 44).isActive = true
    control.addTarget(self, action: action, for: .valueChanged)
    return control
  }

  private func remembered(_ model: TrailVehicle.Model) -> TrailVehicle {
    TrailVehicle(model, doors: UserDefaults.standard.integer(forKey: "DirtRoam.doors.\(model.rawValue)"))
  }

  private func select(_ vehicle: TrailVehicle) {
    // Preserve the legacy Jimny door selection on the first switch to another model.
    let previous = Self.vehicle
    if previous.model != vehicle.model {
      UserDefaults.standard.set(previous.doors, forKey: "DirtRoam.doors.\(previous.model.rawValue)")
    }
    UserDefaults.standard.set(vehicle.doors, forKey: "DirtRoam.doors.\(vehicle.model.rawValue)")
    UserDefaults.standard.set(vehicle.name, forKey: Self.nameKey)
    tableView.reloadData()
    NotificationCenter.default.post(name: Self.didChange, object: nil)
  }

  override func tableView(_ tableView: UITableView, didSelectRowAt indexPath: IndexPath) {
    tableView.deselectRow(at: indexPath, animated: true)
    guard indexPath.section == 1 else { return }
    let model = models[indexPath.row]
    if model != Self.vehicle.model { select(remembered(model)) }
    tableView.scrollToRow(at: IndexPath(row: 0, section: 0), at: .top, animated: !UIAccessibility.isReduceMotionEnabled)
  }

  @objc private func changeDoors(_ control: UISegmentedControl) {
    let model = Self.vehicle.model
    guard model.doors.indices.contains(control.selectedSegmentIndex) else { return }
    select(TrailVehicle(model, doors: model.doors[control.selectedSegmentIndex]))
  }

  @objc private func changeMarker(_ control: UISegmentedControl) {
    UserDefaults.standard.set(control.selectedSegmentIndex == 1, forKey: Self.markerKey)
    tableView.reloadRows(at: [IndexPath(row: 1, section: 0)], with: .none)
    NotificationCenter.default.post(name: Self.didChange, object: nil)
  }
}

/// Original profiles and north-facing position markers share body proportions and paint.
private struct VehicleArtwork {
  let ctx: CGContext
  let vehicle: TrailVehicle
  private var model: TrailVehicle.Model { vehicle.model }
  private var pickup: Bool { model == .gladiator }
  private var jeep: Bool { pickup || model == .rubicon || model == .sahara }
  private let ink = 0x20252A
  private let glass = 0x34434D
  private let white = 0xFFFFFF

  private func color(_ hex: Int, _ alpha: CGFloat = 1) -> CGColor {
    CGColor(red: CGFloat(hex >> 16 & 255) / 255, green: CGFloat(hex >> 8 & 255) / 255,
            blue: CGFloat(hex & 255) / 255, alpha: alpha)
  }

  private func box(_ x: CGFloat, _ y: CGFloat, _ w: CGFloat, _ h: CGFloat, _ radius: CGFloat,
                   _ fill: Int, _ alpha: CGFloat = 1) {
    let rect = CGRect(x: x, y: y, width: w, height: h)
    ctx.setFillColor(color(fill, alpha))
    ctx.addPath(CGPath(roundedRect: rect, cornerWidth: radius, cornerHeight: radius, transform: nil))
    ctx.fillPath()
  }

  private func shape(_ coords: [CGFloat], _ fill: Int, _ alpha: CGFloat = 1, line: CGFloat = 0) {
    ctx.beginPath()
    ctx.move(to: CGPoint(x: coords[0], y: coords[1]))
    for index in stride(from: 2, to: coords.count, by: 2) {
      ctx.addLine(to: CGPoint(x: coords[index], y: coords[index + 1]))
    }
    if line > 0 {
      ctx.setLineWidth(line)
      ctx.setStrokeColor(color(fill, alpha))
      ctx.strokePath()
    } else {
      ctx.setFillColor(color(fill, alpha))
      ctx.fillPath()
    }
  }

  private func wheel(_ x: CGFloat, radius: CGFloat) {
    ctx.saveGState()
    ctx.translateBy(x: x, y: 80)
    ctx.scaleBy(x: radius / 20, y: radius / 20)
    box(-19.5, -19.5, 39, 39, 19.5, 0x15191D)
    for _ in 0..<24 {
      box(-1.9, -20, 3.8, 3.3, 0.65, 0x272C30)
      ctx.rotate(by: .pi / 12)
    }
    box(-12, -12, 24, 24, 12, 0x44494D)
    box(-10, -10, 20, 20, 10, 0x121518)
    let bright = model == .sahara || model == .defender
    for _ in 0..<6 {
      box(-1.1, -9, 2.2, 7, 1, bright ? 0xC0C4C5 : 0x737B80)
      box(-0.7, -11.5, 1.4, 1.4, 0.7, 0xE0E3E3)
      ctx.rotate(by: .pi / 3)
    }
    box(-4, -4, 8, 8, 4, 0x8D979C)
    box(-2.5, -2.5, 5, 5, 2.5, ink)
    ctx.restoreGState()
  }

  // Suzuki México (5-door) and Suzuki NZ (3-door), dimensions in mm. Both variants
  // share the same overhangs and spare. Only the distance between axles changes.
  private enum Jimny {
    static let longLength: CGFloat = 3985
    static let longBody: CGFloat = 3820
    static let width: CGFloat = 1645
    static let longWheelbase: CGFloat = 2590
    static let shortWheelbase: CGFloat = 2250
    static let tire: CGFloat = 693 // 195/80 R15
  }

  private var wheelbaseDifference: CGFloat {
    vehicle.short ? Jimny.longWheelbase - Jimny.shortWheelbase : 0
  }

  private func jimnyProfile() {
    let scale: CGFloat = 209 / Jimny.longLength
    let cut = wheelbaseDifference * scale
    let bumper = Jimny.longBody * scale - cut
    let front: CGFloat = 31
    let rear = front + Jimny.longWheelbase * scale - cut
    let radius = Jimny.tire * scale / 2
    let paint = model.paint
    ctx.translateBy(x: (260 - 209 + cut) / 2, y: 1)
    ctx.setLineJoin(.round)
    ctx.setLineCap(.round)
    box(8, 94, 189 - cut, 8, 4, ink, 0.12)
    box(16, 97, 166 - cut, 4, 2, ink, 0.14)
    box(14, 67, 176 - cut, 19, 6, ink)

    // The tailgate-mounted spare ends just beyond the short rear bumper.
    box(196 - cut, 29, 13, radius * 2, 4, 0x161B1E)
    for y in stride(from: 32, through: 61, by: 4) { box(202 - cut, CGFloat(y), 6, 1.6, 0.8, 0x3C4347) }
    let body: [CGFloat] = [5, 72, 6, 46, 10, 42, 58, 38, 72, 12, 86, 10,
                           188 - cut, 10, 192 - cut, 13, 196 - cut, 43, 196 - cut, 74,
                           187 - cut, 79, 14, 79, 5, 72]
    shape(body, ink, line: 2.6)
    shape(body, paint)
    shape([6, 46, 12, 42, 58, 38, 55, 42], white, 0.43)
    shape([59, 40, 73, 12, 78, 12, 63, 40], ink)
    shape([70, 13, 72, 10, 90, 8, 190 - cut, 8, 194 - cut, 12, 188 - cut, 14, 76, 14], ink)
    box(86, 9, 102 - cut, 1.5, 0.75, white, 0.29)
    box(10, 43, 185 - cut, 1.6, 0.8, white, 0.48)
    box(12, 63, 180 - cut, 14, 2, ink, 0.15)
    box(46, 61, 106 - cut, 2, 1, white, 0.33)
    let pillar: CGFloat = vehicle.short ? 126 : 119
    if vehicle.short {
      shape([59, 43, 60, 76, pillar, 76], ink, 0.54, line: 1)
    } else {
      shape([59, 43, 60, 76, 142, 76, 150, 58, 166, 52, 166, 15], ink, 0.54, line: 1)
    }
    shape([pillar, 15, pillar, 76], ink, 0.66, line: 1)
    let driver: [CGFloat] = [65, 40, 77, 18, pillar - 6, 18, pillar - 7, 40, 65, 40]
    shape(driver, ink, line: 3)
    shape(driver, glass)
    shape([68, 39, 78, 19, 90, 19, 79, 39], white, 0.19)
    if vehicle.short {
      // Single fixed quarter window above the rear axle.
      box(130, 17, 38, 24, 3.5, ink)
      box(131.5, 18.5, 35, 21, 2, glass)
      shape([132, 19, 152, 19, 141, 39, 132, 39], white, 0.15)
    } else {
      box(123, 17, 38, 24, 3.5, ink)
      box(124.5, 18.5, 35, 21, 2, glass)
      shape([125, 19, 146, 19, 135, 39, 125, 39], white, 0.15)
      box(146, 18, 1.7, 22, 0, ink)
      box(170, 17, 16, 24, 3.5, ink)
      box(171.5, 18.5, 13, 21, 2, glass)
      shape([172, 19, 183, 19, 172, 37], white, 0.15)
      box(169, 43, 13, 8, 1.5, ink, 0.47)
      box(170, 44, 11, 6, 1, paint)
    }
    for x: CGFloat in vehicle.short ? [pillar - 14] : [105, 152] {
      box(x, 46, 9, 3.3, 1.5, 0x645B4D)
      box(x + 1, 46, 7, 1.6, 0.8, 0xF6E4BE)
    }
    box(65, 32, 9, 10, 2.5, ink)
    box(66, 33, 6, 2, 1, white, 0.35)
    box(50, 49, 3.5, 3.5, 1.75, 0xF7972C)
    box(5, 47, 4, 12, 2, ink)
    box(5, 48, 2.3, 8, 1, 0xFFF1CE)
    shape([0, 63, 15, 63, 13, 82, 1, 78], ink)
    box(2, 66, 3, 6, 1, 0xBAC2C6)
    box(186 - cut, 65, bumper - (186 - cut), 14, 3, ink)
    box(192 - cut, 67, 7, 4.5, 1.5, 0xC63522)
    box(53, 78, 95 - cut, 5, 2, 0x343C40)
    for x in [front, rear] {
      let arch: [CGFloat] = [x - 26, 81, x - 21, 62, x - 15, 55, x - 8, 53,
                             x + 9, 53, x + 17, 56, x + 21, 62, x + 26, 81]
      shape(arch, ink)
      shape(arch, 0x43494C, line: 3.5)
      wheel(x, radius: radius)
    }
  }

  private func jimnyMarker() {
    let scale: CGFloat = 42 / Jimny.longLength
    let width = Jimny.width * scale
    let tire = Jimny.tire * scale
    let left = 24 - width / 2
    let cut = wheelbaseDifference * scale
    let length = Jimny.longBody * scale - cut
    ctx.translateBy(x: left, y: 3 + cut / 2)
    ctx.setLineJoin(.round)
    box(-1.6, -1.6, width + 3.2, length + 3.2, 4, white)
    box((width - tire) / 2 - 1.6, 38 - cut, tire + 3.2, 5.6, 2, white)
    box(-4, 10, width + 8, 5, 2, white)
    box(-2.5, 11.3, width + 5, 2.5, 1, ink)
    box((width - tire) / 2, 38 - cut, tire, 4, 1, ink)
    box(0, 0, width, length, 2.8, ink)
    box(1.2, 1.4, width - 2.4, length - 3, 2, model.paint)
    for x in [1.4, width - 4.4] {
      box(x, 0.6, 3, 1.4, 0.7, 0xFFF2CB)
      box(x, length - 2.2, 3, 1.5, 0.5, 0xD63C24)
    }
    shape([1, 11, width - 1, 11, width - 2, 16, 2, 16], glass)
    shape([2, 11.5, 9, 11.5, 5, 15.5, 3, 15.5], white, 0.25)
    box(1, 15.7, width - 2, 22.8 - cut, 1.5, ink)
    box(2.1, 16.2, width - 4.2, 21.3 - cut, 1, 0x34393B)
    for x: CGFloat in [4, 7, 10, 13] { box(x, 17.5, 0.7, 18.6 - cut, 0.35, white, 0.27) }
    let arrow: [CGFloat] = [4.4, 8.5, width / 2, 3.6, width - 4.4, 8.5]
    shape(arrow, ink, line: 3.5)
    shape(arrow, 0xFF812D, line: 2)
  }

  func profile() {
    if model == .jimny { jimnyProfile(); return }
    let paint = vehicle.model.paint
    let classic = model == .defender
    let short = vehicle.short
    let width: CGFloat = pickup ? 250 : short ? 198 : 234
    let rear = width - (pickup ? 46 : 49)
    let front: CGFloat = 40
    let cabEnd: CGFloat = pickup ? 158 : width - 16
    let frontDoor: CGFloat = 62
    let roofStart = frontDoor + (classic ? 5 : jeep ? 14 : 16)
    let roof: CGFloat = classic || model == .grenadier ? 14 : 20
    let roofPaint = classic ? 0xEAE6D5 : model == .sahara ? paint : ink
    let divider = frontDoor + (short ? 56 : 45)
    let backDoor = divider + 43
    let windowEnd = cabEnd - 6
    let wheelSize: CGFloat = model == .rubicon || model == .bronco ? 22 : 20
    ctx.translateBy(x: (260 - width) / 2, y: 0)
    ctx.setLineJoin(.round)
    ctx.setLineCap(.round)
    box(12, 94, width - 23, 9, 4.5, ink, 0.10)
    box(front - 15, 97, rear - front + 30, 5, 2, ink, 0.13)
    box(16, 67, width - 37, 18, 7, ink)
    if !pickup {
      box(width - 17, 36, 15, 38, 5, 0x171D20)
      for y in stride(from: 40, through: 70, by: 5) { box(width - 9, CGFloat(y), 6, 2, 1, 0x3C4347) }
    }
    let tail = pickup ? width - 4 : width - 15
    let body: [CGFloat] = [6, 76, 8, 49, 13, 45, frontDoor, 43, roofStart, roof, cabEnd - 3, roof,
                           cabEnd, 23, cabEnd, 46, tail, 46, tail, 77, 16, 79]
    shape(body, ink, line: 3)
    shape(body, paint)
    box(10, 63, tail - 10, 14, 2, ink, 0.18)
    box(10, 49, tail - 14, 1.8, 0.9, white, 0.5)
    box(12, 45, frontDoor - 14, 4, 1.5, white, 0.22)
    if pickup {
      box(cabEnd + 3, 44, tail - cabEnd - 3, 5, 2, ink)
      box(cabEnd + 3, 48, 1.8, 27, 0, ink, 0.8)
      box(cabEnd + 8, 54, tail - cabEnd - 11, 2, 1, ink, 0.25)
      box(tail - 7, 54, 7, 14, 2, 0xA32218)
    } else {
      box(tail - 5, 53, 6, 13, 1, 0xAB281B)
      box(tail - 5, 59, 6, 2, 1, 0xF3DCD4)
    }
    box(roofStart - 1, roof - 1, cabEnd - roofStart + 2, 6, 2, roofPaint)
    box(roofStart + 2, roof, cabEnd - roofStart - 6, 1.4, 0.7, white, 0.33)
    if model == .grenadier {
      for x in stride(from: roofStart + 7, to: cabEnd - 7, by: 34) { box(x, 9, 4, 6, 1, ink) }
      box(roofStart + 2, 7, cabEnd - roofStart - 4, 4, 2, ink)
      box(frontDoor - 4, 21, 5, 37, 2, ink)
      box(frontDoor - 8, 20, 10, 6, 2, ink)
      box(frontDoor + 8, 58, cabEnd - frontDoor - 16, 3, 1, ink)
    }
    if classic { box(divider + 6, roof + 1, windowEnd - divider - 12, 3, 1.5, glass) }
    let top = roof + 6
    let frontGlass: [CGFloat] = [frontDoor + 5, 44, roofStart + 3, top, divider - 3, top, divider - 3, 44]
    shape(frontGlass, ink, line: 3)
    shape(frontGlass, glass)
    shape([frontDoor + 7, 43, roofStart + 4, top + 1, roofStart + 14, top + 1, roofStart + 3, 43], white, 0.22)
    func window(_ x: CGFloat, _ end: CGFloat) {
      guard end > x + 3 else { return }
      box(x - 1, top - 1, end - x + 2, 46 - top, 2.5, ink)
      box(x, top, end - x, 44 - top, 2, glass)
      shape([x, top, end, top, x, 40], white, 0.14)
    }
    if short {
      window(divider + 3, windowEnd)
    } else {
      window(divider + 3, min(windowEnd, backDoor - 3))
      if !pickup { window(backDoor + 3, windowEnd) }
    }
    for hinge in short ? [frontDoor] : [frontDoor, divider] {
      let end = hinge == frontDoor ? divider : backDoor
      shape([hinge, 46, hinge + 1, 75, end - 5, 75, end, 64, end, 45], ink, 0.64, line: 1)
      box(end - 12, 53, 8, 2.6, 1.3, ink)
      if jeep || classic {
        box(hinge - 1, 52, 5, 3, 1, ink, 0.55)
        box(hinge - 1, 66, 5, 3, 1, ink, 0.55)
      }
    }
    box(frontDoor + 2, 38, 9, 9, 2, ink)
    box(frontDoor + 3, 39, 6, 2, 1, white, 0.35)
    if model == .rubicon { box(27, 48, 22, 2.5, 1, 0x541D18) }
    if model == .bronco { box(8, 47, 11, 15, 4, ink) }
    box(8, 50, model == .bronco ? 11 : 6, 6, 2, 0xFFF1CE)
    box(8, 57, 5, 3, 1, 0xF3972C)
    box(1, 69, 21, 9, 2, ink)
    box(3, 76, 10, 3, 1, 0xB1B8BC)
    box(tail - 10, 70, 14, 9, 2, ink)
    box(front + 19, 77, rear - front - 37, 5, 2, 0x343C40)
    for x in [front, rear] {
      let r = wheelSize + 3
      let arch: [CGFloat] = [x-r-3, 79, x-r, 65, x-r+9, 56, x+r-9, 56, x+r, 65, x+r+3, 79]
      shape(arch, ink)
      shape(arch, model == .sahara ? 0xA7A69C : 0x43494C, line: 3.5)
      wheel(x, radius: wheelSize)
    }
  }

  func marker() {
    if model == .jimny { jimnyMarker(); return }
    let paint = model.paint
    let width: CGFloat = vehicle.short ? 24 : pickup ? 19 : 22
    let left = 24 - width / 2
    let length: CGFloat = vehicle.short ? 33 : pickup ? 40 : 37
    let top = (48 - length) / 2
    let bottom = top + length
    let roofEnd = pickup ? bottom - 13 : bottom - 7
    ctx.setLineJoin(.round)
    box(left - 2, top - 2, width + 4, length + 4, 6, white)
    box(left - 4, top + 9, width + 8, 6, 2, white)
    box(left - 3, top + 10, width + 6, 4, 1.5, ink)
    if !pickup {
      box(17, bottom - 4, 14, 8, 3, white)
      box(18, bottom - 3, 12, 6, 2, ink)
    }
    box(left, top, width, length, 4, ink)
    box(left + 2, top + 2, width - 4, length - 4, 2, paint)
    for x in [left + 2, left + width - 6] { box(x, top + 1, 4, 1.7, 0.8, 0xFFF2CB) }
    shape([19, top+8, 24, top+3, 29, top+8], ink, line: 3.3)
    shape([19, top+8, 24, top+3, 29, top+8], 0xFF812D, line: 2)
    box(left + 1, top + 10, width - 2, roofEnd - top - 7, 2.5, glass)
    box(left + 3, top + 15, width - 6, roofEnd - top - 15, 1.3, jeep && model != .sahara ? ink : paint)
    if pickup {
      box(left + 2, roofEnd + 2, width - 4, 9, 1, ink)
      for x in [20, 24, 28] { box(CGFloat(x), roofEnd + 3, 1, 7, 0, white, 0.23) }
    } else {
      for x in [left + 4, left + width - 5] {
        box(x, top + 16, 1, roofEnd - top - 17, 0.5, white, 0.54)
      }
    }
    for x in [left + 2, left + width - 5] { box(x, bottom - 3, 3, 2, 1, 0xEB3C26) }
  }
}
