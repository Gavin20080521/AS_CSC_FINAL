// The checks of complex numbers (docs/07-mac-app.md, section 3, step 23), with real keys and clicks.
// The numbers themselves, and what the lines mean, are checked in tests/sheet_complex_tests.cpp.
import AppKit

extension SelfTestRun {
    private func line(_ i: Int) -> LineInfo? { model.lines[safe: i] }
    /// The rows of an equation, and the angle of a number in gray, with a plain space for each one
    /// that does not break.
    private func rows(_ i: Int) -> [String] { (line(i)?.rows ?? []).map { plain($0.text) } }
    private func polar(_ i: Int) -> String { plain(line(i)?.polar?.text ?? "none") }
    private func plain(_ text: String) -> String {
        text.replacingOccurrences(of: "\u{A0}", with: " ")
    }
    /// The middle of the button below the solutions in line i, at the right end.
    private func solutionsButton(_ i: Int) -> CGPoint? {
        guard let next = field(i + 1) else { return nil }
        let frame = next.convert(next.bounds, to: host)
        let right = ContentView.sheetWidth(for: host.bounds.width) - RowView.deleteColumn
        // The next line is higher if it has a tall formula, so this one must have none.
        return CGPoint(x: right - 60, y: frame.minY - 2 * RowView.padding - 1 - 10)
    }

    // MARK: Whatever is done

    /// Types a line with complex numbers, or shows all solutions of an equation, or only the real
    /// ones.
    func anythingComplex(_ dice: inout Dice) {
        let equations = model.lines.indices.filter { line($0)?.complexButton.isEmpty == false }
        if !equations.isEmpty, dice(2) == 0 {
            let i = dice.pick(equations)
            trace("all solutions of \(i) of \(texts)")
            return model.showSolutions(id(i), all: !model.entries[i].allSolutions)
        }
        model.requestFocus(id(model.entries.count - 1), caret: .end)
        settle(0.01)
        type(
            dice.pick([
                "w = 3 + 4i", "w = a + 2i", "(2 + 3i)(1 - i)", "x^3 = 8", "z^3 = 8", "z^2 = w",
                "z^2 + a z + 5", "z^2 + a z + 5 = 0", "x^4 = a", "sqrt(-a)", "arg(w)", "|w|", "w^",
                "2i", "y = |x + a i|", "conj(w", "x^2 + 2x + 5 = 0", "e^(i a)", "(300, 40) + i",
            ]))
    }

    /// What is wrong with the lines that have complex numbers, or nil.
    func troubleWithComplexNumbers() -> String? {
        for (entry, line) in zip(model.entries, model.lines) {
            if line.hasComplexPoints && entry.color == nil { return "\(entry.text) has no color" }
            if line.polar != nil && line.value.isFinite { return "\(entry.text) is real" }
            let showsAll = line.complexButton == "Show Only Real Solutions"
            if !line.complexButton.isEmpty && showsAll != entry.allSolutions {
                return "the button of \(entry.text) says \(line.complexButton)"
            }
        }
        return nil
    }

    // MARK: Numbers

    func complexNumbers() {
        open(["(2 + 3i)(1 - i)", "w = 3 + 4i", "arg(w)", "|w|", "sqrt(-4)", "e^(2i)", ""])
        check(
            "below a complex number is the same one with its angle",
            line(0)?.resultText == "5 + i" && polar(0) == "≈ √26 e^(0.1973955598i)", polar(0))
        check(
            "both can be copied",
            line(0)?.copies == ["5 + i"]
                && line(0)?.polar?.copies == ["√26 e^(0.1973955598i)"],
            "\(line(0)?.polar?.copies ?? [])")
        check(
            "w = 3 + 4i has only its angle, and |w| is 5",
            line(1)?.result == nil && line(1)?.polar != nil && line(3)?.value == 5,
            line(1)?.resultText)
        check(
            "√-4 is 2i, and the line says why",
            line(4)?.resultText == "2i" && line(4)?.polar == nil
                && line(4)?.note?.message == "Not a real number, because −4 is negative",
            line(4)?.note?.message)
        check("e^(2i) has its angle in it already", line(5)?.polar == nil)
        check(
            "w is a point on the graph, with a color and its name",
            words(3, 4) == ["w = 3 + 4i"] && model.entries[safe: 1]?.color != nil
                && model.namePlaces.frames[id(1)] != nil, "\(words(3, 4))")
        check(
            "the other numbers are not",
            [0, 2, 3, 4, 5].allSatisfy { model.entries[safe: $0]?.color == nil })
        model.setDegrees(true)
        settle()
        check(
            "arg goes with the unit for angles, the angle in gray does not",
            line(2)?.resultText == "53.13010235" && polar(1) == "≈ 5e^(0.927295218i)",
            line(2)?.resultText)

        open(["w = 3", ""])
        let usual = model.viewport.plane
        model.slide(id(0), to: 4)
        check("w = 3 has a slider", texts[safe: 0] == "w = 4" && model.slider(of: 0) != nil)
        model.requestFocus(id(0), caret: .end)
        settle()
        type("0i")
        check(
            "but w = 40i has none, and the graph shows it",
            model.slider(of: 0) == nil && isSeen(0, 40) && words(0, 40) == ["w = 40i"],
            "\(words(0, 40))")
        model.toggleHidden(id(0))
        settle()
        check("unless it is hidden", words(0, 40).isEmpty && model.viewport.plane == usual)
        solutions()
        solutionsOnTheGraph()
    }

