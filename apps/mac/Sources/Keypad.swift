// The keypad under the sheet and the graph (docs/07-mac-app.md, section 3, "The keypad"): which keys
// it has, where they are, and what they do. How they look is in KeypadView.swift.
import AppKit
import CalcSheetC
import SwiftUI

/// Whether the keypad is open, and what it shows. It is an object of its own, so that the lines are
/// not looked at again when a page is turned.
@MainActor
final class Keypad: ObservableObject {
    enum Page: Equatable { case numbers, letters }

    @Published var isOpen = false { didSet { if isOpen != oldValue { opened?() } } }
    /// It was opened or closed, which Calc remembers (SavedState).
    var opened: (() -> Void)?
    @Published var page = Page.numbers
    @Published var shift = false  // the next letter is a capital
    @Published var showsFunctions = false
    /// Where it types.
    weak var window: NSWindow?

    func closeFunctions() { if showsFunctions { showsFunctions = false } }

    fileprivate func turn(to page: Page) {
        self.page = page
        shift = false
        closeFunctions()
    }
}

struct KeypadKey: Equatable {
    enum Action: Equatable {
        case type([Stroke])
        case erase, left, right, enter  // the same as on the keyboard
        case page(Keypad.Page)
        case shift, functions
        case matrix(MatrixSize)  // a new one, or this size for the one that the cursor is in
        case distribution(CalcDistributionKind)  // behind X ~, or in a line of its own
    }
    /// A sign is what the keyboard gives. A name stands for itself, whatever is before it: with an a
    /// there, sin( is a times sin( ), and not asin( ).
    enum Stroke: Equatable {
        case sign(String)
        case name(String)
    }
    /// What is on it.
    enum Face: Equatable {
        case sign(String)  // upright, as in a formula: "7", "sin"
        case letter(String)  // in italics
        case line(String)  // a formula as the sheet shows it: "a^2"
        case call(String)  // a function of the sheet: "f"
        case title(String)  // what it is, and not what it types: "Normal" for N(
        case words(String)
        case symbol(String)  // of SF Symbols
        case squares(MatrixSize)  // a square for each size up to this one (SizeSquares)
    }
    enum Tone { case sign, digit, command, enter }

    var face: Face
    var action: Action
    var name: String  // for VoiceOver
    var help = ""  // under the pointer, if one can wonder what it is or how to type it
    var tone = Tone.sign
    var width: CGFloat = 1  // of a wide key: how many others fit there

    /// One that is held down goes on.
    var repeats: Bool { [.erase, .left, .right].contains(action) }
    /// It changes only the keypad itself.
    var isSwitch: Bool {
        switch action {
        case .page, .shift, .functions: return true
        default: return false
        }
    }
    /// What it types, as the text of a line has it. Of a distribution, what it types behind X ~.
    var typed: [String] {
        switch action {
        case .type(let strokes):
            return strokes.map { stroke in
                switch stroke {
                case .sign(let text), .name(let text): return text
                }
            }
        case .distribution(let kind):
            return DistributionName.all.filter { $0.kind == kind }.map { $0.name + "(" }
        default: return []
        }
    }
}

// MARK: The keys

extension KeypadKey {
    /// A sign that the keyboard has too, or something that is typed with several of its keys.
    private static func sign(
        _ sign: String, _ name: String, _ help: String = "", face: Face? = nil, tone: Tone = .sign
    ) -> KeypadKey {
        KeypadKey(
            face: face ?? .sign(sign), action: .type([.sign(sign)]), name: name, help: help,
            tone: tone)
    }

    private static func letter(_ letter: String) -> KeypadKey {
        KeypadKey(
            face: .letter(letter), action: .type([.sign(letter)]),
            name: letter == letter.uppercased() ? "Capital \(letter)" : letter)
    }

    /// x, y, e, i and θ: always a name of their own.
    private static func variable(_ letter: String, _ help: String = "") -> KeypadKey {
        KeypadKey(face: .letter(letter), action: .type([.name(letter)]), name: letter, help: help)
    }

