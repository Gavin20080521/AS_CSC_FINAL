// A sheet on paper (docs/07-mac-app.md, section 3, step 24): its name, its lines with their results,
// its tables, and the graph at the end. File → Print… opens the panel of macOS, which shows the
// pages before they are printed; File → Export as PDF… writes them into a file.
import AppKit
import SwiftUI

/// The pages of a sheet. Everything in them has y downward.
@MainActor
struct PrintedSheet {
    /// What no page cuts in two: a line, a row of a table, the graph.
    struct Piece {
        var size: CGSize
        var above: CGFloat = 0  // the space over it, if it is not the first on its page
        var next: CGFloat = 0  // what has to fit under it: a name is not the last on its page
        var heading: [Piece] = []  // of its table, once more if a page begins with this row
        var draw: (CGContext, CGPoint) -> Void
    }
    typealias Page = [(piece: Piece, at: CGPoint)]

    let size: CGSize  // of a page, without its margins
    private(set) var pages: [Page] = [[]]
    private var y: CGFloat = 0  // where the next piece goes on the last page
    private let title: String

    private static let footer: CGFloat = 24  // at the bottom, for "2 / 3"
    private static let text: CGFloat = 12
    fileprivate static let black = CGColor(gray: 0, alpha: 1)
    fileprivate static let gray = CGColor(gray: 0.45, alpha: 1)
    fileprivate static func font(_ size: CGFloat, bold: Bool = false) -> NSFont {
        NSFont(name: bold ? "STIXTwoText-Bold" : "STIXTwoText", size: size)
            ?? .systemFont(ofSize: size, weight: bold ? .bold : .regular)
    }
    fileprivate static func dot(_ color: Int, _ cg: CGContext, _ x: CGFloat, baseline: CGFloat) {
        cg.setFillColor(Theme(dark: false, printed: true).curveCG(color))
        cg.fillEllipse(in: CGRect(x: x, y: baseline - 7, width: 7, height: 7))
    }

    init(_ model: SheetModel, size: CGSize) {
        self.size = size
        title = model.title
        let graph = GraphPage(model: model)
        // Dots say which curve is which, as on the sheet. Without a graph they say nothing.
        let hasGraph = !graph.isBlank
        let hasDots = hasGraph && model.entries.contains { $0.color != nil && !$0.hidden }
        let indent: CGFloat = hasDots ? 15 : 0
        place(heading(isInDegrees: model.degrees))
        for (i, entry) in model.entries.enumerated() where !entry.isBlank {
            if let table = model.table(entry.id) {
                place(
                    PrintedTable(table, of: model, hasDots: hasGraph)
                        .pieces(indent, room: size.width - indent))
            } else {
                place(line(i, of: model, indent, hasDots: hasDots))
            }
        }
        if hasGraph { place([self.graph(graph)]) }
    }

    /// Fills one page after the other.
    private mutating func place(_ pieces: [Piece]) {
        func put(_ piece: Piece) {
            if !pages[pages.count - 1].isEmpty { y += piece.above }
            pages[pages.count - 1].append((piece, CGPoint(x: 0, y: y)))
            y += piece.size.height
        }
        for piece in pieces {
            let needed = piece.above + piece.size.height + piece.next
            if needed > rest && !pages[pages.count - 1].isEmpty {
                pages.append([])
                y = 0
                piece.heading.forEach(put)
            }
            put(piece)
        }
    }
    /// Of the last page
    private var rest: CGFloat { size.height - PrintedSheet.footer - y }

    /// Draws page `n` with its top left corner at `origin`.
    func draw(_ n: Int, _ cg: CGContext, at origin: CGPoint = .zero) {
        for (piece, at) in pages[n] {
            cg.saveGState()
            piece.draw(cg, CGPoint(x: origin.x + at.x, y: origin.y + at.y))
            cg.restoreGState()
        }
        guard pages.count > 1 else { return }
        let font = PrintedSheet.font(10)
        let number = TextLine("\(n + 1) / \(pages.count)", font)
        let name = TextLine(title, font, atMost: size.width / 2)
        let width = number.width + (title.isEmpty ? 0 : name.width + 12)
        let at = CGPoint(x: origin.x + (size.width - width) / 2, y: origin.y + size.height - 4)
        name.draw(cg, at: at, PrintedSheet.gray)
        number.draw(cg, at: CGPoint(x: at.x + width - number.width, y: at.y), PrintedSheet.gray)
    }