    // MARK: Solutions of equations

    private func solutions() {
        open(["x^3 = 8", "x^2 + 2x + 5 = 0", "x^2 = 4", ""])
        showFarAway()
        let all = ["x = 2", "x = -1 ± √3 i ≈ -1 ± 1.732050808i"]
        check(
            "an equation with real solutions says that there are others",
            rows(0) == ["x = 2"] && line(0)?.complexButton == "Show 2 Complex Solutions",
            line(0)?.complexButton)
        check(
            "one without shows those that it has",
            rows(1) == ["No real solution", "x = -1 ± 2i"] && line(1)?.complexButton == ""
                && line(2)?.complexButton == "", "\(rows(1))")
        let below = top(1)
        click(solutionsButton(0) ?? .zero)
        check(
            "a click on the button shows them",
            rows(0) == all && line(0)?.complexButton == "Show Only Real Solutions"
                && model.undoName == "Show Complex Solutions" && top(1) < below - 20,
            "\(rows(0)), \(below) → \(top(1))")
        model.saveNow()
        let again = SheetModel(storage: Storage(folder: folder))
        check(
            "they are there again the next time",
            again.lines[safe: 0]?.rows == line(0)?.rows && again.lines[safe: 1]?.rows.count == 2,
            "\(again.lines[safe: 0]?.rows.map(\.text) ?? [])")
        click(solutionsButton(0) ?? .zero)
        check(
            "and another click hides them", rows(0) == ["x = 2"] && top(1) == below,
            "\(rows(0)), \(below) → \(top(1))")
        model.undo()
        model.undo()
        settle()
        check(
            "both can be undone", rows(0) == ["x = 2"] && model.undoName == nil, "\(rows(0))")
        model.redo()
        settle()
        check("and done again", rows(0).count == 2)
        model.requestFocus(id(0), caret: .end)
        settle()
        keys("⌘a⌫")
        type("x^5 = 32")
        check(
            "what is written on the emptied line shows only its real solution",
            rows(0) == ["x = 2"] && line(0)?.complexButton == "Show 4 Complex Solutions",
            "\(rows(0))")

        model.requestFocus(id(3), caret: .end)
        settle(1)
        type("x^3 = 8")
        type("+1")
        // The empty line below this one.
        let typing = top(4)
        settle(1.2)
        check(
            "the button waits until there is a pause in typing", top(4) < typing - 20,
            "\(typing) → \(top(4))")
        let resting = top(4)
        type("9")
        check("and then it keeps its place", top(4) == resting, "\(resting) → \(top(4))")
    }

    private func solutionsOnTheGraph() {
        open(["z^3 = 8", "a = 4", "z^2 + a = 0", "z^2 = 3 + 4i", ""])
        let usual = model.viewport.plane
        let root3 = 3.0.squareRoot()
        check(
            "an equation for z shows all its solutions at once",
            rows(0) == ["z = 2", "z = -1 ± √3 i ≈ -1 ± 1.732050808i"]
                && line(0)?.complexButton == "" && rows(3) == ["z = 2 + i", "z = -2 - i"],
            "\(rows(0)), \(rows(3))")
        check(
            "and they are points on the graph",
            words(2, 0) == ["z = 2"] && words(-1, root3) == ["z = −1 + √3 i"]
                && words(-1, -root3) == ["z = −1 − √3 i"] && words(-2, -1) == ["z = −2 − i"],
            "\(words(-1, root3))")
        check(
            "without a name beside one of them, but with a color",
            [0, 2, 3].allSatisfy {
                model.namePlaces.frames[id($0)] == nil && model.entries[safe: $0]?.color != nil
            })
        model.slideStarted(id(1))
        model.slide(id(1), to: 2)
        settle()
        check(
            "they follow a slider, and the graph stays",
            words(0, 2.0.squareRoot()) == ["z = √2 i"] && model.viewport.plane == usual,
            "\(words(0, 2.0.squareRoot()))")
        model.slideEnded(id(1))
        model.toggleHidden(id(0))
        settle()
        check("they can be hidden", words(-1, root3).isEmpty)
        model.requestFocus(id(4), caret: .end)
        settle()
        type("z^2 + 900 = 0")
        check("the graph shows those that are far away", isSeen(0, 30) && isSeen(0, -30))
        type("i")
        check(
            "also of an equation with complex numbers",
            line(4)?.kind == .equation && rows(4) == ["z = ±30i"], "\(rows(4))")
    }
}
