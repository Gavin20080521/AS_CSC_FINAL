// Fitting formulas to the columns of a table (docs/07-mac-app.md, section 3, step 22), as an
// extension of SheetModel: the buttons under a table, with the list of formulas to choose from, and
// those under a line that fits one. Which formulas there are, and how well each of them fits, is
// worked out in libs/sheet. How it looks is in FitView.swift.
import AppKit

/// "Fit a Curve": the formulas to choose from for a column, with the letters of its table.
struct FormulaList {
    let table: Int  // the id of its entry
    let column: Int
    let texts: [String]  // "v = m t + b"
    let color: Int  // that the curve of the one that is taken will have
    fileprivate let first: Int  // the line of the first one in `sheet`
    /// The sheet as it would be with all of them below the table; nil while it is calculated.
    fileprivate(set) var sheet: Sheet?
    fileprivate(set) var isSlow = false  // that takes longer than a moment
    /// The one whose curve is on the graph, before there is a line for it.
    fileprivate(set) var selection: Int?

    func line(_ i: Int) -> LineInfo? { sheet?.lines[safe: first + i] }

    /// Why one is no formula for these points: "needs t > 0". Nil if it can be taken.
    func reason(_ i: Int) -> String? {
        guard let line = line(i), let fit = line.fit else { return "—" }
        return fit.unsuitable.isEmpty ? (line.hasCurve ? nil : "—") : fit.unsuitable
    }

    /// The next one below or above that can be taken.
    fileprivate mutating func move(_ step: Int) {
        var next = (selection ?? (step > 0 ? -1 : texts.count)) + step
        while texts.indices.contains(next) && reason(next) != nil { next += step }
        if texts.indices.contains(next) { selection = next }
    }

    /// What the graph shows of it. No line has this id.
    static let previewID = -1
    @MainActor func preview(plane: Plane, size: CGSize) -> CurveCache.Curve? {
        guard let sheet, let selection else { return nil }
        let line = first + selection
        return CurveCache.Curve(
            id: FormulaList.previewID, line: line, color: color,
            pieces: CurveCache.pieces(of: line, in: sheet, plane: plane, size: size))
    }
}

/// Works something out on another thread, so that the window stays awake meanwhile. That thread
/// gets as much room for functions that call each other as the main thread has: lines can need each
/// other one after the other, and the C++ counts on it.
private func inBackground<Result>(
    _ work: @escaping () -> Result, then: @escaping @MainActor (Result) -> Void
) {
    let thread = Thread {
        let result = work()
        onMain { then(result) }
    }
    thread.stackSize = 8 << 20
    thread.qualityOfService = .userInitiated
    thread.start()
}

extension SheetModel {
    // MARK: Under a table

    /// The columns that a formula can be fitted to: those with points of their own. A column such
    /// as f(x) has its curve already, and what a fit leaves over is no data.
    func fittedColumns(_ table: TableState) -> [Int] {
        let residuals = lines.compactMap { $0.fit?.table == table.place ? $0.fit?.residuals : nil }
            .map(SheetModel.compact)
        return table.info.columns.indices.dropFirst().filter { c in
            let column = table.info.columns[c]
            return column.plotted && column.kind != .words && sheet.hasPoints(table.place, c)
                && !residuals.contains(SheetModel.compact(table.typed.columns[c].heading))
        }
    }

    /// The one that the buttons under a table work on: the chosen one, or else the first.
    func fittedColumn(_ table: TableState) -> Int? {
        let columns = fittedColumns(table)
        if let cells = chosenCells, entries[table.line].id == cells.table,
            columns.contains(cells.column)
        {
            return cells.column
        }
        return columns.first
    }

    /// "Fit a Line": a line below the table, such as v = m t + b.
    func fitLine(_ id: Int) {
        openCell?.take()  // the last number may still be in its field
        guard let table = table(id), let column = fittedColumn(table),
            let text = sheet.fitTexts(table.place, column).first
        else { return NSSound.beep() }
        closeFormulas()
        var typed = typed
        typed.insert([text], below: table.line)
        let fit = Sheet(typed).lines[safe: table.line + 1]?.fit
        add(text, below: table.line, step: "Fit a Line", fit: fit)
    }

