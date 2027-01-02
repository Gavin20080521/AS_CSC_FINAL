// A line of the sheet: the formula as a textbook sets it, and the cursor in it while it is typed.
// What a key does to the formula is decided in C++ (LineEditor). This view draws it, and takes the
// keyboard, the mouse and the input method. All lines are such views, whether they have the cursor
// or not, so nothing moves when the cursor comes or goes, and a click puts it where it was clicked.
import AppKit
import CalcSheetC
import SwiftUI

/// Where the cursor goes in a line or a table that gets it.
enum CaretTarget: Equatable {
    case start, end
    case place(Int)  // as in TypedItem.place
    case nearTop(CGFloat)  // from the line above: the nearest to an x
    case nearBottom(CGFloat)
    case lowerEnd  // of an integral: all of it is selected
    case firstNumber  // of X ~ N(100, 15) or P(85 < X < 115), selected
    case lastNumber
    case firstBox  // that is empty, as in a new matrix
    case cells(ChosenCells)  // of a table
    case heading(Int)  // of a column of a table, to type it
}

/// Where the cursor is: in a line or in the cells of a table.
struct CursorPlace: Equatable {
    var id: Int
    var caret: CaretTarget
}

final class LineView: NSView, NSTextInputClient, NSMenuItemValidation {
    /// Where Copy and Paste write and read; the self-test uses its own, to leave the user's
    /// clipboard alone.
    static var pasteboard = NSPasteboard.general

    var lineID = 0
    weak var model: SheetModel?

    /// What the view shows, as SheetView gives it.
    struct Content {
        var row = TypedRow()
        var box = Box(width: 0, ascent: 0, descent: 0, draw: { _, _ in })
        var ascent: CGFloat = 0  // of the line and what is beside it: they share a baseline
        var theme = Theme(dark: false)
        var chosen = false  // the row behind it has another color
    }
    var content = Content() {
        didSet {
            typed = nil
            needsDisplay = true
        }
    }

    /// The baseline of a line without anything tall is this far below the top, and its letters
    /// reach this far below that.
    static let ascent = RowView.mathSize * FormulaLayout.lineAscent
    static let descent = RowView.mathSize * FormulaLayout.lineDescent

    private var scroll: CGFloat = 0  // how far the start of a wide line is outside on the left
    private var marked = ""  // an accent that waits for its letter, as ^ on some keyboards
    private var anchor: Int?  // the place where the mouse went down
    private var blinker: Timer?
    private var caretShown = true

    override var isFlipped: Bool { true }
    override var acceptsFirstResponder: Bool { true }
    override var canBecomeKeyView: Bool { isInShownWindow && super.canBecomeKeyView }

    /// The editor of the sheet, if this line has the cursor. Keys go to the sheet's editor even if
    /// it is not this one: the cursor is on its way to another line then.
    private var editor: LineEditor? {
        guard let editor = model?.editor, editor.id == lineID, window?.firstResponder === self
        else { return nil }
        return editor
    }

    // MARK: Geometry

    /// The formula as it is now: after a key, SwiftUI needs a moment to send the new one.
    private var box: Box {
        guard let row = editor?.state.row, row != content.row else { return content.box }
        if let typed, typed.row == row { return typed.box }
        let box = FormulaLayout.box(
            row, size: RowView.mathSize, style: FormulaStyle(content.theme))
        typed = (row, box)
        return box
    }
    private var typed: (row: TypedRow, box: Box)?

    private func scale(_ box: Box) -> CGFloat { LineView.scale(box, width: bounds.width) }

    /// A wide line is made smaller, but not too small to read; then it scrolls.
    private static func scale(_ box: Box, width: CGFloat) -> CGFloat {
        BoxView.scale(box.width, in: width - margin)
    }
    /// Beside the formula there is room for the cursor.
    static let margin: CGFloat = 4

    /// The start of the baseline in this view.
    private func origin(_ scale: CGFloat) -> CGPoint {
        CGPoint(x: 1 - scroll, y: max(LineView.ascent, content.ascent * scale) + 1)
    }

