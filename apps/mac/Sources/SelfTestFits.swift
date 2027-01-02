// The checks of formulas that are fitted to a table (docs/07-mac-app.md, section 3, step 22), with
// real clicks on the buttons. Which numbers are found is checked in tests/sheet_fit_tests.cpp.
import AppKit

extension SelfTestRun {
    private func fit(_ i: Int) -> FitInfo? { model.lines[safe: i]?.fit }
    /// What a line shows on the right: "u = 0.3070909091".
    private func numbers(_ i: Int) -> [String] { model.lines[safe: i]?.rows.map(\.text) ?? [] }
    private func isAlmost(_ a: String?, _ b: Double) -> Bool {
        guard let number = a?.split(separator: "=").last.flatMap({ Double($0.dropFirst()) }) else {
            return false
        }
        return abs(number - b) <= 1e-9 * abs(b)
    }

    private static let trolley = """
        t (s)\tv (m/s)
        0\t0.31
        0.5\t1.22
        1\t2.28
        1.5\t3.16
        2\t4.27
        2.5\t5.09
        3\t6.21
        3.5\t7.05
        4\t8.12
        4.5\t8.94
        """
    private static let growth = "x\ty\n1\t5.1\n2\t7.4\n3\t9.2\n4\t14.8\n5\t18.1\n6\t29.6"

    /// A sheet with a table and these lines under it.
    private func openTable(_ text: String, _ lines: [String] = [], height: CGFloat = 1100) {
        open([""], height: height)
        model.addTable()
        settle()
        paste(text)
        for line in lines {
            model.requestFocus(id(model.entries.count - 1), caret: .end)
            settle(0.02)
            type(line)
        }
        showFarAway()
    }

    // MARK: Clicks

    /// Hands events on as they come from the keyboard and the mouse: first to those who look at all
    /// events of the app, such as an open list.
    func post(_ events: [NSEvent]) {
        for event in events { NSApp.postEvent(event, atStart: false) }
        // On a busy Mac, they come back a little later.
        let types = Set(events.map(\.type))
        var count = 0
        let limit = Date().addingTimeInterval(5)
        while count < events.count && Date() < limit {
            guard
                let event = NSApp.nextEvent(
                    matching: .any, until: Date().addingTimeInterval(0.1), inMode: .default,
                    dequeue: true)
            else { continue }
            if types.contains(event.type) { count += 1 }
            NSApp.sendEvent(event)
        }
        if count < events.count { print("      \(events.count - count) events were lost") }
        if !window.isVisible { print("      the window is hidden, so SwiftUI takes no clicks") }
    }
    func click(_ p: CGPoint, clicks: Int = 1) {
        for n in 1...clicks {
            post([mouse(.leftMouseDown, at: p, in: host, clicks: n)])
            settle(0.05)  // a person is not faster, and the window can change meanwhile
            post([mouse(.leftMouseUp, at: p, in: host, clicks: n)])
            settle(0.05)
        }
        settle(0.2)
    }
    /// A key for an open list, which takes it before the view that has the keyboard.
    func pressKey(_ keyCode: UInt16, _ text: String) {
        guard
            let event = NSEvent.keyEvent(
                with: .keyDown, location: .zero, modifierFlags: [],
                timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: window.windowNumber,
                context: nil, characters: text, charactersIgnoringModifiers: text,
                isARepeat: false, keyCode: keyCode)
        else { return }
        post([event])
        settle(0.05)
    }

