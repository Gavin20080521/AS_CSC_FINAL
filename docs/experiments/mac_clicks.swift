// What do a click and a drag do on macOS 26 and 27, in a window that is not active and in one that
// is? The self-test of the Mac app works its window far outside of the screen and never makes it
// active, so that it disturbs nobody (apps/mac/Sources/SelfTest.swift).
//
// Each line of the output is one kind of window:
//   tap     a click on an empty place with onTapGesture: how many arrived, of one
//   button  a click on a Button: the same
//   slider  the value after its knob was dragged from 0 to about 5
//
// Build and run from the repository root (macOS only):
//   mkdir -p build
//   swiftc -parse-as-library -swift-version 5 docs/experiments/mac_clicks.swift -o build/mac_clicks
//   ./build/mac_clicks
// With --real, the window comes to the front and the system's own pointer clicks and drags, as a
// hand does it. That disturbs whoever uses the Mac.
import AppKit
import SwiftUI

final class Log: ObservableObject {
    @Published var taps = 0
    @Published var presses = 0
    @Published var value = 0.0
}

/// Three places, 100 points high each: an empty one, a button and a slider.
struct Page: View {
    @ObservedObject var log: Log

    var body: some View {
        VStack(spacing: 0) {
            Color.clear.contentShape(Rectangle()).onTapGesture { log.taps += 1 }
                .frame(height: 100)
            Button {
                log.presses += 1
            } label: {
                Color.gray.frame(height: 100).contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            Slider(value: $log.value, in: -10...10).controlSize(.small).frame(height: 100)
        }
        .frame(width: 400, height: 300)
    }
}

/// What the app's list of formulas is made of: an empty place, a tap on which closes the list, and
/// buttons, over views of AppKit.
struct Parts: OptionSet {
    let rawValue: Int
    static let native = Parts(rawValue: 1)  // a view of AppKit is under it
    static let layout = Parts(rawValue: 2)  // a layout of its own puts the list in its place
    static let hover = Parts(rawValue: 4)  // the list follows the pointer
    static let anchor = Parts(rawValue: 8)  // it lies over the window where a preference says
}

struct Native: NSViewRepresentable {
    func makeNSView(context: Context) -> NSView { NSView() }
    func updateNSView(_ view: NSView, context: Context) {}
}

struct Place: PreferenceKey {
    static let defaultValue: Anchor<CGRect>? = nil
    static func reduce(value: inout Anchor<CGRect>?, nextValue: () -> Anchor<CGRect>?) {
        value = value ?? nextValue()
    }
}

struct At: Layout {
    func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) -> CGSize {
        proposal.replacingUnspecifiedDimensions()
    }
    func placeSubviews(
        in bounds: CGRect, proposal: ProposedViewSize, subviews: Subviews, cache: inout ()
    ) {
        for view in subviews {
            view.place(at: CGPoint(x: bounds.minX, y: bounds.minY + 100), proposal: .unspecified)
        }
    }
}

struct ListPage: View {
    @ObservedObject var log: Log
    let parts: Parts

    var body: some View {
        if parts.contains(.anchor) {
            GeometryReader { _ in
                under.overlayPreferenceValue(Place.self) { place in if place != nil { over } }
            }
            .ignoresSafeArea()
        } else {
            ZStack {
                under
                over
            }
        }
    }

    private var under: some View {
        VStack(spacing: 0) {
            Color.white.frame(height: 20).anchorPreference(key: Place.self, value: .bounds) { $0 }
            if parts.contains(.native) { Native() } else { Color.white }
        }
        .frame(width: 400, height: 300)
    }

    private var over: some View {
        ZStack(alignment: .topLeading) {
            Color.clear.contentShape(Rectangle()).onTapGesture { log.taps += 1 }
            if parts.contains(.layout) { At { list } } else { list.padding(.top, 100) }
        }
        .frame(width: 400, height: 300)
    }

    @ViewBuilder private var list: some View {
        let button = Button {
            log.presses += 1
        } label: {
            Color.gray.frame(width: 300, height: 100).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        if parts.contains(.hover) {
            button.contentShape(Rectangle())
                .onContinuousHover { if case .active = $0 { NSCursor.arrow.set() } }
        } else {
            button
        }
    }
}

@MainActor
final class Trial {
    let window: NSWindow
    let view: NSView

    init(_ mask: NSWindow.StyleMask, _ view: NSView) {
        // As the self-test does it: it is open first, and then goes away from the screen.
        window = NSWindow(
            contentRect: NSRect(x: 0, y: 0, width: 400, height: 300),
            styleMask: [.titled, .fullSizeContentView], backing: .buffered, defer: false)
        window.isReleasedWhenClosed = false
        window.contentView = view
        self.view = view
        Trial.work(0.3)
        window.styleMask = mask
        window.setContentSize(NSSize(width: 400, height: 300))
    }

