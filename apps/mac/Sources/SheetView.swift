// The sheet: the lines on the left of the window, each with its result, message or slider, and the
// tables between them.
import AppKit
import SwiftUI

struct SheetView: View {
    @ObservedObject var model: SheetModel
    let theme: Theme
    let width: CGFloat
    var covered: CGFloat = 0  // from below, by the button of the keypad

    var body: some View {
        VStack(spacing: 0) {
            TopBar(model: model, theme: theme)
            LinesView(model: model, theme: theme, width: width, covered: covered)
        }
        .frame(width: width)
        .background(theme.sheet)
    }
}

/// The lines of a sheet, and over them what has to be said about its file.
struct LinesView: View {
    @ObservedObject var model: SheetModel
    let theme: Theme
    let width: CGFloat
    var covered: CGFloat = 0
    var free: CGFloat = 160  // under the last line

    var body: some View {
        VStack(spacing: 0) {
            if let reason = model.saveFailure {
                SaveFailureNote(model: model, reason: reason, theme: theme)
            }
            if let file = model.asideSheet {
                AsideNote(model: model, file: file, theme: theme)
            }
            theme.rule.frame(height: 1)
            GeometryReader { area in scrolling(height: area.size.height - covered) }
        }
    }

    private func scrolling(height: CGFloat) -> some View {
        ScrollViewReader { reader in
            ScrollView(.vertical) {
                // Not a LazyVStack: it takes the lines out of sight away, and the cursor with them,
                // so that nothing would happen to the keys typed after scrolling.
                VStack(spacing: 0) {
                    ForEach(blocks) { block in
                        switch block {
                        case .line(let row):
                            RowView(model: model, row: row, grown: { reader.scrollTo(row.id) })
                                .equatable()
                                // Its list of names is over the others.
                                .zIndex(row.names == nil ? 0 : 1)
                        case .table(let row): TableView(model: model, row: row).equatable()
                        }
                    }
                }
                .padding(.bottom, free)
                .frame(minHeight: height, alignment: .top)
                // A click under the lines goes to the last line.
                .background {
                    Color.clear.contentShape(Rectangle()).onTapGesture {
                        if let last = model.entries.last {
                            model.requestFocus(last.id, caret: .end)
                        }
                    }
                }
            }
            .contentMargins(.bottom, covered, for: .scrollContent)
            .onChange(of: model.focusRequest) { _, request in
                // A table can be higher than the window: it scrolls to its chosen cell itself.
                if let request, model.chosenCells?.table != request.id {
                    reader.scrollTo(request.id)
                }
            }
            .onAppear {  // a long sheet opens at its end, where the cursor is
                if let request = model.focusRequest { reader.scrollTo(request.id) }
            }
        }
    }

    /// A line of the sheet, or a table in the place of one.
    private enum Block: Identifiable {
        case line(RowView.Row)
        case table(TableView.Row)

        var id: Int {
            switch self {
            case .line(let row): return row.id
            case .table(let row): return row.id
            }
        }
    }

    private var blocks: [Block] {
        let count = min(model.entries.count, model.lines.count)
        return (0..<count).map { i in
            let entry = model.entries[i]
            let line = model.lines[i]
            let id = entry.id
            if let table = table(entry) { return .table(table) }
            var row = RowView.Row(
                entry: entry, line: line, isLast: i == count - 1, theme: theme, width: width)
            row.request = model.focusRequest?.id == id ? model.focusRequest : nil
            row.focused = model.focusedID == id || row.request != nil
            row.selected = model.selectedID == id
            row.names = model.names?.line == id ? model.names : nil
            // While names are offered, one is not done with the letters.
            row.typing = row.focused && (model.typingID == id || row.names != nil)
            row.edited = row.focused && model.editedID == id
            row.dragging = model.dragging
            row.hint = model.hint(for: i)
            if let hint = model.endsHint, hint.id == id, hint.text == entry.text {
                row.endsHint = hint.message
            }
            row.borrowed = model.borrowed[id]
            row.slider = model.hasGraph ? model.slider(of: i) : nil
            row.playing = model.playingID == id
            row.isLost = model.lost.contains(id)
            row.copied = model.copiedID == id
            return .line(row)
        }
    }