    private enum Button { case line, curve }
    /// The middle of one of the two buttons under the table at line i.
    private func place(_ button: Button, _ i: Int) -> CGPoint {
        guard let grid = grid(i) else { return .zero }
        let frame = grid.convert(grid.bounds, to: host)
        return CGPoint(x: frame.minX + (button == .line ? 30 : 110), y: frame.maxY + 8 + 10)
    }
    private enum FitButton { case copy, residuals, itself }
    /// The middle of a button under the line i, which fits something; line i + 1 must be empty.
    private func place(_ button: FitButton, _ i: Int) -> CGPoint {
        guard let next = field(i + 1) else { return .zero }
        let left = next.convert(next.bounds, to: host).minX
        let bottom = next.convert(next.bounds, to: host).minY - 2 * RowView.padding - 1
        switch button {
        case .copy: return CGPoint(x: left + 60, y: bottom - 10)
        case .residuals: return CGPoint(x: left + 170, y: bottom - 10)
        case .itself: return CGPoint(x: left + 215, y: bottom - 10 - 28)
        }
    }

    /// Waits until the list is there.
    private func waitForFormulas(_ longer: Double = 0.2) {
        let limit = Date().addingTimeInterval(20)
        while model.formulas != nil && model.formulas?.sheet == nil && Date() < limit {
            settle(0.02)
        }
        settle(longer)
    }
    /// The middle of formula k of the list, if there is room for it under its button.
    private func place(ofFormula k: Int, _ i: Int) -> CGPoint {
        let button = place(.curve, i)
        return CGPoint(x: button.x + 60, y: button.y + 10 + 5 + 25 + 31 * (CGFloat(k) + 0.5))
    }

    // MARK: Whatever is done

    /// Presses one of the buttons that fit something, or a key in the list, or types a formula.
    func fitAnything(_ table: Int, _ dice: inout Dice) {
        let fits = model.lines.indices.filter { fit($0) != nil }
        let line = fits.isEmpty ? 0 : id(dice.pick(fits))
        let what = dice(10)
        switch what {
        case 0: model.fitLine(table)
        case 1, 2, 3, 4:
            model.showFormulas(table)
            guard model.formulas != nil else { return }  // it was open, or there are no points
            waitForFormulas(0.01)
            if what == 1 { return }  // the next thing happens while it is open
            model.selectFormula(dice(11))
            settle(0.01)
            for _ in 0..<dice(4) {
                let isDown = dice(2) == 0
                pressKey(isDown ? 125 : 126, isDown ? "\u{F701}" : "\u{F700}")
            }
            if what == 2 { pressKey(36, "\r") }
            if what == 3 { pressKey(53, "\u{1B}") }
            if what == 4 { model.takeFormula(dice(11)) }
        case 5: model.fit(line, itself: dice(2) == 0)
        case 6: model.addResiduals(line)
        case 7: model.copyFormula(line)
        default:
            model.requestFocus(id(model.entries.count - 1), caret: .end)
            settle(0.01)
            type(
                dice.pick([
                    "v = u + a t", "y = m x + b", "y = c x", "v^2 = k t", "y ~ 2x", "T^2 = k r^3",
                    "y = p q^x", "v'(t)", "y = ", "m = 2",
                ]))
        }
    }

    /// What is wrong with the lines that fit something, or with the list; or nil.
    func troubleWithFits() -> String? {
        for (i, line) in model.lines.enumerated() {
            guard let fit = line.fit else { continue }
            guard let info = model.sheet.tables[safe: fit.table] else { return "a fit of no table" }
            if let column = fit.column, !info.columns.indices.contains(column) {
                return "line \(i) is a fit of no column"
            }
            if line.hasCurve && (fit.copied.isEmpty || fit.label == nil) {
                return "line \(i) has a curve, but no numbers"
            }
            if line.hasCurve && model.entries[i].color == nil { return "line \(i) has no color" }
        }
        guard let list = model.formulas else { return nil }
        guard let table = model.table(list.table) else { return "a list of no table" }
        if list.texts != model.sheet.fitTexts(table.place, list.column) { return "an old list" }
        if let sheet = list.sheet, sheet.lines.count != model.lines.count + list.texts.count {
            return "the list belongs to another sheet"
        }
        return nil
    }

    // MARK: Lines