    static func height(_ box: Box, ascent: CGFloat, width: CGFloat) -> CGFloat {
        let scale = scale(box, width: width)
        let top = max(LineView.ascent, ascent * scale)
        return ceil(top + max(LineView.descent, box.descent * scale)) + 2
    }

    /// How far the middle of the letters is below the top of the view: where the bar of a fraction
    /// goes.
    static func middle(_ box: Box, ascent: CGFloat, width: CGFloat) -> CGFloat {
        let scale = scale(box, width: width)
        return max(LineView.ascent, ascent * scale) + 1 - RowView.mathSize * 0.25 * scale
    }

    /// The place for the cursor that is nearest to a point of this view. A place in a fraction or
    /// an exponent counts as near only if the point is about as high.
    private func nearestStop(to point: CGPoint) -> Stop? {
        let box = box
        let scale = scale(box)
        let origin = origin(scale)
        let x = (point.x - origin.x) / scale
        let y = (point.y - origin.y) / scale
        func distance(_ stop: Stop) -> CGFloat {
            let above = stop.y - stop.ascent - y
            let below = y - stop.y - stop.descent
            return abs(stop.x - x) + 2 * max(0, above, below)
        }
        // Of two at the same distance the smaller row wins: it is inside of the other one.
        return box.stops.min {
            let (one, other) = (distance($0), distance($1))
            return abs(one - other) < 0.5 ? $0.size < $1.size : one < other
        }
    }

    /// Where the cursor is in this view if it is at a place of the line.
    func rect(of place: Int) -> CGRect? {
        let box = box
        guard let stop = box.stops.first(where: { $0.place == place }) else { return nil }
        let scale = scale(box)
        let origin = origin(scale)
        return CGRect(
            x: origin.x + stop.x * scale - 1, y: origin.y + (stop.y - stop.size * 0.82) * scale,
            width: 2, height: stop.size * 1.1 * scale)
    }

    var caretRect: CGRect? {
        guard let state = editor?.state, let rect = rect(of: state.caret) else { return nil }
        // A space that was typed, and waits for its letter
        return state.afterSpace ? rect.offsetBy(dx: rect.height * 0.2, dy: 0) : rect
    }

    /// Keeps the cursor in the view when the line is wider.
    private func scrollToCaret() {
        let box = box
        let widest = max(0, box.width * scale(box) + LineView.margin - bounds.width)
        var wanted = min(scroll, widest)
        if let caret = caretRect {
            let x = caret.midX + scroll
            let margin = min(24, bounds.width / 4)
            if x - wanted < margin { wanted = x - margin }
            if x - wanted > bounds.width - margin { wanted = x - bounds.width + margin }
        } else {
            wanted = 0
        }
        wanted = min(max(0, wanted), widest)
        if wanted != scroll { scroll = wanted }
    }

    // MARK: Drawing

    override func draw(_ dirtyRect: NSRect) {
        guard let cg = NSGraphicsContext.current?.cgContext else { return }
        scrollToCaret()
        let box = box
        let scale = scale(box)
        let origin = origin(scale)
        cg.saveGState()
        cg.clip(to: bounds)
        cg.translateBy(x: origin.x, y: origin.y)
        cg.scaleBy(x: scale, y: scale)
        if let state = editor?.state { drawUnder(state, box, cg) }
        box.draw(cg, .zero)
        cg.restoreGState()
        fade(cg, width: box.width * scale)
        drawMarked()
        if caretShown || !blinks, isShowingCaret, editor?.state.selection.isEmpty == true,
            let caret = caretRect
        {
            NSColor.textInsertionPointColor.setFill()
            NSBezierPath(roundedRect: caret, xRadius: 1, yRadius: 1).fill()
        }
    }

