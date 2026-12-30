// Lists and statistics (docs/07-mac-app.md, section 3, step 23): what stats(v), histogram(v, 5) and
// boxplot(v) show, as Swift values that the C++ worked out (libs/stats and libs/sheet), and what the
// buttons do that add such lines, as an extension of SheetModel. How it looks is in
// StatisticsView.swift, what the graph draws in GraphStatistics.swift.
import AppKit
import CalcSheetC

/// One of the numbers of stats(v), or of those about some chosen cells (CalcStatistic).
struct Statistic: Equatable {
    var sign: String  // "n", "x̄", or "" for min and the like
    var label: String  // "mean", "SD (sample)", or "" for n
    var text: String  // "72.91666667"; "—" if there is none
    var copy: String  // the same as it can be typed, or ""

    static func all(_ rows: UnsafePointer<CalcStatistic>?, _ count: Int) -> [Statistic] {
        (0..<count).compactMap { rows?[$0] }.map {
            Statistic(
                sign: String(cString: $0.sign), label: String(cString: $0.label),
                text: String(cString: $0.text), copy: String(cString: $0.copy))
        }
    }
}

/// What stats(v) shows (CalcStatistics).
struct StatisticsInfo: Equatable {
    var rows: [Statistic]
    var firstCount: Int  // so many are in the first of the two columns
    var table: Int?  // that all the numbers come from, among those of the sheet

    init(_ found: CalcStatistics) {
        rows = Statistic.all(found.rows, found.count)
        firstCount = min(found.first_count, rows.count)
        table = found.has_table ? found.table : nil
    }
}

/// The bars of histogram(v, 5) (CalcHistogram): bar k goes from (first + k) · width to
/// (first + k + 1) · width.
struct HistogramInfo: Equatable {
    var width: Double
    var first: Double
    var bars: [Double]  // how many numbers are in each
    var count: Double  // all of them
    var table: Int?  // that they come from
    var label: Formula?  // what they are: v

    init(_ found: CalcHistogram) {
        (width, first, count) = (found.width, found.first, found.count)
        table = found.has_table ? found.table : nil
        bars = Array(UnsafeBufferPointer(start: found.bars, count: found.bar_count))
        label = found.label.map { Sheet.formula($0) }
    }

    /// Where bar k begins, and where the one before it ends.
    func start(of k: Int) -> Double { (first + Double(k)) * width }
    var view: Extent {
        Extent(x: start(of: 0)...start(of: bars.count), y: 0...(bars.max() ?? 1))
    }
}

/// The box of boxplot(v) (CalcBoxPlot): from Q1 to Q3, with lines beside it from `from` to `to`.
struct BoxPlotInfo: Equatable {
    var from: Double
    var lower: Double
    var median: Double
    var upper: Double
    var to: Double
    var outliers: [Double]  // the numbers that are farther away
    var rows: [Statistic]  // min, Q1, median, Q3 and max
    var count: Double
    var table: Int?
    var label: Formula?

    init(_ found: CalcBoxPlot) {
        (from, lower, median) = (found.from, found.lower, found.median)
        (upper, to, count) = (found.upper, found.to, found.count)
        table = found.has_table ? found.table : nil
        outliers = Array(UnsafeBufferPointer(start: found.outliers, count: found.outlier_count))
        rows = Statistic.all(found.rows, found.row_count)
        label = found.label.map { Sheet.formula($0) }
    }

    /// From the smallest number to the largest. If all of them are the same, there is some room on
    /// both sides.
    var range: ClosedRange<Double> {
        let (low, high) = (min(from, outliers.first ?? from), max(to, outliers.last ?? to))
        guard low == high else { return low...high }
        let room = max(1, abs(low) / 10)
        return low - room...high + room
    }
}

extension Sheet {
    /// What to type for the statistics of a column: "stats(v)", or "stats(v, f)" if f says how often
    /// each number is there (calc_sheet_statistics_text).
    func statisticsText(_ table: Int, _ column: Int) -> String? {
        guard tables[safe: table]?.columns.indices.contains(column) == true else { return nil }
        return typed(calc_sheet_statistics_text(pointer, table, column))
    }

    /// And for those of the list in a line: "stats(L)".
    func statisticsText(_ line: Int) -> String? {
        typed(calc_sheet_list_statistics_text(pointer, line))
    }

    /// Below stats(v): "histogram(v, 5)" and "boxplot(v)".
    func histogramText(_ line: Int) -> String? { typed(calc_sheet_histogram_text(pointer, line)) }
    func boxPlotText(_ line: Int) -> String? { typed(calc_sheet_box_plot_text(pointer, line)) }

    private func typed(_ text: UnsafePointer<CChar>?) -> String? {
        guard let text, text.pointee != 0 else { return nil }
        return String(cString: text)
    }

    /// "5 ≤ v < 10"
    func barText(_ line: Int, _ bar: Int) -> String {
        String(cString: calc_sheet_bar_text(pointer, line, bar))
    }

