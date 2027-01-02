// The checks of the keypad (docs/07-mac-app.md, section 3, "The keypad"), with real clicks on its
// keys. What a name with a key of its own does in a line is checked in tests/editor_tests.cpp.
import AppKit
import CalcSheetC

extension SelfTestRun {
    /// The keys that can be clicked now: those of the list of functions, if it is open, and the page
    /// of the keypad.
    private var grids: [KeyGrid] {
        Offscreen.views(KeyGrid.self, in: host).sorted {
            $0.accessibilityLabel() == "Functions" && $1.accessibilityLabel() != "Functions"
        }
    }

    /// The middle of the first key that `suits`, scrolled into sight.
    private func place(where suits: (KeypadKey) -> Bool) -> CGPoint? {
        for grid in grids {
            guard let key = grid.content.places.first(where: { suits($0.key) }) else { continue }
            if !grid.visibleRect.contains(key.frame) {
                grid.scrollToVisible(key.frame)
                settle(0.05)
            }
            return grid.convert(CGPoint(x: key.frame.midX, y: key.frame.midY), to: host)
        }
        return nil
    }

    /// A quick click: a key does its work at once.
    private func tap(_ place: CGPoint, clicks: Int = 1) {
        for n in 1...clicks {
            post([
                mouse(.leftMouseDown, at: place, in: host, clicks: n),
                mouse(.leftMouseUp, at: place, in: host, clicks: n),
            ])
        }
        settle(0.04)
    }

    private func tap(_ action: KeypadKey.Action, clicks: Int = 1) {
        guard let place = place(where: { $0.action == action }) else {
            return check("the key \(action) is there", false)
        }
        tap(place, clicks: clicks)
    }

    /// Keys that type nothing themselves.
    private static let commands: [String: KeypadKey.Action] = [
        "ABC": .page(.letters), "123": .page(.numbers), "Functions": .functions, "→": .right,
        "⏎": .enter,
    ]

    /// A square for the size of a matrix, in the list of functions.
    private func tap(_ size: MatrixSize) {
        let list = grids.first
        guard let list, let squares = list.content.places.compactMap(\.squares).first else {
            return check("there are squares for the size of a matrix", false)
        }
        let square = squares.square(size)
        list.scrollToVisible(square)
        tap(list.convert(CGPoint(x: square.midX, y: square.midY), to: host))
    }

    /// Clicks the keys that type these texts, one after the other: "x ² + 1". "2×3" is the square for
    /// 2 rows and 3 columns.
    private func tap(_ texts: String) {
        for text in texts.split(separator: " ").map(String.init) {
            let size = text.split(separator: "×").compactMap { Int($0) }
            if size.count == 2 {
                tap(MatrixSize(rows: size[0], columns: size[1]))
                continue
            }
            if let command = SelfTestRun.commands[text] {
                tap(command)
                continue
            }
            guard let place = place(where: { $0.typed.joined() == text }) else {
                check("the key \(text) is there", false)
                continue
            }
            tap(place)
        }
    }

    /// Opens a sheet with the keypad, and the cursor at the end of the last line.
    private func openWithKeypad(_ texts: [String], height: CGFloat = 760) {
        open(texts, height: height)
        showFarAway()
        model.requestFocus(id(texts.count - 1), caret: .end)
        model.toggleKeypad()
        settle(0.2)
    }

    private var toggle: CGPoint { CGPoint(x: 36, y: host.bounds.height - 25 - keypadHeight) }
    private var keypadHeight: CGFloat {
        model.keypad.isOpen ? KeypadLayout(model.keypad, in: host.bounds.size).size.height : 0
    }
    private func text(_ i: Int) -> String { texts[safe: i] ?? "(no such line)" }

    func keypad() {
        openingTheKeypad()
        typingOnTheKeypad()
        keysOfTheKeypad()
        functionsOfTheKeypad()
        namesOnTheKeypad()
        ansOnTheKeypad()
        distributionsOnTheKeypad()
        matricesOnTheKeypad()
        examplesOnTheKeypad()
        keypadInFields()
        keypadBesideTheSheet()
    }

