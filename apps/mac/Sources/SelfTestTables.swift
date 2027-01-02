// The checks of tables (docs/07-mac-app.md, section 3, step 22), worked with real keys and clicks.
import AppKit

extension SelfTestRun {
    /// The view of the table at line i.
    func grid(_ i: Int) -> TableGrid? {
        Offscreen.views(TableGrid.self, in: host).first { $0.tableID == id(i) }
    }

    /// The typed cells of the table at line i, a text for each column: "0 0.5 1".
    func cells(_ i: Int) -> [String] {
        model.entries[safe: i]?.table?.columns.map {
            $0.cells.map { $0.isEmpty ? "_" : $0 }.joined(separator: " ")
        } ?? []
    }
    func headings(_ i: Int) -> [String] {
        model.entries[safe: i]?.table?.columns.map(\.heading) ?? []
    }
    private func info(_ i: Int) -> TableInfo { model.table(id(i))?.info ?? TableInfo() }
    /// What the cells of a column show.
    func shown(_ i: Int, _ column: Int) -> [String] {
        guard let table = model.table(id(i)), column < table.info.columns.count else { return [] }
        return (0..<table.info.rows).map { model.sheet.cell(table.place, column, $0).text }
    }
    /// The column and the row of the chosen cell, "1, 0"; "none" if the keyboard is in no table.
    var chosen: String {
        guard let cells = model.chosenCells else { return "none" }
        let corner = cells.isOne ? "" : " to \(cells.toColumn), \(cells.toRow)"
        return "\(cells.column), \(cells.row)\(corner)"
    }

    private static let keys: [Character: (code: UInt16, text: String)] = [
        "⏎": (36, "\r"), "⇥": (48, "\t"), "⌫": (51, "\u{7F}"), "⎋": (53, "\u{1B}"),
        "←": (123, "\u{F702}"), "→": (124, "\u{F703}"), "↓": (125, "\u{F701}"),
        "↑": (126, "\u{F700}"),
    ]
    private static let commands: [Character: Selector] = [
        "a": #selector(NSResponder.selectAll(_:)), "c": #selector(LineView.copy(_:)),
        "v": #selector(LineView.paste(_:)), "x": #selector(LineView.cut(_:)),
    ]
    /// Presses keys one after the other, wherever the keyboard is. ⇧ and ⌘ are for the next one.
    func keys(_ text: String, wait: Double = 0.15) {
        var modifiers: NSEvent.ModifierFlags = []
        for key in text {
            if key == "⇧" { modifiers.insert(.shift) }
            if key == "⌘" { modifiers.insert(.command) }
            if "⇧⌘".contains(key) { continue }
            let known = SelfTestRun.keys[key]
            let isBackTab = known?.text == "\t" && modifiers == .shift
            let characters = isBackTab ? "\u{19}" : known?.text ?? String(key)
            if let event = NSEvent.keyEvent(
                with: .keyDown, location: .zero, modifierFlags: modifiers,
                timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: window.windowNumber,
                context: nil, characters: characters, charactersIgnoringModifiers: characters,
                isARepeat: false, keyCode: known?.code ?? 0)
            {
                if modifiers == .command && known == nil {
                    // There is no menu here that would hand them on.
                    if !window.performKeyEquivalent(with: event),
                        let command = SelfTestRun.commands[key]
                    {
                        _ = window.firstResponder?.tryToPerform(command, with: nil)
                    }
                } else {
                    window.firstResponder?.keyDown(with: event)
                }
            }
            modifiers = []
            settle(0.01)
        }
        settle(wait)
    }

    private func clickAt(_ point: CGPoint) {
        window.sendEvent(mouse(.leftMouseDown, at: point, in: host))
        window.sendEvent(mouse(.leftMouseUp, at: point, in: host))
        settle(0.3)
    }

    func click(_ i: Int, _ column: Int, _ row: Int, clicks: Int = 1) {
        guard let grid = grid(i) else { return }
        let cell = grid.rect(column, row)
        let point = CGPoint(x: cell.midX, y: cell.midY)
        for n in 1...clicks {
            grid.mouseDown(with: mouse(.leftMouseDown, at: point, in: grid, clicks: n))
            grid.mouseUp(with: mouse(.leftMouseUp, at: point, in: grid, clicks: n))
        }
        settle()
    }

