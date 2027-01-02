// `Calc --snapshot picture.png [--size 1180x760] [--dark] [--degrees] [--lines lines.txt]
// [--hide N,N…] [--focus N [--type KEYS]] [--formulas N,K] [--distributions K] [--matrix]
// [--hover X,Y] [--pin X,Y] [--click X,Y] [--keypad numbers|letters|functions] [--axes X,Y]
// [--sheets FOLDER [--rename | --delete]] [--page | --print] [--quick lines.txt]`
// draws the window into a PNG file without showing it: for the pictures in the docs, and to look at
// the window without a screen. If the file of --lines ends with .json, it is a saved sheet, with its
// sliders and so on. --hide hides lines on the graph, as a click on their dots does; --focus gives
// line N (from 0) the cursor; --type then types KEYS one by one, where ← → ↑ ↓ ⇥ ⌫ ⏎ are those keys,
// ⇧ is for the arrow behind it, and ⌘D ⌘I ⌘T ⌘Z are those commands; --formulas opens the list of
// "Fit a Curve" under the table in line N, with formula K chosen; --distributions opens the list of
// distributions, with the pointer on number K; --matrix opens the squares of the button Matrix;
// --hover puts the pointer over the point (X, Y) of the graph; --click clicks there; --pin fixes the
// label of the marked point nearest to (X, Y), as a click on it does; --keypad opens the keypad, with
// its letters or its list of functions; --axes names the axes; --sheets opens the list of the sheets
// that Calc has saved in FOLDER, and --rename or --delete does that with the one in the window;
// --print writes the pages that Calc prints, on US Letter, into a PDF file;
// --page draws only the graph, as it is copied for a page, and also into a PDF file if the name of
// the file ends with .pdf; --quick draws the small window with other lines instead, while the sheet
// is in the large one, and the lists that reach beyond it. `--snapshot picture.png
// --help-topic TOPIC [--search WORDS] [--size …] [--dark]` draws the window "What You Can Write", and
// `--snapshot picture.png --settings [--dark]` the settings.
import AppKit
import SwiftUI