    /// Presses keys of the keypad, which opens and closes, for `anything`.
    func pressAnyKeys(_ dice: inout Dice) {
        if dice(4) == 0 { model.toggleKeypad() }
        let page = KeypadKey.rows(dice(4) == 0 ? .letters : .numbers, shift: dice(4) == 0)
        let keys =
            page.joined().joined() + KeypadKey.functions.flatMap(\.keys) + model.definedKeys(18)
        for _ in 0...dice(4) {
            var key = dice.pick(Array(keys))
            if case .matrix = key.action {
                key.action = .matrix(MatrixSize(rows: 1 + dice(4), columns: 1 + dice(5)))
            }
            trace("the key \(key.name)")
            model.press(key)
        }
    }

    private func openingTheKeypad() {
        open(["f(x) = x^2 - 2", ""])
        showFarAway()
        model.requestFocus(id(1), caret: .end)
        settle()
        let graph = graphView?.bounds.height ?? 0
        check(
            "the keypad is closed at first", !model.keypad.isOpen && grids.isEmpty,
            "\(grids.count)")
        click(toggle)
        check(
            "the button in the lower left corner opens it",
            model.keypad.isOpen && grids.count == 1
                && graph - (graphView?.bounds.height ?? 0) == keypadHeight,
            "\(grids.count), \(graph) → \(graphView?.bounds.height ?? 0)")
        check("and the cursor stays in its line", cursorLine == id(1))
        check(
            "it is open again the next time",
            Sheets(folder: folder).keypad.isOpen && model.undoName == nil)
        click(toggle)
        check(
            "the same button on top of it closes it", !model.keypad.isOpen && grids.isEmpty,
            "\(grids.count)")
        check("and it stays closed", !Sheets(folder: folder).keypad.isOpen)
        click(toggle, clicks: 2)
        check("a double click opens it, too", model.keypad.isOpen && text(1).isEmpty, text(1))

        model.toggleKeypad()
        window.makeFirstResponder(nil)
        model.select(id(0))
        settle(0.2)
        model.toggleKeypad()
        settle(0.2)
        check(
            "without a cursor, the chosen line gets it",
            cursorLine == id(0) && model.editor?.state.isAtEnd == true,
            "\(String(describing: cursorLine))")
        window.makeFirstResponder(nil)
        settle(0.2)
        tap("+ 1")
        check("also when a key is pressed", text(0) == "f(x) = x^2 - 2+1", text(0))
        window.makeFirstResponder(nil)
        model.select(nil)
        settle(0.2)
        tap("5")
        check("or else the last line", texts == ["f(x) = x^2 - 2+1", "5", ""], "\(texts)")
    }

    private func typingOnTheKeypad() {
        openWithKeypad(["a = 2", ""])
        tap("x ² + 1")
        check("the keys type what is on them", text(1) == "x^2+1", text(1))
        check("into the line with the cursor", cursorLine == id(1))
        tap(.erase)
        tap(.left)
        tap("3")
        check("⌫ and ← do what they do on the keyboard", text(1) == "x^2*3+", text(1))
        tap(.right)
        tap("÷ 7")
        check("and so does →", text(1) == "x^2*3+()/7", text(1))
        for _ in 0..<12 where model.undoName != nil { model.undo() }
        settle(0.2)
        check(
            "each key is a step to undo", texts == ["a = 2", ""] && model.undoName == nil,
            "\(texts)")

        type("a")
        tap("sin( x")
        check(
            "a sin after an a is no asin", text(1) == "a*sin(x)" || text(1) == "a sin(x)", text(1))
        check("and is drawn as a curve", model.lines[safe: 1]?.hasCurve == true)
        tap(.enter)
        check("⏎ goes to the next line", texts.count == 3 && cursorLine == id(2), "\(texts)")
        tap("| 3 − 8 |")
        check("the bars are one key, before and after", text(2) == "abs(3-8)", text(2))
        check("and calculated", model.lines[safe: 2]?.resultText == "5")
        tap(.enter)
        (window.firstResponder as? LineView)?.setMarkedText(
            "^", selectedRange: NSRange(location: 1, length: 0),
            replacementRange: NSRange(location: NSNotFound, length: 0))
        tap("2")
        check(
            "an accent that waits for its letter is typed before", text(3) == "^2",
            text(3))
        model.undo()
        model.undo()
        settle()
        type("3x")
        _ = model.editor?.perform(CalcEditorSelectAll)
        tap("√")
        check(
            "what is selected goes under the root", text(3) == "sqrt(3x)" || text(3) == "√(3x)",
            text(3))
    }