    // MARK: Lines

    /// The name of the sheet, and what a reader has to know about sin(30) = 1/2.
    private func heading(isInDegrees: Bool) -> [Piece] {
        if title.isEmpty && !isInDegrees { return [] }
        let unit = TextLine(isInDegrees ? "Angles in degrees" : "", PrintedSheet.font(10))
        let name = TextLine(
            title, PrintedSheet.font(17, bold: true), atMost: size.width - unit.width - 20)
        let width = size.width
        return [
            Piece(size: CGSize(width: width, height: 24), next: 40) { cg, p in
                name.draw(cg, at: CGPoint(x: p.x, y: p.y + 16), PrintedSheet.black)
                unit.draw(
                    cg, at: CGPoint(x: p.x + width - unit.width, y: p.y + 16), PrintedSheet.gray)
            }
        ]
    }

    /// The line as it is copied as a picture, each solution of an equation in a row of its own. One
    /// that cannot be read is there as it is typed.
    private func formulas(_ i: Int, of model: SheetModel) -> [Formula] {
        guard let whole = model.sheet.wholeLine(i)?.formula else { return [] }
        let line = model.lines[i]
        var rows = whole.kind == .lines ? whole.parts : [whole]
        if let fit = line.fit, !fit.r.isEmpty, rows.count > 1 {
            rows[1].parts += [Formula(kind: .number, text: ", ")]
            rows[1].parts += Formula.relation(Formula(kind: .name, text: "r"), fit.r).parts
        }
        if let polar = line.polar?.formula {
            let all = rows[0].kind == .row ? rows[0].parts : [rows[0]]
            rows[0] = Formula(kind: .row, parts: all + polar.parts)
        }
        return rows
    }

    private func line(
        _ i: Int, of model: SheetModel, _ indent: CGFloat, hasDots: Bool
    ) -> [Piece] {
        let (entry, line) = (model.entries[i], model.lines[i])
        let room = CGSize(width: size.width - indent, height: size.height - PrintedSheet.footer)
        var boxes: [(box: Box, indent: CGFloat)] = []
        func add(_ box: Box, _ more: CGFloat = 0) {
            let scale = min((room.width - more) / box.width, room.height / box.height)
            boxes.append((scale < 1 ? box.scaled(by: scale) : box, more))
        }
        let rows = formulas(i, of: model)
        // With a fit, it says which number is which letter.
        if rows.isEmpty || line.fit?.copied.isEmpty == false {
            var style = FormulaStyle(ink: PrintedSheet.black)
            style.emptyBox = CGColor(gray: 0.85, alpha: 1)
            add(FormulaLayout.box(line.typed, size: PrintedSheet.text, style: style))
        }
        for row in rows {
            for (k, part) in broken(row, room.width).enumerated() {
                add(box(part), k == 0 ? 0 : 24)
            }
        }
        let color = hasDots && !entry.hidden ? entry.color : nil
        var pieces = boxes.enumerated().map { k, one in
            let height = one.box.height
            return Piece(
                size: CGSize(width: indent + one.indent + one.box.width, height: height),
                above: k == 0 ? 11 : 5
            ) { cg, p in
                let base = CGPoint(x: p.x + indent + one.indent, y: p.y + one.box.ascent)
                one.box.draw(cg, base)
                if k == 0, let color { PrintedSheet.dot(color, cg, p.x, baseline: base.y) }
            }
        }
        pieces += line.statistics.map { rowsOf($0, indent) } ?? []
        // An equation stays together with its solutions, if they are not very many.
        for k in pieces.indices.dropLast().reversed() {
            let next = pieces[k + 1]
            pieces[k].next = next.above + next.size.height + next.next
        }
        if let first = pieces.first, first.next > size.height / 3 {
            for k in pieces.indices { pieces[k].next = 0 }
            pieces[0].next = pieces[1].above + pieces[1].size.height
        }
        return pieces
    }

    private func box(_ formula: Formula) -> Box {
        FormulaLayout.box(formula, size: PrintedSheet.text, color: PrintedSheet.black)
    }