    func fits() {
        openTable(SelfTestRun.trolley)
        click(place(.line, 0))
        check(
            "Fit a Line adds a line with the letters of the table",
            texts == ["", "v = m t + b", ""] && cursorLine == id(1)
                && model.undoName == "Fit a Line", "\(texts), \(model.undoName ?? "")")
        check(
            "which shows its numbers, R² and r",
            isAlmost(numbers(1).first, 1.936848485) && isAlmost(numbers(1).last, 0.3070909091)
                && fit(1)?.rSquared == "0.9995" && fit(1)?.r == "0.9997" && fit(1)?.points == 10,
            "\(numbers(1)), \(String(describing: fit(1)))")
        check(
            "and has a color of its own", model.entries[safe: 1]?.color == 1,
            "\(model.entries.map(\.color))")
        let name = model.namePlaces.frames[id(1)]
        check(
            "the graph has the formula with the numbers beside the curve",
            name.map { $0.width > 120 } ?? false, String(describing: name))
        let place = model.viewport.plane
        click(self.place(.line, 0))
        check("the same button again only goes there", texts.count == 3 && cursorLine == id(1))

        click(self.place(.copy, 1))
        check(
            "Copy the Formula copies it with its numbers",
            pasteboard.string(forType: .string) == "v = 1.936848485t + 0.3070909091",
            pasteboard.string(forType: .string))

        model.requestFocus(id(2), caret: .end)
        settle()
        type("v(6)")
        check(
            "other lines can use it", model.lines[safe: 2]?.resultText == "11.92818182",
            model.lines[safe: 2]?.resultText)
        click(0, 1, 9)
        keys("9.94⏎")
        check(
            "another number in the table changes all of it at once",
            isAlmost(numbers(1).first, 2.045939394) && fit(1)?.rSquared == "0.9939"
                && model.lines[safe: 2]?.resultText != "11.92818182",
            "\(numbers(1)), \(fit(1)?.rSquared ?? "")")
        check("and the graph still shows all points", model.viewport.plane != place)
        model.undo()
        settle()
        check("Undo changes it back", fit(1)?.rSquared == "0.9995", fit(1)?.rSquared)
        while texts.count > 3 && model.undoName != nil { model.undo() }
        model.undo()
        settle()
        check("and takes the line away", texts == ["", ""], "\(texts)")
        openCells()
        residuals()
        logarithms()
        otherLines()
    }

    /// The list of "Fit a Curve"
    func choosingFormulas() {
        formulaList()
        keysInTheList()
        manyRows()
    }

    /// The last number may still be in its field when one clicks on a button.
    private func openCells() {
        openTable("t\tv\n0\t1\n1\t3")
        click(0, 0, 2)
        keys("2⇥6")
        check("a number is being typed", grid(0)?.field?.stringValue == "6" && fit(1) == nil)
        click(place(.line, 0))
        check(
            "Fit a Line counts the number that is still in its field",
            fit(1)?.points == 3 && isAlmost(numbers(1).first, 2.5)
                && cells(0) == ["0 1 2", "1 3 6"]
                && model.undoName == "Fit a Line",
            "\(numbers(1)), \(cells(0)), \(model.undoName ?? "")")
        click(0, 0, 3)
        keys("3⇥8")
        click(place(.curve, 0))
        waitForFormulas()
        check(
            "and so does the list",
            model.formulas?.line(0)?.fit?.points == 4 && cells(0) == ["0 1 2 3", "1 3 6 8"],
            "\(String(describing: model.formulas?.line(0)?.fit))")
        model.closeFormulas()
        settle()
    }

