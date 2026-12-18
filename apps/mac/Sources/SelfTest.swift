// `Calc --self-test` opens the window without showing it, works it with key, mouse and scroll
// events, and checks what happens. CTest runs it (tests/CMakeLists.txt). It prints one line for each
// check, and exits with 0 if all of them passed. It saves into a folder of its own and pastes from a
// pasteboard of its own, so the user's sheet and clipboard are left alone.
import AppKit
import SwiftUI

@MainActor
enum SelfTest {
    static func run() -> Bool {
        NSApplication.shared.setActivationPolicy(.prohibited)
        let folder = FileManager.default.temporaryDirectory
            .appendingPathComponent("calc-self-test-\(getpid())", isDirectory: true)
        try? FileManager.default.removeItem(at: folder)
        defer { try? FileManager.default.removeItem(at: folder) }
        let pasteboard = NSPasteboard(name: NSPasteboard.Name("io.github.gavin20080521.calc.test"))
        LineEditor.pasteboard = pasteboard
        defer { pasteboard.releaseGlobally() }

        let test = SelfTestRun(folder: folder, pasteboard: pasteboard)
        test.keys()
        test.changes()
        test.graph()
        test.saving()
        test.layout()
        print(
            test.failures == 0
                ? "All \(test.count) checks passed"
                : "\(test.failures) of \(test.count) checks FAILED")
        return test.failures == 0
    }
}

@MainActor
final class SelfTestRun {
    let folder: URL
    let pasteboard: NSPasteboard
    private(set) var count = 0
    private(set) var failures = 0
    private var model: SheetModel!
    private var window: NSWindow!
    private var host: NSView!

    init(folder: URL, pasteboard: NSPasteboard) {
        self.folder = folder
        self.pasteboard = pasteboard
    }

    private func check(_ what: String, _ ok: Bool, _ detail: @autoclosure () -> String = "") {
        count += 1
        if ok {
            print("ok    \(what)")
        } else {
            failures += 1
            print("FAIL  \(what): \(detail())")
        }
    }

    private func open(_ texts: [String]?, width: CGFloat = 1180, height: CGFloat = 760) {
        window?.close()
        model = SheetModel(storage: Storage(folder: folder), texts: texts)
        window = NSWindow(
            contentRect: NSRect(x: 0, y: 0, width: width, height: height),
            styleMask: [.titled, .closable, .resizable, .fullSizeContentView], backing: .buffered,
            defer: false)
        window.isReleasedWhenClosed = false
        let view = NSHostingView(rootView: ContentView(model: model, dark: false))
        window.contentView = view
        host = view
        settle(0.5)
    }

    private func settle(_ seconds: Double = 0.1) { Offscreen.settle(host, seconds) }

    private var texts: [String] { model.entries.map(\.text) }
    private func id(_ i: Int) -> Int { model.entries[i].id }
    private var editor: NSTextView? { window.firstResponder as? NSTextView }
    /// The line whose field has the cursor, as AppKit sees it.
    private var cursorLine: Int? { (window.firstResponder as? LineEditor)?.field?.lineID }
    private var graphView: GraphEventView? {
        Offscreen.views(GraphEventView.self, in: host).first
    }

    /// A key, as the keyboard sends it to the field with the cursor.
    private func press(_ keyCode: UInt16, _ characters: String) {
        guard
            let event = NSEvent.keyEvent(
                with: .keyDown, location: .zero, modifierFlags: [],
                timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: window.windowNumber,
                context: nil, characters: characters, charactersIgnoringModifiers: characters,
                isARepeat: false, keyCode: keyCode)
        else { return }
        window.firstResponder?.keyDown(with: event)
        settle()
    }

    private func pressReturn() { press(36, "\r") }
    private func pressUp() { press(126, "\u{F700}") }
    private func pressDown() { press(125, "\u{F701}") }
    private func pressBackspace() { press(51, "\u{7F}") }
    private func pressEscape() { press(53, "\u{1B}") }

    private func type(_ text: String) {
        editor?.insertText(text, replacementRange: NSRange(location: NSNotFound, length: 0))
        settle()
    }

    private func mouse(_ type: NSEvent.EventType, at point: CGPoint, in view: NSView) -> NSEvent {
        NSEvent.mouseEvent(
            with: type, location: view.convert(point, to: nil), modifierFlags: [],
            timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: window.windowNumber,
            context: nil, eventNumber: 0, clickCount: 1, pressure: 1)!
    }

    // MARK: The keys of the sheet

