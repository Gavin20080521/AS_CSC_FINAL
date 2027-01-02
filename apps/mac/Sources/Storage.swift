// Where the sheet is kept between launches: Sheet.json in the app's folder in Application Support.
// The window saves a moment after each change and when the app quits; there is no Save command.
import Foundation

/// What is saved. `view` is nil until the graph is moved. A file without `degrees`, `view`,
/// `xName`, `keypad`, `hidden` or `hintClosed` still opens; a file with a newer `version` is kept
/// aside, because this app cannot know what is in it.
struct SavedSheet: Codable {
    static let currentVersion = 2

    /// A sheet without tables is as before, so that a Calc from before step 22 opens it. It does
    /// not know version 2, and keeps such a file aside instead of losing the tables.
    var version: Int
    var lines: [SavedLine]
    var degrees: Bool?
    var view: Plane?
    var xName: String?  // what the user called the axes (step 24); "" for no name
    var yName: String?
    var keypad: Bool?  // it is open

    init(
        lines: [SavedLine], degrees: Bool? = nil, view: Plane? = nil, axes: AxisNames = AxisNames(),
        keypad: Bool? = nil
    ) {
        version = lines.contains { $0.table != nil } ? SavedSheet.currentVersion : 1
        self.lines = lines
        self.degrees = degrees
        self.view = view
        (xName, yName) = (axes.x, axes.y)
        self.keypad = keypad
    }
}

struct SavedLine: Codable, Equatable {
    var text: String
    var color: Int?
    var hidden: Bool?  // the graph does not draw it
    var hintClosed: Bool?  // the user closed the line's hint about angles
    var slider: SavedSlider?
    var fitsItself: Bool?  // its fit goes by y itself, not by ln y
    var allSolutions: Bool?  // the equation also shows the solutions that are not real
    var table: SavedTable?  // then the text is empty
}

/// A table as it is typed.
struct SavedTable: Codable, Equatable {
    struct Column: Codable, Equatable {
        var heading: String
        var cells: [String]?  // nil for a column that its heading says how to calculate
        var color: Int?  // of its points on the graph
        var shown: Bool?  // whether they are there, if the user said so
        var connected: Bool?
    }
    var columns: [Column]
    var from: String?  // x from … to … step …: all three or none
    var to: String?
    var step: String?
    var showsAll: Bool?

    init(_ table: TypedTable) {
        columns = table.columns.map {
            Column(
                heading: $0.heading, cells: $0.cells.isEmpty ? nil : $0.cells, color: $0.color,
                shown: $0.shown, connected: $0.connected ? true : nil)
        }
        from = table.steps?.from
        to = table.steps?.to
        step = table.steps?.step
        showsAll = table.showsAll ? true : nil
    }

    /// Nil if there is no column.
    var table: TypedTable? {
        guard !columns.isEmpty else { return nil }
        var table = TypedTable(
            columns: columns.prefix(TypedTable.maxColumns).map {
                TypedTable.Column(
                    heading: $0.heading, cells: Array(($0.cells ?? []).prefix(TypedTable.maxRows)),
                    color: Theme.known($0.color), shown: $0.shown, connected: $0.connected ?? false)
            }, showsAll: showsAll ?? false)
        if let from, let to, let step {
            table.steps = TypedTable.Steps(from: from, to: to, step: step)
            table.columns[0].cells = []
        }
        return table
    }
}

/// The ends and the step of a slider, as they were typed: "0", "2pi", "pi/6". A Calc before step 22
/// leaves them out.
struct SavedSlider: Codable, Equatable {
    var low: String?
    var high: String?
    var typed: Bool?  // the user typed an end
    var step: String?

    init(_ settings: SliderSettings) {
        low = settings.low?.text
        high = settings.high?.text
        typed = settings.isTyped ? true : nil
        step = settings.step?.text
    }