    private static func function(_ name: String, _ help: String, face: String? = nil) -> KeypadKey {
        KeypadKey(
            face: .sign(face ?? name), action: .type([.name(name + "(")]), name: help, help: help)
    }

    /// A function with the words that libs/sheet has for it.
    private static func known(_ name: String, face: String? = nil) -> KeypadKey {
        function(name, details[name] ?? name, face: face)
    }
    private static let details: [String: String] = Dictionary(
        (0..<calc_known_name_count()).map { i in
            let known = calc_known_name(i)
            return (String(cString: known.typed), String(cString: known.detail))
        }, uniquingKeysWith: { first, _ in first })

    private static func digits(_ digits: String) -> [KeypadKey] {
        digits.map { sign(String($0), String($0), tone: .digit) }
    }
    private static func command(
        _ symbol: String, _ action: Action, _ name: String, _ help: String = "", width: CGFloat = 1
    ) -> KeypadKey {
        KeypadKey(
            face: .symbol(symbol), action: action, name: name, help: help,
            tone: action == .enter ? .enter : .command, width: width)
    }
    private static func turn(to page: Keypad.Page, _ words: String, _ name: String, width: CGFloat)
        -> KeypadKey
    {
        KeypadKey(
            face: .words(words), action: .page(page), name: name, help: name, tone: .command,
            width: width)
    }
    private static func erase(width: CGFloat) -> KeypadKey {
        command("delete.left", .erase, "Delete", width: width)
    }
    private static func enter(width: CGFloat) -> KeypadKey {
        command("return", .enter, "Return", "A new line, as Return", width: width)
    }

    private static let square = sign(
        "²", "Square", "Square: ^2 on the keyboard", face: .line("a^2"))
    private static let power = sign("^", "Power", "Power: ^ on the keyboard", face: .line("a^b"))
    private static let root = sign(
        "√", "Square root", "Square root: type sqrt", face: .line("sqrt(a)"))
    private static let bars = sign(
        "|", "Absolute value", "Absolute value: | on the keyboard, before and after",
        face: .line("|a|"))
    private static let ln = function("ln", "Natural logarithm")
    private static let sin = known("sin")
    private static let cos = known("cos")
    private static let tan = known("tan")
    private static let deviation = function("stdev", "Standard deviation of a sample, or of X")
    private static let integral = KeypadKey(
        face: .sign("∫"), action: .type([.name("∫")]), name: "Integral", help: "Integral: type int")
    private static let prime = sign(
        "'", "Prime", "Derivative, as in f′(x): ' on the keyboard", face: .line("f'"))
    private static let list = sign(
        "[", "List", "A list, as in [3, 5, 8] or [1...10]", face: .sign("[ ]"))
    private static let imaginaryUnit = variable("i", "The imaginary unit: i² = −1")
    private static let pi = KeypadKey(
        face: .sign("π"), action: .type([.name("π")]), name: "pi", help: "Pi: pi on the keyboard")

    private static func distribution(_ name: DistributionName) -> KeypadKey {
        let title = "\(name.title) distribution"
        return KeypadKey(
            face: .title(name.title), action: .distribution(name.kind), name: title,
            help: "\(title) \(name.shown): \(name.about)")
    }

    /// The squares to choose the size of a matrix from. What is clicked is the one under the pointer.
    static func matrix(upTo most: MatrixSize) -> KeypadKey {
        KeypadKey(
            face: .squares(most), action: .matrix(most), name: "Size of a matrix",
            help: "A new matrix, or another size for the one that the cursor is in")
    }

    /// A name that a line or a table of the sheet defines.
    static func defined(_ name: String, isFunction: Bool, help: String) -> KeypadKey {
        KeypadKey(
            face: isFunction ? .call(name) : .line(name),
            action: .type([.name(isFunction ? name + "(" : name)]), name: name, help: help)
    }