    private func keysOfTheKeypad() {
        openWithKeypad([""])
        tap(.page(.letters))
        check(
            "ABC shows the letters",
            grids.first?.content.places.contains { $0.key.typed == ["q"] } == true)
        tap("r a d i u s")
        check("they are typed one by one", text(0) == "radius", text(0))
        tap(.shift)
        tap("X k")
        check("after ⇧, one letter is a capital", text(0) == "radiusXk", text(0))
        tap(.page(.numbers))
        check(
            "and 123 shows the digits",
            grids.first?.content.places.contains { $0.key.typed == ["7"] } == true)

        // Holding a key down
        guard let place = place(where: { $0.action == .erase }) else { return }
        post([mouse(.leftMouseDown, at: place, in: host)])
        check("a key works as soon as it is pressed", text(0) == "radiusX", text(0))
        let limit = Date().addingTimeInterval(8)
        while text(0) != "" && Date() < limit { settle(0.05) }
        check("⌫ goes on while it is held down", text(0) == "", text(0))
        post([mouse(.leftMouseUp, at: place, in: host)])
        tap("x")
        settle(0.7)
        check("until it is let go", text(0) == "x", text(0))
        tap(self.place(where: { $0.typed == ["7"] }) ?? .zero, clicks: 3)
        check("fast clicks are keys, too", text(0) == "x777" || text(0) == "x 777", text(0))

        if let grid = grids.first, let place = grid.content.places.first,
            let key = grid.accessibilityChildren()?.first as? KeyGrid.KeyElement
        {
            let frame = window.convertToScreen(grid.convert(place.frame, to: nil))
            check(
                "VoiceOver finds the keys where they are",
                key.accessibilityLabel() == "x" && key.accessibilityFrame() == frame,
                "\(key.accessibilityFrame()), \(frame)")
            model.requestFocus(id(1), caret: .end)
            settle()
            check(
                "and presses them", key.accessibilityPerformPress() && text(1) == "x",
                "\(texts)")
        }

        // Every key gives something of its own that the line can show.
        var faces: [String: String] = [:]
        var wrong: [String] = []
        let keys =
            [Keypad.Page.numbers, .letters].flatMap { page in
                [false, true].flatMap { KeypadKey.rows(page, shift: $0).joined().joined() }
            } + KeypadKey.functions.flatMap(\.keys)
        for key in keys where !key.typed.isEmpty {
            let editor = LineEditor(id: 0, text: "")
            if case .distribution(let kind) = key.action {
                _ = editor.typeDistribution(kind, in: model.sheet, line: model.entries.count)
            } else {
                for stroke in key.typed {
                    _ =
                        key.typed == [stroke] && stroke.count == 1
                        ? editor.type(stroke) : editor.typeName(stroke)
                }
            }
            let typed = editor.state.text
            // Alone, a ) or a point is nothing yet.
            let isWrong = editor.state.row.items.contains { $0.kind == .wrong }
            if typed.isEmpty || (isWrong && ![")", ".", "_"].contains(typed)) {
                wrong.append(key.name)
            }
            if let other = faces[typed], other != key.name {
                wrong.append("\(key.name) = \(other)")
            }
            faces[typed] = key.name
        }
        check("each key types something else", wrong.isEmpty, "\(wrong)")

        // Which names there are is decided in libs/sheet. A new one must get a key.
        let typed = Set((keys + [.ans]).flatMap(\.typed))
        let others = [
            "sqrt": "√", "cbrt": "∛", "abs": "|", "int": "∫", "degrees": "°", "factorial": "!",
            "asin": "arcsin(", "acos": "arccos(", "atan": "arctan(", "exp": "^",
        ]
        let missing = (0..<calc_known_name_count()).map {
            String(cString: calc_known_name($0).typed)
        }
        .filter { name in
            !typed.contains(name) && !typed.contains(name + "(")
                && !(others[name].map(typed.contains) ?? false)
        }
        check("every name that Calc knows is on the keypad", missing.isEmpty, "\(missing)")
        let ofTI84 = typed.filter {
            $0.hasSuffix("cdf(") || $0.hasSuffix("pdf(") || $0.hasPrefix("inv")
        }
        check(
            "but for those of a TI-84, which X ~ N( ) and P( ) are for",
            ofTI84.isEmpty && !KeypadKey.functions.contains { $0.title.contains("TI-84") },
            "\(ofTI84)")
        let titles = KeypadKey.functions.map(\.title)
        check(
            "each group has a topic of its own, and at most nine keys",
            Set(titles).count == titles.count
                && KeypadKey.functions.allSatisfy { (1...9).contains($0.keys.count) }, "\(titles)")

        var bad: [String] = []
        for width in stride(from: 380.0, through: 1900, by: 95) {
            for height in [420.0, 599, 600, 1000] {
                let window = CGSize(width: width, height: height)
                for page in [Keypad.Page.numbers, .letters] {
                    let keypad = Keypad()
                    keypad.page = page
                    let layout = KeypadLayout(keypad, in: window)
                    let all = CGRect(origin: .zero, size: layout.size)
                    let frames = layout.places.map(\.frame)
                    let overlap = frames.indices.contains { i in
                        frames[(i + 1)...].contains { $0.intersects(frames[i]) }
                    }
                    if overlap || frames.contains(where: { !all.contains($0) || $0.width < 26 }) {
                        bad.append("\(page) \(width)×\(height)")
                    }
                }
            }
        }
        check("the keys fit into every window", bad.isEmpty, "\(bad)")

        bad = []
        for width in stride(from: 380.0, through: 1900, by: 20) {
            let room = ContentView.functionsWidth(for: width)
            let most = 2 * FunctionLayout.keysInRow(width: room)
            for count in [0, 1, most] {
                let names = (0..<count).map {
                    KeypadKey.defined("a\($0)", isFunction: false, help: "")
                }
                let layout = FunctionLayout(width: room, names: names)
                let all = CGRect(origin: .zero, size: layout.size)
                let frames = layout.places.map(\.frame) + layout.titles.map(\.frame)
                let overlap = frames.indices.contains { i in
                    frames[(i + 1)...].contains { $0.intersects(frames[i]) }
                }
                let isCut = layout.titles.contains {
                    ($0.text as NSString).size(withAttributes: [.font: KeyGrid.titleFont]).width
                        > $0.frame.width
                }
                if overlap || isCut
                    || frames.contains(where: { !all.contains($0) || $0.width < 57 })
                    || layout.size.width > room
                    || layout.places.map(\.key) != names + KeypadKey.functions.flatMap(\.keys)
                {
                    bad.append("\(width), \(count) names: \(layout.size)")
                }
            }
        }
        check("and so do the functions, beside the lines", bad.isEmpty, "\(bad)")

        // One finds a key without looking, because it is always there.
        let places = KeypadKey.rows(.numbers, shift: false).map { row in
            row.map { $0.map(\.name).joined(separator: ", ") }.joined(separator: " | ")
        }
        check(
            "the keys of the first page are where they always are",
            places == [
                "x, y, Square, Power, Square root, Integral | 7, 8, 9, Divided by | Functions",
                "Left parenthesis, Right parenthesis, Absolute value, Less than, Greater than, "
                    + "List | 4, 5, 6, Times | Left, Right",
                "Sine, Cosine, Tangent, At most, At least, Prime | 1, 2, 3, Minus | Delete",
                "Letters, Natural logarithm, e, pi, i, Comma | 0, Point, Equals, Plus | Return",
            ], "\(places)")
    }