    /// Hands on events for some time, as an app does.
    static func work(_ seconds: Double) {
        let end = Date().addingTimeInterval(seconds)
        while Date() < end {
            if let e = NSApp.nextEvent(matching: .any, until: end, inMode: .default, dequeue: true)
            {
                NSApp.sendEvent(e)
            }
        }
    }

    func farAway() {
        window.setFrameOrigin(NSPoint(x: -20000, y: -20000))
        window.orderFrontRegardless()
        Trial.work(0.3)
    }

    /// Sends events made by the app itself, through its queue. y is from the top of the window.
    func send(_ steps: [(NSEvent.EventType, Double, Double)]) {
        for (type, x, y) in steps {
            NSApp.postEvent(
                NSEvent.mouseEvent(
                    with: type, location: CGPoint(x: x, y: 300 - y), modifierFlags: [],
                    timestamp: ProcessInfo.processInfo.systemUptime,
                    windowNumber: window.windowNumber, context: nil, eventNumber: 0, clickCount: 1,
                    pressure: 1)!, atStart: false)
        }
        Trial.work(0.4)
    }

    /// The system's pointer, moved by another thread: a slider follows it in a loop of its own.
    func hand(_ steps: [(CGEventType, Double, Double)]) {
        let left = window.frame.minX
        let top = NSScreen.screens[0].frame.maxY - window.frame.minY - 300
        DispatchQueue.global().async {
            for (type, x, y) in steps {
                CGEvent(
                    mouseEventSource: nil, mouseType: type,
                    mouseCursorPosition: CGPoint(x: left + x, y: top + y), mouseButton: .left)?
                    .post(tap: .cghidEventTap)
                usleep(120_000)
            }
        }
        Trial.work(0.12 * Double(steps.count) + 0.5)
    }

    func front() {
        window.center()
        window.level = .floating
        NSApp.activate(ignoringOtherApps: true)
        window.makeKeyAndOrderFront(nil)
        Trial.work(1)
    }
}

@main
struct Clicks {
    @MainActor static func run(
        _ title: String, _ mask: NSWindow.StyleMask, parts: Parts?, real: Bool
    ) {
        let log = Log()
        let host: NSView =
            parts.map { NSHostingView(rootView: ListPage(log: log, parts: $0)) }
            ?? NSHostingView(rootView: Page(log: log))
        let trial = Trial(mask, host)
        if real { trial.front() } else { trial.farAway() }
        for y in [50.0, 150] {
            if real {
                trial.hand([
                    (.mouseMoved, 200, y), (.leftMouseDown, 200, y), (.leftMouseUp, 200, y),
                ])
            } else {
                trial.send([(.leftMouseDown, 200, y), (.leftMouseUp, 200, y)])
            }
        }
        if parts == nil {
            let xs = [230.0, 260, 300]
            if real {
                trial.hand(
                    [(.mouseMoved, 200, 250), (.leftMouseDown, 200, 250)]
                        + xs.map { (.leftMouseDragged, $0, 250) } + [(.leftMouseUp, 300, 250)])
            } else {
                trial.send(
                    [(.leftMouseDown, 200, 250)] + xs.map { (.leftMouseDragged, $0, 250) }
                        + [(.leftMouseUp, 300, 250)])
            }
        }
        print(
            "\(title.padding(toLength: 44, withPad: " ", startingAt: 0)) tap \(log.taps)  button "
                + "\(log.presses)"
                + (parts == nil ? "  slider \(String(format: "%.2f", log.value))" : "")
                + (real ? "  active \(NSApp.isActive), key \(trial.window.isKeyWindow)" : ""))
        trial.window.orderOut(nil)
    }

    @MainActor static func main() {
        setvbuf(stdout, nil, _IOLBF, 0)
        let real = CommandLine.arguments.contains("--real")
        let app = NSApplication.shared
        app.setActivationPolicy(real ? .regular : .prohibited)
        app.finishLaunching()
        Trial.work(0.3)
        print(ProcessInfo.processInfo.operatingSystemVersionString)
        let titled: NSWindow.StyleMask = [.titled, .fullSizeContentView]
        if real {
            print("the system's pointer; the app may move it: \(CGPreflightPostEventAccess())")
            run("", titled, parts: nil, real: true)
        } else {
            run("without a title bar, not active", [.borderless], parts: nil, real: false)
            run("with a title bar, not active", titled, parts: nil, real: false)
        }
        let lists: [(String, Parts)] = [
            ("a list", []), ("a list over AppKit", .native),
            ("a list with a layout", .layout), ("a list that follows the pointer", .hover),
            ("a list where a preference says", .anchor),
            ("a list with all of that", [.native, .layout, .hover, .anchor]),
        ]
        for (title, parts) in lists {
            run(title, real ? titled : [.borderless], parts: parts, real: real)
        }
    }
}