    private func table(_ entry: SheetModel.Entry) -> TableView.Row? {
        guard let table = entry.table, let place = model.tablePlaces[entry.id],
            let info = model.sheet.tables[safe: place]
        else { return nil }
        let id = entry.id
        var row = TableView.Row(
            id: id, table: table, info: info, place: place, version: model.version, theme: theme,
            width: width)
        row.cells = model.chosenCells?.table == id ? model.chosenCells : nil
        row.note = model.tableNote?.table == id ? model.tableNote?.text : nil
        row.typedHeading = model.typedHeading?.table == id ? model.typedHeading?.column : nil
        row.dragging = model.dragging
        row.request = model.focusRequest?.id == id ? model.focusRequest : nil
        row.copied = model.copiedID == id
        guard let state = model.table(id) else { return row }
        row.dots = model.hasGraph ? model.columnDots(state) : []
        if let column = model.fittedColumn(state) {
            let isOpen = model.formulas?.table == id
            row.fits = FitButtons.Content(
                column: column,
                name: model.fittedColumns(state).count > 1 ? info.columns[column].formula : nil,
                isOpen: isOpen, isSlow: isOpen && model.formulas?.isSlow == true)
        }
        if let column = model.statisticsColumn(state) {
            row.statistics = StatisticsButton.Content(
                name: model.numberColumns(state).count > 1 ? info.columns[column].formula : nil)
        }
        return row
    }
}

/// Above the lines: what can be added besides lines, and how angles are read.
struct TopBar: View {
    @ObservedObject var model: SheetModel
    let theme: Theme
    static let closeButtons: CGFloat = 64  // the room of the window's own ones

    var body: some View {
        // Without words if there is no room for them
        ViewThatFits(in: .horizontal) {
            content(hasWords: true)
            content(hasWords: false)
        }
        .padding(.horizontal, 14)
        .frame(height: 40)
    }

    private func content(hasWords: Bool) -> some View {
        HStack(spacing: 14) {
            Spacer(minLength: TopBar.closeButtons)
            DistributionButton(
                model: model, isOpen: model.distributions != nil, hasWord: hasWords, theme: theme)
            MatrixButton(
                model: model, isOpen: model.matrixSizes != nil, hasWord: hasWords, theme: theme)
            TopButton(
                title: "Table", hasWord: hasWords, theme: theme,
                help: "A table for numbers. Copied columns can also be pasted into a line"
            ) {
                model.addEmptyTable()
            } sign: {
                Image(systemName: "tablecells").font(.system(size: 12))
            }
            AngleMenu(model: model, theme: theme)
        }
    }
}

/// How angles are read on the sheet
struct AngleMenu: View {
    @ObservedObject var model: SheetModel
    let theme: Theme

    var body: some View {
        Menu {
            Picker(
                "Angles",
                selection: Binding(get: { model.degrees }, set: { model.setDegrees($0) })
            ) {
                Text("Radians").tag(false)
                Text("Degrees").tag(true)
            }
            .pickerStyle(.inline)
            .labelsHidden()
        } label: {
            // It matters only where a line has an angle.
            Text(model.degrees ? "Degrees" : "Radians")
                .font(.system(size: 12, weight: model.sheet.usesAngles ? .semibold : .regular))
                .foregroundStyle(model.sheet.usesAngles ? theme.ink : theme.quiet)
        }
        .menuStyle(.button)
        .buttonStyle(.borderless)
        .fixedSize()
        .help("How sin, cos and tan read angles")
    }
}

/// A sign and a word above the sheet, which add something or open a list.
struct TopButton<Sign: View>: View {
    let title: String
    let hasWord: Bool
    var isLit = false  // its list is open
    let theme: Theme
    let help: String
    let action: () -> Void
    @ViewBuilder let sign: () -> Sign
    @LocalState private var hovering = false

    var body: some View {
        Button(action: action) {
            HStack(spacing: 5) {
                sign()
                if hasWord { Text(title).font(.system(size: 12)) }
            }
            .foregroundStyle(hovering || isLit ? theme.ink : theme.quiet)
            .fixedSize()
            .frame(minWidth: 24, minHeight: 24)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .onHover { hovering = $0 }
        .help(hasWord ? help : "\(title): \(help)")
        .accessibilityLabel(title)
    }
}

/// Under the top bar while the sheet cannot be saved: why, and what helps. It goes away by itself
/// when a save works again.
struct SaveFailureNote: View {
    let model: SheetModel
    let reason: String
    let theme: Theme

    var body: some View {
        FileNote(title: "Calc cannot save this sheet", text: reason, theme: theme) {
            Chip(title: "Try Again", help: "Save now", theme: theme) { model.saveNow() }
            Chip(
                title: "Copy All Lines",
                help: "To keep them somewhere else, or paste them back",
                theme: theme
            ) { model.copyAllLines() }
        }
    }
}

/// Under the top bar when Calc could not open the last sheet, and starts with a new one.
struct AsideNote: View {
    let model: SheetModel
    let file: URL
    let theme: Theme

