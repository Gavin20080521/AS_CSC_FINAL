// Matrices on the sheet (docs/07-mac-app.md, section 3, step 23): the button Matrix with the squares
// to choose a size from, which the keypad has too, and what a choice does. How a matrix is drawn is
// in FormulaView.swift; typing and moving in its boxes is decided in libs/sheet.
import AppKit
import CalcSheetC
import SwiftUI

struct MatrixSize: Equatable {
    var rows: Int
    var columns: Int

    var text: String { "\(rows) × \(columns)" }
    /// For VoiceOver
    var words: String {
        "\(rows) \(rows == 1 ? "row" : "rows"), \(columns) \(columns == 1 ? "column" : "columns")"
    }
}

/// "Matrix" above the sheet, while its squares are open.
struct MatrixSizes: Equatable {
    static let most = MatrixSize(rows: 6, columns: 6)

    var chosen: MatrixSize
    let isNew: Bool  // or else the cursor is in a matrix, which gets this size

    /// The keys with arrows make it larger or smaller.
    fileprivate mutating func change(rows: Int = 0, columns: Int = 0) {
        chosen.rows = min(max(chosen.rows + rows, 1), MatrixSizes.most.rows)
        chosen.columns = min(max(chosen.columns + columns, 1), MatrixSizes.most.columns)
    }
}

extension SheetModel {
    /// The button Matrix: opens the squares, or closes them.
    func showMatrixSizes() {
        if matrixSizes != nil { return closeMatrixSizes() }
        openCell?.take()
        stopPlaying()
        closeNames()
        closeFormulas()
        closeDistributions()
        let now = editor?.matrixSize
        matrixSizes = MatrixSizes(chosen: now ?? MatrixSize(rows: 2, columns: 2), isNew: now == nil)
    }

    func closeMatrixSizes() { if matrixSizes != nil { matrixSizes = nil } }

    func chooseMatrixSize(_ size: MatrixSize) {
        if matrixSizes != nil && matrixSizes?.chosen != size { matrixSizes?.chosen = size }
    }

    /// A key while the squares are open. False if it is none for them, and they are closed then.
    func pressInMatrixSizes(_ key: NSEvent) -> Bool {
        guard let sizes = matrixSizes else { return false }
        switch (ListKey(key), key.keyCode) {
        case (.up, _): matrixSizes?.change(rows: -1)
        case (.down, _): matrixSizes?.change(rows: 1)
        case (_, 123): matrixSizes?.change(columns: -1)
        case (_, 124): matrixSizes?.change(columns: 1)
        case (.take, _): addMatrix(sizes.chosen)
        case (.close, _): closeMatrixSizes()
        default:
            closeMatrixSizes()
            return false
        }
        return true
    }

    /// A size was chosen. The matrix that the cursor is in gets it. Or else a new one goes to the
    /// cursor if something has to come next there, as in 2A +, and otherwise it becomes a line
    /// A = … of its own, below the chosen one or in its place if it is blank. The cursor is in the
    /// first empty box then.
    func addMatrix(_ size: MatrixSize) {
        closeMatrixSizes()
        if let editor, editor.matrixSize != nil || editor.expectsValue {
            if !putMatrix(size) { NSSound.beep() }
            return requestFocus(editor.id, caret: .place(editor.state.caret))
        }
        let chosen = (editor?.id ?? selectedID).flatMap(index) ?? entries.count - 1
        let replaces = entries[chosen].isBlank
        let line = LineEditor(id: 0, text: "\(sheet.matrixName)=")
        guard line.putMatrix(size), replaces || entries.count < SheetModel.maxLines else {
            return NSSound.beep()
        }
        remember("Add Matrix")
        let new = Entry(id: takeID(), text: line.state.text)
        entries.replaceSubrange(
            replaces ? chosen..<chosen + 1 : chosen + 1..<chosen + 1, with: [new])
        changed()
        requestFocus(new.id, caret: .firstBox)
    }
}

extension Sheet {
    /// A name for a new matrix: "A", or the next letter that means nothing yet
    /// (calc_sheet_matrix_name).
    var matrixName: String { String(cString: calc_sheet_matrix_name(pointer)) }
}

// MARK: The button and its squares

struct MatrixButton: View {
    let model: SheetModel  // only for what a click does
    let isOpen: Bool
    let hasWord: Bool
    let theme: Theme

