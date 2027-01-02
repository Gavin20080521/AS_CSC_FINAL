// The headings and the cells of a table (docs/07-mac-app.md, section 3, step 22). One view draws all
// of them, and takes the keyboard and the mouse: a table can have 10000 rows, and only those that
// can be seen are drawn. What the keys do is in TableModel.swift; this file finds out where, and
// lets a text field appear over the cell that is typed in.
import AppKit
import SwiftUI

/// How wide the columns of a table are, and where in them the numbers are.
struct TableLayout {
    struct Column {
        var left: CGFloat = 0
        var width: CGFloat = 0
        var point: CGFloat = 0  // where the decimal points are, from its left edge
        var dot: ColumnDot?  // before the heading, for its points on the graph
        var heading: Box
        var note: TextLine  // behind the heading, in gray: "(m/s)"

        /// The dot, the heading and the note are in the middle: how wide they are around them.
        var room: CGFloat {
            (dot == nil ? 0 : TableLayout.dotRoom)
                + (note.width > 0 ? TableLayout.noteGap + note.width : 0)
        }
    }
    /// The most characters before and behind the decimal points of a column.
    typealias Extent = (before: Int, behind: Int)

    static let headHeight: CGFloat = 34
    static let rowHeight: CGFloat = 25
    static let headSize: CGFloat = 17
    static let noteGap: CGFloat = 5
    static let dotRoom: CGFloat = 16  // for the dot, which is 10 wide, and the gap behind it
    static let font = NSFont.monospacedDigitSystemFont(ofSize: 13, weight: .regular)
    static let noteFont = NSFont.systemFont(ofSize: 12)
    private static let digit = TextLine("0", font).width

    private(set) var columns: [Column] = []
    let extents: [Extent]
    let rows: Int  // that are shown
    let width: CGFloat  // of the view; the columns can be wider than that
    var height: CGFloat { TableLayout.headHeight + CGFloat(rows) * TableLayout.rowHeight }
    var total: CGFloat { columns.last.map { $0.left + $0.width } ?? 0 }

    /// `room` is the most that the table can be wide. `atLeast`: the extents from before, while a
    /// slider is dragged, so that the numbers do not jump to and fro with each digit.
    init(
        _ table: TableInfo, in sheet: Sheet, place: Int, rows: Int, dots: [ColumnDot?],
        room: CGFloat, theme: Theme, atLeast old: [Extent]? = nil
    ) {
        self.rows = rows
        extents = table.columns.indices.map { c in
            let new = sheet.extent(place, c)
            guard let old = old?[safe: c] else { return new }
            return (max(new.before, old.before), max(new.behind, old.behind))
        }
        var needed: [CGFloat] = []
        for (c, column) in table.columns.enumerated() {
            let color = column.problem.isEmpty ? theme.inkCG : theme.badCG
            let heading = FormulaLayout.box(
                column.formula, size: TableLayout.headSize, color: color)
            let note = TextLine(column.note, TableLayout.noteFont, atMost: 130)
            let new = Column(dot: dots[safe: c] ?? nil, heading: heading, note: note)
            let head = heading.width + new.room + 26
            let numbers = CGFloat(extents[c].before + extents[c].behind) * TableLayout.digit + 26
            // In steps of 12, so that not each digit more moves all the columns.
            needed.append(min(max(48, ceil(max(head, numbers) / 12) * 12), 300))
            columns.append(new)
        }
        // As even as the room allows, but no wider than numbers look good in.
        let widths =
            stride(from: 112.0, to: 48, by: -4).lazy
            .map { level in needed.map { max($0, level) } }
            .first { $0.reduce(0, +) <= room } ?? needed
        var left: CGFloat = 0
        for c in columns.indices {
            let block = CGFloat(extents[c].before + extents[c].behind) * TableLayout.digit
            columns[c].left = left
            columns[c].width = widths[c]
            columns[c].point =
                (widths[c] - block) / 2 + CGFloat(extents[c].before) * TableLayout.digit
            left += widths[c]
        }
        width = min(left, max(room, 48))
    }
}

/// A short text, set in one line.
struct TextLine {
    private(set) var line: CTLine
    private(set) var width: CGFloat
    private let count: Int  // of its UTF-16 units, as Core Text counts

    init(_ text: String, _ font: NSFont, atMost most: CGFloat = .infinity) {
        let make = { (text: String) in
            CTLineCreateWithAttributedString(
                NSAttributedString(
                    string: text,
                    attributes: [
                        .font: font,
                        NSAttributedString.Key(
                            kCTForegroundColorFromContextAttributeName as String): true,
                    ]))
        }
        line = make(text)
        count = text.utf16.count
        width = CGFloat(CTLineGetTypographicBounds(line, nil, nil, nil))
        if width > most, let short = CTLineCreateTruncatedLine(line, most, .end, make("…")) {
            line = short
            width = CGFloat(CTLineGetTypographicBounds(line, nil, nil, nil))
        }
    }

    /// How far its last `behind` characters begin from its left end.
    func offset(before behind: Int) -> CGFloat {
        CTLineGetOffsetForStringIndex(line, count - behind, nil)
    }

    func draw(_ cg: CGContext, at p: CGPoint, _ color: CGColor) {
        cg.setFillColor(color)
        cg.textMatrix = CGAffineTransform(scaleX: 1, y: -1)  // the view has y downward
        cg.textPosition = p
        CTLineDraw(line, cg)
    }
}

final class TableGrid: NSView, NSMenuItemValidation, NSTextFieldDelegate, NSViewToolTipOwner {
    /// What the view shows, as TableView gives it.
    struct Content {
        var sheet: Sheet
        var place: Int  // among the tables of the sheet
        var info: TableInfo
        var layout: TableLayout
        var theme: Theme
        var cells: ChosenCells?
        var nextX: String  // offered in gray for the first empty row, while that is chosen
    }
    var tableID = 0
    weak var model: SheetModel?
    var content: Content? {
        didSet {
            if scroll > widest { scroll = widest }
            needsDisplay = true
            placeEditor()
            placeToolTips()
        }
    }