    /// It is among the names of the sheet, because it is the result of another line.
    static let ans = KeypadKey(
        face: .sign("Ans"), action: .type([.name("Ans")]), name: "Ans", help: "The result above")

    /// Rows of groups of keys. All rows of a page are as wide as each other. A key stays where it is
    /// and is always the same, so that one finds it without looking.
    static func rows(_ page: Keypad.Page, shift: Bool) -> [[[KeypadKey]]] {
        page == .numbers ? numbers : letters(shift)
    }

    private static let numbers: [[[KeypadKey]]] = [
        [
            [variable("x"), variable("y"), square, power, root, integral],
            digits("789") + [sign("÷", "Divided by", "Divide: / on the keyboard", tone: .digit)],
            [
                KeypadKey(
                    face: .words("Functions"), action: .functions, name: "Functions",
                    help: "More functions", tone: .command, width: 2)
            ],
        ],
        [
            [
                sign("(", "Left parenthesis"), sign(")", "Right parenthesis"), bars,
                sign("<", "Less than"), sign(">", "Greater than"), list,
            ],
            digits("456") + [sign("×", "Times", "Times: * on the keyboard", tone: .digit)],
            [
                command("arrow.left", .left, "Left", "Cursor to the left"),
                command("arrow.right", .right, "Right", "Cursor to the right"),
            ],
        ],
        [
            [
                sin, cos, tan, sign("≤", "At most", "At most: <= on the keyboard"),
                sign("≥", "At least", "At least: >= on the keyboard"), prime,
            ],
            digits("123") + [sign("−", "Minus", tone: .digit)],
            [erase(width: 2)],
        ],
        [
            [
                turn(to: .letters, "ABC", "Letters", width: 1), ln,
                variable("e", "The number e = 2.718…"), pi, imaginaryUnit, sign(",", "Comma"),
            ],
            digits("0") + [
                sign(".", "Point", tone: .digit), sign("=", "Equals", tone: .digit),
                sign("+", "Plus", tone: .digit),
            ],
            [enter(width: 2)],
        ],
    ]

    private static func letters(_ shift: Bool) -> [[[KeypadKey]]] {
        func row(_ letters: String) -> [KeypadKey] {
            letters.map { letter(shift ? $0.uppercased() : String($0)) }
        }
        let shiftKey = command(
            shift ? "shift.fill" : "shift", .shift, "Shift", "The next letter is a capital",
            width: 1.5)
        let signs = [
            sign("(", "Left parenthesis"), sign(")", "Right parenthesis"), sign("=", "Equals"),
            sign(",", "Comma"),
            sign("'", "Prime", "Derivative, as in f′(x): ' on the keyboard", face: .sign("′")),
            sign("~", "Is distributed as", "Is distributed as: X ~ N(100, 15)", face: .sign("∼")),
            sign("_", "Index", "The next letters are lower, as in v_max", face: .line("a_b")),
        ]
        return [
            [row("qwertyuiop")], [row("asdfghjklθ")],
            [[shiftKey] + row("zxcvbnm") + [erase(width: 1.5)]],
            [
                [turn(to: .numbers, "123", "Numbers and signs", width: 1.5)] + signs
                    + [enter(width: 1.5)]
            ],
        ]
    }

    struct Section: Equatable {
        var title: String
        var keys: [KeypadKey]
        /// The first key is as high as three others.
        var hasSquares: Bool {
            if case .squares = keys.first?.face { return true }
            return false
        }
    }

