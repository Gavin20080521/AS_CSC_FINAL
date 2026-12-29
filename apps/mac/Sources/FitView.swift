// How fits look (docs/07-mac-app.md, section 3, step 22): under a line that fits a formula, how well
// it does and what can be done with it; under a table, the buttons that fit one; and the list of
// formulas to choose from. What the buttons do is in FitModel.swift.
import AppKit
import SwiftUI

/// Under v = u + a t: "R² = 0.9995, r = 0.9997, 10 points of the table above", and buttons.
struct FitNote: View {
    let model: SheetModel  // only for what a click does
    let id: Int  // of the line
    let fit: FitInfo
    let theme: Theme
    @LocalState private var copied = false

    var body: some View {
        VStack(alignment: .leading, spacing: 7) {
            if !fit.copied.isEmpty {
                quality
                if let lnY = fit.lnY { choice(lnY) }
            }
            ForEach(fit.notes, id: \.self) { words($0) }
            if !fit.copied.isEmpty { buttons }
        }
        .padding(.top, 1)
    }

    /// R² and r beside each other, and the points under them if there is no room beside them.
    private var quality: some View {
        let square = Formula(
            kind: .power,
            parts: [Formula(kind: .name, text: "R"), Formula(kind: .number, text: "2")])
        let numbers = HStack(alignment: .firstTextBaseline, spacing: 12) {
            if !fit.rSquared.isEmpty {
                number(square, "R²", fit.rSquared)
                    .help("1 means that the formula goes through all the points")
            }
            if !fit.r.isEmpty {
                number(Formula(kind: .name, text: "r"), "r", fit.r)
                    .help("1 or −1 means that the points are exactly on a line")
            }
        }
        let points = words(
            (fit.points == 1 ? "1 point" : "\(fit.points) points")
                + " of the table \(fit.isAbove ? "above" : "below")")
        return ViewThatFits(in: .horizontal) {
            HStack(alignment: .firstTextBaseline, spacing: 12) {
                numbers
                points
            }
            VStack(alignment: .leading, spacing: 5) {
                numbers
                points
            }
        }
    }

    /// R² = 0.9995, or R² > 0.9999999999 if it is even closer to 1.
    private func number(_ name: Formula, _ label: String, _ text: String) -> some View {
        let signs = text.hasPrefix(">") || text.hasPrefix("<")
        let relation = signs ? String(text.prefix(1)) : "="
        let value = signs ? String(text.dropFirst(2)) : text
        let formula = Formula(
            kind: .row,
            parts: [
                name, Formula(kind: .operatorSign, text: relation),
                Formula(kind: .number, text: value),
            ])
        return BoxView(
            box: FormulaLayout.box(formula, size: 15, color: theme.inkCG),
            label: "\(label) \(relation) \(value)")
    }

    /// "Fitted to ln y, as on a TI-84", with a button for y itself, or the other way round.
    private func choice(_ lnY: Formula) -> some View {
        RowView.beside(
            HStack(alignment: .firstTextBaseline, spacing: 4) {
                words("Fitted to")
                formula(fit.ofLn ? lnY : fit.y, theme.quietCG)
                words(fit.ofLn ? "as on a TI-84" : "itself, not to its logarithm")
            }
        ) {
            Chip(
                help: fit.ofLn
                    ? "The curve then goes closer to the large values"
                    : "As a TI-84 and Excel do: the small values count as much as the large ones",
                theme: theme
            ) {
                model.fit(id, itself: fit.ofLn)
            } label: {
                HStack(alignment: .firstTextBaseline, spacing: 4) {
                    Text("Fit")
                    formula(fit.ofLn ? fit.y : lnY, theme.inkCG)
                    if fit.ofLn { Text("Itself") }
                }
            }
        }
    }