    private func residuals() {
        openTable(SelfTestRun.trolley, ["v = u + a t"])
        click(place(.residuals, 1))
        check(
            "Add Residuals adds a column to the table",
            headings(0) == ["t (s)", "v (m/s)", "v - v(t)"] && chosen == "2, 0"
                && shown(0, 2).first == "0.0029091" && model.undoName == "Add Residuals",
            "\(headings(0)), \(shown(0, 2)), \(chosen)")
        let count = model.entries[0].table?.columns.count
        model.select(nil)
        settle()
        click(place(.residuals, 1))
        check(
            "the next click only goes there",
            model.entries[0].table?.columns.count == count && chosen == "2, 0", chosen)
        model.setCell(id(0), 1, 0, to: "1.31")
        settle()
        check(
            "they change with the table", shown(0, 2).first != "0.0029091", "\(shown(0, 2))")
        check(
            "a residual is no data: the buttons still fit v",
            model.table(id(0)).map { model.fittedColumn($0) } == 1)
        model.undo()
        model.undo()
        settle()
        check("Undo takes the column away", headings(0).count == 2, "\(headings(0))")
    }

    private func logarithms() {
        openTable(SelfTestRun.growth, ["y = a b^x"])
        check(
            "a b^x is fitted to ln y, as on a TI-84",
            isAlmost(numbers(1).first, 3.583120452) && isAlmost(numbers(1).last, 1.407011915)
                && fit(1)?.rSquared == "0.9889" && fit(1)?.ofLn == true && fit(1)?.lnY != nil,
            "\(numbers(1)), \(String(describing: fit(1)))")
        click(place(.itself, 1))
        check(
            "Fit y Itself fits y itself",
            isAlmost(numbers(1).last, 1.437506566) && fit(1)?.ofLn == false && fit(1)?.lnY != nil
                && model.undoName == "Change Fit", "\(numbers(1)), \(model.undoName ?? "")")
        let found = numbers(1)
        model.saveNow()
        let again = SheetModel(storage: Storage(folder: folder))
        check(
            "which is saved with the line",
            again.entries[safe: 1]?.fitsItself == true
                && again.lines[safe: 1]?.rows.map(\.text) == found,
            "\(again.lines[safe: 1]?.rows.map(\.text) ?? [])")
        click(place(.itself, 1), clicks: 2)
        check(
            "a double click on the other button is one click",
            fit(1)?.ofLn == true && isAlmost(numbers(1).last, 1.407011915), "\(numbers(1))")
        model.undo()
        settle()
        check("and one step to undo", numbers(1) == found, "\(numbers(1))")
        model.requestFocus(id(1), caret: .end)
        settle()
        keys("⌘a⌫")
        settle()
        type("y = a b^x")
        check(
            "a new line begins with ln y again",
            fit(1)?.ofLn == true && texts[safe: 1] == "y=a b^x",
            "\(texts)")
    }

    // MARK: The list