    /// How far the columns behind the first one are moved to the left, if they are too wide.
    private var scroll: CGFloat = 0 { didSet { if scroll != oldValue { needsDisplay = true } } }
    private var widest: CGFloat { max(0, (content?.layout.total ?? 0) - bounds.width) }

    override var isFlipped: Bool { true }
    override var acceptsFirstResponder: Bool { true }
    override var canBecomeKeyView: Bool { isInShownWindow && super.canBecomeKeyView }
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }

    // MARK: Where the cells are

    private func top(of row: Int) -> CGFloat {
        row < 0 ? 0 : TableLayout.headHeight + CGFloat(row) * TableLayout.rowHeight
    }

    func rect(_ column: Int, _ row: Int) -> CGRect {
        guard let column = content?.layout.columns[safe: column] else { return .zero }
        return CGRect(
            x: column.left - (column.left > 0 ? scroll : 0), y: top(of: row), width: column.width,
            height: row < 0 ? TableLayout.headHeight : TableLayout.rowHeight)
    }

    /// The rows of which something is in a part of the view. The view can still be higher than its
    /// rows: SwiftUI makes it smaller a moment after rows are deleted.
    private func rows(in part: CGRect) -> Range<Int> {
        let count = content?.layout.rows ?? 0
        func row(_ y: CGFloat, _ rule: FloatingPointRoundingRule) -> Int {
            let row = ((y - TableLayout.headHeight) / TableLayout.rowHeight).rounded(rule)
            return Int(min(max(0, row), CGFloat(count)))
        }
        return row(part.minY, .down)..<row(part.maxY, .up)
    }

    /// The cell at a point, or the nearest one.
    private func cell(at point: CGPoint) -> (column: Int, row: Int)? {
        guard let layout = content?.layout, let first = layout.columns.first else { return nil }
        let below = (point.y - TableLayout.headHeight) / TableLayout.rowHeight
        let row = below < 0 ? ChosenCells.heading : min(Int(below), layout.rows - 1)
        if point.x < first.width { return (0, row) }
        let x = point.x + scroll
        let column = layout.columns.lastIndex { $0.left <= x } ?? 0
        return (column, row)
    }

    /// How a heading is set: its scale, if it is too wide, and where it begins.
    private func place(_ column: TableLayout.Column, in rect: CGRect) -> (CGFloat, CGFloat) {
        let scale = BoxView.scale(column.heading.width, in: rect.width - 12 - column.room)
        let left = rect.midX - (column.heading.width * scale + column.room) / 2
        return (scale, left + (column.dot == nil ? 0 : TableLayout.dotRoom))
    }

    /// Where a click hides or shows the points of a column; nil for one without a dot.
    func dotRect(_ c: Int) -> CGRect? {
        guard let column = content?.layout.columns[safe: c], column.dot != nil else { return nil }
        let head = rect(c, ChosenCells.heading)
        let (_, left) = place(column, in: head)
        let dot = CGRect(x: left - 29, y: 0, width: 28, height: head.height)
        // Not under the first column, if the others are scrolled.
        let first = content?.layout.columns.first?.width ?? 0
        return dot.minX + 8 < first ? nil : dot
    }

    private func dot(at point: CGPoint) -> Int? {
        guard point.y < TableLayout.headHeight else { return nil }
        return content?.layout.columns.indices.first { dotRect($0)?.contains(point) == true }
    }

    /// Scrolls until the cell that the keyboard is at can be seen.
    func reveal() {
        guard let cells = model?.chosenCells, cells.table == tableID, let content else { return }
        if cells.toColumn > 0, let column = content.layout.columns[safe: cells.toColumn] {
            let first = content.layout.columns[0].width
            var wanted = min(scroll, column.left - first)
            wanted = max(wanted, min(column.left + column.width - bounds.width, widest))
            scroll = max(0, min(wanted, widest))
        }
        // With a row more, to see what comes next; from the first row, the headings too.
        var rect = rect(cells.toColumn, cells.toRow).insetBy(dx: 0, dy: -TableLayout.rowHeight)
        if cells.toRow <= 0 { rect = rect.union(CGRect(x: 0, y: 0, width: 1, height: 1)) }
        (rect.origin.x, rect.size.width) = (0, 1)
        // A new row can be below the end of the view until SwiftUI has made that higher.
        revealsWhenHigher = top(of: cells.toRow + 1) > bounds.height + 1
        let seen = rect.intersection(bounds)
        if !seen.isNull { scrollToVisible(seen) }
    }
    private var revealsWhenHigher = false

    /// SwiftUI needs a moment to show what a key changed, such as a new row at the end.
    private func revealSoon() {
        reveal()
        onMain { [weak self] in self?.reveal() }
    }

    override func setFrameSize(_ size: NSSize) {
        super.setFrameSize(size)
        if revealsWhenHigher {
            revealsWhenHigher = false
            onMain { [weak self] in self?.reveal() }
        }
    }

    // MARK: Drawing

    override func draw(_ dirtyRect: NSRect) {
        guard let cg = NSGraphicsContext.current?.cgContext, let content,
            let first = content.layout.columns.first
        else { return }
        let theme = content.theme
        let outline = CGPath(
            roundedRect: bounds.insetBy(dx: 0.5, dy: 0.5), cornerWidth: 8, cornerHeight: 8,
            transform: nil)
        cg.saveGState()
        cg.addPath(outline)
        cg.clip()
        cg.setFillColor(theme.sheetCG)
        cg.fill(dirtyRect)
        let rows = rows(in: dirtyRect)
        if content.layout.columns.count > 1 {
            cg.saveGState()
            cg.clip(
                to: CGRect(
                    x: first.width, y: 0, width: bounds.width - first.width, height: bounds.height))
            for c in content.layout.columns.indices.dropFirst()
            where rect(c, 0).minX < bounds.width
                && rect(c, 0).maxX > first.width
            {
                draw(column: c, rows, content, cg)
            }
            cg.restoreGState()
        }
        draw(column: 0, rows, content, cg)
        fadeSides(content, cg)
        cg.restoreGState()
        cg.addPath(outline)
        cg.setStrokeColor(theme.majorGridCG)
        cg.setLineWidth(1)
        cg.strokePath()
        if let cells = content.cells, editing == nil {
            drawRing(around: rect(cells.column, cells.row), column: cells.column, content, cg)
        }
    }

    private func draw(column c: Int, _ rows: Range<Int>, _ content: Content, _ cg: CGContext) {
        let theme = content.theme
        let column = content.layout.columns[c]
        let head = rect(c, ChosenCells.heading)
        let chosen = content.cells
        let lines = { (color: CGColor, rect: CGRect) in
            cg.setFillColor(color)
            cg.fill(rect)
        }
        func isInBlock(_ row: Int) -> Bool {
            guard let chosen, !chosen.isOne else { return false }
            return chosen.contains(c, row) && (chosen.column, chosen.row) != (c, row)
        }

        lines(theme.chosenCG, head)
        if isInBlock(ChosenCells.heading) { lines(theme.selectionCG, head) }
        if editing.map({ $0.column == c && $0.row == ChosenCells.heading }) != true {
            draw(heading: column, in: head, isUnderPointer: hoveredDot == c, theme, cg)
        }
        for r in rows {
            let cell = rect(c, r)
            if isInBlock(r) {
                lines(theme.selectionCG, cell)
            } else if let chosen, chosen.isOne, chosen.row == r {
                lines(theme.chosenCG, cell)
            }
            if r > 0 {
                lines(
                    theme.ruleCG, CGRect(x: cell.minX, y: cell.minY, width: cell.width, height: 1))
            }
            if editing.map({ $0.column == c && $0.row == r }) != true {
                draw(cell: c, r, in: cell, content, cg)
            }
        }
        lines(
            theme.majorGridCG, CGRect(x: head.minX, y: head.maxY - 1, width: head.width, height: 1))
        guard content.layout.columns.count > 1 else { return }
        // At its left side; behind the first one, where the others begin, also if they are moved.
        let side = c > 0 ? head.minX : head.maxX
        lines(theme.majorGridCG, CGRect(x: side, y: 0, width: 1, height: head.height))
        lines(
            theme.ruleCG, CGRect(x: side, y: head.maxY, width: 1, height: bounds.height - head.maxY)
        )
    }

    private func draw(
        heading column: TableLayout.Column, in rect: CGRect, isUnderPointer: Bool, _ theme: Theme,
        _ cg: CGContext
    ) {
        let (scale, left) = place(column, in: rect)
        let width = column.heading.width * scale
        if let dot = column.dot {
            let middle = CGPoint(x: left - TableLayout.dotRoom + 5, y: rect.midY)
            draw(dot, at: middle, isUnderPointer: isUnderPointer, theme, cg)
        }
        // Fractions are around the middle; letters are on one line in all headings.
        let isTall = column.heading.ascent > TableLayout.headSize * 1.1
        let baseline =
            isTall
            ? rect.midY + (column.heading.ascent - column.heading.descent) * scale / 2
            : rect.midY + TableLayout.headSize * 0.28
        cg.saveGState()
        cg.clip(to: rect.insetBy(dx: 2, dy: 1))
        cg.translateBy(x: left, y: baseline)
        cg.scaleBy(x: scale, y: scale)
        column.heading.draw(cg, .zero)
        cg.restoreGState()
        column.note.draw(
            cg, at: CGPoint(x: left + width + TableLayout.noteGap, y: baseline), theme.quietCG)
    }

    /// As ColorDot beside a line: a ring if the points are hidden, and an eye under the pointer.
    private func draw(
        _ dot: ColumnDot, at middle: CGPoint, isUnderPointer: Bool, _ theme: Theme, _ cg: CGContext
    ) {
        let color = theme.curveCG(dot.color)
        if isUnderPointer, let ink = NSColor(cgColor: color),
            let eye = NSImage(
                systemSymbolName: dot.shown ? "eye" : "eye.slash", accessibilityDescription: nil)?
                .withSymbolConfiguration(
                    NSImage.SymbolConfiguration(pointSize: 12, weight: .semibold)
                        .applying(NSImage.SymbolConfiguration(paletteColors: [ink])))
        {
            let size = eye.size
            eye.draw(
                in: CGRect(
                    x: middle.x - size.width / 2 - 1, y: middle.y - size.height / 2,
                    width: size.width, height: size.height),
                from: .zero, operation: .sourceOver, fraction: 1, respectFlipped: true, hints: nil)
            return
        }
        let radius: CGFloat = dot.shown ? 5 : 4.5
        let circle = CGRect(
            x: middle.x - radius, y: middle.y - radius, width: 2 * radius, height: 2 * radius)
        if dot.shown {
            cg.setFillColor(color)
            cg.fillEllipse(in: circle)
        } else {
            cg.setStrokeColor(color)
            cg.setLineWidth(1.75)
            cg.strokeEllipse(in: circle)
        }
    }

    private static let cellPadding: CGFloat = 7

    private func draw(
        cell c: Int, _ r: Int, in rect: CGRect, _ content: Content, _ cg: CGContext
    ) {
        let theme = content.theme
        var cell = content.sheet.cell(content.place, c, r)
        var color = theme.inkCG
        switch cell.kind {
        case .empty:
            // The x that comes next if a number is typed beside it
            guard c == 0, r == content.info.rows, !content.nextX.isEmpty else { return }
            cell.text = content.nextX
            cell.behind = cell.text.drop { $0 != "." }.count
            color = theme.unfinishedCG
        case .noValue: color = theme.quietCG
        case .wrong: color = theme.badCG
        case .word: color = content.info.columns[c].kind == .words ? theme.inkCG : theme.quietCG
        case .number: break
        }
        let room = rect.width - 2 * TableGrid.cellPadding
        let line = TextLine(cell.text, TableLayout.font, atMost: room)
        let most = rect.maxX - TableGrid.cellPadding - line.width
        var x: CGFloat
        switch cell.kind {
        case .noValue: x = rect.midX - line.width / 2
        case .word, .wrong:
            let isList = content.info.columns[c].kind == .words
            x = isList ? rect.minX + 12 : rect.midX - line.width / 2
        case .number, .empty:
            x = rect.minX + content.layout.columns[c].point - line.offset(before: cell.behind)
        }
        x = max(rect.minX + TableGrid.cellPadding, min(x, most))
        line.draw(cg, at: CGPoint(x: x, y: rect.minY + 17), color)
    }

    private func drawRing(
        around cell: CGRect, column: Int, _ content: Content, _ cg: CGContext
    ) {
        cg.saveGState()
        if column > 0, let first = content.layout.columns.first {
            cg.clip(
                to: CGRect(
                    x: first.width - 1, y: 0, width: bounds.width - first.width + 1,
                    height: bounds.height))
        }
        cg.addPath(
            CGPath(
                roundedRect: cell.insetBy(dx: 1.5, dy: 1), cornerWidth: 3, cornerHeight: 3,
                transform: nil))
        cg.setStrokeColor(content.theme.ringCG)
        cg.setLineWidth(2)
        cg.strokePath()
        cg.restoreGState()
    }

    /// Where there are more columns on the side, the table fades out.
    private func fadeSides(_ content: Content, _ cg: CGContext) {
        guard widest > 0, let first = content.layout.columns.first else { return }
        let back = content.theme.sheetCG
        guard let clear = back.copy(alpha: 0),
            let gradient = CGGradient(
                colorsSpace: nil, colors: [clear, back] as CFArray, locations: nil)
        else { return }
        let length: CGFloat = 20
        if scroll < widest - 1 {
            cg.drawLinearGradient(
                gradient, start: CGPoint(x: bounds.width - length, y: 0),
                end: CGPoint(x: bounds.width, y: 0), options: [])
        }
        if scroll > 1 {
            cg.saveGState()
            cg.clip(to: CGRect(x: first.width, y: 0, width: length, height: bounds.height))
            cg.drawLinearGradient(
                gradient, start: CGPoint(x: first.width + length, y: 0),
                end: CGPoint(x: first.width, y: 0), options: [])
            cg.restoreGState()
        }
    }

    // MARK: The keyboard comes and goes

    override func becomeFirstResponder() -> Bool {
        guard super.becomeFirstResponder() else { return false }
        model?.fieldBegan(tableID)
        return true
    }

    override func resignFirstResponder() -> Bool {
        guard super.resignFirstResponder() else { return false }
        leaveSoon()
        return true
    }

    /// Later, not now: this can come while SwiftUI takes the view out of the window, or while the
    /// field over a cell gets the keyboard, which is still in the table then.
    private func leaveSoon() {
        let id = tableID
        onMain { [weak self, weak model] in
            if let self, self.hasKeyboard { return }
            model?.fieldEnded(id)
        }
    }

    private var hasKeyboard: Bool {
        guard let now = window?.firstResponder else { return false }
        return now === self || (editing != nil && now === editing?.box.field.currentEditor())
    }

    override func viewWillMove(toWindow newWindow: NSWindow?) {
        super.viewWillMove(toWindow: newWindow)
        if newWindow == nil && hasKeyboard { leaveSoon() }
    }

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        take(pending)
    }

    private var pending: SheetModel.FocusRequest?
    private var taken = 0  // the serial of the last request handled

    /// Gets the keyboard when the sheet asks for it. Later, not now, as in LineView.
    func take(_ request: SheetModel.FocusRequest?) {
        guard let request, request.serial != taken else { return }
        pending = request
        guard window != nil else { return }  // viewDidMoveToWindow comes back here
        taken = request.serial
        onMain { [weak self] in
            guard let self, let window = self.window, let model = self.model,
                let request = model.focusRequest, request.serial == self.taken
            else { return }
            if window.firstResponder !== self { window.makeFirstResponder(self) }
            model.focusRequestDone()
            self.reveal()
            if case .heading(let column) = request.caret {
                self.edit(column, ChosenCells.heading)
            }
        }
    }

    // MARK: Keys

    private var current: NSEvent?  // the key that is handled now

    override func keyDown(with event: NSEvent) {
        NSCursor.setHiddenUntilMouseMoves(true)
        current = event
        defer { current = nil }
        interpretKeyEvents([event])
    }

    /// Something that is typed takes the place of what is in the cell. The field that comes over it
    /// gets the key itself, so that it is typed as in any other field.
    override func insertText(_ string: Any) {
        guard let text = string as? String, !text.allSatisfy(\.isWhitespace),
            let cells = model?.chosenCells
        else { return }
        edit(cells.column, cells.row, typing: current, text)
    }

    override func doCommand(by selector: Selector) {
        guard let model, let cells = model.chosenCells else { return }
        let shift = current?.modifierFlags.contains(.shift) ?? false
        switch selector {
        case #selector(moveLeft(_:)), #selector(moveBackward(_:)), #selector(moveWordLeft(_:)),
            #selector(moveWordBackward(_:)):
            model.moveCell(-1, 0)
        case #selector(moveRight(_:)), #selector(moveForward(_:)), #selector(moveWordRight(_:)),
            #selector(moveWordForward(_:)):
            model.moveCell(1, 0)
        case #selector(moveUp(_:)): model.moveCell(0, -1)
        case #selector(moveDown(_:)): model.moveCell(0, 1)
        case #selector(moveLeftAndModifySelection(_:)),
            #selector(moveWordLeftAndModifySelection(_:)):
            model.moveCell(-1, 0, extending: true)
        case #selector(moveRightAndModifySelection(_:)),
            #selector(moveWordRightAndModifySelection(_:)):
            model.moveCell(1, 0, extending: true)
        case #selector(moveUpAndModifySelection(_:)): model.moveCell(0, -1, extending: true)
        case #selector(moveDownAndModifySelection(_:)): model.moveCell(0, 1, extending: true)
        case #selector(moveToLeftEndOfLine(_:)), #selector(moveToBeginningOfLine(_:)):
            model.moveCellToEdge(-1, 0)
        case #selector(moveToRightEndOfLine(_:)), #selector(moveToEndOfLine(_:)):
            model.moveCellToEdge(1, 0)
        case #selector(moveToBeginningOfDocument(_:)), #selector(moveToBeginningOfParagraph(_:)):
            model.moveCellToEdge(0, -1)
        case #selector(moveToEndOfDocument(_:)), #selector(moveToEndOfParagraph(_:)):
            model.moveCellToEdge(0, 1)
        case #selector(moveToLeftEndOfLineAndModifySelection(_:)),
            #selector(moveToBeginningOfLineAndModifySelection(_:)):
            model.moveCellToEdge(-1, 0, extending: true)
        case #selector(moveToRightEndOfLineAndModifySelection(_:)),
            #selector(moveToEndOfLineAndModifySelection(_:)):
            model.moveCellToEdge(1, 0, extending: true)
        case #selector(moveToBeginningOfDocumentAndModifySelection(_:)),
            #selector(moveToBeginningOfParagraphAndModifySelection(_:)):
            model.moveCellToEdge(0, -1, extending: true)
        case #selector(moveToEndOfDocumentAndModifySelection(_:)),
            #selector(moveToEndOfParagraphAndModifySelection(_:)):
            model.moveCellToEdge(0, 1, extending: true)
        case #selector(insertTab(_:)): model.moveCellByTab(back: false)
        case #selector(insertBacktab(_:)): model.moveCellByTab(back: true)
        case #selector(insertNewline(_:)), #selector(insertLineBreak(_:)),
            #selector(insertNewlineIgnoringFieldEditor(_:)):
            model.moveCellByReturn(up: shift)
        case #selector(deleteBackward(_:)), #selector(deleteForward(_:)),
            #selector(deleteWordBackward(_:)), #selector(deleteToBeginningOfLine(_:)),
            #selector(deleteBackwardByDecomposingPreviousCharacter(_:)):
            delete(nil)
            return
        case #selector(cancelOperation(_:)):
            if cells.isOne {
                if let close = model.closeWindow {
                    close()
                } else {
                    window?.makeFirstResponder(nil)
                }
            } else {
                model.choose(tableID, cells.column, cells.row)
            }
            return
        default: return super.doCommand(by: selector)  // such as Page Down, for the list of lines
        }
        revealSoon()
    }

    // MARK: The field over a cell

    private struct Editing {
        let column: Int
        let row: Int
        let box: CellBox
        let begin: String
    }
    private var editing: Editing?
    /// For the self-test: what is typed now.
    var field: NSTextField? { editing?.box.field }

    /// Lets one type in a cell or a heading. `key`: what was typed takes the place of what is there.
    private func edit(_ column: Int, _ row: Int, typing key: NSEvent? = nil, _ text: String? = nil)
    {
        finishEditing()
        guard let model, let window, let table = model.table(tableID), let content else { return }
        guard row == ChosenCells.heading || table.takesCells(column) else {
            return model.refuseTyping(tableID, column)
        }
        if row == ChosenCells.heading && model.typedHeading == nil {
            model.typedHeading = TypedHeading(table: tableID, column: column, isNew: false)
        }
        let input = model.input(tableID, column, row)
        let box = CellBox(theme: content.theme, isHeading: row == ChosenCells.heading)
        box.field.delegate = self
        box.field.stringValue = text == nil ? input : ""
        box.field.setAccessibilityLabel(name(ofColumn: column, row: row))
        editing = Editing(column: column, row: row, box: box, begin: input)
        model.openCell = (tableID, { [weak self] in self?.finishEditing() })
        addSubview(box)
        placeEditor()
        window.makeFirstResponder(box.field)
        guard let editor = box.field.currentEditor() else { return }
        editor.selectedRange = NSRange(location: (editor.string as NSString).length, length: 0)
        if let key {
            editor.interpretKeyEvents([key])
        } else if let text {
            editor.insertText(text)
        }
        needsDisplay = true
    }

    /// The field is over its cell, and wider if what is typed needs that.
    private func placeEditor() {
        guard let editing else { return }
        guard isThere(editing) else {
            // Undo took the column or the row away. Later, not now: this comes while SwiftUI updates
            // the window, and the table gets the keyboard, which changes the model.
            onMain { [weak self] in
                guard let self, let now = self.editing, now.box === editing.box, !isThere(now)
                else { return }
                finishEditing()
            }
            return
        }
        var frame = rect(editing.column, editing.row)
        let needed = min(editing.box.neededWidth, bounds.width)
        if needed > frame.width {
            frame.origin.x = max(0, min(frame.midX - needed / 2, bounds.width - needed))
            frame.size.width = needed
        }
        if editing.box.frame != frame { editing.box.frame = frame }
    }

    private func isThere(_ editing: Editing) -> Bool {
        guard let layout = content?.layout else { return true }
        return editing.row < layout.rows && editing.column < layout.columns.count
    }

    /// What was typed counts, unless `taking` is false or its cell is not there any more. The table
    /// has the keyboard then, if the field had it.
    private func finishEditing(taking: Bool = true) {
        guard let editing, let model else { return }
        let taking = taking && isThere(editing)
        let field = editing.box.field
        let text = field.currentEditor()?.string ?? field.stringValue
        let hadKeyboard = hasKeyboard
        self.editing = nil
        if model.openCell?.table == tableID { model.openCell = nil }
        if hadKeyboard { window?.makeFirstResponder(self) }
        editing.box.removeFromSuperview()
        needsDisplay = true
        if editing.row != ChosenCells.heading {
            if taking { model.setCell(tableID, editing.column, editing.row, to: text) }
        } else if taking {
            model.setHeading(tableID, editing.column, to: text)
        } else {
            model.dropNewColumn(tableID)
            if model.typedHeading != nil { model.typedHeading = nil }
        }
    }

    func controlTextDidChange(_ note: Notification) { placeEditor() }

    /// The keyboard goes elsewhere: later, as this can come while SwiftUI updates the window.
    func controlTextDidEndEditing(_ note: Notification) {
        guard let box = editing?.box else { return }
        onMain { [weak self] in
            guard let self, self.editing?.box === box else { return }
            self.finishEditing()
            self.leaveSoon()
        }
    }

    func control(_ control: NSControl, textView: NSTextView, doCommandBy selector: Selector) -> Bool
    {
        guard let model, editing != nil else { return false }
        let selected = textView.selectedRange()
        let end = (textView.string as NSString).length
        let shift = NSApp.currentEvent?.modifierFlags.contains(.shift) ?? false
        let move: () -> Void
        switch selector {
        case #selector(insertNewline(_:)), #selector(insertLineBreak(_:)),
            #selector(insertNewlineIgnoringFieldEditor(_:)):
            move = { model.moveCellByReturn(up: shift) }
        case #selector(insertTab(_:)): move = { model.moveCellByTab(back: false) }
        case #selector(insertBacktab(_:)): move = { model.moveCellByTab(back: true) }
        case #selector(moveUp(_:)): move = { model.moveCell(0, -1) }
        case #selector(moveDown(_:)): move = { model.moveCell(0, 1) }
        case #selector(moveLeft(_:)) where selected == NSRange(location: 0, length: 0):
            move = { model.moveCell(-1, 0) }
        case #selector(moveRight(_:)) where selected == NSRange(location: end, length: 0):
            move = { model.moveCell(1, 0) }
        case #selector(cancelOperation(_:)):
            finishEditing(taking: false)
            return true
        default: return false
        }
        finishEditing()
        let note = model.tableNote  // what there is to say about the new heading stays
        move()
        if model.tableNote != note { model.tableNote = note }
        revealSoon()
        return true
    }

    /// ⌘Z where something was typed takes that back, not the last step of the sheet.
    func undoTyping() -> Bool {
        guard let editing, let typed = editing.box.field.currentEditor()?.string else {
            return false
        }
        let isNew = editing.row == ChosenCells.heading && model?.typedHeading?.isNew == true
        finishEditing(taking: false)
        return typed != editing.begin || isNew
    }

    // MARK: The mouse

    private var dragging = false
    /// The column whose dot is under the pointer.
    private var hoveredDot: Int? {
        didSet {
            if hoveredDot != oldValue {
                setNeedsDisplay(CGRect(x: 0, y: 0, width: bounds.width, height: top(of: 0)))
            }
        }
    }

    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        trackingAreas.filter { $0.owner === self }.forEach(removeTrackingArea)
        addTrackingArea(
            NSTrackingArea(
                rect: CGRect(x: 0, y: 0, width: bounds.width, height: TableLayout.headHeight),
                options: [.mouseMoved, .mouseEnteredAndExited, .activeInKeyWindow], owner: self))
    }

    override func mouseMoved(with event: NSEvent) {
        hoveredDot = dot(at: convert(event.locationInWindow, from: nil))
    }

    override func mouseExited(with event: NSEvent) { hoveredDot = nil }

    private func placeToolTips() {
        removeAllToolTips()
        for c in content?.layout.columns.indices ?? 0..<0 {
            if let rect = dotRect(c) { addToolTip(rect, owner: self, userData: nil) }
        }
    }

    func view(
        _ view: NSView, stringForToolTip tag: NSView.ToolTipTag, point: NSPoint,
        userData data: UnsafeMutableRawPointer?
    ) -> String {
        guard let c = dot(at: point), let dot = content?.layout.columns[c].dot else { return "" }
        return dot.shown ? "Hide on the graph" : "Show on the graph"
    }

    override func mouseDown(with event: NSEvent) {
        let point = convert(event.locationInWindow, from: nil)
        guard let (column, row) = cell(at: point) else { return }
        if let c = dot(at: point), editing.map({ ($0.column, $0.row) == (c, row) }) != true {
            finishEditing()
            dragging = false
            model?.toggleHidden(Drawing(id: tableID, column: c))
            return
        }
        finishEditing()
        model?.dropFocusRequest()
        if window?.firstResponder !== self { window?.makeFirstResponder(self) }
        model?.choose(tableID, column, row, extending: event.modifierFlags.contains(.shift))
        dragging = event.clickCount == 1
        if event.clickCount == 2 { edit(column, row) }
    }

    override func mouseDragged(with event: NSEvent) {
        guard dragging, let (column, row) = cell(at: convert(event.locationInWindow, from: nil))
        else { return }
        autoscroll(with: event)
        model?.choose(tableID, column, row, extending: true)
    }

    override func mouseUp(with event: NSEvent) { dragging = false }

    /// Two fingers to the side move the columns, if there are too many; up and down is for the
    /// sheet.
    override func scrollWheel(with event: NSEvent) {
        if event.phase == .began || event.phase == .mayBegin || event.phase == [] {
            isSideways = widest > 0 && abs(event.scrollingDeltaX) > abs(event.scrollingDeltaY)
        } else if event.phase == .changed && !hasMoved {
            isSideways = widest > 0 && abs(event.scrollingDeltaX) > abs(event.scrollingDeltaY)
        }
        hasMoved = event.phase == .changed || !event.momentumPhase.isEmpty
        guard isSideways else { return super.scrollWheel(with: event) }
        scroll = min(max(0, scroll - event.scrollingDeltaX), widest)
        placeEditor()
    }
    private var isSideways = false
    private var hasMoved = false

    override func menu(for event: NSEvent) -> NSMenu? {
        guard let (column, row) = cell(at: convert(event.locationInWindow, from: nil)),
            let model, let content
        else { return nil }
        finishEditing()
        model.dropFocusRequest()
        if window?.firstResponder !== self { window?.makeFirstResponder(self) }
        if model.chosenCells?.contains(column, row) != true { model.choose(tableID, column, row) }
        let id = tableID
        let menu = NSMenu()
        func add(
            _ title: String, isOn: Bool = false, _ act: @escaping @MainActor () -> Void
        ) {
            menu.addItem(ActionItem(title, isOn: isOn, act))
        }
        if row == ChosenCells.heading && model.chosenCells?.isOne == true {
            add("Edit") { [weak self] in self?.edit(column, row) }
            if column > 0 {
                add("Use as Horizontal Axis") { model.moveColumnToFront(id, column) }
            }
            menu.addItem(.separator())
            if let dot = content.layout.columns[column].dot {
                let drawing = Drawing(id: id, column: column)
                add(dot.shown ? "Hide on Graph" : "Show on Graph") { model.toggleHidden(drawing) }
                add("Hide All Others") { model.hideOthers(than: drawing) }
                add("Show All on Graph") { model.showAll() }
                add("Connect the Points", isOn: model.isConnected(drawing)) {
                    model.connectPoints(drawing)
                }
                menu.addItem(.separator())
            }
            add("Add Column") { model.addColumn(id) }
            add("Delete Column") { model.deleteColumn(id, column) }
            return menu
        }
        let copies = content.sheet.detail(content.place, column, row).copies
        if copies.count > 1, model.chosenCells?.isOne == true {
            for text in copies { add("Copy \(text)") { model.copy(text) } }
            menu.addItem(.separator())
        }
        menu.addItem(withTitle: "Cut", action: #selector(cut(_:)), keyEquivalent: "")
        menu.addItem(withTitle: "Copy", action: #selector(copy(_:)), keyEquivalent: "")
        menu.addItem(withTitle: "Paste", action: #selector(paste(_:)), keyEquivalent: "")
        guard model.table(id)?.typed.steps == nil, let rows = model.chosenCells?.rows,
            rows.lowerBound >= 0
        else { return menu }
        menu.addItem(.separator())
        add("Insert Row Above") { model.insertRow(id, at: rows.lowerBound) }
        add("Insert Row Below") { model.insertRow(id, at: rows.upperBound + 1) }
        add(rows.count == 1 ? "Delete Row" : "Delete \(rows.count) Rows") {
            model.deleteRows(id, rows)
        }
        return menu
    }

    // MARK: Copy and paste

    func validateMenuItem(_ item: NSMenuItem) -> Bool {
        guard model?.chosenCells?.table == tableID else { return false }
        if item.action == #selector(paste(_:)) || item.action == #selector(pasteAsPlainText(_:)) {
            return LineView.pasteboard.string(forType: .string) != nil
        }
        return true
    }

    @objc func copy(_ sender: Any?) { model?.copyCells() }

    @objc func cut(_ sender: Any?) {
        copy(sender)
        model?.clearCells(step: "Cut")
    }

    @objc func paste(_ sender: Any?) {
        guard let text = LineView.pasteboard.string(forType: .string) else { return }
        model?.pasteCells(text)
        revealSoon()
    }

    @objc func pasteAsPlainText(_ sender: Any?) { paste(sender) }

    /// ⌫: a heading is typed anew then.
    @objc func delete(_ sender: Any?) {
        guard let model, let cells = model.chosenCells else { return }
        if cells.isOne, cells.row == ChosenCells.heading, model.table(tableID)?.typed.isNew != true
        {
            return edit(cells.column, cells.row, "")
        }
        model.clearCells()
    }

    override func selectAll(_ sender: Any?) { model?.chooseAllCells() }

    // MARK: For VoiceOver and other programs

    private func name(ofColumn column: Int, row: Int) -> String {
        guard let column = content?.info.columns[safe: column] else { return "" }
        let name = column.name.isEmpty ? column.heading : column.name
        return row == ChosenCells.heading ? "Heading \(name)" : "\(name), row \(row + 1)"
    }

    /// One cell, for VoiceOver.
    final class CellElement: NSAccessibilityElement {
        let column: Int
        let row: Int
        weak var grid: TableGrid?

        init(_ grid: TableGrid, _ column: Int, _ row: Int) {
            (self.grid, self.column, self.row) = (grid, column, row)
            super.init()
            setAccessibilityRole(.cell)
            setAccessibilityParent(grid)
        }

        override func accessibilityLabel() -> String? { grid?.name(ofColumn: column, row: row) }
        override func accessibilityValue() -> Any? {
            guard let content = grid?.content, row >= 0 else { return nil }
            return content.sheet.cell(content.place, column, row).text
        }
        override func accessibilityFrameInParentSpace() -> NSRect {
            grid.map { $0.placeForVoiceOver($0.rect(column, row)) } ?? .zero
        }
        override func isAccessibilityFocused() -> Bool {
            grid?.isChosen(column, row) ?? false
        }
        override func accessibilityPerformPress() -> Bool {
            grid?.press(column, row) ?? false
        }
        /// What a click on the dot in a heading does.
        override func accessibilityCustomActions() -> [NSAccessibilityCustomAction]? {
            guard row == ChosenCells.heading, let grid,
                let dot = grid.content?.layout.columns[safe: column]?.dot
            else { return nil }
            let drawing = Drawing(id: grid.tableID, column: column)
            let name = dot.shown ? "Hide on Graph" : "Show on Graph"
            return [
                NSAccessibilityCustomAction(name: name) { [weak model = grid.model] in
                    MainActor.assumeIsolated { model?.toggleHidden(drawing) }
                    return model != nil
                }
            ]
        }
    }
    private var elements: [CellElement] = []

    private func isChosen(_ column: Int, _ row: Int) -> Bool {
        guard let cells = model?.chosenCells, cells.table == tableID else { return false }
        return (cells.column, cells.row) == (column, row)
    }

    private func press(_ column: Int, _ row: Int) -> Bool {
        window?.makeFirstResponder(self)
        model?.choose(tableID, column, row)
        return true
    }

    override func isAccessibilityElement() -> Bool { true }
    override func accessibilityRole() -> NSAccessibility.Role? { .group }
    override func accessibilityLabel() -> String? { "Table" }
    /// The headings and the rows that can be seen.
    override func accessibilityChildren() -> [Any]? {
        guard let layout = content?.layout, !visibleRect.isNull else { return [] }
        elements = ([ChosenCells.heading] + Array(rows(in: visibleRect))).flatMap { row in
            layout.columns.indices.map { CellElement(self, $0, row) }
        }
        return elements
    }
    override var accessibilityFocusedUIElement: Any? {
        guard let cells = model?.chosenCells, cells.table == tableID else { return nil }
        return CellElement(self, cells.column, cells.row)
    }
}

/// A command of a menu.
final class ActionItem: NSMenuItem {
    private let act: @MainActor () -> Void

    init(_ title: String, isOn: Bool = false, _ act: @escaping @MainActor () -> Void) {
        self.act = act
        super.init(title: title, action: #selector(run), keyEquivalent: "")
        target = self
        state = isOn ? .on : .off
    }

    required init(coder: NSCoder) { fatalError("not used") }

    @objc private func run() { MainActor.assumeIsolated { act() } }
}

/// The field over a cell or a heading while something is typed in it, with the ring around it.
private final class CellBox: NSView {
    let field = CellTextField()
    private let theme: Theme

    init(theme: Theme, isHeading: Bool) {
        self.theme = theme
        super.init(frame: .zero)
        field.isBordered = false
        field.drawsBackground = false
        field.focusRingType = .none
        field.alignment = .center
        field.usesSingleLineMode = true
        field.offerNothing()
        field.lineBreakMode = .byClipping
        field.cell?.isScrollable = true
        field.font = isHeading ? NSFont.systemFont(ofSize: 14) : TableLayout.font
        field.textColor = theme.inkNS
        addSubview(field)
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    override var isFlipped: Bool { true }

    var neededWidth: CGFloat {
        let text = field.currentEditor()?.string ?? field.stringValue
        return ceil(TextLine(text, field.font ?? TableLayout.font).width) + 24
    }

    override func setFrameSize(_ newSize: NSSize) {
        super.setFrameSize(newSize)
        let height = ceil(field.intrinsicContentSize.height)
        field.frame = CGRect(
            x: 5, y: ((newSize.height - height) / 2).rounded(), width: max(0, newSize.width - 10),
            height: height)
        needsDisplay = true
    }

    override func draw(_ dirtyRect: NSRect) {
        guard let cg = NSGraphicsContext.current?.cgContext else { return }
        cg.addPath(
            CGPath(
                roundedRect: bounds.insetBy(dx: 1.5, dy: 1), cornerWidth: 3, cornerHeight: 3,
                transform: nil))
        cg.setFillColor(theme.sheetCG)
        cg.setStrokeColor(theme.ringCG)
        cg.setLineWidth(2)
        cg.drawPath(using: .fillStroke)
    }
}

private final class CellTextField: NSTextField {
    override func becomeFirstResponder() -> Bool {
        guard super.becomeFirstResponder() else { return false }
        (currentEditor() as? NSTextView)?.takeMathematics()
        return true
    }

    override func performKeyEquivalent(with event: NSEvent) -> Bool {
        let keys = event.modifierFlags.intersection([.command, .shift, .option, .control])
        if currentEditor() != nil, keys == .command, event.charactersIgnoringModifiers == "z",
            (delegate as? TableGrid)?.undoTyping() == true
        {
            return true
        }
        return super.performKeyEquivalent(with: event)
    }
}

struct GridField: NSViewRepresentable {
    let model: SheetModel
    let id: Int
    let content: TableGrid.Content
    /// The sheet's request for the keyboard, if it is for this table.
    let request: SheetModel.FocusRequest?

    func makeNSView(context: Context) -> TableGrid {
        let view = TableGrid(frame: .zero)
        view.model = model
        update(view)
        return view
    }

    func updateNSView(_ view: TableGrid, context: Context) { update(view) }

    private func update(_ view: TableGrid) {
        view.tableID = id
        view.content = content
        view.take(request)
    }

    func sizeThatFits(_ proposal: ProposedViewSize, nsView: TableGrid, context: Context)
        -> CGSize?
    { CGSize(width: content.layout.width, height: content.layout.height) }
}

extension NSView {
    /// Where an `NSAccessibilityElement` for a part of this view is: `accessibilityFrameInParentSpace`
    /// counts from the lower edge, also in a view that counts from the upper one.
    func placeForVoiceOver(_ part: CGRect) -> CGRect {
        guard isFlipped else { return part }
        return CGRect(
            x: part.minX, y: bounds.height - part.maxY, width: part.width, height: part.height)
    }
}
