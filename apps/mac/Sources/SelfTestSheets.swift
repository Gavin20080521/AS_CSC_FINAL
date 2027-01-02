// The checks of several sheets (docs/07-mac-app.md, section 3, step 24), with real clicks in the
// list: `Calc --self-test sheets` runs only these. Files go to a Trash of its own.
import AppKit
import SwiftUI

extension SelfTestRun {
    private var place: URL { folder.appendingPathComponent("several", isDirectory: true) }
    private var bin: URL { folder.appendingPathComponent("Trash", isDirectory: true) }

    /// Starts Calc with the sheets that are in the folder.
    private func start() {
        let sheets = Sheets(folder: place)
        sheets.trash = { [bin] file in
            try FileManager.default.createDirectory(at: bin, withIntermediateDirectories: true)
            let place = bin.appendingPathComponent(file.lastPathComponent)
            try FileManager.default.moveItem(at: file, to: place)
            return place
        }
        sheets.tell = { [weak self] in self?.check("no error", false, "\($0)") }
        show(sheets)
        showFarAway()
    }

    /// Quits Calc.
    private func quit() {
        NotificationCenter.default.post(name: NSApplication.willTerminateNotification, object: nil)
    }

    private func names(in folder: URL) -> [String] {
        let all = try? FileManager.default.contentsOfDirectory(atPath: folder.path)
        return (all ?? []).sorted()
    }
    private var files: [String] { names(in: place.appendingPathComponent("Sheets")) }
    private var titles: [String] { sheets.list?.rows.map(\.title) ?? [] }

    private func write(_ text: String, _ name: String, age: TimeInterval = 0) {
        let file = place.appendingPathComponent(name)
        try? FileManager.default.createDirectory(
            at: file.deletingLastPathComponent(), withIntermediateDirectories: true)
        try? text.write(to: file, atomically: true, encoding: .utf8)
        Storage(folder: place, name: name).changed = Date().addingTimeInterval(-age)
    }

    // MARK: Clicks

    private var button: CGRect {
        guard let graphView else { return .zero }
        return graphView.convert(
            SheetButton.frame(model.title, in: graphView.bounds.size), to: host)
    }
    private func clickButton() { click(CGPoint(x: button.midX, y: button.midY)) }

    /// A point in row i of the list; -1 is New Sheet.
    private func point(_ i: Int, x: CGFloat = 200) -> CGPoint {
        let y = i < 0 ? 18 : 42 + 54 * CGFloat(i) + 27
        return CGPoint(x: button.minX + x, y: button.maxY + 5 + y)
    }
    private func name(_ i: Int) -> CGPoint {
        let middle = point(i, x: 30)
        return CGPoint(x: middle.x, y: middle.y - 11)
    }
    private func preview(_ i: Int) -> CGPoint {
        let middle = point(i)
        return CGPoint(x: middle.x, y: middle.y + 10)
    }

    private func choose(_ title: String, in menu: NSMenu) {
        guard let item = menu.items.first(where: { $0.title == title }), let action = item.action
        else { return check("there is \(title) in the menu", false) }
        NSApp.sendAction(action, to: item.target, from: item)
        settle(0.2)
    }

    // MARK: The checks

    func severalSheets() {
        defer {
            window.orderOut(nil)
            for folder in [place, bin] { try? FileManager.default.removeItem(at: folder) }
        }
        write(
            #"{"version": 1, "lines": [{"text": "f(x)=x^2"}, {"text": "f(3)"}], "keypad": true}"#,
            "Sheet.json", age: 90000)
        start()
        check(
            "the sheet from before there were several is the one in the window, with the keypad",
            texts == ["f(x)=x^2", "f(3)", ""] && sheets.keypad.isOpen, "\(texts)")
        model.toggleKeypad()
        secondSheet()
        listOfSheets()
        renaming()
        copiesAndTrash()
        keysInTheList()
        blankSheets()
        unreadableSheets()
        startingAgain()
        sheetNotSaved()
        previews()
    }

