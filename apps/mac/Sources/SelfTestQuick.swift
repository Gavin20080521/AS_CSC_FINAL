// The checks of Quick Calc (docs/07-mac-app.md, section 3, step 24): `Calc --self-test quick` runs
// only these. Its window is transparent and never gets the keyboard, so that it does not disturb
// whoever uses the Mac. The menus are checked in the part "app" (SelfTestApp.swift).
import AppKit
import SwiftUI

extension SelfTestRun {
    private var place: URL { folder.appendingPathComponent("quick", isDirectory: true) }
    private var quick: QuickCalc { small! }
    private var panel: QuickPanel? { quick.panel }
    private var large: SheetModel { sheets.current }
    private var results: [String] { model.lines.map(\.resultText) }

    /// Starts Calc with what is in the folder.
    private func start() {
        show(Sheets(folder: place))
        showFarAway()
        let quick = QuickCalc(sheets)
        quick.showLargeWindow = { [weak self] in self?.shown += 1 }
        small = quick
    }

    /// Opens the small window. It is the one that is worked on then.
    private func openQuick() {
        quick.toggle()
        small = quick
        settle(0.3)
    }

    private func write(_ texts: [String], to model: SheetModel) {
        model.clear()
        model.paste(texts.joined(separator: "\n"))
        settle()
    }