    var body: some View {
        FileNote(
            title: "Calc could not open your last sheet",
            text: "It is not lost: it has another name now, in the same folder.", theme: theme
        ) {
            Chip(title: "Show in Finder", help: file.lastPathComponent, theme: theme) {
                NSWorkspace.shared.activateFileViewerSelecting([file])
            }
            Chip(title: "Close", help: "Close this note", theme: theme) { model.closeAsideNote() }
        }
    }
}

/// Something about the file of the sheet that the user has to know, and what helps.
private struct FileNote<Buttons: View>: View {
    let title: String
    let text: String
    let theme: Theme
    @ViewBuilder let buttons: () -> Buttons

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Label(title, systemImage: "exclamationmark.triangle.fill")
                .font(.system(size: 13, weight: .semibold)).foregroundStyle(theme.bad)
            Text(text).font(.system(size: 12)).foregroundStyle(theme.ink)
                .fixedSize(horizontal: false, vertical: true)
            HStack(spacing: 6) { buttons() }
        }
        .padding(.horizontal, 14)
        .padding(.bottom, 12)
        .frame(maxWidth: .infinity, alignment: .leading)
    }
}

/// A small button with a word or a formula.
struct Chip<Label: View>: View {
    let help: String
    let theme: Theme
    let action: () -> Void
    @ViewBuilder let label: () -> Label

    var body: some View {
        Button {
            if !isSecondClick() { action() }
        } label: {
            label()
                .font(.system(size: 11.5, weight: .medium)).foregroundStyle(theme.ink)
                .padding(.horizontal, 9).padding(.vertical, 3)
                .background(
                    RoundedRectangle(cornerRadius: 6).fill(theme.sheet)
                        .overlay(RoundedRectangle(cornerRadius: 6).stroke(theme.majorGrid)))
        }
        .buttonStyle(.plain)
        .help(help)
    }
}

/// Whether this is the second click of a double click. After the first one, another button can be
/// under the pointer, which was not meant.
@MainActor func isSecondClick() -> Bool {
    guard let event = NSApp.currentEvent, [.leftMouseDown, .leftMouseUp].contains(event.type)
    else { return false }
    return event.clickCount > 1
}

extension Chip where Label == Text {
    init(title: String, help: String, theme: Theme, action: @escaping () -> Void) {
        self.init(help: help, theme: theme, action: action) { Text(title) }
    }
}

/// The dot beside a line, in the color of its curve: a click hides that on the graph, and the
/// next one shows it again. While it is hidden, the dot is a ring. Under the pointer, an eye says
/// what the dot is for.
struct ColorDot: View {
    let color: Color
    let hidden: Bool
    let action: () -> Void
    @LocalState private var hovering = false

    var body: some View {
        Button(action: action) {
            Group {
                if hovering {
                    Image(systemName: hidden ? "eye.slash" : "eye")
                        .font(.system(size: 13, weight: .semibold)).foregroundStyle(color)
                } else if hidden {
                    Circle().strokeBorder(color, lineWidth: 1.75).frame(width: 12, height: 12)
                } else {
                    Circle().fill(color).frame(width: 11, height: 11)
                }
            }
            .frame(width: 28, height: 28)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .onHover { hovering = $0 }
        .help(hidden ? "Show on the graph" : "Hide on the graph")
        .accessibilityLabel(hidden ? "Show on the graph" : "Hide on the graph")
    }
}

/// At the right end of every line with a curve: d/dx adds its derivative below, ∫ its integral, and
/// the table its values, as ⌘D, ⌘I and ⌘T do. For y = x!, whose curve is dots, there is only the
/// table.
struct CurveButtons: View {
    let model: SheetModel  // only for what a click does
    let id: Int
    var hasDerivative = true
    let chosen: Bool
    let theme: Theme

    static let width = 3 * SignButtonSize.width + 2

    var body: some View {
        ButtonBox(theme: theme) {
            if hasDerivative {
                SignButton(
                    name: "Add Derivative", help: "Add the derivative below (⌘D)", chosen: chosen,
                    theme: theme
                ) {
                    model.addDerivative(of: id)
                } sign: {
                    BoxView(box: FormulaLayout.derivativeSign(size: 12.5, color: $0))
                }
                theme.majorGrid.frame(width: 1)
                SignButton(
                    name: "Add Integral", help: "Add an integral below (⌘I)", chosen: chosen,
                    theme: theme
                ) {
                    model.addIntegral(of: id)
                } sign: {
                    BoxView(box: FormulaLayout.integralSign(size: 23, color: $0))
                }
                theme.majorGrid.frame(width: 1)
            }
            TableSignButton(
                help: "Add a table of its values below (⌘T)", chosen: chosen, theme: theme
            ) { model.addValues(of: id) }
        }
    }
}

/// Buttons beside each other in one frame, at the right end of a line.
struct ButtonBox<Content: View>: View {
    let theme: Theme
    @ViewBuilder let content: () -> Content

