// Random variables on the sheet (docs/07-mac-app.md, section 3, step 23), as an extension of
// SheetModel: the one P( ) that the graph shades, the lines that the buttons add, and the list of
// distributions to choose from. How the rows and the list look is in DistributionView.swift, what
// the graph draws in GraphDistributions.swift, and where it shows a distribution in
// GraphPlaces.swift.
import AppKit
import CalcSheetC

/// "Distribution" above the sheet: the list of distributions to choose from. The graph shows the one
/// that the pointer was on last, before there is a line for it.
struct DistributionList {
    let color: Int  // that it will have
    fileprivate(set) var selection: Int?

    var chosen: DistributionName? { selection.flatMap { DistributionName.all[safe: $0] } }

    /// The next one below or above.
    fileprivate mutating func move(_ step: Int) {
        let count = DistributionName.all.count
        selection = min(max((selection ?? (step > 0 ? -1 : count)) + step, 0), count - 1)
    }

    @MainActor func curve(plane: Plane, size: CGSize) -> CurveCache.Curve? {
        guard let start = chosen?.start, !start.isDiscrete else { return nil }
        return CurveCache.Curve(
            id: FormulaList.previewID, line: -1, color: color,
            pieces: CurveCache.pieces(of: start, plane: plane, size: size))
    }

    @MainActor func bars(plane: Plane, size: CGSize) -> Bars? {
        guard let start = chosen?.start, start.isDiscrete else { return nil }
        return Bars(
            id: FormulaList.previewID, line: -1, color: color,
            variable: RandomVariable(name: "", distribution: start), plane: plane, size: size)
    }
}

extension SheetModel {
    // MARK: The P( ) that is shaded

    /// Only one P( ) is shaded at a time: several over each other could not be told apart. Of those
    /// that would be, it is the chosen one, or else the last. The dots of the others are rings.
    static func shadeOne(_ entries: inout [Entry], _ lines: [LineInfo], chosen: Int?) {
        let shown = lines.indices.filter { lines[$0].probability != nil && !entries[$0].hidden }
        guard shown.count > 1, let last = shown.last else { return }
        let one = shown.first { entries[$0].id == chosen } ?? last
        for i in shown where i != one { entries[i].hidden = true }
    }

    /// No P( ) is shaded but that of line `i`, or none at all.
    func shadeOnly(_ i: Int?) {
        for k in entries.indices where lines[safe: k]?.probability != nil {
            if entries[k].hidden != (k != i) { entries[k].hidden = k != i }
        }
    }

    /// For each P( ), the line whose color it has: that of X, or for a Z that no line defines, the
    /// oldest of the lines about it.
    static func variableOwners(_ entries: [Entry], _ lines: [LineInfo]) -> [Int: Int] {
        var owners: [Int: Int] = [:]
        var first: [String: Int] = [:]  // for each name that no line defines
        let places = lines.indices.filter { lines[$0].probability != nil }
        for i in places.sorted(by: { entries[$0].id < entries[$1].id }) {
            guard let probability = lines[i].probability else { continue }
            let owner = probability.line ?? first[probability.variable.name] ?? i
            if probability.line == nil { first[probability.variable.name] = owner }
            owners[i] = owner
        }
        return owners
    }

    /// Line `i` is X ~ N(100, 15), or a P( ).
    func isRandom(_ i: Int) -> Bool {
        lines[safe: i].map { $0.distribution != nil || $0.probability != nil } ?? false
    }

    // MARK: What the buttons of a line do

    /// ⌘I below X ~ N(100, 15), and the button P( ): a probability to begin with, P(85 < X < 115).
    /// Its first number is selected.
    func addProbability(of id: Int) {
        guard let i = index(of: id), let text = sheet.probabilityText(i) else {
            return NSSound.beep()
        }
        add(text, below: i, step: "Add Probability", caret: .firstNumber)
    }

    /// The button of a gray note writes the line in another way: "15 Is the Variance" makes
    /// X ~ N(100, sqrt(15)) of X ~ N(100, 15).
    func writeNote(_ id: Int) {
        guard let i = index(of: id), let note = lines[safe: i]?.note, !note.written.isEmpty else {
            return
        }
        let atEnd = editor?.id == id && editor?.state.isAtEnd == true
        remember("Correction")
        entries[i].text = note.written
        changed()
        if atEnd { requestFocus(id, caret: .end) }
    }

