// What the user can do with a table (docs/07-mac-app.md, section 3, step 22): add one, choose
// cells, type, paste, and change its columns and rows. Each change is a step to undo, as in the
// lines.
import AppKit
import Foundation

/// The cells of a table that are chosen: a block, or only one. Row −1 is that of the headings.
struct ChosenCells: Equatable {
    static let heading = -1

    var table: Int  // the id of its entry
    var column: Int  // the cell that something is typed into
    var row: Int
    var toColumn: Int  // the opposite corner of the block, which ⇧ and an arrow move
    var toRow: Int

    init(_ table: Int, _ column: Int, _ row: Int) {
        self.table = table
        (self.column, self.row, toColumn, toRow) = (column, row, column, row)
    }

    var columns: ClosedRange<Int> { min(column, toColumn)...max(column, toColumn) }
    var rows: ClosedRange<Int> { min(row, toRow)...max(row, toRow) }
    var isOne: Bool { column == toColumn && row == toRow }
    func contains(_ column: Int, _ row: Int) -> Bool {
        columns.contains(column) && rows.contains(row)
    }
}

/// Something to say under a table, such as why nothing can be typed into a cell.
struct TableNote: Equatable {
    var table: Int
    var text: String
}

/// The heading that is being typed.
struct TypedHeading: Equatable {
    var table: Int
    var column: Int
    var isNew: Bool  // the column was just added: Esc takes it away again
}

/// A table as it is now.
struct TableState {
    let line: Int
    let place: Int  // among the tables of the sheet
    let typed: TypedTable
    let info: TableInfo

    var shownRows: Int { typed.shownRows(of: info.rows) }
    func takesCells(_ column: Int) -> Bool { info.columns[safe: column]?.takesCells ?? false }
}

extension TypedTable.Column {
    /// Puts a text into a row. Nothing is kept for the empty cells at the end.
    fileprivate mutating func set(_ text: String, at row: Int) {
        while cells.count <= row { cells.append("") }
        cells[row] = text
        trim()
    }

    fileprivate mutating func trim() {
        while cells.last?.isEmpty == true { cells.removeLast() }
    }
}

extension SheetModel {
    func table(_ id: Int) -> TableState? {
        guard let i = index(of: id), let typed = entries[i].table, let place = tablePlaces[id],
            place < sheet.tables.count
        else { return nil }
        return TableState(line: i, place: place, typed: typed, info: sheet.tables[place])
    }

    // MARK: Adding a table

    /// ⌘T: a table with the values of the curve that is chosen, or the probabilities of
    /// X ~ B(10, 1/4); in an empty line, or where there is no curve, an empty table.
    func addTable() {
        if let id = editor?.id ?? selectedID, let i = index(of: id), let line = lines[safe: i],
            line.hasFunction || line.distribution != nil
        {
            addValues(of: id)
        } else {
            addEmptyTable()
        }
    }

    /// The button beside a curve or a distribution: a table with its values, below its line. If
    /// there is one already, the keyboard goes there.
    func addValues(of id: Int) {
        guard let i = index(of: id), let headings = sheet.tableHeadings(i) else {
            return NSSound.beep()
        }
        if let (there, column) = values(headings.values[0], ofLine: i) {
            return requestFocus(there, caret: .cells(ChosenCells(there, column, 0)))
        }
        let table = TypedTable(
            columns: ([headings.x] + headings.values).map { TypedTable.Column(heading: $0) },
            steps: headings.steps ?? firstSteps(ofLine: i))
        if let new = insert(table, at: i + 1, step: "Add Table") {
            requestFocus(new, caret: .cells(ChosenCells(new, 1, 0)))
        }
    }

    /// The button Table: an empty table where the cursor is, or below the chosen line.
    func addEmptyTable() {
        let chosen = (editor?.id ?? selectedID).flatMap(index) ?? entries.count - 1
        let place = entries[chosen].isBlank ? chosen : chosen + 1
        if let new = insert(.empty, at: place, step: "Add Table") {
            requestFocus(new, caret: .start)
        }
    }