    private func functionsOfTheKeypad() {
        openWithKeypad([""])
        tap(.functions)
        check("the functions key opens a list", grids.count == 2 && model.keypad.showsFunctions)
        let list = grids.first.map { $0.convert($0.bounds, to: host) } ?? .zero
        let seen = grids.first.map { $0.convert($0.visibleRect, to: host) } ?? .zero
        let graph = graphView.map { $0.convert($0.bounds, to: host) } ?? .zero
        check(
            "one sees all of it, and all lines beside it",
            list == seen && list.width > 500 && graph.contains(list),
            "\(list), \(seen), \(graph)")
        tap("arcsin(")
        check(
            "a click types a function, and closes the list",
            text(0) == "arcsin()" && !model.keypad.showsFunctions && grids.count == 1,
            "\(text(0)), \(grids.count)")
        tap("1")
        check("the cursor is in its parentheses", text(0) == "arcsin(1)", text(0))
        check("and it is calculated", model.lines[safe: 0]?.resultText.hasPrefix("π/2") == true)
        tap(.functions)
        tap(.functions)
        check("a second click on the key closes the list", !model.keypad.showsFunctions)
        tap(.functions, clicks: 2)
        check("but not that of a double click", model.keypad.showsFunctions)
        pressKey(53, "\u{1B}")
        check(
            "Esc closes it, and the cursor stays",
            !model.keypad.showsFunctions && cursorLine == id(0))
        let line = text(0)
        for place in [CGPoint(x: 200, y: 400), CGPoint(x: graph.midX, y: 100)] {
            tap(.functions)
            click(place)
            check(
                "so does a click beside it, which does nothing else",
                !model.keypad.showsFunctions && cursorLine == id(0) && text(0) == line,
                "\(place): \(text(0))")
        }
        tap(.functions)
        type("2")
        check("or a key of the keyboard", !model.keypad.showsFunctions)
        tap(.functions)
        click(toggle)
        check(
            "or closing the keypad", !model.keypad.showsFunctions && grids.isEmpty,
            "\(grids.count)")

        openWithKeypad([""])
        tap(.functions)
        tap("mean(")
        tap(.functions)
        tap("[ 1 . . 9 )")
        check(
            "[ ] is a key for lists, and two points are the dots in one",
            text(0) == "mean([1...9])" && model.lines[safe: 0]?.resultText == "5",
            "\(text(0)) is \(model.lines[safe: 0]?.resultText ?? "")")

        openWithKeypad([""], height: 500)
        tap(.functions)
        let isLong = grids.first.map { $0.visibleRect.height < $0.bounds.height } == true
        tap("norm(")
        check(
            "in a low window, the list scrolls", isLong && text(0) == "norm()",
            "\(isLong), \(text(0))")
    }