    func paste(_ text: String, wait: Double = 0.2) {
        pasteboard.clearContents()
        pasteboard.setString(text, forType: .string)
        _ = window.firstResponder?.tryToPerform(#selector(LineView.paste(_:)), with: nil)
        settle(wait)
    }

    private func copied() -> String? {
        pasteboard.clearContents()
        _ = window.firstResponder?.tryToPerform(#selector(LineView.copy(_:)), with: nil)
        return pasteboard.string(forType: .string)
    }

    // MARK: Typing numbers

    func tables() {
        open(["f(x) = x^2 - 4", ""])
        showFarAway()
        clickAt(CGPoint(x: 305, y: 20))
        check(
            "the button Table makes an empty table in the empty line",
            model.entries.count == 3 && headings(1) == ["x", "y"]
                && texts == ["f(x) = x^2 - 4", "", ""]
                && chosen == "0, 0" && window.firstResponder === grid(1), "\(texts), \(chosen)")
        keys("⌫")
        check(
            "⌫ takes it away again if it was made by mistake",
            model.entries.count == 2 && cursorLine == id(1), "\(texts)")
        model.undo()
        settle(0.2)
        check("and Undo brings it back", headings(1) == ["x", "y"] && chosen == "0, 0", chosen)

        keys("0⇥0.31⏎0.5⇥1.22⏎")
        check(
            "numbers are typed in with Tab and Return, row by row",
            cells(1) == ["0 0.5", "0.31 1.22"] && chosen == "0, 2", "\(cells(1)), \(chosen)")
        let cell = grid(1)?.accessibilityChildren()?.compactMap { $0 as? TableGrid.CellElement }
            .first { ($0.column, $0.row) == (1, 0) }
        let place = grid(1).map { window.convertToScreen($0.convert($0.rect(1, 0), to: nil)) }
        check(
            "VoiceOver reads a cell where it is",
            cell?.accessibilityLabel() == "y, row 1"
                && cell?.accessibilityValue() as? String == "0.31"
                && cell?.accessibilityFrame() == place,
            "\(cell?.accessibilityLabel() ?? ""), \(cell?.accessibilityValue() ?? ""), "
                + "\(cell?.accessibilityFrame() ?? .zero), \(place ?? .zero)")
        check(
            "the next x is offered in gray", grid(1)?.content?.nextX == "1",
            grid(1)?.content?.nextX)
        let before = model.undoName
        keys("⇥2.28⏎")
        check(
            "a number typed beside it takes it",
            cells(1) == ["0 0.5 1", "0.31 1.22 2.28"] && chosen == "0, 3", "\(cells(1)), \(chosen)")
        model.undo()
        settle()
        check(
            "in one step to undo",
            cells(1) == ["0 0.5", "0.31 1.22"] && before == "Typing" && chosen == "1, 2",
            "\(cells(1)), \(chosen)")
        model.redo()
        settle()

        keys("⌘↑→")
        check("⌘↑ goes to the first row", chosen == "1, 0", chosen)
        keys("0.3⎋")
        check(
            "Esc gives back what was there",
            cells(1)[1] == "0.31 1.22 2.28" && window.firstResponder === grid(1), "\(cells(1))")
        keys("0.3↓")
        check(
            "typing replaces the cell, and ↓ goes on",
            cells(1)[1] == "0.3 1.22 2.28"
                && chosen == "1, 1", "\(cells(1)), \(chosen)")
        click(1, 1, 0, clicks: 2)
        check("a double click changes what is there", grid(1)?.field?.stringValue == "0.3")
        keys("1⏎")
        check("from its end", cells(1)[1] == "0.31 1.22 2.28", "\(cells(1))")
        keys("7⌘z")
        check(
            "⌘Z while one types takes only that back",
            cells(1)[1] == "0.31 1.22 2.28" && grid(1)?.field == nil && model.undoName == "Typing",
            "\(cells(1))")
        keys("⌫")
        check("⌫ empties a cell", cells(1)[1] == "0.31 _ 2.28", "\(cells(1))")
        model.undo()
        settle()

        keys("←⌘↓pi/6⇥2+3⏎")
        check(
            "cells take mathematics",
            shown(1, 0) == ["0", "0.5", "π/6"]
                && shown(1, 1) == ["0.31", "1.22", "2 + 3"]
                && model.sheet.detail(0, 1, 2).text == "2 + 3 = 5",
            "\(cells(1)), \(shown(1, 0)), \(shown(1, 1))")
        model.undo()
        model.undo()
        settle()

        keys("⌘↑↑")
        check("↑ from the first row goes to the heading", chosen == "0, -1", chosen)
        keys("↑")
        check("and then to the line above", cursorLine == id(0) && chosen == "none", chosen)
        keys("↓")
        check("↓ comes back to the first row", chosen == "0, 0", chosen)
        for _ in 0..<5 { keys("↓") }
        check("and behind the last one to the line below", cursorLine == id(2), chosen)
        keys("2*3")
        check("where one can type", texts.last == "" && texts[safe: 2] == "2*3", "\(texts)")
        window.orderOut(nil)
    }

    // MARK: Columns

    /// The field of a table's "x from … to … step …".
    private func stepsField(_ i: Int, _ part: SheetModel.StepsPart) -> NumberTextField? {
        Offscreen.views(NumberTextField.self, in: host)
            .first { $0.group == id(i) && $0.order == part.rawValue }
    }
    private func steps(_ i: Int) -> String {
        guard let steps = model.entries[safe: i]?.table?.steps else { return "none" }
        return "\(steps.from) \(steps.to) \(steps.step)"
    }
    /// The commands of the menu that a right click on a cell opens; `run` does one of them.
    @discardableResult
    func menu(_ i: Int, _ column: Int, _ row: Int, run title: String? = nil) -> [String] {
        guard let grid = grid(i) else { return [] }
        let cell = grid.rect(column, row)
        let event = mouse(.rightMouseDown, at: CGPoint(x: cell.midX, y: cell.midY), in: grid)
        guard let menu = grid.menu(for: event) else { return [] }
        settle()
        if let title, let k = menu.items.firstIndex(where: { $0.title == title }) {
            menu.performActionForItem(at: k)
            settle(0.2)
        }
        return menu.items.filter { !$0.isSeparatorItem }.map(\.title)
    }
    /// Clicks the + at the right of the headings.
    private func clickPlus(_ i: Int) {
        guard let grid = grid(i) else { return }
        let frame = grid.convert(grid.bounds, to: host)
        clickAt(CGPoint(x: frame.maxX + 14, y: frame.minY + 17))
    }

    func columns() {
        open(["f(x) = x^2 - 4", "a = 2", ""])
        showFarAway()
        model.requestFocus(id(0), caret: .end)
        settle()
        model.addTable()  // ⌘T
        settle(0.2)
        check(
            "⌘T on a curve makes a table of its values, where the graph shows it",
            headings(1) == ["x", "f(x)"] && steps(1) == "-5 5 1" && chosen == "1, 0"
                && shown(1, 1) == ["21", "12", "5", "0", "−3", "−4", "−3", "0", "5", "12", "21"],
            "\(headings(1)), \(steps(1)), \(shown(1, 1)), \(chosen)")
        model.requestFocus(id(0), caret: .end)
        settle()
        model.addTable()
        settle(0.2)
        check("the next ⌘T goes to it", texts.count == 4 && chosen == "1, 0", "\(texts), \(chosen)")
        keys("5")
        check(
            "nothing can be typed over what is calculated, and it says so",
            grid(1)?.field == nil && model.tableNote?.text.hasPrefix("f(x) is calculated") == true,
            model.tableNote?.text)
        keys("←2.5⏎")
        check(
            "a number typed for x makes all of them typed numbers",
            steps(1) == "none" && cells(1).first == "2.5 -4 -3 -2 -1 0 1 2 3 4 5"
                && shown(1, 1).first == "2.25" && model.tableNote == nil, "\(cells(1))")
        model.undo()
        settle(0.2)
        check("Undo gives the steps back", steps(1) == "-5 5 1", steps(1))

        func typeSteps(_ part: SheetModel.StepsPart, _ text: String) {
            guard let field = stepsField(1, part) else { return }
            if field.currentEditor() == nil {
                field.mouseDown(with: mouse(.leftMouseDown, at: CGPoint(x: 5, y: 5), in: field))
            }
            field.currentEditor()?.selectAll(nil)
            keys(text)
        }
        typeSteps(.from, "-1⇥1⇥1/2⏎")
        check(
            "begin, end and step are typed one after the other",
            steps(1) == "-1 1 1/2" && shown(1, 0) == ["−1", "−1/2", "0", "1/2", "1"]
                && window.firstResponder === grid(1), "\(steps(1)), \(shown(1, 0)), \(chosen)")
        typeSteps(.step, "0⏎")
        check(
            "a step of 0 is refused, with the reason",
            steps(1) == "-1 1 1/2" && model.tableNote?.text == "The step cannot be 0"
                && stepsField(1, .step)?.currentEditor() != nil, model.tableNote?.text)
        keys("⎋")
        check("and Esc leaves it as it was", steps(1) == "-1 1 1/2", steps(1))
        check("nothing of that is a step to undo", model.undoName == "Table Range", model.undoName)

        clickPlus(1)
        check(
            "the + adds a column whose heading is typed next",
            headings(1).count == 3 && grid(1)?.field != nil && model.typedHeading?.isNew == true,
            "\(headings(1))")
        keys("⎋")
        check(
            "Esc takes it away again, and there is nothing to undo",
            headings(1) == ["x", "f(x)"] && model.undoName == "Table Range"
                && window.firstResponder === grid(1), "\(headings(1)), \(model.undoName ?? "")")
        // The column goes away under the field while the window is updated, and the keyboard goes to
        // another line. The table once took it in between, which changed the model during the
        // update: SwiftUI warns of that.
        model.requestFocus(id(0), caret: .place(1))
        settle()
        clickPlus(1)
        check("the + while the cursor is in a line", grid(1)?.field != nil, "\(headings(1))")
        model.undo()
        settle()
        check(
            "Undo puts the cursor back where it was in the line",
            headings(1) == ["x", "f(x)"] && grid(1)?.field == nil && model.openCell == nil
                && model.focusedID == id(0) && model.editor?.state.caret == 1 && chosen == "none",
            "\(headings(1)), \(chosen), \(String(describing: model.editor?.state.caret))")
        clickPlus(1)
        keys("f'(x)⏎")
        check(
            "f'(x) as its heading gives the slopes",
            headings(1) == ["x", "f(x)", "f'(x)"] && shown(1, 2) == ["−2", "−1", "0", "1", "2"]
                && chosen == "2, 0", "\(headings(1)), \(shown(1, 2)), \(chosen)")
        model.undo()
        settle()
        check("column and heading are one step", headings(1) == ["x", "f(x)"], "\(headings(1))")
        model.redo()
        settle()

        clickPlus(1)
        keys("a x⏎")
        check("a column can use a slider", shown(1, 3) == ["−2", "−1", "0", "1", "2"])
        model.slide(id(2), to: 3)
        settle(0.2)
        check(
            "and follows it", shown(1, 3) == ["−3", "−1.5", "0", "1.5", "3"], "\(shown(1, 3))")
        clickPlus(1)
        keys("k x⏎")
        check(
            "a letter without a value is said under the table",
            info(1).columns[safe: 4]?.problem == "k is not defined"
                && info(1).columns[safe: 4]?.missing == ["k"], info(1).columns[safe: 4]?.problem)
        model.define(["k"], before: id(1))
        settle(0.2)
        check(
            "and a slider can be added for it",
            texts[safe: 1] == "k = 1"
                && shown(2, 4)
                    == ["−1", "−1/2", "0", "1/2", "1"].map {
                        $0.replacingOccurrences(of: "1/2", with: "0.5")
                    },
            "\(texts), \(shown(2, 4))")
        model.undo()
        settle(0.2)

        check(
            "a right click on a heading shows what can be done with a column",
            menu(1, 2, ChosenCells.heading)
                == [
                    "Edit", "Use as Horizontal Axis", "Show on Graph", "Hide All Others",
                    "Show All on Graph", "Connect the Points", "Add Column", "Delete Column",
                ],
            "\(menu(1, 2, ChosenCells.heading))")
        menu(1, 4, ChosenCells.heading, run: "Delete Column")
        menu(1, 3, ChosenCells.heading, run: "Delete Column")
        check("such as deleting it", headings(1) == ["x", "f(x)", "f'(x)"], "\(headings(1))")

        typedColumns()
        window.orderOut(nil)
    }

    /// Columns of numbers that were measured.
    private func typedColumns() {
        open([""])
        showFarAway()
        model.addTable()
        settle(0.2)
        keys("↑t (s)⇥v (m/s)⏎")
        check(
            "headings can have units",
            headings(0) == ["t (s)", "v (m/s)"]
                && info(0).columns.map(\.note) == ["(s)", "(m/s)"] && chosen == "0, 0",
            "\(headings(0)), \(chosen)")
        keys("1⇥2⏎2⇥3⏎4⇥5⏎")
        clickPlus(0)
        keys("v^2⏎")
        check("a column can use another", shown(0, 2) == ["4", "9", "25"], "\(shown(0, 2))")
        clickPlus(0)
        keys("p = 1/(t-2)⏎")
        check(
            "with a name of its own, and — where it has no value",
            shown(0, 3) == ["−1", "—", "0.5"], "\(shown(0, 3))")
        click(0, 3, 1)
        check(
            "the reason is said for the chosen cell",
            model.sheet.detail(0, 3, 1).problem.hasPrefix("Division by zero"),
            model.sheet.detail(0, 3, 1).problem)

        click(0, 1, ChosenCells.heading, clicks: 2)
        check("a double click on a heading edits it", grid(0)?.field?.stringValue == "v (m/s)")
        grid(0)?.field?.currentEditor()?.selectAll(nil)
        keys("2t⏎")
        check(
            "a formula over typed numbers takes their place, and says how to get them back",
            shown(0, 1) == ["2", "4", "8"] && cells(0)[1] == ""
                && model.tableNote?.text.contains("Undo") == true,
            "\(shown(0, 1)), \(model.tableNote?.text ?? "")")
        model.undo()
        settle()
        check("as Undo does", shown(0, 1) == ["2", "3", "5"], "\(shown(0, 1))")
        click(0, 1, ChosenCells.heading, clicks: 2)
        grid(0)?.field?.currentEditor()?.selectAll(nil)
        keys("w (m/s)⏎")
        check(
            "with another name the numbers stay",
            shown(0, 1) == ["2", "3", "5"]
                && info(0).columns[safe: 1]?.name == "w", "\(shown(0, 1))")
        model.undo()
        settle()

        menu(0, 1, ChosenCells.heading, run: "Use as Horizontal Axis")
        check(
            "a column can become the horizontal axis",
            headings(0) == ["v (m/s)", "t (s)", "v^2", "p = 1/(t-2)"], "\(headings(0))")
        model.undo()
        settle()
        check(
            "a right click on a cell offers rows",
            menu(0, 0, 1) == [
                "Cut", "Copy", "Paste", "Insert Row Above", "Insert Row Below", "Delete Row",
            ], "\(menu(0, 0, 1))")
        menu(0, 0, 1, run: "Insert Row Above")
        check("above it", cells(0).prefix(2) == ["1 _ 2 4", "2 _ 3 5"], "\(cells(0))")
        menu(0, 0, 1, run: "Delete Row")
        check("or takes it away", cells(0).prefix(2) == ["1 2 4", "2 3 5"], "\(cells(0))")

        keys("⌘a⌫")
        check(
            "⌘A and ⌫ empty all of it",
            cells(0).prefix(2) == ["", ""] && headings(0).count == 4, "\(cells(0))")
        keys("⌘a⌫")
        check("and once more takes it away", model.entries.count == 1, "\(texts)")
        model.undo()
        settle(0.2)
        if let grid = grid(0) {
            let frame = grid.convert(grid.bounds, to: host)
            click(0, 0, 0)
            let x = ContentView.sheetWidth(for: 1180) - RowEnd.width / 4
            clickAt(CGPoint(x: x, y: frame.minY + 17))
        }
        check(
            "the × takes a table away", model.entries.count == 1 && cursorLine == id(0), "\(texts)")
    }

    // MARK: Many numbers

    func tableData() {
        let pasted = "t (s)\tu (cm)\tv (cm)\r\n1\t10\t30\r\n2\t15\t30.5\r\n3\t1,020\t-2\r\n"
        open(["2+3", ""])
        paste(pasted)
        check(
            "copied columns become a table, and the cursor is below it",
            headings(1) == ["t (s)", "u (cm)", "v (cm)"]
                && shown(1, 1) == ["10", "15", "1020"] && model.entries.count == 3
                && cursorLine == id(2), "\(headings(1)), \(cells(1)), \(shown(1, 1)), \(texts)")
        model.undo()
        settle(0.2)
        check(
            "one Undo takes it away", model.entries.count == 2 && cursorLine == id(1), "\(texts)")
        paste("1\n2\n3")
        check(
            "one column is a table too", texts == ["2+3", "", ""] && cells(1) == ["1 2 3"],
            "\(texts), \(cells(1))")
        model.undo()
        settle(0.2)
        type("7")
        paste(pasted)
        check(
            "behind something typed, the table goes below that line",
            texts == ["2+3", "7", "", ""] && headings(2).count == 3, "\(texts)")

        open([""])
        model.addTable()
        settle(0.2)
        paste(pasted)
        check(
            "pasted into an empty table, they are the table",
            headings(0) == ["t (s)", "u (cm)", "v (cm)"] && chosen == "0, 0", "\(headings(0))")
        click(0, 1, 1)
        paste("7\t8\t9\n70\t80\t90")
        check(
            "pasted into a cell, they go to the right and down, with new columns",
            cells(0) == ["1 2 3", "10 7 70", "30 8 80", "_ 9 90"]
                && chosen == "1, 1 to 3, 2", "\(cells(0)), \(headings(0)), \(chosen)")
        check("which get a name", headings(0).last?.isEmpty == false, "\(headings(0))")
        check("copied, they are the same again", copied() == "7\t8\t9\n70\t80\t90", copied())
        model.undo()
        settle()
        click(0, 1, 0)
        keys("⇧↓⇧→")
        check("⇧ and an arrow choose more cells", chosen == "1, 0 to 2, 1", chosen)
        check(
            "a copy gives numbers that a spreadsheet can read", copied() == "10\t30\n15\t30.5",
            copied())
        paste("4")
        check(
            "one value goes into all of them",
            cells(0) == ["1 2 3", "4 4 1020", "4 4 -2"], "\(cells(0))")
        keys("⌘a")
        check(
            "⌘A chooses the headings too",
            copied() == "t (s)\tu (cm)\tv (cm)\n1\t4\t4\n2\t4\t4\n3\t1020\t-2", copied())
        keys("⌘x")
        check("⌘X empties them", cells(0) == ["", "", ""], "\(cells(0))")
        model.undo()
        settle()
        longTable()
        savedTables()
    }

    private func longTable() {
        open(["f(x) = x^2", ""])
        let rows = (0..<120).map { "\($0)\t\(Double($0) / 8)" }.joined(separator: "\n")
        paste("n\tw\n" + rows)
        check(
            "a long table shows its first 10 rows",
            grid(1)?.content?.layout.rows == 10
                && info(1).rows == 120, "\(grid(1)?.content?.layout.rows ?? 0)")
        model.showAllRows(id(1), true)
        settle(0.2)
        check(
            "or all, and one to go on",
            grid(1)?.content?.layout.rows == 121
                && model.undoName == "Paste", "\(grid(1)?.content?.layout.rows ?? 0)")
        click(1, 1, 3)
        keys("⌘↓")
        let last = grid(1).map { $0.visibleRect.contains($0.rect(1, 119)) } ?? false
        check("⌘↓ goes to the last number, and it can be seen", chosen == "1, 119" && last, chosen)
        keys("↓5⏎")
        check(
            "where the next one can be typed",
            cells(1).allSatisfy { $0.split(separator: " ").count == 121 } && chosen == "1, 121",
            chosen)
        model.showAllRows(id(1), false)
        settle(0.2)
        check("folded up, the chosen cell is still there", chosen == "1, 9", chosen)

        // 10000 rows, the most there can be
        open(["f(x) = x^2", ""])
        let many = (0..<10003).map { "\($0)\t\(Double($0) / 8)" }.joined(separator: "\n")
        let begin = Date()
        paste("n\tw\n" + many)
        check(
            "of 10003 rows, 10000 are taken, and it is said",
            info(1).rows == 10000
                && model.tableNote?.text.hasPrefix("3 rows are left out") == true,
            model.tableNote?.text)
        let pasting = Date().timeIntervalSince(begin) * 1000 - 200
        model.showAllRows(id(1), true)
        settle(0.2)
        click(1, 0, 0)
        let start = Date()
        for _ in 0..<20 {
            grid(1)?.doCommand(by: #selector(NSResponder.moveDown(_:)))
            host.layoutSubtreeIfNeeded()
            host.display()
        }
        let step = Date().timeIntervalSince(start) * 1000 / 20
        print(
            String(
                format: "      10000 rows: pasted in %.0f ms, %.1f ms for an arrow", pasting, step))
    }

    private func savedTables() {
        open(["f(x) = x^2", ""])
        paste("n\tw\n1\t2\n3\t4")
        model.requestFocus(id(0), caret: .end)
        settle()
        model.addTable()
        settle(0.2)
        _ = model.setSteps(.to, of: id(1), to: "pi")
        model.saveNow()
        let saved = text(file) ?? ""
        let again = SheetModel(storage: Storage(folder: folder))
        check(
            "tables are saved, and open again",
            again.entries.map(\.table) == model.entries.map(\.table)
                && again.entries.count == 4 && saved.contains("\"version\" : 2"), saved)
        model.copyAllLines()
        let lines = pasteboard.string(forType: .string) ?? ""
        check(
            "Copy All Lines has them as columns",
            lines.hasPrefix("f(x) = x^2\nx\tf(x)\n") && lines.hasSuffix("n\tw\n1\t2\n3\t4"), lines)
        open(["f(x) = x^2", ""])
        model.saveNow()
        check(
            "a sheet without a table can be read by an older Calc",
            text(file)?.contains("\"version\" : 1") == true, text(file))
    }

    // MARK: Anything at all

    /// Random numbers that are the same in each run.
    struct Dice {
        var state: UInt64
        mutating func callAsFunction(_ count: Int) -> Int {
            state = state &* 6_364_136_223_846_793_005 &+ 1_442_695_040_888_963_407
            return Int((state >> 33) % UInt64(max(1, count)))
        }
        mutating func pick<T>(_ all: [T]) -> T { all[self(all.count)] }
    }

    /// Random keys, clicks, pastes and commands: the sheet stays whole, and Undo gives back all of
    /// it. `CALC_SEED` and `CALC_ROUNDS` in the environment try others, and more of them, and
    /// `CALC_TRACE` prints what is done, to see which of it brings a warning of SwiftUI.
    func anything() {
        let environment = ProcessInfo.processInfo.environment
        let seed = environment["CALC_SEED"].flatMap(UInt64.init) ?? 1
        let rounds = environment["CALC_ROUNDS"].flatMap(Int.init) ?? 1
        for round in 0..<rounds { anything(seed &+ UInt64(round)) }
    }

    /// The same with other numbers. It is a part of its own, because on GitHub's Mac each of the two
    /// takes longer than any other part.
    func anythingElse() { anything(2) }

    func trace(_ action: String) {
        if ProcessInfo.processInfo.environment["CALC_TRACE"] != nil { print("      \(action)") }
    }

    private func anything(_ seed: UInt64) {
        var dice = Dice(state: seed)
        open(["f(x) = x^2 - 2", "a = 2", "y = a x", ""], height: 1200)
        let start = model.entries
        let typed = [
            "2", "7", ".", "-", "x", "a", "t", "=", "/", "(", "'", "^", " ", "1.5", "pi", ",",
        ]
        let pastes = [
            "3", "1\t2\n3\t4", "t (s)\tv\n1\t2\n2\t5\n3\t7", "a,b,c", "1\n2\n3", "x\n", "",
            (0..<30).map { "\($0)\t\($0 * $0)" }.joined(separator: "\n"),
            "r\tT\n5.79e10\t7.6e6\n1.496e11\t3.16e7\n7.785e11\t3.74e8", "4e-7\t5e-19\n6e-7\t3e-19",
        ]
        let formulas = [
            "f(x)", "f'(x)", "v^2", "p = 1/x", "2x", "t (s)", "x", "y", "", "q z", "Zeit", "y'",
        ]
        var log: [String] = []
        func trouble() -> String? {
            if let request = model.focusRequest {
                return "nobody takes the keyboard for \(request)"
            }
            // An exception in the C++ part no longer ends the app (guarded.cpp), so it is looked for.
            let columns = model.sheet.tables.flatMap(\.columns)
            if (model.lines.map(\.message) + columns.map(\.problem)).contains(where: {
                $0.contains("a mistake in the app")
            }) {
                return "a line or a table ended with an exception"
            }
            let tables = model.entries.filter { $0.table != nil }
            if model.sheet.tables.count != tables.count { return "a table has no values" }
            if model.entries.last?.isBlank != true { return "no empty line at the end" }
            for (info, entry) in zip(model.sheet.tables, tables)
            where info.columns.count != entry.table?.columns.count {
                return "the columns of a table are not those that are typed"
            }
            if let cells = model.chosenCells {
                guard let table = model.table(cells.table) else { return "a cell of no table" }
                let rows = ChosenCells.heading..<table.shownRows
                let columns = table.typed.columns.indices
                if !rows.contains(cells.row) || !rows.contains(cells.toRow)
                    || !columns.contains(cells.column) || !columns.contains(cells.toColumn)
                {
                    return "cells \(chosen) are outside of the table"
                }
            }
            return troubleWithDots() ?? troubleWithFits() ?? troubleWithDistributions()
                ?? troubleWithPictures() ?? troubleWithComplexNumbers() ?? troubleWithRows()
                ?? troubleWithMatrices()
        }
        var found: String?
        for _ in 0..<250 {
            let tables = model.entries.indices.filter { model.entries[$0].table != nil }
            let i = tables.isEmpty ? 0 : dice.pick(tables)
            let id = id(i)
            let table = model.table(id)
            let column = dice((table?.typed.columns.count ?? 1))
            let row = dice(table?.shownRows ?? 1)
            let what = dice(4) == 0 ? 97 + dice(7) : dice(tables.isEmpty ? 7 : 61)
            let drawing = Drawing(id: id, column: column)
            log.append("\(what) at \(i): \(column), \(row); chosen \(chosen)")
            trace(log[log.count - 1])
            switch what {
            case 0: model.addTable()
            case 1:
                model.requestFocus(
                    self.id(dice(model.entries.count)), caret: dice.pick([.start, .end]))
            case 2: paste(dice.pick(pastes), wait: 0)
            case 3: for _ in 0...dice(3) { model.undo() }
            case 4: model.redo()
            case 5: keys(dice.pick(typed), wait: 0)
            case 6, 57, 58, 59, 60: pressAnyKeys(&dice)
            case 7: click(i, column, row - 1)
            case 8: click(i, column, row - 1, clicks: 2)
            case 9: model.addColumn(id)
            case 10: model.setHeading(id, column, to: dice.pick(formulas))
            case 11: model.deleteColumn(id, column)
            case 12: model.moveColumnToFront(id, column)
            case 13: model.insertRow(id, at: row)
            case 14: model.deleteRows(id, row...(row + dice(3)))
            case 15: model.showAllRows(id, dice(2) == 0)
            case 16:
                _ = model.setSteps(
                    dice.pick(SheetModel.StepsPart.allCases), of: id,
                    to: dice.pick(["0", "-3", "7", "pi", "0.5", "x"]))
            case 17: model.removeTable(id)
            case 18: model.slide(self.id(1), to: Double(dice(50)) / 10)
            case 19: keys("⌘x", wait: 0)
            case 20: keys("⌘a", wait: 0)
            case 21, 22, 23: keys("⇧" + dice.pick(["↑", "↓", "←", "→"]), wait: 0)
            case 24, 25: keys("⌘" + dice.pick(["↑", "↓", "←", "→"]), wait: 0)
            case 26, 27: keys("⌫", wait: 0)
            case 28: keys("⎋", wait: 0)
            case 29, 30: keys("⇥", wait: 0)
            case 31, 32, 33: keys("⏎", wait: 0)
            case 34, 35, 36: keys(dice.pick(["↑", "↓", "←", "→"]), wait: 0)
            case 37: model.toggleHidden(drawing)
            case 38: model.connectPoints(drawing)
            case 39: dice(3) == 0 ? model.showAll() : model.hideOthers(than: drawing)
            case 40: dice(2) == 0 ? model.zoomToFit() : model.standardView()
            case 41, 42: clickAnyDot(&dice)
            case 43:
                model.requestFocus(self.id(model.entries.count - 1), caret: .end)
                settle(0.01)
                type(dice.pick(["(a, a^2)", "P = (2, 3)", "(1, 2), (3, 40", "(50, -70)", "(1, "]))
            case 44, 45, 46, 47, 48, 49, 50, 51, 52, 53: fitAnything(id, &dice)
            case 97: anythingComplex(&dice)
            case 100: anythingInRows(&dice)
            case 101: anythingInMatrices(&dice)
            case 102: anythingCopied(&dice)
            case 103: anythingOnAxes(&dice)
            case 98: anythingStatistical(&dice)
            case 99: anythingRandom(&dice)
            default: for _ in 0...dice(4) { keys(dice.pick(typed), wait: 0) }
            }
            settle(0.01)
            found = trouble() ?? uncopied ?? (log.count % 10 == 0 ? troubleWithPages() : nil)
            if found != nil { break }
        }
        check(
            "anything one can do leaves the sheet whole", found == nil,
            "\(found ?? "") , seed \(seed), after \(log.suffix(6))")
        window.makeFirstResponder(nil)
        settle()
        let end = model.entries.map { ($0.text, $0.table) }
        var steps = 0
        while model.undoName != nil && steps < 1000 {
            model.undo()
            steps += 1
        }
        // Undo keeps the last 200 steps.
        check(
            "Undo gives back what was there",
            steps > 100 || model.entries.map(\.text) == start.map(\.text),
            "\(steps) steps: \(texts)")
        for _ in 0..<steps { model.redo() }
        settle()
        func folded(_ table: TypedTable?) -> TypedTable? {
            var table = table
            table?.showsAll = false
            return table
        }
        check(
            "and Redo what was made of it",
            model.entries.count == end.count
                && zip(model.entries, end).allSatisfy {
                    $0.text == $1.0 && folded($0.table) == folded($1.1)
                },
            "\(steps) steps")
    }
}
