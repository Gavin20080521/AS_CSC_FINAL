// What a line gives to homework in another program (docs/07-mac-app.md, section 3, step 24): its
// result as text, also rounded, or all of it as a picture, as an equation for Word, and as LaTeX.
// What these are is decided in C++ (copied.cpp and markup.cpp); here are the menu with them, and
// the clipboard.
import AppKit
import CalcSheetC
import SwiftUI
import UniformTypeIdentifiers

/// What one line gives to other programs.
struct LineCopies {
    /// A result as text, and the same with 0 to 4 decimals, if it has decimals.
    struct Text {
        var text: String
        var rounded: [String] = []
        var table: CopiedTable?  // all numbers of stats(v), with what they are

        /// In a menu. A list can have a thousand numbers.
        @MainActor var title: String {
            table == nil ? "Copy \(SheetModel.short(text))" : "Copy All Numbers"
        }
    }
    var texts: [Text]  // the first is what ⌘C gives
    var whole: WholeLine?
}

/// A line as it is seen, with its result.
struct WholeLine {
    var formula: Formula
    var latex: String
    var mathML: String  // Word turns it into an equation

    /// The ways to copy it, as the menus have them
    @MainActor static let ways: [(title: String, copy: (WholeLine, SheetModel) -> Void)] = [
        ("Copy as Picture", { line, model in model.copy(Picture(of: line.formula)) }),
        ("Copy as Word Equation", { line, model in model.copy(line.mathML) }),
        ("Copy as LaTeX", { line, model in model.copy(line.latex) }),
    ]
}

extension Sheet {
    /// The result of line `line` as text, or that of one of its rows: first the number that is seen
    /// last (calc_sheet_copied_texts).
    func copiedTexts(_ line: Int, row: Int? = nil) -> [String] {
        guard lines.indices.contains(line) else { return [] }
        var count = 0
        let texts = calc_sheet_copied_texts(pointer, line, row ?? Int(bitPattern: UInt.max), &count)
        return Sheet.strings(texts, count)
    }

    /// The text with its decimals rounded to 0, 1, 2, 3 and 4 places (calc_sheet_rounded_texts).
    func rounded(_ text: String) -> [String] {
        var count = 0
        let texts = calc_sheet_rounded_texts(pointer, text, &count)
        return Sheet.strings(texts, count)
    }

    /// Nil for a line that is not finished (calc_sheet_whole_line).
    func wholeLine(_ line: Int) -> WholeLine? {
        guard lines.indices.contains(line) else { return nil }
        let whole = calc_sheet_whole_line(pointer, line)
        return whole.formula.map {
            WholeLine(
                formula: Sheet.formula($0), latex: String(cString: whole.latex),
                mathML: String(cString: whole.mathml))
        }
    }

    /// The cells of one column with that many decimals, or fewer if none has as many
    /// (calc_sheet_rounded_cells).
    func rounded(cells: [String], _ places: Int) -> [String] {
        let all = String(
            cString: calc_sheet_rounded_cells(pointer, cells.joined(separator: "\n"), places))
        let rounded = all.split(separator: "\n", omittingEmptySubsequences: false).map(String.init)
        return rounded.count == cells.count ? rounded : cells
    }

    /// The heading of a column for a table in a text: "t (s)", "P(X ≤ x)".
    func shownHeading(_ table: Int, _ column: Int) -> String {
        guard tables.indices.contains(table), tables[table].columns.indices.contains(column)
        else { return "" }
        return String(cString: calc_sheet_shown_heading(pointer, table, column))
    }

    private static func strings(_ texts: UnsafePointer<UnsafePointer<CChar>?>?, _ count: Int)
        -> [String]
    {
        guard let texts else { return [] }
        return (0..<count).map { String(cString: texts[$0]!) }
    }
}

