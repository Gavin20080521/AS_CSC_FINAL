// A table between the lines (docs/07-mac-app.md, section 3, step 22): what is typed into it, and
// what the C++ makes of it (libs/sheet, table.hpp). What the user can do with it is in
// TableModel.swift, and how it looks in TableView.swift and TableGrid.swift.
import CalcSheetC
import Foundation

/// A table as it is typed: what is saved, and what a step to undo keeps.
struct TypedTable: Equatable {
    struct Column: Equatable {
        var heading = ""  // a name, "v (m/s)", or how the column is calculated, "f(x)"
        var cells: [String] = []  // from the top; none if the column is calculated
        // Its points on the graph (GraphPoints.swift)
        var color: Int?
        var shown: Bool?  // nil: as it is with such a column (TableInfo.Column.plotted)
        var connected = false  // with lines from each point to the next

        func cell(_ row: Int) -> String { cells.indices.contains(row) ? cells[row] : "" }
    }
    /// "x from 0 to 2pi step pi/6". That is the first column then, and it has no cells.
    struct Steps: Equatable {
        var from: String
        var to: String
        var step: String
    }

    var columns: [Column]
    var steps: Steps?
    /// A long table shows only its first rows until the user wants to see all of them.
    var showsAll = false

    static let maxRows = 10000  // as in libs/sheet (kMaxTableRows)
    static let maxColumns = 100
    /// So many rows are shown at once; of a longer table, only the first few.
    static let shortRows = 15
    static let firstRows = 10
    /// An empty table looks like one.
    static let fewestRows = 5

    /// What the button Table makes.
    static let empty = TypedTable(columns: [Column(heading: "x"), Column(heading: "y")])

    /// The same is typed in it. Its colors and such can be others.
    func hasTheText(of other: TypedTable) -> Bool {
        steps == other.steps && columns.count == other.columns.count
            && zip(columns, other.columns).allSatisfy {
                $0.heading == $1.heading && $0.cells == $1.cells
            }
    }
    /// Nothing was typed since the button Table made it.
    var isNew: Bool { hasTheText(of: .empty) }

    /// How many rows are on the screen for a table with `rows` rows. Where rows can be typed, there
    /// is always an empty one at the end to write in, as in the sheet.
    func shownRows(of rows: Int) -> Int {
        if isLong(rows) && !showsAll { return TypedTable.firstRows }
        return steps == nil
            ? min(max(rows + 1, TypedTable.fewestRows), TypedTable.maxRows) : rows
    }

    func isLong(_ rows: Int) -> Bool { rows > TypedTable.shortRows }
}

/// A typed table for the C++ (CalcTable). All sheets share it until something is typed in it.
final class TableSource {
    let typed: TypedTable
    fileprivate let pointer: OpaquePointer

    init(_ typed: TypedTable) {
        self.typed = typed
        let texts = typed.columns.flatMap { [$0.heading, $0.cells.joined(separator: "\n")] }
        let steps = typed.steps.map { [$0.from, $0.to, $0.step] } ?? []
        let copies = (texts + steps).map { strdup($0) }
        defer { for copy in copies { free(copy) } }
        let columns = typed.columns.indices.map {
            CalcTypedColumn(heading: copies[2 * $0], cells: copies[2 * $0 + 1])
        }
        let ends = copies.suffix(steps.count).map { UnsafePointer($0) }
        pointer = ends.withUnsafeBufferPointer {
            calc_table_create(columns, columns.count, ends.isEmpty ? nil : $0.baseAddress)
        }
    }

    deinit { calc_table_destroy(pointer) }

    func isFor(_ table: TypedTable) -> Bool { typed.hasTheText(of: table) }
}

/// What the sheet found out about a table (CalcTableResult).
struct TableInfo: Equatable {
    enum Kind: Equatable {
        case typed
        case steps  // from … to … step …
        case calculated  // f(x), or p = 1/u
        case words  // typed, but nothing in it is a number
    }
    struct Column: Equatable {
        var kind = Kind.typed
        var heading = ""  // as it should be kept: with a name, if it had none
        var name = ""  // what formulas call it; "" for f(x)
        var formula = Formula(kind: .row)  // what is at its top
        var note = ""  // beside it in gray: "(m/s)"
        var problem = ""  // why it has no values; "" if there is nothing to say
        var missing: [String] = []  // names in it that only need a line such as a = 1
        /// Whether its values are points on the graph if nobody says something else: not those of a
        /// curve that is there already.
        var plotted = false
        /// It is called f, freq or frequency, and says how often the other numbers are there.
        var counts = false
        var curve: Int?  // f(x): the line whose curve has its values