    /// Columns that were copied somewhere and pasted into a line. The cursor goes below the table.
    func addTable(_ pasted: PastedColumns) {
        guard let i = editor.flatMap({ index(of: $0.id) }) else { return }
        let isBlank = entries[i].isBlank
        let table = named(TypedTable(columns: pasted.columns))
        guard let new = insert(table, at: isBlank ? i : i + 1, step: "Paste") else { return }
        if isBlank, let below = index(of: new).map({ $0 + 1 }), below < entries.count {
            let next = entries[below]
            requestFocus(next.isBlank ? next.id : new, caret: .start)
        }
        say(pasted.rowsLeftOut, in: new)
    }

    /// Puts a table at line `i`, in its place if nothing is written there. Nil if the sheet is full.
    private func insert(_ table: TypedTable, at i: Int, step: String) -> Int? {
        let replaces = entries[safe: i]?.isBlank ?? false
        guard replaces || entries.count < SheetModel.maxLines else {
            NSSound.beep()
            return nil
        }
        remember(step)
        let new = Entry(id: takeID(), text: "", table: table)
        if replaces { entries[i] = new } else { entries.insert(new, at: i) }
        changed()
        return new.id
    }

    /// The table with the values of a curve that is there already, and their column.
    private func values(_ heading: String, ofLine i: Int) -> (table: Int, column: Int)? {
        let wanted = SheetModel.compact(heading)
        // Which y is meant in a table depends on where the table is.
        let isY = heading.hasPrefix("y(") || heading.hasPrefix("y'")
        let curves =
            isY ? lines.indices.filter { sheet.tableHeadings($0)?.values == ["y(x)"] } : []
        for (k, entry) in entries.enumerated() {
            guard let table = entry.table,
                let column = table.columns.indices.dropFirst().first(where: {
                    SheetModel.compact(table.columns[$0].heading) == wanted
                }), table.steps != nil || column == 1
            else { continue }
            let y = curves.last { $0 < k } ?? curves.first
            if !isY || y == lines[i].yLine ?? i { return (entry.id, column) }
        }
        return nil
    }

    /// The x with which the table of a curve begins: where the graph shows it, at most 11 of them;
    /// for sin(x) and such, one turn.
    private func firstSteps(ofLine i: Int) -> TypedTable.Steps {
        let seen = viewport.plane.xRange(in: graphSize)
        let turns = (seen.upperBound - seen.lowerBound) / (degrees ? 360 : 2 * .pi)
        if lines[i].wave && (0.4...6).contains(turns) {
            return degrees
                ? TypedTable.Steps(from: "0", to: "360", step: "30")
                : TypedTable.Steps(from: "0", to: "2pi", step: "pi/6")
        }
        // sqrt(4 - x^2) has values only from -2 to 2.
        let width = seen.upperBound - seen.lowerBound
        let good = (0...300).map { seen.lowerBound + width * Double($0) / 300 }
            .filter { sheet.value(i, at: $0).isFinite }
        var (first, last) = (seen.lowerBound, seen.upperBound)
        if let low = good.first, let high = good.last, high > low { (first, last) = (low, high) }
        var power = floor(log10((last - first) / 10))
        while true {
            for digit in [1.0, 2, 5] {
                let step = digit * pow(10, power)
                var (low, high) = (ceil(first / step - 1e-9), floor(last / step + 1e-9))
                // The last x that was tried can be just inside of the place where the curve ends.
                if (low - 1) * step >= seen.lowerBound
                    && sheet.value(i, at: (low - 1) * step).isFinite
                {
                    low -= 1
                }
                if (high + 1) * step <= seen.upperBound
                    && sheet.value(i, at: (high + 1) * step).isFinite
                {
                    high += 1
                }
                guard high - low <= 10 else { continue }
                let texts = [low, high, 1].map {
                    NumberText.trimmed(String(format: "%.*f", max(0, Int(-power)), $0 * step))
                }
                return TypedTable.Steps(from: texts[0], to: texts[1], step: texts[2])
            }
            power += 1
        }
    }

    // MARK: Choosing cells