extension SheetModel {
    /// What line `id` gives to other programs, or one row of its results: nil if it is empty. A
    /// line without a result gives itself.
    func copies(of id: Int, row: Int? = nil) -> LineCopies? {
        guard let i = index(of: id), i < lines.count, entries[i].table == nil,
            !entries[i].isBlank
        else { return nil }
        let line = lines[i]
        var texts = sheet.copiedTexts(i, row: row).map {
            LineCopies.Text(text: $0, rounded: sheet.rounded($0))
        }
        if row == nil {
            if let statistics = line.statistics {
                let table = CopiedTable(
                    rows: statistics.rows.map {
                        [$0.label.isEmpty ? $0.sign : $0.label, $0.copy]
                    })
                texts = [LineCopies.Text(text: table.text, table: table)]
            }
            if texts.isEmpty {
                let typed = entries[i].text.trimmingCharacters(in: .whitespaces)
                texts = [LineCopies.Text(text: typed)]
            }
            // 5 (cos 53.13° + i sin 53.13°), in gray below 3 + 4i
            texts +=
                line.polar?.copies.map {
                    LineCopies.Text(text: $0, rounded: sheet.rounded($0))
                } ?? []
        }
        return LineCopies(texts: texts, whole: sheet.wholeLine(i))
    }

    /// The line that ⌘C copies when the cursor is in line `id`: from an empty line, the one above
    /// it, which was most likely just typed. Nil if there is a table, or nothing.
    func copiedLine(at id: Int) -> Int? {
        index(of: id).flatMap { i in entries[...i].last { !$0.isBlank } }
            .flatMap { $0.table == nil ? $0.id : nil }
    }

    /// ⌘C while nothing is selected: the result, or the line if it has none.
    func copyLine(_ id: Int) {
        guard let first = copies(of: id)?.texts.first else { return }
        copy(first)
        showCopied(id)
    }

    /// The menu of the ⧉ at the end of a line, and of a right click on it or on its result.
    func copyMenu(of id: Int, row: Int? = nil) -> NSMenu {
        let menu = NSMenu()
        for item in copyItems(of: id, row: row) { menu.addItem(item) }
        return menu
    }

    func copyItems(of id: Int, row: Int? = nil) -> [NSMenuItem] {
        guard let copies = copies(of: id, row: row) else { return [] }
        func item(_ title: String, _ put: @escaping @MainActor (SheetModel) -> Void) -> ActionItem {
            ActionItem(title) { [weak self] in
                guard let self else { return }
                put(self)
                showCopied(id)
            }
        }
        var items: [NSMenuItem] = copies.texts.map { copied in
            item(copied.title) { $0.copy(copied) }
        }
        if row == nil { items.first?.keyEquivalent = "c" }
        let rounded = copies.texts.map(\.rounded).filter { !$0.isEmpty }
        if !rounded.isEmpty {
            let submenu = NSMenu()
            for (k, texts) in rounded.enumerated() {
                if k > 0 { submenu.addItem(.separator()) }
                for text in texts {
                    submenu.addItem(item(SheetModel.short(text)) { $0.copy(text) })
                }
            }
            let title = NSMenuItem(title: "Copy Rounded", action: nil, keyEquivalent: "")
            title.submenu = submenu
            items.append(title)
        }
        guard let whole = copies.whole else { return items }
        items.append(.separator())
        return items + WholeLine.ways.map { way in item(way.title) { way.copy(whole, $0) } }
    }

    func copy(_ text: LineCopies.Text) {
        if let table = text.table { copy(table) } else { copy(text.text) }
    }

    static func short(_ text: String) -> String {
        text.count > 48 ? "\(text.prefix(40))…" : text
    }

    /// Text on the clipboard: "3√2" or "4.242640687".
    func copy(_ text: String) {
        LineView.pasteboard.clearContents()
        LineView.pasteboard.setString(text, forType: .string)
    }

    func copy(_ picture: Picture) {
        LineView.pasteboard.clearContents()
        LineView.pasteboard.writeObjects([picture.item])
    }
}

/// A picture for paper, in two forms at the same time: a PDF, which stays sharp in every size, and
/// dots for programs that take no PDF, such as Google Docs.
@MainActor
struct Picture {
    private(set) var pdf = Data()
    private(set) var png = Data()
    private(set) var size = CGSize.zero  // in points

    /// What `content` shows. `scale` is how many dots a point has in the PNG.
    init(_ content: some View, scale: CGFloat) {
        let renderer = ImageRenderer(content: content)
        renderer.render { size, draw in
            let data = NSMutableData()
            var page = CGRect(origin: .zero, size: size)
            guard let consumer = CGDataConsumer(data: data),
                let pdf = CGContext(consumer: consumer, mediaBox: &page, nil)
            else { return }
            pdf.beginPDFPage(nil)
            draw(pdf)
            pdf.endPDFPage()
            pdf.closePDF()
            (self.size, self.pdf) = (size, data as Data)
        }
        renderer.scale = scale
        guard let image = renderer.cgImage else { return }
        let dots = NSBitmapImageRep(cgImage: image)
        dots.size = size  // so that it is as large as the PDF
        png = dots.representation(using: .png, properties: [:]) ?? Data()
    }

