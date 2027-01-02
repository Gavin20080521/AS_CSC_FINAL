// The line with the cursor: the editor of libs/sheet (CalcEditor in calc_sheet.h) as a Swift class.
// What each key does is decided there (docs/07-mac-app.md, section 3, step 21); this file only
// passes keys on and keeps what is seen after them.
import CalcSheetC
import Foundation

final class LineEditor {
    /// What is seen, and where the cursor is. Places are counted as in `TypedItem.place`.
    struct State: Equatable {
        var text = ""
        var row = TypedRow()
        var caret = 0
        var selection = 0..<0  // two places in one row; empty if nothing is selected
        var selectedText = ""
        var afterSpace = false  // a space was just typed: the next letter starts a new name
        var sameStep = 0  // how many changes by typing, before the last one, are undone with it

        var isAtStart: Bool { caret == 0 && selection.isEmpty }
        var isAtEnd: Bool { caret == row.end && selection.isEmpty }
    }

    let id: Int  // of the line
    private(set) var state = State()
    private var pointer: OpaquePointer

    /// The cursor is at the end of the text.
    init(id: Int, text: String) {
        self.id = id
        pointer = calc_editor_create(text)
        look()
    }

    /// The editor as it is now, for Undo to go back to. Undo keeps many, so they are small: until
    /// this one takes the names of the sheet, it cannot be used, and its `state` has no row.
    init(copyOf other: LineEditor) {
        id = other.id
        state = other.state
        state.row = TypedRow()
        pointer = calc_editor_copy(other.pointer)
    }

    deinit { calc_editor_destroy(pointer) }

    /// The text of the line changed in another way than by typing, such as with its slider. The
    /// cursor stays at its place, if there still is one.
    func replace(with text: String) {
        let caret = state.caret
        calc_editor_destroy(pointer)
        pointer = calc_editor_create(text)
        calc_editor_put_caret(pointer, caret)
        look()
    }

    /// Which names the sheet defines, for this line of it.
    func takeNames(from sheet: Sheet, line: Int) {
        sheet.giveNames(to: pointer, line: line)
        look()
    }

    /// What one key gives, such as "x", "(" or " ". False if the line is full.
    func type(_ key: String) -> Bool {
        defer { look() }
        return calc_editor_type(pointer, key)
    }

    /// A name that has a key of its own on the keypad, such as "x" or "sin(". False if the line is
    /// full.
    func typeName(_ name: String) -> Bool {
        defer { look() }
        return calc_editor_type_name(pointer, name)
    }

    /// A distribution that has a key of its own on the keypad: N( behind X ~, or X ~ N( in an empty
    /// line. This is line `line` of the sheet, or a new one if the sheet has no such line. False if
    /// it means nothing where the cursor is, or if the line is full.
    func typeDistribution(_ kind: CalcDistributionKind, in sheet: Sheet, line: Int) -> Bool {
        defer { look() }
        return calc_editor_type_distribution(pointer, sheet.pointer, line, kind)
    }

    /// A matrix with empty boxes at the cursor; or this size for the one that the cursor is in,
    /// whose numbers stay where there is still a box. False if the line is full.
    func putMatrix(_ size: MatrixSize) -> Bool {
        defer { look() }
        return calc_editor_put_matrix(pointer, size.rows, size.columns)
    }

    /// Of the matrix that the cursor is in; nil if it is in none.
    var matrixSize: MatrixSize? {
        var size = MatrixSize(rows: 0, columns: 0)
        return calc_editor_matrix_size(pointer, &size.rows, &size.columns) ? size : nil
    }

    /// Whether a number or a matrix has to come next, as behind A =.
    var expectsValue: Bool { calc_editor_expects_value(pointer) }

    /// The names that the letters before the cursor can become, if this is line `line` of the
    /// sheet. `old` is the list before the last letter.
    func names(from sheet: Sheet, line: Int, after old: NameList?) -> NameList? {
        NameList(
            sheet.completions(for: pointer, line: line), lines: sheet.lines, of: self, after: old)
    }

    /// Types a name of the last list, which must still be right. False if the line is full.
    func complete(_ name: Int) -> Bool {
        defer { look() }
        return calc_editor_complete(pointer, name)
    }

    /// The cursor is behind the text then, or else before it, as when the next line joins this one.
    func paste(_ text: String, caretBehind: Bool = true) -> Bool {
        defer { look() }
        return calc_editor_paste(pointer, text, caretBehind)
    }

    /// False if there is nothing to do, as for ← at the start of the line.
    func perform(_ command: CalcEditorCommand) -> Bool {
        defer { look() }
        return calc_editor_do(pointer, command)
    }

    func putCaret(at place: Int) {
        calc_editor_put_caret(pointer, max(0, place))
        look()
    }

    func select(from: Int, to: Int) {
        calc_editor_select(pointer, max(0, from), max(0, to))
        look()
    }

    /// The name, the number or the fraction behind a place.
    func selectItem(at place: Int) {
        calc_editor_select_item(pointer, max(0, place))
        look()
    }

    /// The first place of the row above or below the cursor, such as the denominator below a
    /// numerator; nil if there is none.
    func rowBeside(above: Bool) -> Int? {
        var place = 0
        return calc_editor_row_beside(pointer, above, &place) ? place : nil
    }

    /// The texts before and behind the cursor; nil if it is inside of something, such as a
    /// fraction, which Return does not break.
    func split() -> (before: String, behind: String)? {
        var before: UnsafePointer<CChar>?
        var behind: UnsafePointer<CChar>?
        guard calc_editor_split(pointer, &before, &behind), let before, let behind else {
            return nil
        }
        return (String(cString: before), String(cString: behind))
    }

    private func look() {
        let seen = calc_editor_state(pointer)
        state = State(
            text: String(cString: seen.text), row: Sheet.typed(seen.row), caret: seen.caret,
            selection: seen.selection_from..<max(seen.selection_from, seen.selection_to),
            selectedText: String(cString: seen.selected_text), afterSpace: seen.after_space,
            sameStep: seen.same_step)
    }
}
