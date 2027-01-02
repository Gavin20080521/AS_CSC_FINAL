// Two Calcs that are open at the same time would save the same sheets, and the changes of one would
// be lost. It happens when there are two copies of the app, or when a new one was installed while
// the old one stayed in the menu bar. So a Calc that starts looks whether another one has the
// sheets: a newer one takes its place, and otherwise the other one comes to the front.
import AppKit

@MainActor
enum OneCalc {
    /// While Calc is open, it has locked this file. macOS opens the lock when it ends in any way.
    private static let file = "Calc.lock"
    private static var lock: Int32 = -1
    /// It has the sheets of the user, and not those of a test.
    private static var hasUsersSheets = false

    /// Before the sheets are read. False if this Calc has to end.
    static func start(in folder: URL) -> Bool {
        try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        lock = open(
            folder.appendingPathComponent(file).path, O_RDWR | O_CREAT | O_CLOEXEC, 0o600)
        // Without the right to write there, nothing can be saved by any of them.
        guard lock >= 0 else { return true }
        hasUsersSheets = folder == Storage.standardFolder
        if let old = withoutLock, !quit(old, { old.isTerminated }) {
            show(old)
            return false
        }
        if take() { return true }
        guard let other = owner else {
            _ = wait(2, until: take)  // it ends just now
            return true
        }
        if isOlder(other) && quit(other, take) { return true }
        show(other)
        return false
    }

    /// Locks the file, and says in it who has it.
    private static func take() -> Bool {
        guard flock(lock, LOCK_EX | LOCK_NB) == 0 else { return errno != EWOULDBLOCK }
        let id = "\(getpid())\n"
        ftruncate(lock, 0)
        pwrite(lock, id, id.utf8.count, 0)
        return true
    }

    private static var owner: NSRunningApplication? {
        var text = [UInt8](repeating: 0, count: 20)
        let count = max(0, pread(lock, &text, text.count, 0))
        return pid_t(String(decoding: text.prefix(count), as: UTF8.self).filter(\.isNumber))
            .flatMap(NSRunningApplication.init(processIdentifier:))
    }

    /// An old copy of Calc can be opened later, too. It ends again, and this one shows its window.
    static func watch(_ show: @escaping @MainActor () -> Void) {
        NSWorkspace.shared.notificationCenter.addObserver(
            forName: NSWorkspace.didLaunchApplicationNotification, object: nil, queue: .main
        ) { _ in
            MainActor.assumeIsolated {
                guard let old = withoutLock, quit(old, { old.isTerminated }) else { return }
                show()
            }
        }
    }

    /// A Calc from before 0.29 with the same sheets: it knows of no lock. One with options is a test,
    /// or has another folder. Which version a program was is not known if another one is in its place.
    private static var withoutLock: NSRunningApplication? {
        guard hasUsersSheets, let id = Bundle.main.bundleIdentifier else { return nil }
        let owner = owner
        return NSRunningApplication.runningApplications(withBundleIdentifier: id).first {
            let info = $0.bundleURL.flatMap { NSDictionary(contentsOf: infoFile(of: $0)) }
            let version = info?["CFBundleShortVersionString"] as? String ?? ""
            return $0 != .current && $0 != owner
                && (version.compare("0.29", options: .numeric) == .orderedAscending
                    || isReplaced($0.processIdentifier, $0.executableURL))
                && !arguments(of: $0.processIdentifier).contains { $0.hasPrefix("--") }
        }
    }
    private static func infoFile(of app: URL) -> URL {
        app.appendingPathComponent("Contents/Info.plist")
    }

    /// What a process was started with
    static func arguments(of process: pid_t) -> [String] {
        var name = [CTL_KERN, KERN_PROCARGS2, process]
        var size = 0
        guard sysctl(&name, 3, nil, &size, nil, 0) == 0 else { return [] }
        var bytes = [UInt8](repeating: 0, count: size)
        guard sysctl(&name, 3, &bytes, &size, nil, 0) == 0, size > 4 else { return [] }
        // How many there are, the path of the program, and the texts, each with a 0 at its end
        let count = bytes.withUnsafeBytes { Int($0.load(as: Int32.self)) }
        return bytes[4..<size].split(separator: 0).dropFirst().prefix(count).map {
            String(decoding: $0, as: UTF8.self)
        }
    }

    /// Asks the other one to end, which saves its sheets. It can say no: if it cannot save them.
    private static func quit(_ other: NSRunningApplication, _ isDone: () -> Bool) -> Bool {
        other.terminate() && wait(10, until: isDone)
    }

    /// Opens the other one as Finder does, but only when this one has ended: macOS 26 takes this one
    /// for the Calc that is open already.
    private static func show(_ other: NSRunningApplication) {
        guard let url = other.bundleURL, url.pathExtension == "app" else { return }
        let opener = Process()
        opener.executableURL = URL(fileURLWithPath: "/bin/sh")
        opener.arguments = [
            "-c", "while kill -0 $0 2> /dev/null; do sleep 0.05; done; exec /usr/bin/open \"$1\"",
            "\(getpid())", url.path,
        ]
        do {
            try opener.run()
        } catch {
            NSLog("Calc could not show the one that is open: %@", error.localizedDescription)
        }
    }

    private static func wait(_ seconds: Double, until isDone: () -> Bool) -> Bool {
        let end = Date().addingTimeInterval(seconds)
        while !isDone() {
            guard Date() < end else { return false }
            RunLoop.main.run(until: Date().addingTimeInterval(0.03))
        }
        return true
    }

    // MARK: Which one is older

    private static func date(of program: URL?) -> Date? {
        let all = program.flatMap { try? FileManager.default.attributesOfItem(atPath: $0.path) }
        return all?[.modificationDate] as? Date
    }

    /// When a process was started. NSRunningApplication does not always know it.
    private static func start(of process: pid_t) -> Date? {
        var name = [CTL_KERN, KERN_PROC, KERN_PROC_PID, process]
        var info = kinfo_proc()
        var size = MemoryLayout<kinfo_proc>.stride
        guard sysctl(&name, 4, &info, &size, nil, 0) == 0, size > 0 else { return nil }
        let time = info.kp_proc.p_un.__p_starttime
        return Date(timeIntervalSince1970: Double(time.tv_sec) + Double(time.tv_usec) / 1e6)
    }

    /// Another program is in its place since it was started.
    private static func isReplaced(_ process: pid_t, _ program: URL?) -> Bool {
        guard let program = date(of: program), let start = start(of: process) else { return false }
        return start < program
    }

    /// Its program is older than this one, or is not there any more.
    private static func isOlder(_ other: NSRunningApplication) -> Bool {
        guard let mine = date(of: Bundle.main.executableURL),
            let its = date(of: other.executableURL)
        else { return true }
        return its < mine || isReplaced(other.processIdentifier, other.executableURL)
    }

    /// A new version was installed since this Calc was started.
    static var isOutdated: Bool { isReplaced(getpid(), Bundle.main.executableURL) }

    /// Starts the new version, which asks this one to end.
    static func startNew(orElse failed: @escaping @MainActor () -> Void) {
        let configuration = NSWorkspace.OpenConfiguration()
        configuration.createsNewApplicationInstance = true
        configuration.arguments = Array(CommandLine.arguments.dropFirst())
        NSWorkspace.shared.openApplication(
            at: Bundle.main.bundleURL, configuration: configuration
        ) { _, error in
            guard let error else { return }
            NSLog("Calc could not start its new version: %@", error.localizedDescription)
            onMain { failed() }
        }
    }
}
