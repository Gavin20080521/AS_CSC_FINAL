// All sheets (docs/07-mac-app.md, section 3, step 24): which one is in the window, and what the list
// of them does. Each sheet is a file: the first one is still Sheet.json, as before there were
// several, and the others are in the folder Sheets beside it. Whatever sheet is there is in the
// list, such as one that the Finder takes out of the Trash again. How the list looks is in
// SheetListView.swift.
import AppKit
import SwiftUI

@MainActor
final class Sheets: ObservableObject {
    /// The sheet in the window
    @Published private(set) var current: SheetModel { didSet { shown += 1 } }
    /// Counts the sheets that came into the window: each has views of its own.
    private(set) var shown = 0
    /// The list of all sheets, while it is open
    @Published private(set) var list: SheetList?
    /// The sheets that were in the window since Calc started, with all that can be undone in them
    private(set) var opened: [SheetModel]
    let keypad: Keypad

    /// Their window is open. Closing it does not end Calc.
    @Published private(set) var hasWindow = false

    private let folder: URL?  // nil for a picture of the window: nothing is saved then
    let remembered: Remembered
    /// Puts a file into the Trash and says where it is there. The self-test has a Trash of its own.
    var trash: (URL) throws -> URL = { file in
        var place: NSURL?
        try FileManager.default.trashItem(at: file, resultingItemURL: &place)
        return place as URL? ?? file
    }
    var tell: (Error) -> Void = { NSAlert(error: $0).runModal() }

    /// The sheets in `folder`. The one in the window is that of the last time.
    convenience init(folder: URL) {
        let remembered = Remembered(in: folder)
        let state = remembered.state
        let keypad = Keypad()
        keypad.isOpen = state.keypad ?? Sheets.hadKeypad(folder)
        let names = Sheets.names(in: folder)
        let name = names.first { $0 == state.sheet } ?? names.first ?? Storage.first
        self.init(
            Sheets.model(in: folder, name: name, keypad: keypad), in: folder, remembered: remembered
        )
    }

    /// This sheet, and those that come later.
    init(_ model: SheetModel, in folder: URL? = nil, remembered: Remembered? = nil) {
        self.folder = folder
        self.remembered = remembered ?? Remembered(in: folder)
        keypad = model.keypad
        current = model
        opened = [model]
        keypad.opened = { [weak self] in self?.saveState() }
        saveState()
    }

    /// Before step 24, the file of the sheet said whether the keypad was open.
    private static func hadKeypad(_ folder: URL) -> Bool {
        let data = try? Data(contentsOf: Storage(folder: folder).file)
        return data.flatMap(SavedSheet.init(from:))?.keypad ?? false
    }

    /// Calc starts like this again.
    private func saveState() {
        var state = remembered.state
        (state.sheet, state.keypad) = (current.storage?.name, keypad.isOpen)
        if state != remembered.state { remembered.state = state }
    }

    // MARK: Files

    private static let subfolder = "Sheets/"

    /// The files of all sheets: the one that was changed last comes first.
    private static func names(in folder: URL) -> [String] {
        let others = try? FileManager.default.contentsOfDirectory(
            atPath: folder.appendingPathComponent(subfolder).path)
        let names = (others ?? []).filter { $0.hasSuffix(".json") && !$0.hasPrefix(".") }
        let dated = ([Storage.first] + names.map { subfolder + $0 }).compactMap { name in
            Storage(folder: folder, name: name).changed.map { (date: $0, name: name) }
        }
        return dated.sorted { ($0.date, $0.name) > ($1.date, $1.name) }.map(\.name)
    }

    /// The first sheet has something on it at first, and the others nothing.
    private static func model(in folder: URL, name: String, keypad: Keypad) -> SheetModel {
        let storage = Storage(folder: folder, name: name).starting()
        if name == Storage.first { return SheetModel(storage: storage, keypad: keypad) }
        return SheetModel(
            storage: storage, saved: storage.load() ?? SavedSheet(lines: []), keypad: keypad)
    }

    /// The file `name`.json, or `name` 2.json if there is one already.
    private static func free(_ name: String, in folder: URL, besides taken: [String] = [])
        -> Storage
    {
        var storage = Storage(folder: folder, name: "\(subfolder)\(name).json")
        var n = 1
        while storage.exists || taken.contains(storage.name) {
            n += 1
            storage = Storage(folder: folder, name: "\(subfolder)\(name) \(n).json")
        }
        return storage
    }

    func storage(_ name: String) -> Storage? { folder.map { Storage(folder: $0, name: name) } }

    /// The sheet in a file, if it was in the window already.
    private func model(of name: String) -> SheetModel? {
        opened.first { $0.storage?.name == name }
    }

