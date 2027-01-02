// The lines of a sheet, and all that the window knows about it. Every change of the lines goes
// through here, so that each one can be undone and is saved. Which sheet is in the window is in
// Sheets.swift. What is only about tables is in TableModel.swift, about fitting formulas to them in
// FitModel.swift, about random variables in DistributionModel.swift, about statistics in
// Statistics.swift, what can be copied in Copying.swift, and what the graph shows in
// GraphModel.swift and GraphPlaces.swift.
import AppKit
import CalcSheetC
import Foundation

/// Runs `body` on the main thread after `seconds`, unless the returned item is cancelled first.
@discardableResult
func onMain(after seconds: Double = 0, _ body: @escaping @MainActor () -> Void) -> DispatchWorkItem
{
    let item = DispatchWorkItem { MainActor.assumeIsolated { body() } }
    DispatchQueue.main.asyncAfter(deadline: .now() + seconds, execute: item)
    return item
}

@MainActor
final class SheetModel: ObservableObject {
    struct Entry: Equatable, Identifiable {
        let id: Int
        var text: String
        var color: Int?  // of its curve or its points; a line keeps its color while it exists
        var hidden = false  // the graph does not draw it, until a click on its dot shows it again
        var slider: SliderSettings?  // nil until its slider is used
        var fitsItself = false  // its fit goes by y itself where it could go by ln y
        var allSolutions = false  // the equation also shows the solutions that are not real
        var table: TypedTable?  // then there is a table in its place, and it has no text

        var isEmpty: Bool { text.isEmpty && table == nil }
        /// Nothing can be seen there.
        var isBlank: Bool { text.allSatisfy(\.isWhitespace) && table == nil }
    }

    /// The line that should get the text cursor, and where in it.
    struct FocusRequest: Equatable {
        var id: Int
        var caret: CaretTarget
        var serial: Int  // so that asking twice for the same line is a change too
    }

    /// The sheet as it was before a change.
    private struct Step {
        var name: String  // for the menu: Undo Typing, Undo Delete Line
        var entries: [Entry]
        var degrees: Bool
        var axes: AxisNames
        var editor: LineEditor?  // a copy: the line that had the cursor, and where it was
        var cells: ChosenCells?  // or the table, and what was chosen in it
        var together = 0  // how many steps before it are undone with it: 2 for the n of sin
    }

    /// The first sheet, shown until the user writes their own.
    static let welcome = [
        "f(x) = x^2 - 2", "f(3)", "a = 1.5", "g(x) = sin(a x)", "radius = 3.7", "pi radius^2",
    ]
    static let maxLines = 1000  // as in libs/sheet (kMaxLines)
    /// Each key that was typed counts. So many steps need about 110 MB in a sheet of 1000 lines,
    /// and 8 MB in one of 20.
    static let undoLimit = 2000

    /// The name of the sheet; "" if it has none.
    @Published private(set) var title = ""
    @Published var entries: [Entry] = []  // changed only here, in TableModel and in GraphModel
    @Published private(set) var lines: [LineInfo] = []  // lines[i] is what entries[i] means
    @Published private(set) var degrees = false
    @Published private(set) var focusedID: Int?  // the line with the text cursor
    /// The line shown as chosen; its curve is thicker.
    @Published private(set) var selectedID: Int? {
        didSet {
            guard selectedID != oldValue else { return }
            if endsHint != nil && endsHint?.id != selectedID { endsHint = nil }
            placedLineChosen()
        }
    }
    /// Under the integral that ⌘I just added: why it has these ends, and how to change them. It is
    /// gone when the line is changed or left.
    struct EndsHint: Equatable {
        var id: Int
        var text: String  // of the line that it is about
        var message: String
    }
    @Published private(set) var endsHint: EndsHint?
    @Published private(set) var typingID: Int?  // typed in less than a moment ago
    /// The line with the cursor, once something was typed in it: what it lacks may come next.
    @Published private(set) var editedID: Int?
    @Published private(set) var focusRequest: FocusRequest?
    /// A slider moves, dragged or by itself, or an edge of a shaded area does.
    @Published private(set) var dragging = false
    /// The line whose slider goes back and forth by itself.
    @Published private(set) var playingID: Int?
    /// The line with the cursor. It is this one as soon as the cursor is asked to go there, before
    /// the view of the line has the keyboard: keys that are typed fast, right after Return, are for
    /// the new line. `entries` gets its text after each key.
    private(set) var editor: LineEditor?
    /// What is chosen in the table that has the keyboard. No line has the cursor then.
    @Published var chosenCells: ChosenCells?
    /// Where the row began that Tab goes through: Return goes below it, as in a spreadsheet.
    var tabColumn: Int?
    /// Something to say under a table, until another cell is chosen.
    @Published var tableNote: TableNote?
    /// The heading that is being typed.
    @Published var typedHeading: TypedHeading?
    /// Set while a field is open over a cell or a heading of a table: `take` closes it, and what is
    /// typed there counts.
    var openCell: (table: Int, take: () -> Void)?
    /// The names offered for the letters before the cursor. Every change of the sheet and of the
    /// cursor closes the list; after a letter there is a new one.
    @Published private(set) var names: NameList?
    /// The formulas to choose from under a table. Every change of the sheet closes the list.
    @Published var formulas: FormulaList?
    /// The distributions to choose from, which the button above the sheet opens.
    @Published var distributions: DistributionList?
    /// The size of a matrix to choose, which the button above the sheet opens.
    @Published var matrixSizes: MatrixSizes?
    /// What the user called the axes of the graph, and the one whose name is open to be changed
    /// (AxisNames.swift).
    @Published var axisNames = AxisNames()
    @Published var namedAxis: Axis?
    /// Where the cursor was before, in the sheet.
    var beforeName: CursorPlace?
    /// The lines whose random variables, histograms or box plots cannot be seen where the graph is
    /// (findLost).
    @Published var lost: Set<Int> = []
    /// The one of them that was chosen last.
    var lastPlaced: Int?
    /// Where the letters begin whose list was closed with Esc: none opens for them again.
    private var declined: Int?
    /// The line that something was copied from less than a second ago: it says so. Or the graph.
    @Published private(set) var copiedID: Int?
    static let graphID = -1
    private var copiedEnd: DispatchWorkItem?
    @Published private(set) var undoName: String?
    @Published private(set) var redoName: String?