    private var buttons: some View {
        HStack(spacing: 6) {
            Chip(help: fit.copied, theme: theme) {
                model.copyFormula(id)
                copied = true
                onMain(after: 1.5) { copied = false }
            } label: {
                // As wide as before, so that the next button stays where it is
                Text("Copy the Formula").opacity(copied ? 0 : 1)
                    .overlay { if copied { Text("Copied") } }
            }
            if !fit.residuals.isEmpty {
                Chip(
                    title: "Add Residuals",
                    help: "A column with \(fit.residuals): how far each point is from the curve",
                    theme: theme
                ) { model.addResiduals(id) }
            }
        }
    }

    private func words(_ text: String) -> some View {
        Text(text).font(.system(size: 12)).foregroundStyle(theme.quiet)
            .fixedSize(horizontal: false, vertical: true)
    }

    private func formula(_ formula: Formula, _ color: CGColor) -> some View {
        BoxView(box: FormulaLayout.box(formula, size: 13.5, color: color), maxWidth: 110)
    }
}

/// Under a table with points: "Fit a Line" and "Fit a Curve".
struct FitButtons: View {
    struct Content: Equatable {
        var column: Int
        var name: Formula?  // of the column, if there are others to choose
        var isOpen = false  // the list of formulas
        var isSlow = false  // it takes a while to open
    }
    let model: SheetModel  // only for what a click does
    let id: Int  // of the table
    let content: Content
    let theme: Theme

    var body: some View {
        HStack(spacing: 6) {
            Chip(help: "Add the straight line that is closest to the points", theme: theme) {
                model.fitLine(id)
            } label: {
                title("Fit a Line")
            }
            Chip(help: "Choose a parabola, an exponential, a wave…", theme: theme) {
                model.showFormulas(id)
            } label: {
                HStack(spacing: 5) {
                    title("Fit a Curve")
                    Image(systemName: "chevron.down").font(.system(size: 8.5, weight: .semibold))
                        .opacity(content.isSlow ? 0 : 1)
                        .overlay {
                            if content.isSlow { ProgressView().controlSize(.mini) }
                        }
                }
            }
            .anchorPreference(key: FormulaListPlace.self, value: .bounds) {
                content.isOpen ? $0 : nil
            }
        }
    }

    /// "Fit a Line", or "Fit a Line to v" where there is also w.
    private func title(_ text: String) -> some View {
        HStack(alignment: .firstTextBaseline, spacing: 4) {
            Text(content.name == nil ? text : "\(text) to")
            if let name = content.name {
                BoxView(
                    box: FormulaLayout.box(name, size: 13.5, color: theme.inkCG), maxWidth: 90)
            }
        }
    }
}

/// Where the button is that opened the list.
struct FormulaListPlace: PreferenceKey {
    static let defaultValue: Anchor<CGRect>? = nil
    static func reduce(value: inout Anchor<CGRect>?, nextValue: () -> Anchor<CGRect>?) {
        value = value ?? nextValue()
    }
}

/// The list, over the whole window: under its button, or further up if there is no room for it
/// there. A click beside it closes it.
struct FormulaListOverlay: View {
    let model: SheetModel
    let list: FormulaList
    let button: CGRect
    let size: CGSize  // of the window
    let theme: Theme
    @LocalState private var monitor: Any?

    static let margin: CGFloat = 8  // to the edges of the window

    var body: some View {
        ZStack(alignment: .topLeading) {
            BesideList { model.closeFormulas() }
            UnderButton(button: button) {
                FormulaListView(
                    model: model, list: list, theme: theme,
                    width: size.width - 2 * FormulaListOverlay.margin)
            }
        }
        // The list has the keys, whatever else has the keyboard.
        .onAppear {
            monitor = NSEvent.addLocalMonitorForEvents(matching: .keyDown) { key in
                MainActor.assumeIsolated { model.pressInFormulas(key) } ? nil : key
            }
        }
        .onDisappear {
            if let monitor { NSEvent.removeMonitor(monitor) }
        }
    }

    private struct UnderButton: Layout {
        let button: CGRect

        func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews, cache: inout ())
            -> CGSize
        { proposal.replacingUnspecifiedDimensions() }