    /// Behind the formula: the denominator or exponent that the cursor is in, and what is selected.
    private func drawUnder(_ state: LineEditor.State, _ box: Box, _ cg: CGContext) {
        guard let stop = box.stops.first(where: { $0.place == state.caret }) else { return }
        let row = box.stops.filter { $0.row == stop.row }
        let left = row.map(\.x).min() ?? 0
        let right = row.map(\.x).max() ?? 0
        if stop.isInPart && right > left {
            let part = CGRect(
                x: left - 2, y: stop.y - stop.ascent - 1, width: right - left + 4,
                height: stop.ascent + stop.descent + 2)
            cg.setFillColor(content.theme.partCG)
            cg.addPath(CGPath(roundedRect: part, cornerWidth: 3, cornerHeight: 3, transform: nil))
            cg.fillPath()
        }
        guard !state.selection.isEmpty,
            let from = box.stops.first(where: { $0.place == state.selection.lowerBound }),
            let to = box.stops.first(where: { $0.place == state.selection.upperBound })
        else { return }
        cg.setFillColor(NSColor.selectedTextBackgroundColor.cgColor)
        // In a system of equations, it can go from one row to the next.
        let rows = Set(box.stops.filter { !$0.isInPart || $0.row == from.row }.map(\.row))
        for row in rows where (from.row...to.row).contains(row) {
            let stops = box.stops.filter { $0.row == row }
            guard let start = row == from.row ? from : stops.first,
                let end = row == to.row ? to : stops.last
            else { continue }
            cg.fill(
                CGRect(
                    x: start.x, y: start.y - start.ascent - 1, width: max(3, end.x - start.x),
                    height: start.ascent + start.descent + 2))
        }
    }

    /// Where a wide line goes on outside of the view, it fades out.
    private func fade(_ cg: CGContext, width: CGFloat) {
        let back = content.chosen ? content.theme.chosenCG : content.theme.sheetCG
        guard let clear = back.copy(alpha: 0),
            let gradient = CGGradient(
                colorsSpace: nil, colors: [clear, back] as CFArray, locations: nil)
        else { return }
        let length: CGFloat = 22
        cg.saveGState()
        cg.clip(to: bounds)
        if width + LineView.margin - scroll > bounds.width + 1 {
            cg.drawLinearGradient(
                gradient, start: CGPoint(x: bounds.width - length, y: 0),
                end: CGPoint(x: bounds.width, y: 0), options: [])
        }
        if scroll > 1 {
            cg.drawLinearGradient(
                gradient, start: CGPoint(x: length, y: 0), end: .zero, options: [])
        }
        cg.restoreGState()
    }

    private func drawMarked() {
        guard !marked.isEmpty, let caret = caretRect else { return }
        let text = NSAttributedString(
            string: marked,
            attributes: [
                .font: NSFont.systemFont(ofSize: 16), .foregroundColor: content.theme.inkNS,
                .underlineStyle: NSUnderlineStyle.single.rawValue,
                .backgroundColor: NSColor(cgColor: content.theme.partCG) ?? .clear,
            ])
        text.draw(at: CGPoint(x: caret.maxX, y: caret.minY))
    }

    // MARK: The blinking cursor

    /// In a window that is not shown (the self-test, a snapshot) the cursor is always drawn.
    private var isShowingCaret: Bool {
        guard let window else { return false }
        return !window.isVisible || window.hasKeyboard
    }
    private var blinks: Bool { window?.isVisible ?? false }

    /// The list of names is under the line, where the letters begin, or above the line if there is
    /// no room. It closes when the cursor goes elsewhere.
    private func placeNames() {
        guard let model, let names = model.names, names.line == lineID, let state = editor?.state
        else { return }
        guard state.caret == names.caret && state.selection.isEmpty else {
            return model.closeNames()
        }
        scrollToCaret()
        guard let start = rect(of: names.start) else { return }
        let seen = seen
        model.placeNames(
            x: start.midX, below: seen.maxY - bounds.maxY, above: bounds.minY - seen.minY)
    }

