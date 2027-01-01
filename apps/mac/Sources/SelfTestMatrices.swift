// The checks of systems of equations (docs/07-mac-app.md, section 3, step 23), with real keys and
// clicks. Their solutions are checked in tests/sheet_system_tests.cpp, and what each key does in
// tests/editor_tests.cpp.
import AppKit

extension SelfTestRun {
    private func line(_ i: Int) -> LineInfo? { model.lines[safe: i] }
    private func rows(_ i: Int) -> [String] { (line(i)?.rows ?? []).map(\.text) }

    /// The first places of the rows of line i, and where the cursor is there, in the window.
    private func starts(_ i: Int) -> [(place: Int, at: CGRect)] {
        guard let view = field(i), let items = line(i)?.typed.items else { return [] }
        let places = [0] + items.filter { $0.kind == .nextRow }.map { $0.place + 1 }
        return places.compactMap { place in
            view.rect(of: place).map { (place, view.convert($0, to: host)) }
        }
    }

    // MARK: Whatever is done

    /// Types a system of equations, or a part of one.
    func anythingInRows(_ dice: inout Dice) {
        model.requestFocus(id(model.entries.count - 1), caret: .end)
        settle(0.01)
        type(
            dice.pick([
                "2x + y = 5, x - y = 1", "x + y = a, x - y = 1", "x + y = 1, x + y = 2",
                "x + y = 2,",
                "m + n = 6, m - n = 1, m", "x + y + z = 6, x - y = 1", "a = 2, b = 3",
                "x y = 6, x = 2",
                "x/2 + y = 5, 2x", "y = 2x + 1, y = 3 - x",
            ]))
    }

    /// What is wrong with the lines in rows, or nil.
    func troubleWithRows() -> String? {
        for (entry, line) in zip(model.entries, model.lines) {
            if line.joinedRows == 1 || line.joinedRows > line.rows.count {
                return "\(line.joinedRows) of \(line.rows.count) rows of \(entry.text) are joined"
            }
            let commas = line.typed.items.filter { $0.kind == .nextRow }.count
            if line.joinedRows > 0 && commas == 0 { return "\(entry.text) is not in rows" }
        }
        return nil
    }

    // MARK: Systems of equations

    func systems() {
        open(["", ""])
        model.requestFocus(id(0), caret: .end)
        settle(0.3)
        type("2x+y=5")
        let alone = starts(0)
        let below = top(1)
        type(",")
        settle(0.2)
        let both = starts(0)
        check(
            "behind a comma, the next equation goes one row lower",
            both.count == 2 && abs(both[1].at.minY - both[0].at.minY - 26) < 0.1
                && editing.caret == both[1].place, "\(both)")
        check(
            "the first one stays as high as it was, and the line below makes room",
            abs((both.first?.at.minY ?? 0) - (alone.first?.at.minY ?? 0)) < 0.1
                && abs(top(1) - (below - 26)) <= 1,
            "\(both.first?.at.minY ?? 0), \(alone.first?.at.minY ?? 0); \(below), \(top(1))")
        type("x-y=1")
        check(
            "the solution has a row for each unknown, and both belong together",
            rows(0) == ["x = 2", "y = 1"] && line(0)?.joinedRows == 2
                && line(0)?.resultText == "x = 2, y = 1", "\(rows(0))")
        check(
            "the graph has nothing of it", line(0)?.isDrawn == false && line(0)?.hasColor == false)

        pressLeft()
        pressUp()
        check(
            "↑ goes to the equation above, to the nearest place",
            editing.caret == 5, "\(editing.caret)")
        pressDown()
        check("and ↓ back, to the nearest place", editing.caret == 12, "\(editing.caret)")
        pressReturn()
        check(
            "Return does not break it, but goes to the next line",
            texts == ["2x+y=5,x-y=1", ""] && cursorLine == id(1), "\(texts)")
        pressUp()
        check(
            "↑ from the next line goes to the last row",
            cursorLine == id(0) && editing.caret >= 7, "\(editing.caret)")

        guard let view = field(0), let second = view.rect(of: 9), let first = view.rect(of: 2)
        else {
            return check("the line is in the window", false)
        }
        view.mouseDown(
            with: mouse(.leftMouseDown, at: CGPoint(x: first.midX, y: first.midY), in: view))
        view.mouseDragged(
            with: mouse(.leftMouseDragged, at: CGPoint(x: second.midX, y: second.midY), in: view))
        view.mouseUp(
            with: mouse(.leftMouseUp, at: CGPoint(x: second.midX, y: second.midY), in: view))
        settle()
        check(
            "the mouse selects from one row to the next",
            editing.selection == 2..<9 && editing.selectedText == "+y=5,x-", editing.selectedText)
        pressBackspace()
        check(
            "without the comma, it is one row again",
            texts[safe: 0] == "2xy=1" && starts(0).count == 1, texts[safe: 0])
        model.undo()
        settle()
        check("and Undo brings them back", rows(0) == ["x = 2", "y = 1"], "\(texts)")

        open([
            "x + y = 2, 2x + 2y = 4", "x + y = 1, x + y = 2", "a + b = 5, a - b = 1", "a = 4", "",
        ])
        check(
            "what can be any number is said above the solutions",
            rows(0) == ["Infinitely many solutions", "x = 2 - y"] && line(0)?.joinedRows == 0,
            "\(rows(0))")
        check(
            "no solution, and the value that another line gives",
            rows(1) == ["No solution"] && rows(2) == ["No solution"]
                && line(2)?.note?.message == "a is 4 here, because another line says so",
            line(2)?.note?.message)
    }
}