    private func formulaList() {
        openTable(SelfTestRun.trolley)
        click(place(.curve, 0))
        waitForFormulas()
        let list = model.formulas
        check(
            "Fit a Curve opens a list of formulas with the letters of the table",
            list?.texts.count == 11 && list?.texts.first == "v = m t + b"
                && list?.line(0)?.fit?.rSquared == "0.9995" && list?.selection == nil,
            "\(list?.texts ?? []), \(list?.line(0)?.fit?.rSquared ?? "")")
        check(
            "those that need t > 0 say so",
            list.map { list in
                list.texts.indices.contains { list.reason($0) == "needs t > 0" }
            } ?? false)
        check("nothing is added yet", texts == ["", ""], "\(texts)")
        click(place(ofFormula: 8, 0))
        check("and a click on one of those does nothing", model.formulas != nil && texts.count == 2)
        model.selectFormula(2)
        settle()
        let size = graphView?.bounds.size ?? .zero
        let preview = model.formulas?.preview(plane: model.viewport.plane, size: size)
        check(
            "the graph shows the curve of the one under the pointer, with its formula",
            preview?.pieces.first?.isEmpty == false && preview?.color == 1
                && model.namePlaces.frames[FormulaList.previewID] != nil,
            "\(String(describing: preview?.color)), \(model.namePlaces.frames.keys)")
        click(place(ofFormula: 2, 0))
        check(
            "a click adds it below the table",
            texts == ["", "v = a t^2 + b t + c", ""] && model.formulas == nil
                && model.undoName == "Fit a Curve" && cursorLine == id(1),
            "\(texts), \(model.undoName ?? "")")
        check(
            "its curve is the one that was shown, in the same color",
            model.entries[safe: 1]?.color == preview?.color
                && model.curves.curves(of: model, plane: model.viewport.plane, size: size)
                    .first?.pieces == preview?.pieces
        )
        check("the graph has no preview any more", model.namePlaces.frames.count == 1)

        click(place(.curve, 0))
        waitForFormulas()
        check(
            "the list opens again, with letters that are free",
            model.formulas?.texts[safe: 2] == "v = a1 t^2 + b1 t + c1",
            "\(model.formulas?.texts ?? [])")
        let graph = CGPoint(x: 900, y: 500)
        check(
            "while it is open, nothing under it takes clicks or scrolls",
            host.hitTest(graph) is BesideList.Catcher
                && host.hitTest(place(.line, 0)) is BesideList.Catcher,
            "\(String(describing: host.hitTest(graph)))")
        click(graph)
        check("a click elsewhere closes it", model.formulas == nil && texts.count == 3)
        check("and then the graph takes them again", host.hitTest(graph) is GraphEventView)
        model.requestFocus(id(2), caret: .end)
        settle()
        click(place(.curve, 0))
        waitForFormulas()
        click(place(ofFormula: 2, 0))
        check("what is there already is not added again", texts.count == 3 && cursorLine == id(1))
        click(place(.curve, 0), clicks: 2)
        waitForFormulas()
        check("a double click on the button opens it as well", model.formulas != nil)
        click(place(.curve, 0))
        check("one more click closes it", model.formulas == nil)
        model.showMatrixSizes()
        model.showFormulas(id(0))  // as the menu does
        waitForFormulas()
        check(
            "only one list is open at a time", model.formulas != nil && model.matrixSizes == nil)
        model.closeFormulas()

        // The list in a window that is too low for it
        window.setContentSize(CGSize(width: 700, height: 420))
        settle(0.3)
        model.showFormulas(id(0))
        waitForFormulas()
        model.closeFormulas()
        settle()
    }

    private func keysInTheList() {
        openTable("t\tT\n0\t86.0\n2\t77.4\n4\t69.9\n6\t63.6\n8\t58.0\n10\t53.3\n15\t44.1\n30\t30.3")
        click(place(.curve, 0))
        waitForFormulas()
        let down: (UInt16, String) = (125, "\u{F701}")
        let up: (UInt16, String) = (126, "\u{F700}")
        pressKey(down.0, down.1)
        pressKey(down.0, down.1)
        check("↓ goes through the list", model.formulas?.selection == 1)
        pressKey(up.0, up.1)
        pressKey(up.0, up.1)
        check("and ↑ back, to the first one", model.formulas?.selection == 0)
        for _ in 0..<20 { pressKey(down.0, down.1) }
        let last = model.formulas?.selection
        check(
            "it leaves out those that do not fit", last == 6,
            "\(String(describing: last)): \(model.formulas?.texts[safe: last ?? 0] ?? "")")
        pressKey(36, "\r")
        check(
            "Return takes the chosen one",
            texts == ["", "T = a e^(k t) + c", ""] && model.formulas == nil && cursorLine == id(1),
            "\(texts)")
        click(place(.curve, 0))
        waitForFormulas()
        pressKey(53, "\u{1B}")
        check("Esc closes the list", model.formulas == nil && texts.count == 3, "\(texts)")
        click(place(.curve, 0))
        waitForFormulas()
        pressKey(0, "a")
        check("and so does any other key", model.formulas == nil)
        click(place(.curve, 0))
        waitForFormulas()
        model.undo()
        settle()
        check("and a change of the sheet", model.formulas == nil && texts.count == 2, "\(texts)")
    }

    // MARK: Lines that are typed

