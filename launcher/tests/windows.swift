import AppKit
import CoreGraphics

// LaunchServices owns the relaunched application. Observe it independently
// of the original process, without screen recording or accessibility access.
let apps = NSRunningApplication.runningApplications(withBundleIdentifier: "com.jeffreeyy.cttr.launcher")
let windows = CGWindowListCopyWindowInfo([.optionOnScreenOnly, .excludeDesktopElements],
                                         kCGNullWindowID) as? [[String: Any]] ?? []
for app in apps where app.isFinishedLaunching && !app.isTerminated {
    guard let path = app.executableURL?.path else { continue }
    let visible = windows.contains { window in
        guard let pid = window[kCGWindowOwnerPID as String] as? Int32,
              let layer = window[kCGWindowLayer as String] as? Int,
              let bounds = window[kCGWindowBounds as String] as? [String: Any],
              let width = bounds["Width"] as? Double,
              let height = bounds["Height"] as? Double else { return false }
        return pid == app.processIdentifier && layer == 0 && width >= 800 && height >= 500
    }
    if visible { print("\(app.processIdentifier)\t\(path)") }
}