    private func secondSheet() {
        model.setDegrees(true)
        model.requestFocus(id(1), caret: .end)
        settle()
        type("+1")
        pressLeft()
        let first = model!
        clickButton()
        check("a click on the name opens the list", titles == [""] && sheets.list?.selection == 0)
        click(point(-1))
        check(
            "New Sheet brings an empty one into the window, with the cursor in it",
            sheets.list == nil && texts == [""] && cursorLine == id(0) && model !== first
                && files.isEmpty, "\(texts), \(files)")
        check("angles are read as on the sheet before", model.degrees)
        type("f(x)=2x")
        pressReturn()
        type("f(3)")
        check(
            "the same name can mean something else there",
            model.lines[safe: 1]?.resultText == "6" && first.lines[safe: 1]?.resultText == "10",
            model.lines[safe: 1]?.resultText)
        settle(0.7)
        check("it is saved in a file of its own", files.count == 1, "\(files)")
    }

    private func listOfSheets() {
        let second = model!
        second.viewport.plane.move(dx: 30, dy: 0)
        let view = second.viewport.plane
        clickButton()
        check(
            "the list has both, the one that was changed last at the top",
            sheets.list?.rows.map(\.file) == ["Sheets/\(files.first ?? "")", "Sheet.json"],
            "\(sheets.list?.rows.map(\.file) ?? [])")
        click(point(1))
        check(
            "a click on the other one brings it back, with the cursor where it was",
            sheets.list == nil && texts == ["f(x)=x^2", "f(3)+1", ""] && cursorLine == id(1)
                && editing.caret == 5, "\(texts), \(editing.caret)")
        check("the graph is where it was on this sheet", model.viewport.plane != view)
        model.undo()
        settle()
        check(
            "Undo is about this sheet only",
            texts[safe: 1] == "f(3)+" && second.entries.map(\.text) == ["f(x)=2x", "f(3)", ""],
            "\(texts)")
        model.redo()
        clickButton()
        click(CGPoint(x: host.bounds.width - 60, y: host.bounds.height - 200))
        check("a click beside the list closes it", sheets.list == nil && model !== second)
        clickButton()
        click(point(0))
        check("the graph of the other one is still where it was", model.viewport.plane == view)
    }