    private func otherLines() {
        // Two columns, letters that have values, and a slider
        openTable(
            "t\tv\tw\n0\t1\t9\n1\t3\t7.4\n2\t5.2\t6\n3\t6.9\t5", ["m = 2", "w = a t^2 + b t + 9"])
        click(0, 2, 1)
        click(place(.line, 0))
        check(
            "the buttons are for the chosen column, with letters that are free",
            texts[safe: 1] == "w = m1 t + b" || texts[safe: 1] == "w = m1 t + b1", "\(texts)")
        model.undo()
        settle()
        model.requestFocus(id(1), caret: .end)
        settle()
        keys("⌘a⌫")
        type("a = 0.2")
        settle()
        let before = fit(2)
        check(
            "a letter with a value stays",
            before?.notes.contains { $0.hasPrefix("a stays") } == true && numbers(2).count == 1,
            "\(before?.notes ?? []), \(numbers(2))")
        let label = model.namePlaces.frames[id(2)]
        let color = model.entries[safe: 2]?.color
        model.slideStarted(id(1))
        model.slide(id(1), to: 0.6)
        settle()
        check(
            "its slider changes the fit at once",
            fit(2)?.rSquared != before?.rSquared && model.entries[safe: 2]?.color == color
                && label != nil, "\(fit(2)?.rSquared ?? "")")
        model.slideEnded(id(1))

        // While one types, the lines below stay where they are.
        openTable("x\ty\n1\t2\n2\t4.1\n3\t5.9", [""])
        model.requestFocus(id(1), caret: .end)
        settle()
        type("y = m x")
        settle(1)
        check(
            "y = m x is a fit as soon as it is typed",
            numbers(1).count == 1 && fit(1)?.rSquared == "0.9975",
            "\(numbers(1)), \(fit(1)?.rSquared ?? "")")
        let below = top(2)
        type("+")
        let typing = top(2)
        type("b")
        settle(0.1)
        check(
            "while a fit is typed, the lines below do not go up",
            typing == below && top(2) <= below && numbers(1).count == 2,
            "\(below), \(typing), \(top(2))")
        settle(1)

        // The derivative of a fit, in the letter of the table
        openTable(SelfTestRun.trolley, ["v = u + a t", "v'(t)"])
        model.select(nil)
        settle(1)
        model.writeNote(id(2))
        settle()
        check(
            "v'(t) has a number for each t, and a button writes v'(x), which the graph shows",
            texts[safe: 2] == "v'(x)" && model.lines[safe: 2]?.hasCurve == true, "\(texts)")
        model.removeTable(id(0))
        settle()
        check(
            "without the table, the line has no numbers", fit(0) == nil && numbers(0).isEmpty,
            "\(texts), \(numbers(0))")
        model.undo()
        settle()
        check("Undo brings them back", fit(1)?.rSquared == "0.9995")
    }

    private func manyRows() {
        openTable(
            "x\ty\n"
                + (0..<10000).map { i in
                    let x = Double(i) / 1000
                    return "\(x)\t\(3 * sin(2 * x) + 5 + Double((i * 7919) % 1000) / 2000)"
                }.joined(separator: "\n"))
        let begin = Date()
        model.showFormulas(id(0))
        let click = Date().timeIntervalSince(begin) * 1000
        waitForFormulas()
        let all = Date().timeIntervalSince(begin) * 1000 - 200
        check(
            "with ten thousand points, the list comes a little later",
            model.formulas?.sheet != nil && model.formulas?.reason(9) == nil,
            "\(model.formulas?.reason(9) ?? "")")
        let start = Date()
        model.selectFormula(9)
        host.layoutSubtreeIfNeeded()
        host.display()
        let select = Date().timeIntervalSince(start) * 1000
        print(
            String(
                format:
                    "      10000 points: %.0f ms for the click, %.0f ms until the list is there, "
                    + "%.0f ms for a preview", click, all, select))
        model.closeFormulas()
        settle()
    }
}