    /// The list that the functions key opens: groups of keys, in rows of three. A group has one
    /// topic, and groups that belong together are one part: the menu Insert has a line between two
    /// of them. A name that libs/sheet reads but that is not here, such as normalcdf, can be typed.
    static let parts: [[Section]] = [
        [
            Section(
                title: "Powers, Roots, Absolute Value",
                keys: [
                    square, power, bars, root,
                    sign("∛", "Cube root", "Cube root: type cbrt", face: .line("cbrt(a)")),
                    KeypadKey(
                        face: .line("root(a, n)"), action: .type([.name("root(")]),
                        name: "Any root",
                        help: "Any root: first the small number, then what is in it"),
                ]),
            Section(
                title: "Exponentials and Logarithms",
                keys: [
                    KeypadKey(
                        face: .line("e^x"), action: .type([.name("e"), .sign("^")]),
                        name: "Power of e", help: "Power of e"), ln, known("log"),
                ]),
            Section(
                title: "Trigonometry",
                keys: [
                    sin, cos, tan, known("arcsin"), known("arccos"), known("arctan"),
                    sign("°", "Degrees", "Degrees, as in 30°: type deg", face: .line("a°")), pi,
                    variable("θ", "The letter θ, for an angle: type theta"),
                ]),
            Section(title: "Calculus", keys: [integral, prime]),
            Section(
                title: "Complex Numbers",
                keys: [
                    imaginaryUnit, bars, known("arg"), known("conj"), known("real", face: "re"),
                    known("imag", face: "im"),
                ]),
        ],
        [
            Section(
                title: "Lists",
                keys: [
                    list, known("sum"), known("prod"), known("count"), known("min"), known("max"),
                ]),
            Section(title: "Averages", keys: [known("mean"), known("median"), known("mode")]),
            Section(
                title: "Spread and Quartiles",
                keys: [
                    deviation, known("stdevp"), function("Q1", "Lower quartile"),
                    known("var"), known("varp"), function("Q3", "Upper quartile"),
                ]),
            Section(
                title: "Summary and Charts",
                keys: [known("stats"), known("histogram"), known("boxplot")]),
        ],
        [
            Section(
                title: "Counting",
                keys: [
                    sign("!", "Factorial", "Factorial, as in 5!", face: .line("n!")),
                    known("nCr"), known("nPr"),
                ]),
            Section(
                title: "Random Variables",
                keys: [
                    function("P", "Probability, as in P(X < 3)", face: "P( )"),
                    function("E", "Mean, as in E(X)", face: "E( )"), known("Var"), deviation,
                ]),
            Section(title: "Distributions", keys: DistributionName.all.map(distribution)),
        ],
        [
            Section(
                title: "Matrices",
                keys: [
                    matrix(upTo: MatrixSize(rows: 4, columns: 5)),
                    // Two characters, but one key
                    KeypadKey(
                        face: .line("A^-1"), action: .type([.name("⁻¹")]), name: "Inverse",
                        help: "Inverse: ^-1 on the keyboard"),
                    sign("ᵀ", "Transposed", "Transposed: ^T on the keyboard", face: .line("A^T")),
                    known("det"), known("rref"), known("identity"), known("transpose"),
                ]),
            Section(title: "Vectors", keys: [known("dot"), known("cross"), known("norm")]),
        ],
    ]
    static let functions = parts.flatMap { $0 }
}

// MARK: Where they are

/// A key at its place.
struct KeyPlace: Equatable {
    var key: KeypadKey
    var frame: CGRect
    var isOn = false  // the ⇧ that waits for a letter, and the key whose list is open
    var size: MatrixSize?  // of `squares`: the one in color while the pointer is not on them
    var isBare = false  // only what is on it, without the key itself
}

/// A page of the keypad in a window.
struct KeypadLayout: Equatable {
    let size: CGSize
    let places: [KeyPlace]
    let gap: CGFloat  // between keys; a click there is for the nearest one
    let letterSize: CGFloat

    /// The keys do not become wider than this in a wide window: they stay together.
    private static let widestKey: CGFloat = 72