    /// Where the keyboard is when it comes to a table.
    func chooseCell(for caret: CaretTarget, of id: Int) {
        guard let table = table(id) else { return }
        tabColumn = nil
        switch caret {
        case .cells(var cells):
            cells.table = id
            chosenCells = cells
        case .heading(let column): chosenCells = ChosenCells(id, column, ChosenCells.heading)
        case .end, .nearBottom: chosenCells = ChosenCells(id, 0, table.shownRows - 1)
        default: chosenCells = ChosenCells(id, 0, 0)
        }
        keepChosenCells()
    }

    /// After a change, what is chosen is still in the table.
    func keepChosenCells() {
        if let heading = typedHeading,
            table(heading.table)?.typed.columns.indices.contains(heading.column) != true
        {
            typedHeading = nil
        }
        if let note = tableNote, index(of: note.table) == nil { tableNote = nil }
        guard let cells = chosenCells else { return }
        guard let table = table(cells.table) else {
            chosenCells = nil
            return
        }
        var kept = cells
        let columns = table.typed.columns.count
        if tabColumn ?? 0 >= columns { tabColumn = nil }
        (kept.column, kept.toColumn) = (
            min(kept.column, columns - 1), min(kept.toColumn, columns - 1)
        )
        let last = table.shownRows - 1  // −1, the headings, if there are no rows
        (kept.row, kept.toRow) = (min(kept.row, last), min(kept.toRow, last))
        if kept != cells { chosenCells = kept }
    }

    /// A click, or a key: this cell is chosen. `extending`: all the cells up to it are.
    func choose(_ id: Int, _ column: Int, _ row: Int, extending: Bool = false) {
        if var cells = chosenCells, extending, cells.table == id {
            (cells.toColumn, cells.toRow) = (column, row)
            if cells != chosenCells { chosenCells = cells }
        } else if chosenCells != ChosenCells(id, column, row) {
            chosenCells = ChosenCells(id, column, row)
        }
        keepChosenCells()  // a click can come before the window shows what a key has changed
        tabColumn = nil
        if tableNote != nil { tableNote = nil }
    }

    /// An arrow. ↑ from the headings and ↓ from the last row leave the table.
    func moveCell(_ dx: Int, _ dy: Int, extending: Bool = false) {
        guard let cells = chosenCells, let table = table(cells.table) else { return }
        let column = (extending ? cells.toColumn : cells.column) + dx
        let row = (extending ? cells.toRow : cells.row) + dy
        if row < ChosenCells.heading || row >= table.shownRows {
            if !extending { leaveTable(up: dy < 0) }
        } else if table.typed.columns.indices.contains(column) {
            choose(cells.table, column, row, extending: extending)
        }
    }

    /// ⌘ and an arrow: as far as it goes. From the first and the last row, ⌘↑ and ⌘↓ go to the
    /// first and the last line of the sheet.
    func moveCellToEdge(_ dx: Int, _ dy: Int, extending: Bool = false) {
        guard let cells = chosenCells, let table = table(cells.table) else { return }
        var column = extending ? cells.toColumn : cells.column
        var row = extending ? cells.toRow : cells.row
        if dx != 0 { column = dx < 0 ? 0 : table.typed.columns.count - 1 }
        if dy != 0 {
            // Not to the empty row at the end, but to the last one with something in it.
            let last = min(max(table.info.rows, 1), table.shownRows) - 1
            let edge = dy < 0 ? min(0, last) : last
            if dy < 0 ? row <= edge : row >= edge {
                if !extending { moveToEdge(first: dy < 0) }
                return
            }
            row = edge
        }
        choose(cells.table, column, row, extending: extending)
    }

    /// Tab: the next cell to type in, from the end of a row the first one of the next row.
    func moveCellByTab(back: Bool) {
        guard let cells = chosenCells, let table = table(cells.table) else { return }
        let begin = tabColumn ?? cells.column
        let all = Array(table.typed.columns.indices)
        // Numbers go only into the columns that are typed. In a table of a curve, there is none.
        let skips = table.typed.steps == nil && cells.row != ChosenCells.heading
        let columns = skips ? all.filter(table.takesCells) : all
        guard let first = columns.first, let last = columns.last else { return }
        if let next = back
            ? columns.last(where: { $0 < cells.column })
            : columns.first(where: { $0 > cells.column })
        {
            choose(cells.table, next, cells.row)
        } else {
            let row = cells.row + (back ? -1 : 1)
            guard row >= ChosenCells.heading && row < table.shownRows else { return }
            choose(cells.table, back ? last : first, row)
        }
        if !back { tabColumn = begin }
    }

