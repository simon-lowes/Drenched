// Prints the number, width and height of each of a program's windows on the screen, the largest first:
// find-window PROCESS_ID. screencapture takes a picture of one window by its number.
import CoreGraphics
import Foundation

let process = Int (CommandLine.arguments[1]) ?? 0
let windows = CGWindowListCopyWindowInfo ([.optionOnScreenOnly, .excludeDesktopElements], kCGNullWindowID) as? [[String: Any]] ?? []
var found: [(Int, Int, Int)] = []

for window in windows where window[kCGWindowOwnerPID as String] as? Int == process
{
    let bounds = window[kCGWindowBounds as String] as? [String: Double] ?? [:]
    found.append ((window[kCGWindowNumber as String] as? Int ?? 0, Int (bounds["Width"] ?? 0), Int (bounds["Height"] ?? 0)))
}

for (number, width, height) in found.sorted (by: { $0.1 * $0.2 > $1.1 * $1.2 })
{
    print (number, width, height)
}
