// The sheet of libs/sheet as Swift values. Swift reaches the C++ through the C header
// calc_sheet.h (module CalcSheetC), so the app never depends on how the C++ is written.
import CalcSheetC
import Foundation

/// A formula the way a textbook sets it (CalcFormula in calc_sheet.h).
struct Formula: Equatable {
    enum Kind: Equatable {
        case row, number, name, function, operatorSign, space, fraction, power, subscripted, root,
            choice, parentheses, brackets, absolute, text, integral, system, lines
        case matrix  // its numbers row by row; `text` is how many are beside each other, "2"
    }

    var kind: Kind
    var text = ""
    var parts: [Formula] = []

    /// R² = 0.9995, or R² > 0.9999999999 if the text has its sign already.
    static func relation(_ name: Formula, _ text: String) -> Formula {
        let hasSign = text.hasPrefix(">") || text.hasPrefix("<")
        return Formula(
            kind: .row,
            parts: [
                name, Formula(kind: .operatorSign, text: hasSign ? String(text.prefix(1)) : "="),
                Formula(kind: .number, text: hasSign ? String(text.dropFirst(2)) : text),
            ])
    }
}

/// Signs from left to right, as they are typed and seen (CalcTypedRow): a line, or a part of one
/// such as a denominator. An empty part is shown as an empty box.
struct TypedRow: Equatable {
    var items: [TypedItem] = []
    /// The place behind the last item. The places where the cursor can be are counted from left to
    /// right through the whole line; `TypedItem.place` is the one before an item.
    var end = 0
    var afterResult = false  // the line goes on from the result above: a gray Ans is first
}

/// One sign, or a fraction, a root and so on with rows inside (CalcTypedItem).
struct TypedItem: Equatable {
    enum Kind: Equatable {
        case digit, letter, word, upright, lowered, differential, operatorSign, sign, relation,
            comma, nextRow, dots, mark, wrong, fraction, power, root, choice, parentheses, brackets,
            bars, integral
        case matrix  // a row for each of its boxes, as in Formula
    }

    var kind: Kind
    var text = ""
    var space = false  // the user typed a space before it
    var joined = false  // it goes on with the name or the number of the item before it
    var open = false  // parentheses, brackets, a matrix, bars: the ) is not typed yet: it is gray
    var added = false  // a · that nobody typed
    var rows: [TypedRow] = []
    var place = 0
    var bytes = 0..<0  // where it is in the text of the line; empty for a · that nobody typed
}

enum LineKind: Equatable {
    case empty, unfinished, wrong, number, variable, function, curve, equation, points
    case fit  // of a formula with more columns of a table than the graph can show
    case distribution  // X ~ N(100, 15)
    case list  // [3, 5, 8], or 2v + 1 for a column v of a table
    case matrix  // [2, 1; 1, -1], or A^-1
    case statistics, histogram, boxPlot  // stats(v), histogram(v, 5), boxplot(v)
}

/// A point of the plane.
struct XY: Equatable {
    var x: Double
    var y: Double
}

/// A row of what an equation shows, one under the other (CalcRow): "x = −√2 ≈ −1.414213562",
/// "k ∈ ℤ", "No solution", "true"; or of what points show, "(2, 4)" for (a, a^2); or a list.
struct ResultRow: Equatable {
    var formula: Formula
    var text: String
    var copies: [String]  // what a copy gives: "-√2", then "-1.414213562"
}

/// A solution of an equation (CalcSolution): `value`, or value + k · period for every whole number
/// k if `period` is not 0, as for sin(x) = 1/2.
struct Solution: Equatable {
    var value: Double
    var period: Double
}

