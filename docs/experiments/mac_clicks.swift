// What does a click do in a window of an app that is not active? The self-test of the Mac app works
// its window like that, far outside of the screen, so that it disturbs nobody. On macOS 27 every
// click arrives; on macOS 26 a tap gesture and a slider got nothing, but buttons did.
//
// Each line of the output is one way to send the events of the mouse to one kind of window:
//   tap     a click on an empty place with onTapGesture: how many arrived, of one
//   button  a click on a Button: the same
//   slider  the value after its knob was dragged from 0 to about 5, and how often it said that
//           dragging began or ended
//
// Build and run from the repository root (macOS only):
//   mkdir -p build
//   swiftc -parse-as-library -swift-version 5 docs/experiments/mac_clicks.swift -o build/mac_clicks
//   ./build/mac_clicks
// With --active, the app comes to the front and its window is on the screen, as when one uses it;
// with --real as well, the system's own pointer clicks. Both disturb whoever uses the Mac.
import AppKit
import SwiftUI

final class Log: ObservableObject {
    @Published var taps = 0
    @Published var presses = 0
    @Published var value = 0.0
    @Published var changes = 0
}

struct Page: View {
    @ObservedObject var log: Log
    let scrolls: Bool
    let allows: Bool

    @ViewBuilder var body: some View {
        if scrolls { ScrollView { rows } } else { rows }
    }

    @ViewBuilder private var rows: some View {
        if #available(macOS 15, *), allows {
            stack.allowsWindowActivationEvents(true)
        } else {
            stack
        }
    }

    private var stack: some View {
        VStack(spacing: 0) {
            Color.clear.contentShape(Rectangle()).onTapGesture { log.taps += 1 }
                .frame(height: 100)
            Button {
                log.presses += 1
            } label: {
                Color.gray.frame(height: 100).contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            Slider(value: $log.value, in: -10...10) { _ in log.changes += 1 }
                .controlSize(.small).frame(height: 100)
        }
        .frame(width: 400, height: 300)
    }
}

/// A window without a title bar can only become the key window if it says so.
final class KeyableWindow: NSWindow {
    override var canBecomeKey: Bool { true }
}

/// An AppKit view that writes down what it gets.
final class Plain: NSView {
    let accepts: Bool
    var log: [String] = []
    init(accepts: Bool) {
        self.accepts = accepts
        super.init(frame: .zero)
    }
    required init?(coder: NSCoder) { nil }
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool {
        log.append("asked")
        return accepts
    }
    override func mouseDown(with event: NSEvent) { log.append("down") }
    override func mouseUp(with event: NSEvent) { log.append("up") }
}

enum Way: String, CaseIterable {
    case window  // window.sendEvent, one right after the other
    case pausing  // the same, with a tenth of a second between them
    case queue  // through the queue of the app, as from the mouse
    case view  // to the view under the pointer, without asking the window
}

@MainActor
final class Trial {
    let window: NSWindow
    let view: NSView
    private var isStuck = false

    init(_ style: String, _ view: NSView) {
        let frame = NSRect(x: 0, y: 0, width: 400, height: 300)
        let mask: NSWindow.StyleMask = style == "titled" ? [.titled] : [.borderless]
        let kind = style == "borderless" ? NSWindow.self : KeyableWindow.self
        window = kind.init(contentRect: frame, styleMask: mask, backing: .buffered, defer: false)
        window.isReleasedWhenClosed = false
        window.contentView = view
        self.view = view
        window.setFrameOrigin(NSPoint(x: -20000, y: -20000))
        window.orderFrontRegardless()
        Trial.settle(0.3)
    }

    static func settle(_ seconds: Double) {
        RunLoop.main.run(until: Date().addingTimeInterval(seconds))
    }

    func event(_ type: NSEvent.EventType, _ x: Double, _ y: Double) -> NSEvent {
        NSEvent.mouseEvent(
            with: type, location: CGPoint(x: x, y: 300 - y), modifierFlags: [],
            timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: window.windowNumber,
            context: nil, eventNumber: 0, clickCount: 1, pressure: 1)!
    }