    private func contents(of name: String) -> SavedSheet? {
        model(of: name)?.saved
            ?? storage(name).flatMap { try? Data(contentsOf: $0.file) }
            .flatMap(SavedSheet.init(from:))
    }

    // MARK: In the window

    func windowOpened() {
        hasWindow = true
        if current.cursor == nil { current.comeBack() }  // it was closed before
    }

    func windowClosed() {
        closeList()
        current.leave()
        hasWindow = false
    }

    /// Brings a sheet into the window. What was there stays in memory, unless nothing is on it.
    func show(_ model: SheetModel) {
        let old = current
        if model !== old {
            if old.leave() && old.isBlank { remove(old) }
            if !opened.contains(where: { $0 === model }) { opened.append(model) }
            model.graphSize = old.graphSize
            current = model
            saveState()
        }
        model.comeBack()
    }

    private func show(_ name: String) {
        if let model = model(of: name) { return show(model) }
        guard let folder else { return }
        // The sheet in the window was drawn, so Calc did not end because of it.
        current.storage?.opened()
        show(Sheets.model(in: folder, name: name, keypad: keypad))
    }

    /// Nothing is on it: its file goes, too.
    private func remove(_ model: SheetModel) {
        if let file = model.storage?.file { try? FileManager.default.removeItem(at: file) }
        model.storage = nil
        opened.removeAll { $0 === model }
    }

    /// A sheet with a file of its own, which has the name of this moment.
    private func make(_ saved: SavedSheet) -> SheetModel {
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        formatter.dateFormat = "yyyy-MM-dd HH.mm.ss"
        let storage = folder.map {
            Sheets.free(
                formatter.string(from: Date()), in: $0, besides: opened.compactMap(\.storage?.name))
        }
        return SheetModel(storage: storage, saved: saved, keypad: keypad)
    }

    /// ⌘N. A sheet without anything on it is as good as a new one.
    func newSheet() {
        closeList()
        if current.isBlank { return current.comeBack() }
        show(make(SavedSheet(lines: [], degrees: current.degrees)))
    }

    /// A new sheet with these lines. Returns whether it is saved.
    @discardableResult
    func open(_ saved: SavedSheet) -> Bool {
        closeList()
        let model = make(saved)
        let isSaved = model.saveNow()
        show(model)
        return isSaved
    }

    /// A copy of a sheet in the list, or of the one in the window, to change something in it.
    func duplicate(_ i: Int? = nil) {
        takeTitle()
        let row = i.flatMap { list?.rows[safe: $0] }
        guard var copy = row == nil ? current.saved : row?.file.flatMap(contents(of:)) else {
            return NSSound.beep()
        }
        copy.name = copy.name.map(freeTitle(like:))
        open(copy)
    }

    /// "Lab copy" for a copy of "Lab", and "Lab copy 2" for the next one
    private func freeTitle(like title: String) -> String {
        let end = title.range(of: " copy( [0-9]+)?$", options: .regularExpression)
        let name = title[..<(end?.lowerBound ?? title.endIndex)] + " copy"
        let taken = Set(rows().map(\.title))
        return ([""] + (2...taken.count + 2).map { " \($0)" }).map { name + $0 }
            .first { !taken.contains($0) } ?? title
    }

    // MARK: The list

    /// The button with the name of the sheet
    func toggleList() { list == nil ? openList() : closeList() }

    func openList() {
        guard list == nil else { return }
        current.openCell?.take()
        current.stopPlaying()
        current.closeLists()
        current.saveNow()
        var list = SheetList(rows: rows())
        list.selection = list.rows.firstIndex(where: isCurrent)
        self.list = list
    }

    /// What was deleted in it stays in the Trash.
    func closeList() {
        takeTitle()
        if list != nil { list = nil }
    }

    private func rows() -> [SheetList.Row] {
        let names = folder.map(Sheets.names) ?? []
        // A new sheet has no file yet.
        let others = opened.filter { model in !names.contains { $0 == model.storage?.name } }
        return others.map { SheetList.Row(file: $0.storage?.name, saved: $0.saved, date: nil) }
            + names.map {
                SheetList.Row(file: $0, saved: contents(of: $0), date: storage($0)?.changed)
            }
    }

    /// Whether a row of the list is the sheet in the window
    func isCurrent(_ row: SheetList.Row) -> Bool {
        row.trashed == nil && row.file == current.storage?.name
    }

    /// The pointer came to this row. When the list moves under it, that was not meant.
    func point(at i: Int) {
        let now = NSEvent.mouseLocation
        guard list != nil, list?.pointer != now else { return }
        list?.pointer = now
        if list?.selection != i { list?.selection = i }
    }

