import AppKit
import SwiftUI

/// Command output, following along as it comes.
struct LogView: View {
  @ObservedObject var log: LogBuffer

  var body: some View {
    LogTextView(text: log.lines.joined(separator: "\n"))
      .clipShape(RoundedRectangle(cornerRadius: 6))
      .overlay(RoundedRectangle(cornerRadius: 6).stroke(.separator))
  }
}

struct LogTextView: NSViewRepresentable {
  let text: String

  func makeNSView(context: Context) -> NSScrollView {
    let scroll = NSScrollView()
    scroll.hasVerticalScroller = true
    scroll.autohidesScrollers = true
    scroll.drawsBackground = true
    scroll.backgroundColor = .white

    let view = NSTextView(frame: NSRect(origin: .zero, size: scroll.contentSize))
    view.isEditable = false
    view.isSelectable = true
    view.isRichText = false
    view.font = .monospacedSystemFont(ofSize: NSFont.smallSystemFontSize, weight: .regular)
    view.textColor = .black
    view.backgroundColor = .white
    view.textContainerInset = NSSize(width: 8, height: 8)
    view.isVerticallyResizable = true
    view.isHorizontallyResizable = false
    view.autoresizingMask = [.width]
    view.textContainer?.containerSize = NSSize(width: scroll.contentSize.width,
                                                height: .greatestFiniteMagnitude)
    view.textContainer?.widthTracksTextView = true
    scroll.documentView = view
    return scroll
  }

  func updateNSView(_ scroll: NSScrollView, context: Context) {
    guard let view = scroll.documentView as? NSTextView, view.string != text else { return }
    view.string = text
    if !text.isEmpty {
      DispatchQueue.main.async { [weak view] in
        guard let view else { return }
        view.scrollRangeToVisible(NSRange(location: (view.string as NSString).length, length: 0))
      }
    }
  }
}