    /// The names that the sheet defines are keys, too.
    private func namesOnTheKeypad() {
        openWithKeypad([
            "f(x) = x^2 - 3x", "radius = 2.5", "y = 2x", "q = q + 1", "X ~ N(100, 15)",
            "P(X < c) = 0.95", "P = (2, 3)", "f2(t) = t", "z =", "",
        ])
        model.addTable()
        model.setHeading(model.entries.first { $0.table != nil }?.id ?? 0, 0, to: "v (m/s)")
        model.requestFocus(id(model.entries.count - 1), caret: .end)
        settle(0.2)
        tap(.functions)
        let faces = grids.first?.content.places.prefix(9).map(\.key.face) ?? []
        check(
            "what the sheet defines comes first, in the order of its lines",
            grids.first?.content.titles.first?.text == "On This Sheet"
                && faces == [
                    .sign("Ans"), .call("f"), .line("radius"), .line("X"), .line("c"), .line("P"),
                    .call("f2"), .line("v"), .line("a^2"),
                ], "\(faces)")
        tap("f(")
        tap(.functions)
        tap("radius")
        let last = texts.count - 2
        check(
            "a click types the name, and a function with its parentheses",
            text(last) == "f(radius)" && model.lines[safe: last]?.resultText == "-1.25",
            "\(text(last)) is \(model.lines[safe: last]?.resultText ?? "")")

        openWithKeypad((1...30).map { "a\($0) = \($0)" } + [""])
        tap(.functions)
        let list = grids.first
        let names = list?.content.places.prefix(18) ?? []
        check(
            "of many names, the last ones are in two rows, and one still sees everything",
            names.map(\.key.name) == ["Ans"] + (14...30).map { "a\($0)" }
                && Set(names.map(\.frame.minY)).count == 2 && list?.visibleRect == list?.bounds,
            "\(names.map(\.key.name)), \(list?.bounds.size ?? .zero)")
        tap(.functions)
    }

