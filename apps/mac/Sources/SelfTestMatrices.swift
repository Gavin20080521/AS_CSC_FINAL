// The checks of systems of equations and of matrices (docs/07-mac-app.md, section 3, step 23), with
// real keys and clicks. What is calculated is checked in tests/sheet_system_tests.cpp and
// tests/sheet_matrix_tests.cpp, and what each key does in tests/editor_tests.cpp.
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

    /// Opens the squares of the button Matrix, adds a matrix, or types in one.
    func anythingInMatrices(_ dice: inout Dice) {
        switch dice(8) {
        case 0: model.showMatrixSizes()
        case 1:
            model.showMatrixSizes()
            guard model.matrixSizes != nil else { return }  // it was open
            settle(0.01)
            for _ in 0...dice(4) { pressKey(UInt16(123 + dice(4)), "\u{F701}") }
            if dice(3) > 0 { pressKey(dice(3) == 0 ? 53 : 36, "\r") }
        case 2: model.addMatrix(MatrixSize(rows: 1 + dice(4), columns: 1 + dice(4)))
        case 3: keys(dice.pick(["⇥1⇥a⇥2", "↓", "⇧⇥⌫⌫", "1,2;3", "⇧→⇧→"]), wait: 0)
        default:
            model.requestFocus(id(model.entries.count - 1), caret: .end)
            settle(0.01)
            type(
                dice.pick([
                    "A = [2, 1; 1, -1]", "B=[1,a;0,1", "A^-1", "A B", "det(A)", "[[1,2][3,4]]",
                    "A^T A", "rref([A,", "[1,2;3", "A[1,2]", "C=A^2", "A [5, 1]", "A x",
                    "[x...3; 1,2", "norm([a,1])",
                ]))
        }
    }

    /// What is wrong with the matrices, or nil.
    func troubleWithMatrices() -> String? {
        func isWhole(_ row: TypedRow) -> Bool {
            row.items.allSatisfy { item in
                let columns = Int(item.text) ?? 0
                let isFull = columns > 0 && item.rows.count % columns == 0 && !item.rows.isEmpty
                return (item.kind != .matrix || isFull) && item.rows.allSatisfy(isWhole)
            }
        }
        for (entry, line) in zip(model.entries, model.lines) {
            if !isWhole(line.typed) { return "a matrix in \(entry.text) has no box somewhere" }
            if line.kind == .matrix && !line.hasCurve && line.isDrawn {
                return "the graph shows the matrix \(entry.text)"
            }
        }
        let lists = [model.matrixSizes != nil, model.distributions != nil, model.formulas != nil]
        return lists.filter { $0 }.count > 1 ? "two lists are open" : nil
    }

    // MARK: Matrices

    /// The matrix that is typed in line i.
    private func matrix(_ i: Int) -> TypedItem? {
        line(i)?.typed.items.first { $0.kind == .matrix }
    }
    /// Its boxes row by row: the place before what is in each, and the middle of it in the window.
    private func boxes(_ i: Int) -> [(place: Int, at: CGPoint)] {
        guard let view = field(i), let matrix = matrix(i) else { return [] }
        return matrix.rows.compactMap { row in
            let place = row.items.first?.place ?? row.end
            guard let start = view.rect(of: place), let end = view.rect(of: row.end) else {
                return nil
            }
            let frame = view.convert(start.union(end), to: host)
            return (place, CGPoint(x: frame.midX, y: frame.midY))
        }
    }

    /// The squares that the button opens.
    private var sizes: (grid: KeyGrid, squares: SizeSquares)? {
        Offscreen.views(KeyGrid.self, in: host).lazy.compactMap { grid in
            grid.content.places.first { $0.isBare }?.squares.map { (grid, $0) }
        }.first
    }
    /// The middle of a square in the window.
    private func place(_ rows: Int, _ columns: Int) -> CGPoint {
        guard let sizes else { return .zero }
        let square = sizes.squares.square(MatrixSize(rows: rows, columns: columns))
        return sizes.grid.convert(CGPoint(x: square.midX, y: square.midY), to: host)
    }
    private var matrixButton: CGPoint {
        CGPoint(x: ContentView.sheetWidth(for: 1180) - 185, y: 20)
    }

    func matrices() {
        open([""])
        showFarAway()
        model.requestFocus(id(0), caret: .end)
        settle()
        click(matrixButton)
        check(
            "the button Matrix opens squares for the size of a new one",
            model.matrixSizes == MatrixSizes(chosen: MatrixSize(rows: 2, columns: 2), isNew: true)
                && sizes != nil && texts == [""], "\(String(describing: model.matrixSizes))")
        if let grid = sizes?.grid {
            grid.mouseMoved(with: mouse(.mouseMoved, at: place(3, 4), in: host))
            check(
                "those up to the pointer are the size",
                model.matrixSizes?.chosen == MatrixSize(rows: 3, columns: 4),
                "\(String(describing: model.matrixSizes))")
            let elements = grid.accessibilityChildren() as? [KeyGrid.KeyElement] ?? []
            check(
                "VoiceOver has all of them",
                elements.count == 36
                    && elements[safe: 8]?.accessibilityLabel() == "Matrix with 2 rows, 3 columns",
                "\(elements.count), \(elements[safe: 8]?.accessibilityLabel() ?? "")")
        }
        click(place(2, 3))
        check(
            "a click writes A = and a matrix with empty boxes, and the cursor is in the first",
            texts == ["A=[,,;,,]", ""] && model.matrixSizes == nil && cursorLine == id(0)
                && boxes(0).count == 6 && editing.caret == boxes(0).first?.place
                && model.undoName == "Add Matrix", "\(texts), \(editing.caret)")
        let empty = boxes(0).map(\.at)
        keys("2")
        let typed = boxes(0).map(\.at)
        check(
            "nothing moves when a digit comes into a box",
            zip(empty, typed).allSatisfy { abs($0.x - $1.x) < 1 && abs($0.y - $1.y) < 1 },
            "\(empty), \(typed)")
        keys("⇥1⇥3⇥1⇥-1⇥4")
        let full = boxes(0).map(\.at)
        check(
            "Tab goes from box to box",
            texts[safe: 0] == "A=[2,1,3;1,-1,4]" && line(0)?.kind == .matrix, "\(texts)")
        check(
            "the numbers are in rows, and each column is around its middle",
            full.count == 6
                && full.allSatisfy { point in
                    full.filter { abs($0.x - point.x) < 1 }.count == 2
                        && full.filter { abs($0.y - point.y) < 1 }.count == 3
                } && abs(full[3].y - full[0].y - 24) < 2, "\(full)")
        keys("⇥")
        check("and from the last one out of the matrix", editing.isAtEnd)
        keys("⏎")
        check("Return goes on below", cursorLine == id(1) && texts.count == 2, "\(texts)")

        click(full[safe: 4] ?? .zero)
        let five = matrix(0)?.rows[safe: 4]
        check(
            "a click puts the cursor into a box",
            cursorLine == id(0)
                && ((five?.items.first?.place ?? 99)...(five?.end ?? 99)).contains(editing.caret),
            "\(editing.caret)")
        keys("↑")
        check(
            "↑ goes to the number above",
            editing.caret == boxes(0)[safe: 1]?.place
                || editing.caret == matrix(0)?.rows[safe: 1]?.end, "\(editing.caret)")
        sizesOfMatrices()
        resultsWithMatrices()
    }

    private func sizesOfMatrices() {
        click(matrixButton)
        check(
            "in a matrix, the button shows its size",
            model.matrixSizes == MatrixSizes(chosen: MatrixSize(rows: 2, columns: 3), isNew: false),
            "\(String(describing: model.matrixSizes))")
        pressKey(124, "\u{F703}")
        pressKey(126, "\u{F700}")
        pressKey(126, "\u{F700}")
        pressKey(125, "\u{F701}")
        check(
            "the keys with arrows choose another one",
            model.matrixSizes?.chosen == MatrixSize(rows: 2, columns: 4),
            "\(String(describing: model.matrixSizes))")
        pressKey(36, "\r")
        check(
            "and Return takes it: the numbers stay where they are",
            texts == ["A=[2,1,3,;1,-1,4,]", ""] && editing.caret == boxes(0)[safe: 3]?.place
                && model.undoName == "Change Matrix Size", "\(texts), \(editing.caret)")
        model.undo()
        settle()
        check("Undo gives back the old size", texts == ["A=[2,1,3;1,-1,4]", ""], "\(texts)")

        model.requestFocus(id(1), caret: .end)
        settle()
        type("2A+")
        click(matrixButton)
        click(place(2, 3))
        keys("1⇥1⇥1⇥1⇥1⇥1")
        check(
            "where a value is missing, a new matrix goes to the cursor",
            texts == ["A=[2,1,3;1,-1,4]", "2A+[1,1,1;1,1,1]", ""]
                && line(1)?.resultText == "[5, 3, 7; 3, -1, 9]",
            "\(texts), \(line(1)?.resultText ?? "")")
        model.requestFocus(id(0), caret: .end)
        settle()
        click(matrixButton)
        pressKey(36, "\r")
        check(
            "and elsewhere below the line, with the next letter as its name",
            texts == ["A=[2,1,3;1,-1,4]", "B=[,;,]", "2A+[1,1,1;1,1,1]", ""]
                && cursorLine == id(1) && editing.caret == boxes(1).first?.place, "\(texts)")
        model.undo()
        settle()
        check("one step takes it away", texts.count == 3, "\(texts)")

        for (name, close) in [
            ("Esc", { self.pressKey(53, "\u{1B}") }),
            ("the button", { self.click(self.matrixButton) }),
            ("a click elsewhere", { self.click(CGPoint(x: 900, y: 500)) }),
        ] as [(String, () -> Void)] {
            click(matrixButton)
            let wasOpen = model.matrixSizes != nil
            close()
            check(
                "\(name) closes the squares",
                wasOpen && model.matrixSizes == nil && texts.count == 3, "\(wasOpen), \(texts)")
        }
        window.setContentSize(CGSize(width: 380, height: 420))
        settle(0.3)
        click(CGPoint(x: 238, y: 20))
        check(
            "in a narrow window, the button is there too, and has room for its squares",
            sizes.map { host.bounds.contains($0.grid.convert($0.grid.bounds, to: host)) } == true)
        model.closeMatrixSizes()
        settle()
    }

    private func resultsWithMatrices() {
        open(["A = [2, 1; 1, -1]", "A^-1", "A^-1 [5, 1]", "det(A)", "A = A", ""])
        let inverse = line(1)?.result
        check(
            "the inverse has fractions, in rows",
            line(1)?.kind == .matrix && inverse?.kind == .matrix && inverse?.text == "2"
                && inverse?.parts.count == 4 && line(1)?.resultText == "[1/3, 1/3; 1/3, -2/3]",
            "\(line(1)?.resultText ?? ""), \(String(describing: inverse?.kind))")
        check(
            "and room for them, which a list does not need",
            top(1) - top(2) > 100 && top(2) - top(3) < 60,
            "\(top(1) - top(2)), \(top(2) - top(3))")
        check(
            "and it solves a system",
            line(2)?.resultText == "[2, 1]" && line(3)?.resultText == "-3",
            "\(line(2)?.resultText ?? ""), \(line(3)?.resultText ?? "")")
        check(
            "the graph has nothing of them",
            model.lines.prefix(4).allSatisfy { !$0.isDrawn && !$0.hasColor })

        open(["u = [1, 2, 3]", "v = [4, 5, 6]", "u*v", ""])
        showFarAway()
        check(
            "u · v is number by number, and says so",
            line(2)?.resultText == "[4, 10, 18]" && model.hint(for: 2)?.writeButton == "dot(u, v)",
            "\(String(describing: model.hint(for: 2)))")
        clickHint(of: 2, 0, below: true)
        check(
            "a button writes the dot product",
            texts[safe: 2] == "dot(u, v)" && line(2)?.resultText == "32"
                && model.hint(for: 2) == nil, texts[safe: 2])
        model.undo()
        settle(0.3)
        clickHint(of: 2, 1, below: true)
        check(
            "and another one the cross product",
            texts[safe: 2] == "cross(u, v)" && line(2)?.resultText == "[-3, 6, -3]",
            "\(texts), \(line(2)?.resultText ?? "")")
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

        open(["", ""])
        showFarAway()
        model.requestFocus(id(0), caret: .end)
        settle()
        type("{2x+y=5,x-y=1}")
        let message = line(0)?.problem.message
        model.correct(id(0))
        settle()
        check(
            "braces around the equations are too much, and a button takes them away",
            message == "Equations are written without brackets"
                && texts[safe: 0] == "2x+y=5,x-y=1" && rows(0) == ["x = 2", "y = 1"],
            "\(message ?? ""), \(texts), \(rows(0))")
    }
}
