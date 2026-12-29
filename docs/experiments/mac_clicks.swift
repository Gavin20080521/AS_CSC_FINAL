// What do a click and a drag do in a window that is not active? The self-test of the Mac app works
// its window far outside of the screen and never makes it active, so that it disturbs nobody
// (apps/mac/Sources/SelfTest.swift). Results of 2026-12-29 (Apple silicon):
//
//                                      macOS 26.7.3                  macOS 27.0
//   without a title bar, not active    tap 1  button 1  slider 0.00  tap 1  button 1  slider 5.24
//   with a title bar, not active       tap 0  button 1  slider 0.00  tap 0  button 1  slider 5.24
//   active, the system's pointer       tap 1  button 1  slider 5.24  not tried
//
//   tap     a click on an empty place with onTapGesture: how many arrived, of one
//   button  a click on a Button: the same
//   slider  the value after its knob was dragged from 0 to about 5
//
// So the first click in a window that could become active only makes it active, except on a button;
// and on macOS 26 a slider follows only the pointer of the system, not events that an app makes.
// This is why the self-test takes the title bar away from its window, and why it drags the knob of
// a slider only from macOS 27 on.
//
// Build and run from the repository root (macOS only):
//   mkdir -p build
//   swiftc -parse-as-library -swift-version 5 docs/experiments/mac_clicks.swift -o build/mac_clicks
//   ./build/mac_clicks
// With --real, the window comes to the front and the system's pointer clicks and drags, as a hand
// does it. That disturbs whoever uses the Mac, and the terminal needs the right to control it.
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

enum Step { case move, down, drag, up }

@MainActor
struct Trial {
    let window: NSWindow
    let log = Log()

    init(_ mask: NSWindow.StyleMask) {
        window = NSWindow(
            contentRect: NSRect(x: 0, y: 0, width: 400, height: 300), styleMask: mask,
            backing: .buffered, defer: false)
        window.isReleasedWhenClosed = false
        window.contentView = NSHostingView(rootView: Page(log: log))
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

    /// Sends events that the app makes. y is from the top of the window.
    func send(_ steps: [(Step, Double, Double)]) {
        for (step, x, y) in steps where step != .move {
            let type: NSEvent.EventType =
                step == .down ? .leftMouseDown : step == .up ? .leftMouseUp : .leftMouseDragged
            NSApp.postEvent(
                NSEvent.mouseEvent(
                    with: type, location: CGPoint(x: x, y: 300 - y), modifierFlags: [],
                    timestamp: ProcessInfo.processInfo.systemUptime,
                    windowNumber: window.windowNumber, context: nil, eventNumber: 0, clickCount: 1,
                    pressure: 1)!, atStart: false)
        }
        Trial.work(0.4)
    }

    /// Moves the system's pointer, in another thread: on macOS 26 the main one waits in the slider.
    func hand(_ steps: [(Step, Double, Double)]) {
        let left = window.frame.minX
        let top = NSScreen.screens[0].frame.maxY - window.frame.minY - 300
        DispatchQueue.global().async {
            for (step, x, y) in steps {
                let type: CGEventType =
                    switch step {
                    case .move: .mouseMoved
                    case .down: .leftMouseDown
                    case .drag: .leftMouseDragged
                    case .up: .leftMouseUp
                    }
                CGEvent(
                    mouseEventSource: nil, mouseType: type,
                    mouseCursorPosition: CGPoint(x: left + x, y: top + y), mouseButton: .left)?
                    .post(tap: .cghidEventTap)
                usleep(120_000)
            }
        }
        Trial.work(0.12 * Double(steps.count) + 0.5)
    }

    func run(_ title: String, real: Bool) {
        if real {
            window.center()
            window.level = .floating
            NSApp.activate(ignoringOtherApps: true)
            window.makeKeyAndOrderFront(nil)
        } else {
            window.setFrameOrigin(NSPoint(x: -20000, y: -20000))
            window.orderFrontRegardless()
        }
        Trial.work(real ? 1 : 0.3)
        for y in [50.0, 150] {
            let click: [(Step, Double, Double)] = [(.move, 200, y), (.down, 200, y), (.up, 200, y)]
            if real { hand(click) } else { send(click) }
        }
        let drag: [(Step, Double, Double)] = [
            (.move, 200, 250), (.down, 200, 250), (.drag, 230, 250), (.drag, 260, 250),
            (.drag, 300, 250), (.up, 300, 250),
        ]
        if real { hand(drag) } else { send(drag) }
        print(
            "\(title)tap \(log.taps)  button \(log.presses)  slider "
                + String(format: "%.2f", log.value))
        window.orderOut(nil)
    }
}

@main
struct Clicks {
    @MainActor static func main() {
        let real = CommandLine.arguments.contains("--real")
        let app = NSApplication.shared
        app.setActivationPolicy(real ? .regular : .prohibited)
        app.finishLaunching()
        Trial.work(0.3)
        print(ProcessInfo.processInfo.operatingSystemVersionString)
        if real {
            Trial([.titled]).run("active, the system's pointer       ", real: true)
        } else {
            Trial([.borderless]).run("without a title bar, not active    ", real: false)
            Trial([.titled]).run("with a title bar, not active       ", real: false)
        }
    }
}