    /// Return: down, and after Tabs to where the row began, as in a spreadsheet. From the last row
    /// it goes to the line below.
    func moveCellByReturn(up: Bool = false) {
        guard let cells = chosenCells else { return }
        if !up, let begin = tabColumn, begin != cells.column {
            chosenCells = ChosenCells(cells.table, begin, cells.row)
        }
        moveCell(0, up ? -1 : 1)
    }

    private func leaveTable(up: Bool) {
        guard let i = chosenCells.flatMap({ index(of: $0.table) }),
            let next = entries[safe: up ? i - 1 : i + 1]
        else { return }
        requestFocus(next.id, caret: .end)
    }

    /// ⌘A: all cells, with the headings.
    func chooseAllCells() {
        guard let cells = chosenCells, let table = table(cells.table) else { return }
        var all = ChosenCells(cells.table, 0, ChosenCells.heading)
        (all.toColumn, all.toRow) = (
            table.typed.columns.count - 1, min(max(table.info.rows, 1), table.shownRows) - 1
        )
        chosenCells = all
        tabColumn = nil
    }

    // MARK: Changing cells

    /// Another table in the place of table `id`, as a step to undo.
    private func change(_ id: Int, to table: TypedTable, step: String) {
        guard let i = index(of: id), entries[i].table != table else { return }
        remember(step)
        entries[i].table = table
        changed()
    }

    /// The table with typed cells in its first column, in the place of its steps.
    private func withoutSteps(_ table: TableState) -> TypedTable {
        var typed = table.typed
        guard typed.steps != nil else { return typed }
        typed.steps = nil
        typed.columns[0].cells = (0..<table.info.rows).map {
            sheet.cellInput(table.place, 0, $0)
        }
        return typed
    }

    /// What is typed in a cell now, or gives its x again.
    func input(_ id: Int, _ column: Int, _ row: Int) -> String {
        guard let table = table(id) else { return "" }
        if row == ChosenCells.heading { return table.typed.columns[safe: column]?.heading ?? "" }
        return row < table.info.rows ? sheet.cellInput(table.place, column, row) : ""
    }

    /// Something was typed into a cell.
    func setCell(_ id: Int, _ column: Int, _ row: Int, to text: String) {
        guard let table = table(id), table.takesCells(column), row >= 0, row < TypedTable.maxRows
        else { return }
        var text = SheetModel.oneLine(text)
        if text.hasPrefix("=") { text = SheetModel.oneLine(String(text.dropFirst())) }  // =2+3
        guard text != input(id, column, row) else { return }
        var typed = column == 0 ? withoutSteps(table) : table.typed
        if column > 0 && row == table.info.rows && typed.steps == nil && !text.isEmpty {
            // The x that was offered in gray is taken.
            let x = sheet.nextRow(table.place)
            if !x.isEmpty && table.takesCells(0) { typed.columns[0].set(x, at: row) }
        }
        typed.columns[column].set(text, at: row)
        // The row where something is typed is not hidden because the table gets long.
        if row >= TypedTable.shortRows { typed.showsAll = true }
        change(id, to: typed, step: "Typing")
    }

    /// Nothing can be typed there: says why.
    func refuseTyping(_ id: Int, _ column: Int) {
        NSSound.beep()
        guard let info = table(id)?.info.columns[safe: column] else { return }
        let what = info.name.isEmpty ? info.heading : info.name
        tableNote = TableNote(
            table: id, text: "\(what) is calculated. To type numbers, change its heading.")
    }

