// `Calc --self-test-keys FOLDER` checks Quick Calc as it is used (docs/07-mac-app.md, section 3, step
// 24): it opens Calc, with its icon in the menu bar, presses real keys while TextEdit is in front,
// and looks at what is on the screen and in the clipboard. That would disturb whoever uses the Mac,
// so it runs only on GitHub, in a job of its own. The checks are made by a copy of the program
// outside of Calc.app: macOS takes a program inside it for the Calc that is open.
import AppKit
import Carbon.HIToolbox

@MainActor
enum RealKeys {
    private static var failures = 0
    private static var app = Bundle.main.bundleURL
    private static var calc: NSRunningApplication?

    static func run(_ folder: URL) -> Bool {
        setvbuf(stdout, nil, _IOLBF, 0)
        guard ProcessInfo.processInfo.environment["GITHUB_ACTIONS"] != nil else {
            print("This takes the keyboard, the mouse and the clipboard: it runs only on GitHub")
            return false
        }
        guard app.pathExtension != "app" else {
            atLogin()
            return runCopy(folder) && failures == 0
        }
        app = URL(fileURLWithPath: CommandLine.arguments.last ?? "")
        NSApplication.shared.setActivationPolicy(.prohibited)
        print(
            "note  may press keys: \(CGPreflightPostEventAccess()), may look: \(AXIsProcessTrusted())"
        )
        let data = folder.appendingPathComponent("data", isDirectory: true)
        try? FileManager.default.createDirectory(at: data, withIntermediateDirectories: true)
        opening(data)
        let homework = folder.appendingPathComponent("homework.txt")
        try? "".write(to: homework, atomically: true, encoding: .utf8)
        overAnotherApp(homework)
        clicking()
        overFullScreen()
        comingToTheFront()
        again(data)
        afterTheStart(data)
        printing()
        calc?.forceTerminate()
        print(failures == 0 ? "All checks passed" : "\(failures) checks FAILED")
        return failures == 0
    }

    private static func runCopy(_ folder: URL) -> Bool {
        let copy = folder.appendingPathComponent("KeysTest")
        let process = Process()
        process.executableURL = copy
        process.arguments = ["--self-test-keys", folder.path, app.path]
        do {
            try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
            try FileManager.default.copyItem(at: Bundle.main.executableURL ?? app, to: copy)
            try process.run()
        } catch {
            check("a copy of the program runs", false, "\(error)")
            return false
        }
        process.waitUntilExit()
        return process.terminationStatus == 0
    }

    private static func check(_ what: String, _ ok: Bool, _ detail: @autoclosure () -> String = "")
    {
        print(ok ? "ok    \(what)" : "FAIL  \(what): \(detail())")
        guard !ok else { return }
        failures += 1
        guard let calc else { return }
        print("      in front: \(front); windows: \(windows)")
        print("      those of Calc: \(all.filter { $0.process == calc.processIdentifier })")
        if !question.isEmpty { print("      macOS asks: \(question)") }
        print(doing(calc.processIdentifier))
    }

