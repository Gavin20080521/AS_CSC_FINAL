// How the small window of Quick Calc looks (QuickCalc.swift says what it does): a bar with its
// buttons, the lines of its sheet, and the keypad while that is open. There is no graph.
import AppKit
import SwiftUI

struct QuickCalcView: View {
    let quick: QuickCalc  // only for what clicks do
    let model: SheetModel
    @ObservedObject var keypad: Keypad
    /// Light or dark for pictures; nil follows the system.
    var dark: Bool?
    @Environment(\.colorScheme) private var colorScheme

    /// The keys are as low as in a low window.
    static func keys(_ keypad: Keypad, width: CGFloat) -> KeypadLayout {
        KeypadLayout(keypad, in: CGSize(width: width, height: 0))
    }

    var body: some View {
        let theme = Theme(dark: dark ?? (colorScheme == .dark))
        GeometryReader { geometry in
            let window = geometry.size
            let keys = keypad.isOpen ? QuickCalcView.keys(keypad, width: window.width) : nil
            let height = max(0, window.height - (keys?.size.height ?? 0))
            VStack(spacing: 0) {
                VStack(spacing: 0) {
                    QuickCalcBar(quick: quick, model: model, keypad: keypad, theme: theme)
                    LinesView(model: model, theme: theme, width: window.width, free: 0)
                }
                .frame(width: window.width, height: height)
                .overlay {
                    if keypad.showsFunctions, let key = keys?.frame(of: .functions) {
                        functionList(over: key.offsetBy(dx: 0, dy: height), theme)
                    }
                }
                if let keys { KeypadView(model: model, layout: keys, theme: theme) }
            }
            .overlayPreferenceValue(OpenListPlace.self) { place in
                if let place {
                    OpenedList(
                        model: model, button: geometry[place], beyond: .under, width: 480,
                        theme: theme)
                }
            }
        }
        .ignoresSafeArea()
        .background(theme.sheet)
        .background(KeypadWindow(keypad: keypad))
    }

    /// Beside the window, so that the lines and the keys stay in sight.
    private func functionList(over key: CGRect, _ theme: Theme) -> some View {
        let space = keypad.window.map { window in
            BeyondPlace.space(beside: window.frame, on: BeyondPlace.screen(of: window))
        }
        return OpenList(
            button: key, beyond: .besideWindow, press: model.pressInFunctions,
            close: keypad.closeFunctions
        ) {
            FunctionListView(
                model: model, theme: theme,
                space: CGSize(width: min(space?.width ?? 600, 960), height: space?.height ?? 400))
        }
    }
}

/// × and the name on the left, and on the right how angles are read, the keypad, the trash can, and
/// ⤢, which makes a sheet of the large window out of the lines.
private struct QuickCalcBar: View {
    let quick: QuickCalc
    @ObservedObject var model: SheetModel
    let keypad: Keypad
    let theme: Theme
    private static let height: CGFloat = 37

    var body: some View {
        let hasGraph = model.lines.contains(where: \.isDrawn)
        HStack(spacing: 2) {
            BarButton(
                symbol: "xmark", size: 10.5, title: "Close", help: "Close (Esc)", theme: theme,
                action: quick.close)
            Text("Quick Calc").font(.system(size: 13, weight: .semibold))
                .foregroundStyle(theme.ink).fixedSize().allowsHitTesting(false)
            Spacer(minLength: 6)
            AngleMenu(model: model, theme: theme).padding(.trailing, 5)
            BarButton(
                symbol: "keyboard", title: keypad.isOpen ? "Hide Keypad" : "Show Keypad",
                help: keypad.isOpen ? "Hide the keypad (⌘K)" : "Show the keypad (⌘K)",
                isLit: keypad.isOpen, theme: theme, action: model.toggleKeypad)
            BarButton(
                symbol: "trash", title: "Clear", help: "Clear all lines. ⌘Z brings them back",
                theme: theme, action: quick.clear
            )
            .disabled(model.isBlank)
            BarButton(
                symbol: "arrow.up.left.and.arrow.down.right", title: "Open in the Large Window",
                help: model.isBlank
                    ? "Open the large window"
                    : "Make these lines a sheet in the large window, with a graph",
                isLit: hasGraph, theme: theme, action: quick.expand)
        }
        .padding(.leading, 5).padding(.trailing, 7)
        .frame(height: QuickCalcBar.height)
        .background(DragArea())
        .background(theme.chosen)
        // A list from the menus, such as that of the distributions, is under the bar.
        .anchorPreference(key: OpenListPlace.self, value: .bounds) {
            model.distributions != nil || model.matrixSizes != nil ? $0 : nil
        }
    }

    /// The free parts of the bar move the window.
    private struct DragArea: NSViewRepresentable {
        final class Area: NSView {
            override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }
            override func mouseDown(with event: NSEvent) { window?.performDrag(with: event) }
        }
        func makeNSView(context: Context) -> Area { Area() }
        func updateNSView(_ view: Area, context: Context) {}
    }
}

private struct BarButton: View {
    let symbol: String
    var size: CGFloat = 13
    let title: String
    let help: String
    var isLit = false
    let theme: Theme
    let action: () -> Void
    @LocalState private var hovering = false
    @Environment(\.isEnabled) private var isEnabled

    var body: some View {
        Button {
            if !isSecondClick() { action() }
        } label: {
            Image(systemName: symbol).font(.system(size: size, weight: .medium))
                .foregroundStyle((hovering || isLit) && isEnabled ? theme.ink : theme.quiet)
                .opacity(isEnabled ? 1 : 0.45)
                .frame(width: 28, height: 28)
                .background(
                    RoundedRectangle(cornerRadius: 6).fill(
                        hovering && isEnabled ? theme.majorGrid : .clear)
                )
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .onHover { hovering = $0 }
        .help(help)
        .accessibilityLabel(title)
    }
}