    var body: some View {
        HStack(spacing: 0) { content() }
            .frame(height: SignButtonSize.height)
            .background(theme.sheet)
            .clipShape(RoundedRectangle(cornerRadius: 8))
            .overlay(RoundedRectangle(cornerRadius: 8).stroke(theme.majorGrid))
    }
}

enum SignButtonSize {
    static let width: CGFloat = 34
    static let height: CGFloat = 28
}

/// One of them, with a sign that is darker under the pointer and in the chosen line.
struct SignButton<Sign: View>: View {
    let name: String
    let help: String
    let chosen: Bool
    let theme: Theme
    var width = SignButtonSize.width
    let action: () -> Void
    @ViewBuilder let sign: (CGColor) -> Sign
    @LocalState private var hovering = false

    var body: some View {
        Button(action: action) {
            sign(chosen || hovering ? theme.inkCG : theme.quietCG)
                .frame(width: width, height: SignButtonSize.height)
                .background(hovering ? theme.minorGrid : .clear)
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .onHover { hovering = $0 }
        .help(help)
        .accessibilityLabel(name)
    }
}

struct TableSignButton: View {
    let help: String
    let chosen: Bool
    let theme: Theme
    let action: () -> Void

    var body: some View {
        SignButton(name: "Add Table", help: help, chosen: chosen, theme: theme, action: action) {
            Image(systemName: "tablecells").font(.system(size: 13)).foregroundStyle(
                Color(cgColor: $0))
        }
    }
}

/// The commands that hide what a line draws, in the View menu and in the menu of a dot. The model
/// is not watched here: each line has these commands, and they would all be made again at each key.
struct HidingCommands: View {
    let model: SheetModel
    let drawing: Drawing?
    let hidden: Bool
    var shortcut: KeyboardShortcut?

    var body: some View {
        Button(hidden ? "Show on Graph" : "Hide on Graph") {
            if let drawing { model.toggleHidden(drawing) }
        }
        .keyboardShortcut(shortcut)
        .disabled(drawing == nil)
        Button("Hide All Others") { if let drawing { model.hideOthers(than: drawing) } }
            .disabled(drawing == nil)
        Button("Show All on Graph") { model.showAll() }
    }
}

/// What a line shows on the right: its result, or the rows of an equation, of points or of a list,
/// one under the other (step 20). A right click on one copies it. Below 5 + i, the same number with
/// its angle is in gray. x = 2 and y = 1, which solve two equations together, have a brace in front
/// of them (step 23).
struct ShownResult {
    var box: Box
    var text: String
    var row: Int?  // the row of an equation, which a right click copies alone

    @MainActor
    static func all(of line: LineInfo, _ theme: Theme, size: CGFloat = RowView.mathSize)
        -> [ShownResult]
    {
        func shown(_ formula: Formula, _ text: String, row: Int? = nil) -> ShownResult {
            ShownResult(
                box: FormulaLayout.box(formula, size: size, color: theme.inkCG), text: text,
                row: row)
        }
        if [.equation, .points, .list].contains(line.kind) || line.fit != nil {
            let joined = line.rows.suffix(line.joinedRows)
            let single = line.rows.dropLast(joined.count).enumerated().map { k, row in
                shown(row.formula, row.text, row: k)
            }
            if joined.isEmpty { return single }
            let solution = FormulaLayout.system(
                joined.map(\.formula), size: size, color: theme.inkCG)
            return single + [
                ShownResult(box: solution, text: joined.map(\.text).joined(separator: ", "))
            ]
        }
        let result = line.result.map { shown($0, line.resultText) }
        let polar = line.polar.map {
            ShownResult(
                box: FormulaLayout.box($0.formula, size: size * 0.85, color: theme.quietCG),
                text: $0.text)
        }
        return [result, polar].compactMap { $0 }
    }
}

/// One line: a dot in the color of its curve, the line as a formula, which can be typed in, the
/// result on the right, and under it a message, buttons or a slider.
struct RowView: View, Equatable {
    /// All that the row shows. SwiftUI only looks at a row again when this changes, so typing stays
    /// fast in a long sheet: what is not in here must not be used by `body`.
    struct Row: Equatable, Identifiable {
        var entry: SheetModel.Entry
        var line: LineInfo
        var isLast: Bool
        var theme: Theme
        var width: CGFloat
        var focused = false
        var selected = false
        var typing = false
        var edited = false  // since the cursor came into the line
        var dragging = false  // a slider or an end of an integral
        var request: SheetModel.FocusRequest?
        var slider: SliderSpan?  // if the line has one
        var playing = false  // the slider goes back and forth by itself
        var hint: LineHint?  // unless the user closed it
        var endsHint: String?  // of a new integral: where its ends come from
        var borrowed: Borrowed?  // lines of another sheet that say what its names are
        var names: NameList?  // offered for the letters before the cursor
        var isLost = false  // it has something that cannot be seen where the graph is
        var copied = false  // less than a second ago
        var id: Int { entry.id }
    }
    let model: SheetModel  // only for what a click does
    let row: Row
    /// Scrolls the sheet until all of the row can be seen.
    let grown: () -> Void
    @LocalState private var hovering = false

