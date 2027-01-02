// The checks of the whole app, with the menus that SwiftUI makes: `Calc --self-test app` runs only
// these. The other parts make a window of their own, without them. Here a copy of the program starts
// as Calc does, with `--self-test-app`, and works through a list of steps. Nobody sees it: its
// windows are transparent, and it never becomes the active app.
import AppKit
import Combine
import SwiftUI

extension SelfTestRun {
    /// Starts the copy and takes over its checks.
    func app() {
        let place = folder.appendingPathComponent("app", isDirectory: true)
        let program = place.appendingPathComponent("CalcSelfTest")
        try? FileManager.default.createDirectory(at: place, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: place) }
        try? #"{"version": 1, "lines": [{"text": "2+3"}]}"#.write(
            to: place.appendingPathComponent("Sheet.json"), atomically: true, encoding: .utf8)
        let copy = Process()
        let output = Pipe()
        copy.executableURL = program
        // In the other order, AppKit would take the folder for a document to open.
        copy.arguments = ["--data-folder", place.path, "--self-test-app"]
        copy.standardOutput = output
        do {
            try FileManager.default.copyItem(at: Bundle.main.executableURL!, to: program)
            try copy.run()
        } catch {
            return check("the app starts", false, "\(error)")
        }
        let started = OneCalc.arguments(of: copy.processIdentifier)
        check(
            "what a program was started with is known",
            started.dropFirst() == ["--data-folder", place.path, "--self-test-app"], "\(started)")
        let lines = String(
            decoding: output.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
        copy.waitUntilExit()
        for line in lines.split(separator: "\n") {
            let what = String(line.dropFirst(6))
            if line.hasPrefix("ok") { check(what, true) }
            if line.hasPrefix("FAIL") { check("in the app, \(what)", false, "see there") }
        }
        check(
            "without the icon in the menu bar, Calc ends with its window, also while Help is open",
            copy.terminationReason == .exit && copy.terminationStatus == 0
                && lines.hasSuffix("closes\n"), "\(copy.terminationStatus), \(lines.suffix(200))")
        let saved = try? Data(contentsOf: place.appendingPathComponent("Sheet.json"))
        let texts = saved.flatMap(SavedSheet.init(from:))?.lines.map(\.text) ?? []
        check("what was typed right before that is saved", texts == ["2+3", "y=x+7"], "\(texts)")
    }
}

/// What the copy does.
@MainActor
enum AppScript {
    /// Before the app starts
    static func start() {
        setvbuf(stdout, nil, _IOLBF, 0)
        alarm(60)  // ends it, should it wait for something that never comes
        LineView.pasteboard = NSPasteboard.withUniqueName()
        MenuPlace.show = { _, _, _ in }  // an open menu would wait for the user
        NSWindow.leaveNoTraces()
        AppDelegate.began = watch
        let center = NotificationCenter.default
        center.addObserver(
            forName: NSApplication.willFinishLaunchingNotification, object: nil, queue: nil
        ) { _ in
            MainActor.assumeIsolated { _ = NSApp.setActivationPolicy(.prohibited) }
        }
        center.addObserver(
            forName: NSApplication.didFinishLaunchingNotification, object: nil, queue: nil
        ) { _ in
            Task { @MainActor in
                let activity = Offscreen.stayAwake("Calc checks itself")
                await run()
                ProcessInfo.processInfo.endActivity(activity)
                LineView.pasteboard.releaseGlobally()
                print("closes")
                window?.performClose(nil)  // and Help is still open
            }
        }
    }

    /// SwiftUI warns of a change that comes while it updates the views, which CTest takes for a
    /// failure, but it does not say what it was. That also depends on the version of macOS. So
    /// each change says where it comes from, until the window is there.
    private static func watch(_ app: AppDelegate) {
        let sheets = app.sheets
        var left = 12
        func watch(_ name: String, _ changes: ObservableObjectPublisher) {
            let watching = changes.sink {
                guard left > 0, !isOpened else { return }
                left -= 1
                // "3   AppKit   0x000000018c5d2f60 -[NSWindow makeFirstResponder:] + 548"
                let calls = Thread.callStackSymbols.map {
                    let parts = $0.split(separator: " ", maxSplits: 3)
                    return parts.count > 3 ? "\(parts[1]) \(parts[3].prefix(150))" : $0
                }
                let text = calls.drop { !$0.contains("Combine") }.drop { $0.contains("Combine") }
                    .joined(separator: "\n")
                FileHandle.standardError.write(Data("\(name) changes:\n\(text)\n".utf8))
            }
            AppScript.watching.append(watching)
        }
        watch("The list of sheets", sheets.objectWillChange)
        watch("The sheet", sheets.current.objectWillChange)
        watch("The view of the graph", sheets.current.viewport.objectWillChange)
        watch("The keypad", sheets.keypad.objectWillChange)
        watch("Help", app.help.objectWillChange)
        watch("Quick Calc", app.quick.objectWillChange)
        watch("What Calc remembers", sheets.remembered.objectWillChange)
    }
    private static var watching: [AnyCancellable] = []
    private static var isOpened = false

