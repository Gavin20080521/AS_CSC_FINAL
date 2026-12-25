// The lines of the sheet and the state of the window. Every change of the lines goes through here,
// so that each one can be undone and is saved.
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
        var color: Int?  // of its curve; a line keeps its color while it exists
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
        var editor: LineEditor?  // a copy: the line that had the cursor, and where it was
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

    @Published private(set) var entries: [Entry] = []
    @Published private(set) var lines: [LineInfo] = []  // lines[i] is what entries[i] means
    @Published private(set) var degrees = false
    @Published private(set) var focusedID: Int?  // the line with the text cursor
    @Published private(set) var selectedID: Int?  // the line shown as chosen; its curve is thicker
    @Published private(set) var typingID: Int?  // typed in less than a moment ago
    @Published private(set) var focusRequest: FocusRequest?
    @Published private(set) var dragging = false  // a slider or an end of an integral
    /// The line with the cursor. It is this one as soon as the cursor is asked to go there, before
    /// the view of the line has the keyboard: keys that are typed fast, right after Return, are for
    /// the new line. `entries` gets its text after each key.
    private(set) var editor: LineEditor?
    /// The names offered for the letters before the cursor. Every change of the sheet and of the
    /// cursor closes the list; after a letter there is a new one.
    @Published private(set) var names: NameList?
    /// Where the letters begin whose list was closed with Esc: none opens for them again.
    private var declined: Int?
    @Published private(set) var undoName: String?
    @Published private(set) var redoName: String?

    let viewport = Viewport()
    let curves = CurveCache()
    let points = PointCache()
    let shades = ShadeCache()
    private(set) var sheet = Sheet(texts: [], degrees: false)
    private(set) var version = 0  // counts the calculations, for CurveCache
    /// x on the graph is an angle in degrees: angles are in degrees, and a curve such as sin(x) is
    /// drawn. It stays so while that line is typed and has no curve for a moment.
    private(set) var xInDegrees = false
    /// The size of the graph, for its standard view, and for the zoom commands, which have no
    /// pointer to zoom at.
    var graphSize = CGSize(width: 760, height: 720) {
        didSet { if graphSize != oldValue && !viewport.moved { standardView() } }
    }
    /// The lines whose hint about angles was closed: they show none again, also after Undo.
    @Published private(set) var closedHints: Set<Int> = []
    /// Why the sheet cannot be saved; nil while it can.
    @Published private(set) var saveFailure: String?

    private let storage: Storage?
    private var nextID = 1
    private var serial = 0
    private var undoStack: [Step] = []
    private var redoStack: [Step] = []
    /// If the last steps are changes by typing in one line: which line, and how many steps.
    private var lastTyping: (id: Int, count: Int)?
    private var sliding: (id: Int, remembered: Bool)? { didSet { showDragging() } }
    /// An end of a shaded integral being dragged on the graph: its line, the text before and after
    /// the end, the x where it stops (the points of the graph near it), and whether the drag is a
    /// step to undo yet.
    private var edgeDrag:
        (id: Int, before: String, after: String, stops: [Double], remembered: Bool)?
    { didSet { showDragging() } }
    private var sliderRanges: [Int: ClosedRange<Double>] = [:]
    private var typingTimer: DispatchWorkItem?
    private var saveTimer: DispatchWorkItem?
    /// The sheet as it was saved last, or as the window opened with it.
    private var kept: SavedSheet?
    private var observers: [NSObjectProtocol] = []

    /// The saved sheet from `storage`, or `texts` if given (they are not saved until they change).
    init(storage: Storage?, texts: [String]? = nil) {
        self.storage = storage
        if texts == nil, let saved = storage?.load() {
            entries = saved.lines.map { line in
                let color = line.color.flatMap { (0..<Theme.curveCount).contains($0) ? $0 : nil }
                return Entry(id: takeID(), text: line.text, color: color)
            }
            closedHints = Set(
                zip(entries, saved.lines).filter { $1.hintClosed == true }.map(\.0.id))
            degrees = saved.degrees ?? false
            if let view = saved.view { viewport.plane = view.clamped() }
        } else {
            entries = (texts ?? SheetModel.welcome).map { Entry(id: takeID(), text: $0) }
        }
        recalculate()
        if let last = entries.last { requestFocus(last.id, caret: .end) }
        viewport.changed = { [weak self] in self?.scheduleSave() }
        kept = saved
        guard let storage else { return }
        saveFailure = storage.blocked?.localizedDescription
        observe(NSApplication.willTerminateNotification) { $0.saveNow() }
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
        sliderRanges[id] = nil
        if typingID != id { typingID = id }
        typingTimer?.cancel()
        typingTimer = onMain(after: 0.8) { [weak self] in self?.typingID = nil }
        changed()
        return done
    }

    /// Return: what follows the cursor goes to a new line below, which gets the cursor. In a
    /// fraction, a root and so on, or with something selected, nothing is taken apart: there is
    /// just a new line.
    func newLine() {
        guard let editor, let i = index(of: editor.id) else { return }
        let halves = editor.state.selection.isEmpty ? editor.split() : nil
        let splits = halves.map { !$0.behind.isEmpty } ?? false
        if !splits {
            if i + 1 < entries.count && entries[i + 1].text.isEmpty {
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
        requestFocus(entries[i + step].id, caret: caret)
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
        guard let id = editor?.id, let i = index(of: id), i + 1 < entries.count else {
            return false
        }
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
    func paste(_ text: String) {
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

    /// A result, as a right click on it copies it: "3√2" or "4.242640687" (step 20).
    func copy(_ text: String) {
        LineView.pasteboard.clearContents()
        LineView.pasteboard.setString(text, forType: .string)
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
        guard entries.contains(where: { !$0.text.isEmpty }) else { return }
        remember("Clear Sheet")
        entries = []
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

    /// What a line shows about its angles, "30 radians, not 30°", unless the user closed it.
    func angleHint(for i: Int) -> AngleHint? {
        closedHints.contains(entries[i].id) ? nil : lines[i].angleHint
    }

    /// The button "Write 30°" of a hint: sin(30) becomes sin(30°).
    func writeDegrees(_ id: Int) {
        guard let i = index(of: id), i < lines.count, let hint = lines[i].angleHint,
            !hint.written.isEmpty
        else { return }
        let atEnd = editor?.id == id && editor?.state.isAtEnd == true
        remember("Write Degrees")
        entries[i].text = hint.written
        changed()
        if atEnd { requestFocus(id, caret: .end) }
    }

    /// The × of a hint: this line shows none again.
    func closeHint(_ id: Int) {
        closedHints.insert(id)
        scheduleSave()
    }

    // MARK: Derivatives

    /// What ⌘D does for a line: the line it adds below, and the line's own new text if its curve
    /// needs a name first (x^2 becomes f(x) = x^2, so that f'(x) can say whose derivative it is).
    struct DerivativePlan: Equatable {
        var renamed: String?
        var added: String  // f'(x)
    }

    static let maxDerivativeOrder = 9  // as in libs/sheet (kMaxDerivativeOrder)

    /// The line that ⌘D and ⌘I work on: the line with the cursor if it has a curve; from an empty
    /// line, the nearest curve above it, which was most likely just typed; otherwise the chosen
    /// line.
    var curveSource: Int? {
        let count = min(entries.count, lines.count)
        if let id = editor?.id, let i = index(of: id), i < count {
            if lines[i].hasCurve { return id }
            if entries[i].text.allSatisfy(\.isWhitespace) {
                return (0..<i).last { lines[$0].hasCurve }.map { entries[$0].id }
            }
            return nil
        }
        if let id = selectedID, let i = index(of: id), i < count, lines[i].hasCurve { return id }
        return nil
    }

    func derivativePlan(for id: Int) -> DerivativePlan? {
        guard let i = index(of: id), i < lines.count, lines[i].hasCurve else { return nil }
        let line = lines[i]
        if line.kind == .function && !line.name.isEmpty {
            return DerivativePlan(added: line.name + "'(x)")
        }
        let body = SheetModel.curveBody(entries[i].text)
        if let (name, order) = call(in: body) {  // f(x), f'(x) or y = f(x)
            guard order < SheetModel.maxDerivativeOrder else { return nil }
            return DerivativePlan(added: name + String(repeating: "'", count: order + 1) + "(x)")
        }
        let name = freeName()  // x^2 or y = sin(x): sin'(x) cannot be written
        return DerivativePlan(renamed: "\(name)(x) = \(body)", added: name + "'(x)")
    }

    /// ⌘D: adds the derivative of a line below it and gives it the cursor; one step to undo. If
    /// the derivative is on the sheet already, the cursor goes there.
    func addDerivative(of id: Int? = nil) {
        guard let id = id ?? curveSource, let i = index(of: id),
            let plan = derivativePlan(for: id)
        else {
            NSSound.beep()
            return
        }
        let added = SheetModel.compact(plan.added)
        if let there = entries.first(where: { SheetModel.compact($0.text) == added }) {
            requestFocus(there.id, caret: .end)
            return
        }
        guard entries.count < SheetModel.maxLines else {
            NSSound.beep()
            return
        }
        remember("Add Derivative")
        if let renamed = plan.renamed { entries[i].text = renamed }
        let new = Entry(id: takeID(), text: plan.added)
        entries.insert(new, at: i + 1)
        changed()
        requestFocus(new.id, caret: .end)
    }

    // MARK: Integrals

    /// What ⌘I does for a line (step 20): what its integral integrates, f(x) or f'(x), and the
    /// line's own new text if its curve needs a name first, as for ⌘D.
    struct IntegralPlan: Equatable {
        var renamed: String?
        var call: String
    }

    func integralPlan(for id: Int) -> IntegralPlan? {
        guard let i = index(of: id), i < lines.count, lines[i].hasCurve else { return nil }
        let line = lines[i]
        if line.kind == .function && !line.name.isEmpty {
            return IntegralPlan(call: line.name + "(x)")
        }
        let body = SheetModel.curveBody(entries[i].text)
        if let (name, order) = call(in: body) {  // f(x), f'(x) or y = f(x)
            return IntegralPlan(call: name + String(repeating: "'", count: order) + "(x)")
        }
        let name = freeName()
        return IntegralPlan(renamed: "\(name)(x) = \(body)", call: name + "(x)")
    }

    /// ⌘I: adds the integral of a line's curve below it, from the first zero that the graph shows
    /// to the next one, or from 0 to 1, and gives it the cursor; one step to undo. If the same
    /// line is on the sheet already, the cursor goes there.
    func addIntegral(of id: Int? = nil) {
        guard let id = id ?? curveSource, let i = index(of: id), let plan = integralPlan(for: id)
        else {
            NSSound.beep()
            return
        }
        let (from, to) = integralEnds(of: i)
        let added = "∫(\(plan.call), \(from), \(to))"
        if let there = entries.first(where: {
            SheetModel.compact($0.text) == SheetModel.compact(added)
        }) {
            requestFocus(there.id, caret: .end)
            return
        }
        guard entries.count < SheetModel.maxLines else {
            NSSound.beep()
            return
        }
        remember("Add Integral")
        if let renamed = plan.renamed { entries[i].text = renamed }
        let new = Entry(id: takeID(), text: added)
        entries.insert(new, at: i + 1)
        changed()
        requestFocus(new.id, caret: .end)
    }

    /// The ends for ⌘I: the first two zeros of the curve of line `i` that the graph shows, from
    /// the left, written exactly if they can be; 0 and 1 if it shows fewer.
    private func integralEnds(of i: Int) -> (String, String) {
        let zeros = stops(for: i, kinds: [CalcPointZero], plane: viewport.plane, size: graphSize)
        guard zeros.count >= 2 else { return ("0", "1") }
        return (SheetModel.endText(zeros[0]), SheetModel.endText(zeros[1]))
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

    /// An edge of a shaded integral is pressed: dragging it changes that end. It stops at the
    /// zeros, maxima and minima of what is integrated, and at the points the graph marks.
    func edgeDragStarted(_ id: Int, end: IntegralEnd, plane: Plane, size: CGSize) {
        guard let i = index(of: id), i < lines.count, let integral = lines[i].integral else {
            return
        }
        let text = entries[i].text
        let bytes = end == .from ? integral.fromBytes : integral.toBytes
        guard let range = SheetModel.range(of: bytes, in: text) else { return }
        var stops = stops(for: i, plane: plane, size: size)
        stops += points.marks(of: self, plane: plane, size: size).map(\.x)
        edgeDrag = (
            id, String(text[..<range.lowerBound]), String(text[range.upperBound...]), stops, false
        )
    }

    /// The dragged end moves to x on the graph: the number in the line changes. One drag is one
    /// step to undo.
    func dragEdge(to x: Double, scale: Double) {
        guard let drag = edgeDrag, let i = index(of: drag.id) else { return }
        let end = SheetModel.edgeText(x, stops: drag.stops, scale: scale)
        let new = drag.before + end + drag.after
        guard new != entries[i].text else { return }
        if !drag.remembered {
            remember("Drag Integral")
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
        let wanted = 3 / scale
        let power = pow(10, floor(log10(wanted)))
        let step = [1.0, 2, 5, 10].map { $0 * power }.first { $0 >= wanted * 0.999 } ?? 10 * power
        let decimals = max(0, Int(-floor(log10(step) + 1e-9)))
        var text = String(format: "%.*f", decimals, (x / step).rounded() * step)
        if text.contains(".") {
            while text.hasSuffix("0") { text.removeLast() }
            if text.hasSuffix(".") { text.removeLast() }
        }
        return text == "-0" ? "0" : text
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

    /// What the graph calls the curve of line `i`: f for f(x) = …, f′ for f'(x); nil for a curve
    /// without a name, such as y = x^2.
    func functionName(of i: Int) -> String? {
        guard i < lines.count, i < entries.count else { return nil }
        if lines[i].kind == .function && !lines[i].name.isEmpty { return lines[i].name }
        guard let (name, order) = call(in: SheetModel.curveBody(entries[i].text)) else {
            return nil
        }
        return name + String(repeating: "′", count: order)
    }

    /// The name of a function of the sheet and its number of ' in a line that is only a call of
    /// it with x, as f(x) or f''(x); nil for sin(x), which is no function of the sheet.
    private func call(in text: String) -> (name: String, order: Int)? {
        guard let (name, order) = SheetModel.call(in: text),
            lines.contains(where: { $0.kind == .function && $0.name == name })
        else { return nil }
        return (name, order)
    }

    /// The right side of y = …; any other text as it is.
    static func curveBody(_ text: String) -> String {
        let body = text.trimmingCharacters(in: .whitespaces)
        guard let equals = body.firstIndex(where: { $0 == "=" || $0 == "＝" }),
            body[..<equals].trimmingCharacters(in: .whitespaces) == "y"
        else { return body }
        return body[body.index(after: equals)...].trimmingCharacters(in: .whitespaces)
    }

    /// The name of a function and its number of ' in a line that is only a call of it with x, as
    /// f(x) or f''(x).
    static func call(in text: String) -> (name: String, order: Int)? {
        let primes: Set<Character> = ["'", "′", "’", "‘"]
        let compact = text.filter { !$0.isWhitespace }
        guard compact.hasSuffix("(x)"), let first = compact.first, first.isLetter else {
            return nil
        }
        let head = compact.dropLast(3)
        let name = head.prefix { !primes.contains($0) }
        let marks = head.dropFirst(name.count)
        guard name.allSatisfy({ $0.isLetter || $0.isNumber || $0 == "_" }),
            marks.allSatisfy(primes.contains)
        else { return nil }
        return (String(name), marks.count)
    }

    /// The text without spaces, with ' for each kind of prime: f′(x) and f'( x ) are the same.
    private static func compact(_ text: String) -> String {
        String(text.filter { !$0.isWhitespace }.map { "′’‘".contains($0) ? "'" : $0 })
    }

    /// A short name that no line uses: f, then g, h and so on.
    private func freeName() -> String {
        var used = Set(lines.map(\.name))
        for line in lines { used.formUnion(line.missing) }
        for entry in entries {
            let words = entry.text.split { !($0.isLetter || $0.isNumber || $0 == "_") }
            used.formUnion(words.map(String.init))
        }
        let names =
            ["f", "g", "h", "p", "q", "r", "u", "v", "w", "k"]
            + "abcdefghijklmnopqrstuvwxyz".map { "f" + String($0) }
        return names.first { !used.contains($0) } ?? "f"
    }

    // MARK: Sliders

    /// The range of the slider of a line such as a = 3: −10 to 10, or wider for a larger value.
    /// It changes only when typing takes the value out of it, so that it stays put under the
    /// pointer while the slider is dragged. None for 10^300 and more: the width of its range would
    /// be infinite.
    func sliderRange(for id: Int, value: Double) -> ClosedRange<Double>? {
        if let range = sliderRanges[id], range.contains(value) { return range }
        guard abs(value) < 1e300 else { return nil }
        let size = max(10, pow(10, floor(log10(abs(value))) + 1))
        let range = -size...size
        sliderRanges[id] = range
        return range
    }

    func slideStarted(_ id: Int) { sliding = (id, false) }
    func slideEnded(_ id: Int) { sliding = nil }

    private func showDragging() {
        let now = sliding != nil || edgeDrag != nil
        if dragging != now { dragging = now }
    }

    /// The slider of a line moved: the number after = changes. One drag is one step to undo.
    func slide(_ id: Int, to value: Double) {
        guard let i = index(of: id), let range = sliderRanges[id] else { return }
        let text = entries[i].text
        guard let equals = text.firstIndex(where: { $0 == "=" || $0 == "＝" }) else { return }
        let spaces = text[text.index(after: equals)...].prefix(while: { $0 == " " })
        let new = String(text[...equals]) + spaces + SheetModel.sliderText(value, range: range)
        guard new != text else { return }
        if sliding?.id != id || sliding?.remembered != true {
            remember("Slider")
            sliding = (id, true)
        }
        entries[i].text = new
        changed()
    }

    /// A value of a slider, rounded to a thousandth of its range: 3.71, -2.5, 0.
    static func sliderText(_ value: Double, range: ClosedRange<Double>) -> String {
        let step = pow(10, floor(log10((range.upperBound - range.lowerBound) / 1000)))
        let decimals = max(0, Int((-log10(step)).rounded()))
        var text = String(format: "%.*f", decimals, (value / step).rounded() * step)
        if text.contains(".") {
            while text.hasSuffix("0") { text.removeLast() }
            if text.hasSuffix(".") { text.removeLast() }
        }
        return text == "-0" ? "0" : text
    }

    // MARK: Focus and selection

    func requestFocus(_ id: Int, caret: CaretTarget) {
        guard index(of: id) != nil else { return }
        edit(id)
        switch caret {
        case .start: editor?.putCaret(at: 0)
        case .place(let place): editor?.putCaret(at: place)
        // Only the view knows which place is the nearest to an x.
        case .end, .nearTop, .nearBottom: editor?.putCaret(at: editor?.state.row.end ?? 0)
        }
        serial += 1
        focusRequest = FocusRequest(id: id, caret: caret, serial: serial)
        if selectedID != id { selectedID = id }
    }

    func focusRequestDone() { focusRequest = nil }

    /// The cursor goes nowhere.
    func dropFocusRequest() {
        if editor?.id == focusRequest?.id && focusedID != focusRequest?.id { stopEditing() }
        focusRequest = nil
    }

    /// The line `id` is the one that is edited from now on.
    private func edit(_ id: Int) {
        guard editor?.id != id else { return }
        stopEditing()
        guard let i = index(of: id) else { return }
        editor = LineEditor(id: id, text: entries[i].text)
        editor?.takeNames(from: sheet, line: i)
    }

    /// The view of a line got the keyboard, by a click or by a request.
    func fieldBegan(_ id: Int) {
        edit(id)
        if focusedID != id { focusedID = id }
        if selectedID != id { selectedID = id }
    }

    func fieldEnded(_ id: Int) {
        if editor?.id == id && focusRequest?.id != id { stopEditing() }
        if focusedID == id { focusedID = nil }
        if typingID == id { typingID = nil }
    }

    /// The cursor leaves its line: the gray parentheses are there now, as if they were typed. That
    /// is no step to undo.
    private func stopEditing() {
        closeNames()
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

    // MARK: The graph

    func zoom(by factor: Double) {
        let middle = CGPoint(x: graphSize.width / 2, y: graphSize.height / 2)
        viewport.plane.zoom(by: factor, at: middle, in: graphSize)
    }

    func standardView() { viewport.showStandard(standardPlane) }

    /// What the graph shows until it is moved. Where x is an angle in degrees, sin(x) would look
    /// like a straight line from −5 to 5, so there x goes from −360 to 360, with room for these
    /// numbers.
    private var standardPlane: Plane {
        var plane = Plane()
        if xInDegrees { plane.scaleX = max(Double(graphSize.width) - 48, 48) / 720 }
        return plane
    }

    /// Shows the curves from top to bottom, for the x that the graph shows now.
    func fitCurves() {
        let xs = viewport.plane.xRange(in: graphSize)
        var low = Double.infinity
        var high = -Double.infinity
        for (i, line) in lines.enumerated() where line.hasCurve {
            guard let range = sheet.goodRange(i, from: xs.lowerBound, to: xs.upperBound) else {
                continue
            }
            low = min(low, range.lowerBound)
            high = max(high, range.upperBound)
        }
        guard low.isFinite && high.isFinite else {
            NSSound.beep()
            return
        }
        if high - low < 1e-9 * max(1, abs(low)) {  // a flat line
            low -= 1
            high += 1
        }
        let margin = (high - low) * 0.08
        viewport.plane.fitY((low - margin)...(high + margin), in: graphSize)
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
            name: name, entries: entries, degrees: degrees, editor: editor, together: together)
    }

    private func remember(_ name: String, editor before: LineEditor? = nil, together: Int = 0) {
        undoStack.append(now(name, editor: before, together: together))
        if undoStack.count > SheetModel.undoLimit {
            undoStack.removeFirst(undoStack.count - SheetModel.undoLimit)
        }
        redoStack = []
        lastTyping = nil
        showUndoNames()
    }

    private func restore(_ step: Step) {
        entries = step.entries
        if degrees != step.degrees { degrees = step.degrees }
        lastTyping = nil
        sliding = nil
        edgeDrag = nil
        sliderRanges = [:]
        changed()
        showUndoNames()
        if let old = step.editor, let i = index(of: old.id) {
            requestFocus(old.id, caret: .place(old.state.caret))
            // Not only the place of the cursor: after x^2, a + leaves the exponent, but not if the
            // cursor was put there with an arrow or a click. The editor knows that.
            old.takeNames(from: sheet, line: i)
            editor = old
        }
    }

    private func showUndoNames() {
        if undoName != undoStack.last?.name { undoName = undoStack.last?.name }
        if redoName != redoStack.last?.name { redoName = redoStack.last?.name }
    }

    // MARK: Saving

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
        do {
            try storage.save(now)
            kept = now
            if saveFailure != nil { saveFailure = nil }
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

    /// Saves on the way out. Returns false if that does not work and lines would be lost: where the
    /// graph was does not count.
    func saveBeforeQuitting() -> Bool {
        saveNow() || (saved.lines == kept?.lines && degrees == kept?.degrees)
    }

    /// For another app, or for the next start of Calc: pasted into a line, they become lines again.
    func copyAllLines() { copy(saved.lines.map(\.text).joined(separator: "\n")) }

    /// The sheet as it is saved; empty lines at the end are left out.
    var saved: SavedSheet {
        var kept = entries
        while let last = kept.last, last.text.allSatisfy(\.isWhitespace) { kept.removeLast() }
        return SavedSheet(
            lines: kept.map {
                SavedLine(
                    text: $0.text, color: $0.color,
                    hintClosed: closedHints.contains($0.id) ? true : nil)
            }, degrees: degrees, view: viewport.moved ? viewport.plane : nil)
    }

    // MARK: Calculating

    private func changed() {
        closeNames()
        recalculate()
        scheduleSave()
    }

    /// Calculates all lines again. There is always an empty line at the end to write in.
    private func recalculate() {
        if entries.last.map({ !$0.text.allSatisfy(\.isWhitespace) }) ?? true {
            entries.append(Entry(id: takeID(), text: ""))
        }
        let sheet = Sheet(texts: entries.map(\.text), degrees: degrees)
        var colored = entries
        SheetModel.assignColors(&colored, sheet.lines)
        if colored != entries { entries = colored }
        self.sheet = sheet
        lines = sheet.lines
        version += 1
        let waves = lines.contains { $0.wave && $0.hasColor }
        xInDegrees = degrees && (waves || (xInDegrees && sheet.usesAngles))
        if !viewport.moved { standardView() }
        // A slider that is gone cannot say that its drag has ended.
        if let id = sliding?.id, index(of: id).map({ lines[$0].adjustable }) != true {
            sliding = nil
        }
        guard let editor else { return }
        if let i = index(of: editor.id) {
            if editor.state.text != entries[i].text { editor.replace(with: entries[i].text) }
            editor.takeNames(from: sheet, line: i)
        } else {
            self.editor = nil  // its line was deleted
        }
    }

    /// Each curve, each equation for x and each integral gets a color of its own while there are
    /// enough. Older lines keep theirs first, so a new curve never takes the color of one that is
    /// already on the screen.
    private static func assignColors(_ entries: inout [Entry], _ lines: [LineInfo]) {
        var used = [Int](repeating: 0, count: Theme.curveCount)
        let curves = entries.indices.filter { lines[$0].hasColor }
            .sorted { entries[$0].id < entries[$1].id }
        var keeping = Set<Int>()
        for i in curves {
            if let color = entries[i].color, used[color] == 0 {
                used[color] += 1
                keeping.insert(i)
            }
        }
        for i in curves where !keeping.contains(i) {
            let color = used.indices.min { used[$0] < used[$1] } ?? 0  // the first least used
            entries[i].color = color
            used[color] += 1
        }
    }

    private func index(of id: Int) -> Int? { entries.firstIndex { $0.id == id } }

    private func takeID() -> Int {
        defer { nextID += 1 }
        return nextID
    }
}