    /// Quick Calc has none: what its lines draw is seen when they are in the large window.
    let hasGraph: Bool
    let viewport = Viewport()
    let keypad: Keypad  // of the window
    let curves = CurveCache()
    let namePlaces = NamePlaces()
    let points = PointCache()
    let dots = DotCache()
    let shades = ShadeCache()
    let bars = BarCache()
    let boxes = BoxCache()
    let axes = AxisCache()
    var parts: GraphParts {
        GraphParts(
            curves: curves, names: namePlaces, dots: dots, shades: shades, bars: bars, boxes: boxes,
            axes: axes)
    }
    private(set) var sheet = Sheet(TypedSheet(texts: []))
    private(set) var version = 0  // counts the calculations, for CurveCache
    /// The tables as the C++ has them, by the id of their entry, and where each is in
    /// `sheet.tables`.
    private var sources: [Int: TableSource] = [:]
    private(set) var tablePlaces: [Int: Int] = [:]
    /// x on the graph is an angle in degrees: angles are in degrees, and a curve such as sin(x) is
    /// drawn. It stays so while that line is typed and has no curve for a moment.
    private(set) var xInDegrees = false
    /// The size of the graph, for its standard view, and for the zoom commands, which have no
    /// pointer to zoom at.
    var graphSize = CGSize(width: 760, height: 720) {
        didSet {
            guard graphSize != oldValue else { return }
            if !viewport.moved { standardView() }
            findLost()
        }
    }
    /// The lines whose hint was closed: they show none again, also after Undo.
    @Published private(set) var closedHints: Set<Int> = []
    /// Why the sheet cannot be saved; nil while it can.
    @Published private(set) var saveFailure: String?
    /// Where the last sheet is that Calc could not open, until the user closes the note about it.
    @Published private(set) var asideSheet: URL?

    /// The sheet whose names this one can take over (Borrowing.swift), and what each line would
    /// take, by its id.
    var lender: (() -> SheetModel?)?
    @Published var borrowed: [Int: Borrowed] = [:]
    /// What Esc does in a window that it closes, and what comes after ⌘C has taken a whole result.
    var closeWindow: (() -> Void)?
    var copiedResult: (() -> Void)?

    /// Nil for a picture of the window, and while the sheet is in the Trash: nothing is saved then.
    var storage: Storage?
    /// Where the cursor was when another sheet came into the window.
    private var left: CursorPlace?
    private var nextID = 1
    private var serial = 0
    private var undoStack: [Step] = []
    private var redoStack: [Step] = []
    /// If the last steps are changes by typing in one line: which line, and how many steps.
    private var lastTyping: (id: Int, count: Int)?
    /// The slider that moves, and whether that is a step to undo yet.
    private var sliding: (id: Int, remembered: Bool)? { didSet { showDragging() } }
    /// The slider that ⌥↑ or ⌥↓ moved last, and when: pressed again soon, it is the same step.
    private var nudged: (id: Int, at: TimeInterval)?
    private var playTimer: DispatchWorkItem?
    /// An end of a shaded integral or P( ) being dragged on the graph.
    private struct EdgeDrag {
        var id: Int  // of the line
        var end: IntegralEnd
        var before: String  // the text of the line before and after the end
        var after: String
        var stops: [Double]  // the x of points of the graph where it stops
        var remembered = false  // the drag is a step to undo
    }
    private var edgeDrag: EdgeDrag? { didSet { showDragging() } }
    private var typingTimer: DispatchWorkItem?
    private var saveTimer: DispatchWorkItem?
    /// The sheet as it was saved last, or as the window opened with it.
    private var kept: SavedSheet?
    private var observers: [NSObjectProtocol] = []

    /// The sheet from `storage`, which is `saved` if it is loaded already, or a sheet with other
    /// `texts`.
    init(
        storage: Storage?, texts: [String]? = nil, saved: SavedSheet? = nil, keypad: Keypad? = nil,
        hasGraph: Bool = true
    ) {
        self.hasGraph = hasGraph
        self.storage = storage
        self.keypad = keypad ?? Keypad()
        if texts == nil, let saved = saved ?? storage?.load() {
            title = saved.name ?? ""
            entries = saved.lines.map { line in
                let table = line.table?.table
                return Entry(
                    id: takeID(), text: table == nil ? line.text : "",
                    color: Theme.known(line.color),
                    hidden: line.hidden ?? false,
                    slider: line.slider?.settings(degrees: saved.degrees ?? false),
                    fitsItself: line.fitsItself ?? false,
                    allSolutions: line.allSolutions ?? false, table: table)
            }
            closedHints = Set(
                zip(entries, saved.lines).filter { $1.hintClosed == true }.map(\.0.id))
            degrees = saved.degrees ?? false
            if let view = saved.view { viewport.plane = view.clamped() }
            axisNames = AxisNames(x: saved.xName, y: saved.yName)
        } else {
            entries = (texts ?? SheetModel.welcome).map { Entry(id: takeID(), text: $0) }
        }
        recalculate()
        if let last = entries.last { requestFocus(last.id, caret: .end) }
        viewport.changed = { [weak self] in
            self?.scheduleSave()
            self?.findLost()
        }
        if texts == nil { kept = self.saved }
        guard let storage else { return }
        saveFailure = storage.blocked?.localizedDescription
        asideSheet = storage.aside
        // The window is drawn for the first time before the main thread comes to this.
        onMain(after: 3) { [weak self] in self?.storage?.opened() }
        observe(NSApplication.willTerminateNotification) {
            $0.saveNow()
            $0.storage?.opened()
        }
        // The user comes back, maybe from making room on the disk.
        observe(NSApplication.didBecomeActiveNotification) {
            if $0.saveFailure != nil { $0.saveNow() }
        }
    }

    private func observe(
        _ name: Notification.Name, _ act: @escaping @MainActor (SheetModel) -> Void
    ) {
        let observer = NotificationCenter.default.addObserver(
            forName: name, object: nil, queue: .main
        ) { [weak self] _ in
            MainActor.assumeIsolated { if let self { act(self) } }
        }
        observers.append(observer)
    }

    deinit {
        for observer in observers { NotificationCenter.default.removeObserver(observer) }
    }

    // MARK: Typing and the keys of a line

    // These work on the line with the cursor, `editor`.

    /// What the keyboard gives, key by key. A line that is full takes no more.
    func type(_ keys: [String]) {
        let old = names
        let taken = keys.allSatisfy { key in
            edit("Typing", continuing: true) { $0.type(key) }
        }
        if !taken { NSSound.beep() }
        offerNames(after: old)
    }

    /// A name that has a key of its own on the keypad, such as "x" or "sin(".
    func typeName(_ name: String) {
        if !edit("Typing", continuing: true, { $0.typeName(name) }) { NSSound.beep() }
        closeNames()
    }

    /// A distribution at the cursor: N( behind X ~, or X ~ N( in an empty line. False if it means
    /// nothing there, or if the line is full.
    func putDistribution(_ kind: CalcDistributionKind) -> Bool {
        guard let editor, let i = index(of: editor.id) else { return false }
        defer { closeNames() }
        return edit("Typing") { $0.typeDistribution(kind, in: sheet, line: i) }
    }

    /// A new matrix at the cursor, or another size for the one that the cursor is in. False if the
    /// line is full.
    func putMatrix(_ size: MatrixSize) -> Bool {
        defer { closeNames() }
        let isNew = editor?.matrixSize == nil
        return edit(isNew ? "Add Matrix" : "Change Matrix Size") { $0.putMatrix(size) }
    }

    /// A command of the keyboard, such as ⌫ or →. False if there is nothing to do.
    @discardableResult
    func perform(_ command: CalcEditorCommand) -> Bool {
        let old = names
        let done = edit("Typing", continuing: true) { $0.perform(command) }
        closeNames()
        if old != nil && command == CalcEditorErase { offerNames(after: old) }
        return done
    }

    private func offerNames(after old: NameList?) {
        guard let editor, let i = index(of: editor.id) else { return closeNames() }
        let list = editor.names(from: sheet, line: i, after: old)
        if list?.start != declined { declined = nil }
        names = declined == nil ? list : nil
    }