    /// How many numbers are in some cells, their sum and their mean; nothing if there are none.
    func summary(_ table: Int, columns: ClosedRange<Int>, rows: ClosedRange<Int>) -> [Statistic] {
        guard let info = tables[safe: table], info.columns.indices.contains(columns.lowerBound),
            info.columns.indices.contains(columns.upperBound)
        else { return [] }
        let first = max(0, rows.lowerBound)
        let last = min(rows.upperBound, info.rows - 1)
        guard first <= last else { return [] }
        let found = calc_sheet_cells_summary(
            pointer, table, columns.lowerBound, columns.upperBound, first, last)
        return Statistic.all(found.rows, found.count)
    }
}

extension SheetModel {
    // MARK: The lines that the buttons add

    /// The columns that "Statistics" can be about: those with numbers, but not one that says how
    /// often the others are there, unless it is the only one.
    func numberColumns(_ table: TableState) -> [Int] {
        let columns = table.info.columns.indices.filter { c in
            table.info.columns[c].kind != .words && table.info.columns[c].problem.isEmpty
                && sheet.values(table.place, c).contains(where: \.isFinite)
        }
        let others = columns.filter { !table.info.columns[$0].counts }
        return others.isEmpty ? columns : others
    }

    /// The one that the button under a table is about: the chosen one, or the one before it if that
    /// says how often its numbers are there. Else the second one, as for a fit: the first is mostly
    /// the time or the number of something.
    func statisticsColumn(_ table: TableState) -> Int? {
        let columns = numberColumns(table)
        if let cells = chosenCells, entries[table.line].id == cells.table,
            let chosen = columns.last(where: { $0 <= cells.column }),
            chosen == cells.column || table.info.columns[cells.column].counts
        {
            return chosen
        }
        return columns[safe: 1] ?? columns.first
    }

    /// "Statistics" under a table: the line stats(v) below it.
    func addStatistics(ofTable id: Int) {
        openCell?.take()  // the last number may still be in its field
        guard let table = table(id), let column = statisticsColumn(table),
            let text = sheet.statisticsText(table.place, column)
        else { return NSSound.beep() }
        add(text, below: table.line, step: "Add Statistics")
    }

    /// The button x̄ at the end of a line with a list: the line stats(L) below it.
    func addStatistics(of id: Int) {
        guard let i = index(of: id), let text = sheet.statisticsText(i) else {
            return NSSound.beep()
        }
        add(text, below: i, step: "Add Statistics")
    }

    /// What Add Statistics in the menu is about: the chosen table, or a line with a list.
    var statisticsSource: Int? {
        guard let cells = chosenCells else { return source { $0.kind == .list } }
        return table(cells.table).flatMap(statisticsColumn) == nil ? nil : cells.table
    }

    func addStatistics() {
        guard let id = statisticsSource else { return NSSound.beep() }
        if table(id) == nil { addStatistics(of: id) } else { addStatistics(ofTable: id) }
    }

    /// "Histogram" under stats(v). The width of its bars is selected, so that typing changes it.
    func addHistogram(of id: Int) {
        addPicture(of: id, step: "Add Histogram", caret: .lastNumber, sheet.histogramText)
    }

    /// "Box Plot"
    func addBoxPlot(of id: Int) {
        addPicture(of: id, step: "Add Box Plot", caret: .end, sheet.boxPlotText)
    }

    /// A line that draws the numbers of stats(v), and the graph goes to where it can be seen. The
    /// points of their table have other axes, so they are hidden.
    private func addPicture(
        of id: Int, step: String, caret: CaretTarget, _ text: (Int) -> String?
    ) {
        guard let i = index(of: id), let text = text(i) else { return NSSound.beep() }
        let table = lines[safe: i]?.statistics?.table
        var above = i  // below the pictures that are there
        while let line = lines[safe: above + 1], line.histogram != nil || line.boxPlot != nil {
            above += 1
        }
        let count = entries.count
        guard let new = add(text, below: above, step: step, caret: caret) else { return }
        if entries.count > count, let table { hidePoints(ofTable: table) }
        findLost()
        if lost.contains(new) { findOnGraph(new) }
    }

    /// Hides the points of a table, and the curves that were fitted to them. This belongs to the
    /// step before it.
    private func hidePoints(ofTable place: Int) {
        guard let info = sheet.tables[safe: place], let table = table(entries[info.line].id) else {
            return
        }
        var hides = false
        for (c, dot) in columnDots(table).enumerated() where dot?.shown == true {
            show(c, ofTable: info.line, false)
            hides = true
        }
        for i in entries.indices where !entries[i].hidden {
            guard let line = lines[safe: i], line.fit?.table == place, line.hasCurve else {
                continue
            }
            entries[i].hidden = true
            hides = true
        }
        if hides { changed() }
    }
}