/// A line that is just an integral, as ∫(x^2, 0, 1) or A = ∫(x^2, 0, 1) (CalcIntegral): what the
/// graph shades, and where its ends are in the text, so that dragging an edge of the shaded area
/// changes them (step 20). An integral without a value, such as an infinite one, has them too: an
/// end that was dragged too far can be dragged back.
struct IntegralInfo: Equatable {
    var from = 0.0  // the ends, as calculated
    var to = 0.0
    var area = Double.nan  // between the curve and the x axis, all positive; NaN if not known
    var below = false  // part of the area is below the x axis
    var areaText = ""  // "1/2 = 0.5"; "" if the area is not known
    var variable = "x"
    // ∫(f(x) - g(x), …) for functions f and g of the sheet: their lines. The graph shades between
    // their curves.
    var first: Int?
    var second: Int?
    // Where the ends are in the text of the line, in UTF-8 bytes, and whether they can be dragged:
    // a number, or such as pi and sqrt(3), but not a name of the sheet.
    var fromBytes = 0..<0
    var toBytes = 0..<0
    var fromDraggable = false
    var toDraggable = false

    static func == (a: IntegralInfo, b: IntegralInfo) -> Bool {
        a.from == b.from && a.to == b.to && (a.area == b.area || (a.area.isNaN && b.area.isNaN))
            && a.below == b.below && a.areaText == b.areaText && a.variable == b.variable
            && a.first == b.first && a.second == b.second && a.fromBytes == b.fromBytes
            && a.toBytes == b.toBytes && a.fromDraggable == b.fromDraggable
            && a.toDraggable == b.toDraggable
    }
}

/// A line that fits a formula to a table, v = u + a t (CalcFit): how well it does, and what can be
/// done with it. Its `LineInfo.rows` have the numbers that were found.
struct FitInfo: Equatable {
    var table = 0  // among those of the sheet
    var isAbove = true  // the table, seen from the line
    var column: Int?  // whose points the curve goes through; nil if there can be no curve
    var points = 0
    var rSquared = ""  // "0.9995", or "> 0.9999999999"; "" if there is none
    var r = ""  // of a straight line
    var isBelowZero = false  // R²: this is worse than no formula at all
    // y = a b^x is fitted to ln y, as on a TI-84, or to y itself. `lnY` is "ln(y)", or nil if only
    // one of the two is possible.
    var ofLn = false
    var y = Formula(kind: .row)
    var lnY: Formula?
    var copied = ""  // "v = 0.3070909091 + 1.936848485t"; "" if there are no numbers
    var label: Formula?  // the same with 4 digits, for the graph
    var residuals = ""  // the heading of a column with what is left over: "v - v(t)"
    var notes: [String] = []  // "a stays 2"
    var unsuitable = ""  // why this formula is none for these points: "needs t > 0"; or ""

    /// Whether it is the same formula with the same numbers, whatever its letters are called.
    func isSame(as other: FitInfo) -> Bool {
        table == other.table && column == other.column && !copied.isEmpty && copied == other.copied
    }
}

/// A result that is most likely not what was meant: that of sin(30) where angles are in radians, or
/// of u · v for two vectors (CalcLineHint, steps 21 and 23).
struct LineHint: Equatable {
    var message = ""  // "30 radians, not 30°"
    var written = ""  // the line as it was meant, "sin(30°)" or "dot(u, v)"; "" if there is none
    var writeButton = ""  // "Write 30°" or "dot(u, v)"
    var otherWritten = ""  // the same for another meaning: "cross(u, v)"
    var otherButton = ""
    var useButton = ""  // "Use Degrees"; "" if another unit for the whole sheet would not help
}

/// What is under a line in gray, although it has a result: "mean 100, standard deviation 15"
/// (CalcNote).
struct LineNote: Equatable {
    var message = ""
    var button = ""  // "15 Is the Variance"; "" if there is none
    var written = ""  // the line after a click on it
}

/// Why a line has no result, or a curve no value at all (CalcProblem).
struct LineProblem: Equatable {
    var message = ""  // "" if there is nothing to say
    var canWait = false  // what is missing is most likely typed next, as after 2+
    var bytes = 0..<0  // the part of the line that is wrong; empty if it is no single part
    var instead = ""  // what can be written there to put it right: "1000" for 1,000; or ""
}