    @MainActor
    init(_ keypad: Keypad, in window: CGSize) {
        let isLow = window.height < 600
        let isNarrow = window.width < 560
        let gap: CGFloat = isNarrow || isLow ? 4 : 5
        let height: CGFloat = isLow ? 30 : 36
        let margin: CGFloat = isLow || isNarrow ? 7 : 9
        let groupGap: CGFloat = isNarrow ? 9 : 14
        letterSize = isLow ? 17 : 19
        self.gap = gap

        // A page of digits: 12 keys in 3 groups. The page of letters is as wide.
        let widest = 12 * KeypadLayout.widestKey + 9 * gap + 2 * groupGap
        let width = min(max(window.width - 2 * margin, 0), widest)
        var places: [KeyPlace] = []
        var y = margin
        for row in KeypadKey.rows(keypad.page, shift: keypad.shift) {
            let units: CGFloat = row.joined().reduce(0) { $0 + $1.width }
            let gaps = (units - CGFloat(row.count)) * gap + CGFloat(row.count - 1) * groupGap
            let unit = max(0, (width - gaps) / units)
            var x = (window.width - width) / 2
            for group in row {
                for key in group {
                    let end = x + key.width * unit + (key.width - 1) * gap
                    let frame = CGRect(
                        x: x.rounded(), y: y, width: end.rounded() - x.rounded(), height: height)
                    let isOn =
                        key.action == .shift && keypad.shift
                        || key.action == .functions && keypad.showsFunctions
                    places.append(KeyPlace(key: key, frame: frame, isOn: isOn))
                    x = end + gap
                }
                x += groupGap - gap
            }
            y += height + gap
        }
        self.places = places
        size = CGSize(width: window.width, height: y - gap + margin)
    }

    func frame(of action: KeypadKey.Action) -> CGRect? {
        places.first { $0.key.action == action }?.frame
    }
}

/// The list of functions, in one to three columns, and over them the names of the sheet.
struct FunctionLayout: Equatable {
    struct Title: Equatable {
        var text: String
        var frame: CGRect
    }
    let size: CGSize
    let places: [KeyPlace]
    let titles: [Title]
    static let gap: CGFloat = 5
    private static let titleHeight: CGFloat = 22
    private static let row: CGFloat = 35  // a key and the gap under it
    private static let narrowestColumn: CGFloat = 185  // the longest names can be read there
    private static let widestKey: CGFloat = 95

    /// How high the list is if there is less room than for all of it: it ends in the middle of a
    /// row, so that one sees that it goes on.
    func height(in space: CGFloat) -> CGFloat {
        guard size.height > space else { return size.height }
        return places.map { $0.frame.midY + 1 }.filter { $0 <= space }.max() ?? max(space, 60)
    }

    /// How many keys are beside each other if the list is this wide: three in each column.
    static func keysInRow(width: CGFloat) -> Int { 3 * columns(width: width) }
    private static func columns(width: CGFloat) -> Int {
        max(1, min(3, Int((width - 20 + 16) / (narrowestColumn + 16))))
    }

