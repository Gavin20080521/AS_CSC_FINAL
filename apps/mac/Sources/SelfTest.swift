// `Calc --self-test [part…]` opens the window without showing it, works it with key, mouse and
// scroll events, and checks what happens. With names of parts, as in `--self-test keys undo`, only
// those are checked; with `--self-test 2/5`, the second of five shares of them. It prints one line
// for each check, and exits with 0 if all of them passed.
// It saves into a folder of its own and pastes from a pasteboard of its own, so the user's sheet and
// clipboard are left alone.
import AppKit
import CalcSheetC
import SwiftUI

@MainActor
enum SelfTest {
    /// Runs the parts with the given names, a share of the parts, or all of them if there are none.
    static func run(_ names: [String]) -> Bool {
        // One line at a time, also into a pipe: if the app ends in a crash, the log still shows
        // the checks before it.
        setvbuf(stdout, nil, _IOLBF, 0)
        Offscreen.checkSession()
        let activity = Offscreen.stayAwake("Calc checks itself")
        defer { ProcessInfo.processInfo.endActivity(activity) }
        NSApplication.shared.setActivationPolicy(.prohibited)
        // In its bundle, such an app is hidden when it takes its first event, with all windows that
        // are open by then, and SwiftUI takes no clicks in them. So it takes one before that.
        NSApp.finishLaunching()
        while let event = NSApp.nextEvent(
            matching: .any, until: Date().addingTimeInterval(0.1), inMode: .default, dequeue: true)
        { NSApp.sendEvent(event) }
        let folder = FileManager.default.temporaryDirectory
            .appendingPathComponent("calc-self-test-\(getpid())", isDirectory: true)
        try? FileManager.default.removeItem(at: folder)
        defer { try? FileManager.default.removeItem(at: folder) }
        let pasteboard = NSPasteboard(
            name: NSPasteboard.Name("io.github.gavin20080521.calc.test.\(getpid())"))
        LineView.pasteboard = pasteboard
        defer { pasteboard.releaseGlobally() }
        MenuPlace.show = { _, _, _ in }  // an open menu would wait for the user

        let test = SelfTestRun(folder: folder, pasteboard: pasteboard)
        // CTest runs every ninth of them in one process: in this order, all take about as long.
        let parts: [(name: String, run: () -> Void)] = [
            ("anything", test.anything), ("again", test.anythingElse), ("keypad", test.keypad),
            ("choosing", test.choosingFormulas), ("fits", test.fits), ("sliders", test.sliders),
            ("points", test.points), ("columns", test.columns), ("names", test.offeredNames),
            ("functions", test.functions), ("mouse", test.mouseInFormulas), ("graph", test.graph),
            ("hiding", test.hiding), ("distributions", test.distributions),
            ("statistics", test.statistics), ("lists", test.lists), ("angles", test.angles),
            ("integrals", test.integrals), ("saving", test.saving), ("exact", test.exact),
            ("layout", test.layout), ("list", test.choosingDistributions),
            ("chances", test.chances), ("tables", test.tables), ("undo", test.undo),
            ("data", test.tableData), ("messages", test.messages), ("equations", test.equations),
            ("changes", test.changes), ("rows", test.calmRows), ("buttons", test.curveButtons),
            ("complex", test.complexNumbers), ("systems", test.systems),
            ("formulas", test.formulas), ("derivatives", test.derivatives), ("keys", test.keys),
            ("matrices", test.matrices), ("copying", test.copying), ("printing", test.printing),
            ("axes", test.axes),
            ("sheets", test.severalSheets), ("app", test.app),
            ("help", test.help), ("quick", test.quickCalc),
        ]
        let known = Set(parts.map(\.name))
        var wanted = names.isEmpty ? known : Set(names)
        if names.count == 1, let share = share(names[0]) {
            wanted = Set(parts.indices.filter(share).map { parts[$0].name })
        }
        if wanted.isEmpty || !wanted.isSubset(of: known) {
            print("The parts are \(parts.map(\.name).joined(separator: " "))")
            return false
        }
        for part in parts where wanted.contains(part.name) { part.run() }
        print(
            test.failures == 0
                ? "All \(test.count) checks passed"
                : "\(test.failures) of \(test.count) checks FAILED")
        return test.failures == 0
    }

    /// "2/5" is the second, seventh… part: which numbers of parts these are.
    private static func share(_ text: String) -> ((Int) -> Bool)? {
        let numbers = text.split(separator: "/").compactMap { Int($0) }
        guard numbers.count == 2, numbers[1] > 0 else { return nil }
        return { $0 % numbers[1] == numbers[0] - 1 }
    }
}

@MainActor
final class SelfTestRun {
    let folder: URL
    let pasteboard: NSPasteboard
    private(set) var count = 0
    private(set) var failures = 0
    var sheets: Sheets!
    /// The sheet in the window
    var model: SheetModel! {
        get { small?.model ?? sheets?.current }
        set { sheets = Sheets(newValue, in: folder) }
    }
    /// It is the one of Quick Calc, until another window is shown.
    var small: QuickCalc? {
        didSet {
            guard let panel = small?.panel else { return }
            window = panel
            host = panel.contentView
        }
    }
    private(set) var window: NSWindow!
    private(set) var host: NSView!
    /// How many times Quick Calc asked for the large window
    var shown = 0
    /// What a random choice in a menu should have copied, but did not.
    var uncopied: String?

    init(folder: URL, pasteboard: NSPasteboard) {
        self.folder = folder
        self.pasteboard = pasteboard
    }

    func check(_ what: String, _ ok: Bool, _ detail: @autoclosure () -> String? = "") {
        count += 1
        if ok {
            print("ok    \(what)")
        } else {
            failures += 1
            print("FAIL  \(what): \(detail() ?? "(no such line)")")
        }
    }

    func open(_ texts: [String]?, width: CGFloat = 1180, height: CGFloat = 760) {
        show(
            SheetModel(storage: Storage(folder: folder), texts: texts), width: width,
            height: height)
    }

    private func show(_ sheet: SheetModel, width: CGFloat = 1180, height: CGFloat = 760) {
        show(Sheets(sheet, in: folder), width: width, height: height)
    }

    func show(_ all: Sheets, width: CGFloat = 1180, height: CGFloat = 760) {
        window?.close()
        sheets = all
        show(
            NSHostingView(rootView: MainView(sheets: sheets, dark: false)), width: width,
            height: height)
    }

    /// A window with this view, in place of the one before
    func show(_ view: NSView, width: CGFloat, height: CGFloat) {
        window?.close()
        small = nil
        window = NSWindow(
            contentRect: NSRect(x: 0, y: 0, width: width, height: height),
            styleMask: [.titled, .closable, .resizable, .fullSizeContentView], backing: .buffered,
            defer: false)
        window.isReleasedWhenClosed = false
        window.contentView = view
        host = view
        settle(0.5)
    }

    /// Lets the window work for `seconds`, and longer while a line still waits for the cursor: on a
    /// slow Mac, as on GitHub's, the first drawing of a row can take more than a tenth of a second,
    /// and the cursor moves only after it.
    func settle(_ seconds: Double = 0.1) {
        Offscreen.settle(host, seconds)
        let limit = Date().addingTimeInterval(5)
        while model.focusRequest != nil && Date() < limit { Offscreen.settle(host, 0.05) }
    }

    /// Waits until the graph is drawn and then left alone for a moment. SwiftUI draws it a little
    /// after a change, and on a busy Mac later than `settle()` waits: what is counted next would
    /// include that drawing.
    private func settleGraph() {
        let limit = Date().addingTimeInterval(5)
        var painted = -1
        while painted != GraphPainter.paintCount && Date() < limit {
            painted = GraphPainter.paintCount
            settle(0.3)
        }
    }

    var texts: [String] { model.entries.map(\.text) }
    /// The id of line i; 0, which no line has, if there is no line i.
    func id(_ i: Int) -> Int { model.entries[safe: i]?.id ?? 0 }
    /// The view with the cursor, as AppKit sees it, and its line.
    private var field: LineView? { window.firstResponder as? LineView }
    var cursorLine: Int? { field?.lineID }
    /// The view of line i.
    func field(_ i: Int) -> LineView? {
        Offscreen.views(LineView.self, in: host).first { $0.lineID == id(i) }
    }
    var editing: LineEditor.State { model.editor?.state ?? LineEditor.State() }
    var graphView: GraphEventView? {
        Offscreen.views(GraphEventView.self, in: host).first
    }

    /// A key, as the keyboard sends it to the field with the cursor.
    private func press(
        _ keyCode: UInt16, _ characters: String, modifiers: NSEvent.ModifierFlags = [],
        ignoring: String? = nil
    ) {
        guard
            let event = NSEvent.keyEvent(
                with: .keyDown, location: .zero, modifierFlags: modifiers,
                timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: window.windowNumber,
                context: nil, characters: characters,
                charactersIgnoringModifiers: ignoring ?? characters, isARepeat: false,
                keyCode: keyCode)
        else { return }
        window.firstResponder?.keyDown(with: event)
        settle()
    }

    func pressReturn() { press(36, "\r") }
    func pressUp() { press(126, "\u{F700}") }
    func pressDown() { press(125, "\u{F701}") }
    func pressBackspace() { press(51, "\u{7F}") }
    func pressEscape() { press(53, "\u{1B}") }
    func pressTab() { press(48, "\t") }
    func pressLeft(_ modifiers: NSEvent.ModifierFlags = []) {
        press(123, "\u{F702}", modifiers: modifiers)
    }
    func pressRight(_ modifiers: NSEvent.ModifierFlags = []) {
        press(124, "\u{F703}", modifiers: modifiers)
    }

    /// Types a text key by key.
    func type(_ text: String) {
        for key in text { insert(String(key)) }
        settle()
    }

    /// What the input method sends, at once.
    private func insert(_ text: String) {
        field?.insertText(text, replacementRange: NSRange(location: NSNotFound, length: 0))
    }

    func mouse(
        _ type: NSEvent.EventType, at point: CGPoint, in view: NSView, clicks: Int = 1
    ) -> NSEvent {
        NSEvent.mouseEvent(
            with: type, location: view.convert(point, to: nil), modifierFlags: [],
            timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: window.windowNumber,
            context: nil, eventNumber: 0, clickCount: clicks, pressure: 1)!
    }

    /// Puts the window where nobody sees it: SwiftUI takes clicks only in one that is shown.
    func showFarAway() {
        window.styleMask = [.borderless]
        window.setFrameOrigin(NSPoint(x: -20000, y: -20000))
        window.orderFrontRegardless()
        settle(0.3)
    }

    // MARK: The keys of the sheet