    func closeNames() { if names != nil { names = nil } }

    /// The view of the line says where its list goes (NameList.place).
    func placeNames(x: CGFloat, below: CGFloat, above: CGFloat) {
        var placed = names
        placed?.place(x: x, below: below, above: above)
        if placed != names { names = placed }
    }

    /// A key that can be for the list of names. False if it is not, or if there is no list.
    func pressInNames(_ key: NameList.Key) -> Bool {
        guard var list = names else { return false }
        switch list.press(key) {
        case .none: return false
        case .select: names = list
        case .close:
            declined = list.start
            closeNames()
        case .type(let i): takeName(i)
        }
        return true
    }

    /// Types a name of the list. That is one step to undo.
    func takeName(_ i: Int) {
        guard let names, names.items.indices.contains(i) else { return }
        if !edit("Typing", { $0.complete(i) }) { NSSound.beep() }
        closeNames()
    }

    /// Another text for the line, from VoiceOver or another program.
    func replaceText(with text: String) {
        _ = edit("Typing") { editor in
            _ = editor.perform(CalcEditorSelectAll)
            return editor.paste(text)
        }
    }

    func text(of id: Int) -> String { index(of: id).map { entries[$0].text } ?? "" }

    /// Lets the editor change its line. A change is a step to undo; one that continues can belong
    /// to the same number or name as the last ones, and is undone with them then.
    private func edit(
        _ name: String, continuing: Bool = false, _ change: (LineEditor) -> Bool
    ) -> Bool {
        guard let editor, let i = index(of: editor.id) else { return false }
        let id = editor.id
        let before = LineEditor(copyOf: editor)
        let done = change(editor)
        guard editor.state.text != entries[i].text else { return done }
        // What the editor counts can have another step in between, such as a slider that moved.
        let count = continuing && lastTyping?.id == id ? lastTyping?.count ?? 0 : 0
        remember(name, editor: before, together: min(editor.state.sameStep, count))
        lastTyping = continuing ? (id, count + 1) : nil
        entries[i].text = editor.state.text
        entries[i].slider = entries[i].slider?.afterTyping
        stopPlaying()
        if typingID != id { typingID = id }
        if editedID != id { editedID = id }
        typingTimer?.cancel()
        typingTimer = onMain(after: 0.8) { [weak self] in self?.typingID = nil }
        changed()
        return done
    }

    /// Where so many new lines go: below the chosen one, or in its place if that is blank. Nil if
    /// the sheet has no room for them.
    func place(forLines count: Int) -> Range<Int>? {
        let chosen = (editor?.id ?? selectedID).flatMap(index) ?? entries.count - 1
        let replaces = entries[chosen].isBlank
        guard entries.count + count - (replaces ? 1 : 0) <= SheetModel.maxLines else { return nil }
        return replaces ? chosen..<chosen + 1 : chosen + 1..<chosen + 1
    }

    /// Return: what follows the cursor goes to a new line below, which gets the cursor. In a
    /// fraction, a root and so on, or with something selected, nothing is taken apart: there is
    /// just a new line.
    func newLine() {
        guard let editor, let i = index(of: editor.id) else { return }
        let halves = editor.state.selection.isEmpty ? editor.split() : nil
        let splits = halves.map { !$0.behind.isEmpty } ?? false
        if !splits {
            if i + 1 < entries.count && entries[i + 1].isEmpty {
                requestFocus(entries[i + 1].id, caret: .end)  // the empty line below is used
                return
            }
            if entries[i].text.isEmpty && i == entries.count - 1 { return }  // already a new line
        }
        guard entries.count < SheetModel.maxLines else {
            NSSound.beep()
            return
        }
        remember("New Line")
        if splits, let halves, halves.before.isEmpty {
            // At the start of a line, an empty line goes above it, and the line keeps its color.
            entries.insert(Entry(id: takeID(), text: ""), at: i)
            changed()
            requestFocus(editor.id, caret: .start)
            return
        }
        if splits, let halves { entries[i].text = halves.before }
        let new = Entry(id: takeID(), text: splits ? halves?.behind ?? "" : "")
        entries.insert(new, at: i + 1)
        changed()
        requestFocus(new.id, caret: .start)
    }

    /// ↑ and ↓ (and Tab): the cursor goes to the line above or below. False if there is none.
    func moveFocus(by step: Int, caret: CaretTarget) -> Bool {
        guard let i = editor.flatMap({ index(of: $0.id) }), entries.indices.contains(i + step)
        else { return false }
        let line = entries[i + step]
        // Into a table from above to its first row, and from below to its last one.
        requestFocus(line.id, caret: line.table == nil ? caret : step > 0 ? .start : .end)
        return true
    }

    /// ⌘↑ and ⌘↓: the first and the last line.
    func moveToEdge(first: Bool) {
        guard let line = first ? entries.first : entries.last else { return }
        requestFocus(line.id, caret: first ? .start : .end)
    }

    /// Backspace at the start of a line: an empty line goes away, another one joins the line above.
    /// False if nothing happens.
    func backspaceAtStart() -> Bool {
        guard let id = editor?.id, let i = index(of: id), i > 0 else { return false }
        let above = entries[i - 1]
        if entries[i].text.isEmpty {
            if i < entries.count - 1 {  // the last line stays; only the cursor goes up
                remember("Delete Line")
                entries.remove(at: i)
                changed()
            }
            requestFocus(above.id, caret: .end)
            return true
        }
        if above.table != nil {  // a line cannot join a table
            requestFocus(above.id, caret: .end)
            return true
        }
        if above.text.isEmpty {
            remember("Delete Line")
            entries.remove(at: i - 1)
            changed()
            requestFocus(id, caret: .start)
            return true
        }
        return join(i)
    }

    /// Delete (fn-Backspace) at the end of a line: the line below joins it. False if there is none.
    func deleteAtEnd() -> Bool {
        guard let id = editor?.id, let i = index(of: id), i + 1 < entries.count,
            entries[i + 1].table == nil
        else { return false }
        guard entries[i + 1].text.isEmpty else { return join(i + 1) }
        if i + 1 == entries.count - 1 { return false }
        remember("Delete Line")
        entries.remove(at: i + 1)
        changed()
        requestFocus(id, caret: .end)
        return true
    }

    /// Line `i` goes behind the end of the line above it. False if that line would be too long.
    private func join(_ i: Int) -> Bool {
        let above = LineEditor(id: entries[i - 1].id, text: entries[i - 1].text)
        above.takeNames(from: sheet, line: i - 1)
        guard above.paste(entries[i].text, caretBehind: false) else {
            NSSound.beep()
            return false
        }
        remember("Join Lines")
        entries[i - 1].text = above.state.text
        entries.remove(at: i)
        changed()
        requestFocus(above.id, caret: .place(above.state.caret))
        return true
    }