@MainActor
enum Snapshot {
    static func run(_ arguments: [String]) -> Bool {
        func value(_ name: String) -> String? {
            guard let i = arguments.firstIndex(of: name), i + 1 < arguments.count else {
                return nil
            }
            return arguments[i + 1]
        }
        guard let output = value("--snapshot") else {
            print("--snapshot needs the name of a PNG file")
            return false
        }
        let numbers = (value("--size") ?? "1180x760").split(separator: "x").compactMap {
            Double($0)
        }
        let size =
            numbers.count == 2
            ? CGSize(width: numbers[0], height: numbers[1]) : CGSize(width: 1180, height: 760)
        let dark = arguments.contains("--dark")
        var texts: [String]?
        var saved: SavedSheet?
        if let file = value("--lines") {
            guard let text = try? String(contentsOfFile: file, encoding: .utf8) else {
                print("Cannot read \(file)")
                return false
            }
            if file.hasSuffix(".json") {
                saved = try? JSONDecoder().decode(SavedSheet.self, from: Data(text.utf8))
                guard saved != nil else {
                    print("\(file) is no saved sheet")
                    return false
                }
            } else {
                texts = text.split(separator: "\n", omittingEmptySubsequences: false)
                    .map(String.init)
            }
        }

        setvbuf(stdout, nil, _IOLBF, 0)
        Offscreen.checkSession()
        let activity = Offscreen.stayAwake("Calc draws a picture of its window")
        defer { ProcessInfo.processInfo.endActivity(activity) }
        NSApplication.shared.setActivationPolicy(.prohibited)
        let sheets =
            value("--sheets").map { Sheets(folder: URL(fileURLWithPath: $0, isDirectory: true)) }
            ?? Sheets(SheetModel(storage: nil, texts: texts, saved: saved))
        let quick = value("--quick").map { _ in QuickCalc(sheets) }
        let model = quick?.model ?? sheets.current
        if let text = value("--quick").flatMap({ try? String(contentsOfFile: $0, encoding: .utf8) })
        {
            model.paste(text)
        }
        model.dropFocusRequest()
        if arguments.contains("--degrees") { model.setDegrees(true) }
        if let names = value("--axes")?.components(separatedBy: ","), names.count == 2 {
            model.setName(of: .x, names[0])
            model.setName(of: .y, names[1])
        }
        for i in value("--hide")?.split(separator: ",").compactMap({ Int($0) }) ?? []
        where model.entries.indices.contains(i) {
            model.toggleHidden(model.entries[i].id)
        }
        if let n = value("--focus").flatMap({ Int($0) }), model.entries.indices.contains(n) {
            let entry = model.entries[n]
            model.requestFocus(entry.id, caret: entry.table == nil ? .end : .start)
        }
        let window =
            quick?.makePanel(dark: dark)
            ?? NSWindow(
                contentRect: NSRect(origin: .zero, size: size),
                styleMask: [.titled, .closable, .miniaturizable, .resizable, .fullSizeContentView],
                backing: .buffered, defer: false)
        window.isReleasedWhenClosed = false
        window.appearance = NSAppearance(named: dark ? .darkAqua : .aqua)
        if let topic = value("--help-topic") {
            let help = HelpState()
            help.topic = topic
            help.search = value("--search") ?? ""
            let host = NSHostingView(rootView: HelpView(help: help, dark: dark) { _ in })
            window.contentView = host
            window.setContentSize(size)
            Offscreen.settle(host, 1)
            return save(host, as: output)
        }
        if arguments.contains("--settings") {
            let host = NSHostingView(
                rootView: SettingsView(app: AppDelegate(sheets), remembered: sheets.remembered))
            window.contentView = host
            window.title = "Calc Settings"
            window.setContentSize(host.fittingSize)
            Offscreen.settle(host, 0.5)
            return save(host, as: output)
        }
        window.titlebarAppearsTransparent = true
        window.titleVisibility = .hidden
        if quick == nil {
            window.contentView = NSHostingView(rootView: MainView(sheets: sheets, dark: dark))
        }
        let host = window.contentView!
        if quick == nil || value("--size") != nil { window.setContentSize(size) }
        Offscreen.settle(host, 0.8)
        let commands: [Character: Selector] = [
            "←": #selector(NSResponder.moveLeft(_:)), "→": #selector(NSResponder.moveRight(_:)),
            "↑": #selector(NSResponder.moveUp(_:)), "↓": #selector(NSResponder.moveDown(_:)),
            "⇥": #selector(NSResponder.insertTab(_:)),
            "⌫": #selector(NSResponder.deleteBackward(_:)),
            "⏎": #selector(NSResponder.insertNewline(_:)),
        ]
        let withShift: [Character: Selector] = [
            "←": #selector(NSResponder.moveLeftAndModifySelection(_:)),
            "→": #selector(NSResponder.moveRightAndModifySelection(_:)),
            "↑": #selector(NSResponder.moveUpAndModifySelection(_:)),
            "↓": #selector(NSResponder.moveDownAndModifySelection(_:)),
        ]
        let withCommand: [Character: () -> Void] = [
            "D": { model.addDerivative() }, "I": { model.addArea() }, "Z": { model.undo() },
            "T": { model.addTable() },
        ]
        var before: Character = " "
        for key in value("--type") ?? "" {
            defer { before = key }
            // A line, a table, or the field over a cell of it
            guard !"⇧⌘".contains(key), let view = window.firstResponder else { continue }
            if before == "⌘" {
                withCommand[key]?()
                Offscreen.settle(host, 0.3)
            } else if let command = (before == "⇧" ? withShift : commands)[key] {
                view.doCommand(by: command)
            } else if let input = view as? NSTextInputClient {
                input.insertText(
                    String(key), replacementRange: NSRange(location: NSNotFound, length: 0))
            } else {
                view.insertText(String(key))
            }
            Offscreen.settle(host, 0.05)
        }
        if value("--type") != nil { Offscreen.settle(host, 1) }
        if let keypad = value("--keypad") {
            model.toggleKeypad()
            if keypad == "letters" { model.keypad.page = .letters }
            if keypad == "functions" { model.keypad.showsFunctions = true }
            Offscreen.settle(host, 0.5)
        }
        if let numbers = value("--formulas")?.split(separator: ",").compactMap({ Int($0) }),
            numbers.count == 2, let table = model.entries[safe: numbers[0]]
        {
            model.showFormulas(table.id)
            Offscreen.settle(host, 1)
            model.selectFormula(numbers[1])
            Offscreen.settle(host, 0.3)
        }
        if let k = value("--distributions").flatMap({ Int($0) }) {
            model.showDistributions()
            model.selectDistribution(k)
            Offscreen.settle(host, 0.5)
        }
        if let folder = value("--sheets") {
            sheets.trash = { file in  // not that of the user
                let place = URL(fileURLWithPath: "\(folder)/\(file.lastPathComponent)")
                try FileManager.default.moveItem(at: file, to: place)
                return place
            }
            sheets.openList()
            if arguments.contains("--rename") { sheets.startRenaming() }
            if arguments.contains("--delete") { sheets.delete() }
            Offscreen.settle(host, 0.5)
        }
        if arguments.contains("--matrix") {
            model.showMatrixSizes()
            Offscreen.settle(host, 0.5)
        }
        if let point = value("--pin")?.split(separator: ",").compactMap({ Double($0) }),
            point.count == 2, let graph = Offscreen.views(GraphEventView.self, in: host).first
        {
            let size = graph.bounds.size
            let at = model.viewport.plane.point(point[0], point[1], in: size)
            if let mark = model.points.mark(
                near: at, of: model, plane: model.viewport.plane, size: size, within: 40)
            {
                model.points.togglePin(mark)
                Offscreen.settle(host, 0.3)
            }
        }
        if let point = value("--click")?.split(separator: ",").compactMap({ Double($0) }),
            point.count == 2, let graph = Offscreen.views(GraphEventView.self, in: host).first
        {
            let at = model.viewport.plane.point(point[0], point[1], in: graph.bounds.size)
            func event(_ type: NSEvent.EventType) -> NSEvent {
                NSEvent.mouseEvent(
                    with: type, location: graph.convert(at, to: nil), modifierFlags: [],
                    timestamp: 0, windowNumber: window.windowNumber, context: nil, eventNumber: 0,
                    clickCount: 1, pressure: 1)!
            }
            graph.mouseDown(with: event(.leftMouseDown))
            graph.mouseUp(with: event(.leftMouseUp))
            Offscreen.settle(host, 0.5)
        }
        if let point = value("--hover")?.split(separator: ",").compactMap({ Double($0) }),
            point.count == 2, let graph = Offscreen.views(GraphEventView.self, in: host).first
        {
            graph.hover?.location = model.viewport.plane.point(
                point[0], point[1], in: graph.bounds.size)
            Offscreen.settle(host, 0.3)
        }
        if arguments.contains("--print") {
            let pages = PrintedSheet(model, paper: CGSize(width: 612, height: 792)).pdf()
            return (try? pages.write(to: URL(fileURLWithPath: output))) != nil
        }
        if arguments.contains("--page") {
            do {
                try model.saveGraph(to: URL(fileURLWithPath: output))
                return true
            } catch {
                print("Cannot write \(output): \(error.localizedDescription)")
                return false
            }
        }
        if quick != nil { return save(window, as: output) }
        return save(host, as: output)
    }

