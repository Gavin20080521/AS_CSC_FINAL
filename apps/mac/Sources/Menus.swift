// The menus of Calc (docs/07-mac-app.md, section 3, step 24). What they do is in Sheets and in
// SheetModel. Insert has the same list as the key "Functions" of the keypad (Keypad.swift).
import AppKit
import SwiftUI

/// While Quick Calc has the keyboard, the menus are for its sheet, and otherwise for the one in the
/// large window. What neither of them can do is gray.
struct CalcCommands: Commands {
    let app: AppDelegate
    @ObservedObject private var sheets: Sheets
    @ObservedObject private var quick: QuickCalc
    @ObservedObject private var remembered: Remembered
    @Environment(\.openWindow) private var openWindow
    @Environment(\.openSettings) private var openSettings

    init(app: AppDelegate) {
        self.app = app
        (sheets, quick, remembered) = (app.sheets, app.quick, app.sheets.remembered)
    }

    var body: some Commands {
        let _ = giveWays()
        let model = quick.hasKeyboard ? quick.model : sheets.current
        SheetCommands(
            app: app, sheets: sheets, model: model, keypad: model.keypad,
            hasLines: quick.hasKeyboard || sheets.hasWindow,
            hasGraph: !quick.hasKeyboard && sheets.hasWindow)
        CommandGroup(before: .windowArrangement) {
            Button("Quick Calc") { quick.toggle() }
                .keyboardShortcut(remembered.state.quickShortcut.inMenu)
        }
        CommandGroup(replacing: .help) { HelpCommands(help: app.help) }
    }

    /// The delegate opens windows while there is none that could do it.
    private func giveWays() {
        app.openWindow = { openWindow(id: $0.rawValue) }
        app.openSettings = { openSettings() }
    }
}

private struct SheetCommands: Commands {
    let app: AppDelegate
    let sheets: Sheets
    @ObservedObject var model: SheetModel
    @ObservedObject var keypad: Keypad
    let hasLines: Bool  // a sheet is in front, in the large window or the small one
    let hasGraph: Bool  // it is in the large one

    /// The list of sheets is there.
    private func inLargeWindow(_ act: () -> Void) {
        if !hasGraph { app.openLargeWindow() }
        act()
    }

    var body: some Commands {
        CommandGroup(replacing: .newItem) {
            Button("New Sheet") { inLargeWindow(sheets.newSheet) }
                .keyboardShortcut("n", modifiers: .command)
            Button("Open Sheet…") { inLargeWindow(hasGraph ? sheets.toggleList : sheets.openList) }
                .keyboardShortcut("o", modifiers: .command)
            Divider()
            Group {
                Button("Rename Sheet…") { sheets.startRenaming() }
                Button("Duplicate Sheet") { sheets.duplicate() }
                Button("Delete Sheet") { sheets.delete() }
            }
            .disabled(!hasGraph)
        }
        CommandGroup(replacing: .importExport) {
            Button("Export as PDF…") { model.exportSheet() }
                .disabled(!hasGraph || model.isBlank)
            Button("Export Graph…") { model.exportGraph() }.disabled(!hasGraph)
        }
        CommandGroup(replacing: .printItem) {
            Button("Print…") { model.printSheet() }
                .keyboardShortcut("p", modifiers: .command)
                .disabled(!hasGraph || model.isBlank)
        }
        CommandGroup(replacing: .undoRedo) {
            Button(model.undoName.map { "Undo \($0)" } ?? "Undo") { model.undo() }
                .keyboardShortcut("z", modifiers: .command)
                .disabled(model.undoName == nil || !hasLines)
            Button(model.redoName.map { "Redo \($0)" } ?? "Redo") { model.redo() }
                .keyboardShortcut("z", modifiers: [.command, .shift])
                .disabled(model.redoName == nil || !hasLines)
        }
        CommandGroup(after: .pasteboard) {
            Divider()
            CopyCommands(model: model, hasLines: hasLines)
            Button("Copy Graph") { model.copyGraph() }
                .keyboardShortcut("c", modifiers: [.command, .shift])
                .disabled(!hasGraph)
            Divider()
            Button("Clear Sheet") { model.clear() }.disabled(!hasLines)
        }
        CommandMenu("Insert") {
            InsertCommands(sheets: sheets, model: model).disabled(!hasLines)
        }
        CommandMenu("Math") {
            Button("Add Derivative") { model.addDerivative() }
                .keyboardShortcut("d", modifiers: .command)
                .disabled(model.curveSource == nil || !hasLines)
            Button(model.areaIsProbability ? "Add Probability" : "Add Integral") { model.addArea() }
                .keyboardShortcut("i", modifiers: .command)
                .disabled(model.areaSource == nil || !hasLines)
            Button("Add Table") { model.addTable() }
                .keyboardShortcut("t", modifiers: .command)
                .disabled(!hasLines)
            Button("Add Statistics") { model.addStatistics() }
                .disabled(model.statisticsSource == nil || !hasLines)
            Divider()
            Button("Add Matrix…") { model.chooseMatrix(sheets) }.disabled(!hasLines)
            Menu("Add Distribution") {
                ForEach(DistributionName.all, id: \.title) { name in
                    Button(name.title) { model.addDistribution(name.kind) }
                }
                .disabled(!hasLines)
            }
        }
        CommandGroup(before: .toolbar) {
            Group {
                Button("Zoom In") { model.zoom(by: 1.5) }
                    .keyboardShortcut("+", modifiers: .command)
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
            }
            .disabled(!hasGraph)
            Divider()
            Button(keypad.isOpen ? "Hide Keypad" : "Show Keypad") { model.toggleKeypad() }
                .keyboardShortcut("k", modifiers: .command)
                .disabled(!hasLines)
            Divider()
            Picker(
                "Angles", selection: Binding(get: { model.degrees }, set: { model.setDegrees($0) })
            ) {
                Text("Radians").tag(false)
                Text("Degrees").tag(true)
            }
            .disabled(!hasLines)
            Divider()
        }
    }
}