/// What the sheet found out about one line (CalcLine in calc_sheet.h).
struct LineInfo: Equatable {
    var kind = LineKind.empty
    var name = ""
    var parameter = ""  // what stands for any number in it: "x", or the t of h(t) = t^2
    var problem = LineProblem()
    var message: String { problem.message }
    var missing: [String] = []
    /// What it finds besides `name` for other lines to use: the a of P(X < a) = 0.95.
    var letters: [String] = []
    var typed = TypedRow()  // the line as it is typed and seen, also if it cannot be read
    var formula: Formula?  // the line, as the labels on the graph write it
    var result: Formula?
    var resultText = ""
    var copies: [String] = []  // what a copy of the result gives: "3√2", then "4.242640687"
    var value = Double.nan  // of a real number
    var polar: ResultRow?  // for 3 + 4i: "≈ 5e^(0.927295218i)"
    var hasCurve = false
    var adjustable = false  // a = 3: a slider can change it
    // So can one that goes in steps of pi/6 change a = pi/6. Or points that no other line can move,
    // as (2, 3) and w = 3 + 4i
    var constant = false
    var decimal = false  // the line uses a number such as 2.5, so its values are only decimals
    // An equation: the rows it shows instead of `result`, its solutions from small to large, and
    // what it solves for: "x", another name, or "" for 2^10 = 1024, whose row says whether it is
    // true (step 20).
    var rows: [ResultRow] = []
    // How many of the last rows are one solution, x = 2 and y = 1, behind a brace (step 23)
    var joinedRows = 0
    var solutions: [Solution] = []
    var unknown = ""
    // "Show 2 Complex Solutions" or "Show Only Real Solutions"; "" if there is nothing to choose
    var complexButton = ""
    // (2, 3), or (1, 2), (3, 4); or a number that is not real, or the solutions for z (step 23)
    var points: [XY] = []
    var integral: IntegralInfo?
    var fit: FitInfo?
    var distribution: Distribution?  // of X ~ N(100, 15)
    var probability: ProbabilityInfo?
    var statistics: StatisticsInfo?  // of stats(v)
    var histogram: HistogramInfo?
    var boxPlot: BoxPlotInfo?
    var note: LineNote?
    var added = ""  // a line that this one needs: "X ~ N(0, 1)", or ""
    var yLine: Int?  // the line of its y: of y = x^2 for the lines y' and ∫(y, 0, 1) below it
    var curveName = ""  // "f" for f(x) = x^2, "f'", "y'"; "" for a curve without a name
    var hint: LineHint?
    var wave = false  // what the line draws or solves has sin, cos or tan of something with x
    var shape = CalcCurveLine  // of the curve

    /// An equation for x with solutions: the graph draws a dashed vertical line at each.
    var hasSolutionLines: Bool { kind == .equation && unknown == "x" && !solutions.isEmpty }
    /// The line draws on the graph in a color of its own: a curve, an equation for x, which keeps
    /// its color while a slider takes its solutions away for a moment, a fit, which keeps it while
    /// a cell is changed, points, an integral, whose area the graph shades, a random variable, a
    /// histogram or a box plot. A P(X < 3) has the color of the line of X.
    var hasColor: Bool {
        hasCurve || (kind == .equation && unknown == "x") || hasPoints || integral != nil
            || fit?.column != nil || distribution != nil || histogram != nil || boxPlot != nil
            || (probability != nil && probability?.line == nil)
    }
    /// Also those of a line such as (1, 2), (3, 4), ( that is not finished.
    var hasPoints: Bool { kind == .points || !points.isEmpty }
    /// Its points are complex numbers: 3 + 4i is at (3, 4).
    var hasComplexPoints: Bool { !points.isEmpty && (kind == .variable || kind == .equation) }
    /// The graph has something of this line, unless it is hidden.
    var isDrawn: Bool {
        drawsMore || distribution != nil || probability != nil || histogram != nil || boxPlot != nil
    }
    /// Something else than a random variable with its probabilities, or a picture of a list.
    var drawsMore: Bool {
        (hasCurve && distribution == nil) || hasSolutionLines || hasPoints || integral != nil
    }
    /// The curve is that of a function, and not that of a random variable.
    var hasFunction: Bool { hasCurve && distribution == nil }
    /// It has a derivative, and an integral. The dots of y = x! and the steps of y = P(X <= x) for
    /// whole numbers X do not.
    var hasDerivative: Bool { hasFunction && shape == CalcCurveLine }

