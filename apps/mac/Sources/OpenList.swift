// A list that a button opens, over the whole window: the formulas of "Fit a Curve" (FitView.swift),
// the distributions (DistributionView.swift) and the sizes of a matrix (Matrices.swift). Where it
// goes, its keys, and what closes it.
import AppKit
import SwiftUI

/// Where the button is that opened the list.
struct OpenListPlace: PreferenceKey {
    static let margin: CGFloat = 8  // from the list to the edges of the window

    static let defaultValue: Anchor<CGRect>? = nil
    static func reduce(value: inout Anchor<CGRect>?, nextValue: () -> Anchor<CGRect>?) {
        value = value ?? nextValue()
    }
}

/// The keys of an open list; nil for all others.
enum ListKey {
    case up, down, take, close

    init?(_ key: NSEvent) {
        switch key.keyCode {
        case 126: self = .up
        case 125: self = .down
        case 36, 76, 48: self = .take  // Return, Enter, Tab
        case 53: self = .close  // Esc
        default: return nil
        }
    }
}

/// The list is under its button, or further up if there is no room for it there. A click beside it
/// closes it. In a small window the list reaches `beyond` its edges.
struct OpenList<Content: View>: View {
    let button: CGRect
    var beyond: BeyondPlace?
    let press: @MainActor (NSEvent) -> Bool  // false if the key is none for the list
    let close: @MainActor () -> Void
    @ViewBuilder let content: () -> Content
    @LocalState private var monitor: Any?

    var body: some View {
        ZStack(alignment: .topLeading) {
            BesideList(close: close)
            if let beyond {
                BeyondWindow(place: beyond) { content() }
                    .frame(width: button.width, height: button.height)
                    .offset(x: button.minX, y: button.minY)
            } else {
                UnderButton(button: button) { content() }
            }
        }
        // The list has the keys, whatever else has the keyboard.
        .onAppear {
            monitor = NSEvent.addLocalMonitorForEvents(matching: .keyDown) { key in
                MainActor.assumeIsolated { press(key) } ? nil : key
            }
        }
        .onDisappear {
            if let monitor { NSEvent.removeMonitor(monitor) }
        }
    }
}

/// The list that a button of the sheet opened: there is one at most.
struct OpenedList: View {
    @ObservedObject var model: SheetModel
    let button: CGRect
    var beyond: BeyondPlace?
    let width: CGFloat  // that it can have at most
    let theme: Theme

    var body: some View {
        if let list = model.formulas, list.sheet != nil {
            OpenList(
                button: button, beyond: beyond, press: model.pressInFormulas,
                close: model.closeFormulas
            ) {
                FormulaListView(model: model, list: list, theme: theme, width: width)
            }
        } else if let list = model.distributions {
            OpenList(
                button: button, beyond: beyond, press: model.pressInDistributions,
                close: model.closeDistributions
            ) {
                DistributionListView(model: model, list: list, theme: theme)
            }
        } else if let sizes = model.matrixSizes {
            OpenList(
                button: button, beyond: beyond, press: model.pressInMatrixSizes,
                close: model.closeMatrixSizes
            ) {
                MatrixSizesView(model: model, sizes: sizes, theme: theme)
            }
        }
    }
}

private struct UnderButton: Layout {
    let button: CGRect

    func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) -> CGSize {
        proposal.replacingUnspecifiedDimensions()
    }

    func placeSubviews(
        in bounds: CGRect, proposal: ProposedViewSize, subviews: Subviews, cache: inout ()
    ) {
        let margin = OpenListPlace.margin
        for view in subviews {
            let size = view.sizeThatFits(.unspecified)
            let x = max(margin, min(button.minX, bounds.width - margin - size.width))
            let y = max(margin, min(button.maxY + 5, bounds.height - margin - size.height))
            view.place(
                at: CGPoint(x: bounds.minX + x, y: bounds.minY + y), proposal: .unspecified)
        }
    }
}

/// The window under an open list. Pressing a button of the mouse there closes the list, as beside a
/// menu, and nothing under it takes clicks or scrolls. This is a view of AppKit, because a tap
/// gesture in this place got no clicks on macOS 26.
struct BesideList: NSViewRepresentable {
    let close: @MainActor () -> Void

    func makeNSView(context: Context) -> Catcher { Catcher() }
    func updateNSView(_ view: Catcher, context: Context) { view.close = close }

    final class Catcher: NSView {
        var close: @MainActor () -> Void = {}

        override var mouseDownCanMoveWindow: Bool { false }
        override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }
        /// The second click of a double click on the button that opened the list was not meant.
        override func mouseDown(with event: NSEvent) { if event.clickCount == 1 { close() } }
        override func rightMouseDown(with event: NSEvent) { close() }
        override func scrollWheel(with event: NSEvent) {}
    }
}

/// What such a list lies on.
struct ListCard: ViewModifier {
    let theme: Theme

    func body(content: Content) -> some View {
        let shape = RoundedRectangle(cornerRadius: 10, style: .continuous)
        content
            .background {
                shape.fill(theme.sheet)
                    .shadow(color: .black.opacity(theme.dark ? 0.6 : 0.22), radius: 12, y: 5)
            }
            .overlay { shape.stroke(theme.majorGrid) }
            .contentShape(Rectangle())
            // The lines under the list would show the pointer for text.
            .onContinuousHover { if case .active = $0 { NSCursor.arrow.set() } }
    }
}

/// Behind the row of a list that is chosen.
struct ChosenRow: View {
    let isChosen: Bool
    let theme: Theme

    var body: some View {
        RoundedRectangle(cornerRadius: 6, style: .continuous)
            .fill(isChosen ? theme.chosen : .clear)
            .padding(.horizontal, 5)
    }
}
