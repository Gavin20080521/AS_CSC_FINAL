// How statistics look on the sheet (docs/07-mac-app.md, section 3, step 23): the numbers under
// stats(v) with their buttons, the button under a table and that at the end of a line with a list,
// and the count, the sum and the mean of some chosen cells. What the buttons do is in
// Statistics.swift.
import AppKit
import SwiftUI

/// Under stats(v): its numbers in two columns, and the buttons for a picture of them.
struct StatisticsNote: View {
    let model: SheetModel  // only for what a click does
    let id: Int  // of the line
    let statistics: StatisticsInfo
    let theme: Theme

    var body: some View {
        VStack(alignment: .leading, spacing: 9) {
            // One column below the other in a narrow window
            ViewThatFits(in: .horizontal) {
                HStack(alignment: .top, spacing: 13) {
                    column(first, least: 208)
                    theme.rule.frame(width: 1, height: height(of: first))
                    column(second, least: 112)
                }
                HStack(alignment: .top, spacing: 9) {
                    column(first)
                    theme.rule.frame(width: 1, height: height(of: first))
                    column(second)
                }
                column(first + second)
            }
            HStack(spacing: 6) {
                Chip(
                    title: "Histogram", help: "Draw bars: how many of the numbers are where",
                    theme: theme
                ) { model.addHistogram(of: id) }
                Chip(
                    title: "Box Plot",
                    help: "Draw the smallest number, the quartiles and the largest one",
                    theme: theme
                ) { model.addBoxPlot(of: id) }
            }
        }
        .padding(.top, 2)
    }

    private static let rowHeight: CGFloat = 22
    private var first: [Statistic] { Array(statistics.rows.prefix(statistics.firstCount)) }
    private var second: [Statistic] { Array(statistics.rows.dropFirst(statistics.firstCount)) }
    private func height(of rows: [Statistic]) -> CGFloat {
        CGFloat(rows.count) * StatisticsNote.rowHeight
    }

    /// As wide as its widest row, or `least`.
    private func column(_ rows: [Statistic], least: CGFloat = 0) -> some View {
        let hasSigns = rows.contains { !$0.sign.isEmpty }
        return VStack(spacing: 0) {
            Color.clear.frame(width: least, height: 0)
            ForEach(rows.indices, id: \.self) { row(rows[$0], hasSigns: hasSigns) }
        }
        .fixedSize(horizontal: true, vertical: false)
    }

    /// "x̄ mean 72.91666667". A right click copies the number.
    private func row(_ one: Statistic, hasSigns: Bool) -> some View {
        HStack(alignment: .firstTextBaseline, spacing: 0) {
            if hasSigns {
                BoxView(box: FormulaLayout.statisticSign(one.sign, size: 15, color: theme.inkCG))
                    .frame(width: 27, alignment: .leading)
            }
            Text(one.label).font(.system(size: 12)).foregroundStyle(theme.quiet)
            Spacer(minLength: 10)
            Text(one.text).font(.system(size: 13).monospacedDigit()).foregroundStyle(theme.ink)
        }
        .frame(maxWidth: .infinity)
        .frame(height: StatisticsNote.rowHeight)
        .contentShape(Rectangle())
        .contextMenu {
            if !one.copy.isEmpty { Button("Copy \(one.copy)") { model.copy(one.copy) } }
        }
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("\(one.label.isEmpty ? one.sign : one.label) \(one.text)")
    }
}

/// Under a table with numbers.
struct StatisticsButton: View {
    struct Content: Equatable {
        var name: Formula?  // of the column, if there are others to choose
    }
    let model: SheetModel  // only for what a click does
    let id: Int  // of the table
    let content: Content
    let theme: Theme

    var body: some View {
        Chip(help: "Add the mean, the standard deviation, the quartiles…", theme: theme) {
            model.addStatistics(ofTable: id)
        } label: {
            ChipTitle(text: "Statistics", joined: "of", name: content.name, theme: theme)
        }
    }
}

/// "Fit a Line", or "Fit a Line to v" where there is also w.
struct ChipTitle: View {
    let text: String
    let joined: String  // "to"
    let name: Formula?
    let theme: Theme

    var body: some View {
        HStack(alignment: .firstTextBaseline, spacing: 4) {
            Text(name == nil ? text : "\(text) \(joined)")
            if let name {
                BoxView(box: FormulaLayout.box(name, size: 13.5, color: theme.inkCG), maxWidth: 90)
            }
        }
    }
}

/// At the right end of a line with a list: the button for its statistics.
struct ListButton: View {
    let model: SheetModel  // only for what a click does
    let id: Int
    let chosen: Bool
    let theme: Theme

    var body: some View {
        ButtonBox(theme: theme) {
            SignButton(
                name: "Add Statistics",
                help: "Add the mean, the standard deviation, the quartiles… below", chosen: chosen,
                theme: theme
            ) {
                model.addStatistics(of: id)
            } sign: {
                BoxView(box: FormulaLayout.statisticSign("x\u{0304}", size: 17, color: $0))
            }
        }
    }
}

/// Under a table while several cells are chosen: "count 6  sum 124.9  mean 20.81666667". A right
/// click copies one of them.
struct CellsSummary: View {
    let model: SheetModel  // only for what a click does
    let rows: [Statistic]
    let theme: Theme

    var body: some View {
        ViewThatFits(in: .horizontal) {
            HStack(alignment: .firstTextBaseline, spacing: 16) { all }
            VStack(alignment: .leading, spacing: 3) { all }
        }
    }

    private var all: some View {
        ForEach(rows.indices, id: \.self) { i in
            HStack(alignment: .firstTextBaseline, spacing: 5) {
                Text(rows[i].label).font(.system(size: 12)).foregroundStyle(theme.quiet)
                Text(rows[i].text).font(.system(size: 13).monospacedDigit())
                    .foregroundStyle(theme.ink)
            }
            .fixedSize()
            .contentShape(Rectangle())
            .contextMenu { Button("Copy \(rows[i].copy)") { model.copy(rows[i].copy) } }
            .accessibilityElement(children: .combine)
        }
    }
}
