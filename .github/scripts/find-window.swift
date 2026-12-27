// Prints the number, width and height of each of a program's windows on the screen, the largest first, and
// "whole", or "cut" if a part of it is beyond the screen: find-window PROCESS_ID. screencapture takes a
// picture of one window by its number. Without a process id it prints which program each window on the
// screen belongs to.
import AppKit

let windows = CGWindowListCopyWindowInfo ([.optionOnScreenOnly, .excludeDesktopElements], kCGNullWindowID) as? [[String: Any]] ?? []

guard CommandLine.arguments.count > 1, let process = Int (CommandLine.arguments[1]) else
{
    windows.forEach { print ($0[kCGWindowOwnerName as String] as? String ?? "unknown") }
    exit (0)
}

var found: [(number: Int, place: CGRect)] = []

for window in windows where window[kCGWindowOwnerPID as String] as? Int == process
{
    guard let bounds = window[kCGWindowBounds as String] as? [String: Any],
          let place = CGRect (dictionaryRepresentation: bounds as CFDictionary) else { continue }

    found.append ((window[kCGWindowNumber as String] as? Int ?? 0, place))
}

// What the menu bar and the Dock leave of each screen. Windows are counted from the top of the first
// screen down, screens from its bottom up.
let top = NSScreen.screens.first?.frame.maxY ?? 0
let screens = NSScreen.screens.map { CGRect (x: $0.visibleFrame.minX, y: top - $0.visibleFrame.maxY, width: $0.visibleFrame.width, height: $0.visibleFrame.height) }

for (number, place) in found.sorted (by: { $0.place.width * $0.place.height > $1.place.width * $1.place.height })
{
    print (number, Int (place.width), Int (place.height), screens.contains { $0.contains (place) } ? "whole" : "cut")
}