    /// ⌫: the chosen cells are empty then. A new table where nothing is typed yet goes away, and so
    /// does a table when all of it is chosen and there is nothing to empty.
    func clearCells(step: String = "Clear Cells") {
        guard let cells = chosenCells, let table = table(cells.table) else { return }
        let columns = cells.columns.filter(table.takesCells)
        let rows = max(0, cells.rows.lowerBound)..<max(0, cells.rows.upperBound + 1)
        let hasAll =
            cells.columns.count == table.typed.columns.count && rows.count >= table.info.rows
            && cells.rows.lowerBound == ChosenCells.heading
        let isEmpty = table.typed.steps == nil && table.typed.columns.allSatisfy(\.cells.isEmpty)
        if table.typed.isNew || (hasAll && (isEmpty || table.typed.steps != nil)) {
            return removeTable(cells.table)
        }
        guard let first = columns.first else { return refuseTyping(cells.table, cells.column) }
        var typed = first == 0 ? withoutSteps(table) : table.typed
        for column in columns {
            for row in rows where row < typed.columns[column].cells.count {
                typed.columns[column].cells[row] = ""
            }
            typed.columns[column].trim()
        }
        change(cells.table, to: typed, step: step)
    }

    /// Text without line breaks, and without spaces around it.
    private static func oneLine(_ text: String) -> String {
        String(text.map { $0.isNewline || $0 == "\t" ? " " : $0 })
            .trimmingCharacters(in: .whitespaces)
    }

    // MARK: Rows

    func insertRow(_ id: Int, at row: Int) {
        guard let table = table(id), table.typed.steps == nil,
            table.info.rows < TypedTable.maxRows
        else { return NSSound.beep() }
        var typed = table.typed
        for c in typed.columns.indices where row < typed.columns[c].cells.count {
            typed.columns[c].cells.insert("", at: row)
        }
        if table.info.rows >= TypedTable.shortRows && table.shownRows > table.info.rows {
            typed.showsAll = true
        }
        change(id, to: typed, step: "Insert Row")
    }

    func deleteRows(_ id: Int, _ rows: ClosedRange<Int>) {
        guard let table = table(id), table.typed.steps == nil else { return NSSound.beep() }
        var typed = table.typed
        for c in typed.columns.indices {
            let count = typed.columns[c].cells.count
            let gone = min(max(0, rows.lowerBound), count)..<min(max(0, rows.upperBound + 1), count)
            typed.columns[c].cells.removeSubrange(gone)
            typed.columns[c].trim()
        }
        change(id, to: typed, step: rows.count == 1 ? "Delete Row" : "Delete Rows")
        if var cells = chosenCells, cells.table == id {
            (cells.row, cells.toRow) = (rows.lowerBound, rows.lowerBound)
            chosenCells = cells
            keepChosenCells()
        }
    }

    /// "Show All 120 Rows", and back. That is nothing to undo.
    func showAllRows(_ id: Int, _ all: Bool) {
        guard let i = index(of: id), entries[i].table != nil else { return }
        entries[i].table?.showsAll = all
        keepChosenCells()
        scheduleSave()
    }

    // MARK: Columns

    /// The +: a column at the end, whose heading is typed next.
    func addColumn(_ id: Int) {
        guard let i = index(of: id), let count = entries[i].table?.columns.count,
            count < TypedTable.maxColumns
        else { return NSSound.beep() }
        remember("Add Column")
        entries[i].table?.columns.append(TypedTable.Column())
        changed()
        typedHeading = TypedHeading(table: id, column: count, isNew: true)
        requestFocus(id, caret: .heading(count))
    }

    /// Esc in the heading of a new column: it goes away again, and there is nothing to undo.
    func dropNewColumn(_ id: Int) {
        guard let heading = typedHeading, heading.table == id, heading.isNew else { return }
        typedHeading = nil
        takeBackStep("Add Column")
    }