    /// A click on a row brings its sheet into the window.
    func open(_ i: Int) {
        guard let row = list?.rows[safe: i], row.canOpen else { return }
        closeList()
        if let name = row.file, !isCurrent(row) { show(name) }
    }

    /// The name of a row becomes a field. Without a row, it is the sheet in the window.
    func startRenaming(_ i: Int? = nil) {
        takeTitle()
        openList()
        guard let i = i ?? list?.rows.firstIndex(where: isCurrent) else { return }
        current.leave()  // the cursor is in the field now
        list?.selection = i
        list?.renamed = i
    }

    /// If a name is being typed, it counts.
    private func takeTitle() {
        if list?.renamed != nil { keypad.window?.makeFirstResponder(nil) }
    }

    /// What was typed there; nil after Esc.
    func rename(_ typed: String?) {
        guard let i = list?.renamed, let row = list?.rows[safe: i] else { return }
        list?.renamed = nil
        defer { current.comeBack() }
        guard let typed else { return }
        let title = typed.split(whereSeparator: \.isWhitespace).joined(separator: " ")
            .prefix(SheetList.longestTitle).description
        guard title != row.title else { return }
        let storage = row.file.flatMap(storage)
        // What is on a sheet that is not in the window has not changed.
        let date = isCurrent(row) ? nil : storage?.changed
        if let model = row.file.map(model(of:)) ?? current {
            model.rename(title)
            model.saveNow()
        } else if let storage, var saved = row.file.flatMap(contents(of:)) {
            saved.name = title.isEmpty ? nil : title
            do {
                try storage.save(saved)
            } catch {
                return tell(error)
            }
        }
        if let date { storage?.changed = date }
        list?.rows[i].title = title
    }

    /// Puts a sheet into the Trash, where its file has its name. Its row can take it back until the
    /// list is closed. Without a row, it is the sheet in the window, and the list opens to say so.
    func delete(_ i: Int? = nil) {
        takeTitle()
        openList()
        guard let folder, let i = i ?? list?.rows.firstIndex(where: isCurrent),
            let row = list?.rows[safe: i], row.trashed == nil, let name = row.file,
            let storage = storage(name)
        else { return NSSound.beep() }
        let model = model(of: name)
        let isInWindow = isCurrent(row)
        if isInWindow && current.isBlank {  // there is nothing to keep
            guard let next = neighbor(of: i) else { return closeList() }
            list?.rows.remove(at: i)
            return show(next)
        }
        if isInWindow { current.leave() }
        do {
            let title = row.title.isEmpty ? "Untitled sheet" : row.title
            let named = Sheets.free(Sheets.fileName(title), in: folder)
            try FileManager.default.createDirectory(
                at: named.file.deletingLastPathComponent(), withIntermediateDirectories: true)
            try FileManager.default.moveItem(at: storage.file, to: named.file)
            do {
                list?.rows[i].trashed = try trash(named.file)
            } catch {
                try FileManager.default.moveItem(at: named.file, to: storage.file)
                throw error
            }
        } catch {
            if isInWindow { current.comeBack() }
            return tell(error)
        }
        list?.rows[i].model = model
        list?.rows[i].wasInWindow = isInWindow
        model?.storage?.opened()
        model?.storage = nil
        opened.removeAll { $0 === model }
        guard isInWindow else { return }
        if let next = neighbor(of: i) {
            show(next)
        } else {
            show(make(SavedSheet(lines: [], degrees: current.degrees)))
        }
    }

    /// The next sheet in the list that can be opened, or else the one before.
    private func neighbor(of i: Int) -> String? {
        let rows = list?.rows ?? []
        return (Array(rows[(i + 1)...]) + rows[..<i].reversed()).first(where: \.canOpen)?.file
    }

    /// Takes a sheet out of the Trash again.
    func putBack(_ i: Int) {
        takeTitle()
        guard let row = list?.rows[safe: i], let place = row.trashed, let name = row.file,
            let storage = storage(name)
        else { return }
        do {
            try FileManager.default.moveItem(at: place, to: storage.file)
        } catch {
            return tell(error)
        }
        list?.rows[i].trashed = nil
        list?.rows[i].model = nil
        if let model = row.model {
            model.storage = storage
            opened.append(model)
        }
        if row.wasInWindow { show(name) }
    }

    /// What a file can be called: without / and :, and not too long.
    static func fileName(_ title: String) -> String {
        let title = title.replacingOccurrences(of: ": ", with: " - ")
        var name = String(title.map { "/:".contains($0) ? "-" : $0 })
        if name.hasPrefix(".") { name = "-" + name.dropFirst() }
        while name.utf8.count > 200 { name.removeLast() }
        return name
    }