    /// The result above is one of them, where there is one.
    private func ansOnTheKeypad() {
        func isThere() -> Bool { model.definedKeys(18).contains(.ans) }
        openWithKeypad(["", "f(x) = x^2", "2^10", ""])
        tap("Functions Ans ÷ 2")
        check(
            "Ans is the result above",
            text(3) == "Ans/2" && model.lines[safe: 3]?.resultText == "512",
            "\(text(3)) is \(model.lines[safe: 3]?.resultText ?? "")")
        model.requestFocus(id(2), caret: .end)
        settle()
        check("a function gives none", !isThere())
        model.requestFocus(id(0), caret: .end)
        settle()
        check("nor does a line below", !isThere())
        model.requestFocus(id(4), caret: .end)
        settle()
        let isBelow = isThere()
        model.addTable()
        settle(0.3)
        check("the cells of a table know no Ans", isBelow && !isThere(), "\(isBelow)")
    }

    /// A distribution goes where it means something: behind X ~, or else into a line of its own.
    private func distributionsOnTheKeypad() {
        openWithKeypad([""])
        tap("Functions N(")
        check(
            "the key Normal makes an empty line X ~ N( )",
            text(0) == "X~N()" && cursorLine == id(0) && !model.keypad.showsFunctions, text(0))
        check("which is not finished, and no mistake", model.lines.first?.kind == .unfinished)
        tap("1 0 0")
        check("nor is it one between its numbers", model.lines.first?.kind == .unfinished, text(0))
        tap(", 1 5")
        check("they are typed next", text(0) == "X~N(100,15)" && model.isRandom(0), text(0))
        tap("Functions Po( 4")
        check(
            "where a distribution means nothing, it is a new line, with another letter",
            texts == ["X~N(100,15)", "Y~Po(4)", ""] && cursorLine == id(1) && model.isRandom(1),
            "\(texts)")
        model.undo()
        model.undo()
        settle(0.2)
        check("which is one step to undo", texts == ["X~N(100,15)", ""], "\(texts)")

        openWithKeypad([""])
        type("W~")
        tap("Functions B( 8")
        check("behind W ~, it is only the distribution", text(0) == "W~B(8)", text(0))
        openWithKeypad([""])
        type("Z")
        tap("Functions Exp( 2")
        check("behind a Z, it is the one of Z", text(0) == "Z~Exp(2)", text(0))
        _ = model.editor?.perform(CalcEditorSelectAll)
        tap("Functions U(")
        check("what is selected makes room for it", text(0) == "Z~U()", text(0))

        openWithKeypad(["a = 2", ""])
        model.addTable()
        settle(0.3)
        tap("7")
        tap("Functions t(")
        let table = model.entries.firstIndex { $0.table != nil } ?? 0
        check(
            "in a table, it is a line below, and what was typed is in its cell",
            model.entries[table].table?.columns.first?.cells == ["7"]
                && text(table + 1) == "T~t()" && cursorLine == id(table + 1), "\(texts)")
    }

    private func matricesOnTheKeypad() {
        openWithKeypad([""])
        tap("Functions 2×3")
        check(
            "the squares on the keypad make a matrix of this size",
            text(0) == "A=[,,;,,]" && !model.keypad.showsFunctions, text(0))
        tap("1 → 2 → 3 → 4")
        check("→ goes to the next box", text(0) == "A=[1,2,3;4,,]", text(0))
        tap(.functions)
        let key = grids.first?.content.places.first { $0.squares != nil }
        check(
            "in a matrix, they show how large it is",
            key?.size == MatrixSize(rows: 2, columns: 3), "\(String(describing: key?.size))")
        tap("3×2")
        check("and change that", text(0) == "A=[1,2;4,;,]", text(0))
        check("with the cursor in an empty box", editing.caret != 0 && !editing.isAtEnd)
        tap("5 → 6 → 7 →")
        check("one goes on there", text(0) == "A=[1,2;4,5;6,7]" && editing.isAtEnd, text(0))
    }

