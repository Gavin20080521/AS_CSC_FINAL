// How random variables look on the sheet (docs/07-mac-app.md, section 3, step 23): the button
// Distribution with its list, the two buttons at the right end of X ~ N(100, 15), and what is under
// such a line in gray. What the buttons do is in DistributionModel.swift.
import AppKit
import SwiftUI

/// "Distribution" above the sheet. A click opens the list, and another one closes it.
struct DistributionButton: View {
    let model: SheetModel  // only for what a click does
    let isOpen: Bool
    let hasWord: Bool
    let theme: Theme

    var body: some View {
        TopButton(
            title: "Distribution", hasWord: hasWord, isLit: isOpen, theme: theme,
            help: "Probabilities: a bell curve, successes in n tries…"
        ) {
            model.showDistributions()
        } sign: {
            BellShape().stroke(
                style: StrokeStyle(lineWidth: 1.15, lineCap: .round, lineJoin: .round)
            )
            .frame(width: 15, height: 14)
        }
        .anchorPreference(key: OpenListPlace.self, value: .bounds) { isOpen ? $0 : nil }
    }

    private struct BellShape: Shape {
        func path(in rect: CGRect) -> Path {
            var path = Path()
            path.addLines(
                (0...30).map { k in
                    let part = Double(k) / 30
                    let u = part * 5.2 - 2.6
                    return CGPoint(
                        x: rect.minX + 0.7 + part * (rect.width - 1.4),
                        y: rect.maxY - 2 - exp(-u * u / 1.5) * (rect.height - 4.2))
                })
            return path
        }
    }
}

/// The distributions with what they are for. The graph shows the one that the pointer was on last.
struct DistributionListView: View {
    let model: SheetModel  // only for what the pointer does
    let list: DistributionList
    let theme: Theme

    var body: some View {
        VStack(spacing: 0) {
            ForEach(DistributionName.all.indices, id: \.self) { row($0) }
        }
        .padding(.vertical, 6)
        .frame(width: 306)
        .fixedSize()
        .modifier(ListCard(theme: theme))
    }

    private func row(_ i: Int) -> some View {
        let name = DistributionName.all[i]
        return Button {
            if !isSecondClick() { model.addDistribution(name.kind) }
        } label: {
            HStack(spacing: 0) {
                VStack(alignment: .leading, spacing: 1) {
                    Text(name.title).font(.system(size: 13)).foregroundStyle(theme.ink)
                    Text(name.about).font(.system(size: 11)).foregroundStyle(theme.quiet)
                }
                Spacer(minLength: 12)
                BoxView(box: FormulaLayout.box(name.formula, size: 16, color: theme.inkCG))
                    .frame(width: 104, alignment: .leading)
            }
            .padding(.horizontal, 14)
            .frame(height: 42)
            .background { ChosenRow(isChosen: list.selection == i, theme: theme) }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .onHover { if $0 { model.selectDistribution(i) } }
        .accessibilityLabel("\(name.title), \(name.about)")
    }
}

/// At the right end of X ~ N(100, 15): P( ) adds a probability below, and the table those of many x,
/// as ⌘I and ⌘T do.
struct DistributionButtons: View {
    let model: SheetModel  // only for what a click does
    let id: Int
    let chosen: Bool
    let theme: Theme

    static let probabilityWidth: CGFloat = 41
    static let width = probabilityWidth + SignButtonSize.width + 1

    var body: some View {
        ButtonBox(theme: theme) {
            SignButton(
                name: "Add Probability", help: "Add a probability below (⌘I)", chosen: chosen,
                theme: theme, width: DistributionButtons.probabilityWidth
            ) {
                model.addProbability(of: id)
            } sign: {
                BoxView(
                    box: FormulaLayout.probabilitySign(
                        size: 15, color: $0, emptyBox: theme.emptyBoxCG))
            }
            theme.majorGrid.frame(width: 1)
            TableSignButton(
                help: "Add a table of probabilities below (⌘T)", chosen: chosen, theme: theme
            ) { model.addValues(of: id) }
        }
    }
}

/// Under a line in gray: "mean 100, standard deviation 15", with a button that writes the line in
/// another way; and "Find on Graph", if the graph is somewhere else.
struct NoteRow: View {
    let model: SheetModel  // only for what a click does
    let id: Int
    let note: LineNote?
    let isLost: Bool
    let theme: Theme

    var body: some View {
        if let note, !note.message.isEmpty {
            RowView.beside(
                Text(note.message).font(.system(size: 12)).foregroundStyle(theme.quiet)
                    .fixedSize(horizontal: false, vertical: true)
            ) { buttons }
        } else {
            buttons
        }
    }

    private var buttons: some View {
        HStack(spacing: 6) {
            if let note, !note.button.isEmpty {
                Chip(title: note.button, help: "Change this line to \(note.written)", theme: theme)
                {
                    model.writeNote(id)
                }
            }
            if isLost {
                Chip(
                    title: "Find on Graph", help: "Move the graph to where this is", theme: theme
                ) { model.findOnGraph(id) }
            }
        }
    }
}
