// A table between the lines: its cells (TableGrid), and around them the +, where x begins and ends,
// and what there is to say about the chosen cell (docs/07-mac-app.md, section 3, step 22).
import AppKit
import SwiftUI

struct TableView: View, Equatable {
    /// All that the table shows: as in RowView, what is not in here must not be used by `body`.
    struct Row: Equatable, Identifiable {
        var id: Int  // of its entry
        var table: TypedTable
        var info: TableInfo
        var place: Int  // among the tables of the sheet
        var version: Int  // of the sheet: the values can change when nothing else does
        var theme: Theme
        var width: CGFloat
        var cells: ChosenCells?
        var note: String?
        var typedHeading: Int?  // the column
        var dragging = false  // a slider
        var request: SheetModel.FocusRequest?
        var dots: [ColumnDot?] = []  // one for each column
        var fits: FitButtons.Content?  // if there are points that a formula can be fitted to
        var statistics: StatisticsButton.Content?  // if there are numbers
        var copied = false  // less than a second ago
    }
    let model: SheetModel  // only for what a click does, and for the values of this version
    let row: Row
    @LocalState private var hovering = false
    /// How much room the numbers needed: it does not get less while a slider is dragged.
    @LocalState private var memory = Memory()

    private final class Memory { var extents: [TableLayout.Extent]? }

    nonisolated static func == (a: TableView, b: TableView) -> Bool { a.row == b.row }
    private var theme: Theme { row.theme }
    private var info: TableInfo { row.info }

    static let addColumn: CGFloat = 28

    var body: some View {
        let room = row.width - RowView.dotColumn - RowEnd.width
        let layout = layout(in: room - TableView.addColumn)
        HStack(alignment: .top, spacing: 0) {
            VStack(alignment: .leading, spacing: 8) {
                HStack(alignment: .top, spacing: 0) {
                    GridField(
                        model: model, id: row.id, content: content(layout), request: row.request)
                    sideButtons
                }
                if row.table.isLong(info.rows) { rowsButton }
                if let steps = row.table.steps { stepsRow(steps) }
                buttons
                words(room)
            }
            .frame(width: room, alignment: .leading)
            end.frame(width: RowEnd.width, height: TableLayout.headHeight)
        }
        .padding(.leading, RowView.dotColumn)
        .padding(.vertical, 11)
        .frame(width: row.width, alignment: .leading)
        .background(theme.sheet)
        .overlay(alignment: .bottom) { theme.rule.frame(height: 1) }
        .contentShape(Rectangle())
        .onHover { hovering = $0 }
    }

    private func layout(in room: CGFloat) -> TableLayout {
        let layout = TableLayout(
            info, in: model.sheet, place: row.place, rows: row.table.shownRows(of: info.rows),
            dots: row.dots, room: room, theme: theme,
            atLeast: row.dragging ? memory.extents : nil)
        memory.extents = layout.extents
        return layout
    }

    private func content(_ layout: TableLayout) -> TableGrid.Content {
        var next = ""
        if row.table.steps == nil, row.cells?.row == info.rows {
            let text = model.sheet.nextRow(row.place)
            next = TypedNumber(text, degrees: false)?.label ?? text
        }
        return TableGrid.Content(
            sheet: model.sheet, place: row.place, info: info, layout: layout, theme: theme,
            cells: row.cells, nextX: next)
    }

    /// At the right of the headings: + for one more column. If all rows of a long table are shown,
    /// the way back is here too, not only at its end.
    private var sideButtons: some View {
        VStack(spacing: 0) {
            SideButton(
                symbol: "plus", help: "Add a column: numbers, or a formula", theme: theme
            ) { model.addColumn(row.id) }
            .frame(height: TableLayout.headHeight)
            if row.table.showsAll && row.table.isLong(info.rows) {
                SideButton(
                    symbol: "chevron.up", help: "Show only the first \(TypedTable.firstRows) rows",
                    theme: theme
                ) { model.showAllRows(row.id, false) }
            }
        }
        .frame(width: TableView.addColumn)
    }

    private var rowsButton: some View {
        let all = row.table.showsAll
        return Chip(
            title: all ? "Show Only \(TypedTable.firstRows) Rows" : "Show All \(info.rows) Rows",
            help: all ? "The other rows still count" : "The rows that are not shown count too",
            theme: theme
        ) { model.showAllRows(row.id, !all) }
    }

    /// What can be found out about the numbers
    @ViewBuilder private var buttons: some View {
        if row.fits != nil || row.statistics != nil {
            ViewThatFits(in: .horizontal) {
                HStack(spacing: 6) { eachButton }
                VStack(alignment: .leading, spacing: 6) { eachButton }
            }
        }
    }

    @ViewBuilder private var eachButton: some View {
        if let fits = row.fits {
            FitButtons(model: model, id: row.id, content: fits, theme: theme)
        }
        if let statistics = row.statistics {
            StatisticsButton(model: model, id: row.id, content: statistics, theme: theme)
        }
    }

    // MARK: From … to … step …

    private func stepsRow(_ steps: TypedTable.Steps) -> some View {
        let name = info.columns.first?.name ?? "x"
        return HStack(spacing: 5) {
            label("\(name) from")
            field(.from, steps.from, "First \(name)", help: "Where \(name) begins")
            label("to")
            field(.to, steps.to, "Last \(name)", help: "Where \(name) ends")
            label("step")
            field(.step, steps.step, "Step of \(name)", help: "How far the values are apart")
        }
    }