    /// Examples of docs/07-mac-app.md, section 3, typed with the mouse alone.
    private func examplesOnTheKeypad() {
        /// The lines after these keys, each as "TEXT: RESULT".
        func lines(_ keys: String) -> [String] {
            openWithKeypad([""])
            tap(keys)
            settle(0.2)
            return model.lines.enumerated().map { i, line in
                let results = line.rows.isEmpty ? [line.resultText] : line.rows.map(\.text)
                return "\(text(i)): \(results.joined(separator: "; "))"
            }
        }
        let numbers = lines(
            "( 2 + 3 i ) ( 1 − i ) ⏎ ABC w 123 = 3 + 4 i ⏎ | ABC w 123 | ⏎ Functions arg( ABC w ⏎ "
                + "123 √ − 4 ⏎ e ^ π i ⏎ x ² + 2 x + 5 = 0 ⏎ ABC z 123 ^ 3 → = 8")
        check(
            "the keypad has all that complex numbers need",
            numbers == [
                "(2+3i)(1-i): 5 + i", "w=3+4i: ", "abs(w): 5", "arg(w): 0.927295218 ≈ 53.13010235°",
                "√(-4): 2i", "e^(π i): -1", "x^2+2x+5=0: No real solution; x = -1 ± 2i",
                "z^3=8: z = 2; z = -1 ± √3 i ≈ -1 ± 1.732050808i", ": ",
            ], "\(numbers)")
        let systems = lines("2 x + y = 5 ⏎ x y = 6 ⏎ 2 x + y = 5 , x − y = 1")
        check(
            "and systems of equations",
            systems == ["2x+y=5: ", "x y=6: ", "2x+y=5,x-y=1: x = 2; y = 1", ": "], "\(systems)")
        let chances = lines(
            "Functions N( 1 0 0 , 1 5 ⏎ Functions P( Functions X < 1 1 0 ⏎ "
                + "Functions B( 1 0 , . 3 ⏎ Functions P( Functions Y ≥ 3 ⏎ "
                + "Functions E( Functions Y ⏎ Functions P( Functions X < ABC a 123 ) = . 9")
        check(
            "and random variables",
            chances == [
                "X~N(100,15): ", "P(X<110): 0.7475074625", "Y~B(10,.3): ", "P(Y>=3): 0.6172172136",
                "E(Y): 3", "P(X<a)=.9: a = 119.2232735", ": ",
            ], "\(chances)")
        let matrices = lines(
            "Functions 2×2 2 → 1 → 1 → − 1 → ⏎ Functions A Functions ⁻¹ ⏎ "
                + "Functions A Functions ⁻¹ [ 5 , 1 ⏎ Functions A Functions ᵀ ⏎ "
                + "Functions det( Functions A ⏎ Functions rref( Functions A ⏎ "
                + "Functions identity( 2 ⏎ 2 Functions A ⏎ Functions norm( [ 3 , 4 ⏎ "
                + "Functions dot( [ 1 , 2 → , [ 3 , 4 ⏎ Functions A ² ⏎ Functions transpose( "
                + "Functions A")
        check(
            "and matrices",
            matrices == [
                "A=[2,1;1,-1]: ", "A^-1: [1/3, 1/3; 1/3, -2/3]", "A^-1 [5,1]: [2, 1]",
                "A^T: [2, 1; 1, -1]", "det(A): -3", "rref(A): [1, 0; 0, 1]",
                "identity(2): [1, 0; 0, 1]", "2A: [4, 2; 2, -2]", "norm([3,4]): 5",
                "dot([1,2],[3,4]): 11", "A^2: [5, 1; 1, 2]", "transpose(A): [2, 1; 1, -1]", ": ",
            ], "\(matrices)")
    }