    /// The button beside "X has no distribution yet": the line X ~ N(0, 1) above that line.
    func addMissing(before id: Int) {
        guard let i = index(of: id), let text = lines[safe: i]?.added, !text.isEmpty else { return }
        guard entries.count < SheetModel.maxLines else { return NSSound.beep() }
        remember("Add Distribution")
        entries.insert(Entry(id: takeID(), text: text), at: i)
        changed()
    }

    /// Tab and ⇧Tab at the end and at the start of a line: from X ~ N(100, 15) into the numbers of
    /// the P( ) below it, and back.
    func moveFocusByTab(back: Bool) {
        let step = back ? -1 : 1
        let i = editor.flatMap { index(of: $0.id) } ?? 0
        let both = isRandom(i) && isRandom(i + step)
        _ = moveFocus(by: step, caret: both ? (back ? .lastNumber : .firstNumber) : .end)
    }

    // MARK: The list of distributions

    /// The button Distribution: opens the list, or closes it.
    func showDistributions() {
        if distributions != nil { return closeDistributions() }
        openCell?.take()
        stopPlaying()
        closeNames()
        closeFormulas()
        closeMatrixSizes()
        distributions = DistributionList(color: nextColor)
    }

    func closeDistributions() {
        if distributions != nil { distributions = nil }
        if viewport.preview != nil { viewport.preview = nil }
    }

    /// The pointer is on a distribution of the list: the graph shows it, somewhere else for this
    /// moment if one could not see it well where the graph is.
    func selectDistribution(_ i: Int) {
        guard distributions != nil, distributions?.selection != i else { return }
        distributions?.selection = i
        showPreview()
    }

    private func showPreview() {
        guard let view = distributions?.chosen?.start.view else { return }
        let isWell = viewport.plane.showsWell(view, in: graphSize)
        viewport.preview = isWell ? nil : plane(showing: view, from: viewport.plane)
    }

    /// A key while the list is open. False if it is none for a list, which is closed then.
    func pressInDistributions(_ key: NSEvent) -> Bool {
        guard let list = distributions else { return false }
        switch ListKey(key) {
        case .up: distributions?.move(-1)
        case .down: distributions?.move(1)
        case .take:
            if let chosen = list.chosen {
                addDistribution(chosen.kind)
            } else {
                closeDistributions()
            }
        case .close: closeDistributions()
        case nil:
            closeDistributions()
            return false
        }
        showPreview()
        return true
    }

    /// A distribution of the list becomes two lines, X ~ N(0, 1) and P(-1 < X < 1), below the chosen
    /// line or in its place if it is blank. The first number is selected.
    func addDistribution(_ kind: CalcDistributionKind) {
        closeDistributions()
        guard let place = place(forLines: 2) else { return NSSound.beep() }
        let new = sheet.randomTexts(kind).map { Entry(id: takeID(), text: $0) }
        remember("Add Distribution")
        shadeOnly(nil)  // but the new one
        entries.replaceSubrange(place, with: new)
        changed()
        requestFocus(new[0].id, caret: .firstNumber)
    }

    // MARK: The keys with a distribution

    /// A distribution of the keypad's list, and of the menu Insert: N( behind X ~, or X ~ N( in an
    /// empty line. Where it means nothing, it becomes a line of its own, below the chosen one. Its
    /// numbers are typed next: the cursor is in its parentheses.
    func typeDistribution(_ kind: CalcDistributionKind) {
        openCell?.take()
        if putDistribution(kind), let editor {
            return requestFocus(editor.id, caret: .place(editor.state.caret))
        }
        let line = LineEditor(id: 0, text: "")
        guard line.typeDistribution(kind, in: sheet, line: entries.count),
            let place = place(forLines: 1)
        else { return NSSound.beep() }
        remember("Add Distribution")
        let new = Entry(id: takeID(), text: line.state.text)
        entries.replaceSubrange(place, with: [new])
        changed()
        requestFocus(new.id, caret: .place(line.state.caret))
    }
}