    /// The view under a place, from the top of the window, and whether it wants the first click.
    func under(_ y: Double) -> String {
        let down = event(.leftMouseDown, 200, y)
        guard let hit = view.superview?.hitTest(down.locationInWindow) else { return "nothing" }
        let name = String(describing: type(of: hit)).prefix(40)
        return "\(name) \(hit.acceptsFirstMouse(for: down) ? "yes" : "no")"
    }

    /// Sends a mouse-down, moves, and a mouse-up. A control that follows the mouse in a loop of
    /// its own would wait for ever: after a second, a mouse-up ends that. Returns whether it did.
    func send(_ events: [NSEvent], _ way: Way) -> Bool {
        nonisolated(unsafe) let last = events.last!
        let done = DispatchSemaphore(value: 0)
        nonisolated(unsafe) var wasStuck = false
        let app = NSApp!
        DispatchQueue.global().async {
            if done.wait(timeout: .now() + 3) == .timedOut {
                wasStuck = true
                app.postEvent(last, atStart: false)
            }
        }
        switch way {
        case .window: for e in events { window.sendEvent(e) }
        case .pausing:
            for e in events {
                window.sendEvent(e)
                Trial.settle(0.1)
            }
        case .queue:
            for e in events { app.postEvent(e, atStart: false) }
            while let e = app.nextEvent(
                matching: .any, until: Date().addingTimeInterval(0.1), inMode: .default,
                dequeue: true)
            { app.sendEvent(e) }
        case .view:
            let hit = view.superview?.hitTest(events[0].locationInWindow)
            for e in events {
                switch e.type {
                case .leftMouseDown: hit?.mouseDown(with: e)
                case .leftMouseDragged: hit?.mouseDragged(with: e)
                default: hit?.mouseUp(with: e)
                }
            }
        }
        done.signal()
        Trial.settle(0.2)
        return wasStuck
    }

    func click(_ y: Double, _ way: Way) {
        _ = send([event(.leftMouseDown, 200, y), event(.leftMouseUp, 200, y)], way)
    }
    func drag(_ y: Double, _ way: Way) -> Bool {
        send(
            [event(.leftMouseDown, 200, y)]
                + [230.0, 260, 300].map { event(.leftMouseDragged, $0, y) }
                + [event(.leftMouseUp, 300, y)], way)
    }
}

@main
struct Clicks {
    @MainActor static func swiftUI(_ style: String, scrolls: Bool, allows: Bool, front: Bool) {
        let title =
            "\(style)\(scrolls ? ", in a ScrollView" : "")\(allows ? ", first click allowed" : "")"
        var said = false
        for way in Way.allCases {
            let log = Log()
            let host = NSHostingView(rootView: Page(log: log, scrolls: scrolls, allows: allows))
            let trial = Trial(style, host)
            if front {
                trial.window.center()
                NSApp.activate(ignoringOtherApps: true)
                trial.window.makeKeyAndOrderFront(nil)
                Trial.settle(0.7)
            }
            if !said {
                said = true
                print("\(title): key \(trial.window.isKeyWindow), active \(NSApp.isActive)")
                print(
                    "  under the pointer, and whether it wants the first click: tap "
                        + "\(trial.under(50)); button \(trial.under(150)); slider "
                        + trial.under(250))
            }
            trial.click(50, way)
            trial.click(150, way)
            let wasStuck = trial.drag(250, way)
            let value = String(format: "%.2f", log.value)
            print(
                "  \(way.rawValue.padding(toLength: 8, withPad: " ", startingAt: 0)) "
                    + "tap \(log.taps)  button \(log.presses)  slider \(value) (\(log.changes))"
                    + (wasStuck ? "  waited for the mouse in a loop of its own" : ""))
            trial.window.orderOut(nil)
        }
    }

