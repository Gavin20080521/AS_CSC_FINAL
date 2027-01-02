// The menus of Calc (docs/07-mac-app.md, section 3, step 24). What they do is in Sheets and in
// SheetModel. Insert has the same list as the key "Functions" of the keypad (Keypad.swift).
import AppKit
import SwiftUI

struct CalcCommands: Commands {
    @ObservedObject var sheets: Sheets
    let help: HelpState

    var body: some Commands {
        SheetCommands(sheets: sheets, model: sheets.current, keypad: sheets.keypad)
        CommandGroup(replacing: .help) { HelpCommands(help: help) }
    }
}

/// Those for the sheet in the window
private struct SheetCommands: Commands {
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
            CopyCommands(model: model)
            Button("Copy Graph") { model.copyGraph() }
                .keyboardShortcut("c", modifiers: [.command, .shift])
            Divider()
            Button("Clear Sheet") { model.clear() }
        }
        CommandMenu("Insert") { InsertCommands(sheets: sheets, model: model) }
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
            Button("Add Matrix…") { sheets.chooseMatrix() }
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

    var body: some View {
        let id = model.selectedID ?? 0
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
        ForEach(KeypadKey.functions, id: \.title) { section in
            Menu(section.title) {
                if section.hasSquares { Button("Matrix…") { sheets.chooseMatrix() } }
                KeyCommands(
                    sheets: sheets, keys: section.keys.filter { !$0.typed.isEmpty })
            }
        }
        Divider()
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
            KeyCommands(sheets: sheets, keys: keys)
        }
    }
}

private struct KeyCommands: View {
    let sheets: Sheets
    let keys: [KeypadKey]

    var body: some View {
        ForEach(keys.indices, id: \.self) { i in
            Button {
                sheets.insert(keys[i])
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
        "root(": "ⁿ√", "e^": "eˣ", "'": "f′(x)", "|": "|a|", "!": "n!", "°": "30°", "[": "[ ]",
        "~": "X ~", "⁻¹": "A⁻¹", "ᵀ": "Aᵀ",
    ]
    /// What it is: "Cube root", without how one types it
    var words: String { help.components(separatedBy: ": ")[0] }
}

extension Sheets {
    /// Types what a key of the keypad has, where the cursor is.
    fileprivate func insert(_ key: KeypadKey) {
        closeList()
        current.press(key)
    }

    /// Opens the squares of the button Matrix.
    fileprivate func chooseMatrix() {
        closeList()
        if current.matrixSizes == nil { current.showMatrixSizes() }
    }
}