    func settings(degrees: Bool) -> SliderSettings {
        func number(_ text: String?) -> TypedNumber? {
            text.flatMap { TypedNumber($0, degrees: degrees) }
        }
        var settings = SliderSettings(step: number(step))
        if let low = number(low), let high = number(high), low.value < high.value {
            (settings.low, settings.high, settings.isTyped) = (low, high, typed == true)
        }
        if let step = settings.step, step.value <= 0 { settings.step = nil }
        return settings
    }
}

final class Storage {
    let folder: URL
    /// Set when a file that could not be read could not be moved aside either: why not. Then
    /// nothing is saved, so that the file is never overwritten.
    private(set) var blocked: Error?
    /// Where the last sheet is, if it had to be moved aside.
    private(set) var aside: URL?

    init(folder: URL) { self.folder = folder }

    var file: URL { folder.appendingPathComponent("Sheet.json") }

    static var standardFolder: URL {
        FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("io.github.gavin20080521.calc", isDirectory: true)
    }

    /// `--data-folder FOLDER` keeps the sheet somewhere else, as the self-test does.
    static func folder(for arguments: [String]) -> URL {
        if let i = arguments.firstIndex(of: "--data-folder"), i + 1 < arguments.count {
            return URL(fileURLWithPath: arguments[i + 1], isDirectory: true)
        }
        return standardFolder
    }

    // A mistake in Calc that ends it while it opens the sheet would end it at each start. So a file
    // counts the starts in a row that were not finished, and after two of them the sheet is moved
    // aside.

    private var openingFile: URL { folder.appendingPathComponent("Opening.txt") }
    private var isStarting = false

    /// For the app when it starts, before the sheet is loaded.
    func starting() -> Storage {
        isStarting = true
        let ended = (try? String(contentsOf: openingFile, encoding: .utf8)).flatMap { Int($0) } ?? 0
        if ended < 2 {
            try? String(ended + 1).write(to: openingFile, atomically: true, encoding: .utf8)
        } else {
            try? moveAside()
            opened()
        }
        return self
    }

    /// The sheet is calculated and on the screen, or the user quits.
    func opened() {
        if isStarting { try? FileManager.default.removeItem(at: openingFile) }
        isStarting = false
    }

    /// The saved sheet; nil if there is none, or if it could not be read. A file that could not be
    /// read is renamed, never deleted, so that the next save does not overwrite it. So is a folder
    /// with this name.
    func load() -> SavedSheet? {
        do {
            let data = try Data(contentsOf: file)
            if let sheet = try? JSONDecoder().decode(SavedSheet.self, from: data),
                (1...SavedSheet.currentVersion).contains(sheet.version)
            {
                return sheet
            }
        } catch {
            if Storage.saysMissing(error) { return nil }
        }
        try? moveAside()
        return nil
    }

    func save(_ sheet: SavedSheet) throws {
        if blocked != nil { try moveAside() }  // it may work by now
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
        try encoder.encode(sheet).write(to: file, options: .atomic)
    }

    private func moveAside() throws {
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        formatter.dateFormat = "yyyy-MM-dd HH.mm.ss"
        let name = "Sheet (could not be opened \(formatter.string(from: Date()))"
        var target = folder.appendingPathComponent("\(name)).json")
        var n = 1
        while FileManager.default.fileExists(atPath: target.path) {
            n += 1
            target = folder.appendingPathComponent("\(name) \(n)).json")
        }
        do {
            try FileManager.default.moveItem(at: file, to: target)
            NSLog("Calc could not open %@ and kept it as %@", file.path, target.path)
            blocked = nil
            aside = target
        } catch {
            blocked = Storage.saysMissing(error) ? nil : error
            guard let blocked else { return }
            NSLog("Calc could not open %@ and will not save over it", file.path)
            throw blocked
        }
    }

    /// There is no such file. In a folder that Calc may not look into, there can be one.
    private static func saysMissing(_ error: Error) -> Bool {
        guard let code = (error as? CocoaError)?.code else { return false }
        return code == .fileReadNoSuchFile || code == .fileNoSuchFile
    }
}