    var body: some View {
        TopButton(
            title: "Matrix", hasWord: hasWord, isLit: isOpen, theme: theme,
            help: "Numbers in rows and columns: choose how many"
        ) {
            model.showMatrixSizes()
        } sign: {
            Sign().fill().frame(width: 14, height: 14)
        }
        .anchorPreference(key: OpenListPlace.self, value: .bounds) { isOpen ? $0 : nil }
    }

    /// Four numbers between brackets
    private struct Sign: Shape {
        func path(in rect: CGRect) -> Path {
            var path = Path()
            let frame = rect.insetBy(dx: 0.5, dy: 1)
            for (edge, foot) in [
                (frame.minX, frame.minX), (frame.maxX - 1.15, frame.maxX - 3.4),
            ] {
                path.addRect(CGRect(x: edge, y: frame.minY, width: 1.15, height: frame.height))
                for y in [frame.minY, frame.maxY - 1.15] {
                    path.addRect(CGRect(x: foot, y: y, width: 3.4, height: 1.15))
                }
            }
            for x in [-2.1, 2.1] {
                for y in [-2.3, 2.3] {
                    path.addRect(
                        CGRect(
                            x: rect.midX + x - 1.2, y: rect.midY + y - 1.2, width: 2.4, height: 2.4)
                    )
                }
            }
            return path
        }
    }
}

/// Under the button: squares like the boxes of the matrix. Those up to the pointer are the size.
struct MatrixSizesView: View {
    let model: SheetModel  // only for what the pointer does
    let sizes: MatrixSizes
    let theme: Theme

    private static let size = CGSize(width: 170, height: 208)
    private static let titleHeight: CGFloat = 24

    var body: some View {
        let size = MatrixSizesView.size
        let top = MatrixSizesView.titleHeight
        let key = KeyPlace(
            key: .matrix(upTo: MatrixSizes.most),
            frame: CGRect(x: 0, y: top, width: size.width, height: size.height - top),
            size: sizes.chosen, isBare: true)
        let title = FunctionLayout.Title(
            text: sizes.isNew ? "New Matrix" : "Size of This Matrix",
            frame: CGRect(x: 12, y: 4, width: size.width - 24, height: top))
        KeyGridView(
            content: KeyGrid.Content(
                places: [key], titles: [title], letterSize: 19, theme: theme),
            label: title.text, press: model.press, choose: model.chooseMatrixSize
        )
        .frame(width: size.width, height: size.height)
        .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
        .modifier(ListCard(theme: theme))
    }
}

/// The squares on a key of the keypad or in the list of the button: as large as there is room for,
/// with the size in words under them.
struct SizeSquares {
    let most: MatrixSize
    private let side: CGFloat
    private let gap: CGFloat
    private let origin: CGPoint
    /// Where the size is written
    let footer: CGRect

    init(_ most: MatrixSize, in frame: CGRect) {
        self.most = most
        let foot = min(26, frame.height * 0.2)
        let gap: CGFloat = frame.width > 120 ? 3 : 2
        let (rows, columns) = (CGFloat(most.rows), CGFloat(most.columns))
        let margin = min(10, frame.width * 0.07)
        side = min(
            (frame.width - 2 * margin - (columns - 1) * gap) / columns,
            (frame.height - margin - foot - (rows - 1) * gap) / rows
        ).rounded(.down)
        self.gap = gap
        let width = columns * (side + gap) - gap
        let height = rows * (side + gap) - gap
        origin = CGPoint(
            x: (frame.midX - width / 2).rounded(),
            y: (frame.minY + (frame.height - foot - height) * 0.6).rounded())
        footer = CGRect(
            x: frame.minX, y: origin.y + height, width: frame.width,
            height: frame.maxY - origin.y - height)
    }

    /// The last square of a size
    func square(_ size: MatrixSize) -> CGRect {
        CGRect(
            x: origin.x + CGFloat(size.columns - 1) * (side + gap),
            y: origin.y + CGFloat(size.rows - 1) * (side + gap), width: side, height: side)
    }

    var all: [MatrixSize] {
        (1...most.rows).flatMap { row in
            (1...most.columns).map { MatrixSize(rows: row, columns: $0) }
        }
    }

    /// The size up to the square that is nearest to a point
    func size(at point: CGPoint) -> MatrixSize {
        func number(_ distance: CGFloat, _ most: Int) -> Int {
            min(max(Int((distance / (side + gap)).rounded(.up)), 1), most)
        }
        return MatrixSize(
            rows: number(point.y - origin.y + gap / 2, most.rows),
            columns: number(point.x - origin.x + gap / 2, most.columns))
    }
}