    /// What the main thread of a program is doing
    private static func doing(_ process: pid_t) -> String {
        let sample = Process()
        let output = Pipe()
        sample.executableURL = URL(fileURLWithPath: "/usr/bin/sample")
        sample.arguments = ["\(process)", "1", "100", "-file", "/dev/stdout"]
        sample.standardOutput = output
        sample.standardError = FileHandle.nullDevice
        guard (try? sample.run()) != nil else { return "" }
        let text = String(
            decoding: output.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
        let lines = text.split(separator: "\n")
        let thread = lines.drop { !$0.contains("main-thread") }.prefix(45)
        return thread.map { "      " + $0.prefix(150) }.joined(separator: "\n")
    }

    /// Waits until something is so, and says whether it is.
    @discardableResult
    private static func wait(_ seconds: Double, until isDone: () -> Bool = { false }) -> Bool {
        let end = Date().addingTimeInterval(seconds)
        while !isDone() && Date() < end { RunLoop.main.run(until: Date().addingTimeInterval(0.05)) }
        return isDone()
    }

    // MARK: What is on the screen

    private static var front: String {
        NSWorkspace.shared.frontmostApplication?.localizedName ?? "nothing"
    }

    private struct Shown: CustomStringConvertible {
        let owner: String, process: pid_t, layer: Int, frame: CGRect, isShown: Bool
        var description: String { "\(owner) \(layer) \(frame)\(isShown ? "" : " not shown")" }
    }
    /// All windows, also those that are closed or on another screen of Mission Control
    private static var all: [Shown] {
        let all = CGWindowListCopyWindowInfo([.optionAll], kCGNullWindowID) as? [[String: Any]]
        return (all ?? []).compactMap { window in
            guard let bounds = window[kCGWindowBounds as String] as? NSDictionary,
                let frame = CGRect(dictionaryRepresentation: bounds)
            else { return nil }
            return Shown(
                owner: window[kCGWindowOwnerName as String] as? String ?? "",
                process: window[kCGWindowOwnerPID as String] as? pid_t ?? 0,
                layer: window[kCGWindowLayer as String] as? Int ?? 0, frame: frame,
                isShown: window[kCGWindowIsOnscreen as String] as? Bool ?? false)
        }
    }
    private static var windows: [Shown] { all.filter(\.isShown) }
    /// The small window
    private static var small: Shown? {
        windows.first { $0.owner == "Calc" && $0.layer == NSWindow.Level.floating.rawValue }
    }
    private static var large: Shown? { windows.first { $0.owner == "Calc" && $0.layer == 0 } }
    /// The large window is there, and the keys are for it, and not for a Calc that is just ending.
    private static var isReady: Bool {
        guard let large else { return false }
        return large.process == NSWorkspace.shared.frontmostApplication?.processIdentifier
    }
    private static var copied: String {
        NSPasteboard.general.string(forType: .string) ?? "nothing"
    }

    // MARK: Keys and clicks

    private static func press(_ key: Int, _ flags: CGEventFlags = []) {
        for isDown in [true, false] {
            let event = CGEvent(
                keyboardEventSource: nil, virtualKey: CGKeyCode(key), keyDown: isDown)
            event?.flags = flags
            event?.post(tap: .cghidEventTap)
            wait(0.05)
        }
        wait(0.3)
    }
    private static func pressShortcut() { press(kVK_ANSI_C, [.maskControl, .maskAlternate]) }

    private static func type(_ text: String) {
        for key in text.utf16 {
            for isDown in [true, false] {
                let event = CGEvent(keyboardEventSource: nil, virtualKey: 0, keyDown: isDown)
                event?.flags = []  // without it, those of the last shortcut
                event?.keyboardSetUnicodeString(stringLength: 1, unicodeString: [key])
                event?.post(tap: .cghidEventTap)
                wait(0.03)
            }
        }
        wait(0.3)
    }

    private static func click(
        _ point: CGPoint, _ button: CGMouseButton = .left, _ flags: CGEventFlags = []
    ) {
        let types: [CGEventType] =
            button == .left ? [.leftMouseDown, .leftMouseUp] : [.rightMouseDown, .rightMouseUp]
        for type in [.mouseMoved] + types {
            let event = CGEvent(
                mouseEventSource: nil, mouseType: type, mouseCursorPosition: point,
                mouseButton: button)
            event?.flags = flags
            event?.post(tap: .cghidEventTap)
            wait(0.1)
        }
        wait(0.3)
    }

    /// What VoiceOver gets to know
    private static func value(_ name: String, of element: AXUIElement) -> CFTypeRef? {
        var value: CFTypeRef?
        return AXUIElementCopyAttributeValue(element, name as CFString, &value) == .success
            ? value : nil
    }

    private static func words(of element: AXUIElement) -> [String] {
        [kAXTitleAttribute, kAXDescriptionAttribute, kAXValueAttribute].compactMap {
            value($0, of: element) as? String
        }.filter { !$0.isEmpty }
    }
    private static func middle(of element: AXUIElement) -> CGPoint? {
        guard let place = value(kAXPositionAttribute, of: element),
            let extent = value(kAXSizeAttribute, of: element)
        else { return nil }
        var (point, size) = (CGPoint.zero, CGSize.zero)
        AXValueGetValue(place as! AXValue, .cgPoint, &point)
        AXValueGetValue(extent as! AXValue, .cgSize, &size)
        return CGPoint(x: point.x + size.width / 2, y: point.y + size.height / 2)
    }
    /// An element and all that is in it
    private static func parts(of element: AXUIElement, _ depth: Int = 0) -> [AXUIElement] {
        let inside = value(kAXChildrenAttribute, of: element) as? [AXUIElement] ?? []
        return [element] + (depth < 8 ? inside.flatMap { parts(of: $0, depth + 1) } : [])
    }

    /// The window in which macOS asks something, for example whether a program may use the network
    private static var asking: [AXUIElement] {
        windows.filter { $0.owner == "UserNotificationCenter" }.flatMap {
            parts(of: AXUIElementCreateApplication($0.process))
        }
    }
    private static var question: [String] { asking.flatMap(words) }

    /// Where the icon in the menu bar is
    private static var icon: CGPoint? {
        guard let calc,
            let bar = value(
                kAXExtrasMenuBarAttribute,
                of: AXUIElementCreateApplication(calc.processIdentifier)),
            let items = value(kAXChildrenAttribute, of: bar as! AXUIElement) as? [AXUIElement]
        else { return nil }
        return items.first.flatMap(middle)
    }

    // MARK: The steps

    /// Opens Calc as Finder does, or, with a folder for the sheets, a new one in any case.
    private static func open(newWith data: URL? = nil) {
        let configuration = NSWorkspace.OpenConfiguration()
        if let data {
            configuration.arguments = ["--data-folder", data.path]
            configuration.createsNewApplicationInstance = true
        }
        NSWorkspace.shared.openApplication(at: app, configuration: configuration) { opened, error in
            onMain {
                if let error { print("note  \(error)") }
                if calc == nil { calc = opened }  // a second one ends at once
            }
        }
    }
    /// All Calcs that are running
    private static var open: [NSRunningApplication] {
        NSWorkspace.shared.runningApplications.filter { $0.bundleURL?.path == app.path }
    }

    private static func opening(_ data: URL) {
        open(newWith: data)
        check("Calc opens with its window", wait(20) { isReady })
        wait(1)
        press(kVK_ANSI_W, .maskCommand)
        check("⌘W closes the window", wait(5) { large == nil })
        check("Calc goes on", calc?.isTerminated == false)
        check("without an icon in the Dock", wait(5) { calc?.activationPolicy == .accessory })
        check("but with one in the menu bar", wait(5) { icon != nil })
    }

    private static let editor = URL(fileURLWithPath: "/System/Applications/TextEdit.app")

    /// The homework with the cursor in it. In one of three runs, TextEdit hung when it had to save
    /// the file (commit 3fef3a8), and took no keys any more. Then it is started again.
    private static func canWrite(in homework: URL, _ text: () -> String) -> Bool {
        for _ in 1...4 {
            let configuration = NSWorkspace.OpenConfiguration()
            configuration.arguments = ["-ApplePersistenceIgnoreState", "YES"]
            NSWorkspace.shared.open(
                [homework], withApplicationAt: editor, configuration: configuration)
            wait(20) { front == "TextEdit" }
            wait(2)
            type("1")
            press(kVK_ANSI_S, .maskCommand)
            let isWritten = wait(5) { text() == "1" }
            if isWritten {
                press(kVK_Delete)
                return true
            }
            quitEditor()
        }
        return false
    }

    /// And says what it was doing
    private static func quitEditor() {
        let id = "com.apple.TextEdit"
        for running in NSRunningApplication.runningApplications(withBundleIdentifier: id) {
            let element = AXUIElementCreateApplication(running.processIdentifier)
            let places = [kAXFocusedWindowAttribute, kAXFocusedUIElementAttribute].map {
                value($0, of: element).map { value(kAXRoleAttribute, of: $0 as! AXUIElement) }
            }
            print("note  TextEdit took no keys: active \(running.isActive), cursor in \(places)")
            print(doing(running.processIdentifier))
            running.forceTerminate()
        }
        wait(5) { NSRunningApplication.runningApplications(withBundleIdentifier: id).isEmpty }
    }

    private static func overAnotherApp(_ homework: URL) {
        var text: String { (try? String(contentsOf: homework, encoding: .utf8)) ?? "nothing" }
        check("one can write in TextEdit", canWrite(in: homework) { text }, text)
        pressShortcut()
        check("⌃⌥C opens the small window there", wait(3) { small != nil })
        check("and TextEdit stays in front", front == "TextEdit")
        type("2+3")
        press(kVK_ANSI_C, .maskCommand)
        check("what is typed goes into it, and ⌘C copies the result", copied == "5", copied)
        check("and closes it", wait(3) { small == nil })
        press(kVK_ANSI_V, .maskCommand)
        press(kVK_ANSI_S, .maskCommand)
        check("⌘V puts it where the cursor still is in the homework", wait(5) { text == "5" }, text)

        pressShortcut()
        check("⌃⌥C opens it again", wait(3) { small != nil })
        pressShortcut()
        check("and closes it", wait(3) { small == nil })
        pressShortcut()
        press(kVK_Escape)
        check("and so does Esc", wait(3) { small == nil })

        pressShortcut()
        let page = windows.first { $0.owner == "TextEdit" && $0.layer == 0 }?.frame ?? .zero
        click(CGPoint(x: page.midX, y: page.maxY - 30))
        check("a click into the homework leaves it open", small != nil)
        type("7")
        press(kVK_ANSI_S, .maskCommand)
        check("and the keys are for the homework then", wait(5) { text == "57" }, text)
        pressShortcut()
        type("1/4")
        press(kVK_ANSI_C, .maskCommand)
        check("⌃⌥C gives it the keys again", copied == "0.25" && small == nil, copied)
        check("TextEdit was in front all the time", front == "TextEdit")
    }

    private static func clicking() {
        guard let icon else { return check("the icon is in the menu bar", false) }
        click(icon)
        check("a click on the icon opens it", wait(3) { small != nil }, "\(icon)")
        click(icon)
        check("and another one closes it", wait(3) { small == nil })
        var menu: Shown? {
            windows.first { $0.owner == "Calc" && $0.layer == NSWindow.Level.popUpMenu.rawValue }
        }
        for (what, button, flags) in [
            ("a right click", CGMouseButton.right, CGEventFlags()),
            ("Control-click", .left, .maskControl),
        ] {
            click(icon, button, flags)
            check("\(what) opens the menu", wait(3) { menu != nil })
            check("and no small window", small == nil)
            press(kVK_Escape)
            check("Esc closes the menu", wait(3) { menu == nil })
            pressShortcut()
            check("and ⌃⌥C still opens the small window", wait(3) { small != nil })
            pressShortcut()
            check("and closes it", wait(3) { small == nil })
        }
    }

    private static func overFullScreen() {
        press(kVK_ANSI_F, [.maskCommand, .maskControl])
        let isFull = wait(8) {
            windows.contains {
                $0.owner == "TextEdit" && $0.frame.size == CGDisplayBounds(CGMainDisplayID()).size
            }
        }
        check("TextEdit fills the screen", isFull)
        wait(2)
        pressShortcut()
        check("⌃⌥C opens the small window there, too", wait(3) { small != nil })
        check("and it stays TextEdit's screen", front == "TextEdit")
        type("2^5")
        press(kVK_ANSI_C, .maskCommand)
        check("where it gets the keys", copied == "32", copied)
        press(kVK_ANSI_F, [.maskCommand, .maskControl])
        wait(3)
    }

    /// Each time, macOS has to bring an app to the front that was not in the Dock until then.
    private static func comingToTheFront() {
        func check(_ what: String, _ times: Int, _ act: () -> Void) {
            var seconds: [String] = []
            for _ in 1...times {
                NSWorkspace.shared.openApplication(at: editor, configuration: .init())
                wait(5) { front == "TextEdit" }
                wait(0.5)
                act()
                let start = Date()
                let isThere = wait(5) { isReady }
                seconds.append(
                    isThere ? String(format: "%.1f", -start.timeIntervalSinceNow) : "never")
                press(kVK_ANSI_W, .maskCommand)
                wait(5) { large == nil && calc?.activationPolicy == .accessory }
                if !isThere { break }
            }
            print("note  after seconds: \(seconds.joined(separator: " "))")
            self.check("\(what) brings its window to the front", !seconds.contains("never"))
        }
        check("opening Calc from the Finder", 6) { open() }
        check("Open Calc in the menu of its icon", 3) {
            guard let icon else { return }
            click(icon, .right)
            let menu = windows.first {
                $0.owner == "Calc" && $0.layer == NSWindow.Level.popUpMenu.rawValue
            }
            guard let frame = menu?.frame else { return }
            click(CGPoint(x: frame.minX + 40, y: frame.minY + 16))
        }
        check("⤢ in the small window", 3) {
            pressShortcut()
            type("2+2")
            guard let frame = small?.frame else { return }
            click(CGPoint(x: frame.maxX - 20, y: frame.minY + 19))
        }
    }

    private static func again(_ data: URL) {
        open()
        check("opening Calc again shows its window", wait(10) { isReady })
        check("and its icon in the Dock", calc?.activationPolicy == .regular)
        press(kVK_ANSI_Comma, .maskCommand)
        check("⌘, opens the settings", wait(5) { count == 2 })
        press(kVK_ANSI_W, .maskCommand)
        press(kVK_ANSI_W, .maskCommand)
        check("⌘W closes both", wait(5) { large == nil })

        var isOnly: Bool { open.map(\.processIdentifier) == calc.map { [$0.processIdentifier] } }
        open(newWith: data)
        check("a second Calc shows the first one", wait(15) { isReady })
        check("and ends", wait(5) { isOnly }, "\(open)")
        press(kVK_ANSI_W, .maskCommand)
        check("which is in the menu bar again", wait(5) { large == nil && icon != nil })

        let program = app.appendingPathComponent("Contents/MacOS/Calc").path
        try? FileManager.default.setAttributes([.modificationDate: Date()], ofItemAtPath: program)
        wait(1)
        open()
        let isNew = wait(20) { calc?.isTerminated == true && isReady }
        check("when a new version was installed, opening Calc starts it", isNew, "\(open)")
        calc = open.first { !$0.isTerminated }
        check("as the only one", isOnly, "\(open)")
    }

    /// Commands such as Add Table are gray until the window is there, and have to work right after.
    private static func afterTheStart(_ data: URL) {
        var tables: Int {
            let files = FileManager.default.enumerator(at: data, includingPropertiesForKeys: nil)
            return (files?.compactMap { $0 as? URL } ?? []).filter { $0.pathExtension == "json" }
                .compactMap { try? String(contentsOf: $0, encoding: .utf8) }
                .map { $0.components(separatedBy: "\"table\"").count - 1 }.reduce(0, +)
        }
        let worked = (1...5).filter { _ in
            press(kVK_ANSI_Q, .maskCommand)
            guard wait(10, until: { calc?.isTerminated == true }) else { return false }
            calc = nil
            open(newWith: data)
            wait(20) { isReady }
            wait(0.3)
            let before = tables
            press(kVK_ANSI_T, .maskCommand)
            return wait(2) { tables == before + 1 }
        }
        check("right after Calc has opened, ⌘T works", worked.count == 5, "only \(worked)")
    }

    private static var count: Int { windows.filter { $0.owner == "Calc" && $0.layer == 0 }.count }

    /// This is the last step, because macOS may ask something when its panel opens.
    private static func printing() {
        press(kVK_ANSI_P, .maskCommand)
        check("⌘P opens the panel of macOS for printing", wait(15) { count == 2 })
        // A Mac without a printer looks for one in the network, and macOS asks about that.
        if wait(5, until: { !question.isEmpty }) {
            check(
                "and says why Calc wants to find devices",
                question.contains { $0.contains("looks for printers") }, "\(question.prefix(8))")
            let no = asking.first { words(of: $0).first == "Don’t Allow" }
            no.flatMap(middle).map { click($0) }
            check(
                "one can refuse, and the panel stays",
                wait(5) { question.isEmpty && front == "Calc" } && count == 2)
        }
        press(kVK_Escape)
        check("and Esc closes it", wait(5) { count == 1 })
    }

    /// Whether macOS lets an app that is signed only on the Mac itself open at login
    private static func atLogin() {
        do {
            try LoginItem.set(true)
            print("note  opens at login: \(LoginItem.isOn), waits for the user: \(LoginItem.waits)")
            try LoginItem.set(false)
            check("and not any more", !LoginItem.isOn)
        } catch {
            check("Calc can open at login", false, "\(error)")
        }
    }
}