    /// Text from the pasteboard goes where the cursor is. Of several lines, the first one does, the
    /// others become lines below it, and what was behind the cursor goes behind the last one.
    /// Columns of numbers become a table.
    func paste(_ text: String) {
        if editor != nil, let pasted = PastedColumns.table(text) { return addTable(pasted) }
        var pieces = text.split(omittingEmptySubsequences: false, whereSeparator: \.isNewline)
            .map(String.init)
        while pieces.count > 1 && pieces.last?.allSatisfy(\.isWhitespace) == true {
            pieces.removeLast()
        }
        guard let editor, let i = index(of: editor.id), let first = pieces.first else { return }
        if pieces.count == 1 {
            if !edit("Paste", { $0.paste(first) }) { NSSound.beep() }
            return
        }
        let room = max(1, SheetModel.maxLines - entries.count + 1)
        var fits = pieces.count <= room
        remember("Paste")
        if !editor.state.selection.isEmpty { _ = editor.perform(CalcEditorErase) }
        let behind = editor.split()?.behind ?? ""
        if !behind.isEmpty {
            _ = editor.perform(CalcEditorSelectToEnd)
            _ = editor.perform(CalcEditorErase)
        }
        fits = editor.paste(first) && fits
        entries[i].text = editor.state.text
        var added = pieces.prefix(room).dropFirst().map { Entry(id: takeID(), text: $0) }
        var target = editor.id
        var caret = editor.state.caret
        if let last = added.popLast() {
            let editor = LineEditor(id: last.id, text: last.text)
            if !behind.isEmpty { fits = editor.paste(behind, caretBehind: false) && fits }
            target = last.id
            caret = editor.state.caret
            added.append(Entry(id: last.id, text: editor.state.text))
        }
        entries.insert(contentsOf: added, at: i + 1)
        changed()
        requestFocus(target, caret: .place(caret))
        if !fits { NSSound.beep() }
    }

    /// "Copied" beside line `id`, or beside the buttons of the graph, for a second.
    func showCopied(_ id: Int) {
        copiedEnd?.cancel()
        copiedID = id
        copiedEnd = onMain(after: 1) { [weak self] in self?.copiedID = nil }
    }

    // MARK: Lines

    /// The buttons under a line such as y = m x + b: lines m = 1 and b = 1 above it.
    func define(_ names: [String], before id: Int) {
        guard let i = index(of: id), !names.isEmpty else { return }
        guard entries.count + names.count <= SheetModel.maxLines else {
            NSSound.beep()
            return
        }
        remember(names.count == 1 ? "Add Slider" : "Add Sliders")
        entries.insert(contentsOf: names.map { Entry(id: takeID(), text: "\($0) = 1") }, at: i)
        changed()
    }

    func remove(_ id: Int) {
        guard let i = index(of: id) else { return }
        remember("Delete Line")
        entries.remove(at: i)
        changed()
    }

    func clear() {
        guard entries.contains(where: { !$0.isEmpty }) || axisNames != AxisNames() else { return }
        remember("Clear Sheet")
        entries = []
        axisNames = AxisNames()
        changed()
        if let first = entries.first { requestFocus(first.id, caret: .end) }
    }

    // MARK: Angles

    func setDegrees(_ on: Bool) {
        guard degrees != on else { return }
        remember("Angle Mode")
        degrees = on
        changed()
    }

    /// The same as a part of another step.
    func setUnit(degrees on: Bool) { if degrees != on { degrees = on } }

    /// What a line says about a result that is most likely not what was meant, "30 radians, not
    /// 30°", unless the user closed it.
    func hint(for i: Int) -> LineHint? {
        closedHints.contains(entries[i].id) ? nil : lines[i].hint
    }

    /// A button of a hint: sin(30) becomes sin(30°), and u · v becomes dot(u, v), or cross(u, v)
    /// with the `other` one.
    func writeHint(_ id: Int, other: Bool = false) {
        guard let i = index(of: id), i < lines.count, let hint = lines[i].hint else { return }
        let written = other ? hint.otherWritten : hint.written
        guard !written.isEmpty else { return }
        let atEnd = editor?.id == id && editor?.state.isAtEnd == true
        remember("Correction")
        entries[i].text = written
        changed()
        if atEnd { requestFocus(id, caret: .end) }
    }

    /// The button "Write 1000" beside a message: what is wrong in the line, 1,000, becomes that.
    func correct(_ id: Int) {
        guard let i = index(of: id), i < lines.count, !lines[i].problem.instead.isEmpty,
            let wrong = SheetModel.range(of: lines[i].problem.bytes, in: entries[i].text)
        else { return }
        let atEnd = editor?.id == id && editor?.state.isAtEnd == true
        remember("Correction")
        entries[i].text.replaceSubrange(wrong, with: lines[i].problem.instead)
        changed()
        if atEnd { requestFocus(id, caret: .end) }
    }

    /// The × of a hint: this line shows none again.
    func closeHint(_ id: Int) {
        closedHints.insert(id)
        scheduleSave()
    }

    // MARK: Derivatives

    /// The line that ⌘D works on: the line with the cursor if it has a curve; from an empty line,
    /// the nearest curve above it, which was most likely just typed; otherwise the chosen line.
    var curveSource: Int? { source(where: \.hasDerivative) }

    func source(where suits: (LineInfo) -> Bool) -> Int? {
        let count = min(entries.count, lines.count)
        if let id = editor?.id, let i = index(of: id), i < count {
            if suits(lines[i]) { return id }
            if entries[i].text.allSatisfy(\.isWhitespace) {
                return (0..<i).last { suits(lines[$0]) }.map { entries[$0].id }
            }
            return nil
        }
        if let id = selectedID, let i = index(of: id), i < count, suits(lines[i]) { return id }
        return nil
    }

    /// What ⌘D adds below a line with a curve: f'(x), y' below y = x^2, (x^2)' below x^2. The line
    /// itself stays as it is. Nil for a line without a curve.
    func derivativeText(for id: Int) -> String? {
        guard let i = index(of: id), i < lines.count, lines[i].hasDerivative else { return nil }
        return sheet.derivativeText(i)
    }

    /// ⌘D: adds the derivative of a line below it.
    func addDerivative(of id: Int? = nil) {
        guard let id = id ?? curveSource, let i = index(of: id),
            let text = derivativeText(for: id)
        else {
            NSSound.beep()
            return
        }
        add(text, below: i, step: "Add Derivative")
    }

    /// Adds a line that uses the curve of line `i` below it, and gives it the cursor; one step to
    /// undo. If the same line is on the sheet already, the cursor goes there, and the graph shows
    /// it if it was hidden; the y' of another y = … is not the same. `fit` is that of the new line:
    /// v = m1 t + b1 is the same as v = m t + b if both fit it to the same column. Returns the
    /// line, or nil if the sheet is full.
    @discardableResult
    func add(
        _ text: String, below i: Int, step: String, caret: CaretTarget = .end, fit: FitInfo? = nil
    ) -> Int? {
        let y = lines[safe: i]?.yLine ?? i
        if let there = entries.indices.first(where: { k in
            let line = lines[safe: k]
            if let fit, line?.fit?.isSame(as: fit) == true { return true }
            return SheetModel.compact(entries[k].text) == SheetModel.compact(text)
                && (line?.yLine ?? y) == y && line?.fit?.table == fit?.table
        }) {
            if entries[there].hidden && lines[safe: there]?.probability == nil {
                toggleHidden(entries[there].id)
            }
            requestFocus(entries[there].id, caret: caret)
            return entries[there].id
        }
        guard entries.count < SheetModel.maxLines else {
            NSSound.beep()
            return nil
        }
        remember(step)
        let new = Entry(id: takeID(), text: text)
        entries.insert(new, at: i + 1)
        changed()
        requestFocus(new.id, caret: caret)
        return new.id
    }