    private func keypadInFields() {
        open(["a = 2", ""])
        showFarAway()
        model.addTable()
        settle(0.3)
        model.toggleKeypad()
        settle(0.2)
        let table = model.entries.firstIndex { $0.table != nil } ?? 0
        func cells() -> [String] { model.entries[table].table?.columns.first?.cells ?? [] }
        tap("7")
        tap("5")
        tap(.enter)
        tap("√ 2")
        tap(.enter)
        tap("sin( 1 )")
        tap(.enter)
        tap(.functions)
        tap("e^ 2")
        tap(.enter)
        check(
            "the keys type into the cells of a table", cells() == ["75", "√2", "sin(1)", "e^2"],
            "\(cells())")
        check(
            "which is calculated",
            model.chosenCells?.row == 4 && window.firstResponder is TableGrid,
            "\(String(describing: model.chosenCells))")
        tap("8 9")
        tap(.erase)
        tap(.enter)
        model.choose(id(table), 0, 0)
        tap(.erase)
        check(
            "⌫ takes back a sign there, or all that is in the chosen cell",
            cells() == ["", "√2", "sin(1)", "e^2", "8"], "\(cells())")

        window.makeFirstResponder(numberField(0, .high))
        settle()
        tap("2 π")
        tap(.enter)
        check(
            "and into the ends of a slider", model.entries.first?.slider?.high?.text == "2π",
            "\(String(describing: model.entries.first?.slider))")
    }

    private func keypadBesideTheSheet() {
        /// The cursor can be seen, and is not behind the button of the keypad.
        func inSight() -> Bool {
            guard let field = window.firstResponder as? LineView, let caret = field.caretRect,
                let sheet = field.enclosingScrollView
            else { return false }
            let place = field.convert(caret, to: host)
            let seen = sheet.convert(sheet.bounds, to: host)
            let covered = KeypadToggle.height(isOpen: model.keypad.isOpen)
            return place.minY >= seen.minY - 1 && place.maxY <= seen.maxY - covered + 1
        }
        open((0..<40).map { "a\($0) = \($0)/7" } + ["radius = 3", ""], height: 600)
        showFarAway()
        model.requestFocus(id(20), caret: .end)
        settle(0.3)
        for i in [30, 24, 33] {
            model.requestFocus(id(i), caret: .end)
            settle(0.3)
            check("line \(i) of a long sheet is not behind the button of the keypad", inSight())
        }
        type("/2/3/4")
        settle(0.3)
        check("nor when it grows", inSight())
        model.requestFocus(id(36), caret: .end)
        settle()
        // The user scrolls until the line is behind the button, and types on.
        if let line = window.firstResponder as? LineView, let sheet = line.enclosingScrollView {
            let bottom = line.convert(line.bounds, to: sheet.documentView).maxY
            let height = sheet.contentView.bounds.height
            sheet.contentView.scroll(to: CGPoint(x: 0, y: bottom + 6 - height))
            settle()
            let wasBehind = !inSight()
            type("+ra")
            settle()
            let end = host.bounds.height - KeypadToggle.height(isOpen: false)
            let place = line.convert(line.bounds, to: host)
            check("typing scrolls it up from there", wasBehind && inSight(), "\(wasBehind)")
            check(
                "and the names are offered above it",
                model.names?.isAbove == true && end - place.maxY < 60, "\(place)")
            pressKey(53, "\u{1B}")
        }
        click(toggle)
        settle(0.2)
        check("the keypad pushes the cursor up when it opens", inSight())
        for _ in 0..<3 {
            tap(.enter)
            tap("1 ÷ 3")
            settle(0.2)
            check("and new lines stay in sight", inSight())
        }

        open((0..<20).map { "a\($0) = \($0)" } + [""], width: 420, height: 500)
        showFarAway()
        model.toggleKeypad()
        settle(0.4)
        let graph = graphView.map { $0.convert($0.bounds, to: host) } ?? .zero
        check(
            "in a narrow window, there is room for the sheet and the graph",
            graph.height >= 99 && graph.minY >= 190 && graph.maxY == 500 - keypadHeight
                && window.firstResponder is LineView, "\(graph)")
        tap("8 9")
        check("and the keys work", texts[safe: 20] == "89", "\(texts.suffix(2))")
        window.close()
    }
}
