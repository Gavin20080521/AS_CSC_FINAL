// Calc, the Mac app (docs/07-mac-app.md): a sheet on the left, its graph on the right, and the menus.
import AppKit
import SwiftUI

// With the macOS 27 SDK, @State is a macro whose plugin only Xcode has; this name avoids it.
typealias LocalState = SwiftUI.State

@main
enum Main {
    static func main() {
        MainActor.assumeIsolated {
            let arguments = CommandLine.arguments
            if let i = arguments.firstIndex(of: "--self-test") {
                exit(SelfTest.run(Array(arguments[(i + 1)...])) ? 0 : 1)
            }
            if let i = arguments.firstIndex(of: "--self-test-keys"), i + 1 < arguments.count {
                exit(RealKeys.run(URL(fileURLWithPath: arguments[i + 1])) ? 0 : 1)
            }
            if arguments.contains("--snapshot") { exit(Snapshot.run(arguments) ? 0 : 1) }
            if arguments.contains("--self-test-app") { AppScript.start() }
            // Anything else, such as --help, does not open the window with the user's sheet.
            let unknown = arguments.dropFirst().first {
                $0.hasPrefix("--") && !["--data-folder", "--self-test-app"].contains($0)
            }
            if let unknown {
                print(
                    "Calc does not know \(unknown), only --data-folder FOLDER, --self-test [PART…]"
                        + " and --snapshot FILE.png: see apps/mac/README.md")
                exit(2)
            }
            guard OneCalc.start(in: Storage.folder(for: arguments)) else { exit(0) }
            // A key that is held down repeats, as in x + xxx, and offers no accents such as é.
            UserDefaults.standard.register(defaults: ["ApplePressAndHoldEnabled": false])
            CalcApp.main()
        }
    }
}

struct CalcApp: App {
    @NSApplicationDelegateAdaptor(AppDelegate.self) private var delegate

    var body: some Scene {
        Window("Calc", id: AppDelegate.Place.sheet.rawValue) {
            MainView(sheets: delegate.sheets)
                .frame(minWidth: 380, minHeight: 420)
                .onAppear { onMain { delegate.sheets.windowOpened() } }
        }
        .windowStyle(.hiddenTitleBar)
        .defaultSize(width: 1180, height: 760)
        .opensWhenAsked()
        .commands { CalcCommands(app: delegate) }
        Window("What You Can Write", id: AppDelegate.Place.help.rawValue) {
            HelpView(help: delegate.help) { saved in
                delegate.sheets.open(saved)
                delegate.openLargeWindow()
            }
            .frame(minWidth: 640, minHeight: 360)
        }
        .defaultSize(width: 920, height: 620)
        .commandsRemoved()  // it is in the menu Help, and not in Window too
        Settings { SettingsView(app: delegate, remembered: delegate.sheets.remembered) }
    }
}

extension Scene {
    /// The delegate opens the window: not if macOS has started Calc at login. On macOS 14 it opens by
    /// itself.
    fileprivate func opensWhenAsked() -> some Scene {
        if #available(macOS 15.0, *) {
            return defaultLaunchBehavior(.suppressed).restorationBehavior(.disabled)
        }
        return self
    }
}

/// It has all that the windows show, and says when they are open. Calc stays in the menu bar without
/// a window, so that ⌃⌥C works in every app; then it is not in the Dock.
@MainActor
final class AppDelegate: NSObject, NSApplicationDelegate {
    /// The one of the running app: NSApp.delegate is one of SwiftUI's, which passes calls on.
    private(set) static weak var shared: AppDelegate?
    let sheets: Sheets
    let quick: QuickCalc
    let help = HelpState()
    /// The self-test watches the sheets from the start.
    static var began: (AppDelegate) -> Void = { _ in }
    /// Then there is no icon in the menu bar, no shortcut for all apps, and nothing comes to the
    /// front.
    static let isTest = CommandLine.arguments.contains {
        $0.hasPrefix("--self-test") || $0 == "--snapshot"
    }

