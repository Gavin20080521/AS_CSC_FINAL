// A list that reaches beyond the edges of its window, as a menu does (docs/07-mac-app.md, section 3,
// step 24). Quick Calc is too small for the lists that open in the large window (OpenList.swift,
// NameList.swift): there, each of them has a window of its own, which never takes the keyboard.
import AppKit
import SwiftUI

/// Takes the place of what the list belongs to, such as its button, and shows the list beside it.
struct BeyondWindow<Content: View>: NSViewRepresentable {
    let place: BeyondPlace
    @ViewBuilder let content: () -> Content

    func makeNSView(context: Context) -> ListAnchor { ListAnchor() }
    func updateNSView(_ view: ListAnchor, context: Context) {
        view.show(AnyView(content()), place)
    }
    static func dismantleNSView(_ view: ListAnchor, coordinator: ()) { view.close() }
}

enum BeyondPlace {
    case under  // what it belongs to, or over it if there is more room
    /// Under the window, over it, or at its side, so that all of it stays in sight.
    case besideWindow

    static let margin: CGFloat = 8  // to the edges of the screen
    private static let gap: CGFloat = 4

    /// The part of its screen where windows are. The self-test has its windows outside of all
    /// screens.
    @MainActor static func screen(of window: NSWindow) -> CGRect {
        window.screen?.visibleFrame ?? window.frame.insetBy(dx: -1000, dy: -1000)
    }

    /// How much room there is beside `window` on the screen. All of this is in the coordinates of
    /// the screen, where y goes up.
    static func space(beside window: CGRect, on screen: CGRect) -> CGSize {
        area(beside: window, on: screen).size
    }

    /// Where a list beside the window can be: under it if there is enough room, or else over it, or
    /// at the side with more room.
    private static func area(beside window: CGRect, on screen: CGRect) -> CGRect {
        let free = screen.insetBy(dx: margin, dy: margin)
        func area(_ x0: CGFloat, _ x1: CGFloat, _ y0: CGFloat, _ y1: CGFloat) -> CGRect {
            CGRect(x: x0, y: y0, width: max(0, x1 - x0), height: max(0, y1 - y0))
        }
        let under = area(free.minX, free.maxX, free.minY, window.minY - gap)
        let over = area(free.minX, free.maxX, window.maxY + gap, free.maxY)
        let left = area(free.minX, window.minX - gap, free.minY, free.maxY)
        let right = area(window.maxX + gap, free.maxX, free.minY, free.maxY)
        let enough: CGFloat = 300
        if under.height >= enough { return under }
        if over.height >= enough { return over }
        let side = left.width > right.width ? left : right
        if side.width >= enough { return side }
        return under.height > over.height ? under : over
    }

    /// The frame of a list with this size.
    func frame(_ size: CGSize, of button: CGRect, in window: CGRect, on screen: CGRect) -> CGRect {
        let free = screen.insetBy(dx: BeyondPlace.margin, dy: BeyondPlace.margin)
        func within(_ x: CGFloat, _ low: CGFloat, _ high: CGFloat) -> CGFloat {
            max(low, min(x, high))
        }
        switch self {
        case .under:
            let (below, above) = (button.minY - free.minY, free.maxY - button.maxY)
            let gap = BeyondPlace.gap
            let y =
                below >= size.height + gap || below >= above
                ? button.minY - gap - size.height : button.maxY + gap
            return CGRect(
                x: within(button.minX, free.minX, free.maxX - size.width),
                y: within(y, free.minY, free.maxY - size.height), width: size.width,
                height: size.height)
        case .besideWindow:
            let area = BeyondPlace.area(beside: window, on: screen)
            // As near to the window as it can be
            let x = within(window.minX, area.minX, area.maxX - size.width)
            let y = within(window.maxY - size.height, area.minY, area.maxY - size.height)
            return CGRect(x: x, y: y, width: size.width, height: size.height)
        }
    }
}

final class ListAnchor: NSView {
    private(set) var list: ListPanel?
    private var shown: (content: AnyView, place: BeyondPlace)?

    override func hitTest(_ point: NSPoint) -> NSView? { nil }

    func show(_ content: AnyView, _ place: BeyondPlace) {
        shown = (content, place)
        put()
    }

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        if window == nil { close() } else { put() }
    }
    override func setFrameOrigin(_ origin: NSPoint) {
        super.setFrameOrigin(origin)
        put()
    }
    override func setFrameSize(_ size: NSSize) {
        super.setFrameSize(size)
        put()
    }

    func close() {
        guard let list else { return }
        self.list = nil
        list.parent?.removeChildWindow(list)
        list.orderOut(nil)
    }

    private func put() {
        guard let window, let shown else { return }
        let list = self.list ?? ListPanel()
        list.content.rootView = shown.content
        let size = list.content.fittingSize
        let button = window.convertToScreen(convert(bounds, to: nil))
        let frame = shown.place.frame(
            size, of: button, in: window.frame, on: BeyondPlace.screen(of: window))
        list.setFrame(list.frame(around: frame), display: true)
        guard self.list == nil else { return }
        self.list = list
        list.appearance = window.effectiveAppearance
        list.alphaValue = window.alphaValue  // nobody sees the windows of the self-test
        window.addChildWindow(list, ordered: .above)
    }
}

/// The window of such a list. Its edges are transparent, with the shadow of the list on them.
final class ListPanel: NSPanel {
    final class Content: NSHostingView<AnyView> {
        /// The window never has the keyboard, and the first click counts all the same.
        override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }
        override var mouseDownCanMoveWindow: Bool { false }
    }
    let content = Content(rootView: AnyView(EmptyView()))
    private static let edge: CGFloat = 24

    init() {
        super.init(
            contentRect: .zero, styleMask: [.borderless, .nonactivatingPanel], backing: .buffered,
            defer: true)
        isOpaque = false
        backgroundColor = .clear
        hasShadow = false
        hidesOnDeactivate = false
        animationBehavior = .none
        isReleasedWhenClosed = false
        let view = NSView()
        content.autoresizingMask = [.width, .height]
        content.sizingOptions = [.intrinsicContentSize]
        view.addSubview(content)
        contentView = view
    }

    override var canBecomeKey: Bool { false }
    override var canBecomeMain: Bool { false }

    /// The frame of the window for a list there.
    func frame(around list: CGRect) -> CGRect {
        content.frame = CGRect(
            x: ListPanel.edge, y: ListPanel.edge, width: list.width, height: list.height)
        return list.insetBy(dx: -ListPanel.edge, dy: -ListPanel.edge)
    }
}