    nonisolated static func == (a: RowView, b: RowView) -> Bool { a.row == b.row }
    private var entry: SheetModel.Entry { row.entry }
    private var line: LineInfo { row.line }
    private var theme: Theme { row.theme }
    /// What is wrong with the line, if there is something to say. After "2 +", that a number is
    /// missing can wait until the cursor leaves the line: most likely it is typed next.
    private var problem: LineProblem? {
        line.message.isEmpty || (line.problem.canWait && row.edited) ? nil : line.problem
    }

    /// What the row shows under its line, and how high it is, when nobody types in it or drags a
    /// slider. While one does, it gets no lower, and nothing new comes under the line but results:
    /// with each key that makes the line complete or not, the lines below would jump.
    private struct Rest: Equatable {
        var slider = false
        var buttons: Buttons?
        var words = false  // a message or a hint
        var fit = false  // how well a formula fits a table
        var statistics = false  // the numbers of stats(v)
        var note = false  // "mean 100, standard deviation 15"
        var solutions = false  // "Show 2 Complex Solutions"
    }
    /// Those at the right end of the line
    private enum Buttons {
        case curve, table, distribution, list

        init?(_ line: LineInfo) {
            if line.hasFunction {
                self = line.hasDerivative ? .curve : .table
            } else if line.distribution != nil {
                self = .distribution
            } else if line.kind == .list {
                self = .list
            } else {
                return nil
            }
        }
        var width: CGFloat {
            switch self {
            case .curve: return CurveButtons.width
            case .table, .list: return SignButtonSize.width
            case .distribution: return DistributionButtons.width
            }
        }
    }
    private var still: Bool { row.typing || row.dragging }
    @LocalState private var rest = Rest()
    @LocalState private var restHeight: CGFloat = 0
    @LocalState private var height: CGFloat = 0

    static let padding: CGFloat = 9  // above and below
    static let dotColumn: CGFloat = 34
    nonisolated static let mathSize: CGFloat = 20

    var body: some View {
        let content = max(60, row.width - RowView.dotColumn - RowEnd.width)
        let set = set(in: content)
        let middle = middle(set, content)
        HStack(alignment: .top, spacing: 0) {
            dot.frame(width: RowView.dotColumn, height: 28).padding(.top, middle)
            VStack(alignment: .leading, spacing: 6) {
                main(set, content)
                details
            }
            .frame(width: content, alignment: .leading)
            end.frame(width: RowEnd.width, height: 28).padding(.top, middle)
        }
        .padding(.vertical, RowView.padding)
        .frame(width: row.width, alignment: .leading)
        .frame(minHeight: still ? restHeight : nil, alignment: .top)
        .onGeometryChange(for: CGFloat.self) {
            $0.size.height
        } action: { new in
            height = new
            if !still || new > restHeight { restHeight = new }
            if row.focused { grown() }
        }
        .onChange(of: still) { _, still in if !still { restHeight = height } }
        .onChange(
            of: still
                ? nil
                : Rest(
                    slider: row.slider != nil, buttons: Buttons(line),
                    words: problem != nil || row.hint != nil || row.endsHint != nil
                        || row.borrowed != nil,
                    fit: line.fit != nil, statistics: line.statistics != nil, note: hasNote,
                    solutions: !line.complexButton.isEmpty),
            initial: true
        ) {
            if let now = $1 { rest = now }
        }
        .background(row.selected ? theme.chosen : theme.sheet)
        .overlay(alignment: .bottom) { theme.rule.frame(height: 1) }
        .contentShape(Rectangle())
        .onTapGesture {
            if model.editor?.id != entry.id { model.requestFocus(entry.id, caret: .end) }
        }
        .onHover { hovering = $0 }
        .overlay(alignment: .topLeading) {
            names(under: LineView.height(set.box, ascent: set.ascent, width: content))
        }
    }