    func keys() {
        open(["a = 3", "f(x) = x^3 - a x"])
        check("an empty line is added at the end", texts == ["a = 3", "f(x) = x^3 - a x", ""], "\(texts)")
        check("the empty line gets the cursor", cursorLine == id(2), "\(String(describing: cursorLine))")
        check("a curve gets the first color", model.entries[1].color == 0, "\(model.entries.map(\.color))")
        check(
            "smart quotes are off, for f'(2)", editor?.isAutomaticQuoteSubstitutionEnabled == false)
        check(
            "lines are typed with Latin letters, whatever the input method",
            editor?.allowedInputSourceLocales == [NSAllRomanInputSourcesLocaleIdentifier],
            String(describing: editor?.allowedInputSourceLocales))

        type("g(x) = 2sin(x)")
        check(
            "typing calculates at once", model.lines[2].kind == .function && model.lines[2].hasCurve,
            "\(model.lines[2].kind)")
        check(
            "a new curve gets a color of its own", model.entries[2].color == 1,
            "\(model.entries.map(\.color))")
        check("there is again an empty line at the end", texts.count == 4 && texts[3] == "", "\(texts)")

        pressReturn()
        check(
            "Return goes to the empty line below", cursorLine == id(3) && texts.count == 4,
            "\(texts), cursor in \(String(describing: cursorLine))")

        type("y = m x + b")
        let yID = id(3)
        check(
            "names without a value make the line unfinished",
            model.lines[3].kind == .unfinished && model.lines[3].missing == ["m", "b"],
            "\(model.lines[3].kind) \(model.lines[3].missing)")
        check("its message waits while the line is typed", model.typingID == yID)
        settle(1.0)
        check("and shows after a pause", model.typingID == nil)

        model.define(model.lines[3].missing, before: yID)  // what the Add a slider buttons do
        settle()
        check(
            "Add a slider puts m = 1 and b = 1 above the line",
            texts[3] == "m = 1" && texts[4] == "b = 1" && model.lines[5].kind == .curve, "\(texts)")

        pressUp()
        check("↑ goes to the line above", cursorLine == id(4), "\(String(describing: cursorLine))")
        pressDown()
        check("↓ goes to the line below", cursorLine == yID, "\(String(describing: cursorLine))")

        editor?.setSelectedRange(NSRange(location: 5, length: 0))  // y = m| x + b
        pressReturn()
        check(
            "Return in a line splits it", texts[5] == "y = m" && texts[6] == " x + b" && cursorLine == id(6),
            "\(texts)")
        pressBackspace()
        check(
            "Backspace at the start joins it to the line above",
            texts[5] == "y = m x + b" && texts.count == 7 && cursorLine == yID, "\(texts)")
        model.undo()
        settle()
        check("Undo splits it again", texts[5] == "y = m" && texts[6] == " x + b", "\(texts)")
        model.redo()
        settle()
        check("Redo joins it again", texts[5] == "y = m x + b" && texts.count == 7, "\(texts)")

        model.requestFocus(yID, caret: 0)
        settle()
        pressReturn()
        check(
            "Return at the start of a line puts an empty line above",
            texts[5] == "" && texts[6] == "y = m x + b" && cursorLine == yID, "\(texts)")
        pressUp()
        pressBackspace()
        check(
            "Backspace in an empty line deletes it",
            texts[5] == "y = m x + b" && cursorLine == id(4), "\(texts)")

        model.requestFocus(model.entries[model.entries.count - 1].id, caret: 0)
        settle()
        pasteboard.clearContents()
        pasteboard.setString("p = 2\nq = 3\np q\n", forType: .string)
        editor?.paste(nil)
        settle()
        check(
            "pasting three lines makes three lines",
            Array(texts.suffix(4)) == ["p = 2", "q = 3", "p q", ""], "\(texts)")
        check("and calculates them", model.lines[texts.count - 2].resultText == "6", model.lines[texts.count - 2].resultText)
        model.undo()
        settle()
        check("one Undo takes the pasted lines away", !texts.contains("p q"), "\(texts)")

        pressEscape()
        check("Esc leaves the line", model.focusedID == nil && cursorLine == nil)
    }

    // MARK: Changes that are not typing