    // MARK: Integrals

    /// The line that ⌘I works on: a curve, for its integral, or X ~ N(100, 15), for a P( ).
    var areaSource: Int? { source { $0.hasDerivative || $0.distribution != nil } }
    var areaIsProbability: Bool {
        areaSource.flatMap(index).flatMap { lines[safe: $0]?.distribution } != nil
    }

    /// ⌘I
    func addArea() {
        guard let id = areaSource else { return NSSound.beep() }
        if areaIsProbability { addProbability(of: id) } else { addIntegral(of: id) }
    }

    /// What the integral that ⌘I adds below a line integrates: f(x), y, or x^2 - 2 for a curve
    /// without a name. Nil for a line without a curve.
    func integrandText(for id: Int) -> String? {
        guard let i = index(of: id), i < lines.count, lines[i].hasDerivative else { return nil }
        return sheet.integrandText(i)
    }

    /// Adds the integral of a line's curve below it. Its lower end is selected, so that typing
    /// replaces it, and a line under it says where the ends come from.
    func addIntegral(of id: Int? = nil) {
        guard let id = id ?? curveSource, let i = index(of: id), let text = integrandText(for: id)
        else {
            NSSound.beep()
            return
        }
        let line = { (ends: Ends) in
            "∫(\(text), \(SheetModel.endText(ends.from)), \(SheetModel.endText(ends.to)))"
        }
        let ends = ends(of: i, line)
        guard let new = add(line(ends), below: i, step: "Add Integral", caret: .lowerEnd),
            let k = index(of: new)
        else { return }
        let decimal = lines[safe: k]?.decimal ?? true
        let from = NumberText.exact(ends.from, unless: decimal)
        let to = NumberText.exact(ends.to, unless: decimal)
        let why =
            ends.areZeros
            ? "From the zero \(from) to the zero \(to)." : "From \(from) to \(to), to begin with."
        endsHint = EndsHint(
            id: new, text: entries[k].text,
            message: why
                + (hasGraph
                    ? " Type other ends, or drag the edges on the graph." : " Type other ends."))
    }

    /// The two ends of an integral that ⌘I adds.
    private struct Ends {
        var from: Double
        var to: Double
        var areZeros: Bool
        var middle: Double { (from + to) / 2 }
    }

    /// The ends for the curve of line `i`: two zeros next to each other, the pair nearest to the
    /// middle of the graph; or else 0 and 1, or other whole numbers next to each other. The first of
    /// these for which `line`, the text of the integral, has a value.
    private func ends(of i: Int, _ line: (Ends) -> String) -> Ends {
        let plane = viewport.plane
        let xs = plane.xRange(in: graphSize)
        /// The nearest to the middle first; of two that are as near, the right one.
        func pairs(_ numbers: [Double], areZeros: Bool) -> [Ends] {
            let width = xs.upperBound - xs.lowerBound
            let middle = xs.lowerBound + width * 0.500001
            return zip(numbers, numbers.dropFirst())
                .map { Ends(from: $0, to: $1, areZeros: areZeros) }
                .filter { sheet.value(i, at: $0.middle).isFinite }
                .sorted { abs($0.middle - middle) < abs($1.middle - middle) }
        }
        let zeros = pairs(
            stops(for: i, kinds: [CalcPointZero], plane: plane, size: graphSize), areZeros: true)
        // Where 1 is too short on the graph, the numbers along the axis: 0 and 90, in degrees
        let step =
            plane.scaleX >= 30 ? 1 : gridSteps(scale: plane.scaleX, degrees: xInDegrees).major
        let numbers = pairs(multiples(of: step, in: xs), areZeros: false)
        let first = numbers.filter { $0.from == 0 }
        var typed = typed
        typed.insert([""], below: i)
        let best = (zeros.prefix(6) + first + numbers.prefix(6)).first {
            typed.texts[i + 1] = line($0)
            let tried = Sheet(typed).lines[safe: i + 1]
            return tried.map { $0.message.isEmpty && !$0.resultText.isEmpty } ?? false
        }
        return best ?? Ends(from: 0, to: step, areZeros: false)
    }

    /// The x of the points of line `i` that the graph shows, sorted: of its curve, or of what its
    /// integral integrates.
    private func stops(
        for i: Int, kinds: [CalcPointKind]? = nil, plane: Plane, size: CGSize
    ) -> [Double] {
        let xs = plane.xRange(in: size)
        return sheet.points(
            of: [i], crossing: [], from: xs.lowerBound, to: xs.upperBound,
            count: min(max(Int(size.width * 1.5), 30), 3000),
            yScale: Double(size.height) / plane.scaleY
        )
        .filter { kinds?.contains($0.kind) ?? true }.map(\.x).sorted()
    }

    /// An end at a point of the graph, as it is written in the line: exactly if it can be,
    /// as sqrt(2) or -pi/2, otherwise with 10 digits.
    static func endText(_ x: Double) -> String {
        if let exact = Sheet.exactInput(x) { return exact }
        let text = String(format: "%.10g", x)
        return text == "-0" ? "0" : text
    }

    /// An edge of a shaded area is pressed: dragging it changes that end of the integral or P( ). It
    /// stops at the zeros, maxima and minima of what is integrated, and at the points the graph
    /// marks.
    func edgeDragStarted(_ id: Int, end: IntegralEnd, plane: Plane, size: CGSize) {
        guard let i = index(of: id), i < lines.count else { return }
        var stops = points.marks(of: self, plane: plane, size: size).map(\.x)
        if lines[i].integral != nil { stops += self.stops(for: i, plane: plane, size: size) }
        edgeDrag = newDrag(of: end, inLine: i, stops: stops)
    }

    private func newDrag(of end: IntegralEnd, inLine i: Int, stops: [Double]) -> EdgeDrag? {
        let bytes: Range<Int>
        if let integral = lines[i].integral {
            bytes = end == .from ? integral.fromBytes : integral.toBytes
        } else if let probability = lines[i].probability {
            bytes = end == .from ? probability.fromBytes : probability.toBytes
        } else {
            return nil
        }
        let text = entries[i].text
        guard let range = SheetModel.range(of: bytes, in: text) else { return nil }
        return EdgeDrag(
            id: entries[i].id, end: end, before: String(text[..<range.lowerBound]),
            after: String(text[range.upperBound...]), stops: stops)
    }

    /// The dragged end moves to x on the graph: the number in the line changes. One drag is one
    /// step to undo.
    func dragEdge(to x: Double, scale: Double) {
        guard var drag = edgeDrag, let i = index(of: drag.id) else { return }
        let probability = lines[safe: i]?.probability
        if !drag.remembered, let other = probability?.end(toward: x), other != drag.end,
            let new = newDrag(of: other, inLine: i, stops: drag.stops)
        {
            drag = new
            edgeDrag = new
        }
        let end =
            probability?.numberText(of: drag.end, at: x, stops: drag.stops, scale: scale)
            ?? SheetModel.edgeText(x, stops: drag.stops, scale: scale)
        let new = drag.before + end + drag.after
        guard new != entries[i].text else { return }
        if !drag.remembered {
            remember(probability == nil ? "Drag Integral" : "Drag Probability")
            edgeDrag?.remembered = true
        }
        entries[i].text = new
        changed()
    }