        /// Numbers can be typed into it. Those of a first column with steps then replace the steps.
        var takesCells: Bool { kind != .calculated }
    }
    var line = 0
    var rows = 0
    var columns: [Column] = []
}

/// What is in a cell (CalcCell).
struct CellInfo {
    enum Kind {
        case empty, number
        case noValue  // the formula of the column has none there: "—"
        case wrong  // what is typed is no number
        case word  // a word that says itself that it is no number: Mars, n/a
    }
    var kind = Kind.empty
    var value = Double.nan
    var text = ""  // "0.8660254", "−2", "π/6"
    var behind = 0  // the characters of it from its decimal point on
}

/// What is shown below a table for the chosen cell (CalcCellDetail): "f(π/3) = √3/2 ≈ 0.866…", or
/// why it has no value.
struct CellDetail: Equatable {
    var formula: Formula?
    var text = ""
    var copies: [String] = []  // the result as a copy gives it: "√3/2", then "0.8660254038"
    var problem = ""
    var instead = ""  // what can be written into the cell to put it right

    var isEmpty: Bool { formula == nil && problem.isEmpty }
}

extension Sheet {
    /// The tables for calc_sheet_create.
    static func placed(_ tables: [(line: Int, source: TableSource)]) -> [CalcPlacedTable] {
        tables.map { CalcPlacedTable(line: $0.line, table: $0.source.pointer) }
    }

    static func tables(of pointer: OpaquePointer, count: Int) -> [TableInfo] {
        (0..<count).map { t in
            let table = calc_sheet_table(pointer, t)
            return TableInfo(
                line: table.line, rows: table.rows,
                columns: (0..<table.column_count).map { info(table.columns[$0]) })
        }
    }

    private static func info(_ column: CalcColumn) -> TableInfo.Column {
        TableInfo.Column(
            kind: kind(column.kind), heading: String(cString: column.heading),
            name: String(cString: column.name),
            formula: column.formula.map { formula($0) } ?? Formula(kind: .row),
            note: String(cString: column.note), problem: String(cString: column.problem),
            missing: (0..<column.missing_count).map { String(cString: column.missing[$0]!) },
            plotted: column.plotted, counts: column.counts,
            curve: column.has_curve ? column.curve : nil)
    }

    private static func kind(_ kind: CalcColumnKind) -> TableInfo.Kind {
        switch kind {
        case CalcColumnSteps: return .steps
        case CalcColumnCalculated: return .calculated
        case CalcColumnWords: return .words
        default: return .typed
        }
    }

    /// Whether there is such a cell. In the C++ core, a cell that is not there ends the app: this
    /// catches a click that comes when a column was just deleted and is still to be seen.
    private func has(_ table: Int, _ column: Int, _ row: Int = 0) -> Bool {
        guard let table = tables[safe: table], table.columns.indices.contains(column) else {
            return false
        }
        return row >= 0 && row < max(1, table.rows)
    }

    func cell(_ table: Int, _ column: Int, _ row: Int) -> CellInfo {
        guard has(table, column, row), row < tables[table].rows else { return CellInfo() }
        let cell = calc_sheet_cell(pointer, table, column, row)
        let kind: CellInfo.Kind
        switch cell.kind {
        case CalcCellNumber: kind = .number
        case CalcCellNoValue: kind = .noValue
        case CalcCellWrong: kind = .wrong
        case CalcCellWord: kind = .word
        default: kind = .empty
        }
        return CellInfo(
            kind: kind, value: cell.value, text: String(cString: cell.text), behind: cell.behind)
    }

    /// The numbers of a column, one for each row: NaN where there is none.
    func values(_ table: Int, _ column: Int) -> [Double] {
        guard has(table, column), let values = calc_sheet_column_values(pointer, table, column)
        else { return [] }
        return Array(UnsafeBufferPointer(start: values, count: tables[table].rows))
    }

    /// Whether at least two rows have a number in this column and in the first one, so that a
    /// formula can be fitted to them.
    func hasPoints(_ table: Int, _ column: Int) -> Bool {
        guard has(table, column), let xs = calc_sheet_column_values(pointer, table, 0),
            let ys = calc_sheet_column_values(pointer, table, column)
        else { return false }
        var count = 0
        for row in 0..<tables[table].rows where xs[row].isFinite && ys[row].isFinite {
            count += 1
            if count == 2 { return true }
        }
        return false
    }

    /// Lines that fit a formula to a column, for a list to choose from: first the straight line,
    /// "v = m t + b". None for a column such as f(x) (calc_sheet_fit_texts).
    func fitTexts(_ table: Int, _ column: Int) -> [String] {
        guard has(table, column) else { return [] }
        var count = 0
        guard let texts = calc_sheet_fit_texts(pointer, table, column, &count) else { return [] }
        return (0..<count).map { String(cString: texts[$0]!) }
    }