    /// What is too wide for the page goes on below: before a sign such as = or +, or behind a comma.
    private func broken(_ formula: Formula, _ room: CGFloat) -> [Formula] {
        guard box(formula).width > room else { return [formula] }
        var rows: [[Formula]] = [[]]
        var width: CGFloat = 0
        var together: [Formula] = []
        func put() {
            let more = box(Formula(kind: .row, parts: together)).width
            if width + more > room - (rows.count > 1 ? 24 : 0), width > 0 {
                rows.append([])
                width = 0
            }
            rows[rows.count - 1] += together
            (width, together) = (width + more, [])
        }
        for part in parts(of: formula, room) {
            let before = together.last
            let isSign = part.kind == .operatorSign && before?.kind != .operatorSign
            if before?.text == ", " || (isSign && !["[", "("].contains(before?.text)) { put() }
            together.append(part)
        }
        put()
        return rows.map { Formula(kind: .row, parts: $0) }
    }

    /// Beside each other, also those in brackets that are long themselves: mean([72, 85, …])
    private func parts(of formula: Formula, _ room: CGFloat) -> [Formula] {
        guard box(formula).width > room / 2 else { return [formula] }
        let inside = formula.parts.flatMap { parts(of: $0, room) }
        func sign(_ text: String) -> Formula { Formula(kind: .number, text: text) }
        switch formula.kind {
        case .row: return inside
        case .brackets: return [sign("[")] + inside + [sign("]")]
        case .parentheses: return [sign("(")] + inside + [sign(")")]
        default: return [formula]
        }
    }

    /// The numbers of stats(v) in two columns
    private func rowsOf(_ statistics: StatisticsInfo, _ indent: CGFloat) -> [Piece] {
        let first = Array(statistics.rows.prefix(statistics.firstCount))
        let second = Array(statistics.rows.dropFirst(statistics.firstCount))
        func draw(_ one: Statistic?, _ cg: CGContext, _ p: CGPoint, width: CGFloat) {
            guard let one else { return }
            if !one.sign.isEmpty {
                FormulaLayout.statisticSign(one.sign, size: 12, color: PrintedSheet.black)
                    .draw(cg, p)
            }
            let label = TextLine(one.label, PrintedSheet.font(11))
            label.draw(
                cg, at: CGPoint(x: p.x + (one.sign.isEmpty ? 0 : 24), y: p.y), PrintedSheet.gray)
            let number = TextLine(one.text, PrintedSheet.font(11))
            number.draw(cg, at: CGPoint(x: p.x + width - number.width, y: p.y), PrintedSheet.black)
        }
        return (0..<max(first.count, second.count)).map { k in
            Piece(size: CGSize(width: indent + 345, height: 16), above: k == 0 ? 5 : 0) { cg, p in
                draw(first[safe: k], cg, CGPoint(x: p.x + indent, y: p.y + 11), width: 185)
                // Less wide, as it has no signs
                draw(second[safe: k], cg, CGPoint(x: p.x + indent + 225, y: p.y + 11), width: 120)
            }
        }
    }

    // MARK: The graph

    /// Smaller than on other pages if it then still fits under the lines
    private func graph(_ page: GraphPage) -> Piece {
        let above: CGFloat = 20
        var page = page
        page.largest.width = min(size.width, page.largest.width)
        if (0.6..<1).contains((rest - above) / page.size.height) {
            page.largest.height = floor(rest - above)
        }
        let (size, renderer) = (page.size, ImageRenderer(content: page))
        return Piece(size: size, above: above) { cg, p in
            cg.clip(to: CGRect(origin: p, size: size))  // curves go on beyond the graph
            cg.translateBy(x: p.x, y: p.y + size.height)
            cg.scaleBy(x: 1, y: -1)  // SwiftUI draws with y upward here
            renderer.render { _, draw in draw(cg) }
        }
    }

    // MARK: A file

    init(_ model: SheetModel, paper: CGSize) {
        let margins = 2 * PrintedPages.margin
        self.init(
            model, size: CGSize(width: paper.width - margins, height: paper.height - margins))
    }