    func changes() {
        open(["a = 3", "f(x) = x^3 - a x", "sin(30)"])
        let aID = id(0)
        check(
            "the slider of a = 3 goes from −10 to 10",
            model.sliderRange(for: aID, value: 3) == -10...10)
        model.slideStarted(aID)
        model.slide(aID, to: 5.2)
        model.slide(aID, to: 4.996)
        model.slideEnded(aID)
        settle()
        check("the slider writes the new value", texts[0] == "a = 5", texts[0])
        check(
            "and what uses a changes with it", abs(model.sheet.value(1, at: 2) - (8 - 10)) < 1e-9,
            "\(model.sheet.value(1, at: 2))")
        model.undo()
        settle()
        check("one Undo takes back a whole drag", texts[0] == "a = 3", texts[0])

        check("angles are in radians first", model.lines[2].resultText.hasPrefix("-0.988"), model.lines[2].resultText)
        model.setDegrees(true)
        settle()
        check("in degrees, sin(30) = 0.5", model.lines[2].resultText == "0.5", model.lines[2].resultText)
        model.setDegrees(false)

        let before = texts
        model.remove(id(2))
        settle()
        check("× deletes a line", texts == ["a = 3", "f(x) = x^3 - a x", ""], "\(texts)")
        model.clear()
        settle()
        check("Clear Sheet leaves one empty line", texts == [""], "\(texts)")
        model.undo()
        model.undo()
        settle()
        check("Undo brings everything back", texts == before, "\(texts)")
        check("with the colors it had", model.entries[1].color == 0, "\(model.entries.map(\.color))")
    }

    // MARK: The graph

    func graph() {
        open(["f(x) = x^3 - 3x", "y = 100x^2"])
        guard let graph = graphView else {
            check("the graph is in the window", false)
            return
        }
        let size = graph.bounds.size
        let expected = 1180 - ContentView.sheetWidth(for: 1180) - 1
        check(
            "the graph fills the right of the window",
            abs(size.width - expected) < 1.5 && abs(size.height - 760) < 1.5, "\(size)")

        var plane = model.viewport.plane
        let start = CGPoint(x: 300, y: 300)
        graph.mouseDown(with: mouse(.leftMouseDown, at: start, in: graph))
        let drag = CGEvent(
            mouseEventSource: nil, mouseType: .leftMouseDragged,
            mouseCursorPosition: CGPoint(x: 9999, y: 9999), mouseButton: .left)!
        drag.flags = []  // not the keys held down on the real keyboard
        drag.setIntegerValueField(.mouseEventDeltaX, value: 72)
        drag.setIntegerValueField(.mouseEventDeltaY, value: -36)
        graph.mouseDragged(with: NSEvent(cgEvent: drag)!)
        graph.mouseUp(with: mouse(.leftMouseUp, at: CGPoint(x: 372, y: 264), in: graph))
        settle()
        let moved = model.viewport.plane
        check(
            "dragging moves the graph with the pointer",
            abs(moved.centerX - (plane.centerX - 1)) < 1e-9
                && abs(moved.centerY - (plane.centerY - 0.5)) < 1e-9,
            "(\(moved.centerX), \(moved.centerY))")

        plane = model.viewport.plane
        let wheel = CGEvent(
            scrollWheelEvent2Source: nil, units: .line, wheelCount: 1, wheel1: 2, wheel2: 0,
            wheel3: 0)!
        wheel.flags = []  // Shift held down would make it a horizontal scroll
        let wheelEvent = NSEvent(cgEvent: wheel)!
        let pointer = graph.location(of: wheelEvent)
        graph.scrollWheel(with: wheelEvent)
        settle()
        let zoomed = model.viewport.plane
        check("the mouse wheel zooms", zoomed.scaleX > plane.scaleX, "\(plane.scaleX) → \(zoomed.scaleX)")
        check(
            "at the pointer: the point under it stays",
            abs(zoomed.x(at: pointer.x, in: size) - plane.x(at: pointer.x, in: size)) < 1e-9
                && abs(zoomed.y(at: pointer.y, in: size) - plane.y(at: pointer.y, in: size)) < 1e-9)

        plane = model.viewport.plane
        let fingers = CGEvent(
            scrollWheelEvent2Source: nil, units: .pixel, wheelCount: 2, wheel1: -20, wheel2: 30,
            wheel3: 0)!
        fingers.flags = []
        graph.scrollWheel(with: NSEvent(cgEvent: fingers)!)
        settle()
        check(
            "two fingers move the graph",
            model.viewport.plane.centerX != plane.centerX
                && model.viewport.plane.centerY != plane.centerY
                && model.viewport.plane.scaleX == plane.scaleX)

        plane = model.viewport.plane
        let corner = CGPoint(x: 100, y: 120)
        graph.zoom(by: 1.5, at: corner)  // what pinching does
        let pinched = model.viewport.plane
        check(
            "pinching zooms at the fingers",
            abs(pinched.scaleY / plane.scaleY - 1.5) < 1e-12
                && abs(pinched.x(at: corner.x, in: size) - plane.x(at: corner.x, in: size)) < 1e-9)

        model.standardView()
        settle()
        check("Standard View goes back to the start", model.viewport.plane == Plane())

        let onCurve = model.viewport.plane.point(1, -2, in: size)  // f(1) = −2
        graph.mouseMoved(with: mouse(.mouseMoved, at: onCurve, in: graph))
        settle()
        let info = graph.hover?.location.flatMap {
            HoverInfo.find(model, plane: model.viewport.plane, size: size, at: $0)
        }
        check(
            "the pointer on a curve shows its value", info?.text == "f(1) = −2",
            info?.text ?? "nothing")
        graph.mouseExited(with: mouse(.mouseMoved, at: onCurve, in: graph))
        check("and nothing when it leaves the graph", graph.hover?.location == nil)

        model.select(nil)
        graph.mouseDown(with: mouse(.leftMouseDown, at: onCurve, in: graph))
        graph.mouseUp(with: mouse(.leftMouseUp, at: onCurve, in: graph))
        check("a click on a curve chooses its line", model.selectedID == id(0))

        model.fitCurves()
        settle()
        let fitted = model.viewport.plane
        check(
            "Fit the Curves shows y = 100x² from top to bottom",
            fitted.yRange(in: size).upperBound > 2000 && fitted.scaleX == Plane.standardScale,
            "\(fitted.yRange(in: size))")

        model.standardView()
        let steps = 120
        let begin = Date()
        for _ in 0..<steps {
            graph.move(dx: 3, dy: 1)
            host.layoutSubtreeIfNeeded()
            host.display()
        }
        let each = Date().timeIntervalSince(begin) * 1000 / Double(steps)
        print(String(format: "      %.1f ms for each step of a drag", each))
    }