    enum Place: String { case sheet, help }
    /// What SwiftUI has for this. The menus know it before there is a window (CalcCommands).
    var openWindow: ((Place) -> Void)?
    var openSettings: (() -> Void)?

    private var isQuitting = false
    private let hotKey = HotKey()
    private lazy var icon = MenuBarIcon(
        click: { [weak self] in self?.toggleQuickCalc() },
        choices: [
            .init(title: "Open Calc") { [weak self] in self?.openLargeWindow() },
            .init(title: "Settings…", key: ",") { [weak self] in self?.showSettings() },
            .init(title: "Quit Calc", key: "q") { NSApp.terminate(nil) },
        ])

    init(_ sheets: Sheets) {
        self.sheets = sheets
        quick = QuickCalc(sheets)
        super.init()
        quick.showLargeWindow = { [weak self] in self?.openLargeWindow() }
    }

    /// For the app: with the sheets of the user
    override convenience init() {
        self.init(Sheets(folder: Storage.folder(for: CommandLine.arguments)))
        AppDelegate.shared = self
        AppDelegate.began(self)
    }

    func applicationDidFinishLaunching(_ notification: Notification) {
        NotificationCenter.default.addObserver(
            forName: NSWindow.willCloseNotification, object: nil, queue: nil
        ) { [weak self] note in
            let closed = note.object.map { ObjectIdentifier($0 as AnyObject) }
            MainActor.assumeIsolated {
                guard let self else { return }
                if let window = self.sheets.keypad.window, closed == ObjectIdentifier(window) {
                    self.largeWindowClosed(window)
                }
                onMain { self.showInDock() }
            }
        }
        if !AppDelegate.isTest { OneCalc.watch { [weak self] in self?.openLargeWindow() } }
        useShortcut(true)
        setStaysOpen(staysOpen)
        if staysOpen && LoginItem.startedIt { showInDock() } else { openLargeWindow() }
    }

    // MARK: Windows

    private var staysOpen: Bool { sheets.remembered.state.staysOpen }

    private func toggleQuickCalc() {
        icon.closeMessage()
        quick.toggle()
    }

    func openLargeWindow() {
        // Calc can have stayed in the menu bar for days.
        if !sheets.hasWindow && OneCalc.isOutdated && !AppDelegate.isTest {
            return OneCalc.startNew { [weak self] in self?.showLargeWindow() }
        }
        showLargeWindow()
    }

    private func showLargeWindow() {
        icon.closeMessage()
        bringToFront { $0.openWindow?(.sheet) }
        if sheets.keypad.window?.isMiniaturized == true { sheets.keypad.window?.deminiaturize(nil) }
    }

    func showSettings() { bringToFront { $0.openSettings?() } }

    private func bringToFront(_ open: (AppDelegate) -> Void) {
        guard !AppDelegate.isTest else { return open(self) }
        NSApp.setActivationPolicy(.regular)
        open(self)
        NSApp.activate()
        // While Calc gets its icon in the Dock back, macOS can lose that it is to come to the front,
        // and its window stays behind others. Then Calc is opened once more, as from the Finder.
        onMain(after: 0.3) { [weak self] in
            guard let self, !NSApp.isActive else { return }
            askedAgain = Date()
            NSWorkspace.shared.openApplication(at: Bundle.main.bundleURL, configuration: .init())
        }
    }
    private var askedAgain = Date.distantPast

    private func largeWindowClosed(_ window: NSWindow) {
        guard !isQuitting else { return }
        sheets.windowClosed()
        guard staysOpen else {
            // Help and the settings would keep Calc open.
            for other in NSApp.windows
            where other !== window && other.isVisible && other.canBecomeMain {
                other.close()
            }
            return
        }
        guard icon.isShown, sheets.remembered.state.saidItStays != true else { return }
        sheets.remembered.state.saidItStays = true
        let keys = sheets.remembered.state.quickShortcut.text
        icon.say(
            "Calc is still here",
            "Click √x\(keys.isEmpty ? "" : " or press \(keys)") for a quick calculation. "
                + "A right click has Open Calc and Quit Calc.")
    }

