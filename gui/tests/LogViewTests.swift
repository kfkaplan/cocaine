import AppKit
import SwiftUI

@main
struct LogViewTests {
  @MainActor
  static func main() {
    _ = NSApplication.shared
    let lines = (0..<5000).map { "Log line \($0): readable output" }
    let host = NSHostingView(rootView: LogTextView(text: lines.joined(separator: "\n")))
    let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 600, height: 200),
                          styleMask: [.titled], backing: .buffered, defer: false)
    window.contentView = host
    window.layoutIfNeeded()
    RunLoop.main.run(until: Date(timeIntervalSinceNow: 0.1))

    func findScrollView(_ view: NSView) -> NSScrollView? {
      if let scroll = view as? NSScrollView { return scroll }
      return view.subviews.lazy.compactMap { findScrollView($0) }.first
    }

    guard let scroll = findScrollView(host), let textView = scroll.documentView as? NSTextView else {
      fatalError("Log text view not found")
    }
    precondition(textView.isSelectable && !textView.isEditable)
    precondition(textView.string == lines.joined(separator: "\n"))
    precondition(textView.textColor == .black && textView.backgroundColor == .white)
    precondition(scroll.documentVisibleRect.maxY > textView.bounds.height - 30,
                 "Initial output should scroll to the end")

    func checkVisibleText(_ fraction: CGFloat) {
      let maxY = max(0, textView.bounds.height - scroll.contentView.bounds.height)
      scroll.contentView.scroll(to: NSPoint(x: 0, y: maxY * fraction))
      scroll.reflectScrolledClipView(scroll.contentView)
      scroll.displayIfNeeded()
      guard let bitmap = scroll.bitmapImageRepForCachingDisplay(in: scroll.bounds) else {
        fatalError("Cannot create bitmap")
      }
      scroll.cacheDisplay(in: scroll.bounds, to: bitmap)
      var darkPixels = 0
      for y in 0..<bitmap.pixelsHigh {
        for x in 0..<min(bitmap.pixelsWide, 300) {
          if let color = bitmap.colorAt(x: x, y: y)?.usingColorSpace(.deviceRGB),
             color.redComponent < 0.4, color.greenComponent < 0.4, color.blueComponent < 0.4 {
            darkPixels += 1
          }
        }
      }
      precondition(darkPixels > 50, "No readable text at scroll fraction \(fraction): \(darkPixels) dark pixels")
    }

    for appearance in [NSAppearance.Name.aqua, .darkAqua] {
      host.appearance = NSAppearance(named: appearance)
      checkVisibleText(0)
      checkVisibleText(0.5)
      checkVisibleText(1)
    }

    textView.setSelectedRange(NSRange(location: 0, length: 60))
    precondition(textView.selectedRange().length == 60, "Multiple lines should be selectable")

    let next = Array(lines.dropFirst()) + ["Last new log line"]
    host.rootView = LogTextView(text: next.joined(separator: "\n"))
    window.layoutIfNeeded()
    RunLoop.main.run(until: Date(timeIntervalSinceNow: 0.1))
    precondition(textView.string == next.joined(separator: "\n"))
    precondition(scroll.documentVisibleRect.maxY > textView.bounds.height - 30,
                 "Output should keep following after reaching 5000 lines")
    checkVisibleText(1)

    host.rootView = LogTextView(text: "")
    window.layoutIfNeeded()
    precondition(textView.string.isEmpty, "Clearing output should clear the text view")
    print("LogViewTests passed")
  }
}
