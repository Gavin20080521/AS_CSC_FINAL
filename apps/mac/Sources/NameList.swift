// The names offered while one types (docs/07-mac-app.md, section 3, step 21): under the letters
// "ra", the radius of another line. Which names there are, and what is typed for one, is decided in
// libs/sheet (completion.cpp). Here is what the keys do with the list, and how it looks.
import AppKit
import CalcSheetC
import SwiftUI

struct NameList: Equatable {
    struct Item: Equatable {
        var name: String  // "radius", "√"
        var detail: String  // "3.7", "x^2-2", "Square root"
        // Of a name of the sheet, what its line has before the =, and of a function behind it too
        var left: TypedRow?
        var right: TypedRow?
    }
    let line: Int  // the id of the line that they are offered in
    let items: [Item]
    let start: Int  // the place where the letters begin
    let caret: Int  // the place of the cursor, behind them
    private(set) var selection: Int?
    /// Where the letters begin in the view of the line, once it has said so.
    private(set) var x: CGFloat?
    private(set) var isAbove = false  // there is no room for the list under the line
    private var hasSide = false

    /// Nil if there are no names. `old` is the list before the last letter: this one stays on the
    /// same side of the line.
    init?(_ found: CalcCompletions, lines: [LineInfo], of editor: LineEditor, after old: NameList?)
    {
        guard found.count > 0 else { return nil }
        line = editor.id
        items = (0..<found.count).map { i in
            let name = found.names[i]
            var item = Item(name: String(cString: name.name), detail: String(cString: name.detail))
            if name.is_defined, let line = lines[safe: name.line] {
                let row = line.typed.items
                let equals = row.firstIndex { $0.kind == .relation } ?? row.count
                item.left = TypedRow(items: Array(row[..<equals]))
                if line.hasCurve { item.right = TypedRow(items: Array(row.dropFirst(equals + 1))) }
            }
            return item
        }
        start = found.start
        caret = editor.state.caret
        if let old, old.line == line, old.start == start {
            isAbove = old.isAbove
            hasSide = old.hasSide
        }
    }

    /// Only the view of the line knows where the letters are, and how much of the sheet can be seen
    /// below and above it.
    mutating func place(x: CGFloat, below: CGFloat, above: CGFloat) {
        self.x = x
        if !hasSide { isAbove = below < NameListView.height(items.count) && above > below }
        hasSide = true
    }

    enum Key { case up, down, tab, enter, escape }
    enum Action: Equatable {
        case none  // the key does what it does without a list
        case select
        case close
        case type(Int)  // the name with this index
    }

    /// Return takes a name only if one was chosen: else it is a new line, as always.
    mutating func press(_ key: Key) -> Action {
        switch key {
        case .down:
            selection = min((selection ?? -1) + 1, items.count - 1)
            return .select
        case .up:
            guard let chosen = selection else { return .none }
            selection = chosen > 0 ? chosen - 1 : nil
            return .select
        case .tab: return .type(selection ?? 0)
        case .enter: return selection.map(Action.type) ?? .none
        case .escape: return .close
        }
    }
}

struct NameListView: View {
    let names: NameList
    let theme: Theme
    let width: CGFloat  // that it can have at most
    let take: (Int) -> Void
    @LocalState private var hovered: Int?

    // In a row, the baseline is at the same height whatever is in it: this far below the top, and
    // above the bottom.
    private static let ascent: CGFloat = 19
    private static let descent: CGFloat = 11
    private static let rowHeight = ascent + descent
    private static let border: CGFloat = 4
    private static let padding: CGFloat = 8
    private static let gap: CGFloat = 16  // between a name and what is beside it
    /// How far the names are from the left edge of the list: they are under the letters.
    static let inset = border + padding

    static func height(_ count: Int) -> CGFloat { CGFloat(count) * rowHeight + 2 * border }

    var body: some View {
        let boxes = names.items.indices.map { nameBox($0) }
        let nameWidth = min(ceil(boxes.map(\.width).max() ?? 0) + 2, (width * 0.5).rounded())
        VStack(spacing: 0) {
            ForEach(names.items.indices, id: \.self) { i in row(i, boxes[i], nameWidth) }
        }
        .padding(NameListView.border)
        .frame(minWidth: 180)
        .fixedSize()
        .background {
            shape.fill(theme.sheet)
                .shadow(color: .black.opacity(theme.dark ? 0.55 : 0.18), radius: 9, y: 4)
        }
        .overlay { shape.stroke(theme.majorGrid) }
        // The lines under the list would show the pointer for text.
        .onContinuousHover { if case .active = $0 { NSCursor.arrow.set() } }
    }