    // MARK: Saving

    func saving() {
        open(["r = 2", "y = r x"])
        model.setDegrees(true)
        model.viewport.plane.move(dx: 10, dy: 0)
        model.saveNow()
        let file = folder.appendingPathComponent("Sheet.json")
        check("the sheet is saved", FileManager.default.fileExists(atPath: file.path))
        let again = SheetModel(storage: Storage(folder: folder))
        check(
            "it opens again with the same lines, colors, angles and view",
            again.entries.map(\.text) == texts && again.entries.map(\.color) == model.entries.map(\.color)
                && again.degrees && again.viewport.plane == model.viewport.plane,
            "\(again.entries.map(\.text))")

        try? "not a sheet".write(to: file, atomically: true, encoding: .utf8)
        let fresh = SheetModel(storage: Storage(folder: folder))
        let kept = ((try? FileManager.default.contentsOfDirectory(atPath: folder.path)) ?? [])
            .filter { $0.hasPrefix("Sheet (could not be read") }
        let keptText = kept.first.flatMap {
            try? String(contentsOf: folder.appendingPathComponent($0), encoding: .utf8)
        }
        check(
            "a file that cannot be read is kept under another name",
            kept.count == 1 && keptText == "not a sheet", "\(kept)")
        check(
            "and the window starts with the first sheet",
            Array(fresh.entries.map(\.text).prefix(SheetModel.welcome.count)) == SheetModel.welcome)
        fresh.saveNow()
        let saved = (try? Data(contentsOf: file)).flatMap {
            try? JSONDecoder().decode(SavedSheet.self, from: $0)
        }
        check("the next save writes a new file", saved?.lines.count == SheetModel.welcome.count)
    }

    // MARK: Layout

    func layout() {
        let long = Array(repeating: "1", count: 150).joined(separator: " + ")
        open([long, "y = x"])
        model.dropFocusRequest()
        window.makeFirstResponder(nil)
        settle(0.3)
        let expected = 1180 - ContentView.sheetWidth(for: 1180) - 1
        check(
            "a long line does not push the graph aside",
            abs((graphView?.bounds.width ?? 0) - expected) < 1.5, "\(graphView?.bounds.width ?? 0)")
        model.requestFocus(id(0), caret: Int.max)
        settle(0.3)
        check(
            "nor while it has the cursor", abs((graphView?.bounds.width ?? 0) - expected) < 1.5,
            "\(graphView?.bounds.width ?? 0)")

        window.setContentSize(NSSize(width: 600, height: 700))
        settle(0.3)
        let frame = graphView.map { $0.convert($0.bounds, to: nil) } ?? .zero
        check(
            "a narrow window shows the graph under the sheet",
            abs(frame.width - 600) < 1.5 && frame.maxY < 360, "\(frame)")
        window.close()
    }
}