    func edgeDragEnded() { edgeDrag = nil }

    /// The text for an end dragged to x: a stop within 8 points of it, exactly if it can be
    /// (sqrt(3)); otherwise x rounded to a neat number that is at least 3 points on the graph from
    /// the next one: 1.25 when one unit is 72 points.
    static func edgeText(_ x: Double, stops: [Double], scale: Double) -> String {
        if let stop = stops.min(by: { abs($0 - x) < abs($1 - x) }), abs(stop - x) * scale <= 8 {
            return endText(stop)
        }
        return neatText(x, scale: scale)
    }

    static func neatText(_ x: Double, scale: Double) -> String {
        let wanted = 3 / scale
        let power = pow(10, floor(log10(wanted)))
        let step = [1.0, 2, 5, 10].map { $0 * power }.first { $0 >= wanted * 0.999 } ?? 10 * power
        let decimals = max(0, Int(-floor(log10(step) + 1e-9)))
        return NumberText.trimmed(String(format: "%.*f", decimals, (x / step).rounded() * step))
    }
    static func neat(_ x: Double, scale: Double) -> Double {
        Double(neatText(x, scale: scale)) ?? x
    }

    /// The part of `text` from UTF-8 byte `bytes.lowerBound` up to `bytes.upperBound`, if those
    /// are where characters start.
    static func range(of bytes: Range<Int>, in text: String) -> Range<String.Index>? {
        let utf8 = text.utf8
        guard !bytes.isEmpty, bytes.lowerBound >= 0, bytes.upperBound <= utf8.count else {
            return nil
        }
        guard
            let start = utf8.index(utf8.startIndex, offsetBy: bytes.lowerBound)
                .samePosition(in: text),
            let end = utf8.index(utf8.startIndex, offsetBy: bytes.upperBound)
                .samePosition(in: text)
        else { return nil }
        return start..<end
    }

    /// The text without spaces, with ' for each kind of prime: f′(x) and f'( x ) are the same.
    static func compact(_ text: String) -> String {
        String(text.filter { !$0.isWhitespace }.map { "′’‘".contains($0) ? "'" : $0 })
    }

    // MARK: Sliders

    /// The slider of line `i`: a line such as a = 3 has one. If its step is pi/6, the line can
    /// become a = pi/6 and still has it.
    func slider(of i: Int) -> SliderSpan? {
        guard i < lines.count, lines[i].value.isFinite else { return nil }
        let kept = entries[i].slider
        guard lines[i].adjustable || (lines[i].constant && kept != nil) else { return nil }
        return SliderSpan(value: lines[i].value, decimal: lines[i].decimal, kept: kept)
    }

    private func slider(ofLine id: Int) -> (i: Int, span: SliderSpan)? {
        guard let i = index(of: id), let span = slider(of: i) else { return nil }
        return (i, span)
    }

    func slideStarted(_ id: Int) {
        stopPlaying()
        sliding = (id, false)
    }
    func slideEnded(_ id: Int) { sliding = nil }

    private func showDragging() {
        let now = sliding != nil || edgeDrag != nil
        guard dragging != now else { return }
        dragging = now
        // The graph stood still so far, also if the numbers of a table moved out of it.
        if !now && !viewport.moved { standardView() }
    }

    /// The slider of a line moved: the number after = changes. One drag is one step to undo.
    func slide(_ id: Int, to value: Double) {
        guard let (i, span) = slider(ofLine: id) else { return }
        let new = SheetModel.text(entries[i].text, withValue: span.text(at: value))
        guard new != entries[i].text else { return }
        if sliding?.id != id || sliding?.remembered != true {
            remember("Slider")
            sliding = (id, true)
        }
        move(i, to: new, span)
    }

    /// The slider keeps its ends from now on: they stay put under the pointer while it is dragged,
    /// also when the value gets small.
    private func move(_ i: Int, to text: String, _ span: SliderSpan) {
        entries[i].text = text
        var kept = entries[i].slider ?? SliderSettings()
        (kept.low, kept.high) = (span.low, span.high)
        entries[i].slider = kept
        changed()
    }

    /// The line with another number after the =, which it must have.
    private static func text(_ line: String, withValue value: String) -> String {
        guard let equals = line.firstIndex(where: { $0 == "=" || $0 == "＝" }) else { return line }
        let spaces = line[line.index(after: equals)...].prefix(while: { $0 == " " })
        return line[...equals] + spaces + value
    }

    /// ⌥↑ and ⌥↓ in a line with a slider: one step up or down. Pressed again within a second, it is
    /// the same step to undo. False if the line has no slider.
    func nudge(up: Bool) -> Bool {
        guard let id = editor?.id, let (i, span) = slider(ofLine: id) else { return false }
        stopPlaying()
        guard let value = span.text(after: lines[i].value, up: up) else { return true }  // the end
        let now = ProcessInfo.processInfo.systemUptime
        let goesOn = nudged.map { $0.id == id && now - $0.at < 1 } ?? false
        if !goesOn { remember("Slider") }
        nudged = (id, now)
        move(i, to: SheetModel.text(entries[i].text, withValue: value), span)
        return true
    }

    enum SliderPart: Int { case low, high, step }

    /// Another end or step was typed for the slider of a line. A value that is outside then goes to
    /// the end nearest to it. False if the text is no such number.
    func setSlider(_ part: SliderPart, of id: Int, to text: String) -> Bool {
        guard let (i, span) = slider(ofLine: id) else { return true }
        let isEmpty = text.allSatisfy(\.isWhitespace)
        var kept = entries[i].slider ?? SliderSettings()
        var value = lines[i].value
        if part == .step {
            let step = TypedNumber(text, degrees: degrees)
            guard isEmpty || step.map({ $0.value > 0 && $0.value <= span.width }) == true else {
                return false
            }
            kept.step = step
        } else {
            if isEmpty { return true }  // the end stays as it was
            guard let end = TypedNumber(text, degrees: degrees) else { return false }
            var (low, high) = part == .low ? (end, span.high) : (span.low, end)
            // Beyond the other end, it takes that one along: from −10…10 to 20…30, one end is
            // typed after the other.
            if low.value >= high.value {
                if part == .low { high = TypedNumber(end.value + span.width) }
                if part == .high { low = TypedNumber(end.value - span.width) }
            }
            (kept.low, kept.high, kept.isTyped) = (low, high, true)
            value = min(max(value, low.value), high.value)
        }
        guard kept != entries[i].slider else { return true }
        stopPlaying()
        remember(part == .step ? "Slider Step" : "Slider Range")
        entries[i].slider = kept
        if value != lines[i].value {
            let end = value == kept.low?.value ? kept.low : kept.high
            entries[i].text = SheetModel.text(entries[i].text, withValue: end?.text ?? "")
        }
        changed()
        return true
    }

