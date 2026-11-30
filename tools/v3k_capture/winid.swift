// Prints the CGWindowID of the largest on-screen Vita3K window (for screencapture -l).
// Build: swiftc -O tools/v3k_capture/winid.swift -o build-autotest/winid
import CoreGraphics
let opts = CGWindowListOption(arrayLiteral: .optionOnScreenOnly, .excludeDesktopElements)
let list = (CGWindowListCopyWindowInfo(opts, kCGNullWindowID) as? [[String: Any]]) ?? []
var best: (Int, Double) = (0, 0)
for w in list {
    guard let owner = w[kCGWindowOwnerName as String] as? String, owner.lowercased().contains("vita3k"),
          let layer = w[kCGWindowLayer as String] as? Int, layer == 0,
          let b = w[kCGWindowBounds as String] as? [String: Double], let num = w[kCGWindowNumber as String] as? Int else { continue }
    let area = (b["Width"] ?? 0) * (b["Height"] ?? 0)
    if area > best.1 { best = (num, area) }
}
if best.0 != 0 { print(best.0) } else { exit(1) }