    // NaN is not equal to itself, but two lines without a value are the same.
    static func == (a: LineInfo, b: LineInfo) -> Bool {
        a.kind == b.kind && a.name == b.name && a.parameter == b.parameter
            && a.problem == b.problem && a.missing == b.missing
            && a.typed == b.typed && a.formula == b.formula && a.result == b.result
            && a.resultText == b.resultText
            && a.copies == b.copies && (a.value == b.value || (a.value.isNaN && b.value.isNaN))
            && a.polar == b.polar && a.complexButton == b.complexButton
            && a.hasCurve == b.hasCurve && a.adjustable == b.adjustable
            && a.constant == b.constant && a.decimal == b.decimal
            && a.rows == b.rows && a.joinedRows == b.joinedRows && a.solutions == b.solutions
            && a.unknown == b.unknown
            && a.points == b.points
            && a.integral == b.integral && a.fit == b.fit && a.yLine == b.yLine
            && a.distribution == b.distribution && a.probability == b.probability
            && a.statistics == b.statistics && a.histogram == b.histogram && a.boxPlot == b.boxPlot
            && a.note == b.note && a.added == b.added
            && a.curveName == b.curveName
            && a.hint == b.hint && a.wave == b.wave && a.shape == b.shape
    }
}

/// What a sheet is made of.
struct TypedSheet {
    var texts: [String]  // "" for a line that has the place of a table
    var degrees = false
    var tables: [(line: Int, source: TableSource)] = []
    /// The lines whose fit goes by y itself where it could go by ln y too (FitInfo.lnY).
    var fitsItself: Set<Int> = []
    /// The equations that also show the solutions that are not real (LineInfo.complexButton).
    var allSolutions: Set<Int> = []

    /// Puts other lines below line `i`, to see what they would be.
    mutating func insert(_ lines: [String], below i: Int) {
        texts.insert(contentsOf: lines, at: i + 1)
        for t in tables.indices where tables[t].line > i { tables[t].line += lines.count }
        fitsItself = Set(fitsItself.map { $0 > i ? $0 + lines.count : $0 })
        allSolutions = Set(allSolutions.map { $0 > i ? $0 + lines.count : $0 })
    }
}

/// All lines of a sheet, calculated. Like the C++ sheet it never changes: when a line changes, the
/// app makes a new Sheet.
final class Sheet {
    let lines: [LineInfo]
    /// The tables between the lines, in the order they were given (TableData.swift).
    let tables: [TableInfo]
    /// A line has sin, asin or such, or a °: whether angles are in radians or degrees matters.
    let usesAngles: Bool
    /// Only for the functions in TableData.swift, Distributions.swift and Statistics.swift
    let pointer: OpaquePointer

    init(_ typed: TypedSheet) {
        let copies = typed.texts.map { strdup($0) }
        defer { copies.forEach { free($0) } }
        let pointers = copies.map { UnsafePointer($0) }
        let placed = Sheet.placed(typed.tables)
        let choices = typed.texts.indices.map {
            CalcLineChoice(
                fitted_itself: typed.fitsItself.contains($0),
                all_solutions: typed.allSolutions.contains($0))
        }
        let sheet: OpaquePointer = pointers.withUnsafeBufferPointer {
            calc_sheet_create(
                $0.baseAddress, $0.count, typed.degrees, placed, placed.count, choices)
        }
        pointer = sheet
        lines = typed.texts.indices.map { i in
            var line = Sheet.info(calc_sheet_line(sheet, i))
            if let fit = line.fit { line.fit?.isAbove = placed[fit.table].line < i }
            return line
        }
        tables = Sheet.tables(of: sheet, count: placed.count)
        usesAngles = calc_sheet_uses_angles(sheet)
    }

    deinit { calc_sheet_destroy(pointer) }

    /// The curve of a line at one x; NaN where it has no value.
    func value(_ line: Int, at x: Double) -> Double { calc_sheet_value(pointer, line, x) }