    /// With white margins
    func pdf() -> Data {
        let margin = PrintedPages.margin
        let data = NSMutableData()
        var box = CGRect(origin: .zero, size: size).insetBy(dx: -margin, dy: -margin)
        box.origin = .zero
        let name = [kCGPDFContextTitle: title] as CFDictionary
        guard let consumer = CGDataConsumer(data: data),
            let cg = CGContext(consumer: consumer, mediaBox: &box, name)
        else { return Data() }
        for n in pages.indices {
            cg.beginPDFPage(nil)
            cg.translateBy(x: margin, y: box.height - margin)
            cg.scaleBy(x: 1, y: -1)
            draw(n, cg)
            cg.endPDFPage()
        }
        cg.closePDF()
        return data as Data
    }
}

/// A table with lines around its cells. Its numbers are below each other by their decimal points.
@MainActor
private struct PrintedTable {
    private struct Column {
        var heading: Box
        var note: TextLine  // behind the heading, in gray: "(m/s)"
        var dot: Int?  // the color of its points on the graph
        var cells: [(kind: CellInfo.Kind, text: TextLine, before: CGFloat)]
        var isWords: Bool
        var width: CGFloat = 0
        var point: CGFloat = 0  // where the decimal points are
        var headWidth: CGFloat {
            heading.width + (note.width > 0 ? note.width + 4 : 0) + (dot == nil ? 0 : 11)
        }
    }
    private var columns: [Column]
    private let rows: Int
    private let hasHeading: Bool

    private static let height: CGFloat = 18
    private var headHeight: CGFloat {
        max(PrintedTable.height + 2, (columns.map(\.heading.height).max() ?? 0) + 6)
    }

    init(_ table: TableState, of model: SheetModel, hasDots: Bool) {
        let (sheet, place, info) = (model.sheet, table.place, table.info)
        let dots = model.columnDots(table)
        let font = PrintedSheet.font(11)
        rows = info.rows
        hasHeading = info.columns.indices.contains { !sheet.shownHeading(place, $0).isEmpty }
        columns = info.columns.enumerated().map { [rows] c, one in
            let dot = dots[safe: c].flatMap { $0 }
            return Column(
                heading: FormulaLayout.box(one.formula, size: 12, color: PrintedSheet.black),
                note: TextLine(one.note, font, atMost: 130),
                dot: hasDots && dot?.shown == true ? dot?.color : nil,
                cells: (0..<rows).map { r in
                    let cell = sheet.cell(place, c, r)
                    let text = TextLine(cell.text, font, atMost: 300)
                    return (cell.kind, text, text.offset(before: cell.behind))
                }, isWords: one.kind == .words)
        }
        for c in columns.indices {
            let numbers = columns[c].cells.filter { $0.kind == .number }
            let others = columns[c].cells.filter { $0.kind != .number }
            let before = numbers.map(\.before).max() ?? 0
            let behind = numbers.map { $0.text.width - $0.before }.max() ?? 0
            let widest = max(
                before + behind, others.map(\.text.width).max() ?? 0, columns[c].headWidth)
            columns[c].width = max(44, ceil(widest + 18))
            columns[c].point = (columns[c].width - before - behind) / 2 + before
        }
    }

    /// Each row with its lines, which the next one draws again. A wide table is made smaller.
    func pieces(_ indent: CGFloat, room: CGFloat) -> [PrintedSheet.Piece] {
        let width = columns.map(\.width).reduce(0, +)
        let scale = min(1, room / max(width, 1))
        func piece(
            _ height: CGFloat, _ draw: @escaping (CGContext, Column, CGPoint) -> Void
        ) -> PrintedSheet.Piece {
            let size = CGSize(width: indent + width * scale, height: height * scale)
            return PrintedSheet.Piece(size: size) { cg, p in
                cg.translateBy(x: p.x + indent, y: p.y)
                cg.scaleBy(x: scale, y: scale)
                var x: CGFloat = 0
                for column in columns {
                    cg.setStrokeColor(PrintedSheet.gray)
                    cg.setLineWidth(0.5)
                    cg.stroke(CGRect(x: x, y: 0, width: column.width, height: height))
                    draw(cg, column, CGPoint(x: x, y: 0))
                    x += column.width
                }
            }
        }
        let headHeight = headHeight
        let heading = piece(headHeight) { cg, column, p in
            let box = column.heading
            // Fractions are around the middle; letters are on one line in all headings.
            let isTall = box.ascent > 12 * 1.1
            let base = headHeight / 2 + (isTall ? (box.ascent - box.descent) / 2 : 3.5)
            var x = p.x + (column.width - column.headWidth) / 2
            if let dot = column.dot {
                PrintedSheet.dot(dot, cg, x, baseline: headHeight / 2 + 3.5)
                x += 11
            }
            box.draw(cg, CGPoint(x: x, y: base))
            column.note.draw(cg, at: CGPoint(x: x + box.width + 4, y: base), PrintedSheet.gray)
        }
        let top = hasHeading ? [heading] : []
        var pieces =
            top
            + (0..<rows).map { r in
                var row = piece(PrintedTable.height) { cg, column, p in
                    let cell = column.cells[r]
                    var x = (column.width - cell.text.width) / 2
                    if cell.kind == .number { x = column.point - cell.before }
                    if cell.kind != .number && column.isWords { x = 9 }
                    cell.text.draw(cg, at: CGPoint(x: p.x + x, y: 12.5), PrintedSheet.black)
                }
                row.heading = top
                return row
            }
        guard !pieces.isEmpty else { return [] }
        pieces[0].above = 13
        pieces[0].next = rows > 0 && hasHeading ? PrintedTable.height * scale : 0
        return pieces
    }
}