    private static func check(_ what: String, _ ok: Bool, _ detail: @autoclosure () -> String = "")
    {
        print(ok ? "ok    \(what)" : "FAIL  \(what): \(detail())")
    }

    private static func wait(_ seconds: Double = 0.1) async {
        try? await Task.sleep(nanoseconds: UInt64(seconds * 1e9))
    }

    private static var app: AppDelegate { AppDelegate.shared! }
    private static var sheets: Sheets { app.sheets }
    private static var quick: QuickCalc { app.quick }
    /// The one of the sheet
    private static var window: NSWindow? { sheets.keypad.window }
    private static var model: SheetModel { sheets.current }
    private static var texts: [String] { model.entries.map(\.text) }

    // MARK: Keys

    private static func type(_ text: String) async {
        for key in text {
            for kind in [NSEvent.EventType.keyDown, .keyUp] {
                let event = NSEvent.keyEvent(
                    with: kind, location: .zero, modifierFlags: [],
                    timestamp: ProcessInfo.processInfo.systemUptime,
                    windowNumber: window?.windowNumber ?? 0, context: nil,
                    characters: String(key), charactersIgnoringModifiers: String(key),
                    isARepeat: false, keyCode: 0)
                event.map { NSApp.postEvent($0, atStart: false) }
            }
        }
        await wait()
    }

    /// Where the letters are on every keyboard with Latin letters that CI or a developer has
    private static let codes: [Character: CGKeyCode] = [
        "c": 8, "d": 2, "z": 6, "k": 40, "n": 45, "o": 31,
    ]

    /// A shortcut. AppKit compares it with the keys of the system's event.
    private static func press(_ key: Character, _ flags: CGEventFlags = .maskCommand) {
        for isDown in [true, false] {
            let event = CGEvent(
                keyboardEventSource: nil, virtualKey: codes[key]!, keyDown: isDown)
            event?.flags = flags
            event.flatMap(NSEvent.init(cgEvent:)).map { NSApp.postEvent($0, atStart: false) }
        }
    }

    // MARK: The steps

    private static func run() async {
        let limit = Date().addingTimeInterval(20)
        while AppDelegate.shared?.openWindow == nil && Date() < limit { await wait() }
        guard AppDelegate.shared?.openWindow != nil else {
            return check("the window opens", false, "\(NSApp.windows)")
        }
        await wait(0.5)
        isOpened = true
        check(
            "the window opens with the sheet, and the cursor in its empty line",
            texts == ["2+3", ""] && model.editor?.id == model.entries.last?.id, "\(texts)")
        await shortcuts()
        await inserting()
        await copying()
        allItems()
        await helping()
        await quickCalc()
        await closing()
        await settings()
        window?.makeKey()
        await type("+7")
    }