    /// Where the dot, the buttons and the × go: they are 28 points high, and beside the middle of
    /// the line, such as the bar of a fraction.
    private func middle(_ set: SetLine, _ width: CGFloat) -> CGFloat {
        max(0, LineView.middle(set.box, ascent: set.ascent, width: width) - 14)
    }

    /// The list of names floats over the lines below: they stay where they are.
    @ViewBuilder private func names(under lineHeight: CGFloat) -> some View {
        if let names = row.names, let x = names.x {
            let left = RowView.dotColumn + x - NameListView.inset
            let list = NameListView(
                names: names, theme: theme, width: row.width - 2 * Floating.margin,
                take: model.takeName)
            if model.hasGraph {
                Floating(
                    left: left, width: row.width, top: RowView.padding,
                    bottom: RowView.padding + lineHeight, isAbove: names.isAbove
                ) { list }
            } else {
                BeyondWindow(place: .under) { list }
                    .frame(width: 1, height: lineHeight)
                    .offset(x: left, y: RowView.padding)
            }
        }
    }

    /// Puts a view under a line, or above it, without taking any room itself.
    private struct Floating: Layout {
        let left: CGFloat  // where the view begins, if it is not too wide for that
        let width: CGFloat
        let top: CGFloat  // of the line
        let bottom: CGFloat
        let isAbove: Bool
        static let margin: CGFloat = 8  // beside the view
        private static let gap: CGFloat = 3  // to the line

        func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews, cache: inout ())
            -> CGSize
        { .zero }

        func placeSubviews(
            in bounds: CGRect, proposal: ProposedViewSize, subviews: Subviews, cache: inout ()
        ) {
            for view in subviews {
                let size = view.sizeThatFits(.unspecified)
                let x = max(Floating.margin, min(left, width - Floating.margin - size.width))
                let y = isAbove ? top - Floating.gap - size.height : bottom + Floating.gap
                view.place(
                    at: CGPoint(x: bounds.minX + x, y: bounds.minY + y), proposal: .unspecified)
            }
        }
    }

    @ViewBuilder private var dot: some View {
        if model.hasGraph, line.isDrawn, let color = entry.color {
            ColorDot(color: theme.curve(color), hidden: entry.hidden) {
                model.toggleHidden(entry.id)
            }
            .contextMenu {
                HidingCommands(
                    model: model, drawing: Drawing(id: entry.id), hidden: entry.hidden)
            }
        } else {
            Color.clear
        }
    }

    /// The line as a formula, and its result: beside it if there is room, or else under it. The
    /// buttons of a curve are at the right end, under the line only if it is too long for them.
    private struct SetLine {
        var box: Box
        var beside: ShownResult?
        var others: [ShownResult]  // under it
        var buttons: Buttons?
        var place = ButtonPlace.beside
        var ascent: CGFloat  // of the line and what is beside it, which share a baseline
    }
    /// `.room`: they come when one stops typing, and their place beside the line is free already,
    /// so that the result does not move then.
    private enum ButtonPlace { case beside, under, room }
    private static let gap: CGFloat = 16  // between the line and its result

    private func set(in width: CGFloat) -> SetLine {
        var shown = ShownResult.all(of: line, theme)
        var style = FormulaStyle(theme)
        // For v'(t), "Write v'(x)" is about all of the line, and nothing in it is wrong.
        let isAll = problem?.bytes.count == entry.text.utf8.count && line.kind == .unfinished
        if let problem, saysMore, !isAll, !problem.bytes.isEmpty {
            style.wrongPart = problem.bytes
        }
        let box = FormulaLayout.box(line.typed, size: RowView.mathSize, style: style)
        var room = width - box.width - LineView.margin - RowView.gap
        let seen = still ? rest.buttons : Buttons(line)
        var buttons = seen ?? Buttons(line)
        var place = seen == nil ? ButtonPlace.room : .beside
        if let width = buttons?.width {
            if room >= width {
                room -= width + RowView.gap
            } else {
                place = .under
                if seen == nil { buttons = nil }
            }
        }
        let widest = shown.map(\.box.width).max() ?? 0
        // The numbers of a fit are under its line, one below the other: they do not jump beside it
        // when a cell or a slider makes them shorter.
        let fits = widest + 3 <= room && !shown.isEmpty && line.fit == nil
        let first = fits ? shown.removeFirst() : nil
        let ascent = max(LineView.ascent, box.ascent, first?.box.ascent ?? 0)
        return SetLine(
            box: box, beside: first, others: shown, buttons: buttons, place: place, ascent: ascent
        )
    }