    func keys() {
        open(["a = 3", "f(x) = x^3 - a x"])
        check(
            "an empty line is added at the end", texts == ["a = 3", "f(x) = x^3 - a x", ""],
            "\(texts)")
        check(
            "the empty line gets the cursor", cursorLine == id(2),
            "\(String(describing: cursorLine))")
        check(
            "a curve gets the first color", model.entries[safe: 1]?.color == 0,
            "\(model.entries.map(\.color))")
        check(
            "lines are typed with Latin letters, whatever the input method",
            field?.inputContext?.allowedInputSourceLocales
                == [NSAllRomanInputSourcesLocaleIdentifier],
            String(describing: field?.inputContext?.allowedInputSourceLocales))

        type("g(x) = 2sin(x)")
        check(
            "typing calculates at once",
            model.lines[safe: 2]?.kind == .function
                && model.lines[safe: 2]?.hasCurve == true,
            String(describing: model.lines[safe: 2]?.kind))
        check(
            "a new curve gets a color of its own", model.entries[safe: 2]?.color == 1,
            "\(model.entries.map(\.color))")
        check(
            "there is again an empty line at the end", texts.count == 4 && texts[safe: 3] == "",
            "\(texts)")

        pressReturn()
        check(
            "Return goes to the empty line below", cursorLine == id(3) && texts.count == 4,
            "\(texts), cursor in \(String(describing: cursorLine))")

        type("y = m x + b")
        let yID = id(3)
        check(
            "names without a value make the line unfinished",
            model.lines[safe: 3]?.kind == .unfinished
                && model.lines[safe: 3]?.missing == ["m", "b"],
            String(describing: model.lines[safe: 3]?.kind) + " "
                + "\(model.lines[safe: 3]?.missing ?? [])")
        check("its message waits while the line is typed", model.typingID == yID)
        settle(1.0)
        check("and shows after a pause", model.typingID == nil)

        // What the Add a slider buttons do:
        model.define(model.lines[safe: 3]?.missing ?? [], before: yID)
        settle()
        check(
            "Add a slider puts m = 1 and b = 1 above the line",
            texts[safe: 3] == "m = 1" && texts[safe: 4] == "b = 1"
                && model.lines[safe: 5]?.kind == .curve, "\(texts)")

        pressUp()
        check("↑ goes to the line above", cursorLine == id(4), "\(String(describing: cursorLine))")
        pressDown()
        check("↓ goes to the line below", cursorLine == yID, "\(String(describing: cursorLine))")

        for _ in 0..<2 { pressLeft() }  // y = mx| + b, and mx is m times x
        pressReturn()
        check(
            "Return in a line splits it",
            texts[safe: 5] == "y=m x" && texts[safe: 6] == "+b" && cursorLine == id(6)
                && editing.caret == 0, "\(texts)")
        pressBackspace()
        check(
            "Backspace at the start joins it to the line above",
            texts[safe: 5] == "y=m x+b" && texts.count == 7 && cursorLine == yID
                && editing.caret == 4, "\(texts), cursor at \(editing.caret)")
        model.undo()
        settle()
        check(
            "Undo splits it again",
            texts[safe: 5] == "y=m x" && texts[safe: 6] == "+b" && cursorLine == id(6)
                && editing.caret == 0, "\(texts)")
        model.redo()
        settle()
        check(
            "Redo joins it again",
            texts[safe: 5] == "y=m x+b" && texts.count == 7 && cursorLine == yID
                && editing.caret == 4, "\(texts)")

        model.requestFocus(yID, caret: .start)
        settle()
        pressReturn()
        check(
            "Return at the start of a line puts an empty line above",
            texts[safe: 5] == "" && texts[safe: 6] == "y=m x+b" && cursorLine == yID, "\(texts)")
        pressUp()
        pressBackspace()
        check(
            "Backspace in an empty line deletes it",
            texts[safe: 5] == "y=m x+b" && cursorLine == id(4), "\(texts)")
        press(125, "\u{F701}", modifiers: .command)
        check("⌘↓ goes to the last line", cursorLine == id(texts.count - 1))

        // Keys that come before the window has moved the cursor:
        let new = texts.count - 1
        for key in "12" { insert(String(key)) }
        field?.doCommand(by: #selector(NSResponder.insertNewline(_:)))
        for key in "34" { insert(String(key)) }
        settle()
        check(
            "keys typed fast after Return are in the new line",
            Array(texts.suffix(3)) == ["12", "34", ""] && cursorLine == id(new + 1)
                && editing.isAtEnd, "\(texts)")
        model.undo()
        model.undo()
        model.undo()
        settle()

        model.requestFocus(id(model.entries.count - 1), caret: .end)
        settle()
        pasteboard.clearContents()
        pasteboard.setString("p = 2\nq = 3\np q\n", forType: .string)
        field?.paste(nil)
        settle()
        check(
            "pasting three lines makes three lines",
            Array(texts.suffix(4)) == ["p = 2", "q = 3", "p q", ""] && editing.isAtEnd
                && cursorLine == id(texts.count - 2), "\(texts)")
        check(
            "and calculates them", model.lines[safe: texts.count - 2]?.resultText == "6",
            model.lines[safe: texts.count - 2]?.resultText)
        model.undo()
        settle()
        check("one Undo takes the pasted lines away", !texts.contains("p q"), "\(texts)")

        pressEscape()
        check(
            "Esc leaves the line",
            model.focusedID == nil && cursorLine == nil && model.editor == nil)
        blankLine()
    }

    /// The line at the end is blank: it shows no example of what to type.
    private func blankLine() {
        open(["a = 3", "2 + 3"])
        guard let field, field.lineID == id(2) else {
            check("the empty line has the cursor", false)
            return
        }
        let line = field.convert(field.bounds, to: host)
        let behindCursor = line.divided(atDistance: 8, from: .minXEdge).remainder
        check("an empty line with the cursor is blank", isBlank(behindCursor))
        check(
            "VoiceOver finds it by its name, and reads no example",
            field.accessibilityLabel() == "Line"
                && (field.accessibilityPlaceholderValue() ?? "").isEmpty,
            field.accessibilityPlaceholderValue())
        pressEscape()
        check("without the cursor it is blank too", cursorLine == nil && isBlank(line))
        model.requestFocus(id(2), caret: .end)
        settle()
        type("7*8")
        check(
            "and what is typed there is seen",
            texts == ["a = 3", "2 + 3", "7*8", ""] && !isBlank(behindCursor), "\(texts)")
    }

    /// True if nothing is drawn in a part of the window: all of it has the same color.
    private func isBlank(_ part: CGRect) -> Bool {
        guard let picture = host.bitmapImageRepForCachingDisplay(in: part) else { return false }
        host.cacheDisplay(in: part, to: picture)
        guard let first = picture.bitmapData else { return false }
        let size = picture.bitsPerPixel / 8
        return (0..<picture.pixelsHigh).allSatisfy { y in
            let row = first + y * picture.bytesPerRow
            return (0..<picture.pixelsWide).allSatisfy { memcmp(row + $0 * size, first, size) == 0 }
        }
    }

    // MARK: Typing in a formula (step 21)

    func formulas() {
        open(["(x+1)/(x-2)", "2 + 3", ""])
        let first = field
        type("1/2x+3")
        check(
            "after 1/2, x is beside the fraction, and + is behind it",
            texts[safe: 2] == "1/2 x+3" && editing.row.items.count == 4
                && editing.row.items[safe: 0]?.kind == .fraction, "\(texts)")
        check(
            "what is seen while it is typed is what is calculated",
            model.lines[safe: 2].map { withoutSpaces($0.typed) == withoutSpaces(editing.row) }
                ?? false)
        for _ in 0..<6 { pressBackspace() }
        type("4*5")
        check(
            "when the result comes, the cursor stays",
            model.lines[safe: 2]?.resultText == "20" && field === first && field != nil,
            model.lines[safe: 2]?.resultText)
        model.perform(CalcEditorSelectAll)
        pressBackspace()

        type("int0")
        pressTab()
        type("1")
        pressTab()
        type("x^2")
        check(
            "Tab goes through the boxes of ∫",
            model.lines[safe: 2]?.resultText == "1/3 ≈ 0.3333333333"
                && editing.row.items.first?.rows.count == 3, "\(texts)")
        let widths = ["∫(x,0,1)r", "∫(x,0,1)", "r"].map { text in
            FormulaLayout.box(
                LineEditor(id: 0, text: text).state.row, size: RowView.mathSize,
                style: FormulaStyle(Theme(dark: false))
            ).width
        }
        check(
            "what is behind an integral does not look like a part of its dx",
            widths[0] > widths[1] + widths[2] + 4, "\(widths)")
        pressReturn()
        check(
            "Return in an exponent only goes on to a new line",
            texts.count == 4 && texts[safe: 3] == "" && cursorLine == id(3), "\(texts)")

        type("sqrt(4")
        check(
            "without the ) there is a value already, and the ) is gray",
            model.lines[safe: 3]?.resultText == "2"
                && editing.row.items.first?.rows.first?.items.first?.open == true)
        pressUp()
        check(
            "when the cursor leaves, the ) is there",
            texts[safe: 3] == "sqrt(4)" && cursorLine == id(2), "\(texts)")
        check(
            "as wide as before", field(3)?.content.row.items.first?.rows.first?.items.count == 1)

        // ↑ and ↓ in a fraction, and between lines
        model.requestFocus(id(0), caret: .end)
        settle()
        pressLeft()
        let below = editing.caret
        pressUp()
        check(
            "↑ goes from the denominator to the numerator",
            cursorLine == id(0) && editing.caret < below && editing.caret > 0,
            "\(below) → \(editing.caret)")
        pressDown()
        check("↓ goes back to the same x", editing.caret == below, "\(editing.caret)")
        pressDown()
        check("and from there to the next line", cursorLine == id(1))

        // The ^ of a keyboard on which it waits for the next letter
        model.requestFocus(id(model.entries.count - 1), caret: .end)
        settle()
        let last = model.entries.count - 1
        type("2")
        field?.setMarkedText(
            "^", selectedRange: NSRange(location: 1, length: 0),
            replacementRange: NSRange(location: NSNotFound, length: 0))
        settle()
        check("an accent waits for its letter", texts[safe: last] == "2")
        insert("â")
        settle()
        check("â is a power of a", texts[safe: last] == "2^a", texts[safe: last])

        // Undo puts the cursor where the change was.
        model.requestFocus(id(0), caret: .place(2))
        settle()
        type("5")
        let changed = texts[safe: 0]
        model.requestFocus(id(1), caret: .end)
        settle()
        model.undo()
        settle()
        check(
            "Undo goes back to the change",
            changed != "(x+1)/(x-2)" && texts[safe: 0] == "(x+1)/(x-2)" && cursorLine == id(0)
                && editing.caret == 2, "\(texts), cursor at \(editing.caret)")

        // A line that is wider than the sheet
        model.requestFocus(id(last), caret: .end)
        settle()
        type("+" + Array(repeating: "12345", count: 20).joined(separator: "+"))
        let seen = field?.bounds.insetBy(dx: -1, dy: 0) ?? .zero
        field?.display()
        check(
            "in a wide line, the cursor stays in sight",
            field?.caretRect.map { seen.minX <= $0.minX && $0.maxX <= seen.maxX } ?? false,
            "\(String(describing: field?.caretRect)) in \(seen)")
        field?.doCommand(by: #selector(NSResponder.moveToLeftEndOfLine(_:)))
        settle()
        field?.display()
        check(
            "also at its start", field?.caretRect.map { seen.minX <= $0.minX } ?? false,
            "\(String(describing: field?.caretRect))")
        let edges: [(start: Selector, end: Selector)] = [  // ⌘← and ⌘→, ⌃A and ⌃E, and by name
            (
                #selector(NSResponder.moveToLeftEndOfLine(_:)),
                #selector(NSResponder.moveToRightEndOfLine(_:))
            ),
            (
                #selector(NSResponder.moveToBeginningOfParagraph(_:)),
                #selector(NSResponder.moveToEndOfParagraph(_:))
            ),
            (
                #selector(NSResponder.moveToBeginningOfLine(_:)),
                #selector(NSResponder.moveToEndOfLine(_:))
            ),
        ]
        for (start, end) in edges {
            field?.doCommand(by: end)
            let atEnd = editing.isAtEnd
            field?.doCommand(by: start)
            check("\(end) and \(start)", atEnd && editing.caret == 0, "at \(editing.caret)")
        }

        check(
            "other programs see a text field with the text of the line",
            field(0)?.accessibilityRole() == .textField
                && field(0)?.accessibilityValue() as? String == "(x+1)/(x-2)")
        pressEscape()
    }

    /// Where line i starts, from the bottom of the window.
    func top(_ i: Int) -> CGFloat {
        field(i).map { $0.convert($0.bounds, to: nil).maxY } ?? 0
    }

    /// While one types, the lines below stay where they are.
    func calmRows() {
        open(["f(x) = x^2", "a = 3", "y = x", ""])
        model.requestFocus(id(0), caret: .end)
        settle(0.3)
        let below = top(1)
        type("+")
        check("a curve that is not finished", model.lines[safe: 0]?.hasCurve == false)
        check("does not move the line below", top(1) == below, "\(below) → \(top(1))")
        type("1")
        check("nor when it is complete again", top(1) == below, "\(below) → \(top(1))")
        settle(1)
        check("nor after a pause", top(1) == below, "\(below) → \(top(1))")

        model.requestFocus(id(1), caret: .end)
        settle(0.3)
        let third = top(2)
        pressBackspace()
        check("a line without its number", model.lines[safe: 1]?.adjustable == false)
        check("keeps the place of its slider", top(2) == third, "\(third) → \(top(2))")
        settle(1)
        check("until there is a pause", top(2) > third + 10, "\(third) → \(top(2))")
        type("5")
        check("and the slider comes back after one, too", top(2) > third + 10)
        settle(1)
        check("where it was", top(2) == third, "\(third) → \(top(2))")
        pressEscape()

        let heights = ["x", "v0", "θ1", "x^2", "x^(-1)", "sqrt(x)", "(x)", "|x|"].map { text in
            let box = FormulaLayout.box(
                LineEditor(id: 0, text: text).state.row, size: RowView.mathSize,
                style: FormulaStyle(Theme(dark: false)))
            return LineView.height(box, ascent: box.ascent, width: 300)
        }
        check(
            "an index, an exponent, a root or bars make no line higher", Set(heights).count == 1,
            "\(heights)")
    }

    /// What a line says that has no result, the part of it that is red, and the button beside it.
    func messages() {
        open(["f(x) = x^2", "5/(2 - 2)", "1,000 + 5", "y = x/0", "7", ""])
        window.makeFirstResponder(nil)
        showFarAway()
        check(
            "a window that is shown leaves it to the sheet where the cursor is", cursorLine == nil,
            "\(String(describing: cursorLine))")
        model.requestFocus(id(4), caret: .end)
        settle(0.3)
        check(
            "what is wrong in a line is red, and nothing else",
            model.lines[safe: 1]?.problem.bytes == 3..<8 && isRed(1) && isRed(2) && isRed(3)
                && !isRed(0) && !isRed(4))
        check(
            "a curve without any value says why, and is still a curve",
            model.lines[safe: 3]?.message == "Division by zero"
                && model.lines[safe: 3]?.hasCurve == true && model.entries[safe: 3]?.color == 1,
            "\(model.entries.map(\.color))")

        // What is missing is most likely typed next.
        let below = top(5)
        type("+")
        settle(1)
        check(
            "a line that is not finished says nothing while the cursor is in it",
            model.lines[safe: 4]?.problem.canWait == true && model.typingID == nil
                && top(5) == below, "\(below) → \(top(5))")
        pressDown()
        settle(0.3)
        let after = top(5)
        check("without the cursor, it says what is missing", after < below - 10, "\(after)")
        pressUp()
        settle(0.3)
        check(
            "and it still does when the cursor comes back", cursorLine == id(4) && top(5) == after,
            "\(after) → \(top(5))")
        type("3")
        settle(1)
        check("until it is finished", top(5) == below, "\(below) → \(top(5))")

        model.requestFocus(id(1), caret: .end)
        settle(0.3)
        let height = top(2)
        type("+")
        check(
            "while one types, nothing is red, and the room of the message stays",
            !isRed(1) && top(2) == height, "\(height) → \(top(2))")
        type("1")
        settle(1)
        check("after a pause it is back", isRed(1) && top(2) == height)

        // A click on "Write 1000", beside the message
        let line = field(2).map { $0.convert($0.bounds, to: host) } ?? .zero
        let next = field(3).map { $0.convert($0.bounds, to: host) } ?? .zero
        let message = NSAttributedString(
            string: model.lines[safe: 2]?.message ?? "",
            attributes: [.font: NSFont.systemFont(ofSize: 12)])
        let point = CGPoint(
            x: line.minX + message.size().width + 28, y: (line.maxY + next.minY) / 2)
        window.sendEvent(mouse(.leftMouseDown, at: point, in: host))
        window.sendEvent(mouse(.leftMouseUp, at: point, in: host))
        settle(0.3)
        check(
            "a click on Write 1000 puts 1,000 right",
            texts[safe: 2] == "1000 + 5" && model.lines[safe: 2]?.resultText == "1005" && !isRed(2),
            "\(texts), clicked at \(point)")
        check("which is one step to undo", model.undoName == "Correction", model.undoName)
        model.undo()
        settle(0.3)
        check("and Undo brings it back", texts[safe: 2] == "1,000 + 5" && isRed(2), "\(texts)")
        pressEscape()
    }

    /// True if a part of line i is red.
    private func isRed(_ i: Int) -> Bool {
        guard let line = field(i),
            case let part = line.convert(line.bounds, to: host).intersection(host.bounds),
            let picture = host.bitmapImageRepForCachingDisplay(in: part)
        else { return false }
        host.cacheDisplay(in: part, to: picture)
        return (0..<picture.pixelsHigh).contains { y in
            (0..<picture.pixelsWide).contains { x in
                guard let color = picture.colorAt(x: x, y: y)?.usingColorSpace(.sRGB) else {
                    return false
                }
                return color.redComponent > color.greenComponent + 0.3
                    && color.redComponent > color.blueComponent + 0.3
            }
        }
    }

    /// The text can have a space that nobody typed, as in 1/2 x, which is not seen.
    private func withoutSpaces(_ row: TypedRow) -> TypedRow {
        var row = row
        for i in row.items.indices {
            row.items[i].space = false
            row.items[i].rows = row.items[i].rows.map(withoutSpaces)
        }
        return row
    }

    func mouseInFormulas() {
        open(["(x+1)/(x-2)", "radius = 3", "2 radius^2 + 1/4", ""])
        guard let line = field(0), let words = field(2) else {
            check("each line has a view", false)
            return
        }
        /// The middle of the cursor at a place, in the window.
        func point(_ view: LineView, _ place: Int) -> CGPoint {
            let rect = view.rect(of: place) ?? .zero
            return CGPoint(x: rect.midX, y: rect.midY)
        }
        func click(_ view: LineView, _ point: CGPoint, clicks: Int = 1) {
            view.mouseDown(with: mouse(.leftMouseDown, at: point, in: view, clicks: clicks))
            view.mouseUp(with: mouse(.leftMouseUp, at: point, in: view, clicks: clicks))
            settle()
        }
        let places = line.content.box.stops.map(\.place)
        let before = places.map { line.convert(point(line, $0), to: nil) }
        // The denominator is x − 2: places 5, 6, 7 and 8 (behind the 2).
        click(line, point(line, 7))
        check(
            "a click puts the cursor where it is in the formula",
            cursorLine == id(0) && editing.caret == 7, "\(editing.caret)")
        check(
            "and nothing moves",
            places.map { line.convert(point(line, $0), to: nil) } == before
                && field(0) === line)
        type("3")
        check("what is typed goes there", texts[safe: 0] == "(x+1)/(x-32)", texts[safe: 0])
        model.undo()
        settle()

        var corner = point(line, 8)
        corner.x += 200
        click(line, corner)
        check(
            "a click on the right of the line goes to its end", editing.isAtEnd,
            "\(editing.caret)")

        line.mouseDown(with: mouse(.leftMouseDown, at: point(line, 1), in: line))
        line.mouseDragged(with: mouse(.leftMouseDragged, at: point(line, 4), in: line))
        line.mouseUp(with: mouse(.leftMouseUp, at: point(line, 4), in: line))
        settle()
        check(
            "dragging selects", editing.selectedText == "x+1", editing.selectedText)
        line.copy(nil)
        check(
            "and ⌘C copies what can be typed", pasteboard.string(forType: .string) == "x+1",
            pasteboard.string(forType: .string))

        // 2 radius: the r is behind place 1.
        let letter = point(words, 3)
        click(words, letter, clicks: 2)
        check(
            "a double click selects a name", editing.selectedText == "radius",
            editing.selectedText)
        words.cut(nil)
        settle()
        check(
            "⌘X cuts it", texts[safe: 2] == "2^2 + 1/4", texts[safe: 2])
        words.paste(nil)
        settle()
        check(
            "and ⌘V puts it back", texts[safe: 2] == "2radius^2 + 1/4", texts[safe: 2])
        click(words, letter, clicks: 3)
        check("three clicks select the line", editing.selectedText == texts[safe: 2])

        // Through the window, as the mouse does it: the row around the line sees the click, too. A
        // window only takes clicks while it is open, so it is far outside of the screen.
        showFarAway()
        defer { window.orderOut(nil) }
        func clickInWindow(_ view: NSView, _ point: CGPoint) {
            window.sendEvent(mouse(.leftMouseDown, at: point, in: view))
            window.sendEvent(mouse(.leftMouseUp, at: point, in: view))
            settle(0.3)
        }
        clickInWindow(line, point(line, 7))
        check(
            "a click in another line puts the cursor where it is",
            cursorLine == id(0) && editing.caret == 7,
            "line \(String(describing: cursorLine)), place \(editing.caret)")
        clickInWindow(host, CGPoint(x: 16, y: words.convert(point(words, 1), to: host).y))
        check(
            "a click beside a line puts it at the end of the line",
            cursorLine == id(2) && editing.isAtEnd,
            "line \(String(describing: cursorLine)), place \(editing.caret)")
        let last = field(3).map { $0.convert($0.bounds, to: host).maxY } ?? 0
        clickInWindow(host, CGPoint(x: 200, y: last + 80))
        check(
            "a click under all lines puts it in the last one", cursorLine == id(3),
            "line \(String(describing: cursorLine))")
        pressEscape()
    }

    // MARK: Functions in functions, and angles

    func functions() {
        open(["f(x) = x^2", "g(x) = 2x + 1", ""])
        type("f(g(x))")
        check(
            "f(g(x)) is a curve",
            model.lines[safe: 2]?.hasCurve == true && model.sheet.value(2, at: 1) == 9,
            "\(model.sheet.value(2, at: 1))")
        pressReturn()
        type("g(f(3))")
        check(
            "g(f(3)) is a number", model.lines[safe: 3]?.resultText == "19",
            model.lines[safe: 3]?.resultText)
        let before = texts
        model.addDerivative(of: id(2))
        settle()
        check(
            "⌘D on f(g(x)) adds (f(g(x)))', by the chain rule",
            texts[safe: 2] == "f(g(x))" && texts[safe: 3] == "(f(g(x)))'"
                && model.lines[safe: 3]?.resultText == "f'(g(x)) g'(x)"
                && model.sheet.value(3, at: 1) == 12,
            "\(texts), \(model.lines[safe: 3]?.resultText ?? "")")
        model.undo()
        settle()
        check("one Undo takes it back", texts == before, "\(texts)")

        open(["sin(30°)", "sin(30)", "asin(1/2)", "f(x) = sin(x)", "f(90)", "f'(0)", ""])
        func results() -> [String] { model.lines.dropLast().map(\.resultText) }
        let radians = results()
        type("2cos(60")
        let caret = editing.caret
        model.setDegrees(true)
        settle()
        check(
            "in degrees, all lines are calculated again",
            Array(results().prefix(3)) == ["1/2 = 0.5", "1/2 = 0.5", "30"]
                && model.lines[safe: 4]?.resultText == "1"
                && model.lines[safe: 5]?.resultText.hasPrefix("π/180") == true,
            "\(results())")
        check(
            "while the cursor stays where it is", cursorLine == id(6) && editing.caret == caret,
            "line \(String(describing: cursorLine)), place \(editing.caret)")
        check(
            "and the line under it changes, too", model.lines[safe: 6]?.resultText == "1",
            model.lines[safe: 6]?.resultText)
        type("°")
        check(
            "in degrees, 60° is 60", model.lines[safe: 6]?.resultText == "1",
            model.lines[safe: 6]?.resultText)
        model.setDegrees(false)
        settle()
        check(
            "in radians, 60° is π/3", model.lines[safe: 6]?.resultText == "1",
            model.lines[safe: 6]?.resultText)
        check(
            "and the other lines are what they were", Array(results().prefix(6)) == radians,
            "\(results())")
        pressEscape()
    }

    // MARK: The names that are offered

    /// The list, and * is before the name that was chosen: "radius 3.7, *ratio x/2".
    private var offered: String {
        guard let names = model.names else { return "none" }
        return names.items.enumerated().map { i, item in
            (i == names.selection ? "*" : "") + "\(item.name) \(item.detail)"
        }.joined(separator: ", ")
    }

    /// Clicks name `k` of the list, where it is seen.
    private func clickName(_ k: Int) {
        guard let names = model.names, let x = names.x, let line = field else { return }
        let field = line.convert(line.bounds, to: nil)
        // From the top of the list to the middle of the row
        let down = (NameListView.height(k) + NameListView.height(k + 1)) / 2
        let y =
            names.isAbove
            ? field.maxY + 3 + NameListView.height(names.items.count) - down
            : field.minY - 3 - down
        for type in [NSEvent.EventType.leftMouseDown, .leftMouseUp] {
            window.sendEvent(
                NSEvent.mouseEvent(
                    with: type, location: CGPoint(x: field.minX + x + 30, y: y), modifierFlags: [],
                    timestamp: ProcessInfo.processInfo.systemUptime,
                    windowNumber: window.windowNumber, context: nil, eventNumber: 0, clickCount: 1,
                    pressure: 1)!)
        }
        settle(0.3)
    }

    func offeredNames() {
        open(["radius = 3.7", "ratio(x) = x/2", "", "k = 1", "Rate = -1/4", ""])
        model.requestFocus(id(2), caret: .end)
        settle(0.3)
        let all = "radius 3.7, ratio x/2, Rate -0.25"
        let below = top(3)
        type("2r")
        check("one letter offers no names", model.names == nil, offered)
        type("a")
        check("two letters offer those that begin with them", offered == all, offered)
        settle(1)
        check(
            "the lines below stay where they are, also after a pause",
            model.typingID == nil && top(3) == below, "\(below) → \(top(3))")
        pressTab()
        check(
            "Tab types the first one",
            texts[safe: 2] == "2radius" && editing.isAtEnd && model.names == nil
                && cursorLine == id(2) && model.lines[safe: 2]?.resultText == "7.4",
            "\(texts), \(offered)")
        model.undo()
        settle()
        check(
            "which is one step to undo", texts[safe: 2] == "2ra" && model.names == nil,
            "\(texts), \(offered)")

        type("t")
        check("the next letter offers fewer", offered == "ratio x/2, Rate -0.25", offered)
        pressBackspace()
        check("and ⌫ more", offered == all, offered)
        for _ in 0..<4 { pressDown() }
        check(
            "↓ chooses another one, down to the last",
            offered == "radius 3.7, ratio x/2, *Rate -0.25" && cursorLine == id(2), offered)
        pressUp()
        check("and ↑ the one above", offered == "radius 3.7, *ratio x/2, Rate -0.25", offered)
        pressReturn()
        type("4")
        check(
            "Return then types it, with the cursor in its parentheses",
            texts[safe: 2] == "2ratio(4)" && texts.count == 6 && cursorLine == id(2)
                && model.lines[safe: 2]?.resultText == "4", "\(texts)")

        pressEscape()
        model.requestFocus(id(5), caret: .end)
        settle()
        type("ra")
        pressReturn()
        check(
            "without a choice Return makes a new line",
            texts.suffix(2) == ["ra", ""] && cursorLine == id(6) && model.names == nil,
            "\(texts), \(offered)")

        type("ra")
        settle(1)
        let next = top(7)
        pressEscape()
        settle(0.3)
        check("Esc closes only the list", model.names == nil && cursorLine == id(6), offered)
        check(
            "and what the letters lack is said then", top(7) < next - 15, "\(next) → \(top(7))")
        type("d")
        check("for as long as one types this name", model.names == nil, offered)
        type("+ra")
        check("the next one has a list again", offered == all, offered)
        pressLeft()
        check("← closes it", model.names == nil && editing.caret == 5, offered)
        pressEscape()
        check("without a list Esc leaves the line", cursorLine == nil)
        model.requestFocus(id(6), caret: .end)
        settle()
        type(" ra")
        pressUp()
        check(
            "↑ goes to the line above if none was chosen",
            cursorLine == id(5) && model.names == nil, offered)

        typeOtherNames()
        clickNames()
    }

    private func typeOtherNames() {
        open(["radius = 3.7", ""])
        for (keys, text) in [
            ("sin(30de", "sin(30°)"), ("sq", "sqrt()"), ("x^ra", "x^radius"), ("2/ra", "2/radius"),
        ] {
            model.requestFocus(id(1), caret: .end)
            settle()
            type(keys)
            pressTab()
            check("\(keys) and Tab", texts[safe: 1] == text, texts[safe: 1])
            field?.selectAll(nil)
            check("a selection has no list", model.names == nil, offered)
            pressBackspace()
        }
        type("ra")
        field?.selectAll(nil)
        check("selecting closes the list", model.names == nil, offered)
    }

    /// With the mouse: SwiftUI takes clicks only in a window that is shown.
    private func clickNames() {
        open(["radius = 3.7", ""])
        showFarAway()
        model.requestFocus(id(1), caret: .end)
        settle(0.3)
        type("ra+1")
        pressLeft()
        pressLeft()
        pressBackspace()
        type("a")
        clickName(0)
        check(
            "a name is clicked in the empty part under the last line, and not that part",
            texts[safe: 1] == "radius+1" && editing.caret == 6, "\(texts), \(editing.caret)")

        open(["radius = 3.7", "ratio(x) = x/2", "", "Rate = 1/3", "k = 1", "m = 2", ""])
        showFarAway()
        defer { window.orderOut(nil) }
        model.requestFocus(id(2), caret: .end)
        settle(0.3)
        type("1+ra")
        clickName(1)
        check(
            "a click on a name types it",
            texts[safe: 2] == "1+ratio()" && cursorLine == id(2) && model.names == nil, "\(texts)")
        type("6")
        check(
            "and one can type on", model.lines[safe: 2]?.resultText == "4",
            model.lines[safe: 2]?.resultText)

        window.setContentSize(NSSize(width: 900, height: 420))
        settle(0.3)
        model.requestFocus(id(6), caret: .end)
        settle(0.3)
        type("ra")
        check("without room below, the list is above the line", model.names?.isAbove == true)
        clickName(0)
        check("where it can be clicked too", texts[safe: 6] == "radius", "\(texts)")
        type("+ra")
        if let field {
            let point = CGPoint(x: 2, y: field.bounds.midY)
            field.mouseDown(with: mouse(.leftMouseDown, at: point, in: field))
            field.mouseUp(with: mouse(.leftMouseUp, at: point, in: field))
            settle()
        }
        check(
            "a click elsewhere in the line closes it", model.names == nil && editing.isAtStart,
            offered)
    }

    // MARK: Undo

    func undo() {
        undoTyping()
        undoRandomWork()
    }

    /// A number, a name and any other sign are one step each, however fast they are typed.
    private func undoTyping() {
        /// What is seen after each of so many times Undo or Redo: the line with the cursor, which
        /// is |. In a fraction and so on, the number of its place follows the text.
        func seen(_ times: Int, _ step: () -> Void) -> [String] {
            (0..<times).map { _ in
                step()
                guard let editor = model.editor else { return "no cursor" }
                return editor.split().map { $0.before + "|" + $0.behind }
                    ?? "\(editor.state.text) \(editor.state.caret)"
            }
        }
        /// Undo up to the start, where the first line is empty.
        func checkUndo(_ what: String, _ expected: [String]) {
            let undone = seen(expected.count, model.undo)
            check(what, undone == expected && model.undoName == nil, "\(undone)")
            while model.undoName != nil { model.undo() }
        }
        open(["", "a = 3", "radius = 3.7"])
        model.requestFocus(id(0), caret: .end)
        settle()

        type("12.5+radius")
        let undone = seen(3, model.undo)
        check(
            "Undo takes back a number, a name or another sign, however fast they are typed",
            undone == ["12.5+|", "12.5|", "|"] && model.undoName == nil, "\(undone)")
        let redone = seen(3, model.redo)
        check(
            "Redo brings them again one by one",
            redone == ["12.5|", "12.5+|", "12.5+radius|"] && model.redoName == nil, "\(redone)")
        checkUndo("and Undo takes them back again", ["12.5+|", "12.5|", "|"])

        type("1/2+3")
        checkUndo(
            "in a fraction, the cursor goes back into it",
            ["1/2+|", "1/2 4", "1/() 3", "1|", "|"])

        type("(1/2+3")
        _ = seen(2, model.undo)
        type("-x^2+1")
        _ = seen(2, model.undo)
        type("-3")
        check(
            "what is typed after Undo goes where it went before",
            texts[safe: 0] == "(1/2-x^2-3)", "\(texts)")
        while model.undoName != nil { model.undo() }

        type("12")
        settle(1.6)
        type("5")
        checkUndo("a number stays one step after a pause", ["|"])

        type("12+radius")
        for _ in 0..<8 { field?.doCommand(by: #selector(NSResponder.deleteBackward(_:))) }
        check("⌫ deletes sign by sign", texts[safe: 0] == "1", "\(texts)")
        checkUndo(
            "what was deleted comes back in the same steps",
            ["12|", "12+|", "12+radius|", "12+|", "12|", "|"])

        type("123")
        if let line = field(0), let place = line.rect(of: 2) {
            let point = CGPoint(x: place.midX, y: place.midY)
            line.mouseDown(with: mouse(.leftMouseDown, at: point, in: line))
            line.mouseUp(with: mouse(.leftMouseUp, at: point, in: line))
            settle()
        }
        type("4")
        checkUndo("a click ends a step", ["12|3", "|"])

        type("12")
        pressReturn()
        type("3")
        pressUp()
        type("4")
        checkUndo("and so does another line", ["12|", "|", "12|", "|"])

        type("1")
        model.slideStarted(id(1))
        model.slide(id(1), to: 5)
        model.slideEnded(id(1))
        type("2")
        model.undo()
        check(
            "a slider that moves in between is a step of its own",
            texts[safe: 0] == "1" && texts[safe: 1] == "a = 5", "\(texts)")
        checkUndo("which is undone after what was typed then", ["1|", "|"])

        insert("sin(2")
        settle()
        checkUndo("signs that come at once are undone one by one", ["sin() 4", "sin|", "|"])
        pressEscape()

        let sheet = SheetModel(storage: nil, texts: [""])
        for _ in 0..<150 { sheet.type(["1", "+"]) }
        var steps = 0
        while sheet.undoName != nil {
            sheet.undo()
            steps += 1
        }
        check(
            "Undo reaches back over hundreds of signs",
            steps == 300 && sheet.entries.map(\.text) == [""], "\(steps)")
    }

    /// Random work on a sheet. Then Undo must go back through what the sheet was, up to its start,
    /// and Redo the same way forward. This only needs the model, not the window.
    private func undoRandomWork() {
        let sheet = SheetModel(storage: nil, texts: ["a = 1"])
        sheet.define(["b"], before: sheet.entries[0].id)
        sheet.undo()
        let redo = sheet.redoName
        sheet.define(["c"], before: sheet.entries[0].id)
        check(
            "after another change there is nothing to redo",
            redo == "Add Slider" && sheet.redoName == nil && sheet.undoName == "Add Slider",
            "\(sheet.undoName ?? "none"), \(sheet.redoName ?? "none")")

        struct Random: RandomNumberGenerator {  // the same numbers each time
            var state: UInt64
            mutating func next() -> UInt64 {
                state &+= 0x9E37_79B9_7F4A_7C15
                var z = state
                z = (z ^ (z >> 30)) &* 0xBF58_476D_1CE4_E5B9
                z = (z ^ (z >> 27)) &* 0x94D0_49BB_1331_11EB
                return z ^ (z >> 31)
            }
        }
        var wrong: [String] = []
        var steps = 0
        for seed: UInt64 in 1...60 {
            var random = Random(state: seed)
            let model = SheetModel(
                storage: nil,
                texts: [
                    ["f(x) = x^2 - 2", "a = 3", "y = a x + 1"], [""],
                    ["∫(x^2, 0, 1)", "b = 2", "sqrt(x+1)/2"],
                ].randomElement(using: &random)!)
            var history = [model.entries]
            var stops: [[SheetModel.Entry]] = []  // where Undo must stop, whatever is typed around
            for _ in 0..<Int.random(in: 10...50, using: &random) {
                let isStep = work(on: model, &random)
                if model.entries != history.last {
                    if isStep { stops.append(history.last ?? []) }
                    history.append(model.entries)
                }
                if let editor = model.editor, editor.state.text != model.text(of: editor.id) {
                    wrong.append("sheet \(seed): the line with the cursor is not what is seen")
                }
            }
            var back = [model.entries]
            var place = history.count - 1
            while model.undoName != nil && back.count < 1000 {
                model.undo()
                back.append(model.entries)
                guard let there = history[...place].lastIndex(of: model.entries) else {
                    wrong.append("sheet \(seed): Undo gives \(model.entries.map(\.text))")
                    break
                }
                place = there
            }
            if model.entries != history[0] {
                wrong.append("sheet \(seed): Undo ends at \(model.entries.map(\.text))")
            }
            if let missed = stops.first(where: { !back.contains($0) }) {
                wrong.append("sheet \(seed): Undo goes past \(missed.map(\.text))")
            }
            for expected in back.dropLast().reversed() {
                model.redo()
                if model.entries != expected {
                    wrong.append("sheet \(seed): Redo gives \(model.entries.map(\.text))")
                    break
                }
            }
            if model.redoName != nil { wrong.append("sheet \(seed): there is more to redo") }
            steps += back.count - 1
        }
        check(
            "Undo goes back the way the sheet came, and Redo forward again", wrong.isEmpty,
            wrong.first)
        check("in several hundred steps", steps > 300, "\(steps)")
    }

    /// One of the things that people do with a sheet. True if it is a step to undo of its own;
    /// typing is not always, because Undo takes back all keys of a number or a name at once.
    private func work(on model: SheetModel, _ random: inout some RandomNumberGenerator) -> Bool {
        guard let line = model.entries.indices.randomElement(using: &random) else { return false }
        let id = model.entries[line].id
        switch Int.random(in: 0..<20, using: &random) {
        case 0...6:
            model.type([
                Array("x2/+-(^)a,.3=πsin<|").map(String.init).randomElement(using: &random)!
            ])
        case 7...9:
            model.perform(
                [
                    CalcEditorErase, CalcEditorEraseNext, CalcEditorLeft, CalcEditorRight,
                    CalcEditorStart, CalcEditorSelectLeft, CalcEditorSelectAll, CalcEditorNextBox,
                ].randomElement(using: &random)!)
        case 10: model.newLine()
        case 11: if model.editor?.state.isAtStart == true { _ = model.backspaceAtStart() }
        case 12: if model.editor?.state.isAtEnd == true { _ = model.deleteAtEnd() }
        case 13: model.paste(["1/2", "x^2\n3x\n", "a=5\n\nb"].randomElement(using: &random)!)
        case 14:
            model.remove(id)
            return true
        case 15:
            model.define(["q"], before: id)
            return true
        case 16: if model.curveSource != nil { model.addDerivative() }
        case 17: if model.curveSource != nil { model.addIntegral() }
        case 18:
            guard model.lines[line].adjustable else { return false }
            model.slideStarted(id)
            for _ in 0..<3 { model.slide(id, to: Double.random(in: -9...9, using: &random)) }
            model.slideEnded(id)
            return true
        default: model.requestFocus(id, caret: .end)
        }
        return false
    }

    // MARK: Changes that are not typing

    func changes() {
        open(["a = 3", "f(x) = x^3 - a x", "sin(30)"])
        let aID = id(0)
        model.slideStarted(aID)
        model.slide(aID, to: 5.2)
        model.slide(aID, to: 4.996)
        model.slideEnded(aID)
        settle()
        check("the slider writes the new value", texts[safe: 0] == "a = 5", texts[safe: 0])
        check(
            "and what uses a changes with it", abs(model.sheet.value(1, at: 2) - (8 - 10)) < 1e-9,
            "\(model.sheet.value(1, at: 2))")
        model.undo()
        settle()
        check("one Undo takes back a whole drag", texts[safe: 0] == "a = 3", texts[safe: 0])

        check(
            "angles are in radians first",
            model.lines[safe: 2]?.resultText.hasPrefix("-0.988") == true,
            model.lines[safe: 2]?.resultText)
        model.setDegrees(true)
        settle()
        check(
            "in degrees, sin(30) = 1/2", model.lines[safe: 2]?.resultText == "1/2 = 0.5",
            model.lines[safe: 2]?.resultText)
        model.setDegrees(true)
        model.undo()
        settle()
        check(
            "Undo goes back to radians",
            !model.degrees && model.lines[safe: 2]?.resultText.hasPrefix("-0.988") == true,
            model.lines[safe: 2]?.resultText)
        model.redo()
        check("and Redo to degrees", model.degrees && model.redoName == nil)
        model.undo()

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
        check(
            "with the colors it had", model.entries[safe: 1]?.color == 0,
            "\(model.entries.map(\.color))")
    }

    // MARK: Sliders (step 22)

    /// The ends of the slider of line i, and its step.
    private func ends(_ i: Int) -> [String] {
        guard let span = model.slider(of: i) else { return [] }
        return [span.low.text, span.high.text, span.step?.text ?? ""]
    }

    /// The field of an end or of the step of the slider of line i.
    func numberField(_ i: Int, _ part: SheetModel.SliderPart) -> NumberTextField? {
        Offscreen.views(NumberTextField.self, in: host)
            .first { $0.group == id(i) && $0.order == part.rawValue }
    }

    /// Clicks that field, unless the cursor is there, types a text, and ends it with a key.
    private func typeInField(
        _ i: Int, _ part: SheetModel.SliderPart, _ text: String, then key: () -> Void
    ) {
        guard let view = numberField(i, part) else { return }
        // With the cursor in it, AppKit follows the mouse and waits until the button is up.
        if view.currentEditor() == nil {
            view.mouseDown(with: mouse(.leftMouseDown, at: CGPoint(x: 5, y: 5), in: view))
        }
        view.currentEditor()?.selectAll(nil)
        settle()
        for letter in text {
            (window.firstResponder as? NSTextView)?.insertText(
                String(letter), replacementRange: NSRange(location: NSNotFound, length: 0))
        }
        settle()
        key()
        settle(0.2)
    }

    func sliders() {
        open(["a = 3", "f(x) = a x", "k = 0.05", "m = 0.5", "n = -35", "g = 2e307", "b = 2pi", ""])
        check(
            "the slider of a = 3 goes from −10 to 10", ends(0) == ["-10", "10", ""], "\(ends(0))")
        check("that of 0.05 from −0.1 to 0.1", ends(2) == ["-0.1", "0.1", ""], "\(ends(2))")
        check("that of 0.5 from −10 to 10", ends(3) == ["-10", "10", ""], "\(ends(3))")
        check("that of −35 from −100 to 100", ends(4) == ["-100", "100", ""], "\(ends(4))")
        check(
            "a number near the largest one has none, and neither has 2pi",
            ends(5) == [] && ends(6) == [])

        typeInField(0, .high, "2pi", then: pressReturn)
        check(
            "a click on an end lets one type another one, such as 2pi",
            ends(0) == ["-10", "2pi", ""] && texts[safe: 0] == "a = 3", "\(ends(0)), \(texts)")
        check(
            "Return goes back to the line", cursorLine == id(0) && editing.isAtEnd,
            "\(String(describing: cursorLine))")
        check(
            "the end is shown as 2π", numberField(0, .high)?.stringValue == "2π",
            numberField(0, .high)?.stringValue)
        typeInField(0, .low, "4", then: pressReturn)
        check(
            "a value that is outside then goes to the nearer end",
            ends(0) == ["4", "2pi", ""] && texts[safe: 0] == "a = 4", "\(ends(0)), \(texts)")
        model.undo()
        settle()
        check(
            "one Undo takes both back", ends(0) == ["-10", "2pi", ""] && texts[safe: 0] == "a = 3",
            "\(ends(0)), \(texts)")
        check("and Redo is there", model.redoName == "Slider Range", model.redoName)
        typeInField(0, .low, "20", then: pressTab)
        check(
            "an end beyond the other one takes that one along",
            ends(0).first == "20" && (model.slider(of: 0)?.high.value ?? 0) > 36, "\(ends(0))")
        check(
            "Tab goes to the next field",
            window.firstResponder
                === numberField(0, .high)?
                .currentEditor() && numberField(0, .high)?.currentEditor() != nil)
        typeInField(0, .high, "a+", then: pressReturn)
        check(
            "what is no number stays in its field",
            numberField(0, .high)?.currentEditor()?.string == "a+" && ends(0).first == "20",
            "\(ends(0)), \(numberField(0, .high)?.stringValue ?? "no field")")
        pressEscape()
        settle(0.2)
        check(
            "until Esc takes it back",
            cursorLine == id(0)
                && (model.slider(of: 0)?.high.value ?? 0) > 36, "\(ends(0))")
        steps()
        wider()
        play()
        slideWithTheMouse()
        keptSliders()
    }

    private func steps() {
        open(["a = 3", "sin(a)", ""])
        func slide(to value: Double) -> String? {
            model.slideStarted(id(0))
            model.slide(id(0), to: value)
            model.slideEnded(id(0))
            settle()
            return texts[safe: 0]
        }
        check("without a step", slide(to: 3.14159) == "a = 3.14", texts[safe: 0])
        check("or at an end", slide(to: 10) == "a = 10", texts[safe: 0])
        typeInField(0, .low, "0", then: pressReturn)
        typeInField(0, .step, "0.4", then: pressReturn)
        check(
            "a step keeps the value until the slider moves",
            ends(0) == ["0", "10", "0.4"] && texts[safe: 0] == "a = 10", "\(ends(0)), \(texts)")
        check("then it stops every 0.4", slide(to: 4.7) == "a = 4.8", texts[safe: 0])
        check("exactly", slide(to: 1.21) == "a = 1.2", texts[safe: 0])
        check("and at the end", slide(to: 9.99) == "a = 10", texts[safe: 0])
        let up = { self.press(126, "\u{F700}", modifiers: .option) }
        let down = { self.press(125, "\u{F701}", modifiers: .option) }
        model.requestFocus(id(0), caret: .end)
        settle()
        down()
        down()
        check("⌥↓ goes one step down", texts[safe: 0] == "a = 9.2", texts[safe: 0])
        up()
        check("⌥↑ one up", texts[safe: 0] == "a = 9.6", texts[safe: 0])
        up()
        up()
        up()
        check("but not over the end", texts[safe: 0] == "a = 10", texts[safe: 0])
        model.undo()
        settle()
        check(
            "keys pressed one after the other are one step to undo",
            texts[safe: 0] == "a = 10" && model.undoName == "Slider"
                && model.redoName == "Slider", "\(texts), \(model.undoName ?? "")")

        typeInField(0, .step, "", then: pressReturn)
        check("an empty field is no step", ends(0) == ["0", "10", "0.4"], "\(ends(0))")
        typeInField(0, .high, "2pi", then: pressTab)
        typeInField(0, .step, "pi/6", then: pressTab)
        check(
            "Tab in the last field goes back to the line",
            cursorLine == id(0) && ends(0) == ["0", "2pi", "pi/6"], "\(ends(0))")
        check(
            "steps of π/6 write exact numbers",
            slide(to: 1.5) == "a = pi/2" && model.lines[safe: 1]?.resultText == "1",
            "\(texts), \(model.lines[safe: 1]?.resultText ?? "")")
        check("and the slider stays", ends(0) == ["0", "2pi", "pi/6"], "\(ends(0))")
        up()
        check("⌥↑ goes on from there", texts[safe: 0] == "a = 2pi/3", texts[safe: 0])
        check("up to 2pi", slide(to: 6.28) == "a = 2pi", texts[safe: 0])
        typeInField(0, .step, "7", then: pressReturn)
        check(
            "a step wider than the slider is none",
            ends(0).last == "pi/6"
                && numberField(0, .step)?.currentEditor()?.string == "7", "\(ends(0))")
        pressEscape()
        settle(0.2)
        guard let field = numberField(0, .step) else { return check("there is a step", false) }
        field.mouseDown(with: mouse(.leftMouseDown, at: CGPoint(x: 5, y: 5), in: field))
        settle()
        press(51, "\u{7F}")
        pressReturn()
        settle(0.2)
        check("⌫ and Return take the step away", ends(0) == ["0", "2pi", ""], "\(ends(0))")
        up()
        check("then ⌥↑ goes a hundredth", texts[safe: 0] == "a = 2pi", texts[safe: 0])
        down()
        check("of the width", texts[safe: 0] == "a = 6.22", texts[safe: 0])
    }

    /// The ends when another value is typed into the line.
    private func wider() {
        open(["a = 3", ""])
        model.requestFocus(id(0), caret: .end)
        settle()
        type("5")
        check("35 typed in the line makes the slider wider", ends(0) == ["-100", "100", ""])
        pressBackspace()
        check("3 as before", ends(0) == ["-10", "10", ""], "\(ends(0))")
        typeInField(0, .low, "0", then: pressReturn)
        type("5")
        check("an end that was typed", ends(0) == ["0", "35", ""], "\(ends(0))")
        pressBackspace()
        check("comes back too", ends(0) == ["0", "10", ""], "\(ends(0))")
        type("5")
        model.slideStarted(id(0))
        model.slide(id(0), to: 2)
        settle()
        check(
            "while a slider is dragged, its ends stay", ends(0) == ["0", "35", ""], "\(ends(0))")
        model.slideEnded(id(0))
        model.undo()
        settle()
        check("Undo brings the line and the ends back", ends(0) == ["0", "35", ""])
        model.undo()
        settle()
        check("one after the other", ends(0) == ["0", "10", ""], "\(ends(0)), \(texts)")
    }

    /// ▶ and ⏸.
    private func play() {
        open(["a = 0", "f(x) = a x", ""])
        guard let span = model.slider(of: 0) else { return check("a = 0 has a slider", false) }
        check(
            "▶ takes 5 seconds from one end to the other, and comes back",
            [0, 2.5, 5, 7.5, 12.5].map { span.place(after: $0, from: 0) } == [-10, 0, 10, 0, 0])
        model.play(id(0))
        settle(0.5)
        let first = model.lines[safe: 0]?.value ?? 0
        settle(0.3)
        let second = model.lines[safe: 0]?.value ?? 0
        check(
            "▶ moves the slider", model.playingID == id(0) && first > 0.5 && second > first + 0.4,
            "\(first), \(second)")
        model.play(id(0))
        settle(0.2)
        let still = texts
        settle(0.3)
        check(
            "⏸ stops it", model.playingID == nil && !model.dragging && texts == still, "\(texts)")
        model.undo()
        settle()
        check(
            "one Undo takes all of that back", texts[safe: 0] == "a = 0" && model.undoName == nil,
            "\(texts)")
        model.play(id(0))
        settle(0.2)
        model.requestFocus(id(2), caret: .end)
        settle()
        type("7")
        check("typing stops it as well", model.playingID == nil && texts[safe: 2] == "7")
        model.play(id(0))
        settle(0.2)
        model.remove(id(0))
        settle(0.2)
        check(
            "and so does × on its line",
            model.playingID == nil && !model.dragging
                && texts.first == "f(x) = a x", "\(texts)")
    }

    /// The knob, as the mouse drags it.
    private func slideWithTheMouse() {
        open(["a = 0", "f(x) = a x", ""])
        showFarAway()
        model.requestFocus(id(2), caret: .end)
        settle(0.1)
        defer { window.orderOut(nil) }
        guard let low = numberField(0, .low), let high = numberField(0, .high) else {
            return check("the ends have fields", false)
        }
        let left = low.convert(low.bounds, to: host)
        let right = high.convert(high.bounds, to: host)
        let y = left.midY
        let middle = (left.maxX + right.minX) / 2
        let quarter = (right.minX - left.maxX) / 4
        let points = [0, 0.3, 0.6, 1].map { CGPoint(x: middle + quarter * $0, y: y) }
        // Before macOS 27, the system's slider follows only the pointer of the system itself.
        if #available(macOS 27, *) {
            window.sendEvent(mouse(.leftMouseDown, at: points[0], in: host))
            settle()
            for point in points.dropFirst() {
                window.sendEvent(mouse(.leftMouseDragged, at: point, in: host))
                settle()
            }
            window.sendEvent(mouse(.leftMouseUp, at: points[3], in: host))
            settle(0.3)
            let value = model.lines[safe: 0]?.value ?? 0
            check("the mouse drags the knob", value > 3.5 && value < 6.5, "\(texts)")
            check("and lets it go", !model.dragging && model.undoName == "Slider")
        } else {
            print("note  Before macOS 27, the check cannot drag the knob of a slider")
        }
        let button = CGPoint(x: left.minX - 20, y: y)
        window.sendEvent(mouse(.leftMouseDown, at: button, in: host))
        window.sendEvent(mouse(.leftMouseUp, at: button, in: host))
        settle(0.3)
        check("a click on ▶ starts it", model.playingID == id(0))
        window.sendEvent(mouse(.leftMouseDown, at: button, in: host))
        window.sendEvent(mouse(.leftMouseUp, at: button, in: host))
        settle(0.3)
        check("and the next one stops it", model.playingID == nil)
        window.sendEvent(mouse(.leftMouseDown, at: CGPoint(x: right.midX, y: y), in: host))
        window.sendEvent(mouse(.leftMouseUp, at: CGPoint(x: right.midX, y: y), in: host))
        settle(0.3)
        check(
            "a click on an end selects all of it, and the cursor stays there",
            high.currentEditor()?.selectedRange == NSRange(location: 0, length: 2)
                && model.selectedID == id(0),
            "\(String(describing: high.currentEditor()?.selectedRange))")
        window.sendEvent(mouse(.leftMouseDown, at: CGPoint(x: left.midX, y: y), in: host))
        window.sendEvent(mouse(.leftMouseUp, at: CGPoint(x: left.midX, y: y), in: host))
        settle(0.3)
        check(
            "one on the other end, too",
            high.currentEditor() == nil
                && low.currentEditor()?.selectedRange == NSRange(location: 0, length: 3),
            "\(String(describing: low.currentEditor()?.selectedRange))")
        window.sendEvent(mouse(.leftMouseDown, at: CGPoint(x: right.maxX + 8, y: y), in: host))
        window.sendEvent(mouse(.leftMouseUp, at: CGPoint(x: right.maxX + 8, y: y), in: host))
        settle(0.3)
        check(
            "and one beside them goes to the line", cursorLine == id(0),
            "\(String(describing: cursorLine))")
        pressEscape()
    }

    private func keptSliders() {
        open(["a = 3", "b = 1", ""])
        typeInField(0, .high, "2pi", then: pressReturn)
        typeInField(0, .step, "pi/6", then: pressReturn)
        model.slide(id(1), to: 2)
        model.saveNow()
        let again = SheetModel(storage: Storage(folder: folder))
        check(
            "ends and steps are saved",
            again.slider(of: 0) == model.slider(of: 0)
                && again.entries[safe: 0]?.slider?.isTyped == true
                && again.slider(of: 1) == model.slider(of: 1), "\(text(file) ?? "")")
        check(
            "as they were typed",
            text(file)?.contains(#""high" : "2pi""#) == true
                && text(file)?.contains(#""step" : "pi\/6""#) == true, text(file))
        let wrong = SavedSlider(SliderSettings())
        check("nothing is kept of nothing", wrong.settings(degrees: false) == SliderSettings())
    }

    // MARK: Radians and degrees (step 21)

    /// Clicks a button of the hint under line i: 0 and 1 are the two that it has, 2 is the ×. They
    /// are beside the message, or if there is no room, `below` it.
    func clickHint(of i: Int, _ button: Int, below: Bool = false) {
        guard let hint = model.hint(for: i), let line = field(i) else { return }
        func width(_ text: String, _ size: CGFloat, _ weight: NSFont.Weight) -> CGFloat {
            let font = NSFont.systemFont(ofSize: size, weight: weight)
            return NSAttributedString(string: text, attributes: [.font: font]).size().width
        }
        var x = below ? 0 : width(hint.message, 12, .regular) + 8
        let buttons = [hint.writeButton, hint.otherButton, hint.useButton]
        for (k, text) in buttons.filter({ !$0.isEmpty }).enumerated() {
            let chip = width(text, 11.5, .medium) + 18
            if k == button { x += chip / 2 }
            if k >= button { break }
            x += chip + 6
        }
        if button == 2 { x += 10 }
        let start = line.convert(line.bounds, to: nil)
        let point = CGPoint(x: start.minX + x, y: start.minY - (below ? 38 : 17))
        for type in [NSEvent.EventType.leftMouseDown, .leftMouseUp] {
            window.sendEvent(
                NSEvent.mouseEvent(
                    with: type, location: point, modifierFlags: [],
                    timestamp: ProcessInfo.processInfo.systemUptime,
                    windowNumber: window.windowNumber, context: nil, eventNumber: 0, clickCount: 1,
                    pressure: 1)!)
        }
        settle(0.3)
    }

    func angles() {
        open(["sin(30)", "a = 5", "tan(a)", "1 + 1"])
        let ofFirst = LineHint(
            message: "30 radians, not 30°", written: "sin(30°)", writeButton: "Write 30°",
            useButton: "Use Degrees")
        check(
            "sin(30) in radians says so", model.hint(for: 0) == ofFirst,
            "\(String(describing: model.hint(for: 0)))")
        check("tan(5) says nothing", model.hint(for: 2) == nil)

        // Real clicks on its buttons
        showFarAway()
        defer { window.orderOut(nil) }
        clickHint(of: 0, 0)
        check(
            "its first button writes the °",
            texts[safe: 0] == "sin(30°)" && model.lines[safe: 0]?.resultText == "1/2 = 0.5"
                && model.hint(for: 0) == nil, texts[safe: 0])
        model.undo()
        settle(0.3)
        check(
            "and Undo takes it back", texts[safe: 0] == "sin(30)" && model.hint(for: 0) != nil,
            texts[safe: 0])
        clickHint(of: 0, 1)
        check(
            "the second button changes the whole sheet",
            model.degrees && texts[safe: 0] == "sin(30)"
                && model.lines[safe: 0]?.resultText == "1/2 = 0.5", texts[safe: 0])
        model.setDegrees(false)
        settle(0.3)

        let below = top(1)
        clickHint(of: 0, 2)
        check("the × closes the hint", model.hint(for: 0) == nil)
        check("and the row gets lower", top(1) > below + 15, "\(below) → \(top(1))")
        model.requestFocus(id(0), caret: .end)
        settle(0.3)
        type("+sin(60)")
        settle(1)
        for _ in 0..<4 { model.undo() }  // 60, (, sin and +
        check(
            "for good, whatever happens to the line",
            texts[safe: 0] == "sin(30)" && model.hint(for: 0) == nil, texts[safe: 0])
        model.saveNow()
        let again = SheetModel(storage: Storage(folder: folder))
        check(
            "also when the sheet is opened again",
            again.lines[safe: 0]?.hint != nil && again.hint(for: 0) == nil)

        // While a slider is dragged, or a line typed, nothing moves up or down.
        pressEscape()
        settle(0.3)
        let aID = id(1)
        let last = top(3)
        model.slideStarted(aID)
        model.slide(aID, to: 8)
        settle(0.3)
        model.slide(aID, to: 9.99)
        model.slide(aID, to: 10)
        settle(0.3)
        check(
            "a hint that comes while a slider is dragged",
            model.hint(for: 2)?.message == "10 radians, not 10°",
            "\(String(describing: model.hint(for: 2)))")
        check("waits for the end of the drag", top(3) == last, "\(last) → \(top(3))")
        model.slideEnded(aID)
        settle(0.3)
        let lower = top(3)
        check("and is there then", lower < last - 15, "\(last) → \(lower)")
        model.slideStarted(aID)
        model.slide(aID, to: 3)
        settle(0.3)
        check(
            "one that goes leaves its place until then",
            model.hint(for: 2) == nil && top(3) == lower, "\(lower) → \(top(3))")
        model.slideEnded(aID)
        settle(0.3)
        check("too", top(3) == last, "\(last) → \(top(3))")

        model.requestFocus(id(3), caret: .end)
        settle(0.3)
        let next = top(4)
        type("+cos(45)")
        check(
            "the hint of a line that is typed", model.hint(for: 3) != nil && top(4) == next,
            "\(next) → \(top(4))")
        settle(1)
        check("waits for a pause", top(4) < next - 15, "\(next) → \(top(4))")
        window.orderOut(nil)

        axisOfDegrees()
    }

    /// Where angles are in degrees, a graph with sin(x) shows x from −360 to 360.
    private func axisOfDegrees() {
        func shown() -> ClosedRange<Double> {
            model.viewport.plane.xRange(in: graphView?.bounds.size ?? .zero)
        }
        func isWide() -> Bool {
            let xs = shown()
            return xs.lowerBound < -360 && xs.lowerBound > -420 && xs.upperBound > 360
                && xs.upperBound < 420 && model.viewport.plane.scaleY == Plane.standardScale
        }
        open(["y = x^2", ""])
        check("without sin, cos and such, nothing is said about angles", !model.sheet.usesAngles)
        model.setDegrees(true)
        settle(0.3)
        check("in degrees, the graph of x^2 stays as it is", model.viewport.plane == Plane())
        model.requestFocus(id(1), caret: .end)
        settle()
        type("y = sin(x)")
        settle(0.3)
        check("with sin(x), it shows x from −360 to 360", isWide(), "\(shown())")
        check("and the sheet has angles", model.sheet.usesAngles)
        type("+")
        check(
            "also while the line is not finished",
            model.lines[safe: 1]?.hasCurve == false && isWide(), "\(shown())")
        window.setContentSize(NSSize(width: 900, height: 700))
        settle(0.3)
        check("and in another window size", isWide(), "\(shown())")
        pressBackspace()
        model.setDegrees(false)
        settle(0.3)
        check("in radians it is as before", model.viewport.plane == Plane())
        check("a graph that nobody moved is not saved", model.saved.view == nil)

        model.viewport.plane.move(dx: 30, dy: 0)
        let moved = model.viewport.plane
        model.setDegrees(true)
        settle(0.3)
        check("a graph that was moved stays where it is", model.viewport.plane == moved)
        check("and is saved", model.saved.view == moved)
        model.standardView()
        settle(0.3)
        check("until Standard View", isWide(), "\(shown())")
        for (width, major) in [(360.0, 180.0), (760, 90), (1400, 45)] {
            let step = gridSteps(scale: (width - 48) / 720, degrees: true).major
            check(
                "on \(Int(width)) points, its lines are \(Int(major))° apart", step == major,
                "\(step)")
        }
        check("from near they are 1, 2 or 5 apart", gridSteps(scale: 45, degrees: true).major == 2)
    }

    // MARK: Exact results (step 20)

    func exact() {
        open(["sqrt(18)", "1/4 - 5/2", "2.5 * 3", "r = 2", "pi r^2", "a = 3", "sqrt(a)", ""])
        let results = model.lines.map(\.resultText)
        check(
            "a root is written exactly, then as a decimal",
            results[safe: 0] == "3√2 ≈ 4.242640687", results[safe: 0])
        check(
            "a fraction too, with = when the decimal is exact",
            results[safe: 1] == "-9/4 = -2.25", results[safe: 1])
        check(
            "a line with a decimal point gets only a decimal", results[safe: 2] == "7.5",
            results[safe: 2])
        check(
            "and so does a line that uses one", results[safe: 4] == "4π ≈ 12.56637061",
            results[safe: 4])

        let copies = model.lines[safe: 0]?.copies ?? []
        check(
            "a result can be copied exactly or as a decimal", copies == ["3√2", "4.242640687"],
            "\(copies)")
        model.copy(copies.first ?? "")
        check(
            "Copy puts it on the pasteboard", pasteboard.string(forType: .string) == "3√2",
            pasteboard.string(forType: .string))
        model.requestFocus(id(7), caret: .end)
        settle()
        type(pasteboard.string(forType: .string) ?? "")
        let pasted = model.lines[safe: 7]?.value ?? .nan
        let copied = model.lines[safe: 0]?.value ?? .nan
        check(
            "and in a line it is the same number again",
            abs(pasted - copied) <= 1e-15 * abs(copied), "\(pasted) for \(copied)")
        pressEscape()

        let aID = id(5)
        model.slideStarted(aID)
        model.slide(aID, to: 2.5)
        model.slideEnded(aID)
        settle()
        check(
            "a slider at 2.5 makes what uses it decimal",
            model.lines[safe: 6]?.resultText == "1.58113883", model.lines[safe: 6]?.resultText)
        model.slideStarted(aID)
        model.slide(aID, to: 3)
        model.slideEnded(aID)
        settle()
        check(
            "and exact again at 3", model.lines[safe: 6]?.resultText == "√3 ≈ 1.732050808",
            model.lines[safe: 6]?.resultText)

        // Points on the graph: exact coordinates, unless the curve has a decimal.
        open(["y = x^2 - 3", "y = 0.5x^2 - 1"])
        guard let graph = graphView else {
            check("the graph is in the window", false)
            return
        }
        let marks = model.points.marks(
            of: model, plane: model.viewport.plane, size: graph.bounds.size)
        let zeros = marks.filter { $0.kinds == [.zero] }.map(\.coordinates)
        check(
            "a zero at √3 is written exactly",
            zeros.contains("(√3, 0)") && zeros.contains("(−√3, 0)"), "\(zeros)")
        check(
            "but not on a curve with a decimal",
            zeros.contains("(1.41421, 0)") && !zeros.contains("(√2, 0)"), "\(zeros)")
    }

    // MARK: Equations

    func equations() {
        open(["x^2 = 2", "sin(x) = 1/2", "2r + 3 = 11", "x = 2", "a = 2", "x^2 = a", "y = x", ""])
        let rows = model.lines.map { $0.rows.map(\.text) }
        check(
            "an equation shows its solutions, one in each row",
            rows[safe: 0] == ["x = -√2 ≈ -1.414213562", "x = √2 ≈ 1.414213562"],
            "\(rows[safe: 0] ?? [])")
        check(
            "each can be copied exactly or as a decimal",
            model.lines[safe: 0]?.rows[safe: 1]?.copies == ["√2", "1.414213562"],
            "\(model.lines[safe: 0]?.rows[safe: 1]?.copies ?? [])")
        check(
            "sin(x) = 1/2 has its solutions in one period, and k periods",
            rows[safe: 1] == ["x = π/6 + 2kπ", "x = 5π/6 + 2kπ", "k ∈ ℤ"], "\(rows[safe: 1] ?? [])")
        check(
            "2r + 3 = 11 solves for r",
            rows[safe: 2] == ["r = 4"] && model.lines[safe: 2]?.unknown == "r",
            "\(rows[safe: 2] ?? [])")
        check(
            "x = 2 shows no rows: it is a vertical line",
            rows[safe: 3] == []
                && model.lines[safe: 3]?.solutions == [Solution(value: 2, period: 0)],
            "\(rows[safe: 3] ?? [])")
        let colors = [0, 1, 3, 5, 6].compactMap { model.entries[safe: $0]?.color }
        check(
            "each equation for x has a color of its own, but 2r + 3 = 11 has none",
            Set(colors).count == 5 && model.entries[safe: 2]?.color == nil, "\(colors)")

        guard let graph = graphView else {
            check("the graph is in the window", false)
            return
        }
        let size = graph.bounds.size
        var plane = model.viewport.plane
        func lines(of i: Int) -> [Double] {
            SolutionLine.lines(of: model, plane: model.viewport.plane, size: size)
                .filter { $0.id == id(i) }.map(\.x).sorted()
        }
        func near(_ xs: [Double], _ wanted: [Double]) -> Bool {
            xs.count == wanted.count && zip(xs, wanted).allSatisfy { abs($0 - $1) < 1e-12 }
        }
        let root2 = 2.0.squareRoot()
        check(
            "the graph has a dashed line at each solution",
            near(lines(of: 0), [-root2, root2]) && near(lines(of: 3), [2])
                && near(lines(of: 5), [-root2, root2]), "\(lines(of: 0)), \(lines(of: 3))")
        let sixth = Double.pi / 6
        check(
            "and at each one of sin(x) = 1/2 that it shows",
            near(lines(of: 1), [5 * sixth - 2 * .pi, sixth, 5 * sixth]), "\(lines(of: 1))")
        check("but none for r", lines(of: 2).isEmpty)

        let onLine = plane.point(root2, 3, in: size)
        graph.mouseMoved(with: mouse(.mouseMoved, at: onLine, in: graph))
        settle()
        let hovered = graph.hover?.location.flatMap {
            SolutionLine.nearest(to: $0, of: model, plane: plane, size: size, within: 6)
        }
        check(
            "the pointer on a line says where it is", hovered?.label == "x = √2 ≈ 1.414214",
            hovered?.label ?? "nothing")
        let periodic = SolutionLine.lines(of: model, plane: plane, size: size).first {
            $0.id == id(1) && $0.x < 0
        }
        check(
            "also for a solution a period away", periodic?.label == "x = −7π/6 ≈ −3.665191",
            periodic?.label ?? "nothing")
        graph.mouseExited(with: mouse(.mouseMoved, at: onLine, in: graph))
        let below = plane.point(2, -3, in: size)
        graph.mouseDown(with: mouse(.leftMouseDown, at: below, in: graph))
        graph.mouseUp(with: mouse(.leftMouseUp, at: below, in: graph))
        settle()
        check("a click on a line chooses its equation", model.selectedID == id(3))

        let aID = id(4)
        model.slideStarted(aID)
        model.slide(aID, to: 3)
        model.slideEnded(aID)
        settle()
        let root3 = 3.0.squareRoot()
        check(
            "the solutions follow a slider",
            model.lines[safe: 5]?.rows.map(\.text) == [
                "x = -√3 ≈ -1.732050808", "x = √3 ≈ 1.732050808",
            ]
                && near(lines(of: 5), [-root3, root3]),
            "\(model.lines[safe: 5]?.rows.map(\.text) ?? [])")
        model.slideStarted(aID)
        model.slide(aID, to: 2.5)
        model.slideEnded(aID)
        settle()
        plane = model.viewport.plane
        let decimal = SolutionLine.lines(of: model, plane: plane, size: size).first {
            $0.id == id(5) && $0.x > 0
        }
        check(
            "and are only decimals when it is at 2.5",
            model.lines[safe: 5]?.rows.map(\.text) == ["x = -1.58113883", "x = 1.58113883"]
                && decimal?.label == "x ≈ 1.581139", decimal?.label ?? "no line")

        model.requestFocus(id(7), caret: .end)
        settle()
        type("x^3 = x")
        check(
            "a typed equation is solved at once",
            model.lines[safe: 7]?.rows.map(\.text) == ["x = -1", "x = 0", "x = 1"]
                && near(lines(of: 7), [-1, 0, 1]),
            "\(model.lines[safe: 7]?.rows.map(\.text) ?? [])")
        pressEscape()

        open(["2x + y = 5", "x - y = 1"])
        let curves = model.lines.prefix(2)
        check(
            "an equation with x and y has a curve and its buttons, and no result",
            curves.allSatisfy {
                $0.kind == .curve && $0.resultText.isEmpty && $0.problem.message.isEmpty
            } && model.entries.prefix(2).allSatisfy { $0.color != nil },
            "\(curves.map(\.problem.message))")
        let names = curves.compactMap(GraphPainter.name)
        check(
            "the graph calls it by the equation",
            names.count == 2 && names == curves.compactMap(\.formula))
        let marks = model.points.marks(of: model, plane: model.viewport.plane, size: size)
        let crossing = marks.first { $0.kinds == [.crossing] }
        check(
            "and has the point where two of them meet",
            crossing?.title == "Intersection" && crossing?.coordinates == "(2, 1)",
            "\(marks.map(\.coordinates))")
        model.addDerivative(of: id(0))
        settle()
        check(
            "its derivative is y′ on the next line",
            texts == ["2x + y = 5", "y'", "x - y = 1", ""]
                && model.lines[safe: 1]?.resultText == "-2", "\(texts)")
    }

    // MARK: Derivatives

    func derivatives() {
        open(["f(x) = x^3 - 3x", "x^2", "2 + 3"])
        model.requestFocus(id(0), caret: .end)
        settle()
        check("⌘D works on the line with the cursor", model.curveSource == id(0))
        model.addDerivative()
        settle()
        check("⌘D adds f'(x) under f(x) = …", texts[safe: 1] == "f'(x)", "\(texts)")
        check(
            "which shows the derivative", model.lines[safe: 1]?.resultText == "3x^2 - 3",
            model.lines[safe: 1]?.resultText)
        check("and gets the cursor", cursorLine == id(1), "\(String(describing: cursorLine))")
        model.addDerivative()
        settle()
        check(
            "⌘D on f'(x) adds f''(x)",
            texts[safe: 2] == "f''(x)" && model.lines[safe: 2]?.resultText == "6x", "\(texts)")

        model.addDerivative(of: id(3))  // x^2
        settle()
        check(
            "x^2 stays as it is, with (x^2)' under it",
            texts[safe: 3] == "x^2" && texts[safe: 4] == "(x^2)'"
                && model.lines[safe: 4]?.resultText == "2x",
            "\(texts)")
        model.addDerivative()
        settle()
        check(
            "and then (x^2)''",
            texts[safe: 5] == "(x^2)''" && model.lines[safe: 5]?.resultText == "2", "\(texts)")

        // What the user tried on 2026-12-24: y = x^2 became p(x) = x^2.
        open(["y = x^2", "y = sin(x)", "2 + 3"])
        model.requestFocus(id(0), caret: .end)
        settle()
        model.addDerivative()
        settle()
        check(
            "⌘D on y = x^2 adds y' under it, and y = x^2 stays",
            texts == ["y = x^2", "y'", "y = sin(x)", "2 + 3", ""]
                && model.lines[safe: 1]?.resultText == "2x", "\(texts)")
        model.addDerivative(of: id(2))
        settle()
        check(
            "each y = … has a y' of its own",
            texts == ["y = x^2", "y'", "y = sin(x)", "y'", "2 + 3", ""]
                && model.lines[safe: 1]?.resultText == "2x"
                && model.lines[safe: 3]?.resultText == "cos(x)", "\(texts)")
        model.addDerivative(of: id(0))
        settle()
        check(
            "when it is there already, ⌘D goes to it",
            texts.count == 6 && cursorLine == id(1), "\(String(describing: cursorLine))")
        model.undo()
        settle()
        check(
            "one Undo takes one of them back",
            texts == ["y = x^2", "y'", "y = sin(x)", "2 + 3", ""], "\(texts)")
        if let graph = graphView {
            let size = graph.bounds.size
            let plane = model.viewport.plane
            let found = HoverInfo.find(
                model, plane: plane, size: size, at: plane.point(1, 2, in: size))
            check(
                "the pointer on it says y′(1) = 2",
                found?.text == "y′(1) = 2" && found?.second == "y′′(1) = 2",
                "\(found?.text ?? "nothing"), \(found?.second ?? "")")
        }

        open(["f(x) = x^3 - 3x", "y = f(x)", "sin(x)", "2 + 3"])
        check(
            "on y = f(x), ⌘D adds f'(x)", model.derivativeText(for: id(1)) == "f'(x)",
            model.derivativeText(for: id(1)))
        check(
            "and on sin(x), (sin(x))'", model.derivativeText(for: id(2)) == "(sin(x))'",
            model.derivativeText(for: id(2)))
        model.addDerivative(of: id(1))
        settle()
        check(
            "f'(x) goes under y = f(x)",
            texts == ["f(x) = x^3 - 3x", "y = f(x)", "f'(x)", "sin(x)", "2 + 3", ""], "\(texts)")

        let before = texts
        model.addDerivative(of: id(4))  // 2 + 3
        settle()
        check("a line without a curve has no derivative", texts == before, "\(texts)")
        model.addDerivative(of: id(0))
        settle()
        check(
            "when f'(x) is there already, ⌘D goes to it",
            texts == before && cursorLine == id(2), "\(texts)")

        model.requestFocus(id(model.entries.count - 1), caret: .end)
        settle()
        type("h(x) = sin(x)")
        pressReturn()
        let h = texts.count - 2
        check(
            "from the empty line under a new curve, ⌘D works on that curve",
            model.curveSource == id(h), "\(texts)")
        model.addDerivative()
        settle()
        check(
            "and adds its derivative under it",
            texts[safe: h + 1] == "h'(x)" && model.lines[safe: h + 1]?.resultText == "cos(x)",
            "\(texts)")
    }

    /// d/dx and ∫ at the right end of each line with a curve, also while the line is not chosen.
    func curveButtons() {
        let long = "h(x) = 3x^4 - 4x^3 + 2x^2 - 7x + sin(x)"
        open(["f(x) = x^2 - 2", "2 + 3", long, ""])
        model.select(nil)
        showFarAway()
        let right = ContentView.sheetWidth(for: 1180) - RowEnd.width
        /// Clicks d/dx (0), ∫ (1) or the table (2) beside line i, or under it if the line is too long
        /// for that.
        func click(_ button: Int, of i: Int, isUnder: Bool = false) {
            guard let line = field(i) else { return }
            let frame = line.convert(line.bounds, to: host)
            let point = CGPoint(
                x: right - CurveButtons.width * CGFloat(5 - 2 * button) / 6,
                y: isUnder ? frame.maxY + 18 : frame.midY)
            window.sendEvent(mouse(.leftMouseDown, at: point, in: host))
            window.sendEvent(mouse(.leftMouseUp, at: point, in: host))
            settle(0.3)
        }
        let below = top(1)
        model.select(id(0))
        settle(0.3)
        check("the row of a curve gets no higher when it is chosen", top(1) == below)
        model.select(nil)
        settle(0.3)
        click(0, of: 0)
        check(
            "one click on d/dx beside a curve adds its derivative",
            texts == ["f(x) = x^2 - 2", "f'(x)", "2 + 3", long, ""] && cursorLine == id(1),
            "\(texts)")
        click(1, of: 0)
        check(
            "and one on ∫ its integral", texts[safe: 1] == "∫(f(x), -sqrt(2), sqrt(2))", "\(texts)")
        let before = texts
        click(0, of: 3)  // 2 + 3
        check("there is none beside a number", texts == before, "\(texts)")
        click(0, of: 4, isUnder: true)
        check(
            "under a long line, they work as well",
            texts[safe: 4] == long && texts[safe: 5] == "h'(x)", "\(texts)")

        let last = model.entries.count - 1
        model.requestFocus(id(last), caret: .end)
        settle()
        type("f''(x)")
        let width = field(last)?.bounds.width ?? 0
        settle(1)
        check(
            "while a line is typed, there is room for them, so that its result stays where it is",
            model.lines[safe: last]?.resultText == "2" && field(last)?.bounds.width == width,
            "\(width) → \(field(last)?.bounds.width ?? 0)")
        click(0, of: last)
        check("and then they are there", texts[safe: last + 1] == "f'''(x)", "\(texts)")
    }

    // MARK: Integrals

    func integrals() {
        open([
            "f(x) = x^2 - 2", "∫(f(x), -sqrt(2), sqrt(2))", "A = ∫(sin(x), 0, 2pi)", "g(x) = x",
            "h(x) = x^2", "∫(g(x) - h(x), 0, 1)", "b = 1", "∫(x^3, -1, b)", "∫(1/(x + 4), -4, -3)",
            "",
        ])
        let results = model.lines.map(\.resultText)
        check(
            "an integral shows its exact value and its decimal",
            results[safe: 1] == "-8√2/3 ≈ -3.771236166" && results[safe: 2] == "0"
                && results[safe: 5] == "1/6 ≈ 0.1666666667" && results[safe: 7] == "0",
            "\(results)")
        check(
            "an infinite one says so",
            model.lines[safe: 8]?.message == "This integral is infinite",
            model.lines[safe: 8]?.message)
        let colored = [1, 2, 5, 7, 8].compactMap { model.entries[safe: $0]?.color }
        check(
            "each integral has a color of its own", Set(colored).count == 5,
            "\(model.entries.map(\.color))")
        check(
            "and is drawn as a textbook writes it",
            model.lines[safe: 1]?.formula?.kind == .integral
                && model.lines[safe: 2]?.formula?.parts.last?.kind == .integral)

        guard let graph = graphView else {
            check("the graph is in the window", false)
            return
        }
        let size = graph.bounds.size
        let plane = model.viewport.plane
        let root2 = 2.0.squareRoot()
        var shades = model.shades.shades(of: model, plane: plane, size: size)
        func shade(_ i: Int) -> Shade? { shades.first { $0.id == id(i) } }
        func across(_ shade: Shade?) -> ClosedRange<CGFloat>? {
            let xs = shade?.outlines.joined().map(\.x) ?? []
            guard let low = xs.min(), let high = xs.max() else { return nil }
            return low...high
        }
        let wanted = plane.point(-root2, 0, in: size).x...plane.point(root2, 0, in: size).x
        let shaded = across(shade(1))
        check(
            "the area of an integral is shaded from one end to the other",
            shaded.map {
                abs($0.lowerBound - wanted.lowerBound) < 0.5
                    && abs($0.upperBound - wanted.upperBound) < 0.5
            } ?? false, "\(String(describing: shaded)) for \(wanted)")
        check(
            "between the curve and the x axis",
            shade(1)?.path.contains(plane.point(0, -1, in: size)) == true
                && shade(1)?.path.contains(plane.point(0, 0.5, in: size)) == false
                && shade(1)?.path.contains(plane.point(1.6, -0.1, in: size)) == false)
        check(
            "and for g(x) - h(x), between the two curves",
            model.lines[safe: 5]?.integral?.first == 3
                && model.lines[safe: 5]?.integral?.second == 4
                && shade(5)?.path.contains(plane.point(0.5, 0.4, in: size)) == true
                && shade(5)?.path.contains(plane.point(0.5, 0.2, in: size)) == false
                && shade(5)?.tops.isEmpty == true)

        func card(at x: Double, _ y: Double) -> [String] {
            let p = plane.point(x, y, in: size)
            graph.mouseMoved(with: mouse(.mouseMoved, at: p, in: graph))
            settle()
            guard let location = graph.hover?.location,
                let found = model.shades.shade(at: location, of: model, plane: plane, size: size)
            else { return [] }
            return Shade.card(of: found, in: model)
        }
        check(
            "the pointer in a shaded area shows its integral",
            card(at: 0.5, 0.3) == ["∫ = 1/6 ≈ 0.1666666667"], "\(card(at: 0.5, 0.3))")
        check(
            "and its area, when a part is below the x axis",
            card(at: 4.5, -0.5) == ["A = 0", "Area = 4"], "\(card(at: 4.5, -0.5))")
        check(
            "in an infinite one, the pointer says so",
            card(at: -3.5, 0.5) == ["This integral is infinite"], "\(card(at: -3.5, 0.5))")
        let builds = model.shades.builds
        _ = card(at: 0.4, 0.3)
        _ = card(at: -1, -1)
        check(
            "a move of the pointer does not work out the shades again",
            model.shades.builds == builds, "\(model.shades.builds - builds) times")
        graph.mouseExited(with: mouse(.mouseMoved, at: .zero, in: graph))

        // The ends: ±√2 are draggable, b is not.
        let ends = shade(1)?.edges ?? []
        check(
            "an end written as a number can be dragged",
            ends.count == 2 && ends.allSatisfy(\.draggable), "\(ends.map(\.draggable))")
        check(
            "and its card says where it is",
            ends.first.map { Shade.label(of: $0, exact: true, variable: "x") }
                == "x = −√2 ≈ −1.414214",
            ends.first.map { Shade.label(of: $0, exact: true, variable: "x") })
        let cube = shade(7)?.edges ?? []
        check(
            "but one written with a name cannot",
            cube.map(\.draggable) == [true, false], "\(cube.map(\.draggable))")
        if let handle = cube.last?.handle {
            let p = CGPoint(x: handle.midX, y: handle.midY)
            check(
                "and the pointer does not take it",
                model.shades.edge(near: p, of: model, plane: plane, size: size, within: 6)?.shade
                    .id != id(7))
        }

        // ⌘I
        open(["f(x) = x^2 - 2", "x^2 - 1", "y = x^2 + 1", "2 + 3"])
        model.requestFocus(id(0), caret: .end)
        settle()
        check("⌘I works on the line with the cursor", model.curveSource == id(0))
        model.addIntegral()
        settle()
        check(
            "⌘I adds the integral between two zeros that the graph shows",
            texts[safe: 1] == "∫(f(x), -sqrt(2), sqrt(2))"
                && model.lines[safe: 1]?.resultText == "-8√2/3 ≈ -3.771236166", "\(texts)")
        check(
            "and gives it the cursor, with the lower end selected",
            cursorLine == id(1) && editing.selectedText == "-sqrt(2)", editing.selectedText)
        check(
            "a line under it says where the ends come from",
            model.endsHint?.id == id(1)
                && model.endsHint?.message.hasPrefix("From the zero −√2 to the zero √2. ") == true,
            model.endsHint?.message)
        model.addIntegral(of: id(0))
        settle()
        check(
            "when it is there already, ⌘I goes to it",
            texts.filter { $0.hasPrefix("∫") }.count == 1 && cursorLine == id(1), "\(texts)")
        model.addIntegral(of: id(2))
        settle()
        check(
            "x^2 - 1 stays as it is, with its integral under it",
            texts[safe: 2] == "x^2 - 1" && texts[safe: 3] == "∫(x^2 - 1, -1, 1)"
                && model.lines[safe: 3]?.resultText == "-4/3 ≈ -1.333333333", "\(texts)")
        model.undo()
        settle()
        check(
            "one Undo takes it back", texts[safe: 3] == "y = x^2 + 1", "\(texts)")
        model.addIntegral(of: id(3))
        settle()
        check(
            "without two zeros on the graph, from 0 to 1, and y = … is ∫ y dx",
            texts[safe: 3] == "y = x^2 + 1" && texts[safe: 4] == "∫(y, 0, 1)"
                && model.lines[safe: 4]?.resultText == "4/3 ≈ 1.333333333", "\(texts)")
        check(
            "and that is said too",
            model.endsHint?.message.hasPrefix("From 0 to 1, to begin with. ") == true,
            model.endsHint?.message)
        type("1/2")
        check(
            "typing replaces the lower end",
            texts[safe: 4] == "∫(y,1/2,1)", texts[safe: 4])
        pressTab()
        check("Tab goes to the upper one", editing.selectedText == "1", editing.selectedText)
        type("3")
        pressTab()
        check(
            "and then to the next line",
            texts[safe: 4] == "∫(y,1/2,3)" && cursorLine == id(5) && model.endsHint == nil,
            texts[safe: 4])
        let before = texts
        model.addIntegral(of: id(5))  // 2 + 3
        settle()
        check("a line without a curve has no integral", texts == before, "\(texts)")
        for (curve, wanted) in [
            // Of two pairs of zeros, the one on the right
            ("sin(x)", "∫(sin(x), 0, pi)"), ("x^3 - 4x", "∫(x^3 - 4x, 0, 2)"),
            ("cos(x)", "∫(cos(x), -pi/2, pi/2)"),
            // Where the integral would be infinite, the next numbers
            ("1/x", "∫(1/x, 1, 2)"), ("tan(x)", "∫(tan(x), 0, 1)"),
            ("sqrt(x - 3)", "∫(sqrt(x - 3), 3, 4)"),
        ] {
            open([curve, ""])
            model.addIntegral(of: id(0))
            settle()
            check(
                "⌘I on \(curve) starts where the integral has a value",
                texts[safe: 1] == wanted && model.lines[safe: 1]?.message.isEmpty == true,
                texts[safe: 1])
        }
        open(["2 + 3", ""])

        let last = model.entries.count - 1
        model.requestFocus(id(last), caret: .end)
        settle()
        press(11, "∫", modifiers: .option, ignoring: "b")  // ⌥B, as the keyboard sends it
        type("(x^2, 0, 1)")
        check(
            "⌥B types ∫, and a typed integral is worked out at once",
            texts[safe: last] == "∫(x^2,0,1)"
                && model.lines[safe: last]?.resultText == "1/3 ≈ 0.3333333333",
            "\(texts[safe: last] ?? "")")
        pressEscape()

        // Dragging an end.
        open(["∫(x^2 - 2, 0, 1)", ""])
        guard let graph = graphView else {
            check("the graph is in the window", false)
            return
        }
        let drawn = model.viewport.plane
        func edge(_ end: IntegralEnd) -> Shade.Edge? {
            model.shades.shades(of: model, plane: drawn, size: size).first?.edges.first {
                $0.end == end
            }
        }
        guard let to = edge(.to) else {
            check("the end at 1 is on the graph", false)
            return
        }
        let start = CGPoint(x: to.handle.midX, y: to.handle.midY)
        func drag(to x: Double) {
            let p = CGPoint(x: drawn.point(x, 0, in: size).x, y: start.y)
            graph.mouseDragged(with: mouse(.leftMouseDragged, at: p, in: graph))
            settle()
        }
        graph.mouseDown(with: mouse(.leftMouseDown, at: start, in: graph))
        drag(to: 1.1)
        drag(to: 2.5013)
        check(
            "dragging an end changes its number, to a neat one",
            texts[safe: 0] == "∫(x^2 - 2, 0, 2.5)", "\(texts)")
        check("while the card says the integral", graph.hover?.edge == id(0))
        drag(to: 1.42)
        check(
            "near a zero of what is integrated, it stops there, written exactly",
            texts[safe: 0] == "∫(x^2 - 2, 0, sqrt(2))", "\(texts)")
        let written = model.shades.shades(of: model, plane: drawn, size: size).first?.ends(
            in: model)
        check(
            "the graph writes the ends beside their handles",
            written?.map(\.text) == ["0", "√2"] && written?.map(\.onLeft) == [true, false],
            "\(written?.map(\.text) ?? [])")
        graph.mouseUp(with: mouse(.leftMouseUp, at: start, in: graph))
        settle()
        check(
            "the value follows", model.lines[safe: 0]?.resultText == "-4√2/3 ≈ -1.885618083",
            model.lines[safe: 0]?.resultText)
        check(
            "and the line is chosen", model.selectedID == id(0) && graph.hover?.edge == nil)
        model.undo()
        settle()
        check("one Undo takes the drag back", texts[safe: 0] == "∫(x^2 - 2, 0, 1)", "\(texts)")
        shades = model.shades.shades(of: model, plane: drawn, size: size)
        check("and the shade with it", edge(.to).map { abs($0.value - 1) < 1e-12 } ?? false)
        dragWithoutValue(size: size)
    }

    /// An end dragged where the integral has no value, or onto the other end, can be dragged back.
    private func dragWithoutValue(size: CGSize) {
        open(["∫(1/x, 1, 2)", "∫(x^2, 0, 3)", ""])
        guard let graph = graphView else {
            check("the graph is in the window", false)
            return
        }
        let plane = model.viewport.plane
        func handle(_ i: Int, _ end: IntegralEnd) -> CGPoint? {
            model.shades.shades(of: model, plane: plane, size: size).first { $0.id == id(i) }?
                .edges.first { $0.end == end }
                .map { CGPoint(x: $0.handle.midX, y: $0.handle.midY) }
        }
        var y = 0.0
        func press(_ point: CGPoint?) {
            guard let point else { return }
            y = point.y
            graph.mouseDown(with: mouse(.leftMouseDown, at: point, in: graph))
        }
        func drag(to x: Double) {
            let p = CGPoint(x: plane.point(x, 0, in: size).x, y: y)
            graph.mouseDragged(with: mouse(.leftMouseDragged, at: p, in: graph))
            settle()
        }
        func letGo() {
            graph.mouseUp(with: mouse(.leftMouseUp, at: CGPoint(x: 5, y: 5), in: graph))
            settle()
        }

        press(handle(0, .from))
        drag(to: 0)
        check(
            "an end can be dragged to where the integral is infinite",
            texts[safe: 0] == "∫(1/x, 0, 2)"
                && model.lines[safe: 0]?.message == "This integral is infinite", "\(texts)")
        drag(to: 0.5)
        check(
            "and back again",
            texts[safe: 0] == "∫(1/x, 0.5, 2)"
                && model.lines[safe: 0]?.resultText == "1.386294361", "\(texts)")
        drag(to: 0)
        letGo()
        check("its ends stay on the graph", handle(0, .from) != nil && handle(0, .to) != nil)
        press(handle(0, .from))
        drag(to: 1)
        letGo()
        check("so that they can be taken again", texts[safe: 0] == "∫(1/x, 1, 2)", "\(texts)")

        press(handle(1, .to))
        drag(to: 0)
        letGo()
        check(
            "an end can be dragged onto the other one",
            texts[safe: 1] == "∫(x^2, 0, 0)" && model.lines[safe: 1]?.resultText == "0",
            "\(texts)")
        press(handle(1, .to))
        drag(to: 2)
        letGo()
        check("and away from it", texts[safe: 1] == "∫(x^2, 0, 2)", "\(texts)")

        // Both start at 0: the chosen one is in front.
        open(["∫(x^2, 0, 1)", "∫(x^2, 0, 2)", ""])
        let both = handle(0, .from)
        let taken = { (i: Int) -> Bool in
            self.model.select(self.id(i))
            guard let both else { return false }
            return self.model.shades.edge(
                near: both, of: self.model, plane: plane, size: size, within: 6)?.shade.id
                == self.id(i)
        }
        check("where two integrals end, the pointer takes the chosen one", taken(0) && taken(1))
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
        check(
            "the mouse wheel zooms", zoomed.scaleX > plane.scaleX,
            "\(plane.scaleX) → \(zoomed.scaleX)")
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
        check(
            "and its slope", info?.second == "f′(1) = 0", info?.second ?? "nothing")
        graph.mouseExited(with: mouse(.mouseMoved, at: onCurve, in: graph))
        check("and nothing when it leaves the graph", graph.hover?.location == nil)

        model.select(nil)
        let elsewhere = CGPoint(x: 40, y: 40)
        let along = model.viewport.plane.point(1.5, -1.125, in: size)  // f(1.5), no marked point
        graph.mouseDown(with: mouse(.leftMouseDown, at: along, in: graph))
        graph.mouseUp(with: mouse(.leftMouseUp, at: along, in: graph))
        check("a click on a curve chooses its line", model.selectedID == id(0))

        // Its points: f(x) = x^3 - 3x has a maximum at (-1, 2) and a minimum at (1, -2).
        let marks = model.points.marks(of: model, plane: model.viewport.plane, size: size)
        let maximum = marks.first { $0.kinds.contains(.maximum) && $0.id == id(0) }
        check(
            "the chosen curve has its maximum marked",
            maximum.map { abs($0.x + 1) < 1e-9 && abs($0.y - 2) < 1e-9 } ?? false,
            "\(marks.map { "\($0.title) \($0.coordinates)" })")
        check(
            "and its zeros, minimum and crossings",
            marks.filter { $0.kinds.contains(.zero) && $0.id == id(0) }.count == 3
                && !marks.contains { $0.id == id(1) && $0.otherID == nil }
                && marks.contains { $0.kinds.contains(.minimum) }
                && marks.contains { $0.kinds.contains(.crossing) },
            "\(marks.map { "\($0.title) \($0.coordinates)" })")
        check(
            "a point says what it is and where",
            maximum.map { $0.title == "Maximum" && $0.coordinates == "(−1, 2)" } ?? false)
        if let maximum {
            let top = model.viewport.plane.point(maximum.x, maximum.y, in: size)
            settleGraph()
            var painted = GraphPainter.paintCount
            graph.mouseMoved(with: mouse(.mouseMoved, at: CGPoint(x: 200, y: 200), in: graph))
            settle()
            graph.mouseMoved(with: mouse(.mouseMoved, at: CGPoint(x: 210, y: 200), in: graph))
            settleGraph()
            check(
                "a move of the pointer does not draw the curves again",
                GraphPainter.paintCount == painted,
                "drawn \(GraphPainter.paintCount - painted) times")
            painted = GraphPainter.paintCount
            graph.mouseDown(with: mouse(.leftMouseDown, at: top, in: graph))
            graph.mouseUp(with: mouse(.leftMouseUp, at: top, in: graph))
            settleGraph()
            check(
                "a click on a point fixes its label, and chooses its curve",
                model.points.isPinned(maximum) && model.selectedID == id(0))
            check("the label shows at once", GraphPainter.paintCount > painted)
            graph.mouseDown(with: mouse(.leftMouseDown, at: top, in: graph))
            graph.mouseUp(with: mouse(.leftMouseUp, at: top, in: graph))
            settle()
            check("a second click frees it", !model.points.isPinned(maximum))

            graph.mouseDown(with: mouse(.leftMouseDown, at: top, in: graph))
            graph.mouseUp(with: mouse(.leftMouseUp, at: top, in: graph))
            model.select(id(1))
            settle()
            let shown = model.points.marks(of: model, plane: model.viewport.plane, size: size)
            check(
                "a fixed label stays when another curve is chosen",
                shown.contains { $0.id == id(0) && model.points.isPinned($0) }
                    && !shown.contains {
                        $0.id == id(0) && $0.otherID == nil && !model.points.isPinned($0)
                    },
                "\(shown.map { "\($0.title) \($0.coordinates)" })")
            check(
                "which shows its own points: one place can be two kinds",
                shown.contains { $0.id == id(1) && $0.title == "Minimum · Zero" },
                "\(shown.map { "\($0.title) \($0.coordinates)" })")
            for mark in shown where model.points.isPinned(mark) { model.points.togglePin(mark) }
            model.select(id(0))
        }

        // Dragging on the curve moves a point along it; the graph stays.
        plane = model.viewport.plane
        graph.mouseDown(with: mouse(.leftMouseDown, at: onCurve, in: graph))
        graph.mouseDragged(with: mouse(.leftMouseDragged, at: along, in: graph))
        settle()
        let traced = graph.hover?.location.flatMap {
            HoverInfo.find(
                model, plane: model.viewport.plane, size: size, at: $0, traced: graph.hover?.traced)
        }
        check(
            "dragging on a curve moves a point along it",
            model.viewport.plane == plane && graph.hover?.traced == id(0)
                && traced?.text == "f(1.5) = −1.125" && traced?.second == "f′(1.5) = 3.75",
            traced?.text ?? "nothing")
        graph.mouseUp(with: mouse(.leftMouseUp, at: along, in: graph))
        check("and lets go of it", graph.hover?.traced == nil && model.selectedID == id(0))

        graph.mouseDown(with: mouse(.leftMouseDown, at: elsewhere, in: graph))
        graph.mouseUp(with: mouse(.leftMouseUp, at: elsewhere, in: graph))
        settle()
        check("a click beside the curves chooses none", model.selectedID == nil)
        let all = model.points.marks(of: model, plane: model.viewport.plane, size: size)
        check(
            "then all curves have their points marked",
            all.contains { $0.id == id(1) && $0.kinds.contains(.minimum) },
            "\(all.map { "\($0.title) \($0.coordinates)" })")

        model.zoomToFit()
        settle()
        let fitted = model.viewport.plane
        check(
            "Zoom to Fit shows y = 100x² from top to bottom",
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

        // At each step of a slider, the curves and all their points are found again.
        open([
            "a = 1", "f(x) = a x^3 - 3x", "g(x) = sin(a x)", "h(x) = x^2 - a", "y = a/x",
            "k(x) = e^(a x) - 2", "",
        ])
        settle()
        model.select(nil)
        // The maximum of f(x) = a x^3 - 3x is at (-1/√a, 2/√a): its label is fixed, and follows it.
        let top = model.points.marks(of: model, plane: model.viewport.plane, size: size).first {
            $0.id == id(1) && $0.kinds.contains(.maximum)
        }
        if let top { model.points.togglePin(top) }
        model.slideStarted(id(0))
        let slides = 60
        let started = Date()
        for step in 0..<slides {
            model.slide(id(0), to: 1 + Double(step + 1) / 100)
            host.layoutSubtreeIfNeeded()
            host.display()
        }
        model.slideEnded(id(0))
        let slid = Date().timeIntervalSince(started) * 1000 / Double(slides)
        let found = model.points.marks(of: model, plane: model.viewport.plane, size: size)
        check(
            "a slider moves the points", texts[safe: 0] == "a = 1.6" && found.count > 20,
            "\(texts.first ?? ""), \(found.count) points")
        let followed = found.first { $0.id == id(1) && model.points.isPinned($0) }
        check(
            "and a fixed label follows its point",
            top.map { abs($0.x + 1) < 1e-9 && abs($0.y - 2) < 1e-9 } == true
                && followed.map {
                    abs($0.x + 1 / 1.6.squareRoot()) < 1e-6
                        && abs($0.y - 2 / 1.6.squareRoot()) < 1e-6
                } == true,
            followed.map { "\($0.title) \($0.coordinates)" } ?? "no fixed label")
        print(String(format: "      %.1f ms for each step of a slider, with 5 curves", slid))
    }

    // MARK: Many curves

    func hiding() {
        open(["f(x) = x^2 - 2", "g(x) = x/2", "x^2 = 3", "int(f(x), 0, 1)", "y = 100x^2", ""])
        guard let size = graphView?.bounds.size, let first = field(0) else {
            check("the window has a graph and lines", false)
            return
        }
        model.select(nil)
        func drawn() -> [Int] {
            model.curves.curves(of: model, plane: model.viewport.plane, size: size).map(\.id)
        }
        func marks() -> [PointCache.Mark] {
            model.points.marks(of: model, plane: model.viewport.plane, size: size)
        }
        func isMarked(_ id: Int) -> Bool { marks().contains { $0.id == id || $0.otherID == id } }
        showFarAway()
        let dot = CGPoint(x: 17, y: first.convert(first.bounds, to: host).midY)
        func clickDot() {
            window.sendEvent(mouse(.leftMouseDown, at: dot, in: host))
            window.sendEvent(mouse(.leftMouseUp, at: dot, in: host))
            settle(0.3)
        }
        let before = drawn()
        let areas = model.lines[safe: 3]?.resultText
        clickDot()
        check(
            "a click on the dot of a line hides its curve",
            before.contains(id(0)) && drawn() == before.filter { $0 != id(0) }, "\(drawn())")
        check("and its points and crossings", !isMarked(id(0)) && isMarked(id(1)))
        check(
            "the other lines still use it",
            areas?.isEmpty == false && model.lines[safe: 3]?.resultText == areas
                && model.shades.drawn(of: model, plane: model.viewport.plane, size: size).count == 1
        )
        check("this is a step to undo", model.undoName == "Hide on Graph", model.undoName)
        clickDot()
        check("the next click shows it again", drawn() == before && isMarked(id(0)))
        window.orderOut(nil)
        model.undo()
        model.undo()
        check("two steps are undone", drawn() == before && model.undoName == nil, model.undoName)
        model.redo()
        check("and one is done again", !drawn().contains(id(0)))

        model.toggleHidden(id(2))
        model.toggleHidden(id(3))
        check(
            "the lines of an equation and the area of an integral can be hidden, too",
            SolutionLine.lines(of: model, plane: model.viewport.plane, size: size).isEmpty
                && model.shades.drawn(of: model, plane: model.viewport.plane, size: size).isEmpty)
        model.toggleHidden(id(4))
        model.zoomToFit()
        let shown = model.viewport.plane.yRange(in: size)
        check("Zoom to Fit leaves out what is hidden", shown.upperBound < 10, "\(shown)")
        model.standardView()
        model.saveNow()
        let again = SheetModel(storage: Storage(folder: folder))
        check(
            "what is hidden is saved",
            again.entries.map(\.hidden) == model.entries.map(\.hidden)
                && again.entries.filter(\.hidden).count == 4,
            "\(again.entries.map(\.hidden))")

        model.showAll()
        check(
            "Show All shows everything",
            drawn() == before && model.entries.allSatisfy { !$0.hidden })
        model.hideOthers(than: Drawing(id: id(1)))
        check("Hide All Others shows one curve", drawn() == [id(1)], "\(drawn())")
        model.undo()
        check("in one step", drawn() == before)

        model.requestFocus(id(1), caret: .end)
        settle()
        model.addDerivative()
        settle()
        model.toggleHidden(id(2))
        model.requestFocus(id(1), caret: .end)
        settle()
        model.addDerivative()
        settle()
        check(
            "⌘D shows a derivative that is there, but hidden",
            texts[safe: 2] == "g'(x)" && texts[safe: 3] == "x^2 = 3" && cursorLine == id(2)
                && drawn().contains(id(2)),
            "\(texts)")
        model.toggleHidden(id(2))
        for _ in 0..<5 { pressBackspace() }
        type("x")
        check(
            "what is written on an emptied line is shown",
            texts[safe: 2] == "x" && drawn().contains(id(2)), texts[safe: 2])
        pressEscape()

        manyCurves()
    }

    /// The names and the points of seven curves.
    private func manyCurves() {
        open([
            "f(x) = x^2 - 2", "g(x) = sin(2x)", "h(x) = x^3/4 - x", "p(x) = 2 - x/2",
            "q(x) = cos(x)", "r(x) = e^(-x^2)", "u(x) = ln(x)", "",
        ])
        guard let size = graphView?.bounds.size else { return }
        model.select(nil)
        settleGraph()
        let plane = model.viewport.plane
        let curves = model.curves.curves(of: model, plane: plane, size: size)
        let marks = model.points.marks(of: model, plane: plane, size: size)
        let points = marks.map { plane.point($0.x, $0.y, in: size) }
        let names = model.namePlaces.frames
        check("each of seven curves has its name", names.count == 7, "\(names.count)")
        check(
            "no name lies on a curve",
            !names.values.contains { frame in
                curves.contains { $0.pieces.joined().contains { frame.contains($0) } }
            })
        check(
            "on a marked point, or on another name",
            !names.values.contains { frame in points.contains { frame.contains($0) } }
                && !names.contains { a in
                    names.contains { a.key != $0.key && a.value.intersects($0.value) }
                })
        let painter = GraphPainter(
            model: model, plane: plane, theme: Theme(dark: false), size: size)
        let beads = painter.beads(marks, curves: curves.count)
        let places = beads.map { plane.point($0.mark.x, $0.mark.y, in: size) }
        check(
            "many points are small dots, and none lies on another",
            beads.count > 20 && beads.allSatisfy(\.small)
                && !places.indices.contains { i in
                    places[..<i].contains { hypot($0.x - places[i].x, $0.y - places[i].y) < 6 }
                },
            "\(beads.count) of \(marks.count)")
        model.select(id(0))
        let chosen = model.points.marks(of: model, plane: plane, size: size)
        check(
            "the points of a chosen curve are large, and all of them",
            painter.beads(chosen, curves: curves.count).filter { !$0.small }.count == chosen.count
                && !chosen.isEmpty)

        open(["f(x) = x^2 - 2", "g(x) = x/2", ""])
        settleGraph()
        let old = model.namePlaces.frames
        model.viewport.plane.move(dx: -20, dy: 10)
        settleGraph()
        let new = model.namePlaces.frames
        check(
            "the names move with their curves",
            old.count == 2
                && old.allSatisfy { key, frame in
                    new[key].map {
                        abs($0.minX - frame.minX + 20) < 1.5 && abs($0.minY - frame.minY - 10) < 4
                    } ?? false
                }, "\(old) → \(new)")
    }

    // MARK: Saving

    var file: URL { folder.appendingPathComponent("Sheet.json") }

    func saving() {
        open(["r = 2", "y = r x", "sin(π +"])
        model.setDegrees(true)
        model.viewport.plane.move(dx: 10, dy: 0)
        model.saveNow()
        check("the sheet is saved", FileManager.default.fileExists(atPath: file.path))
        let again = SheetModel(storage: Storage(folder: folder))
        check(
            "it opens again with the same lines, colors, angles and view",
            again.entries.map(\.text) == texts
                && again.entries.map(\.color) == model.entries.map(\.color)
                && again.degrees && again.viewport.plane == model.viewport.plane,
            "\(again.entries.map(\.text))")
        try? #"{"version": 1, "lines": [{"text": "x+"}]}"#
            .write(to: file, atomically: true, encoding: .utf8)
        let older = SheetModel(storage: Storage(folder: folder))
        check(
            "so does a file without colors, angles and view",
            older.entries.map(\.text) == ["x+", ""] && !older.degrees,
            "\(older.entries.map(\.text))")
        unreadable()
        endsCalc()
        notSaved()
        locked()
    }

    /// What was in the place of the sheet and could not be read, under its new name.
    private func aside() -> [URL] {
        let all = try? FileManager.default.contentsOfDirectory(
            at: folder, includingPropertiesForKeys: nil)
        return (all ?? []).filter { $0.lastPathComponent.hasPrefix("Sheet (could not be opened") }
    }

    func text(_ url: URL?) -> String? {
        url.flatMap { try? String(contentsOf: $0, encoding: .utf8) }
    }

    private func unreadable() {
        let files = FileManager.default
        let newer = #"{"version": 3, "lines": [{"text": "r = 7"}]}"#
        for (what, content) in [
            ("a file that cannot be read", "not a sheet"), ("one of a newer Calc", newer),
        ] {
            for old in aside() { try? files.removeItem(at: old) }
            try? content.write(to: file, atomically: true, encoding: .utf8)
            let fresh = SheetModel(storage: Storage(folder: folder))
            check(
                "\(what) is kept under another name",
                aside().count == 1 && text(aside().first) == content, "\(aside())")
            check(
                "and the window starts with the first sheet",
                Array(fresh.entries.map(\.text).prefix(SheetModel.welcome.count))
                    == SheetModel.welcome && fresh.saveFailure == nil)
            fresh.saveNow()
            let saved = (try? Data(contentsOf: file)).flatMap {
                try? JSONDecoder().decode(SavedSheet.self, from: $0)
            }
            check(
                "the next save writes a new file", saved?.lines.count == SheetModel.welcome.count)
        }
        for old in aside() + [file] { try? files.removeItem(at: old) }
        try? files.createDirectory(at: file, withIntermediateDirectories: true)
        try? "mine".write(
            to: file.appendingPathComponent("a file"), atomically: true, encoding: .utf8)
        let fresh = SheetModel(storage: Storage(folder: folder))
        check(
            "a folder in the place of the sheet is kept too, with what is in it",
            text(aside().first?.appendingPathComponent("a file")) == "mine" && fresh.saveNow(),
            "\(aside())")
        for old in aside() { try? files.removeItem(at: old) }
    }

    /// A sheet that ends Calc while it is opened, because of a mistake in Calc.
    private func endsCalc() {
        let files = FileManager.default
        let counted = folder.appendingPathComponent("Opening.txt")
        open(["r = 5"])
        model.saveNow()
        let old = text(file)
        func start() -> SheetModel { SheetModel(storage: Storage(folder: folder).starting()) }
        var starts: [[String]] = []
        for _ in 0..<2 { starts.append(start().entries.map(\.text)) }  // each ends at once
        check(
            "after a start that has ended too early, the sheet opens as before",
            starts == [["r = 5", ""], ["r = 5", ""]] && text(counted) == "2", "\(starts)")
        show(start())
        check(
            "after two of them, Calc starts with the first sheet, and keeps the other one",
            Array(texts.prefix(SheetModel.welcome.count)) == SheetModel.welcome
                && old != nil && text(aside().first) == old
                && !files.fileExists(atPath: counted.path), "\(texts), \(aside())")
        func top() -> CGFloat { field(0).map { $0.convert($0.bounds, to: host).minY } ?? 0 }
        let low = top()
        let said = model.asideSheet?.lastPathComponent
        model.closeAsideNote()
        settle()
        check(
            "a note above the lines says so, until one closes it",
            said != nil && said == aside().first?.lastPathComponent && top() < low - 40,
            "\(said ?? "nothing"), \(low) → \(top())")
        for old in aside() { try? files.removeItem(at: old) }

        model.saveNow()
        model = start()
        let count = text(counted)
        NotificationCenter.default.post(name: NSApplication.willTerminateNotification, object: nil)
        check(
            "a start that the user ends does not count",
            count == "1" && !files.fileExists(atPath: counted.path), count)
    }

    /// Takes away the right to use the folder, or gives it back.
    private func allow(_ rights: Int) {
        try? FileManager.default.setAttributes(
            [.posixPermissions: rights], ofItemAtPath: folder.path)
    }

    /// When the sheet cannot be saved, the window says so, and quitting asks first.
    private func notSaved() {
        open(["r = 2", "y = r x"])
        model.saveNow()
        let delegate = AppDelegate(sheets)
        var asked: [String?] = []
        var answer = AppDelegate.Answer.stay
        delegate.ask = {
            asked.append($0[0].saveFailure)
            return answer
        }
        var opened = 0
        delegate.openWindow = { _ in opened += 1 }
        func quit() -> NSApplication.TerminateReply { delegate.applicationShouldTerminate(.shared) }
        func top() -> CGFloat { field(0).map { $0.convert($0.bounds, to: host).minY } ?? 0 }
        let quiet = top()

        allow(0o500)
        defer { allow(0o700) }
        let before = text(file)
        model.viewport.plane.move(dx: 10, dy: 0)
        check(
            "quitting asks nothing if only the place of the graph cannot be saved",
            quit() == .terminateNow && asked.isEmpty)
        model.requestFocus(id(1), caret: .end)
        settle()
        type("+1")
        settle(1)
        check(
            "a note above the lines says that the sheet cannot be saved",
            model.saveFailure?.isEmpty == false && top() > quiet + 40,
            "\(model.saveFailure ?? "no failure"), \(top() - quiet) lower")
        check(
            "the old file and the lines are as they were",
            before != nil && text(file) == before && texts == ["r = 2", "y = r x+1", ""]
                && model.undoName != nil, "\(texts)")
        check("quitting asks first", quit() == .terminateCancel && asked == [model.saveFailure])
        settle()
        check("and the window stays, or comes back", opened == 1)
        answer = .copyAndQuit
        pasteboard.clearContents()
        check(
            "Copy All Lines and Quit does both",
            quit() == .terminateNow && pasteboard.string(forType: .string) == "r = 2\ny = r x+1",
            pasteboard.string(forType: .string))
        answer = .quit
        check("Quit Anyway quits", quit() == .terminateNow && asked.count == 3)

        allow(0o700)
        NotificationCenter.default.post(
            name: NSApplication.didBecomeActiveNotification, object: nil)
        settle()
        check(
            "when one comes back to Calc and it works again, the sheet is saved and the note goes",
            model.saveFailure == nil && abs(top() - quiet) < 1
                && SheetModel(storage: Storage(folder: folder)).entries.map(\.text) == texts,
            "\(model.saveFailure ?? "no failure"), \(top() - quiet) lower")
        check("then quitting asks nothing", quit() == .terminateNow && asked.count == 3)
    }

    /// Calc starts while it may not look into its folder: there can be a sheet in it.
    private func locked() {
        let old = text(file)
        allow(0)
        let blocked = SheetModel(storage: Storage(folder: folder))
        let said = blocked.saveFailure
        let saved = blocked.saveNow()
        allow(0o700)
        check(
            "a folder that Calc may not use is said at once",
            said?.isEmpty == false && !saved && old != nil && text(file) == old, said)
        check(
            "and the sheet in it is kept when the folder can be used again",
            blocked.saveNow() && blocked.saveFailure == nil && text(aside().first) == old
                && text(file)?.contains(SheetModel.welcome[0]) == true, "\(aside())")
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
        model.requestFocus(id(0), caret: .end)
        settle(0.3)
        check(
            "nor while it has the cursor", abs((graphView?.bounds.width ?? 0) - expected) < 1.5,
            "\(graphView?.bounds.width ?? 0)")

        // A sheet that is longer than the window
        open((0..<40).map { "a\($0) = \($0)/7" } + [""], height: 500)
        settle(0.3)
        func inSight() -> Bool {
            guard let field, let caret = field.caretRect else { return false }
            return field.visibleRect.contains(caret.insetBy(dx: 1, dy: 1))
        }
        check("a long sheet opens at its end, with the cursor", cursorLine == id(40) && inSight())
        model.requestFocus(id(8), caret: .end)  // at the lower edge of the window
        settle(0.3)
        type("/2/3")
        settle(0.3)
        check("a line that grows at the edge of the window stays in sight", inSight())
        for _ in 0..<3 {
            pressReturn()
            type("1/3")
        }
        settle(0.3)
        check("and so do new lines", inSight(), "\(field?.caretRect ?? .zero)")
        let sheet = field?.enclosingScrollView
        sheet?.contentView.scroll(to: .zero)
        settle(0.3)
        let away = !inSight()
        type("4")
        settle(0.3)
        check("typing scrolls back to the cursor", away && inSight())

        open([long, "y = x"])
        window.setContentSize(NSSize(width: 600, height: 700))
        settle(0.3)
        let frame = graphView.map { $0.convert($0.bounds, to: nil) } ?? .zero
        check(
            "a narrow window shows the graph under the sheet",
            abs(frame.width - 600) < 1.5 && frame.maxY < 360, "\(frame)")
        window.close()
    }
}

extension Array {
    /// The element at `i`, or nil if there is none: in a check, a line that is missing makes the
    /// check fail, and the test goes on.
    subscript(safe i: Int) -> Element? { indices.contains(i) ? self[i] : nil }
}