    /// What can be seen of the sheet, in the coordinates of this view, without the edge below that
    /// is behind the button of the keypad.
    private var seen: CGRect {
        guard let sheet = enclosingScrollView else { return bounds }
        var seen = convert(sheet.bounds, from: sheet)
        seen.size.height -= sheet.contentInsets.bottom
        return seen
    }

    /// Shows the cursor, and lets it blink from now on. After each key it is there at once, also if
    /// the sheet was scrolled away from it.
    func showCaret() {
        placeNames()
        caretShown = true
        needsDisplay = true
        if let caret = caretRect,
            !visibleRect.intersection(seen).contains(caret.insetBy(dx: 1, dy: 1))
        {
            scrollToVisible(CGRect(x: 0, y: caret.minY - 10, width: 1, height: caret.height + 20))
        }
        blinker?.invalidate()
        blinker = nil
        guard editor != nil, blinks, isShowingCaret else { return }
        blinker = Timer.scheduledTimer(withTimeInterval: 0.55, repeats: true) { [weak self] _ in
            MainActor.assumeIsolated {
                guard let self else { return }
                self.caretShown.toggle()
                if let caret = self.caretRect {
                    self.setNeedsDisplay(caret.insetBy(dx: -2, dy: -2))
                }
            }
        }
    }

    // MARK: Getting and losing the cursor

    override func becomeFirstResponder() -> Bool {
        guard super.becomeFirstResponder() else { return false }
        // Mathematics is typed with Latin letters: with a Chinese input method on, macOS switches
        // to a Latin one while a line has the cursor, and back afterwards, as it does for
        // passwords.
        inputContext?.allowedInputSourceLocales = [NSAllRomanInputSourcesLocaleIdentifier]
        model?.fieldBegan(lineID)
        onMain { [weak self] in self?.showCaret() }  // the window knows its new responder then
        return true
    }

    override func resignFirstResponder() -> Bool {
        guard super.resignFirstResponder() else { return false }
        leave()
        return true
    }

    private func leave() {
        marked = ""
        anchor = nil
        scroll = 0
        blinker?.invalidate()
        blinker = nil
        needsDisplay = true
        // Later, not now: this can come while SwiftUI takes the view out of the window.
        let id = lineID
        onMain { [weak self, weak model] in
            if let self, let window = self.window, window.firstResponder === self { return }
            model?.fieldEnded(id)
        }
    }

    override func viewWillMove(toWindow newWindow: NSWindow?) {
        super.viewWillMove(toWindow: newWindow)
        if newWindow == nil && window?.firstResponder === self { leave() }
        NotificationCenter.default.removeObserver(self)
    }

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        if let window {
            for name in [NSWindow.didBecomeKeyNotification, NSWindow.didResignKeyNotification] {
                NotificationCenter.default.addObserver(
                    self, selector: #selector(keyWindowChanged), name: name, object: window)
            }
        }
        take(pending)
    }

    @objc private func keyWindowChanged() { if editor != nil { showCaret() } }

    private var pending: SheetModel.FocusRequest?
    private var taken = 0  // the serial of the last request handled