    /// The line is at the same place of the view tree in all cases: otherwise SwiftUI would make a
    /// new view for it when the result comes or grows, and the cursor would be gone.
    private func main(_ set: SetLine, _ width: CGFloat) -> some View {
        // A hint is above the many solutions that a wrong angle can have.
        let hint = saysMore ? row.hint : nil
        return VStack(alignment: .trailing, spacing: 4) {
            HStack(alignment: .top, spacing: RowView.gap) {
                field(set.box, ascent: set.ascent)
                if let first = set.beside {
                    VStack(alignment: .trailing, spacing: 4) {
                        resultView(first, ascent: set.ascent)
                        if hint == nil { results(set.others, maxWidth: width) }
                    }
                }
                if let buttons = set.buttons, set.place == .beside {
                    view(of: buttons).padding(.top, middle(set, width))
                } else if let buttons = set.buttons, set.place == .room {
                    Color.clear.frame(width: buttons.width, height: 0)
                }
            }
            if let buttons = set.buttons, set.place == .under { view(of: buttons) }
            if let hint {
                meant(hint).padding(.vertical, 2).frame(width: width, alignment: .leading)
            }
            if set.beside == nil || hint != nil { results(set.others, maxWidth: width) }
            if !line.complexButton.isEmpty, !still || rest.solutions {
                SolutionsButton(
                    model: model, id: entry.id, title: line.complexButton,
                    showsAll: entry.allSolutions, theme: theme
                ).padding(.top, 2)
            }
        }
    }

    @ViewBuilder private func view(of buttons: Buttons) -> some View {
        switch buttons {
        case .curve, .table:
            CurveButtons(
                model: model, id: entry.id, hasDerivative: buttons == .curve,
                chosen: row.selected, theme: theme)
        case .distribution:
            DistributionButtons(model: model, id: entry.id, chosen: row.selected, theme: theme)
        case .list: ListButton(model: model, id: entry.id, chosen: row.selected, theme: theme)
        }
    }

    /// Whether a message or a hint can be under the line. While it is typed, they wait for a pause:
    /// half a line is not wrong yet. While a slider is dragged, none comes that was not there.
    private var saysMore: Bool { !row.typing && (!row.dragging || rest.words) }

    private func field(_ box: Box, ascent: CGFloat) -> some View {
        LineField(
            model: model, id: entry.id,
            content: LineView.Content(
                row: line.typed, box: box, ascent: ascent, theme: theme, chosen: row.selected),
            request: row.request)
    }

    private func results(_ shown: [ShownResult], maxWidth: CGFloat) -> some View {
        ForEach(shown.indices, id: \.self) { i in resultView(shown[i], maxWidth: maxWidth) }
    }

    /// A result, or a row of an equation. A right click opens the menu of the ⧉, for one row with
    /// its own numbers.
    private func resultView(
        _ shown: ShownResult, maxWidth: CGFloat = .infinity, ascent: CGFloat? = nil
    ) -> some View {
        BoxView(box: shown.box, ascent: ascent, maxWidth: maxWidth, label: shown.text)
            .overlay(RightClick { model.copyMenu(of: entry.id, row: shown.row) })
    }

    /// Under the line: why it has no result, and its slider.
    @ViewBuilder private var details: some View {
        if let borrowed = row.borrowed, saysMore {
            BorrowedRow(
                model: model, id: entry.id, borrowed: borrowed, message: missingHere, theme: theme)
            if line.missing.contains(where: isNowhere) { addButtons }
        } else if let problem, saysMore {
            let message = Text(problem.message)
                .font(.system(size: 12))
                .foregroundStyle(line.kind == .unfinished ? theme.quiet : theme.bad)
                .fixedSize(horizontal: false, vertical: true)
            if !line.added.isEmpty {
                RowView.beside(message) {
                    chip("Add \(line.added)", help: "Add this line above") {
                        model.addMissing(before: entry.id)
                    }
                }
            } else if problem.instead.isEmpty {
                message
            } else {
                RowView.beside(message) { correction(problem.instead) }
            }
            if !line.missing.isEmpty { addButtons }
        }
        if hasNote, !still || rest.note {
            NoteRow(model: model, id: entry.id, note: line.note, isLost: row.isLost, theme: theme)
        }
        if let hint = row.endsHint, saysMore {
            Text(hint)
                .font(.system(size: 12)).foregroundStyle(theme.quiet)
                .fixedSize(horizontal: false, vertical: true)
        }
        if let fit = line.fit, !still || rest.fit {
            FitNote(model: model, id: entry.id, fit: fit, theme: theme)
        }
        if let statistics = line.statistics, !still || rest.statistics {
            StatisticsNote(model: model, id: entry.id, statistics: statistics, theme: theme)
        }
        if let span = row.slider, !row.typing || rest.slider {
            SliderRow(
                model: model, id: entry.id, name: line.name, value: line.value, span: span,
                playing: row.playing, active: row.selected || hovering, theme: theme)
        }
    }