    private static func shortcuts() async {
        await type("y=x")
        press("d")
        await wait()
        check(
            "a shortcut works before its menu was ever open: ⌘D",
            texts == ["2+3", "y=x", "y'", ""], "\(texts)")
        press("z")
        await wait()
        check("⌘Z takes it back", texts == ["2+3", "y=x", ""], "\(texts)")
        press("z", [.maskCommand, .maskShift])
        await wait()
        check("⇧⌘Z brings it again", texts == ["2+3", "y=x", "y'", ""], "\(texts)")
        for shift: CGEventFlags in [[], .maskShift, []] {
            press("z", shift.union(.maskCommand))
            await wait(0.03)
        }
        await wait()
        check(
            "typed quickly, each one does its own thing once", texts == ["2+3", "y=x", ""],
            "\(texts)")
        press("n")
        await wait(0.3)
        check("⌘N brings a new sheet", texts == [""] && sheets.opened.count == 2, "\(texts)")
        var canPrint: [Bool] {
            ["Print…", "Export as PDF…"].map { !isGray($0, in: menu("File")) }
        }
        let before = canPrint
        await type("1+1")
        check(
            "a sheet can be printed as soon as something is in it",
            before == [false, false] && canPrint == [true, true]
                && item("Print…", in: menu("File"))?.keyEquivalent == "p")
        let file = menu("File")?.items.filter { !$0.isSeparatorItem && !$0.isHidden }.map(\.title)
        check(
            "at the end of the menu File, as in other apps",
            file?.suffix(3) == ["Export as PDF…", "Export Graph…", "Print…"], "\(file ?? [])")
        press("z")
        await wait()
        check(
            "⌘Z is about the sheet in the window",
            texts[0].count < 3 && sheets.opened[0].entries.count == 3, "\(texts)")
        press("o")
        await wait(0.3)
        check("⌘O opens the list of sheets", sheets.list?.rows.count == 2)
        press("o")
        await wait(0.3)
        check("⌘O closes it again", sheets.list == nil)
        press("k")
        await wait(0.3)
        check("⌘K opens the keypad", sheets.keypad.isOpen)
    }

    /// The menu with this name, as it is when it opens
    private static func menu(_ names: String...) -> NSMenu? {
        var menu = NSApp.mainMenu
        for name in names {
            menu = menu?.item(withTitle: name)?.submenu
            menu.map { $0.delegate?.menuNeedsUpdate?($0) }
        }
        return menu
    }

    /// The first item that begins like this
    private static func item(_ name: String, in menu: NSMenu?) -> NSMenuItem? {
        menu?.items.first { $0.title.hasPrefix(name) }
    }

    private static func isGray(_ name: String, in menu: NSMenu?) -> Bool {
        item(name, in: menu).map { !$0.isEnabled } ?? false
    }

    private static func choose(_ name: String, in menu: NSMenu?) async {
        guard let menu, let item = item(name, in: menu), item.isEnabled else {
            return check("one can choose \(name)", false, "\(menu?.items.map(\.title) ?? [])")
        }
        menu.performActionForItem(at: menu.index(of: item))
        await wait()
    }