    @MainActor static func appKit(_ style: String) {
        let box = NSView(frame: NSRect(x: 0, y: 0, width: 400, height: 300))
        let no = Plain(accepts: false)
        let yes = Plain(accepts: true)
        let slider = NSSlider(value: 0, minValue: -10, maxValue: 10, target: nil, action: nil)
        for (i, view) in [no, yes, slider].enumerated() {
            view.frame = NSRect(x: 0, y: 200 - 100 * Double(i), width: 400, height: 100)
            box.addSubview(view)
        }
        let trial = Trial(style, box)
        trial.click(50, .window)
        trial.click(150, .window)
        print("AppKit, \(style):")
        print("  a view that does not want the first click: \(no.log.joined(separator: ", "))")
        print("  one that does: \(yes.log.joined(separator: ", "))")
        for way in [Way.window, .pausing, .queue] {
            slider.doubleValue = 0
            let wasStuck = trial.drag(250, way)
            print(
                "  NSSlider (\(slider.acceptsFirstMouse(for: nil) ? "wants" : "does not want") the "
                    + "first click), \(way.rawValue): \(String(format: "%.2f", slider.doubleValue))"
                    + (wasStuck ? ", waited for the mouse in a loop of its own" : ""))
        }
        trial.window.orderOut(nil)
    }

    /// Clicks and drags with the pointer of the system.
    @MainActor static func real(scrolls: Bool) {
        print(
            "The system's pointer\(scrolls ? ", in a ScrollView" : ""): may click ", terminator: "")
        print(CGPreflightPostEventAccess())
        let log = Log()
        let host = NSHostingView(rootView: Page(log: log, scrolls: scrolls, allows: false))
        let trial = Trial("titled", host)
        trial.window.center()
        trial.window.level = .floating
        NSApp.activate(ignoringOtherApps: true)
        trial.window.makeKeyAndOrderFront(nil)
        func work(_ seconds: Double) {
            let end = Date().addingTimeInterval(seconds)
            while let e = NSApp.nextEvent(
                matching: .any, until: end, inMode: .default, dequeue: true)
            { NSApp.sendEvent(e) }
        }
        work(1)
        let top = NSScreen.screens[0].frame.maxY - trial.window.frame.minY - 300
        let left = trial.window.frame.minX
        func post(_ type: CGEventType, _ x: Double, _ y: Double) {
            CGEvent(
                mouseEventSource: nil, mouseType: type,
                mouseCursorPosition: CGPoint(x: left + x, y: top + y), mouseButton: .left)?
                .post(tap: .cghidEventTap)
            work(0.15)
        }
        for y in [50.0, 150] {
            post(.mouseMoved, 200, y)
            post(.leftMouseDown, 200, y)
            post(.leftMouseUp, 200, y)
        }
        post(.mouseMoved, 200, 250)
        post(.leftMouseDown, 200, 250)
        for x in [230.0, 260, 300] { post(.leftMouseDragged, x, 250) }
        post(.leftMouseUp, 300, 250)
        work(0.5)
        let value = String(format: "%.2f", log.value)
        print(
            "  active \(NSApp.isActive), key \(trial.window.isKeyWindow): tap \(log.taps)  button "
                + "\(log.presses)  slider \(value) (\(log.changes))")
        trial.window.orderOut(nil)
    }

    @MainActor static func main() {
        setvbuf(stdout, nil, _IOLBF, 0)
        let front = CommandLine.arguments.contains("--active")
        let app = NSApplication.shared
        app.setActivationPolicy(front ? .regular : .prohibited)
        app.finishLaunching()
        while let e = app.nextEvent(
            matching: .any, until: Date().addingTimeInterval(0.1), inMode: .default, dequeue: true)
        { app.sendEvent(e) }
        print(ProcessInfo.processInfo.operatingSystemVersionString)
        if front {
            for scrolls in [false, true] {
                swiftUI("titled", scrolls: scrolls, allows: false, front: true)
            }
            if CommandLine.arguments.contains("--real") {
                for scrolls in [false, true] { real(scrolls: scrolls) }
            }
            return
        }
        for style in ["borderless", "borderless, can be key", "titled"] {
            appKit(style)
            for scrolls in [false, true] {
                for allows in [false, true] {
                    swiftUI(style, scrolls: scrolls, allows: allows, front: false)
                }
            }
        }
    }
}