/// What macOS prints. It asks again for the pages when one chooses another paper, or turns it.
final class PrintedPages: NSView {
    static let margin: CGFloat = 54  // three quarters of an inch
    private let model: SheetModel
    private var sheet: PrintedSheet

    init(_ model: SheetModel) {
        self.model = model
        sheet = PrintedSheet(model, size: CGSize(width: 504, height: 684))  // US Letter
        super.init(frame: CGRect(origin: .zero, size: sheet.size))
    }
    required init?(coder: NSCoder) { nil }

    override var isFlipped: Bool { true }

    override func knowsPageRange(_ range: NSRangePointer) -> Bool {
        let info = NSPrintOperation.current?.printInfo ?? .shared
        let size = CGSize(
            width: info.paperSize.width - info.leftMargin - info.rightMargin,
            height: info.paperSize.height - info.topMargin - info.bottomMargin)
        if size != sheet.size { sheet = PrintedSheet(model, size: size) }
        setFrameSize(
            CGSize(width: size.width, height: size.height * CGFloat(sheet.pages.count)))
        range.pointee = NSRange(location: 1, length: sheet.pages.count)
        return true
    }

    override func rectForPage(_ page: Int) -> NSRect {
        CGRect(
            x: 0, y: CGFloat(page - 1) * sheet.size.height, width: sheet.size.width,
            height: sheet.size.height)
    }

    override func draw(_ dirtyRect: NSRect) {
        guard let cg = NSGraphicsContext.current?.cgContext else { return }
        for n in sheet.pages.indices {
            let page = rectForPage(n + 1)
            if page.insetBy(dx: 0, dy: 1).intersects(dirtyRect) {
                sheet.draw(n, cg, at: page.origin)
            }
        }
    }
}

extension SheetModel {
    /// File → Export as PDF…, on the paper that the user has
    func exportSheet() {
        openCell?.take()  // the last number may still be in its field
        askWhere("Calc Sheet", [.pdf]) { [weak self] file in
            guard let self else { return }
            try PrintedSheet(self, paper: NSPrintInfo.shared.paperSize).pdf().write(to: file)
        }
    }

    /// File → Print…
    func printSheet() {
        let operation = printing()
        if let window = NSApp.keyWindow {
            operation.runModal(for: window, delegate: nil, didRun: nil, contextInfo: nil)
        } else {
            operation.run()
        }
    }

    func printing(_ info: NSPrintInfo = .shared) -> NSPrintOperation {
        openCell?.take()
        let info = info.copy() as! NSPrintInfo
        for side in [\NSPrintInfo.leftMargin, \.rightMargin, \.topMargin, \.bottomMargin] {
            info[keyPath: side] = PrintedPages.margin
        }
        (info.isHorizontallyCentered, info.isVerticallyCentered) = (false, false)
        let operation = NSPrintOperation(view: PrintedPages(self), printInfo: info)
        operation.jobTitle = title.isEmpty ? "Calc Sheet" : title  // also the name of a PDF
        operation.printPanel.options = [
            .showsCopies, .showsPageRange, .showsPaperSize, .showsOrientation, .showsPreview,
        ]
        return operation
    }
}