    /// A key while the list is open. False if it is none for the list, which is closed then.
    func pressInList(_ key: NSEvent) -> Bool {
        guard let list, list.renamed == nil else { return false }
        if key.modifierFlags.contains(.command) {
            // ⌘Z takes the last one out of the Trash again.
            let letter = key.charactersIgnoringModifiers?.lowercased()
            if letter == "z", let i = list.rows.lastIndex(where: { $0.trashed != nil }) {
                putBack(i)
                return true
            }
            closeList()
            return letter == "o"  // which opened it
        }
        switch ListKey(key) {
        case .up: self.list?.move(-1)
        case .down: self.list?.move(1)
        case .take: list.selection.map { open($0) }
        case .close: closeList()
        case nil:
            closeList()
            return false
        }
        return true
    }

    /// The menu of the ⋯ in a row; or of a right click on the button, for the sheet in the window.
    func menu(_ i: Int? = nil) -> NSMenu {
        let menu = NSMenu()
        func add(_ title: String, _ act: @escaping @MainActor (Sheets) -> Void) {
            menu.addItem(ActionItem(title) { [weak self] in if let self { act(self) } })
        }
        let row = i.flatMap { list?.rows[safe: $0] }
        if row?.canOpen ?? true {
            add("Rename…") { $0.startRenaming(i) }
            add("Duplicate") { $0.duplicate(i) }
        } else if let file = row?.file.flatMap(storage)?.file {
            add("Show in Finder") { _ in NSWorkspace.shared.activateFileViewerSelecting([file]) }
        }
        add("Delete") { $0.delete(i) }
        return menu
    }

    // MARK: Quitting

    /// Saves all sheets on the way out. Returns those that cannot be saved and would be lost.
    func saveBeforeQuitting() -> [SheetModel] { opened.filter { !$0.saveBeforeQuitting() } }
}

/// What the open list shows. The rows stay where they are while it is open, and so do those of
/// sheets that are in the Trash now.
struct SheetList {
    static let untitled = "Untitled"  // how a sheet without a name is called
    static let longestTitle = 100

    struct Row {
        let file: String?  // within the folder
        var title: String
        let date: Date?  // when it was changed; nil for a new one
        let preview: Preview?  // nil if Calc cannot read the file
        var trashed: URL?  // where it is now
        var model: SheetModel?  // of a sheet in the Trash: what can be undone is not lost
        var wasInWindow = false

        @MainActor
        init(file: String?, saved: SavedSheet?, date: Date?) {
            self.file = file
            let fileName = file.map { ($0 as NSString).lastPathComponent }
            title = saved == nil ? fileName ?? "" : saved?.name ?? ""
            self.date = date
            preview = saved.map(Preview.init)
        }

        var canOpen: Bool { trashed == nil && preview != nil }
    }
    var rows: [Row]
    var selection: Int?
    var renamed: Int?  // the row whose name is a field
    fileprivate var pointer = NSEvent.mouseLocation

    /// An arrow leaves out the rows of sheets that cannot be opened.
    fileprivate mutating func move(_ step: Int) {
        var i = selection.map { $0 + step } ?? (step > 0 ? 0 : rows.count - 1)
        while let row = rows[safe: i], !row.canOpen { i += step }
        if rows.indices.contains(i) { selection = i }
    }

    /// The first lines of a sheet, as they are seen. They are read only when they are drawn.
    @MainActor
    final class Preview {
        private let saved: SavedSheet

        init(_ saved: SavedSheet) {
            let written = saved.lines.filter {
                $0.table != nil || !$0.text.allSatisfy(\.isWhitespace)
            }
            self.saved = SavedSheet(lines: Array(written.prefix(3)), degrees: saved.degrees)
        }

        private(set) lazy var formulas: [Formula] = {
            let tables = saved.lines.enumerated().compactMap { i, line in
                line.table?.table.map { (line: i, source: TableSource($0.withoutCells)) }
            }
            let sheet = Sheet(
                TypedSheet(
                    texts: saved.lines.map { $0.table == nil ? $0.text : "" },
                    degrees: saved.degrees ?? false, tables: tables))
            return saved.lines.indices.compactMap { i in
                guard let t = tables.firstIndex(where: { $0.line == i }) else {
                    return sheet.lines[i].formula
                        ?? Formula(kind: .text, text: saved.lines[i].text)
                }
                let names = sheet.tables[t].columns.compactMap(\.formula)
                let comma = Formula(kind: .text, text: ", ")
                return Formula(
                    kind: .row,
                    parts: [Formula(kind: .text, text: "Table ")]
                        + names.flatMap { [comma, $0] }.dropFirst())
            }
        }()
    }
}

extension TypedTable {
    /// Only the headings
    fileprivate var withoutCells: TypedTable {
        var table = self
        for c in table.columns.indices { table.columns[c].cells = [] }
        table.steps = nil
        return table
    }
}