        func placeSubviews(
            in bounds: CGRect, proposal: ProposedViewSize, subviews: Subviews, cache: inout ()
        ) {
            let margin = FormulaListOverlay.margin
            for view in subviews {
                let size = view.sizeThatFits(.unspecified)
                let x = max(margin, min(button.minX, bounds.width - margin - size.width))
                let y = max(margin, min(button.maxY + 5, bounds.height - margin - size.height))
                view.place(
                    at: CGPoint(x: bounds.minX + x, y: bounds.minY + y), proposal: .unspecified)
            }
        }
    }
}

/// The window under an open list. Pressing a button of the mouse there closes the list, as beside a
/// menu, and nothing under it takes clicks or scrolls. This is a view of AppKit, because a tap
/// gesture in this place got no clicks on macOS 26.
struct BesideList: NSViewRepresentable {
    let close: () -> Void

    func makeNSView(context: Context) -> Catcher { Catcher() }
    func updateNSView(_ view: Catcher, context: Context) { view.close = close }

    final class Catcher: NSView {
        var close: () -> Void = {}

        override var mouseDownCanMoveWindow: Bool { false }
        override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }
        /// The second click of a double click on the button that opened the list was not meant.
        override func mouseDown(with event: NSEvent) { if event.clickCount == 1 { close() } }
        override func rightMouseDown(with event: NSEvent) { close() }
        override func scrollWheel(with event: NSEvent) {}
    }
}

/// The formulas of "Fit a Curve", each with its R². The graph shows the curve of the one that the
/// pointer was on last.
struct FormulaListView: View {
    let model: SheetModel  // only for what the pointer does
    let list: FormulaList
    let theme: Theme
    let width: CGFloat  // that it can have at most

    var body: some View {
        VStack(spacing: 0) {
            ForEach(list.texts.indices, id: \.self) { row($0) }
        }
        .padding(.top, 25).padding(.bottom, 6)
        .overlay(alignment: .topTrailing) {
            Text("R²").font(.system(size: 12, weight: .medium)).foregroundStyle(theme.quiet)
                .padding(.trailing, 12).padding(.top, 8)
        }
        .frame(minWidth: 292)
        .fixedSize()
        .background {
            shape.fill(theme.sheet)
                .shadow(color: .black.opacity(theme.dark ? 0.6 : 0.22), radius: 12, y: 5)
        }
        .overlay { shape.stroke(theme.majorGrid) }
        .contentShape(Rectangle())
        // The lines under the list would show the pointer for text.
        .onContinuousHover { if case .active = $0 { NSCursor.arrow.set() } }
    }

    private var shape: RoundedRectangle { RoundedRectangle(cornerRadius: 10, style: .continuous) }

    private func row(_ i: Int) -> some View {
        let reason = list.reason(i)
        let fits = reason == nil
        let box = FormulaLayout.box(
            list.line(i)?.typed ?? TypedRow(), size: 15.5,
            style: FormulaStyle(ink: fits ? theme.inkCG : theme.quietCG))
        let value = reason ?? FormulaListView.quality(list.line(i)?.fit)
        return Button {
            if !isSecondClick() { model.takeFormula(i) }
        } label: {
            HStack(spacing: 0) {
                BoxView(box: box, maxWidth: width - 140)
                Spacer(minLength: 18)
                Text(value).font(.system(size: 12).monospacedDigit())
                    .foregroundStyle(fits ? theme.ink : theme.quiet)
            }
            .padding(.horizontal, 12)
            .frame(height: max(31, ceil(box.height) + 7))
            .frame(maxWidth: .infinity)
            .background {
                RoundedRectangle(cornerRadius: 6, style: .continuous)
                    .fill(list.selection == i ? theme.chosen : .clear)
                    .padding(.horizontal, 5)
            }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .allowsHitTesting(fits)
        .onHover { if $0 { model.selectFormula(i) } }
        .accessibilityLabel("\(list.texts[i]), \(value)")
    }

    private static func quality(_ fit: FitInfo?) -> String {
        guard let fit, !fit.rSquared.isEmpty else { return "—" }
        return fit.isBelowZero ? "below 0" : fit.rSquared
    }
}
