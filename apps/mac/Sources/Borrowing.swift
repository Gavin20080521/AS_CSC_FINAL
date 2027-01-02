// Names that a line of Quick Calc uses and that only the sheet in the large window has
// (docs/07-mac-app.md, section 3, step 24): a button under the line takes them over. Which lines
// say what they are is decided in libs/sheet (borrowed.cpp).
import AppKit
import CalcSheetC
import SwiftUI

/// The lines of the other sheet that a line needs, so that it has all its names.
struct Borrowed: Equatable {
    var lines: [String]  // "v0 = 12", "h(t) = v0 t - 4.9t^2"
    var names: [String]  // "v0", "h"
    var place: Int  // the line above which they go

    init(_ lines: [String], place: Int) {
        self.lines = lines
        self.place = place
        names = Sheet(TypedSheet(texts: lines)).lines.flatMap { line in
            [line.name].filter { !$0.isEmpty } + line.letters
        }
    }

    private static let longest = 24

    /// What the button adds: "h(t) = 5t - 4.9t^2", "h(t) = …" if that is too long, and "v0 = 12 and
    /// h(t) = …" for two lines.
    var title: String {
        func short(_ line: String, _ most: Int) -> String {
            guard line.count > most, let end = line.firstIndex(where: { "=~".contains($0) }) else {
                return line
            }
            return line[...end] + " …"
        }
        if lines.count == 1 { return short(lines[0], Borrowed.longest) }
        let parts = lines.suffix(3).map { short($0, 12) }
        let more = lines.count - parts.count
        return (more > 0 ? "\(more) more, " : "") + parts.dropLast().joined(separator: ", ")
            + " and \(parts[parts.count - 1])"
    }
}

extension Sheet {
    /// What the lines of this sheet need from `other`, by their places.
    func borrowed(from other: Sheet) -> [Int: Borrowed] {
        calc_sheet_borrow(pointer, other.pointer)
        var all: [Int: Borrowed] = [:]
        for i in lines.indices {
            var (count, place) = (0, 0)
            guard let texts = calc_sheet_borrowed(pointer, i, &count, &place), count > 0 else {
                continue
            }
            all[i] = Borrowed((0..<count).map { String(cString: texts[$0]!) }, place: place)
        }
        return all
    }
}

extension SheetModel {
    /// Looks for the names again: a line has changed, here or on the other sheet.
    func findBorrowed() {
        let found = lender?().map { sheet.borrowed(from: $0.sheet) } ?? [:]
        let now = Dictionary(uniqueKeysWithValues: found.map { (entries[$0.key].id, $0.value) })
        if borrowed != now { borrowed = now }
    }

    /// The button under a line: what it needs goes above it. Angles are read as on the other sheet
    /// then, unless a line here has some already.
    func takeBorrowed(for id: Int) {
        guard let new = borrowed[id], new.place <= entries.count else { return }
        guard entries.count + new.lines.count <= SheetModel.maxLines else { return NSSound.beep() }
        remember(new.lines.count == 1 ? "Add Line" : "Add Lines")
        let inDegrees = lender?()?.degrees ?? degrees
        let hasAngles = Sheet(TypedSheet(texts: new.lines)).usesAngles
        if hasAngles && !sheet.usesAngles { setUnit(degrees: inDegrees) }
        entries.insert(contentsOf: new.lines.map { Entry(id: takeID(), text: $0) }, at: new.place)
        changed()
    }
}

/// Under a line of Quick Calc: what the sheet in the large window has for it.
struct BorrowedRow: View {
    let model: SheetModel
    let id: Int
    let borrowed: Borrowed
    let message: String
    let theme: Theme

    var body: some View {
        RowView.beside(
            Text(message).font(.system(size: 12)).foregroundStyle(theme.quiet)
                .fixedSize(horizontal: false, vertical: true)
        ) {
            Chip(
                title: "Add \(borrowed.title)",
                help: "From the sheet in the large window:\n"
                    + borrowed.lines.joined(separator: "\n"),
                theme: theme
            ) { model.takeBorrowed(for: id) }
        }
    }
}