    private func label(_ text: String) -> some View {
        Text(text).font(.system(size: 12)).foregroundStyle(theme.quiet)
    }

    private func field(
        _ part: SheetModel.StepsPart, _ text: String, _ name: String, help: String
    ) -> some View {
        NumberField(
            shown: .typed(text), name: name, help: help, group: row.id, order: part.rawValue,
            framed: true, theme: theme,
            began: { model.select(row.id) },
            accept: { model.setSteps(part, of: row.id, to: $0) },
            done: { model.requestFocus(row.id, caret: .start) })
    }

    // MARK: What there is to say

    /// Under the table: what a heading can be while one is typed; the whole result of the chosen
    /// cell, or why it has none; the sum and the mean of several; and why a column cannot be
    /// calculated.
    @ViewBuilder private func words(_ room: CGFloat) -> some View {
        let detail = detail
        let calculates = info.columns.contains { $0.kind == .calculated }
        VStack(alignment: .leading, spacing: 6) {
            if row.typedHeading != nil {
                message("A name, or a formula such as f'(x), v^2 or p = 1/u", theme.quiet)
            } else if let note = row.note {
                message(note, theme.quiet)
            } else if !summary.isEmpty {
                CellsSummary(model: model, rows: summary, theme: theme)
            } else if let formula = detail.formula {
                BoxView(
                    box: FormulaLayout.box(formula, size: 16, color: theme.inkCG), maxWidth: room,
                    label: detail.text
                )
                .contextMenu {
                    ForEach(detail.copies, id: \.self) { text in
                        Button("Copy \(text)") { model.copy(text) }
                    }
                }
            } else if !detail.problem.isEmpty {
                HStack(spacing: 8) {
                    message(detail.problem, theme.bad)
                    if !detail.instead.isEmpty, let cells = row.cells {
                        Chip(
                            title: "Write \(detail.instead)", help: "Put that into the cell",
                            theme: theme
                        ) { model.setCell(row.id, cells.column, cells.row, to: detail.instead) }
                    }
                }
            }
            ForEach(problems, id: \.text) { problem in
                message(problem.text, theme.bad)
                if !problem.missing.isEmpty { sliders(problem.missing) }
            }
        }
        // Its room is always there where cells have something to say, so that nothing moves when
        // one is chosen.
        .frame(minHeight: calculates ? 24 : nil, alignment: .topLeading)
    }

    private var detail: CellDetail {
        guard let cells = row.cells, cells.isOne, cells.row >= 0 else { return CellDetail() }
        return model.sheet.detail(row.place, cells.column, cells.row)
    }

    /// Of the chosen cells, if there are several with numbers
    private var summary: [Statistic] {
        guard let cells = row.cells, !cells.isOne else { return [] }
        let rows = model.sheet.summary(row.place, columns: cells.columns, rows: cells.rows)
        return (rows.first?.copy).flatMap { Double($0) } ?? 0 > 1 ? rows : []
    }

    private struct Problem {
        var text: String
        var missing: [String]
    }

    /// Why columns have no values. The same reason only once.
    private var problems: [Problem] {
        var all: [Problem] = []
        for column in info.columns where !column.problem.isEmpty {
            if !all.contains(where: { $0.text == column.problem }) {
                all.append(Problem(text: column.problem, missing: column.missing))
            }
        }
        return all
    }

    private func message(_ text: String, _ color: Color) -> some View {
        Text(text).font(.system(size: 12)).foregroundStyle(color)
            .fixedSize(horizontal: false, vertical: true)
    }

    private func sliders(_ names: [String]) -> some View {
        HStack(spacing: 6) {
            Text("Add a slider:").font(.system(size: 11.5)).foregroundStyle(theme.quiet)
            ForEach(names.prefix(6), id: \.self) { name in
                Chip(title: name, help: "Add the line \(name) = 1", theme: theme) {
                    model.define([name], before: row.id)
                }
            }
        }
    }

    private var end: some View {
        let shown = hovering || row.cells != nil || row.copied
        return RowEnd(
            copied: row.copied, theme: theme, copyHelp: "Copy the table",
            deleteHelp: "Delete this table"
        ) {
            model.copyTableMenu(of: row.id)
        } delete: {
            model.removeTable(row.id)
        }
        .opacity(shown ? 1 : 0)
        .allowsHitTesting(shown)
    }
}

/// A small sign beside a table that does something when it is clicked.
private struct SideButton: View {
    let symbol: String
    let help: String
    let theme: Theme
    var size: CGFloat = 12
    let action: () -> Void
    @LocalState private var hovering = false

    var body: some View {
        Button(action: action) {
            Image(systemName: symbol)
                .font(.system(size: size, weight: .semibold))
                .foregroundStyle(hovering ? theme.ink : theme.quiet)
                .frame(width: 26, height: 26)
                .background(
                    RoundedRectangle(cornerRadius: 6).fill(hovering ? theme.minorGrid : .clear)
                )
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .onHover { hovering = $0 }
        .help(help)
        .accessibilityLabel(help)
    }
}
