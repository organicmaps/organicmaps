import UIKit

/// The import can outlive the scene that granted access, including while the phone is locked.
final class MapFileImport: NSObject {
  static let shared = MapFileImport()

  private var pending: [(alert: UIAlertController, animated: Bool)] = []

  func start(_ files: [MapImportFile]) {
    let progress = UIAlertController(title: L("map_import_progress"), message: nil, preferredStyle: .alert)
    let showProgress = DispatchWorkItem { [self] in
      pending.append((progress, false))
      presentPendingAlerts()
    }
    let cancel = Storage.shared().importMapFiles(files) { [self] results in
      showProgress.cancel()
      // A previous result may still be covering this batch's Cancel button.
      pending.removeAll { $0.alert === progress }
      pending.append((Self.alert(for: results), true))
      if progress.presentingViewController != nil, !progress.isBeingDismissed {
        progress.dismiss(animated: false, completion: presentPendingAlerts)
      } else {
        presentPendingAlerts()
      }
    }
    progress.addAction(UIAlertAction(title: L("cancel"), style: .cancel) { _ in cancel() })
    DispatchQueue.main.asyncAfter(deadline: .now() + 0.5, execute: showProgress)
  }

  @objc func presentPendingAlerts() {
    let retry = #selector(presentPendingAlerts)
    NSObject.cancelPreviousPerformRequests(withTarget: self, selector: retry, object: nil)
    guard !pending.isEmpty, let window = MapsAppDelegate.theApp().window,
          window.windowScene?.activationState == .foregroundActive else { return }
    let presenter = UIViewController.topViewController()
    if !(presenter is UIAlertController), presenter.viewIfLoaded?.window === window,
       !presenter.isBeingDismissed, presenter.transitionCoordinator == nil {
      let next = pending.removeFirst()
      presenter.present(next.alert, animated: next.animated)
    }
    if !pending.isEmpty {
      perform(retry, with: nil, afterDelay: AppConstants.defaultAnimationDuration)
    }
  }

  static func alert(for results: [MapImportResult]) -> UIAlertController {
    var lines: [String] = []
    var imported = 0
    var skipped = 0
    var needsAppUpdate = false
    var oldMapMessage: String?
    for result in results {
      let message: String
      if result.outcome == .fileTooOld {
        skipped += 1
        message = oldMapMessage ?? String(format: L(result.messageKey), DateTimeFormatter.mapDate(version: result.version))
        oldMapMessage = message
      } else {
        if result.outcome == .imported {
          imported += 1
          if results.count > 1 { continue }
        }
        if result.outcome == .skipped { skipped += 1 }
        if result.outcome == .appTooOld { needsAppUpdate = true }
        message = L(result.messageKey)
      }
      lines.append("\(result.name)\n\(message)")
    }
    if results.count > 1 {
      let failed = results.count - imported - skipped
      lines.insert(String(format: L("map_import_summary"), String(imported), String(skipped), String(failed)), at: 0)
    }

    let alert = UIAlertController(title: L("map_import_title"), message: lines.joined(separator: "\n\n"), preferredStyle: .alert)
    if needsAppUpdate {
      alert.addAction(UIAlertAction(title: L("map_import_update_app"), style: .default) { _ in
        UIApplication.shared.open(URL(string: "https://apps.apple.com/app/organic-maps/id1567437057")!)
      })
    }
    if oldMapMessage != nil {
      alert.addAction(UIAlertAction(title: L("download_maps"), style: .default) { _ in
        MapsAppDelegate.theApp().mapViewController.openMapsDownloader(.available)
      })
    }
    alert.addAction(UIAlertAction(title: L("ok"), style: .cancel))
    return alert
  }
}