    /// The slope of the curve of a line at one x, from its derivative; NaN where it has none.
    func slope(_ line: Int, at x: Double) -> Double { calc_sheet_slope(pointer, line, x) }

    /// What to type on a line below for the derivative of the curve of a line: "f'(x)", "y'" or
    /// "(x^2)'"; nil if there is none (calc_sheet_derivative_text).
    func derivativeText(_ line: Int) -> String? {
        let text = String(cString: calc_sheet_derivative_text(pointer, line))
        return text.isEmpty ? nil : text
    }

    /// And in an integral for the curve itself: "f(x)", "y" or "x^2".
    func integrandText(_ line: Int) -> String? {
        let text = String(cString: calc_sheet_integrand_text(pointer, line))
        return text.isEmpty ? nil : text
    }

    /// The zeros, maxima and minima of the curves of `lines`, and where they cross the curves of
    /// `others` (calc_sheet_points). `count` values from `from` to `to` are looked at.
    func points(
        of lines: [Int], crossing others: [Int], from: Double, to: Double, count: Int,
        yScale: Double
    ) -> [CalcSpecialPoint] {
        var found = 0
        let points = lines.withUnsafeBufferPointer { lines in
            others.withUnsafeBufferPointer { others in
                calc_sheet_points(
                    pointer, lines.baseAddress, lines.count, others.baseAddress, others.count,
                    from, to, count, yScale, &found)
            }
        }
        guard let points else { return [] }
        return Array(UnsafeBufferPointer(start: points, count: found))
    }

    /// The curve of a line from `from` to `to` as points to connect; a y that is not finite ends a
    /// piece (calc_sheet_curve).
    func curve(_ line: Int, from: Double, to: Double, count: Int, smallestJump: Double)
        -> [CalcPoint]
    {
        var count_out = 0
        guard
            let points = calc_sheet_curve(
                pointer, line, from, to, count, smallestJump, &count_out)
        else { return [] }
        return Array(UnsafeBufferPointer(start: points, count: count_out))
    }

    /// What the integral of a line integrates, at one x; NaN where it has no value, and for a line
    /// that is not an integral (calc_sheet_integrand_value).
    func integrandValue(_ line: Int, at x: Double) -> Double {
        calc_sheet_integrand_value(pointer, line, x)
    }

    /// The y to show for x from `from` to `to`; nil if the curve has no values there.
    func goodRange(_ line: Int, from: Double, to: Double) -> ClosedRange<Double>? {
        var low = 0.0
        var high = 0.0
        guard calc_sheet_good_range(pointer, line, from, to, &low, &high), low <= high else {
            return nil
        }
        return low...high
    }