    /// Something was typed as a heading: a name, or how to calculate the column.
    func setHeading(_ id: Int, _ column: Int, to text: String) {
        let isNew = typedHeading == TypedHeading(table: id, column: column, isNew: true)
        if typedHeading != nil { typedHeading = nil }
        guard let table = table(id), table.typed.columns.indices.contains(column) else { return }
        let text = SheetModel.oneLine(text)
        guard isNew || text != table.typed.columns[column].heading else { return }
        var typed = table.typed
        typed.columns[column].heading = text
        var replaces = false
        if !typed.columns[column].cells.isEmpty {
            // A formula calculates the column, if it can; the numbers that were typed there are
            // back after Undo.
            var calculated = typed
            calculated.columns[column].cells = []
            if let info = tried(calculated, for: id)?.columns[safe: column],
                info.kind == .calculated, info.problem.isEmpty
            {
                typed = calculated
                replaces = true
            }
        }
        typed = named(typed, new: column)
        if isNew, let i = index(of: id) {  // the column and its heading are one step
            entries[i].table = typed
            changed()
        } else {
            change(id, to: typed, step: "Typing")
        }
        if replaces {
            tableNote = TableNote(
                table: id, text: "It is calculated now. Undo brings the numbers back.")
        }
    }

    /// The table with a heading for each column, and no two of the same name. A new column gets
    /// another name if its own is taken.
    private func named(_ table: TypedTable, new: Int? = nil) -> TypedTable {
        var named = table
        let headings = sheet.properHeadings(table) { $0 == new }
        for (c, heading) in headings.enumerated() { named.columns[c].heading = heading }
        return named
    }

    /// The first column is the horizontal axis of the graph.
    func moveColumnToFront(_ id: Int, _ column: Int) {
        guard let table = table(id), column > 0, column < table.typed.columns.count else { return }
        var typed = withoutSteps(table)
        typed.columns.insert(typed.columns.remove(at: column), at: 0)
        change(id, to: typed, step: "Move Column")
        if let cells = chosenCells, cells.table == id { choose(id, 0, cells.row) }
    }

    func deleteColumn(_ id: Int, _ column: Int) {
        guard let table = table(id), table.typed.columns.indices.contains(column) else { return }
        guard table.typed.columns.count > 1 else { return removeTable(id) }
        var typed = table.typed
        if column == 0 { typed.steps = nil }
        typed.columns.remove(at: column)
        change(id, to: typed, step: "Delete Column")
    }

    /// The × of a table. If it has the keyboard, the line that is in its place gets it.
    func removeTable(_ id: Int) {
        guard let i = index(of: id) else { return }
        let hadKeyboard = chosenCells?.table == id || focusedID == id
        remember("Delete Table")
        entries.remove(at: i)
        changed()
        if hadKeyboard { requestFocus(entries[min(i, entries.count - 1)].id, caret: .start) }
    }

    // MARK: From … to … step …

    enum StepsPart: Int, CaseIterable {
        case from, to, step

        var path: WritableKeyPath<TypedTable.Steps, String> {
            switch self {
            case .from: return \.from
            case .to: return \.to
            case .step: return \.step
            }
        }
    }

    /// Another number was typed for the x of a table. False if there are no such steps; then the
    /// table stays as it is, and says why.
    func setSteps(_ part: StepsPart, of id: Int, to text: String) -> Bool {
        guard let table = table(id), var steps = table.typed.steps else { return true }
        let text = SheetModel.oneLine(text)
        if text.isEmpty { return true }  // it stays as it was
        steps[keyPath: part.path] = text
        var typed = table.typed
        typed.steps = steps
        // If two of the three are wrong, each can still be put right.
        if table.info.columns.first?.problem.isEmpty == true,
            let problem = tried(typed, for: id)?.columns.first?.problem, !problem.isEmpty
        {
            tableNote = TableNote(table: id, text: problem)
            return false
        }
        if tableNote != nil { tableNote = nil }
        change(id, to: typed, step: "Table Range")
        return true
    }

    // MARK: Copy and paste

    /// Some cells for other programs, with the headings if they are chosen too.
    func copied(_ cells: ChosenCells) -> CopiedTable? {
        guard let table = table(cells.table) else { return nil }
        let hasHeadings = cells.rows.contains(ChosenCells.heading)
        return CopiedTable(
            typedHeadings: hasHeadings
                ? cells.columns.map { table.typed.columns[$0].heading } : nil,
            headings: hasHeadings
                ? cells.columns.map { sheet.shownHeading(table.place, $0) } : nil,
            rows: cells.rows.filter { $0 != ChosenCells.heading }.map { row in
                cells.columns.map { sheet.copiedCell(table.place, $0, row) }
            })
    }