    /// The list for this room: as many columns as fit next to each other. `size` is that of the
    /// matrix that the cursor is in.
    init(width: CGFloat, names: [KeypadKey] = [], size matrix: MatrixSize? = nil) {
        let margin: CGFloat = 10
        let between: CGFloat = 16  // two columns
        let gap = FunctionLayout.gap
        let room = width - 2 * margin + between
        let count = FunctionLayout.columns(width: width)
        let unit = min(
            (room / CGFloat(count) - between - 2 * gap) / 3, FunctionLayout.widestKey)
        let column = 3 * unit + 2 * gap

        let heights = KeypadKey.functions.map { section in
            let keys = section.keys.count + (section.hasSquares ? 2 : 0)
            return FunctionLayout.titleHeight + CGFloat((keys + 2) / 3) * FunctionLayout.row + 3
        }
        var places: [KeyPlace] = []
        var titles: [Title] = []
        func add(_ key: KeypadKey, x: CGFloat, y: CGFloat, rows: Int = 1) {
            places.append(
                KeyPlace(
                    key: key,
                    frame: CGRect(
                        x: x.rounded(), y: y, width: (x + unit).rounded() - x.rounded(),
                        height: CGFloat(rows) * FunctionLayout.row - gap)))
        }

        var start: CGFloat = 5
        if !names.isEmpty {
            titles.append(
                Title(
                    text: "On This Sheet",
                    frame: CGRect(
                        x: margin + 2, y: start, width: column, height: FunctionLayout.titleHeight))
            )
            start += FunctionLayout.titleHeight
            for (k, key) in names.enumerated() {
                let (row, place) = k.quotientAndRemainder(dividingBy: 3 * count)
                add(
                    key,
                    x: margin + CGFloat(place / 3) * (column + between)
                        + CGFloat(place % 3) * (unit + gap),
                    y: start + CGFloat(row) * FunctionLayout.row)
            }
            start += CGFloat((names.count - 1) / (3 * count) + 1) * FunctionLayout.row + 3
        }
        var ends = Array(repeating: start, count: count)
        for (i, c) in FunctionLayout.columns(heights, count).enumerated() {
            let section = KeypadKey.functions[i]
            let left = margin + CGFloat(c) * (column + between)
            let top = ends[c]
            titles.append(
                Title(
                    text: section.title,
                    frame: CGRect(
                        x: left + 2, y: top, width: column, height: FunctionLayout.titleHeight)))
            // The squares have the first place of three rows.
            var free = Array(0..<section.keys.count + 2)
            if section.hasSquares { free.removeAll { $0 == 3 || $0 == 6 } }
            for (key, k) in zip(section.keys, free) {
                add(
                    key, x: left + CGFloat(k % 3) * (unit + gap),
                    y: top + FunctionLayout.titleHeight + CGFloat(k / 3) * FunctionLayout.row,
                    rows: section.hasSquares && k == 0 ? 3 : 1)
                if section.hasSquares && k == 0 { places[places.count - 1].size = matrix }
            }
            ends[c] += heights[i]
        }
        self.places = places
        self.titles = titles
        size = CGSize(
            width: (2 * margin + CGFloat(count) * (column + between) - between).rounded(.down),
            height: (ends.max() ?? 0) - 3 - gap + margin)
    }

    /// The column of each group: they go down one column after the other, in their order, and the
    /// list is as low as that allows.
    private static func columns(_ heights: [CGFloat], _ count: Int) -> [Int] {
        func columns(_ limit: CGFloat) -> [Int] {
            var (column, used) = (0, CGFloat(0))
            return heights.map { height in
                if used > 0, used + height > limit { (column, used) = (column + 1, 0) }
                used += height
                return column
            }
        }
        var limit = heights.max() ?? 0
        while (columns(limit).last ?? 0) >= count { limit += 1 }
        return columns(limit)
    }
}

// MARK: What they do

extension SheetModel {
    /// ⌘K, and the button in the lower left corner. The keypad types where the cursor is; if there
    /// is none, a line gets it.
    func toggleKeypad() {
        keypad.turn(to: .numbers)
        keypad.isOpen.toggle()
        guard keypad.isOpen else { return }
        _ = typist()
        // The keypad takes a part of the window: the cursor stays in sight above it.
        onMain { [weak self] in
            self?.keypad.window?.contentView?.layoutSubtreeIfNeeded()
            self?.showCursor()
        }
    }

    /// Esc closes the list of functions. All other keys are for the line, and close it that way.
    func pressInFunctions(_ event: NSEvent) -> Bool {
        guard ListKey(event) == .close else { return false }
        keypad.closeFunctions()
        return true
    }

    /// Ans, if it means something where the cursor is, and the names that lines and tables define,
    /// each with a key: f( ), A, v. Without those of the first page; and if there are too many,
    /// without the first ones.
    func definedKeys(_ most: Int) -> [KeypadKey] {
        var names: Set<String> = ["x", "y", "e", "i", ""]
        var keys: [KeypadKey] = []
        for (entry, line) in zip(entries, lines) {
            if let place = tablePlaces[entry.id], let table = sheet.tables[safe: place] {
                for column in table.columns where names.insert(column.name).inserted {
                    keys.append(.defined(column.name, isFunction: false, help: "In a table"))
                }
            } else if ![.wrong, .unfinished].contains(line.kind) {
                let text = entry.text.count > 60 ? entry.text.prefix(60) + "…" : entry.text[...]
                let isFunction = line.kind == .function || line.kind == .fit
                for name in [line.name] + line.letters where names.insert(name).inserted {
                    keys.append(
                        .defined(
                            name, isFunction: isFunction && name == line.name, help: String(text)))
                }
            }
        }
        return hasAns ? [.ans] + keys.suffix(most - 1) : keys.suffix(most)
    }

