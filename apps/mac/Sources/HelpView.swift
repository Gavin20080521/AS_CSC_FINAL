// The window "What You Can Write": topics on the left; on the right the examples of one, each as it
// is typed, as Calc shows it, and its result. What the topics have is in Help.swift.
import AppKit
import SwiftUI

struct HelpView: View {
    @ObservedObject var help: HelpState
    var dark: Bool?  // for pictures; nil follows the system
    /// "Open as Sheet"
    let open: (SavedSheet) -> Void
    @Environment(\.colorScheme) private var colorScheme

    var body: some View {
        let theme = Theme(dark: dark ?? (colorScheme == .dark))
        let topics = help.found
        NavigationSplitView {
            List(topics, selection: $help.topic) { Text($0.title) }
                .navigationSplitViewColumnWidth(min: 170, ideal: 190, max: 260)
        } detail: {
            GeometryReader { geometry in
                if topics.isEmpty {
                    Text("Nothing here has “\(help.search)”")
                        .foregroundStyle(theme.quiet)
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                } else if help.isSearching {
                    page(topics, geometry.size.width, theme)
                } else {
                    let topic = topics.first { $0.title == help.topic } ?? topics[0]
                    page([topic], geometry.size.width, theme).id(topic.title)
                }
            }
            .background(theme.sheet)
        }
        .searchable(text: $help.search, placement: .toolbar)
        .navigationTitle("What You Can Write")
    }

    /// One topic, or what was found in several: then a click on the left goes to its part.
    private func page(_ topics: [HelpTopic], _ width: CGFloat, _ theme: Theme) -> some View {
        ScrollViewReader { place in
            ScrollView {
                VStack(alignment: .leading, spacing: 0) {
                    ForEach(topics) { part($0, width, theme).id($0.id) }
                }
                .padding(.bottom, 20)
            }
            .onChange(of: help.topic) { place.scrollTo(help.topic ?? "", anchor: .top) }
        }
    }

    private func part(_ topic: HelpTopic, _ width: CGFloat, _ theme: Theme) -> some View {
        VStack(alignment: .leading, spacing: 0) {
            HStack {
                Text(topic.title).font(.system(size: 20, weight: .bold)).foregroundStyle(theme.ink)
                Spacer()
                if !topic.examples.isEmpty && !help.isSearching {
                    Button("Open as Sheet") { open(topic.saved) }
                        .help("A new sheet with these lines, to change them")
                }
            }
            .padding(.horizontal, HelpView.margin).padding(.top, 18).padding(.bottom, 12)
            ForEach(help.examples(of: topic), id: \.self) { i in
                ExampleRow(
                    example: topic.examples[i], sheet: help.sheet(of: topic), number: i,
                    width: width - 2 * HelpView.margin, theme: theme)
            }
            ForEach(help.groups(of: topic), id: \.title) { KeyGroup(group: $0, theme: theme) }
        }
    }

    static let margin: CGFloat = 24
}

/// How a line is typed and what it is; the line itself; its result, beside it if there is room.
private struct ExampleRow: View {
    let example: HelpTopic.Example
    let sheet: Sheet
    let number: Int
    let width: CGFloat
    let theme: Theme
    private static let gap: CGFloat = 20
    private static let formulaSize: CGFloat = 18

    var body: some View {
        let left = min(270, width * 0.42)
        let room = width - left - ExampleRow.gap
        HStack(alignment: .firstTextBaseline, spacing: ExampleRow.gap) {
            VStack(alignment: .leading, spacing: 4) {
                if example.table == nil {
                    Text(example.typed).font(.system(size: 13, design: .monospaced))
                        .foregroundStyle(theme.ink).textSelection(.enabled)
                }
                Text(example.words).font(.system(size: 12)).foregroundStyle(theme.quiet)
                    .fixedSize(horizontal: false, vertical: true)
            }
            .frame(width: left, alignment: .leading)
            if let table = sheet.tables.first(where: { $0.line == number }),
                let typed = example.table
            {
                TableSample(table: table, typed: typed, theme: theme)
            } else {
                line(in: room)
            }
        }
        .frame(width: width, alignment: .leading)
        .padding(.vertical, 12).padding(.horizontal, HelpView.margin)
        .overlay(alignment: .top) {
            theme.rule.frame(height: 1).padding(.horizontal, HelpView.margin)
        }
    }