    /// ▶ and ⏸: the slider of a line goes back and forth by itself, until it is clicked again, or
    /// until something is typed, dragged or undone. All of that is one step to undo.
    func play(_ id: Int) {
        let wasPlaying = playingID == id
        stopPlaying()
        guard !wasPlaying, let (i, span) = slider(ofLine: id) else { return }
        sliding = (id, false)
        playingID = id
        // From where it is, up first; at the right end, down.
        let place = (lines[i].value - span.low.value) / span.width
        playOn(from: place, since: ProcessInfo.processInfo.systemUptime)
    }

    private func playOn(from start: Double, since begin: TimeInterval) {
        guard let id = playingID, let (_, span) = slider(ofLine: id) else { return stopPlaying() }
        let now = ProcessInfo.processInfo.systemUptime
        slide(id, to: span.place(after: now - begin, from: start))
        // 60 times a second, or as often as the sheet can be calculated and still takes clicks.
        let took = ProcessInfo.processInfo.systemUptime - now
        playTimer = onMain(after: max(1.0 / 60, took)) { [weak self] in
            self?.playOn(from: start, since: begin)
        }
    }

    func stopPlaying() {
        guard playingID != nil else { return }
        playTimer?.cancel()
        playTimer = nil
        playingID = nil
        sliding = nil
    }

    // MARK: Focus and selection

    /// Where the cursor of the sheet is.
    var cursor: CursorPlace? {
        if let editor { return CursorPlace(id: editor.id, caret: .place(editor.state.caret)) }
        return chosenCells.map { CursorPlace(id: $0.table, caret: .cells($0)) }
    }

    func requestFocus(_ id: Int, caret: CaretTarget) {
        guard let i = index(of: id) else { return }
        if entries[i].table != nil {
            stopEditing()
            chooseCell(for: caret, of: id)
        } else {
            edit(id)
            switch caret {
            case .start: editor?.putCaret(at: 0)
            case .place(let place): editor?.putCaret(at: place)
            case .lowerEnd: _ = editor?.perform(CalcEditorSelectLowerEnd)
            case .firstNumber: _ = editor?.perform(CalcEditorSelectFirstNumber)
            case .lastNumber: _ = editor?.perform(CalcEditorSelectLastNumber)
            case .firstBox:
                editor?.putCaret(at: 0)
                _ = editor?.perform(CalcEditorNextBox)
            // Only the view knows which place is the nearest to an x.
            default: editor?.putCaret(at: editor?.state.row.end ?? 0)
            }
        }
        serial += 1
        focusRequest = FocusRequest(id: id, caret: caret, serial: serial)
        if selectedID != id { selectedID = id }
    }

    func focusRequestDone() { focusRequest = nil }

    /// The cursor goes nowhere.
    func dropFocusRequest() {
        if let id = focusRequest?.id, focusedID != id {
            if editor?.id == id { stopEditing() }
            if chosenCells?.table == id { chosenCells = nil }
        }
        focusRequest = nil
    }

    /// The line `id` is the one that is edited from now on.
    private func edit(_ id: Int) {
        if chosenCells != nil { chosenCells = nil }
        guard editor?.id != id else { return }
        stopEditing()
        guard let i = index(of: id) else { return }
        editor = LineEditor(id: id, text: entries[i].text)
        editor?.takeNames(from: sheet, line: i)
    }

    /// The view of a line or a table got the keyboard, by a click or by a request.
    func fieldBegan(_ id: Int) {
        if index(of: id).map({ entries[$0].table != nil }) == true {
            stopEditing()
            if chosenCells?.table != id { chooseCell(for: .start, of: id) }
        } else {
            edit(id)
        }
        if focusedID != id { focusedID = id }
        if selectedID != id { selectedID = id }
    }

    func fieldEnded(_ id: Int) {
        if editor?.id == id && focusRequest?.id != id { stopEditing() }
        if chosenCells?.table == id && focusRequest?.id != id { chosenCells = nil }
        if focusedID == id { focusedID = nil }
        if typingID == id { typingID = nil }
    }

    /// The cursor leaves its line: the gray parentheses are there now, as if they were typed. That
    /// is no step to undo.
    private func stopEditing() {
        closeNames()
        if editedID != nil { editedID = nil }
        guard let editor else { return }
        self.editor = nil
        guard let i = index(of: editor.id), editor.state.text == entries[i].text else { return }
        _ = editor.perform(CalcEditorFinish)
        guard editor.state.text != entries[i].text else { return }
        entries[i].text = editor.state.text
        changed()
    }

    func select(_ id: Int?) {
        if selectedID != id { selectedID = id }
    }

    // MARK: Undo

    func undo() {
        guard let last = undoStack.last else { return }
        undoStack.removeLast(min(last.together, undoStack.count - 1))
        let step = undoStack.removeLast()  // the first of those that are undone together
        redoStack.append(now(step.name))
        restore(step)
    }

    func redo() {
        guard let step = redoStack.popLast() else { return }
        undoStack.append(now(step.name))
        restore(step)
    }

    /// The sheet as it is. `before` is the editor as it was, if it has changed already.
    private func now(_ name: String, editor before: LineEditor? = nil, together: Int = 0) -> Step {
        let editor = before ?? self.editor.map(LineEditor.init(copyOf:))
        return Step(
            name: name, entries: entries, degrees: degrees, axes: axisNames, editor: editor,
            cells: chosenCells, together: together)
    }

    func remember(_ name: String, editor before: LineEditor? = nil, together: Int = 0) {
        undoStack.append(now(name, editor: before, together: together))
        if undoStack.count > SheetModel.undoLimit {
            undoStack.removeFirst(undoStack.count - SheetModel.undoLimit)
        }
        redoStack = []
        lastTyping = nil
        nudged = nil
        showUndoNames()
    }

    /// The last step is taken back as if it had not been, if it has this name: a column that was
    /// only begun.
    func takeBackStep(_ name: String) {
        guard undoStack.last?.name == name else { return }
        restore(undoStack.removeLast())
    }

    private func restore(_ step: Step) {
        stopPlaying()
        sliding = nil
        edgeDrag = nil
        // Whether a long table shows all its rows is nothing to undo.
        let open = entries.reduce(into: [:]) { $0[$1.id] = $1.table?.showsAll }
        entries = step.entries
        for i in entries.indices {
            if let all = open[entries[i].id] { entries[i].table?.showsAll = all }
        }
        if degrees != step.degrees { degrees = step.degrees }
        if axisNames != step.axes { axisNames = step.axes }
        lastTyping = nil
        nudged = nil
        changed()
        showUndoNames()
        if let old = step.editor, let i = index(of: old.id) {
            requestFocus(old.id, caret: .place(old.state.caret))
            // Not only the place of the cursor: after x^2, a + leaves the exponent, but not if the
            // cursor was put there with an arrow or a click. The editor knows that.
            old.takeNames(from: sheet, line: i)
            editor = old
        } else if let cells = step.cells {
            requestFocus(cells.table, caret: .cells(cells))
        }
    }

    private func showUndoNames() {
        if undoName != undoStack.last?.name { undoName = undoStack.last?.name }
        if redoName != redoStack.last?.name { redoName = redoStack.last?.name }
    }