    /// Those of a whole table with its headings; nil if `id` is a line.
    func allCells(of id: Int) -> ChosenCells? {
        guard let table = table(id) else { return nil }
        var all = ChosenCells(id, 0, ChosenCells.heading)
        (all.toColumn, all.toRow) = (table.typed.columns.count - 1, table.info.rows - 1)
        return all
    }

    /// A whole table as text; nil if `id` is a line.
    func tableText(_ id: Int) -> String? { allCells(of: id).flatMap { copied($0)?.text } }

    /// ⌘V in a table: the cells go to the right and down from the chosen one. An empty table
    /// becomes the one that is pasted, but a single column goes into the chosen one, with its
    /// heading: the other one is there to be filled too.
    func pasteCells(_ text: String) {
        guard let cells = chosenCells, let table = table(cells.table) else { return }
        let id = cells.table
        if table.typed.steps == nil && table.typed.columns.allSatisfy(\.cells.isEmpty)
            && !table.info.columns.contains(where: { $0.kind == .calculated }),
            let pasted = PastedColumns.table(text),
            pasted.columns.count > 1 || table.typed.columns.count == 1
        {
            change(id, to: named(TypedTable(columns: pasted.columns)), step: "Paste")
            return say(pasted.rowsLeftOut, in: id)
        }
        var pasted = PastedColumns.cells(text)
        guard !pasted.columns.isEmpty else { return }
        let top = max(0, cells.rows.lowerBound)
        if top == 0, let column = PastedColumns.table(text), column.columns.count == 1 {
            pasted = column
        }
        var typed = table.typed
        var chosen = ChosenCells(id, cells.columns.lowerBound, top)
        if pasted.columns.count == 1 && pasted.columns[0].cells.count == 1 && !cells.isOne {
            // One value goes into all the chosen cells.
            let value = pasted.columns[0].cells[0]
            let columns = cells.columns.filter(table.takesCells)
            guard let first = columns.first else { return refuseTyping(id, cells.column) }
            if first == 0 { typed = withoutSteps(table) }
            for column in columns {
                for row in top...max(top, cells.rows.upperBound) {
                    typed.columns[column].set(value, at: row)
                }
            }
            chosen = cells
        } else {
            var column = cells.columns.lowerBound
            var last = column
            for new in pasted.columns {
                while column < typed.columns.count && column < table.info.columns.count
                    && !table.takesCells(column)
                {
                    column += 1
                }
                if column == 0 { typed = withoutSteps(table) }
                if column == typed.columns.count {
                    guard column < TypedTable.maxColumns else { break }
                    typed.columns.append(TypedTable.Column())
                }
                for (row, cell) in new.cells.enumerated() where top + row < TypedTable.maxRows {
                    typed.columns[column].set(cell, at: top + row)
                }
                if top == 0 && !new.heading.isEmpty { typed.columns[column].heading = new.heading }
                last = column
                column += 1
            }
            let count = pasted.columns.map(\.cells.count).max() ?? 0
            (chosen.toColumn, chosen.toRow) = (last, min(top + count, TypedTable.maxRows) - 1)
        }
        if chosen.rows.upperBound >= TypedTable.shortRows { typed.showsAll = true }
        change(id, to: named(typed), step: "Paste")
        chosenCells = chosen
        keepChosenCells()
        let count = pasted.columns.map(\.cells.count).max() ?? 0
        say(pasted.rowsLeftOut + max(0, top + count - TypedTable.maxRows), in: id)
    }

    /// Some rows had no room.
    private func say(_ rowsLeftOut: Int, in id: Int) {
        guard rowsLeftOut > 0 else { return }
        tableNote = TableNote(
            table: id,
            text: "\(rowsLeftOut) rows are left out: a table has at most \(TypedTable.maxRows).")
    }
}