    /// Gets the cursor when the sheet asks for it, as after Return. Later, not now: this is called
    /// while SwiftUI updates the window, and the cursor changes what the window shows.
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
            switch request.caret {
            case .nearTop(let x): self.putCaret(near: CGPoint(x: x, y: 0))
            case .nearBottom(let x): self.putCaret(near: CGPoint(x: x, y: self.bounds.height))
            default: break  // the sheet has put it there
            }
            model.focusRequestDone()
            self.showCaret()
        }
    }

    private func putCaret(near point: CGPoint) {
        if let stop = nearestStop(to: point) { editor?.putCaret(at: stop.place) }
    }

    // MARK: The keyboard

    override func keyDown(with event: NSEvent) {
        NSCursor.setHiddenUntilMouseMoves(true)
        // ⌥↑ and ⌥↓ move the slider of the line. Without one, they are what macOS makes of them.
        let keys = event.modifierFlags.intersection([.option, .command, .control, .shift])
        if keys == .option, event.keyCode == 126 || event.keyCode == 125,
            model?.nudge(up: event.keyCode == 126) == true
        {
            return showCaret()
        }
        interpretKeyEvents([event])
    }

    func insertText(_ string: Any, replacementRange: NSRange) {
        marked = ""
        guard let text = (string as? NSAttributedString)?.string ?? string as? String,
            !text.isEmpty
        else { return }
        if text.contains(where: \.isNewline) {
            model?.paste(text)
        } else {
            model?.type(LineView.keys(in: text))
        }
        showCaret()
    }

    /// A name that has a key of its own on the keypad, such as "x" or "sin(".
    func typeName(_ name: String) {
        marked = ""
        model?.typeName(name)
        showCaret()
    }

    /// The keys that a text from the keyboard stands for. On keyboards where ^ waits for a letter,
    /// ^ and then a come as â: that is x^a, never the name â.
    static func keys(in text: String) -> [String] {
        text.flatMap { character -> [String] in
            let parts = Array(String(character).decomposedStringWithCanonicalMapping.unicodeScalars)
            guard parts.count == 2, parts[1].value == 0x302 else { return [String(character)] }
            return ["^", String(parts[0])]
        }
    }

    /// The keys that the list of names takes, if there is one.
    private static let nameKeys: [Selector: NameList.Key] = [
        #selector(moveUp(_:)): .up, #selector(moveDown(_:)): .down, #selector(insertTab(_:)): .tab,
        #selector(insertNewline(_:)): .enter, #selector(cancelOperation(_:)): .escape,
    ]

    override func doCommand(by selector: Selector) {
        guard let model, let editor = model.editor else { return }
        if let key = LineView.nameKeys[selector], model.pressInNames(key) { return showCaret() }
        let command: CalcEditorCommand
        switch selector {
        case #selector(moveLeft(_:)), #selector(moveBackward(_:)): command = CalcEditorLeft
        case #selector(moveRight(_:)), #selector(moveForward(_:)): command = CalcEditorRight
        case #selector(moveWordLeft(_:)), #selector(moveWordBackward(_:)):
            command = CalcEditorLeftItem
        case #selector(moveWordRight(_:)), #selector(moveWordForward(_:)):
            command = CalcEditorRightItem
        case #selector(moveToLeftEndOfLine(_:)), #selector(moveToBeginningOfLine(_:)),
            #selector(moveToBeginningOfParagraph(_:)):
            command = CalcEditorStart
        case #selector(moveToRightEndOfLine(_:)), #selector(moveToEndOfLine(_:)),
            #selector(moveToEndOfParagraph(_:)):
            command = CalcEditorEnd
        case #selector(moveLeftAndModifySelection(_:)),
            #selector(moveBackwardAndModifySelection(_:)):
            command = CalcEditorSelectLeft
        case #selector(moveRightAndModifySelection(_:)),
            #selector(moveForwardAndModifySelection(_:)):
            command = CalcEditorSelectRight
        case #selector(moveWordLeftAndModifySelection(_:)),
            #selector(moveWordBackwardAndModifySelection(_:)):
            command = CalcEditorSelectLeftItem
        case #selector(moveWordRightAndModifySelection(_:)),
            #selector(moveWordForwardAndModifySelection(_:)):
            command = CalcEditorSelectRightItem
        case #selector(moveToLeftEndOfLineAndModifySelection(_:)),
            #selector(moveToBeginningOfLineAndModifySelection(_:)),
            #selector(moveToBeginningOfParagraphAndModifySelection(_:)),
            #selector(moveUpAndModifySelection(_:)):
            command = CalcEditorSelectToStart
        case #selector(moveToRightEndOfLineAndModifySelection(_:)),
            #selector(moveToEndOfLineAndModifySelection(_:)),
            #selector(moveToEndOfParagraphAndModifySelection(_:)),
            #selector(moveDownAndModifySelection(_:)):
            command = CalcEditorSelectToEnd
        case #selector(moveUp(_:)): return moveVertically(up: true)
        case #selector(moveDown(_:)): return moveVertically(up: false)
        case #selector(moveToBeginningOfDocument(_:)): return model.moveToEdge(first: true)
        case #selector(moveToEndOfDocument(_:)): return model.moveToEdge(first: false)
        case #selector(insertTab(_:)), #selector(insertTabIgnoringFieldEditor(_:)):
            if !model.perform(CalcEditorNextBox) { model.moveFocusByTab(back: false) }
            return showCaret()
        case #selector(insertBacktab(_:)):
            if !model.perform(CalcEditorPreviousBox) { model.moveFocusByTab(back: true) }
            return showCaret()
        case #selector(insertNewline(_:)), #selector(insertLineBreak(_:)),
            #selector(insertNewlineIgnoringFieldEditor(_:)):
            return model.newLine()
        case #selector(deleteBackward(_:)),
            #selector(deleteBackwardByDecomposingPreviousCharacter(_:)):
            if editor.state.isAtStart {
                _ = model.backspaceAtStart()
                return showCaret()
            }
            command = CalcEditorErase
        case #selector(deleteForward(_:)):
            if editor.state.isAtEnd {
                _ = model.deleteAtEnd()
                return showCaret()
            }
            command = CalcEditorEraseNext
        case #selector(deleteWordBackward(_:)): return erase(CalcEditorSelectLeftItem)
        case #selector(deleteWordForward(_:)): return erase(CalcEditorSelectRightItem)
        case #selector(deleteToBeginningOfLine(_:)), #selector(deleteToBeginningOfParagraph(_:)):
            return erase(CalcEditorSelectToStart)
        case #selector(deleteToEndOfLine(_:)), #selector(deleteToEndOfParagraph(_:)):
            return erase(CalcEditorSelectToEnd)
        case #selector(cancelOperation(_:)):
            if let close = model.closeWindow { close() } else { window?.makeFirstResponder(nil) }
            return
        default:
            return super.doCommand(by: selector)  // such as Page Down, for the list of lines
        }
        model.perform(command)
        showCaret()
    }

    /// Selects with a command, unless something is selected already, and deletes that.
    private func erase(_ selecting: CalcEditorCommand) {
        guard let model, let editor = model.editor else { return }
        if editor.state.selection.isEmpty { model.perform(selecting) }
        if !editor.state.selection.isEmpty { model.perform(CalcEditorErase) }
        showCaret()
    }

    /// ↑ and ↓: from a denominator to its numerator, or else to the next line. The cursor keeps its
    /// x; from the end of a line it goes to the end of the next one.
    private func moveVertically(up: Bool) {
        guard let model else { return }
        guard let editor, let caret = caretRect else {  // the cursor is on its way to another line
            _ = model.moveFocus(by: up ? -1 : 1, caret: .end)
            return
        }
        if let first = editor.rowBeside(above: up) {
            let box = box
            let x = (caret.midX - origin(scale(box)).x) / scale(box)
            let row = box.stops.filter { $0.row == first }
            if let stop = row.min(by: { abs($0.x - x) < abs($1.x - x) }) {
                editor.putCaret(at: stop.place)
                return showCaret()
            }
        }
        let target: CaretTarget =
            editor.state.isAtEnd ? .end : up ? .nearBottom(caret.midX) : .nearTop(caret.midX)
        if !model.moveFocus(by: up ? -1 : 1, caret: target) {
            editor.putCaret(at: up ? 0 : editor.state.row.end)
        }
        showCaret()
    }

    // MARK: The input method

    func setMarkedText(_ string: Any, selectedRange: NSRange, replacementRange: NSRange) {
        marked = (string as? NSAttributedString)?.string ?? string as? String ?? ""
        showCaret()
    }

    func unmarkText() {
        if !marked.isEmpty { insertText(marked, replacementRange: .notFound) }
    }

    func hasMarkedText() -> Bool { !marked.isEmpty }
    func markedRange() -> NSRange {
        marked.isEmpty ? .notFound : NSRange(location: 0, length: (marked as NSString).length)
    }
    func selectedRange() -> NSRange { NSRange(location: 0, length: 0) }
    func validAttributesForMarkedText() -> [NSAttributedString.Key] { [] }
    func attributedSubstring(forProposedRange range: NSRange, actualRange: NSRangePointer?)
        -> NSAttributedString?
    { nil }
    func characterIndex(for point: NSPoint) -> Int { NSNotFound }

    /// Where the emoji picker and the like open.
    func firstRect(forCharacterRange range: NSRange, actualRange: NSRangePointer?) -> NSRect {
        guard let window else { return .zero }
        return window.convertToScreen(convert(caretRect ?? bounds, to: nil))
    }

    // MARK: The mouse

    override func resetCursorRects() { addCursorRect(bounds, cursor: .iBeam) }
    /// A click that brings the window to the front puts the cursor where it is, too.
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }

    override func mouseDown(with event: NSEvent) {
        let point = convert(event.locationInWindow, from: nil)
        let stop = nearestStop(to: point)
        model?.dropFocusRequest()
        if window?.firstResponder !== self { window?.makeFirstResponder(self) }
        guard let editor, let stop else { return }
        inputContext?.discardMarkedText()
        marked = ""
        let state = editor.state
        switch event.clickCount {
        case 1 where event.modifierFlags.contains(.shift):
            let from = state.selection.isEmpty ? state.caret : otherEnd(of: state)
            anchor = from
            editor.select(from: from, to: stop.place)
        case 1:
            anchor = stop.place
            editor.putCaret(at: stop.place)
        case 2:
            // The name under the pointer, also if the pointer is nearer to its end.
            let x = (point.x - origin(scale(box)).x) / scale(box)
            let row = box.stops.filter { $0.row == stop.row }
            let before = row.last { $0.place < stop.place && $0.x <= x }
            editor.selectItem(at: x < stop.x ? before?.place ?? stop.place : stop.place)
        default:
            _ = editor.perform(CalcEditorSelectAll)
        }
        showCaret()
    }

    private func otherEnd(of state: LineEditor.State) -> Int {
        state.caret == state.selection.lowerBound
            ? state.selection.upperBound : state.selection.lowerBound
    }

    override func mouseDragged(with event: NSEvent) {
        let point = convert(event.locationInWindow, from: nil)
        guard let editor, let anchor, let stop = nearestStop(to: point) else { return }
        if stop.place == anchor {
            editor.putCaret(at: anchor)
        } else {
            editor.select(from: anchor, to: stop.place)
        }
        showCaret()
    }

    override func mouseUp(with event: NSEvent) { anchor = nil }

    override func menu(for event: NSEvent) -> NSMenu? {
        let place = nearestStop(to: convert(event.locationInWindow, from: nil))?.place
        model?.dropFocusRequest()
        if window?.firstResponder !== self { window?.makeFirstResponder(self) }
        if let editor, let place {
            let selected = editor.state.selection
            if selected.isEmpty || !(selected.lowerBound...selected.upperBound).contains(place) {
                editor.putCaret(at: place)
                showCaret()
            }
        }
        let menu = NSMenu()
        if editor?.state.selection.isEmpty == false {
            menu.addItem(withTitle: "Cut", action: #selector(cut(_:)), keyEquivalent: "")
            menu.addItem(withTitle: "Copy", action: #selector(copy(_:)), keyEquivalent: "")
        }
        menu.addItem(withTitle: "Paste", action: #selector(paste(_:)), keyEquivalent: "")
        menu.addItem(withTitle: "Select All", action: #selector(selectAll(_:)), keyEquivalent: "")
        let copies = model?.copyItems(of: lineID) ?? []  // the same as those of the ⧉
        if !copies.isEmpty { menu.addItem(.separator()) }
        for item in copies { menu.addItem(item) }
        return menu
    }

    // MARK: Copy and paste

    func validateMenuItem(_ item: NSMenuItem) -> Bool {
        guard let state = editor?.state else { return false }
        switch item.action {
        case #selector(copy(_:)):
            return !state.selection.isEmpty || model?.copiedLine(at: lineID) != nil
        case #selector(cut(_:)), #selector(delete(_:)):
            return !state.selection.isEmpty
        case #selector(paste(_:)), #selector(pasteAsPlainText(_:)):
            return LineView.pasteboard.string(forType: .string) != nil
        case #selector(selectAll(_:)):
            return !state.text.isEmpty
        default:
            return true
        }
    }

    /// What is selected, or else the result of the line.
    @objc func copy(_ sender: Any?) {
        guard let model, let text = editor?.state.selectedText else { return }
        guard text.isEmpty else { return model.copy(text) }
        guard let line = model.copiedLine(at: lineID) else { return NSSound.beep() }
        model.copyLine(line)
        model.copiedResult?()
    }

    @objc func cut(_ sender: Any?) {
        guard let state = editor?.state, !state.selection.isEmpty else { return }
        copy(sender)
        delete(sender)
    }

    @objc func delete(_ sender: Any?) {
        guard let state = editor?.state, !state.selection.isEmpty else { return }
        model?.perform(CalcEditorErase)
        showCaret()
    }

    /// Text with line breaks becomes several lines.
    @objc func paste(_ sender: Any?) {
        guard editor != nil, let text = LineView.pasteboard.string(forType: .string) else { return }
        model?.paste(text)
        showCaret()
    }

    @objc func pasteAsPlainText(_ sender: Any?) { paste(sender) }

    override func selectAll(_ sender: Any?) {
        _ = editor?.perform(CalcEditorSelectAll)
        showCaret()
    }

    // MARK: For VoiceOver and other programs: a text field

    override func isAccessibilityElement() -> Bool { true }
    override func accessibilityRole() -> NSAccessibility.Role? { .textField }
    override func accessibilityLabel() -> String? { "Line" }
    override func accessibilityValue() -> Any? { model?.text(of: lineID) }
    override func accessibilitySelectedText() -> String? { editor?.state.selectedText ?? "" }
    override func isAccessibilityFocused() -> Bool { window?.firstResponder === self }
    override func setAccessibilityFocused(_ focused: Bool) {
        if focused { window?.makeFirstResponder(self) }
    }
    override func setAccessibilityValue(_ value: Any?) {
        guard let text = value as? String else { return }
        window?.makeFirstResponder(self)
        model?.replaceText(with: text)
        showCaret()
    }
}

extension NSRange {
    fileprivate static let notFound = NSRange(location: NSNotFound, length: 0)
}

extension NSView {
    /// For `canBecomeKeyView` of the lines and tables: the sheet says which of them has the cursor.
    /// AppKit gives the keyboard to the first view that can have it, just before it shows a window.
    /// On macOS 26, SwiftUI is still making the window then, and the sheet must not change.
    var isInShownWindow: Bool { window?.isVisible == true }
}

extension NSWindow {
    /// The window of Quick Calc works while another app is the active one.
    var worksAlways: Bool { styleMask.contains(.nonactivatingPanel) }
    /// Keys that are typed come here.
    var hasKeyboard: Bool { isKeyWindow && (NSApp.isActive || worksAlways) }
}

struct LineField: NSViewRepresentable {
    let model: SheetModel
    let id: Int
    let content: LineView.Content
    /// The sheet's request for the cursor, if it is for this line.
    let request: SheetModel.FocusRequest?

    func makeNSView(context: Context) -> LineView {
        let view = LineView(frame: .zero)
        view.model = model
        update(view)
        return view
    }

    func updateNSView(_ view: LineView, context: Context) { update(view) }

    private func update(_ view: LineView) {
        view.lineID = id
        view.content = content
        view.take(request)
    }

    func sizeThatFits(_ proposal: ProposedViewSize, nsView: LineView, context: Context) -> CGSize? {
        let width = proposal.width ?? 200
        return CGSize(
            width: width,
            height: LineView.height(content.box, ascent: content.ascent, width: width))
    }
}