    /// The most characters that a cell of the column has before and behind its decimal point.
    func extent(_ table: Int, _ column: Int) -> (before: Int, behind: Int) {
        guard has(table, column) else { return (0, 0) }
        let extent = calc_sheet_column_extent(pointer, table, column)
        return (extent.before, extent.behind)
    }

    func detail(_ table: Int, _ column: Int, _ row: Int) -> CellDetail {
        guard has(table, column, row), row < tables[table].rows else { return CellDetail() }
        let detail = calc_sheet_cell_detail(pointer, table, column, row)
        return CellDetail(
            formula: detail.formula.map { Sheet.formula($0) }, text: String(cString: detail.text),
            copies: (0..<detail.copy_count).map { String(cString: detail.copies[$0]!) },
            problem: String(cString: detail.problem), instead: String(cString: detail.instead))
    }

    /// A cell as a copy gives it to a spreadsheet: "0.8660254038".
    func copiedCell(_ table: Int, _ column: Int, _ row: Int) -> String {
        guard has(table, column, row), row < tables[table].rows else { return "" }
        return String(cString: calc_sheet_copied_cell(pointer, table, column, row))
    }

    /// What to edit in a cell: "pi/6"; "" in a calculated column.
    func cellInput(_ table: Int, _ column: Int, _ row: Int) -> String {
        guard has(table, column, row) else { return "" }
        return String(cString: calc_sheet_cell_input(pointer, table, column, row))
    }

    /// What the first column has in the next row if it goes on as the last rows do, or "".
    func nextRow(_ table: Int) -> String { String(cString: calc_sheet_next_row(pointer, table)) }

    /// The headings of a table with the values of a line: "x" and "f(x)" for a curve, "x", "P(X=x)"
    /// and "P(X<=x)" for X ~ B(10, 1/4).
    struct TableHeadings {
        var x: String
        var values: [String]
        var steps: TypedTable.Steps?  // nil if the graph says where the table begins and ends
    }

    /// Nil for a line without a curve.
    func tableHeadings(_ line: Int) -> TableHeadings? {
        let found = calc_sheet_table_headings(pointer, line)
        let values = [found.curve, found.second].map { String(cString: $0!) }.filter { !$0.isEmpty }
        guard !values.isEmpty else { return nil }
        let steps = [found.from, found.to, found.step].map { String(cString: $0!) }
        return TableHeadings(
            x: String(cString: found.x), values: values,
            steps: steps.contains("")
                ? nil : TypedTable.Steps(from: steps[0], to: steps[1], step: steps[2]))
    }

    /// The headings of a table as they should be kept: x and y for columns without one, T and T2
    /// for two columns T. Of two with the same name, a new one gets the other name.
    func properHeadings(_ table: TypedTable, isNew: (Int) -> Bool) -> [String] {
        let copies = table.columns.map { strdup($0.heading) }
        defer { for copy in copies { free(copy) } }
        let headings = table.columns.indices.map { c in
            CalcNewHeading(
                text: copies[c],
                typed: !table.columns[c].cells.isEmpty || (c == 0 && table.steps != nil),
                is_new: isNew(c))
        }
        guard let proper = calc_sheet_proper_headings(pointer, headings, headings.count) else {
            return table.columns.map(\.heading)
        }
        return headings.indices.map { String(cString: proper[$0]!) }
    }
}

/// What was copied from a spreadsheet, a web page or a file, as columns.
struct PastedColumns {
    var columns: [TypedTable.Column]
    var rowsLeftOut: Int  // after the most rows that a table can have

    /// A new table; nil if the text is none, such as a line of the sheet.
    static func table(_ text: String) -> PastedColumns? {
        // One line cannot be a table, and most of what is pasted is one line.
        guard text.contains(where: \.isNewline), let pasted = calc_pasted_table(text) else {
            return nil
        }
        return PastedColumns(pasted)
    }

    /// The cells to put into a table that is there.
    static func cells(_ text: String) -> PastedColumns { PastedColumns(calc_pasted_cells(text)!) }

    private init(_ pasted: UnsafePointer<CalcPasted>) {
        columns = (0..<pasted.pointee.column_count).map { c in
            let column = pasted.pointee.columns[c]
            return TypedTable.Column(
                heading: String(cString: column.heading),
                cells: String(cString: column.cells)
                    .split(separator: "\n", omittingEmptySubsequences: false).map(String.init))
        }
        rowsLeftOut = pasted.pointee.rows_left_out
        calc_pasted_destroy(pasted)
    }
}