    /// A formula in black, with letters like those of a text of 12 points.
    init(of formula: Formula) {
        let black = CGColor(gray: 0, alpha: 1)
        let box = FormulaLayout.box(formula, size: 12, color: black)
        // Google Docs shows 2 dots for a point 1.5 times as large, and sharp enough to read.
        self.init(BoxView(box: box), scale: 2)
    }

    var item: NSPasteboardItem {
        let item = NSPasteboardItem()
        item.setData(pdf, forType: .pdf)
        item.setData(png, forType: .png)
        return item
    }
}

// MARK: Tables

/// Cells of a table for other programs: Word, Pages and Google Docs make a table of them, and a
/// spreadsheet cells.
struct CopiedTable {
    var typedHeadings: [String]?  // for programs that take only text, such as Calc
    var headings: [String]?  // as they are seen: "P(X ≤ x)"
    var rows: [[String]]

    var text: String {
        let all = (typedHeadings.map { [$0] } ?? []) + rows
        return all.map { $0.joined(separator: "\t") }.joined(separator: "\n")
    }

    private static let cellStyle =
        "border:0.5pt solid black;padding:2pt 8pt;text-align:center;font-weight:normal"

    var html: String {
        func row(_ cells: [String], _ tag: String) -> String {
            let all = cells.map { cell in
                let text = cell.replacingOccurrences(of: "&", with: "&amp;")
                    .replacingOccurrences(of: "<", with: "&lt;")
                    .replacingOccurrences(of: ">", with: "&gt;")
                return "<\(tag) style=\"\(CopiedTable.cellStyle)\">\(text)</\(tag)>"
            }
            return "<tr>\(all.joined())</tr>"
        }
        let all = (headings.map { [row($0, "th")] } ?? []) + rows.map { row($0, "td") }
        return "<meta charset=\"utf-8\"><table style=\"border-collapse:collapse\">"
            + all.joined() + "</table>"
    }

    /// For programs that read this and no HTML, such as TextEdit.
    var rtf: Data? {
        let table = NSTextTable()
        let lines = (headings.map { [$0] } ?? []) + rows
        table.numberOfColumns = lines.first?.count ?? 0
        table.collapsesBorders = true
        let all = NSMutableAttributedString()
        for (r, line) in lines.enumerated() {
            for (c, cell) in line.enumerated() {
                let block = NSTextTableBlock(
                    table: table, startingRow: r, rowSpan: 1, startingColumn: c, columnSpan: 1)
                block.setWidth(0.5, type: .absoluteValueType, for: .border)
                block.setWidth(3, type: .absoluteValueType, for: .padding)
                block.setBorderColor(.black)
                let style = NSMutableParagraphStyle()
                style.textBlocks = [block]
                style.alignment = .center
                all.append(
                    NSAttributedString(
                        string: cell + "\n",
                        attributes: [.paragraphStyle: style, .font: NSFont.systemFont(ofSize: 12)]))
            }
        }
        return all.rtf(from: NSRange(location: 0, length: all.length), documentAttributes: [:])
    }

    var item: NSPasteboardItem {
        let item = NSPasteboardItem()
        item.setString(text, forType: .string)
        guard rows.count + (headings == nil ? 0 : 1) > 1 || (rows.first?.count ?? 0) > 1 else {
            return item  // one number is not a table
        }
        item.setString(html, forType: .html)
        if let rtf { item.setData(rtf, forType: .rtf) }
        return item
    }
}

extension SheetModel {
    func copy(_ table: CopiedTable) {
        LineView.pasteboard.clearContents()
        LineView.pasteboard.writeObjects([table.item])
    }

    /// ⌘C in a table: the chosen cells, with their headings if these are chosen too.
    func copyCells() {
        guard let cells = chosenCells, let copied = copied(cells) else { return }
        copy(copied)
        showCopied(cells.table)
    }

    /// All of a table, as it is or rounded
    func copyTable(_ id: Int, places: Int? = nil) {
        guard let cells = allCells(of: id), let all = copied(cells) else { return }
        copy(places.map { rounded(all, $0) } ?? all)
        showCopied(id)
    }