    /// While no window is open, Calc is only in the menu bar.
    private func showInDock() {
        guard !AppDelegate.isTest else { return }
        let hasWindow = NSApp.windows.contains {
            $0.canBecomeMain && ($0.isVisible || $0.isMiniaturized)
        }
        let policy: NSApplication.ActivationPolicy =
            hasWindow || !staysOpen ? .regular : .accessory
        if NSApp.activationPolicy() != policy { NSApp.setActivationPolicy(policy) }
    }

    /// A click on the icon in the Dock, or Calc is opened while it is open already.
    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows: Bool) -> Bool {
        // Calc asked for it itself a moment ago, only to come to the front.
        let isOwn = -askedAgain.timeIntervalSinceNow < 2
        askedAgain = .distantPast
        if isOwn { NSApp.activate() } else { openLargeWindow() }
        return false
    }

    // MARK: What the settings change

    /// Quick Calc opens in every app. While one types another shortcut, it does not.
    func useShortcut(_ on: Bool) {
        guard !AppDelegate.isTest else { return }
        hotKey.set(on ? sheets.remembered.state.quickShortcut : nil) { [weak self] in
            self?.toggleQuickCalc()
        }
    }

    func setShortcut(_ shortcut: Shortcut) {
        sheets.remembered.state.shortcut = shortcut == .standard ? nil : shortcut
        icon.shortcut = shortcut
        useShortcut(true)
    }

    /// Calc stays in the menu bar when its window is closed, or it quits then.
    func setStaysOpen(_ on: Bool) {
        if on != staysOpen { sheets.remembered.state.inMenuBar = on ? nil : false }
        icon.shortcut = sheets.remembered.state.quickShortcut
        if !AppDelegate.isTest { icon.isShown = on }
    }

    // MARK: Quitting

    enum Answer { case stay, copyAndQuit, quit }
    /// Asks what to do about sheets that cannot be saved; the self-test answers itself.
    var ask: @MainActor (_ unsaved: [SheetModel]) -> Answer = AppDelegate.alert

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool {
        !staysOpen
    }

    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        let unsaved = sheets.saveBeforeQuitting() + quick.saveBeforeQuitting()
        switch unsaved.isEmpty ? .quit : ask(unsaved) {
        case .stay:
            if unsaved[0].hasGraph {
                sheets.show(unsaved[0])
                onMain { [weak self] in self?.openLargeWindow() }  // it can be closed already
            } else {
                quick.open()
            }
            return .terminateCancel
        case .copyAndQuit:
            unsaved[0].copy(unsaved.map(\.allLines).joined(separator: "\n\n"))
        case .quit: break
        }
        isQuitting = true
        return .terminateNow
    }

    @MainActor private static func alert(_ unsaved: [SheetModel]) -> Answer {
        let alert = NSAlert()
        alert.alertStyle = .warning
        alert.messageText =
            unsaved.count == 1
            ? "Calc cannot save this sheet" : "Calc cannot save \(unsaved.count) sheets"
        alert.informativeText =
            "\(unsaved[0].saveFailure ?? "")\n\nIf you quit now, your last changes are lost."
        alert.addButton(withTitle: "Cancel")
        alert.addButton(withTitle: "Copy All Lines and Quit")
        alert.addButton(withTitle: "Quit Anyway").hasDestructiveAction = true
        NSApp.activate()  // Calc can be only in the menu bar
        switch alert.runModal() {
        case .alertSecondButtonReturn: return .copyAndQuit
        case .alertThirdButtonReturn: return .quit
        default: return .stay
        }
    }
}

/// A sheet and its graph.
struct ContentView: View {
    let sheets: Sheets
    @ObservedObject var model: SheetModel
    @ObservedObject private var keypad: Keypad
    /// Light or dark for pictures; nil follows the system.
    let dark: Bool?
    @Environment(\.colorScheme) private var colorScheme

    init(sheets: Sheets, model: SheetModel, dark: Bool?) {
        self.sheets = sheets
        self.model = model
        keypad = model.keypad
        self.dark = dark
    }

    /// Narrower windows show the sheet above the graph.
    static let sideBySideWidth: CGFloat = 700

