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
            if arguments.contains("--snapshot") { exit(Snapshot.run(arguments) ? 0 : 1) }
            // Anything else, such as --help, does not open the window with the user's sheet.
            let unknown = arguments.dropFirst().first {
                $0.hasPrefix("--") && $0 != "--data-folder"
            }
            if let unknown {
                print(
                    "Calc does not know \(unknown), only --data-folder FOLDER, --self-test [PART…]"
                        + " and --snapshot FILE.png: see apps/mac/README.md")
                exit(2)
            }
            // A key that is held down repeats, as in x + xxx, and offers no accents such as é.
            UserDefaults.standard.register(defaults: ["ApplePressAndHoldEnabled": false])
            CalcApp.main()
        }
    }
}

struct CalcApp: App {
    @NSApplicationDelegateAdaptor(AppDelegate.self) private var delegate
    @StateObject private var sheets = Sheets(folder: Storage.folder(for: CommandLine.arguments))

    var body: some Scene {
        Window("Calc", id: "sheet") {
            MainView(sheets: sheets)
                .frame(minWidth: 380, minHeight: 420)
                .modifier(Known(to: delegate, sheets: sheets))
        }
        .windowStyle(.hiddenTitleBar)
        .defaultSize(width: 1180, height: 760)
        .commands { CalcCommands(sheets: sheets, model: sheets.current, keypad: sheets.keypad) }
    }
}

/// Gives the delegate the sheets, and a way to open the window again.
private struct Known: ViewModifier {
    let to: AppDelegate
    let sheets: Sheets
    @Environment(\.openWindow) private var openWindow

    func body(content: Content) -> some View {
        content.onAppear {
            to.sheets = sheets
            to.openWindow = { openWindow(id: "sheet") }
        }
    }
}

final class AppDelegate: NSObject, NSApplicationDelegate {
    weak var sheets: Sheets?
    var openWindow: (() -> Void)?

    enum Answer { case stay, copyAndQuit, quit }
    /// Asks what to do about sheets that cannot be saved; the self-test answers itself.
    var ask: @MainActor (_ unsaved: [SheetModel]) -> Answer = AppDelegate.alert

    // One window: closing it quits, as Calculator does. The sheets are saved on the way.
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }

    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        guard let sheets else { return .terminateNow }
        let unsaved = sheets.saveBeforeQuitting()
        guard !unsaved.isEmpty else { return .terminateNow }
        switch ask(unsaved) {
        case .stay:
            sheets.show(unsaved[0])
            onMain { [weak self] in self?.openWindow?() }  // it can be closed already
            return .terminateCancel
        case .copyAndQuit:
            unsaved[0].copy(unsaved.map(\.allLines).joined(separator: "\n\n"))
        case .quit: break
        }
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
                if let place { openList(geometry[place], in: window, theme) }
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

    /// The list that a button opened: there is one at most.
    @ViewBuilder private func openList(_ button: CGRect, in size: CGSize, _ theme: Theme)
        -> some View
    {
        if let list = model.formulas, list.sheet != nil {
            OpenList(button: button, press: model.pressInFormulas, close: model.closeFormulas) {
                FormulaListView(
                    model: model, list: list, theme: theme,
                    width: size.width - 2 * OpenListPlace.margin)
            }
        } else if let list = model.distributions {
            OpenList(
                button: button, press: model.pressInDistributions, close: model.closeDistributions
            ) {
                DistributionListView(model: model, list: list, theme: theme)
            }
        } else if let sizes = model.matrixSizes {
            OpenList(
                button: button, press: model.pressInMatrixSizes, close: model.closeMatrixSizes
            ) {
                MatrixSizesView(model: model, sizes: sizes, theme: theme)
            }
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

struct CalcCommands: Commands {
    let sheets: Sheets
    @ObservedObject var model: SheetModel
    @ObservedObject var keypad: Keypad

    var body: some Commands {
        CommandGroup(replacing: .newItem) {
            Button("New Sheet") { sheets.newSheet() }.keyboardShortcut("n", modifiers: .command)
            Button("Open Sheet…") { sheets.toggleList() }
                .keyboardShortcut("o", modifiers: .command)
            Divider()
            Button("Rename Sheet…") { sheets.startRenaming() }
            Button("Duplicate Sheet") { sheets.duplicate() }
            Button("Delete Sheet") { sheets.delete() }
        }
        CommandGroup(replacing: .importExport) {
            Button("Export Graph…") { model.exportGraph() }
        }
        CommandGroup(replacing: .undoRedo) {
            Button(model.undoName.map { "Undo \($0)" } ?? "Undo") { model.undo() }
                .keyboardShortcut("z", modifiers: .command)
                .disabled(model.undoName == nil)
            Button(model.redoName.map { "Redo \($0)" } ?? "Redo") { model.redo() }
                .keyboardShortcut("z", modifiers: [.command, .shift])
                .disabled(model.redoName == nil)
        }
        CommandGroup(after: .pasteboard) {
            Divider()
            Button("Copy Graph") { model.copyGraph() }
                .keyboardShortcut("c", modifiers: [.command, .shift])
            Divider()
            Button("Clear Sheet") { model.clear() }
        }
        CommandMenu("Math") {
            Button("Add Derivative") { model.addDerivative() }
                .keyboardShortcut("d", modifiers: .command)
                .disabled(model.curveSource == nil)
            Button(model.areaIsProbability ? "Add Probability" : "Add Integral") { model.addArea() }
                .keyboardShortcut("i", modifiers: .command)
                .disabled(model.areaSource == nil)
            Button("Add Table") { model.addTable() }
                .keyboardShortcut("t", modifiers: .command)
            Button("Add Statistics") { model.addStatistics() }
                .disabled(model.statisticsSource == nil)
            Divider()
            Menu("Add Distribution") {
                ForEach(DistributionName.all, id: \.title) { name in
                    Button(name.title) { model.addDistribution(name.kind) }
                }
            }
        }
        CommandGroup(before: .toolbar) {
            Button("Zoom In") { model.zoom(by: 1.5) }.keyboardShortcut("+", modifiers: .command)
            Button("Zoom Out") { model.zoom(by: 1 / 1.5) }
                .keyboardShortcut("-", modifiers: .command)
            Button("Standard View") { model.standardView() }
                .keyboardShortcut("0", modifiers: .command)
            Button("Zoom to Fit") { model.zoomToFit() }
                .keyboardShortcut("0", modifiers: [.command, .option])
            Divider()
            HidingCommands(
                model: model, drawing: model.drawnSource,
                hidden: model.isHidden(model.drawnSource),
                shortcut: KeyboardShortcut("h", modifiers: [.command, .shift]))
            Toggle(
                "Connect the Points",
                isOn: Binding(
                    get: { model.isConnected(model.drawnSource) },
                    set: { _ in model.drawnSource.map(model.connectPoints) })
            )
            .disabled(model.drawnSource?.column == nil)
            Divider()
            Button(keypad.isOpen ? "Hide Keypad" : "Show Keypad") { model.toggleKeypad() }
                .keyboardShortcut("k", modifiers: .command)
            Divider()
            Picker(
                "Angles", selection: Binding(get: { model.degrees }, set: { model.setDegrees($0) })
            ) {
                Text("Radians").tag(false)
                Text("Degrees").tag(true)
            }
            Divider()
        }
    }
}