    private var hasNote: Bool { line.note != nil || row.isLost }

    /// "h is not defined", without what to write then: the button has it. For h(t) = 0, t > 0, which
    /// would be an equation with the other h, the range is not wrong.
    private var missingHere: String {
        if !line.name.isEmpty || line.message.isEmpty { return "The large window has one too:" }
        return line.message.components(separatedBy: ". ")[0]
    }
    /// Whether nothing says what this name is, on no sheet.
    private func isNowhere(_ name: String) -> Bool {
        row.borrowed?.names.contains(name) != true
    }

    /// "30 radians, not 30°", with buttons that put it right, and a × for good.
    private func meant(_ hint: LineHint) -> some View {
        let message = Text(hint.message).font(.system(size: 12)).foregroundStyle(theme.quiet)
            .fixedSize(horizontal: false, vertical: true)
        let buttons = HStack(spacing: 6) {
            if !hint.writeButton.isEmpty {
                chip(hint.writeButton, help: "Change this line to \(hint.written)") {
                    model.writeHint(entry.id)
                }
            }
            if !hint.otherButton.isEmpty {
                chip(hint.otherButton, help: "Change this line to \(hint.otherWritten)") {
                    model.writeHint(entry.id, other: true)
                }
            }
            if !hint.useButton.isEmpty {
                chip(hint.useButton, help: "For the whole sheet") {
                    model.setDegrees(hint.useButton == "Use Degrees")
                }
            }
            Button {
                model.closeHint(entry.id)
            } label: {
                Image(systemName: "xmark")
                    .font(.system(size: 8.5, weight: .semibold)).foregroundStyle(theme.quiet)
                    .frame(width: 20, height: 20).contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .help("Do not show this for this line again")
            .accessibilityLabel("Close")
        }
        return RowView.beside(message) { buttons }
    }

    /// The button that writes what was meant, such as 1000 for 1,000.
    private func correction(_ instead: String) -> some View {
        let short = instead.count <= 24
        return chip(
            short ? "Write \(instead)" : "Correct This",
            help: "Write \(instead) in the place of what is red"
        ) { model.correct(entry.id) }
    }

    /// A message with its buttons beside it, or under it if there is not enough room.
    static func beside(_ message: some View, @ViewBuilder _ buttons: () -> some View)
        -> some View
    {
        let buttons = buttons()
        return ViewThatFits(in: .horizontal) {
            HStack(spacing: 8) {
                message
                buttons
            }
            VStack(alignment: .leading, spacing: 4) {
                message
                buttons
            }
        }
    }

    private var addButtons: some View {
        let missing = line.missing.filter(isNowhere)
        return HStack(spacing: 6) {
            Text(model.hasGraph ? "Add a slider:" : "Add a line:")
                .font(.system(size: 11.5)).foregroundStyle(theme.quiet)
            ForEach(missing.prefix(6), id: \.self) { name in
                chip(
                    model.hasGraph ? name : "\(name) = 1", help: "Add the line \(name) = 1"
                ) {
                    model.define([name], before: entry.id)
                }
            }
            if missing.count > 1 {
                chip("all", help: "Add a line = 1 for each of them") {
                    model.define(missing, before: entry.id)
                }
            }
        }
    }

    private func chip(_ title: String, help: String, action: @escaping () -> Void) -> some View {
        Chip(title: title, help: help, theme: theme, action: action)
    }

    @ViewBuilder private var end: some View {
        if !(row.isLast && entry.text.isEmpty) {
            let shown = hovering || row.focused || row.copied
            RowEnd(copied: row.copied, theme: theme, canCopy: !entry.isBlank) {
                model.copyMenu(of: entry.id)
            } delete: {
                model.remove(entry.id)
            }
            .opacity(shown ? 1 : 0)
            .allowsHitTesting(shown)
        }
    }
}