    private var shape: RoundedRectangle { RoundedRectangle(cornerRadius: 9, style: .continuous) }

    private func row(_ i: Int, _ box: Box, _ nameWidth: CGFloat) -> some View {
        let item = names.items[i]
        let chosen = names.selection == i
        let rest = width - 2 * NameListView.inset - nameWidth - NameListView.gap - 30
        return Button {
            take(i)
        } label: {
            HStack(alignment: .firstTextBaseline, spacing: 0) {
                formula(box, maxWidth: nameWidth).frame(width: nameWidth, alignment: .leading)
                detail(item, chosen, maxWidth: max(40, rest))
                    .padding(.leading, NameListView.gap)
                Spacer(minLength: 14)
                Image(systemName: "arrow.right.to.line")  // the key that types it
                    .font(.system(size: 10, weight: .medium))
                    .foregroundStyle(chosen ? .white.opacity(0.85) : theme.quiet)
                    .opacity(i == names.selection ?? 0 ? 1 : 0)
            }
            .padding(.horizontal, NameListView.padding)
            .frame(height: NameListView.rowHeight, alignment: .top)
            .frame(maxWidth: .infinity)
            .background(
                chosen
                    ? Color(nsColor: .selectedContentBackgroundColor)
                    : hovered == i ? theme.chosen : .clear,
                in: RoundedRectangle(cornerRadius: 6, style: .continuous)
            )
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(item.detail.isEmpty ? item.name : "\(item.name), \(item.detail)")
        .onHover { hovered = $0 ? i : hovered == i ? nil : hovered }
    }

    private func nameBox(_ i: Int) -> Box {
        let item = names.items[i]
        let ink = names.selection == i ? .white : theme.inkCG
        if let left = item.left {
            return FormulaLayout.box(left, size: 17, style: FormulaStyle(ink: ink))
        }
        if item.name == "|x|" {
            let x = Formula(kind: .name, text: "x")
            return FormulaLayout.box(Formula(kind: .absolute, parts: [x]), size: 17, color: ink)
        }
        let kind: Formula.Kind = item.detail.isEmpty ? .name : .function
        return FormulaLayout.box(Formula(kind: kind, text: item.name), size: 17, color: ink)
    }

    /// The value of a name, what a function is, or words.
    @ViewBuilder private func detail(_ item: NameList.Item, _ chosen: Bool, maxWidth: CGFloat)
        -> some View
    {
        let ink = chosen ? CGColor(gray: 1, alpha: 0.85) : theme.quietCG
        if let right = item.right {
            formula(
                FormulaLayout.box(right, size: 14, style: FormulaStyle(ink: ink)),
                maxWidth: maxWidth)
        } else if item.left != nil {
            let value = item.detail.replacingOccurrences(of: "-", with: "−")
            formula(
                FormulaLayout.box(Formula(kind: .number, text: value), size: 15, color: ink),
                maxWidth: maxWidth)
        } else {
            Text(item.detail).font(.system(size: 12)).foregroundStyle(Color(cgColor: ink))
                .lineLimit(1)
        }
    }

    /// One that is too tall for the row is made smaller, one that is too wide fades out.
    private func formula(_ box: Box, maxWidth: CGFloat) -> some View {
        let ascent = NameListView.ascent - 1  // BoxView leaves one point free
        let small = box.scaled(
            by: min(1, (ascent - 1) / box.ascent, (NameListView.descent - 1) / box.descent))
        let isCut = ceil(small.width) + 2 > maxWidth
        return BoxView(box: small, ascent: ascent)
            .frame(width: isCut ? maxWidth : nil, alignment: .leading)
            .mask(
                LinearGradient(
                    stops: [
                        .init(color: .black, location: isCut ? 1 - 18 / maxWidth : 1),
                        .init(color: isCut ? .clear : .black, location: 1),
                    ], startPoint: .leading, endPoint: .trailing))
    }
}
