// Calc, the Mac app (docs/07-mac-app.md): the sheet on the left, the graph on the right.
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
            // A key that is held down repeats, as in x + xxx, and offers no accents such as é.
            UserDefaults.standard.register(defaults: ["ApplePressAndHoldEnabled": false])
            CalcApp.main()
        }
    }
}

struct CalcApp: App {
    @NSApplicationDelegateAdaptor(AppDelegate.self) private var delegate
    @StateObject private var model = SheetModel(
        storage: Storage(folder: Storage.folder(for: CommandLine.arguments)))

    var body: some Scene {
        Window("Calc", id: "sheet") {
            ContentView(model: model)
                .frame(minWidth: 380, minHeight: 420)
        }
        .windowStyle(.hiddenTitleBar)
        .defaultSize(width: 1180, height: 760)
        .commands { CalcCommands(model: model) }
    }
}

final class AppDelegate: NSObject, NSApplicationDelegate {
    // One window, one sheet: closing it quits, as Calculator does. The sheet is saved on the way.
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }
}

struct ContentView: View {
    @ObservedObject var model: SheetModel
    /// Light or dark for pictures; nil follows the system.
    var dark: Bool?
    @Environment(\.colorScheme) private var colorScheme

    /// Narrower windows show the sheet above the graph.
    static let sideBySideWidth: CGFloat = 700

    static func sheetWidth(for width: CGFloat) -> CGFloat {
        min(max((width * 0.36).rounded(), 340), 480)
    }

    var body: some View {
        let theme = Theme(dark: dark ?? (colorScheme == .dark))
        GeometryReader { geometry in
            let size = geometry.size
            if size.width >= ContentView.sideBySideWidth {
                let width = ContentView.sheetWidth(for: size.width)
                HStack(spacing: 0) {
                    SheetView(model: model, theme: theme, width: width)
                    theme.majorGrid.frame(width: 1)
                    GraphView(
                        model: model, viewport: model.viewport, points: model.points, theme: theme)
                }
            } else {
                VStack(spacing: 0) {
                    SheetView(model: model, theme: theme, width: size.width)
                        .frame(height: (size.height * 0.5).rounded())
                    theme.majorGrid.frame(height: 1)
                    GraphView(
                        model: model, viewport: model.viewport, points: model.points, theme: theme)
                }
            }
        }
        .ignoresSafeArea()
        .background(shortcuts)
    }

    /// Keys of the View menu that work in the window too: ⌘= is ⌘+ without Shift.
    private var shortcuts: some View {
        Group {
            Button("") { model.zoom(by: 1.5) }.keyboardShortcut("=", modifiers: .command)
            Button("") { model.zoom(by: 1.5) }.keyboardShortcut("+", modifiers: .command)
            Button("") { model.zoom(by: 1 / 1.5) }.keyboardShortcut("-", modifiers: .command)
            Button("") { model.standardView() }.keyboardShortcut("0", modifiers: .command)
            Button("") { model.fitCurves() }.keyboardShortcut("0", modifiers: [.command, .option])
        }
        .hidden()
    }
}

struct CalcCommands: Commands {
    @ObservedObject var model: SheetModel

    var body: some Commands {
        CommandGroup(replacing: .newItem) {}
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
            Button("Clear Sheet") { model.clear() }
        }
        CommandMenu("Math") {
            Button("Add Derivative") { model.addDerivative() }
                .keyboardShortcut("d", modifiers: .command)
                .disabled(model.curveSource == nil)
            Button("Add Integral") { model.addIntegral() }
                .keyboardShortcut("i", modifiers: .command)
                .disabled(model.curveSource == nil)
        }
        CommandGroup(before: .toolbar) {
            Button("Zoom In") { model.zoom(by: 1.5) }.keyboardShortcut("+", modifiers: .command)
            Button("Zoom Out") { model.zoom(by: 1 / 1.5) }
                .keyboardShortcut("-", modifiers: .command)
            Button("Standard View") { model.standardView() }
                .keyboardShortcut("0", modifiers: .command)
            Button("Fit the Curves") { model.fitCurves() }
                .keyboardShortcut("0", modifiers: [.command, .option])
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