    static func decimals(_ places: Int) -> String {
        places == 1 ? "1 Decimal" : "\(places) Decimals"
    }

    /// The menu of the ⧉ beside a table: all of it, as it is or rounded.
    func copyTableMenu(of id: Int) -> NSMenu {
        let menu = NSMenu()
        guard let cells = allCells(of: id), let all = copied(cells) else { return menu }
        func item(_ title: String, _ table: CopiedTable) -> ActionItem {
            ActionItem(title) { [weak self] in
                self?.copy(table)
                self?.showCopied(id)
            }
        }
        menu.addItem(item("Copy Table", all))
        let submenu = NSMenu()
        var last: [[String]]?
        for places in 0...4 {
            let table = rounded(all, places)
            if table.rows == last { break }  // no number has that many
            last = table.rows
            submenu.addItem(item(SheetModel.decimals(places), table))
        }
        if submenu.numberOfItems > 1 {
            let title = NSMenuItem(title: "Copy Rounded", action: nil, keyEquivalent: "")
            title.submenu = submenu
            menu.addItem(title)
        }
        return menu
    }

    private func rounded(_ table: CopiedTable, _ places: Int) -> CopiedTable {
        var rounded = table
        for c in 0..<(table.rows.first?.count ?? 0) {
            let column = sheet.rounded(cells: table.rows.map { $0[c] }, places)
            for r in rounded.rows.indices { rounded.rows[r][c] = column[r] }
        }
        return rounded
    }
}

// MARK: The ⧉ of a line

/// The signs at the right end of the line with the cursor, and of the line under the pointer: ⧉
/// with its menu, and × to delete the line. For a second after a copy "Copied" is in their place.
struct RowEnd: View {
    let copied: Bool
    let theme: Theme
    var copyHelp = "Copy the result, or the whole line"
    var deleteHelp = "Delete this line"
    var canCopy = true  // not an empty line
    let menu: () -> NSMenu
    let delete: () -> Void
    static let width: CGFloat = 48

    var body: some View {
        Group {
            if copied {
                Text("Copied").font(.system(size: 11.5, weight: .medium)).foregroundStyle(theme.ink)
                    .fixedSize()
            } else {
                HStack(spacing: 0) {
                    if canCopy {
                        MenuButton(theme: theme, menu: menu) {
                            Image(systemName: "square.on.square").font(.system(size: 12))
                        }
                        .help(copyHelp)
                        .accessibilityLabel("Copy")
                    }
                    Button(action: delete) {
                        Image(systemName: "xmark")
                            .font(.system(size: 10, weight: .semibold))
                            .foregroundStyle(theme.quiet)
                            .frame(width: 20, height: 24).contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .help(deleteHelp)
                    .accessibilityLabel("Delete")
                }
                .frame(maxWidth: .infinity, alignment: .trailing)
                .padding(.trailing, 3)
            }
        }
    }
}

/// A button that opens a menu, which is made only then.
struct MenuButton<Label: View>: View {
    let theme: Theme
    let menu: () -> NSMenu
    @ViewBuilder let label: () -> Label
    @LocalState private var hovering = false
    @LocalState private var place = MenuPlace.Place()

    var body: some View {
        Button {
            place.open(menu())
        } label: {
            label()
                .foregroundStyle(hovering ? theme.ink : theme.quiet)
                .frame(width: 25, height: 24)
                .background(
                    hovering ? theme.minorGrid : .clear, in: RoundedRectangle(cornerRadius: 6)
                )
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .background(MenuPlace(place: place))
        .onHover { hovering = $0 }
    }
}

/// Behind a button: where its menu opens.
struct MenuPlace: NSViewRepresentable {
    /// Opens a menu at a point of a view, and waits until it is closed. The self-test only looks at
    /// the menu.
    @MainActor static var show: (NSMenu, NSPoint, NSView) -> Void = { menu, point, view in
        menu.popUp(positioning: nil, at: point, in: view)
    }

    @MainActor
    final class Place {
        weak var view: NSView?

        /// Under the button, from its left edge.
        func open(_ menu: NSMenu) {
            guard let view, menu.numberOfItems > 0 else { return }
            let under = NSPoint(x: 0, y: view.isFlipped ? view.bounds.maxY + 5 : -5)
            MenuPlace.show(menu, under, view)
        }
    }
    let place: Place

