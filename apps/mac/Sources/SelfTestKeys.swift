// `Calc --self-test-keys FOLDER` checks Quick Calc as it is used (docs/07-mac-app.md, section 3, step
// 24): it opens Calc, with its icon in the menu bar, presses real keys while TextEdit is in front,
// and looks at what is on the screen and in the clipboard. That would disturb whoever uses the Mac,
// so it runs only on GitHub, in a job of its own.
import AppKit
import Carbon.HIToolbox

@MainActor
enum RealKeys {
    private static var failures = 0
    private static var calc: NSRunningApplication?

    static func run(_ folder: URL) -> Bool {
        setvbuf(stdout, nil, _IOLBF, 0)
        guard ProcessInfo.processInfo.environment["GITHUB_ACTIONS"] != nil else {
            print("This takes the keyboard, the mouse and the clipboard: it runs only on GitHub")
            return false
        }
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
        again(data)
        atLogin()
        calc?.forceTerminate()
        print(failures == 0 ? "All checks passed" : "\(failures) checks FAILED")
        return failures == 0
    }

    private static func check(_ what: String, _ ok: Bool, _ detail: @autoclosure () -> String = "")
    {
        if !ok { failures += 1 }
        print(ok ? "ok    \(what)" : "FAIL  \(what): \(detail()); in front: \(front)")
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
        let owner: String, layer: Int, frame: CGRect
        var description: String { "\(owner) \(layer) \(frame)" }
    }
    private static var windows: [Shown] {
        let all =
            CGWindowListCopyWindowInfo([.optionOnScreenOnly], kCGNullWindowID) as? [[String: Any]]
        return (all ?? []).compactMap { window in
            guard let bounds = window[kCGWindowBounds as String] as? NSDictionary,
                let frame = CGRect(dictionaryRepresentation: bounds)
            else { return nil }
            return Shown(
                owner: window[kCGWindowOwnerName as String] as? String ?? "",
                layer: window[kCGWindowLayer as String] as? Int ?? 0, frame: frame)
        }
    }
    /// The small window
    private static var small: Shown? {
        windows.first { $0.owner == "Calc" && $0.layer == NSWindow.Level.floating.rawValue }
    }
    private static var large: Shown? { windows.first { $0.owner == "Calc" && $0.layer == 0 } }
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
                event?.keyboardSetUnicodeString(stringLength: 1, unicodeString: [key])
                event?.post(tap: .cghidEventTap)
                wait(0.03)
            }
        }
        wait(0.3)
    }

    private static func click(_ point: CGPoint, _ button: CGMouseButton = .left) {
        let types: [CGEventType] =
            button == .left ? [.leftMouseDown, .leftMouseUp] : [.rightMouseDown, .rightMouseUp]
        for type in [.mouseMoved] + types {
            CGEvent(
                mouseEventSource: nil, mouseType: type, mouseCursorPosition: point,
                mouseButton: button
            )?.post(tap: .cghidEventTap)
            wait(0.1)
        }
        wait(0.3)
    }

    /// Where the icon in the menu bar is, as VoiceOver finds it
    private static var icon: CGPoint? {
        func value(_ name: String, of element: AXUIElement) -> CFTypeRef? {
            var value: CFTypeRef?
            return AXUIElementCopyAttributeValue(element, name as CFString, &value) == .success
                ? value : nil
        }
        guard let calc,
            let bar = value(
                kAXExtrasMenuBarAttribute,
                of: AXUIElementCreateApplication(calc.processIdentifier)),
            let item = (value(kAXChildrenAttribute, of: bar as! AXUIElement) as? [AXUIElement])?
                .first, let place = value(kAXPositionAttribute, of: item),
            let extent = value(kAXSizeAttribute, of: item)
        else { return nil }
        var (point, size) = (CGPoint.zero, CGSize.zero)
        AXValueGetValue(place as! AXValue, .cgPoint, &point)
        AXValueGetValue(extent as! AXValue, .cgSize, &size)
        return CGPoint(x: point.x + size.width / 2, y: point.y + size.height / 2)
    }

    // MARK: The steps

    private static func start(_ data: URL) {
        let configuration = NSWorkspace.OpenConfiguration()
        configuration.arguments = ["--data-folder", data.path]
        configuration.createsNewApplicationInstance = true  // this process is a Calc, too
        NSWorkspace.shared.openApplication(at: Bundle.main.bundleURL, configuration: configuration)
        { app, error in
            onMain {
                if let error { print("note  \(error)") }
                if let app { calc = app }
            }
        }
    }

    private static func opening(_ data: URL) {
        start(data)
        check(
            "Calc opens with its window", wait(20) { large != nil && front == "Calc" }, "\(windows)"
        )
        wait(1)
        press(kVK_ANSI_W, .maskCommand)
        check("⌘W closes the window", wait(5) { large == nil }, "\(windows)")
        check("Calc goes on", calc?.isTerminated == false)
        check("without an icon in the Dock", wait(5) { calc?.activationPolicy == .accessory })
        check("but with one in the menu bar", wait(5) { icon != nil })
    }

    private static func overAnotherApp(_ homework: URL) {
        let editor = URL(fileURLWithPath: "/System/Applications/TextEdit.app")
        NSWorkspace.shared.open(
            [homework], withApplicationAt: editor, configuration: NSWorkspace.OpenConfiguration())
        check("TextEdit is in front", wait(20) { front == "TextEdit" }, "\(windows)")
        wait(2)
        pressShortcut()
        check("⌃⌥C opens the small window there", wait(3) { small != nil }, "\(windows)")
        check("and TextEdit stays in front", front == "TextEdit")
        type("2+3")
        press(kVK_ANSI_C, .maskCommand)
        check("what is typed goes into it, and ⌘C copies the result", copied == "5", copied)
        check("and closes it", wait(3) { small == nil }, "\(windows)")
        press(kVK_ANSI_V, .maskCommand)
        press(kVK_ANSI_S, .maskCommand)
        var text: String { (try? String(contentsOf: homework, encoding: .utf8)) ?? "nothing" }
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
        check("a click into the homework leaves it open", small != nil, "\(windows)")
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
        guard let icon else { return check("the icon is in the menu bar", false, "\(windows)") }
        click(icon)
        check("a click on the icon opens it", wait(3) { small != nil }, "\(icon), \(windows)")
        click(icon)
        check("and another one closes it", wait(3) { small == nil }, "\(windows)")
        let before = windows.count
        click(icon, .right)
        check("a right click opens the menu", wait(3) { windows.count > before }, "\(windows)")
        press(kVK_Escape)
        check("and no small window", small == nil)
    }

    private static func overFullScreen() {
        press(kVK_ANSI_F, [.maskCommand, .maskControl])
        let isFull = wait(8) {
            windows.contains {
                $0.owner == "TextEdit" && $0.frame.size == CGDisplayBounds(CGMainDisplayID()).size
            }
        }
        check("TextEdit fills the screen", isFull, "\(windows)")
        wait(2)
        pressShortcut()
        check("⌃⌥C opens the small window there, too", wait(3) { small != nil }, "\(windows)")
        check("and it stays TextEdit's screen", front == "TextEdit")
        type("2^5")
        press(kVK_ANSI_C, .maskCommand)
        check("where it gets the keys", copied == "32", copied)
        press(kVK_ANSI_F, [.maskCommand, .maskControl])
        wait(3)
    }

    private static func again(_ data: URL) {
        start(data)
        check(
            "opening Calc again shows its window",
            wait(10) { large != nil && front == "Calc" }, "\(windows)")
        check("and its icon in the Dock", calc?.activationPolicy == .regular)
        press(kVK_ANSI_Comma, .maskCommand)
        check(
            "⌘, opens the settings",
            wait(5) { windows.filter { $0.owner == "Calc" && $0.layer == 0 }.count == 2 },
            "\(windows)")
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