    private static func info(_ line: CalcLine) -> LineInfo {
        var info = LineInfo()
        info.kind = kind(line.kind)
        info.name = String(cString: line.name)
        info.parameter = String(cString: line.parameter)
        info.problem = LineProblem(
            message: String(cString: line.problem.message), canWait: line.problem.can_wait,
            bytes: line.problem.from..<max(line.problem.from, line.problem.to),
            instead: String(cString: line.problem.instead))
        info.missing = (0..<line.missing_count).map { String(cString: line.missing[$0]!) }
        info.letters = (0..<line.letter_count).map { String(cString: line.letters[$0]!) }
        info.typed = typed(line.typed)
        info.formula = line.formula.map { formula($0) }
        info.result = line.result.map { formula($0) }
        info.resultText = String(cString: line.result_text)
        info.copies = (0..<line.copy_count).map { String(cString: line.copies[$0]!) }
        info.value = line.value
        info.polar = line.polar.map { row($0.pointee) }
        info.hasCurve = line.has_curve
        info.adjustable = line.adjustable
        info.constant = line.constant
        info.decimal = line.decimal
        info.rows = (0..<line.row_count).map { row(line.rows[$0]) }
        info.joinedRows = line.joined_row_count
        info.solutions = (0..<line.solution_count).map {
            Solution(value: line.solutions[$0].value, period: line.solutions[$0].period)
        }
        info.unknown = String(cString: line.unknown)
        info.complexButton = String(cString: line.complex_button)
        info.points = (0..<line.point_count).map {
            XY(x: line.points[$0].x, y: line.points[$0].y)
        }
        if let found = line.integral?.pointee {
            info.integral = IntegralInfo(
                from: found.from, to: found.to, area: found.area, below: found.below,
                areaText: String(cString: found.area_text),
                variable: String(cString: found.variable),
                first: found.between ? found.first : nil,
                second: found.between ? found.second : nil,
                fromBytes: found.from_start..<max(found.from_start, found.from_end),
                toBytes: found.to_start..<max(found.to_start, found.to_end),
                fromDraggable: found.from_draggable, toDraggable: found.to_draggable)
        }
        info.fit = line.fit.map { Sheet.info($0.pointee) }
        info.distribution = line.distribution.map { Distribution($0.pointee) }
        info.probability = line.probability.map { ProbabilityInfo($0.pointee) }
        info.statistics = line.statistics.map { StatisticsInfo($0.pointee) }
        info.histogram = line.histogram.map { HistogramInfo($0.pointee) }
        info.boxPlot = line.box_plot.map { BoxPlotInfo($0.pointee) }
        let note = LineNote(
            message: String(cString: line.note.message), button: String(cString: line.note.button),
            written: String(cString: line.note.written))
        if note != LineNote() { info.note = note }
        info.added = String(cString: line.added)
        info.yLine = line.uses_y ? line.y_line : nil
        info.curveName = String(cString: line.curve_name)
        let hint = LineHint(
            message: String(cString: line.hint.message),
            written: String(cString: line.hint.written),
            writeButton: String(cString: line.hint.write_button),
            otherWritten: String(cString: line.hint.other_written),
            otherButton: String(cString: line.hint.other_button),
            useButton: String(cString: line.hint.use_button))
        if !hint.message.isEmpty { info.hint = hint }
        info.wave = line.wave
        info.shape = line.shape
        return info
    }

    private static func row(_ row: CalcRow) -> ResultRow {
        let text = String(cString: row.text)
        return ResultRow(
            formula: row.formula.map { formula($0) } ?? Formula(kind: .text, text: text),
            text: text, copies: (0..<row.copy_count).map { String(cString: row.copies[$0]!) })
    }

    private static func info(_ fit: CalcFit) -> FitInfo {
        FitInfo(
            table: fit.table, column: fit.has_column ? fit.column : nil, points: fit.points,
            rSquared: String(cString: fit.r_squared_text), r: String(cString: fit.r_text),
            isBelowZero: fit.r_squared < 0, ofLn: fit.of_ln, y: formula(fit.y),
            lnY: fit.ln_y.map { formula($0) }, copied: String(cString: fit.copied),
            label: fit.label.map { formula($0) }, residuals: String(cString: fit.residuals),
            notes: (0..<fit.note_count).map { String(cString: fit.notes[$0]!) },
            unsuitable: String(cString: fit.unsuitable))
    }

    /// A coordinate of a point on the graph, if it should be written exactly: "√3", "1/3", "−π/2".
    /// Nil for a decimal of at most 6 digits, such as 1.5, and for a number with no exact form
    /// (calc_exact_label).
    static func exactLabel(_ value: Double) -> String? {
        var text = [CChar](repeating: 0, count: 64)
        guard calc_exact_label(value, &text, text.count) else { return nil }
        return String(cString: text)
    }

    /// A number as it can be typed into a line, if it has an exact form: "sqrt(3)", "pi/2",
    /// "-1/3" (calc_exact_input). A dragged end of an integral that stops at a zero becomes this.
    static func exactInput(_ value: Double) -> String? {
        var text = [CChar](repeating: 0, count: 64)
        guard calc_exact_input(value, &text, text.count) else { return nil }
        return String(cString: text)
    }

    /// The number that is `count` steps after `from`, as it can be typed: "0.3", "pi/2"
    /// (calc_step_text).
    static func stepText(from: Double, step: Double, count: Double, decimal: Bool) -> String {
        var text = [CChar](repeating: 0, count: 64)
        _ = calc_step_text(from, step, count, decimal, &text, text.count)
        return String(cString: text)
    }