    /// A line above the one with the cursor has a result to go on from. The cells of a table know no
    /// Ans.
    private var hasAns: Bool {
        guard chosenCells == nil,
            let i = (editor?.id ?? selectedID).flatMap(index) ?? entries.indices.last
        else { return false }
        return lines.prefix(i).contains { line in
            switch line.kind {
            case .number, .variable, .list, .matrix: return true
            case .equation: return !line.rows.isEmpty
            default: return false
            }
        }
    }

    /// A key of the keypad does what the keyboard would do, in a line, in a cell of a table or in
    /// the field of a slider.
    func press(_ key: KeypadKey) {
        switch key.action {
        case .page(let page): return keypad.turn(to: page)
        case .shift: return keypad.shift.toggle()
        case .functions: return keypad.showsFunctions.toggle()
        default: break
        }
        keypad.closeFunctions()
        if case .matrix(let size) = key.action { return addMatrix(size) }
        guard let typist = typist() else { return NSSound.beep() }
        // An accent that waits for its letter, as ^ does on some keyboards, is typed before.
        (typist as? NSTextInputClient)?.unmarkText()
        (typist as? NSView)?.inputContext?.discardMarkedText()
        switch key.action {
        case .type(let strokes):
            for stroke in strokes { type(stroke) }
            if keypad.shift { keypad.shift = false }
        case .erase: typist.doCommand(by: #selector(NSResponder.deleteBackward(_:)))
        case .left: typist.doCommand(by: #selector(NSResponder.moveLeft(_:)))
        case .right: typist.doCommand(by: #selector(NSResponder.moveRight(_:)))
        case .enter: typist.doCommand(by: #selector(NSResponder.insertNewline(_:)))
        case .distribution(let kind): typeDistribution(kind)
        default: break
        }
    }

    private func type(_ stroke: KeypadKey.Stroke) {
        // After the first one, it can be the field that came over a cell.
        guard let typist = typist() else { return }
        switch (stroke, typist) {
        case (.name(let name), let line as LineView): line.typeName(name)
        case (.sign(let text), let input as NSTextInputClient),
            (.name(let text), let input as NSTextInputClient):
            // In a field, an integral is a function like the others.
            input.insertText(
                text == "∫" ? "∫(" : text,
                replacementRange: NSRange(location: NSNotFound, length: 0))
        case (.sign(let text), _), (.name(let text), _):
            typist.insertText(text)  // the chosen cell of a table: a field comes over it
        }
    }

    /// What has the keyboard: a line, a table, or a field for a number or a cell. If nothing has it,
    /// the chosen line gets it, or else the last one.
    @discardableResult
    func typist() -> NSResponder? {
        guard let window = keypad.window, let content = window.contentView else { return nil }
        let now = window.firstResponder
        if now is LineView || now is TableGrid || now is NSTextView { return now }
        let lines = Offscreen.views(LineView.self, in: content)
        guard
            let line = lines.first(where: { $0.lineID == selectedID })
                ?? lines.first(where: { $0.lineID == entries.last?.id }),
            window.makeFirstResponder(line)
        else { return nil }
        return line
    }

    /// Scrolls to the cursor if it is out of sight.
    private func showCursor() {
        var view = keypad.window?.firstResponder as? NSView
        while let now = view {
            if let line = now as? LineView { return line.showCaret() }
            if let table = now as? TableGrid { return table.reveal() }
            view = now.superview
        }
    }
}