    /// "Fit a Curve": opens the list of formulas under a table, or closes it.
    func showFormulas(_ id: Int) {
        if formulas?.table == id { return closeFormulas() }
        openCell?.take()
        guard let table = table(id), let column = fittedColumn(table) else {
            return NSSound.beep()
        }
        stopPlaying()  // each move of a slider would close the list
        var typed = typed
        let texts = sheet.fitTexts(table.place, column)
        typed.insert(texts, below: table.line)
        formulas = FormulaList(
            table: id, column: column, texts: texts, color: nextColor, first: table.line + 1)
        let version = version
        let isThere = { [weak self] in self?.version == version && self?.formulas?.table == id }
        // 30 ms for 50 rows, but more than half a second for 10000
        inBackground {
            Sheet(typed)
        } then: { [weak self] sheet in
            if isThere() { self?.formulas?.sheet = sheet }
        }
        onMain(after: 0.2) { [weak self] in
            if isThere() && self?.formulas?.sheet == nil { self?.formulas?.isSlow = true }
        }
    }

    func closeFormulas() { if formulas != nil { formulas = nil } }

    /// The pointer is on a formula of the list: the graph shows its curve.
    func selectFormula(_ i: Int) {
        guard let list = formulas, list.selection != i, list.reason(i) == nil else { return }
        formulas?.selection = i
    }

    /// A formula of the list becomes a line below the table.
    func takeFormula(_ i: Int) {
        guard let list = formulas, list.reason(i) == nil, let table = table(list.table) else {
            return
        }
        closeFormulas()
        add(list.texts[i], below: table.line, step: "Fit a Curve", fit: list.line(i)?.fit)
    }

    /// A key while the list is open. False if it is none for a list, which is closed then.
    func pressInFormulas(_ key: NSEvent) -> Bool {
        guard let list = formulas else { return false }
        let up: UInt16 = 126
        let down: UInt16 = 125
        let taking: Set<UInt16> = [36, 76, 48]  // Return, Enter, Tab
        let escape: UInt16 = 53
        switch key.keyCode {
        case up: formulas?.move(-1)
        case down: formulas?.move(1)
        case _ where taking.contains(key.keyCode):
            if let selection = list.selection { takeFormula(selection) } else { closeFormulas() }
        case escape: closeFormulas()
        default:
            closeFormulas()
            return false
        }
        return true
    }

    // MARK: Under a line that fits a formula

    /// "Copy the Formula": with its numbers, "v = 0.3070909091 + 1.936848485t".
    func copyFormula(_ id: Int) {
        openCell?.take()
        guard let fit = index(of: id).flatMap({ lines[$0].fit }), !fit.copied.isEmpty else {
            return NSSound.beep()
        }
        copy(fit.copied)
    }

    /// "Fit y Itself" in the place of ln y, or the other way round.
    func fit(_ id: Int, itself: Bool) {
        openCell?.take()
        guard let i = index(of: id), entries[i].fitsItself != itself else { return }
        remember("Change Fit")
        entries[i].fitsItself = itself
        changed()
    }

    /// "Add Residuals": a column with what the formula of a line leaves over at each point. If the
    /// table has it already, the keyboard goes there.
    func addResiduals(_ id: Int) {
        openCell?.take()
        guard let i = index(of: id), let fit = lines[safe: i]?.fit, !fit.residuals.isEmpty,
            let line = sheet.tables[safe: fit.table]?.line,
            let columns = entries[safe: line]?.table?.columns
        else { return NSSound.beep() }
        let heading = SheetModel.compact(fit.residuals)
        let there = columns.firstIndex { SheetModel.compact($0.heading) == heading }
        if there == nil {
            guard columns.count < TypedTable.maxColumns else { return NSSound.beep() }
            remember("Add Residuals")
            entries[line].table?.columns.append(TypedTable.Column(heading: fit.residuals))
            changed()
        }
        let table = entries[line].id
        requestFocus(table, caret: .cells(ChosenCells(table, there ?? columns.count, 0)))
    }
}