    private func renaming() {
        clickButton()
        click(name(0))
        check(
            "a click on the name of the sheet in the window opens a field",
            sheets.list?.renamed == 0 && window.firstResponder is NSTextView)
        let typed = window.firstResponder as? NSTextView
        typed?.insertText(
            "作业 7", replacementRange: NSRange(location: NSNotFound, length: 0))
        typed?.doCommand(by: #selector(NSResponder.insertNewline(_:)))
        settle(0.2)
        check(
            "the name can be in any language, and the list stays open",
            model.title == "作业 7" && titles == ["作业 7", ""] && sheets.list?.renamed == nil,
            "\(titles)")
        check("the cursor is in the sheet again", cursorLine != nil)
        let first = Storage(folder: place)
        let date = first.changed ?? Date()
        choose("Rename…", in: sheets.menu(1))
        (window.firstResponder as? NSTextView)?.insertText(
            " a/b ", replacementRange: NSRange(location: NSNotFound, length: 0))
        click(preview(1))
        check(
            "a click elsewhere takes the name too, and it does not change the date",
            sheets.list == nil && model.title == "a/b" && texts.first == "f(x)=x^2"
                && abs(first.changed?.timeIntervalSince(date) ?? 9) < 0.01,
            "\(model.title), \(texts), \(date) → \(first.changed ?? date)")
        sheets.startRenaming()
        settle(0.2)
        let field = window.firstResponder as? NSTextView
        field?.insertText("other", replacementRange: NSRange(location: NSNotFound, length: 0))
        field?.doCommand(by: #selector(NSResponder.cancelOperation(_:)))
        settle(0.2)
        check("Esc leaves the old name", model.title == "a/b" && titles.last == "a/b", "\(titles)")
        sheets.closeList()
        settle()
    }

    private func copiesAndTrash() {
        let first = model!
        sheets.duplicate()
        settle(0.3)
        check(
            "a copy has a name of its own, and is in the window",
            model !== first && model.title == "a/b copy" && texts == first.entries.map(\.text)
                && files.count == 2, "\(model.title), \(files)")
        model.requestFocus(id(1), caret: .end)
        settle()
        type("0")
        check(
            "what changes in it does not change the first one",
            texts[safe: 1] == "f(3)+10" && first.entries[1].text == "f(3)+1", "\(texts)")
        sheets.duplicate()
        settle(0.3)
        check("a copy of a copy has the next number", model.title == "a/b copy 2", model.title)

        let copy = model!
        type("+2")
        sheets.delete()
        settle(0.3)
        check(
            "Delete puts it into the Trash under its name, and the next one is in the window",
            names(in: bin) == ["a-b copy 2.json"] && model.title == "a/b copy"
                && sheets.list?.rows.first?.trashed != nil && files.count == 2,
            "\(names(in: bin)), \(model.title), \(files)")
        click(point(0, x: 320))
        check(
            "Undo beside it brings it back, and what was undone in it can be undone",
            model === copy && names(in: bin).isEmpty && files.count == 3
                && model.undoName != nil && sheets.list != nil, "\(files), \(model.title)")
        choose("Delete", in: sheets.menu(0))
        choose("Delete", in: sheets.menu(1))
        check("two of them", names(in: bin).count == 2 && model.title == "作业 7", "\(titles)")
        // Without a window in front, no menu takes ⌘Z: the list has it.
        pressCommand("z")
        check(
            "⌘Z takes the last one back", names(in: bin) == ["a-b copy 2.json"], "\(names(in: bin))"
        )
        sheets.closeList()
        sheets.openList()
        settle(0.2)
        check(
            "what was not taken back is not in the next list",
            Set(titles) == ["a/b copy", "作业 7", "a/b"],
            "\(titles)")
        sheets.closeList()
        settle()
    }

    /// A key with ⌘, for an open list.
    private func pressCommand(_ letter: String) {
        let event = NSEvent.keyEvent(
            with: .keyDown, location: .zero, modifierFlags: .command,
            timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: window.windowNumber,
            context: nil, characters: letter, charactersIgnoringModifiers: letter,
            isARepeat: false, keyCode: 6)
        if let event { post([event]) }
        settle(0.2)
    }

    private func keysInTheList() {
        let now = model!
        sheets.openList()
        settle(0.2)
        let titles = titles
        pressKey(125, "\u{F701}")
        pressKey(125, "\u{F701}")
        pressKey(126, "\u{F700}")
        pressKey(36, "\r")
        settle(0.2)
        check(
            "the arrows and Return choose a sheet",
            sheets.list == nil && model !== now && model.title == titles[safe: 1],
            "\(titles), \(model.title)")
        sheets.openList()
        settle(0.2)
        pressKey(53, "\u{1B}")
        check("Esc closes the list", sheets.list == nil && cursorLine != nil)
        sheets.openList()
        settle(0.2)
        pressKey(0, "a")
        check("so does any other key", sheets.list == nil)
    }

    private func blankSheets() {
        let count = files.count
        sheets.newSheet()
        let blank = model!
        settle()
        sheets.newSheet()
        check("there is no second empty sheet", model === blank)
        quit()
        check("an empty sheet is there again the next time", files.count == count + 1)
        sheets.openList()
        sheets.open(1)
        settle(0.2)
        check(
            "but it goes when another one comes into the window",
            files.count == count && !sheets.opened.contains { $0 === blank }, "\(files)")
        sheets.newSheet()
        settle()
        sheets.delete()
        settle(0.2)
        check(
            "deleting an empty one leaves nothing in the Trash",
            model !== blank && !model.isBlank && names(in: bin).count == 1, "\(names(in: bin))")
        sheets.closeList()
        settle()
    }

    private func unreadableSheets() {
        write("not a sheet", "Sheets/notes.json")
        write(#"{"version": 1, "name": "Found", "lines": [{"text": "2+3"}]}"#, "Sheets/b.json")
        sheets.openList()
        settle(0.2)
        guard let i = titles.firstIndex(of: "notes.json") else {
            return check("a file that is no sheet is in the list", false, "\(titles)")
        }
        click(point(i))
        check(
            "a file that is no sheet stays as it is",
            sheets.list != nil && sheets.list?.rows[safe: i]?.canOpen == false
                && text(place.appendingPathComponent("Sheets/notes.json")) == "not a sheet"
                && sheets.menu(i).items.map(\.title) == ["Show in Finder", "Delete"],
            "\(sheets.menu(i).items.map(\.title))")
        choose("Delete", in: sheets.menu(i))
        check("and can be deleted", !files.contains("notes.json"), "\(files)")
        if let found = titles.firstIndex(of: "Found") { sheets.open(found) }
        settle(0.2)
        check("a sheet that somebody puts there is in the list", texts == ["2+3", ""], "\(texts)")
    }

    private func startingAgain() {
        quit()
        let (title, lines) = (model.title, texts)
        sheets.keypad.isOpen = true
        start()
        check(
            "the next start has the same sheet in the window, and the keypad",
            model.title == title && texts == lines && sheets.keypad.isOpen, "\(model.title)")
        model.toggleKeypad()
        // All within the time that a sheet has to show that it does not end Calc:
        sheets.openList()
        let rows = sheets.list?.rows ?? []
        for row in rows {
            sheets.openList()
            if let i = sheets.list?.rows.firstIndex(where: { $0.file == row.file }) {
                sheets.open(i)
            }
        }
        sheets.closeList()
        settle(0.2)
        check(
            "looking through them fast takes none of them for a broken one, and changes no date",
            names(in: place).filter { $0.contains("could not") }.isEmpty && rows.count > 3
                && rows.allSatisfy { row in
                    Storage(folder: place, name: row.file ?? "").changed == row.date
                }, "\(names(in: place)), \(rows.count)")
        check(
            "and a start that ends counts for the sheet in the window",
            text(place.appendingPathComponent("Opening.txt")) == "1")
        for model in sheets.opened { model.storage?.opened() }
    }

    /// The disk is full, and another sheet is in the window by then.
    private func sheetNotSaved() {
        let first = model!
        func allow(_ rights: Int) {
            for folder in [place, place.appendingPathComponent("Sheets")] {
                try? FileManager.default.setAttributes(
                    [.posixPermissions: rights], ofItemAtPath: folder.path)
            }
        }
        model.requestFocus(id(0), caret: .end)
        settle()
        allow(0o500)
        type("+1")
        sheets.newSheet()
        settle()
        let delegate = AppDelegate()
        delegate.sheets = sheets
        var asked: [SheetModel] = []
        delegate.ask = {
            asked = $0
            return .stay
        }
        let reply = delegate.applicationShouldTerminate(.shared)
        settle(0.2)
        check(
            "quitting asks about a sheet that is not in the window too, and shows it",
            reply == .terminateCancel && asked.first === first && model === first,
            "\(asked.count), \(texts)")
        allow(0o700)
        check("then it can be saved", model.saveNow() && model.saveFailure == nil)
    }

    private func previews() {
        func preview(_ lines: [SavedLine]) -> [Formula] {
            SheetList.Preview(SavedSheet(lines: lines)).formulas
        }
        let table = TypedTable(columns: [.init(heading: "t (s)"), .init(heading: "v")])
        let all = preview([
            SavedLine(text: " "), SavedLine(text: "a=1/2"),
            SavedLine(text: "", table: .init(table)),
            SavedLine(text: "b="), SavedLine(text: "5"),
        ])
        check(
            "the list shows the first three lines that are not empty",
            all.count == 3 && all[1].parts.map(\.text) == ["Table ", "t", ", ", "v"]
                && all[0].parts.contains { $0.kind == .fraction }, "\(all)")
        let now = Date(timeIntervalSince1970: 1_799_000_000)  // in the afternoon
        let day = 86400.0
        let dates = [0, 1, 2, 400].map {
            SheetListView.text(for: now.addingTimeInterval(-day * $0), now: now)
        }
        check(
            "dates are short",
            dates[0].hasSuffix("M") && dates[1] == "Yesterday"
                && dates[2].split(separator: " ").count == 2
                && dates[3].contains(", 20") && SheetListView.text(for: nil) == "Now", "\(dates)")
    }
}