    // MARK: Saving

    func rename(_ title: String) {
        guard title != self.title else { return }
        self.title = title
        scheduleSave()
    }

    /// Nothing is written here, and the sheet has no name.
    var isBlank: Bool { title.isEmpty && entries.allSatisfy(\.isBlank) }

    /// Another sheet comes into the window. What is typed in a field counts, and what moves by itself
    /// stops. Returns false if the sheet cannot be saved.
    @discardableResult
    func leave() -> Bool {
        openCell?.take()
        let place = cursor
        keypad.window?.makeFirstResponder(nil)
        stopEditing()
        stopPlaying()
        closeLists()
        if namedAxis != nil { namedAxis = nil }
        left = place ?? left  // a sheet whose window is closed can leave it once more
        return saveNow()
    }

    /// The sheet is in the window again, with the cursor where it was.
    func comeBack() {
        let last = entries.last.map { CursorPlace(id: $0.id, caret: .end) }
        guard let place = left.flatMap({ index(of: $0.id) == nil ? nil : $0 }) ?? last else {
            return
        }
        requestFocus(place.id, caret: place.caret)
    }

    func scheduleSave() {
        guard storage != nil else { return }
        saveTimer?.cancel()
        saveTimer = onMain(after: 0.5) { [weak self] in self?.saveNow() }
    }

    /// Returns false if it does not work; then `saveFailure` says why until it does.
    @discardableResult
    func saveNow() -> Bool {
        saveTimer?.cancel()
        saveTimer = nil
        guard let storage else { return true }
        let now = saved
        // A sheet that one only looks at keeps its date.
        if now == kept && saveFailure == nil && storage.blocked == nil && storage.exists {
            return true
        }
        do {
            let aside = storage.aside
            try storage.save(now)
            kept = now
            if saveFailure != nil { saveFailure = nil }
            if storage.aside != aside { asideSheet = storage.aside }
            return true
        } catch {
            let reason = error.localizedDescription
            if saveFailure != reason {
                NSLog("Calc could not save the sheet to %@: %@", storage.file.path, "\(error)")
                saveFailure = reason
            }
            return false
        }
    }

    func closeAsideNote() { asideSheet = nil }

    /// Saves on the way out. Returns false if that does not work and lines would be lost: where the
    /// graph was does not count.
    func saveBeforeQuitting() -> Bool {
        saveNow() || (saved.lines == kept?.lines && degrees == kept?.degrees)
    }

    /// For another app, or for the next start of Calc: pasted into a line, they become lines again.
    var allLines: String {
        entries.prefix(saved.lines.count).map { tableText($0.id) ?? $0.text }
            .joined(separator: "\n")
    }

    func copyAllLines() { copy(allLines) }

    /// The sheet as it is saved; empty lines at the end are left out.
    var saved: SavedSheet {
        var kept = entries
        while let last = kept.last, last.isBlank { kept.removeLast() }
        return SavedSheet(
            name: title,
            lines: kept.map {
                SavedLine(
                    text: $0.text, color: $0.color, hidden: $0.hidden ? true : nil,
                    hintClosed: closedHints.contains($0.id) ? true : nil,
                    slider: $0.slider.map(SavedSlider.init),
                    fitsItself: $0.fitsItself ? true : nil,
                    allSolutions: $0.allSolutions ? true : nil,
                    table: $0.table.map(SavedTable.init))
            }, degrees: degrees, view: viewport.moved ? viewport.plane : nil, axes: axisNames)
    }

    // MARK: Calculating

    func changed() {
        closeLists()
        recalculate()
        scheduleSave()
    }

    /// The lists that open over the window
    func closeLists() {
        closeNames()
        closeFormulas()
        closeDistributions()
        closeMatrixSizes()
        keypad.closeFunctions()
    }

    /// The graph shows something else, but no line has changed.
    func drawAgain() {
        version += 1
        scheduleSave()
    }

    /// Calculates all lines again. There is always an empty line at the end to write in.
    private func recalculate() {
        if entries.last.map({ !$0.isBlank }) ?? true {
            entries.append(Entry(id: takeID(), text: ""))
        }
        let typed = typed
        let sheet = Sheet(typed)
        tablePlaces = Dictionary(
            uniqueKeysWithValues: typed.tables.indices.map {
                (entries[typed.tables[$0].line].id, $0)
            })
        var colored = entries
        SheetModel.assignColors(&colored, sheet, tablePlaces)
        // What is written on an emptied line is new, so the graph shows it.
        for i in colored.indices where colored[i].isEmpty {
            if colored[i].hidden { colored[i].hidden = false }
            if colored[i].fitsItself { colored[i].fitsItself = false }
            if colored[i].allSolutions { colored[i].allSolutions = false }
        }
        SheetModel.shadeOne(&colored, sheet.lines, chosen: selectedID)
        if colored != entries { entries = colored }
        self.sheet = sheet
        lines = sheet.lines
        version += 1
        let waves = lines.contains { $0.wave && $0.hasColor }
        xInDegrees = degrees && (waves || (xInDegrees && sheet.usesAngles))
        if !viewport.moved && !dragging { standardView() }
        findLost()
        // The cursor was to come to a line that is gone: ⌘Z twice, faster than the window follows.
        if let id = focusRequest?.id, index(of: id) == nil { focusRequest = nil }
        // A slider that is gone cannot say that its drag has ended.
        if let id = sliding?.id, slider(ofLine: id) == nil {
            stopPlaying()
            sliding = nil
        }
        keepChosenCells()
        if lender != nil { findBorrowed() }
        guard let editor else { return }
        if let i = index(of: editor.id) {
            if editor.state.text != entries[i].text { editor.replace(with: entries[i].text) }
            editor.takeNames(from: sheet, line: i)
        } else {
            self.editor = nil  // its line was deleted
        }
    }

    /// All that the sheet is made of.
    var typed: TypedSheet {
        TypedSheet(
            texts: entries.map(\.text), degrees: degrees, tables: placedTables(),
            fitsItself: Set(entries.indices.filter { entries[$0].fitsItself }),
            allSolutions: Set(entries.indices.filter { entries[$0].allSolutions }))
    }

    /// The tables between the lines. Those that nobody typed in are the same as before.
    private func placedTables() -> [(line: Int, source: TableSource)] {
        var kept: [Int: TableSource] = [:]
        var placed: [(line: Int, source: TableSource)] = []
        for (i, entry) in entries.enumerated() {
            guard let table = entry.table else { continue }
            let old = sources[entry.id].flatMap { $0.isFor(table) ? $0 : nil }
            let source = old ?? TableSource(table)
            kept[entry.id] = source
            placed.append((i, source))
        }
        sources = kept
        return placed
    }

    /// What the sheet would say about table `id` if it were `table`.
    func tried(_ table: TypedTable, for id: Int) -> TableInfo? {
        guard let place = tablePlaces[id] else { return nil }
        var typed = typed
        typed.tables[place].source = TableSource(table)
        return Sheet(typed).tables[place]
    }

    func index(of id: Int) -> Int? { entries.firstIndex { $0.id == id } }

    func takeID() -> Int {
        defer { nextID += 1 }
        return nextID
    }
}