    /// The window of this view as a PNG file
    private static func save(_ host: NSView, as output: String) -> Bool {
        let frame = host.superview ?? host  // with the title bar and its buttons
        guard let picture = frame.bitmapImageRepForCachingDisplay(in: frame.bounds) else {
            return false
        }
        frame.cacheDisplay(in: frame.bounds, to: picture)
        drawLists(of: host, in: frame, picture)
        return save(picture, as: output)
    }

    /// The same, with the lists that have windows of their own beside it, on gray
    private static func save(_ window: NSWindow, as output: String) -> Bool {
        let windows = [window] + (window.childWindows ?? [])
        let area = windows.map(\.frame).reduce(window.frame) { $0.union($1) }
            .insetBy(dx: -20, dy: -20)
        guard
            let picture = NSBitmapImageRep(
                bitmapDataPlanes: nil, pixelsWide: Int(area.width * 2),
                pixelsHigh: Int(area.height * 2), bitsPerSample: 8, samplesPerPixel: 4,
                hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: 0,
                bitsPerPixel: 0)
        else { return false }
        picture.size = area.size
        NSGraphicsContext.saveGraphicsState()
        NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: picture)
        NSColor.gray.setFill()
        CGRect(origin: .zero, size: area.size).fill()
        for window in windows {
            guard let view = window.contentView?.superview ?? window.contentView,
                let drawn = view.bitmapImageRepForCachingDisplay(in: view.bounds)
            else { continue }
            view.cacheDisplay(in: view.bounds, to: drawn)
            drawn.draw(in: window.frame.offsetBy(dx: -area.minX, dy: -area.minY))
        }
        NSGraphicsContext.restoreGraphicsState()
        return save(picture, as: output)
    }

    private static func save(_ picture: NSBitmapImageRep, as output: String) -> Bool {
        guard let png = picture.representation(using: .png, properties: [:]) else { return false }
        do {
            try png.write(to: URL(fileURLWithPath: output))
        } catch {
            print("Cannot write \(output): \(error.localizedDescription)")
            return false
        }
        return true
    }

    /// What is on glass, as the list in a sidebar, is only drawn on the screen: here it is added, with
    /// gray behind the chosen row.
    private static func drawLists(of host: NSView, in frame: NSView, _ picture: NSBitmapImageRep) {
        for list in Offscreen.views(NSTableView.self, in: host) {
            let marks = Offscreen.views(NSVisualEffectView.self, in: list)
            for mark in marks { mark.isHidden = true }  // they would be black
            let area = list.visibleRect
            guard let drawn = list.bitmapImageRepForCachingDisplay(in: area),
                let context = NSGraphicsContext(bitmapImageRep: picture)
            else { continue }
            list.cacheDisplay(in: area, to: drawn)
            func place(_ rect: NSRect, of view: NSView) -> NSRect {
                var place = view.convert(rect, to: frame)
                if frame.isFlipped { place.origin.y = frame.bounds.height - place.maxY }
                return place
            }
            NSGraphicsContext.saveGraphicsState()
            NSGraphicsContext.current = context
            NSColor.gray.withAlphaComponent(0.25).setFill()
            for mark in marks {
                NSBezierPath(
                    roundedRect: place(mark.bounds, of: mark), xRadius: 7, yRadius: 7
                ).fill()
            }
            drawn.draw(
                in: place(area, of: list), from: .zero, operation: .sourceOver, fraction: 1,
                respectFlipped: false, hints: nil)
            NSGraphicsContext.restoreGraphicsState()
        }
    }
}