    static func sheetWidth(for width: CGFloat) -> CGFloat {
        min(max((width * 0.36).rounded(), 340), 480)
    }
    /// How much room the list of functions has. If the sheet is beside the graph, its lines stay in
    /// sight.
    static func functionsWidth(for width: CGFloat) -> CGFloat {
        let sheet = width >= sideBySideWidth ? sheetWidth(for: width) + 1 : 0
        return width - sheet - 2 * OpenListPlace.margin
    }
    /// Over the graph: a half, or more if the keypad leaves only a few lines of the sheet then.
    static func sheetHeight(for height: CGFloat) -> CGFloat {
        max(height * 0.5, min(190, height - 100)).rounded()
    }

    var body: some View {
        let theme = Theme(dark: dark ?? (colorScheme == .dark))
        GeometryReader { geometry in
            let window = geometry.size
            let keys = keypad.isOpen ? KeypadLayout(keypad, in: window) : nil
            let size = CGSize(
                width: window.width, height: max(0, window.height - (keys?.size.height ?? 0)))
            VStack(spacing: 0) {
                panes(size, theme)
                    .frame(width: size.width, height: size.height)
                    .overlay {
                        if keypad.showsFunctions, let key = keys?.frame(of: .functions) {
                            functionList(over: key.offsetBy(dx: 0, dy: size.height), size, theme)
                        }
                    }
                    .overlay(alignment: .bottomLeading) {
                        KeypadToggle(isOpen: keypad.isOpen, theme: theme) { model.toggleKeypad() }
                    }
                if let keys { KeypadView(model: model, layout: keys, theme: theme) }
            }
            .overlayPreferenceValue(OpenListPlace.self) { place in
                if let place {
                    OpenedList(
                        model: model, button: geometry[place],
                        width: window.width - 2 * OpenListPlace.margin, theme: theme)
                }
            }
        }
        .ignoresSafeArea()
        .background(shortcuts)
        .background(KeypadWindow(keypad: keypad))
    }

    /// The keys of the keypad stay free: they type, and close the list.
    private func functionList(over key: CGRect, _ size: CGSize, _ theme: Theme) -> some View {
        OpenList(button: key, press: model.pressInFunctions, close: keypad.closeFunctions) {
            FunctionListView(
                model: model, theme: theme,
                space: CGSize(
                    width: ContentView.functionsWidth(for: size.width),
                    height: size.height - 2 * OpenListPlace.margin))
        }
    }

    private func panes(_ size: CGSize, _ theme: Theme) -> some View {
        Group {
            if size.width >= ContentView.sideBySideWidth {
                let width = ContentView.sheetWidth(for: size.width)
                HStack(spacing: 0) {
                    SheetView(
                        model: model, theme: theme, width: width,
                        covered: KeypadToggle.height(isOpen: keypad.isOpen))
                    theme.majorGrid.frame(width: 1)
                    graph(theme)
                }
            } else {
                VStack(spacing: 0) {
                    SheetView(model: model, theme: theme, width: size.width)
                        .frame(height: ContentView.sheetHeight(for: size.height))
                    theme.majorGrid.frame(height: 1)
                    graph(theme)
                }
            }
        }
    }

    private func graph(_ theme: Theme) -> some View {
        GraphView(
            sheets: sheets, model: model, viewport: model.viewport, points: model.points,
            theme: theme)
    }

    /// Keys of the View menu that work in the window too: ⌘= is ⌘+ without Shift.
    private var shortcuts: some View {
        Group {
            Button("") { model.zoom(by: 1.5) }.keyboardShortcut("=", modifiers: .command)
            Button("") { model.zoom(by: 1.5) }.keyboardShortcut("+", modifiers: .command)
            Button("") { model.zoom(by: 1 / 1.5) }.keyboardShortcut("-", modifiers: .command)
            Button("") { model.standardView() }.keyboardShortcut("0", modifiers: .command)
            Button("") { model.zoomToFit() }.keyboardShortcut("0", modifiers: [.command, .option])
        }
        .hidden()
    }
}