/// They open the window with the examples, and the last topic in it. ⌘? is not for them: in every app
/// it opens the menu Help itself, with its search.
private struct HelpCommands: View {
    let help: HelpState
    @Environment(\.openWindow) private var openWindow

    var body: some View {
        Button("What You Can Write") {
            if help.topic == HelpTopic.shortcuts { help.topic = HelpTopic.all[0].title }
            openWindow(id: "help")
        }
        Button(HelpTopic.shortcuts) {
            help.search = ""
            help.topic = HelpTopic.shortcuts
            openWindow(id: "help")
        }
    }
}

/// A submenu, or a gray item if there is nothing in it: SwiftUI cannot make a submenu gray.
private struct Submenu<Content: View>: View {
    let title: String
    let isEmpty: Bool
    @ViewBuilder let content: () -> Content

    var body: some View {
        if isEmpty { Button(title) {}.disabled(true) } else { Menu(title, content: content) }
    }
}

/// What the ⧉ of the chosen line or table has, besides what ⌘C does. What there is not of it is
/// gray.
private struct CopyCommands: View {
    @ObservedObject var model: SheetModel
    let hasLines: Bool

    var body: some View {
        let id = hasLines ? model.selectedID ?? 0 : 0
        let isTable = model.table(id) != nil
        let copies = model.copies(of: id)
        let others = Array((copies?.texts ?? []).dropFirst())
        let rounded = (copies?.texts ?? []).map(\.rounded).filter { !$0.isEmpty }
        if isTable { Button("Copy Table") { model.copyTable(id) } }
        ForEach(others.indices, id: \.self) { i in
            button(others[i].title) { model.copy(others[i]) }
        }
        Submenu(title: "Copy Rounded", isEmpty: !isTable && rounded.isEmpty) {
            if isTable {
                // A long table is rounded only when it is copied.
                ForEach(0..<5) { places in
                    Button(SheetModel.decimals(places)) { model.copyTable(id, places: places) }
                }
            }
            ForEach(rounded.indices, id: \.self) { k in
                if k > 0 { Divider() }
                ForEach(rounded[k], id: \.self) { text in
                    button(SheetModel.short(text)) { model.copy(text) }
                }
            }
        }
        ForEach(WholeLine.ways, id: \.title) { way in
            button(way.title) { copies?.whole.map { way.copy($0, model) } }
                .disabled(copies?.whole == nil)
        }
    }

    private func button(_ title: String, _ copy: @escaping () -> Void) -> some View {
        Button(title) {
            copy()
            model.selectedID.map(model.showCopied)
        }
    }
}

/// The functions and signs that the keypad has, by topic. Beside each one is what it is: the search
/// in the menu Help finds it by these words.
private struct InsertCommands: View {
    let sheets: Sheets
    let model: SheetModel

    var body: some View {
        ForEach(KeypadKey.parts.indices, id: \.self) { part in
            ForEach(KeypadKey.parts[part], id: \.title) { section in
                Menu(section.title) {
                    if section.hasSquares { Button("Matrix…") { model.chooseMatrix(sheets) } }
                    KeyCommands(
                        sheets: sheets, model: model,
                        keys: section.keys.filter { !$0.typed.isEmpty })
                }
            }
            Divider()
        }
        NameCommands(sheets: sheets, model: model)
    }
}

/// The names of the sheet in the window
private struct NameCommands: View {
    let sheets: Sheets
    @ObservedObject var model: SheetModel

    var body: some View {
        let keys = model.definedKeys(40)
        Submenu(title: "On This Sheet", isEmpty: keys.isEmpty) {
            KeyCommands(sheets: sheets, model: model, keys: keys)
        }
    }
}

private struct KeyCommands: View {
    let sheets: Sheets
    let model: SheetModel
    let keys: [KeypadKey]

    var body: some View {
        ForEach(keys.indices, id: \.self) { i in
            Button {
                sheets.closeList()
                model.press(keys[i])
            } label: {
                Text(keys[i].written) + Text("   \(keys[i].words)").font(.system(size: 11))
            }
        }
    }
}

extension KeypadKey {
    /// How a menu writes it: "stdev( )", "∛"
    var written: String {
        let text = typed.joined()
        if let sign = KeypadKey.signs[text] { return sign }
        return text.hasSuffix("(") ? "\(text) )" : text
    }
    /// Signs that are hard to recognize when nothing is before or after them
    private static let signs = [
        "²": "a²", "^": "aᵇ", "root(": "ⁿ√", "e^": "eˣ", "'": "f′(x)", "|": "|a|", "!": "n!",
        "°": "30°", "[": "[ ]", "⁻¹": "A⁻¹", "ᵀ": "Aᵀ",
    ]
    /// What it is: "Cube root", without how one types it
    var words: String { help.components(separatedBy: ": ")[0] }
}

extension SheetModel {
    /// Opens the squares of the button Matrix.
    fileprivate func chooseMatrix(_ sheets: Sheets) {
        sheets.closeList()
        if matrixSizes == nil { showMatrixSizes() }
    }
}