    private static func inserting() async {
        press("n")
        await wait(0.3)
        let missing = KeypadKey.functions.flatMap { section in
            section.keys.filter { !$0.typed.isEmpty }.map(\.written).filter {
                item($0 + "  ", in: menu("Insert", section.title)) == nil
            }
        }
        check(
            "the menu Insert has all that the list of the keypad has", missing.isEmpty, "\(missing)"
        )
        check(
            "no name is on the sheet yet", isGray("On This Sheet", in: menu("Insert")),
            "\(String(describing: item("On This Sheet", in: menu("Insert"))))")
        await type("f(x)=")
        await choose("∛", in: menu("Insert", "Powers, Roots, Absolute Value"))
        await type("x")
        check("an item types where the cursor is", texts.first == "f(x)=∛x", "\(texts)")
        window?.firstResponder?.doCommand(by: #selector(NSResponder.insertNewline(_:)))
        await wait()
        await choose("f( )", in: menu("Insert", "On This Sheet"))
        await type("8")
        check(
            "the names of the sheet are there too", model.lines[safe: 1]?.resultText == "2",
            "\(texts)")
        await choose("Matrix…", in: menu("Insert", "Matrices"))
        check("Matrix… opens the squares for its size", model.matrixSizes != nil)
        model.closeMatrixSizes()
        await choose("N( )", in: menu("Insert", "Distributions"))
        await type("100,15")
        check(
            "a distribution is a line of its own",
            Array(texts.prefix(3)) == ["f(x)=∛x", "f(8)", "X~N(100,15)"] && model.isRandom(2),
            "\(texts)")
        let parts = menu("Insert")?.items.split { $0.isSeparatorItem }.map { $0.map(\.title) }
        check(
            "and lines divide the menu as the topics belong together",
            parts == KeypadKey.parts.map { $0.map(\.title) } + [["On This Sheet"]],
            "\(String(describing: parts))")
    }

    private static func copying() async {
        window?.firstResponder?.doCommand(by: #selector(NSResponder.insertNewline(_:)))
        await type("1/3+1/4")
        await choose("Copy 7/12", in: menu("Edit"))
        check("Edit copies the exact number", pasted == "7/12", pasted)
        await choose("0.58", in: menu("Edit", "Copy Rounded"))
        check("and rounded ones", pasted == "0.58", pasted)
        await choose("Copy as LaTeX", in: menu("Edit"))
        check("and the whole line", pasted.hasPrefix("\\frac{1}{3}"), pasted)
        window?.firstResponder?.doCommand(by: #selector(NSResponder.insertNewline(_:)))
        await wait()
        let ways = ["Copy Rounded", "Copy as Picture", "Copy as Word Equation", "Copy as LaTeX"]
        check(
            "an empty line has nothing to copy", ways.allSatisfy { isGray($0, in: menu("Edit")) },
            "\(ways.filter { !isGray($0, in: menu("Edit")) })")
        sheets.show(sheets.opened[0])
        await wait(0.3)
    }

    private static func isOpen(_ title: String) -> Bool {
        NSApp.windows.contains { $0.title == title && $0.isVisible }
    }

    /// Help opens a window, and its last topic has every shortcut of the menus.
    private static func helping() async {
        await choose(HelpTopic.shortcuts, in: menu("Help"))
        await wait(0.3)
        check(
            "Help opens its window, here with the shortcuts",
            isOpen("What You Can Write") && app.help.topic == HelpTopic.shortcuts,
            "\(NSApp.windows.map(\.title))")
        await choose("What You Can Write", in: menu("Help"))
        check("or with the first topic", app.help.topic == HelpTopic.all[0].title)

        let groups = HelpTopic.all.last!.groups
        func keys(_ groups: some Sequence<HelpTopic.Group>) -> Set<Substring> {
            Set(groups.flatMap(\.keys).flatMap { $0.keys.split(separator: " ") })
        }
        // Those of macOS, as Hide and Close, have another action. What is gray now has none.
        let inMenus = Set(
            allMenuItems.filter {
                !$0.keyEquivalent.isEmpty
                    && ($0.action == nil || $0.action == Selector(("menuAction:")))
            }.map { item in
                let marks: [(NSEvent.ModifierFlags, String)] = [
                    (.control, "⌃"), (.option, "⌥"), (.shift, "⇧"), (.command, "⌘"),
                ]
                return marks.filter { item.keyEquivalentModifierMask.contains($0.0) }.map(\.1)
                    .joined() + (item.keyEquivalent == "-" ? "−" : item.keyEquivalent.uppercased())
            }.map { Substring($0) })
        check(
            "no shortcut of a menu is missing there", inMenus.isSubset(of: keys(groups)),
            "\(inMenus.subtracting(keys(groups)))")
        let others = keys(groups.dropFirst()).subtracting(inMenus)
        check("and each of them is in a menu", others == ["⌘?", "⌘C", "Esc"], "\(others)")
    }

    /// While the small window has the keyboard, the menus are for its sheet.
    private static func quickCalc() async {
        let before = texts
        press("c", [.maskControl, .maskAlternate])
        await wait(0.3)
        check("⌃⌥C opens the small window, also from the menu Window", quick.isOpen)
        quick.model.paste("2^10")
        await wait()
        await choose("Show Keypad", in: menu("View"))
        check("the menus are for its sheet then", quick.model.keypad.isOpen)
        await choose("Hide Keypad", in: menu("View"))
        await choose("Undo", in: menu("Edit"))
        check(
            "also Undo", quick.model.entries.map(\.text) == [""] && texts == before,
            "\(quick.model.entries.map(\.text)), \(texts)")
        let gray = [
            isGray("Rename Sheet", in: menu("File")), isGray("Delete Sheet", in: menu("File")),
            isGray("Export Graph", in: menu("File")), isGray("Print", in: menu("File")),
            isGray("Export as PDF", in: menu("File")), isGray("Copy Graph", in: menu("Edit")),
            isGray("Zoom In", in: menu("View")), isGray("Zoom to Fit", in: menu("View")),
        ]
        check("what needs the large window is gray", !gray.contains(false), "\(gray)")
        press("c", [.maskControl, .maskAlternate])
        await wait(0.3)
        check("⌃⌥C closes it", !quick.isOpen)
        check(
            "and the menus are for the large window again",
            !isGray("Copy Graph", in: menu("Edit")) && !isGray("Zoom In", in: menu("View")))
    }

    /// Calc stays in the menu bar without a window.
    private static func closing() async {
        let (before, cursor) = (texts, model.cursor)
        window?.performClose(nil)
        await wait(0.5)
        check(
            "Calc goes on when its window is closed, and Help stays open",
            window?.isVisible != true && !sheets.hasWindow && isOpen("What You Can Write"))
        let gray = [
            isGray("Undo", in: menu("Edit")), isGray("Clear Sheet", in: menu("Edit")),
            isGray("Copy Graph", in: menu("Edit")), isGray("Hide Keypad", in: menu("View")),
            isGray("Add Table", in: menu("Math")), isGray("Rename Sheet", in: menu("File")),
        ]
        check("what the menus do to a sheet is gray then", !gray.contains(false), "\(gray)")
        _ = NSApp.delegate?.applicationShouldHandleReopen?(NSApp, hasVisibleWindows: false)
        await wait(0.5)
        check(
            "opened again, it has the same lines, and the cursor where it was",
            window?.isVisible == true && sheets.hasWindow && texts == before
                && model.cursor == cursor && cursor != nil,
            "\(window?.isVisible ?? false), \(sheets.hasWindow), \(texts), \(model.cursor as Any)")
        window?.makeKey()
        await type("=")
        check(
            "and one can type at once", texts != before && texts[1] == before[1] + "=", "\(texts)")
        await choose("Undo", in: menu("Edit"))
        check("with what can be undone", texts == before, "\(texts)")

        window?.performClose(nil)
        await wait(0.5)
        press("n")
        await wait(0.5)
        check(
            "⌘N opens the window with a new sheet", window?.isVisible == true && texts == [""],
            "\(texts)")
        sheets.show(sheets.opened[0])
        await wait(0.3)
    }

    private static func settings() async {
        let before = NSApp.windows.filter(\.isVisible).count
        await choose("Settings", in: NSApp.mainMenu?.items.first?.submenu)
        await wait(0.3)
        check(
            "⌘, opens the settings", NSApp.windows.filter(\.isVisible).count == before + 1,
            "\(NSApp.windows.filter(\.isVisible).map(\.title))")
        app.setShortcut(Shortcut(code: 49, flags: Shortcut.standard.flags, key: "Space"))
        await wait()
        check(
            "another shortcut is in the menu at once, or none for a key without a letter",
            item("Quick Calc", in: menu("Window"))?.keyEquivalent == "")
        app.setShortcut(.standard)
        app.setStaysOpen(false)
        await wait()
        check(
            "Calc remembers what the settings say",
            sheets.remembered.state.inMenuBar == false && sheets.remembered.state.shortcut == nil)
    }

    private static var allMenuItems: [NSMenuItem] {
        func all(_ menu: NSMenu?) -> [NSMenuItem] {
            (menu?.items ?? []).flatMap { [$0] + all($0.submenu) }
        }
        return all(NSApp.mainMenu)
    }

    private static var pasted: String { LineView.pasteboard.string(forType: .string) ?? "" }

    /// The search in the menu Help looks through the names of all items.
    private static func allItems() {
        let items = allMenuItems
        let found = items.filter { $0.title.localizedCaseInsensitiveContains("standard dev") }
        check(
            "the search in Help finds a function by what it does",
            found.contains { $0.title.hasPrefix("stdev( )") }, "\(found.map(\.title))")
        let keys = items.filter { !$0.keyEquivalent.isEmpty }.map {
            "\($0.keyEquivalentModifierMask.rawValue) \($0.keyEquivalent)"
        }
        check(
            "no shortcut is there twice", Set(keys).count == keys.count,
            "\(keys.filter { key in keys.filter { $0 == key }.count > 1 })")
    }
}

extension NSWindow {
    private static var leavesTraces = true

    /// From now on, nobody sees a window of this process nor can click in it, and macOS does not
    /// remember where it was.
    static func leaveNoTraces() {
        guard leavesTraces else { return }
        leavesTraces = false
        func replace(_ old: Selector, _ new: Selector) {
            guard let old = class_getInstanceMethod(self, old),
                let new = class_getInstanceMethod(self, new)
            else { return }
            method_exchangeImplementations(old, new)
        }
        replace(
            #selector(NSWindow.order(_:relativeTo:)), #selector(NSWindow.orderUnseen(_:relativeTo:))
        )
        replace(
            #selector(NSWindow.setFrameAutosaveName(_:)), #selector(NSWindow.forgetPlace(_:)))
    }

    @objc private func orderUnseen(_ place: OrderingMode, relativeTo other: Int) {
        alphaValue = 0
        ignoresMouseEvents = true
        orderUnseen(place, relativeTo: other)  // the one that it was exchanged with
    }

    @objc private func forgetPlace(_ name: FrameAutosaveName) -> Bool { true }
}