/// Helpers for a window that is never shown.
@MainActor
enum Offscreen {
    /// While a window that is never shown is worked, keeps the Mac from sleeping when nobody uses
    /// it, and the app from App Nap: otherwise the timers that settle() waits for can stop for as
    /// long as the Mac sleeps (15 minutes once, when the self-test ran on a Mac left on battery).
    static func stayAwake(_ reason: String) -> NSObjectProtocol {
        ProcessInfo.processInfo.beginActivity(
            options: [.userInitiated, .latencyCritical], reason: reason)
    }

    /// In a sandbox or over ssh there can be no graphical session. Then macOS can end an app that
    /// opens a window, without a word, so this is said before.
    static func checkSession() {
        guard CGSessionCopyCurrentDictionary() == nil else { return }
        print("note  There is no graphical session here, so macOS may end Calc now")
    }

    /// Lets SwiftUI lay out and draw for a while.
    static func settle(_ view: NSView, _ seconds: Double) {
        view.layoutSubtreeIfNeeded()
        RunLoop.main.run(until: Date().addingTimeInterval(seconds))
        view.layoutSubtreeIfNeeded()
    }

    static func views<T: NSView>(_ type: T.Type, in view: NSView) -> [T] {
        var found: [T] = []
        if let view = view as? T { found.append(view) }
        for subview in view.subviews { found += views(type, in: subview) }
        return found
    }
}
