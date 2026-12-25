// Where the sheet is kept between launches: Sheet.json in the app's folder in Application Support.
// The window saves a moment after each change and when the app quits; there is no Save command.
import Foundation

/// What is saved. `view` is nil until the graph is moved. A file without `degrees`, `view` or
/// `hintClosed` still opens; a file with another `version` is kept aside, because this app cannot
/// know what is in it.
struct SavedSheet: Codable {
    static let currentVersion = 1

    var version = SavedSheet.currentVersion
    var lines: [SavedLine]
    var degrees: Bool?
    var view: Plane?
}

struct SavedLine: Codable {
    var text: String
    var color: Int?
    var hintClosed: Bool?  // the user closed the line's hint about angles
}

final class Storage {
    let folder: URL
    /// False when a file that could not be read could not be moved aside either: then nothing is
    /// saved, so that the file is never overwritten.
    private(set) var canSave = true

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

    /// The saved sheet; nil if there is none, or if it could not be read. A file that could not be
    /// read is renamed, never deleted, so that the next save does not overwrite it.
    func load() -> SavedSheet? {
        guard FileManager.default.fileExists(atPath: file.path) else { return nil }
        if let data = try? Data(contentsOf: file),
            let sheet = try? JSONDecoder().decode(SavedSheet.self, from: data),
            sheet.version == SavedSheet.currentVersion
        {
            return sheet
        }
        moveAside()
        return nil
    }

    func save(_ sheet: SavedSheet) {
        guard canSave else { return }
        do {
            try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
            let encoder = JSONEncoder()
            encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
            try encoder.encode(sheet).write(to: file, options: .atomic)
        } catch {
            NSLog("Calc could not save the sheet to %@: %@", file.path, "\(error)")
        }
    }

    private func moveAside() {
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        formatter.dateFormat = "yyyy-MM-dd HH.mm.ss"
        let stamp = formatter.string(from: Date())
        for n in 1...100 {
            let name = "Sheet (could not be read \(stamp)\(n > 1 ? " \(n)" : "")).json"
            let target = folder.appendingPathComponent(name)
            if FileManager.default.fileExists(atPath: target.path) { continue }
            do {
                try FileManager.default.moveItem(at: file, to: target)
                NSLog("Calc could not read %@ and kept it as %@", file.path, target.path)
                return
            } catch {
                break
            }
        }
        canSave = false
        NSLog("Calc could not read %@ and will not save over it", file.path)
    }
}