    func makeNSView(context: Context) -> NSView {
        let view = NSView()
        place.view = view
        return view
    }
    func updateNSView(_ view: NSView, context: Context) { place.view = view }
}

/// Over a view: the menu of a right click, which is made only when it opens. Everything else goes
/// to what is behind.
struct RightClick: NSViewRepresentable {
    let make: () -> NSMenu

    final class Catcher: NSView {
        var make: (() -> NSMenu)?

        override func hitTest(_ point: NSPoint) -> NSView? {
            guard let event = NSApp.currentEvent else { return nil }
            let isRight =
                event.type == .rightMouseDown
                || (event.type == .leftMouseDown && event.modifierFlags.contains(.control))
            return isRight ? super.hitTest(point) : nil
        }

        override func menu(for event: NSEvent) -> NSMenu? { make?() }
    }

    func makeNSView(context: Context) -> Catcher {
        let view = Catcher()
        view.make = make
        return view
    }
    func updateNSView(_ view: Catcher, context: Context) { view.make = make }
}

// MARK: The graph

/// The graph for a page of homework: the same part of the plane as on the screen, on white paper.
struct GraphPage: View {
    let model: SheetModel
    /// As wide as the text of a page, or as high as a third of it: 6 × 4 inches.
    static let largest = CGSize(width: 432, height: 288)
    var largest = GraphPage.largest

    var size: CGSize {
        let screen = model.graphSize
        let scale = min(largest.width / screen.width, largest.height / screen.height)
        return CGSize(
            width: (screen.width * scale).rounded(), height: (screen.height * scale).rounded())
    }

    private var theme: Theme { Theme(dark: false, printed: true) }
    private var painter: GraphPainter {
        let size = size
        var plane = model.viewport.plane
        plane.scaleX *= size.width / model.graphSize.width
        plane.scaleY *= size.height / model.graphSize.height
        return GraphPainter(model: model, plane: plane, theme: theme, size: size)
    }
    /// It shows only the axes.
    var isBlank: Bool { painter.isBlank }

    var body: some View {
        let (size, theme, painter) = (size, theme, painter)
        return Canvas { context, _ in painter.paint(context) }
            .frame(width: size.width, height: size.height)
            .background(theme.paper)
            .border(theme.majorGrid, width: 0.75)
    }
}

extension SheetModel {
    var graphPicture: Picture { Picture(GraphPage(model: self), scale: 4) }

    func copyGraph() {
        copy(graphPicture)
        showCopied(SheetModel.graphID)
    }

    /// A right click on the graph
    func graphMenu() -> NSMenu {
        let menu = NSMenu()
        let copy = ActionItem("Copy Graph") { [weak self] in self?.copyGraph() }
        copy.keyEquivalent = "c"
        copy.keyEquivalentModifierMask = [.command, .shift]
        menu.addItem(copy)
        menu.addItem(ActionItem("Export Graph…") { [weak self] in self?.exportGraph() })
        menu.addItem(.separator())
        menu.addItem(ActionItem("Name the Axes…") { [weak self] in self?.openName(of: .x) })
        return menu
    }

    /// File → Export Graph…: asks where, and whether as PDF or PNG.
    func exportGraph() {
        askWhere("Graph", [.pdf, .png]) { [weak self] in try self?.saveGraph(to: $0) }
    }

    /// A file with the name of the sheet, or `name` if it has none
    func askWhere(_ name: String, _ types: [UTType], _ write: @escaping (URL) throws -> Void) {
        let panel = NSSavePanel()
        panel.nameFieldStringValue = title.isEmpty ? name : Sheets.fileName(title)
        panel.allowedContentTypes = types
        if #available(macOS 15, *) { panel.showsContentTypes = types.count > 1 }
        let save = { [weak panel] (answer: NSApplication.ModalResponse) in
            guard answer == .OK, let file = panel?.url else { return }
            do {
                try write(file)
            } catch {
                NSAlert(error: error).runModal()
            }
        }
        if let window = NSApp.keyWindow {
            panel.beginSheetModal(for: window, completionHandler: save)
        } else {
            save(panel.runModal())
        }
    }

    func saveGraph(to file: URL) throws {
        let picture = graphPicture
        let isPNG = file.pathExtension.lowercased() == "png"
        try (isPNG ? picture.png : picture.pdf).write(to: file)
    }
}