    private static func kind(_ kind: CalcLineKind) -> LineKind {
        switch kind {
        case CalcLineUnfinished: return .unfinished
        case CalcLineWrong: return .wrong
        case CalcLineNumber: return .number
        case CalcLineVariable: return .variable
        case CalcLineFunction: return .function
        case CalcLineCurve: return .curve
        case CalcLineEquation: return .equation
        case CalcLinePoints: return .points
        case CalcLineFit: return .fit
        case CalcLineDistribution: return .distribution
        case CalcLineList: return .list
        case CalcLineMatrix: return .matrix
        case CalcLineStatistics: return .statistics
        case CalcLineHistogram: return .histogram
        case CalcLineBoxPlot: return .boxPlot
        default: return .empty
        }
    }

    /// Tells the editor of line `line` which names the sheet defines, so that it shows ab as one
    /// name, or as a times b (calc_editor_set_names).
    func giveNames(to editor: OpaquePointer, line: Int) {
        calc_editor_set_names(editor, pointer, line)
    }

    /// The names for the letters before the cursor of an editor that has line `line`.
    func completions(for editor: OpaquePointer, line: Int) -> CalcCompletions {
        calc_editor_completions(editor, pointer, line)
    }

    static func typed(_ row: CalcTypedRow) -> TypedRow {
        TypedRow(
            items: (0..<row.count).map { i in
                let item = row.items[i]
                return TypedItem(
                    kind: kind(item.kind), text: String(cString: item.text), space: item.space,
                    joined: item.joined, open: item.open, added: item.added,
                    rows: (0..<item.row_count).map { typed(item.rows[$0]) }, place: item.place,
                    bytes: item.from..<max(item.from, item.to))
            }, end: row.end, afterResult: row.after_result)
    }

    private static func kind(_ kind: CalcTypedKind) -> TypedItem.Kind {
        switch kind {
        case CalcTypedDigit: return .digit
        case CalcTypedLetter: return .letter
        case CalcTypedWord: return .word
        case CalcTypedUpright: return .upright
        case CalcTypedLowered: return .lowered
        case CalcTypedDifferential: return .differential
        case CalcTypedOperator: return .operatorSign
        case CalcTypedSign: return .sign
        case CalcTypedRelation: return .relation
        case CalcTypedComma: return .comma
        case CalcTypedNextRow: return .nextRow
        case CalcTypedDots: return .dots
        case CalcTypedMark: return .mark
        case CalcTypedFraction: return .fraction
        case CalcTypedPower: return .power
        case CalcTypedRoot: return .root
        case CalcTypedChoice: return .choice
        case CalcTypedParentheses: return .parentheses
        case CalcTypedBrackets: return .brackets
        case CalcTypedMatrix: return .matrix
        case CalcTypedBars: return .bars
        case CalcTypedIntegral: return .integral
        default: return .wrong
        }
    }

    static func formula(_ pointer: UnsafePointer<CalcFormula>) -> Formula {
        let formula = pointer.pointee
        let parts = (0..<formula.part_count).map { Sheet.formula(formula.parts + $0) }
        return Formula(kind: kind(formula.kind), text: String(cString: formula.text), parts: parts)
    }

    private static func kind(_ kind: CalcFormulaKind) -> Formula.Kind {
        switch kind {
        case CalcFormulaNumber: return .number
        case CalcFormulaName: return .name
        case CalcFormulaFunction: return .function
        case CalcFormulaOperator: return .operatorSign
        case CalcFormulaSpace: return .space
        case CalcFormulaFraction: return .fraction
        case CalcFormulaPower: return .power
        case CalcFormulaSubscript: return .subscripted
        case CalcFormulaRoot: return .root
        case CalcFormulaChoice: return .choice
        case CalcFormulaParentheses: return .parentheses
        case CalcFormulaBrackets: return .brackets
        case CalcFormulaAbsolute: return .absolute
        case CalcFormulaText: return .text
        case CalcFormulaIntegral: return .integral
        case CalcFormulaSystem: return .system
        case CalcFormulaLines: return .lines
        case CalcFormulaMatrix: return .matrix
        default: return .row
        }
    }
}