    private var copied: String { pasteboard.string(forType: .string) ?? "nothing" }
    private func copy() {
        pasteboard.clearContents()
        _ = window.firstResponder?.tryToPerform(#selector(LineView.copy(_:)), with: nil)
        settle()
    }

    /// The list that reaches beyond the small window
    private var list: ListPanel? { panel?.childWindows?.compactMap { $0 as? ListPanel }.first }
    /// Where it is on the screen, without the shadow
    private var listFrame: CGRect {
        list.map { $0.convertToScreen($0.content.frame) } ?? .zero
    }
    private var isListClear: Bool { list.map { !$0.frame.isEmpty && !listFrame.isEmpty } ?? false }

    private func click(_ view: NSView, _ point: CGPoint) {
        view.mouseDown(with: mouse(.leftMouseDown, at: point, in: view))
        view.mouseUp(with: mouse(.leftMouseUp, at: point, in: view))
        settle(0.2)
    }

    func quickCalc() {
        NSWindow.leaveNoTraces()
        try? FileManager.default.removeItem(at: place)
        defer {
            quick.close()
            try? FileManager.default.removeItem(at: place)
        }
        opening()
        copyingFromQuick()
        places()
        listsBeyond()
        draft()
        borrowing()
        expanding()
        cannotOpen()
        shortcuts()
    }

    private func opening() {
        start()
        check(
            "nothing of Quick Calc is there before it is opened",
            !quick.isOpen && panel == nil
                && !FileManager.default.fileExists(
                    atPath: place.appendingPathComponent("Quick.json").path)
        )
        quick.toggle()
        small = quick
        type("2+3")
        check(
            "⌃⌥C opens it, and the next keys are for its empty line",
            quick.isOpen && texts == ["2+3", ""] && results.first == "5", "\(texts)")
        check(
            "the sheet in the large window stays as it is",
            large.entries.map(\.text) == SheetModel.welcome + [""])
        check(
            "it has no graph, and the sheet no dots, and no slider",
            !model.hasGraph && graphView == nil)
        quick.lostKeyboard()
        check("it stays open when one writes somewhere else", quick.isOpen)
        quick.toggle()
        check("⌃⌥C gives it the keyboard again", quick.isOpen && quick.hasKeyboard)
        quick.toggle()
        check("and closes it the next time", !quick.isOpen && !quick.hasKeyboard)
        openQuick()
        check(
            "the next time it has the same lines, and the cursor in the empty one at the end",
            texts == ["2+3", ""] && cursorLine == id(1), "\(texts), \(cursorLine ?? 0)")
        pressEscape()
        check("Esc closes it", !quick.isOpen)
        openQuick()
        window.makeFirstResponder(nil)
        window.cancelOperation(nil)
        check("also while no line has the cursor", !quick.isOpen)
        openQuick()
        window.performClose(nil)
        check("and so does ⌘W", !quick.isOpen)
    }

    private func copyingFromQuick() {
        openQuick()
        type("1/3+1/4")
        copy()
        check(
            "⌘C copies the result and closes the window",
            copied == "0.5833333333" && !quick.isOpen, copied)
        openQuick()
        check("there is a new empty line then", texts.last == "" && cursorLine == id(2))
        copy()
        check(
            "⌘C in the empty line copies the result above it",
            copied == "0.5833333333" && !quick.isOpen, copied)
        openQuick()
        model.requestFocus(id(0), caret: .end)
        settle()
        pressLeft(.shift)
        copy()
        check("what is selected is copied alone, and the window stays", copied == "3", copied)
        check("it is still open", quick.isOpen)
        let item = model.copyMenu(of: id(1)).items.first as? ActionItem
        item.map { _ = $0.target?.perform($0.action, with: $0) }
        check("and so it is with the ⧉", copied == "0.5833333333" && quick.isOpen, copied)
    }

    private func places() {
        quick.close()
        sheets.remembered.state.quick = nil
        let screen = NSScreen.main?.visibleFrame ?? .zero
        openQuick()
        check(
            "the first time it is at the upper right of the screen",
            screen.contains(window.frame) && window.frame.midX > screen.midX
                && window.frame.midY > screen.midY
                && window.frame.size == CGSize(width: 400, height: 231),
            "\(window.frame) in \(screen)")
        var frame = window.frame
        frame = CGRect(x: screen.minX + 90, y: screen.minY + 260, width: 460, height: 300)
        window.setFrame(frame, display: true)
        quick.close()
        openQuick()
        check("then where it was, and as large", window.frame == frame, "\(window.frame)")
        let saved = SavedState(in: place).quick
        check("Calc remembers that", saved?.width == 460 && saved?.height == 300)

        let small = CGRect(x: 2000, y: -300, width: 800, height: 500)
        let moved = (saved ?? QuickPlace()).frame(on: small)
        check(
            "on another screen it is at the same place, and all of it is there",
            small.contains(moved) && moved.midX < small.midX, "\(moved)")
        var corner = QuickPlace(CGRect(x: 1100, y: 0, width: 400, height: 231), on: screen)
        corner.width = 5000
        check(
            "a window that would be too large for the screen gets smaller",
            screen.contains(corner.frame(on: screen)), "\(corner.frame(on: screen))")

        let keys = QuickCalcView.keys(model.keypad, width: 460).size.height
        model.toggleKeypad()
        settle(0.3)
        check(
            "the keypad makes it higher, and the lines stay where they are",
            window.frame.maxY == frame.maxY && abs(window.frame.height - 300 - keys) < 1,
            "\(window.frame), \(keys)")
        let pressed = Offscreen.views(KeyGrid.self, in: host).first
        let seven = pressed?.content.places.first { $0.key.name == "7" }
        if let pressed, let seven {
            click(pressed, CGPoint(x: seven.frame.midX, y: seven.frame.midY))
        }
        check("its keys type into the line", texts.last == "" && texts.contains("7"), "\(texts)")
        quick.close()
        openQuick()
        check(
            "it is the same after it was closed",
            abs(window.frame.height - 300 - keys) < 1 && window.frame.maxY == frame.maxY)
        model.toggleKeypad()
        settle(0.3)
        check(
            "without the keypad it is as high as before", window.frame == frame, "\(window.frame)")
        frame.origin.y = screen.minY + 10
        window.setFrame(frame, display: true)
        model.toggleKeypad()
        settle(0.3)
        check(
            "at the lower edge of the screen it goes up for the keypad",
            screen.contains(window.frame), "\(window.frame)")
        model.toggleKeypad()
        settle(0.3)
        check("and down again", window.frame == frame, "\(window.frame)")
    }

    private func listsBeyond() {
        quick.close()
        sheets.remembered.state.quick = nil
        openQuick()
        type("si")
        settle(0.3)
        check(
            "the list of names reaches beyond the window",
            isListClear && listFrame.minX >= window.frame.minX, "\(listFrame)")
        pressTab()
        check("Tab takes a name", texts.contains("sin()") && list == nil, "\(texts)")
        type("si")
        settle(0.3)
        pressEscape()
        check("Esc closes the list first", list == nil && quick.isOpen)
        model.undo()
        model.undo()
        model.toggleKeypad()
        settle(0.3)
        model.keypad.showsFunctions = true
        settle(0.5)
        check(
            "the list of functions is beside the window: the lines and the keys stay in sight",
            isListClear && !listFrame.intersects(window.frame), "\(listFrame), \(window.frame)")
        let grid = list.flatMap { Offscreen.views(KeyGrid.self, in: $0.content).first }
        if let grid, let key = grid.content.places.first(where: { $0.key.typed == ["ln("] }) {
            click(grid, CGPoint(x: key.frame.midX, y: key.frame.midY))
        }
        check(
            "a function there is typed into the line, and the list is gone",
            list == nil && texts.contains { $0.hasPrefix("ln(") || $0.hasSuffix("ln()") },
            "\(texts)")
        model.keypad.showsFunctions = true
        settle(0.3)
        quick.lostKeyboard()
        settle(0.3)
        check("a list is closed when one works somewhere else", list == nil && quick.isOpen)
        quick.gotKeyboard()
        model.showMatrixSizes()
        settle(0.3)
        check("the sizes of a matrix are under the bar", isListClear)
        model.closeMatrixSizes()
        model.toggleKeypad()
        settle(0.3)
    }

    private func draft() {
        write(["x^2=2", "3!"], to: model)
        quick.close()
        let saved = (try? Data(contentsOf: place.appendingPathComponent("Quick.json")))
            .flatMap(SavedSheet.init(from:))
        check("its lines are saved", saved?.lines.map(\.text) == ["x^2=2", "3!"])
        sheets.openList()
        check("its sheet is not in the list of sheets", sheets.list?.rows.count == 1)
        sheets.closeList()
        start()
        openQuick()
        check("and there again when Calc was ended", texts == ["x^2=2", "3!", ""], "\(texts)")
        quick.clear()
        settle()
        check("the trash can takes all of them away", texts == [""], "\(texts)")
        model.undo()
        settle()
        check("⌘Z brings them back", texts == ["x^2=2", "3!", ""], "\(texts)")
        quick.clear()
        quick.close()
        large.setDegrees(true)
        openQuick()
        type("sin(30")
        check(
            "an empty one reads angles as the large window does", results.first == "1/2 = 0.5",
            "\(results)")
        quick.close()
        large.setDegrees(false)
        openQuick()
        check("and with lines it stays as it is", model.degrees && results.first == "1/2 = 0.5")
        quick.clear()
        quick.close()
    }

    private func borrowing() {
        write(["v0=12", "h(t)=v0 t-4.9t^2"], to: large)
        openQuick()
        type("h(1)")
        settle(1)
        let borrowed = model.borrowed[id(0)]
        check(
            "a name that only the large window has gets a button",
            borrowed?.lines == ["v0=12", "h(t)=v0 t-4.9t^2"]
                && borrowed?.title == "v0=12 and h(t)= …", "\(String(describing: borrowed))")
        check("nothing is there without a click", texts == ["h(1)", ""], "\(texts)")
        model.takeBorrowed(for: id(0))
        settle()
        check(
            "the button brings the lines, above the one that needs them",
            texts == ["v0=12", "h(t)=v0 t-4.9t^2", "h(1)", ""] && results[2] == "7.1",
            "\(texts), \(results)")
        check("then there is no button any more", model.borrowed.isEmpty)
        model.undo()
        settle()
        check("one ⌘Z takes them away", texts == ["h(1)", ""], "\(texts)")
        write(["a=1"], to: large)
        quick.lostKeyboard()
        quick.gotKeyboard()
        check("what the large window has no more is not offered", model.borrowed.isEmpty)
        quick.clear()
        quick.close()
    }

    private func expanding() {
        openQuick()
        type("y=x^2")
        let before = sheets.opened.count
        shown = 0
        quick.expand()
        settle(0.3)
        check(
            "⤢ makes a new sheet in the large window out of the lines",
            large.entries.map(\.text) == ["y=x^2", ""] && large.lines.first?.isDrawn == true
                && sheets.opened.count == before + 1 && shown == 1,
            "\(large.entries.map(\.text)), \(shown)")
        check("the small window is closed and empty", !quick.isOpen && model.isBlank)
        openQuick()
        model.undo()
        settle()
        check("⌘Z brings the lines back there", texts == ["y=x^2", ""], "\(texts)")
        quick.clear()
        quick.expand()
        check(
            "without lines, ⤢ only opens the large window",
            shown == 2 && sheets.opened.count == before + 1)
    }

    /// Which keys can be the shortcut, as one types them in the settings
    private func shortcuts() {
        func typed(_ key: String, _ code: UInt16, _ flags: NSEvent.ModifierFlags) -> Shortcut.Typed
        {
            Shortcut.typed(
                NSEvent.keyEvent(
                    with: .keyDown, location: .zero, modifierFlags: flags, timestamp: 0,
                    windowNumber: 0, context: nil, characters: key,
                    charactersIgnoringModifiers: key, isARepeat: false, keyCode: code)!)
        }
        func text(_ typed: Shortcut.Typed) -> String? {
            if case .shortcut(let shortcut) = typed { return shortcut.text }
            return nil
        }
        check("⌃⌥C is one", typed("c", 8, [.control, .option]) == .shortcut(.standard))
        check(
            "and so are other letters with two of ⌃⌥⌘",
            text(typed("K", 40, [.command, .option, .shift])) == "⌥⇧⌘K")
        check(
            "but not a letter that types something, or does something in every app",
            ![[], .shift, .option, .command, [.command, .shift]].contains {
                text(typed("c", 8, $0)) != nil
            })
        check(
            "F6 is one alone, and an arrow with ⌃⌥",
            text(typed("\u{F709}", 97, [.function])) == "F6"
                && text(typed("\u{F700}", 126, [.control, .option, .numericPad])) == "⌃⌥↑")
        check("the menu shows a letter", Shortcut.standard.inMenu?.key == "c")
        check(
            "and nothing for no shortcut", Shortcut.none.inMenu == nil && Shortcut.none.text == "")
    }

    /// A file that Calc cannot read is kept.
    private func cannotOpen() {
        let file = place.appendingPathComponent("Quick.json")
        try? "broken".write(to: file, atomically: true, encoding: .utf8)
        start()
        openQuick()
        let names = (try? FileManager.default.contentsOfDirectory(atPath: place.path)) ?? []
        check(
            "a file that cannot be read has another name then, and the window says so",
            model.asideSheet != nil && names.contains { $0.hasPrefix("Quick Calc (could not be") }
                && texts == [""], "\(names)")
        quick.close()
    }
}
