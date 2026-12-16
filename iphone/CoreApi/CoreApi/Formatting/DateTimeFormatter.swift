import Foundation

@objcMembers
public final class DateTimeFormatter: NSObject {
  private static let dateFormatter = DateFormatter()

  public static func dateString(from date: Date, dateStyle: DateFormatter.Style, timeStyle: DateFormatter.Style) -> String {
    DateFormatter.localizedString(from: date, dateStyle: dateStyle, timeStyle: timeStyle)
  }

  public static func dateString(from date: Date, locale: Locale = .current, format: String) -> String {
    dateFormatter.locale = locale
    dateFormatter.dateFormat = format
    return dateFormatter.string(from: date)
  }

  public static func mapDate(version: Int64) -> String {
    let parser = DateFormatter()
    parser.locale = Locale(identifier: "en_US_POSIX")
    parser.dateFormat = "yyMMdd"
    let date = parser.date(from: String(version))!
    return dateString(from: date, dateStyle: .long, timeStyle: .none)
  }
}