    @ViewBuilder private func line(in room: CGFloat) -> some View {
        let info = sheet.lines[number]
        let formula = FormulaLayout.box(
            info.typed, size: ExampleRow.formulaSize, style: FormulaStyle(theme))
        let shown = ShownResult.all(of: info, theme, size: ExampleRow.formulaSize)
        let widest = shown.map(\.box.width).max() ?? 0
        if formula.width + widest + 4 + ExampleRow.gap <= room {
            HStack(alignment: .firstTextBaseline, spacing: 0) {
                BoxView(box: formula, label: example.typed)
                Spacer(minLength: ExampleRow.gap)
                result(info, shown, room)
            }
            .frame(width: room)
        } else {
            VStack(alignment: .trailing, spacing: 6) {
                BoxView(box: formula, maxWidth: room, label: example.typed)
                    .frame(width: room, alignment: .leading)
                result(info, shown, room)
            }
        }
    }

    @ViewBuilder private func result(_ info: LineInfo, _ shown: [ShownResult], _ room: CGFloat)
        -> some View
    {
        if let statistics = info.statistics {
            Grid(alignment: .trailing, horizontalSpacing: 10, verticalSpacing: 2) {
                ForEach(statistics.rows.indices, id: \.self) { k in
                    let one = statistics.rows[k]
                    GridRow {
                        Text(one.label.isEmpty ? one.sign : one.label).foregroundStyle(theme.quiet)
                        Text(one.text).foregroundStyle(theme.ink)
                    }
                }
            }
            .font(.system(size: 12))
        } else if shown.isEmpty && info.isDrawn {
            Text("on the graph").font(.system(size: 12)).foregroundStyle(theme.quiet)
        } else {
            VStack(alignment: .trailing, spacing: 5) {
                ForEach(shown.indices, id: \.self) { k in
                    BoxView(box: shown[k].box, maxWidth: room, label: shown[k].text)
                }
            }
        }
    }
}

/// A small table as the sheet has it, without anything to click
private struct TableSample: View {
    let table: TableInfo
    let typed: TypedTable
    let theme: Theme

    var body: some View {
        Grid(horizontalSpacing: 0, verticalSpacing: 0) {
            GridRow {
                ForEach(table.columns.indices, id: \.self) { c in
                    HStack(alignment: .firstTextBaseline, spacing: 4) {
                        BoxView(
                            box: FormulaLayout.box(
                                table.columns[c].formula, size: 15, color: theme.inkCG))
                        Text(table.columns[c].note).font(.system(size: 11))
                            .foregroundStyle(theme.quiet)
                    }
                    .frame(width: 84, height: 24)
                    .background(theme.chosen)
                    .border(theme.rule, width: 0.5)
                }
            }
            ForEach(0..<table.rows, id: \.self) { r in
                GridRow {
                    ForEach(table.columns.indices, id: \.self) { c in
                        Text(typed.columns[c].cell(r)).font(.system(size: 12).monospacedDigit())
                            .foregroundStyle(theme.ink)
                            .frame(width: 84, height: 20)
                            .border(theme.rule, width: 0.5)
                    }
                }
            }
        }
        .accessibilityHidden(true)
    }
}

/// Keys or functions, and what each one is
private struct KeyGroup: View {
    let group: HelpTopic.Group
    let theme: Theme

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            Text(group.title).font(.system(size: 13, weight: .semibold))
                .foregroundStyle(theme.ink).padding(.top, 10).padding(.bottom, 6)
            ForEach(group.keys.indices, id: \.self) { i in
                HStack(alignment: .firstTextBaseline, spacing: 16) {
                    Text(group.keys[i].keys).font(.system(size: 13)).foregroundStyle(theme.ink)
                        .textSelection(.enabled)
                        .frame(width: 130, alignment: .leading)
                    Text(group.keys[i].words).font(.system(size: 12.5))
                        .foregroundStyle(theme.quiet)
                        .fixedSize(horizontal: false, vertical: true)
                }
                .padding(.vertical, 5)
                .frame(maxWidth: .infinity, alignment: .leading)
                .overlay(alignment: .top) { theme.rule.frame(height: 1) }
            }
        }
        .padding(.horizontal, HelpView.margin).padding(.bottom, 10)
    }
}
