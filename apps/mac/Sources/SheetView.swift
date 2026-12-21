// The sheet: the lines on the left of the window, each with its result, message or slider.
import AppKit
import SwiftUI

struct SheetView: View {
    @ObservedObject var model: SheetModel
    let theme: Theme
    let width: CGFloat

    var body: some View {
        VStack(spacing: 0) {
            TopBar(model: model, theme: theme)
            theme.rule.frame(height: 1)
            ScrollViewReader { reader in
                ScrollView(.vertical) {
                    LazyVStack(spacing: 0) {
                        ForEach(rows) { row in
                            RowView(
                                model: model, entry: row.entry, line: row.line, isLast: row.isLast,
                                theme: theme, width: width,
                                focused: model.focusedID == row.id
                                    || model.focusRequest?.id == row.id,
                                selected: model.selectedID == row.id,
                                typing: model.typingID == row.id,
                                request: model.focusRequest?.id == row.id
                                    ? model.focusRequest : nil)
                        }
                    }
                    // A click under the lines goes to the last line.
                    Color.clear.frame(height: 160).contentShape(Rectangle())
                        .onTapGesture {
                            if let last = model.entries.last {
                                model.requestFocus(last.id, caret: Int.max)
                            }
                        }
                }
                .onChange(of: model.focusRequest) { _, request in
                    if let request { reader.scrollTo(request.id) }
                }
            }
        }
        .frame(width: width)
        .background(theme.sheet)
    }

    private struct Row: Identifiable {
        var entry: SheetModel.Entry
        var line: LineInfo
        var isLast: Bool
        var id: Int { entry.id }
    }

    private var rows: [Row] {
        let count = min(model.entries.count, model.lines.count)
        return (0..<count).map {
            Row(entry: model.entries[$0], line: model.lines[$0], isLast: $0 == count - 1)
        }
    }
}

/// Above the lines: how angles are read.
struct TopBar: View {
    @ObservedObject var model: SheetModel
    let theme: Theme

    var body: some View {
        HStack {
            Spacer()
            Menu {
                Picker(
                    "Angles",
                    selection: Binding(get: { model.degrees }, set: { model.setDegrees($0) })
                ) {
                    Text("Radians").tag(false)
                    Text("Degrees").tag(true)
                }
                .pickerStyle(.inline)
                .labelsHidden()
            } label: {
                Text(model.degrees ? "Degrees" : "Radians")
                    .font(.system(size: 12, weight: .medium))
            }
            .menuStyle(.button)
            .buttonStyle(.borderless)
            .fixedSize()
            .foregroundStyle(theme.quiet)
            .help("How sin, cos and tan read angles")
        }
        .padding(.horizontal, 14)
        .frame(height: 40)
    }
}

/// One line: a dot in the color of its curve, the line as a formula (or its text field while it has
/// the cursor), the result on the right, and under it a message, buttons or a slider.
struct RowView: View {
    let model: SheetModel
    let entry: SheetModel.Entry
    let line: LineInfo
    let isLast: Bool
    let theme: Theme
    let width: CGFloat
    let focused: Bool
    let selected: Bool
    let typing: Bool
    let request: SheetModel.FocusRequest?
    @LocalState private var hovering = false

    static let dotColumn: CGFloat = 34
    static let deleteColumn: CGFloat = 30
    static let mathSize: CGFloat = 20
    static let placeholder = "2 + 3,  a = 3  or  f(x) = x^2"

    var body: some View {
        let content = max(60, width - RowView.dotColumn - RowView.deleteColumn)
        HStack(alignment: .top, spacing: 0) {
            dot.frame(width: RowView.dotColumn, height: 28)
            VStack(alignment: .leading, spacing: 6) {
                main(content)
                details(content)
            }
            .frame(width: content, alignment: .leading)
            deleteButton.frame(width: RowView.deleteColumn, height: 28)
        }
        .padding(.vertical, 9)
        .frame(width: width, alignment: .leading)
        .background(selected ? theme.chosen : theme.sheet)
        .overlay(alignment: .bottom) { theme.rule.frame(height: 1) }
        .contentShape(Rectangle())
        .onTapGesture {
            if !focused { model.requestFocus(entry.id, caret: Int.max) }
        }
        .onHover { hovering = $0 }
    }

    @ViewBuilder private var dot: some View {
        if line.hasCurve || line.hasSolutionLines || line.integral != nil,
            let color = entry.color
        {
            Circle().fill(theme.curve(color)).frame(width: 11, height: 11)
                .accessibilityLabel("Curve color")
        } else {
            Color.clear
        }
    }

    /// What the line shows on the right: its result, or the rows of an equation, one under the
    /// other (step 20). A right click on one copies it.
    private struct Shown {
        var box: Box
        var text: String
        var copies: [String]
    }

    private var shown: [Shown] {
        if line.kind == .equation {
            return line.rows.map {
                Shown(
                    box: FormulaLayout.box($0.formula, size: RowView.mathSize, color: theme.inkCG),
                    text: $0.text, copies: $0.copies)
            }
        }
        guard let result = line.result else { return [] }
        return [
            Shown(
                box: FormulaLayout.box(result, size: RowView.mathSize, color: theme.inkCG),
                text: line.resultText, copies: line.copies)
        ]
    }

    /// The line itself and its result.
    @ViewBuilder private func main(_ width: CGFloat) -> some View {
        let shown = shown
        if focused {
            let beside = shown.count == 1 && shown[0].box.width + 12 <= width * 0.45
            VStack(alignment: .trailing, spacing: 4) {
                HStack(spacing: 12) {
                    LineField(
                        model: model, id: entry.id, text: entry.text,
                        placeholder: isLast ? RowView.placeholder : "", request: request,
                        theme: theme)
                    if beside { resultView(shown[0]) }
                }
                .frame(minHeight: 28)
                if !beside { results(shown, maxWidth: width) }
            }
        } else if let formula = line.formula, !entry.text.isEmpty {
            let box = FormulaLayout.box(formula, size: RowView.mathSize, color: theme.inkCG)
            let widest = shown.map(\.box.width).max() ?? 0
            if let first = shown.first, box.width + 16 + widest <= width {
                // The first row on the baseline of the line, the others under it.
                let ascent = max(box.ascent, first.box.ascent)
                HStack(alignment: .top, spacing: 0) {
                    BoxView(box: box, ascent: ascent, label: entry.text)
                    Spacer(minLength: 16)
                    VStack(alignment: .trailing, spacing: 4) {
                        resultView(first, ascent: ascent)
                        results(Array(shown.dropFirst()), maxWidth: width)
                    }
                }
                .frame(minHeight: 28)
            } else {
                VStack(alignment: .trailing, spacing: 4) {
                    BoxView(box: box, maxWidth: width, label: entry.text)
                        .frame(maxWidth: .infinity, minHeight: 28, alignment: .leading)
                    results(shown, maxWidth: width)
                }
            }
        } else if entry.text.isEmpty {
            Text(isLast ? RowView.placeholder : " ")
                .font(.system(size: 15)).foregroundStyle(theme.quiet)
                .frame(height: 28)
        } else {
            // A line that cannot be read is shown as it was typed.
            Text(entry.text)
                .font(.system(size: LineField.fontSize)).foregroundStyle(theme.ink)
                .lineLimit(1).truncationMode(.tail)
                .frame(height: 28)
        }
    }

    private func results(_ shown: [Shown], maxWidth: CGFloat) -> some View {
        ForEach(shown.indices, id: \.self) { i in resultView(shown[i], maxWidth: maxWidth) }
    }

    /// A result, or a row of an equation, which a right click copies: as the exact number or as
    /// the decimal (step 20).
    private func resultView(_ shown: Shown, maxWidth: CGFloat = .infinity, ascent: CGFloat? = nil)
        -> some View
    {
        BoxView(box: shown.box, ascent: ascent, maxWidth: maxWidth, label: shown.text)
            .contextMenu {
                ForEach(shown.copies, id: \.self) { text in
                    Button("Copy \(text)") { model.copy(text) }
                }
            }
    }

    /// Under the line: how it is read while it is typed, why it has no result, and its slider.
    @ViewBuilder private func details(_ width: CGFloat) -> some View {
        if focused, let formula = line.formula, !entry.text.isEmpty {
            BoxView(
                box: FormulaLayout.box(formula, size: 15, color: theme.quietCG), maxWidth: width,
                label: "Read as")
        }
        // While a line is typed, its message waits for a pause: half a line is not wrong yet.
        if !line.message.isEmpty && !(focused && typing) {
            Text(line.message)
                .font(.system(size: 12))
                .foregroundStyle(line.kind == .wrong ? theme.bad : theme.quiet)
                .fixedSize(horizontal: false, vertical: true)
            if !line.missing.isEmpty { addButtons }
        }
        if line.adjustable && line.value.isFinite { slider }
        if (focused || selected) && line.hasCurve && !(focused && typing) {
            mathButtons
        }
    }

    /// Under a curve with the cursor: the buttons that do what ⌘D and ⌘I do.
    @ViewBuilder private var mathButtons: some View {
        let derivative = model.derivativePlan(for: entry.id)
        let integral = model.integralPlan(for: entry.id)
        if derivative != nil || integral != nil {
            HStack(spacing: 6) {
                if let plan = derivative {
                    let added = plan.added.replacingOccurrences(of: "'", with: "′")
                    Text("Derivative:").font(.system(size: 11.5)).foregroundStyle(theme.quiet)
                    chip(added, help: help(plan.renamed, then: "add \(added)", key: "⌘D")) {
                        model.addDerivative(of: entry.id)
                    }
                }
                if let plan = integral {
                    let call = plan.call.replacingOccurrences(of: "'", with: "′")
                    Text("Integral:").font(.system(size: 11.5)).foregroundStyle(theme.quiet)
                        .padding(.leading, derivative == nil ? 0 : 6)
                    chip(
                        "∫ \(call) dx",
                        help: help(
                            plan.renamed,
                            then: "add its integral between the first two zeros that the graph "
                                + "shows", key: "⌘I")
                    ) {
                        model.addIntegral(of: entry.id)
                    }
                }
            }
        }
    }

    private func help(_ renamed: String?, then what: String, key: String) -> String {
        guard let renamed else {
            return what.prefix(1).uppercased() + what.dropFirst() + " (\(key))"
        }
        return "Name the curve \(renamed.prefix { $0 != "(" }), then \(what) (\(key))"
    }

    private var addButtons: some View {
        HStack(spacing: 6) {
            Text("Add a slider:").font(.system(size: 11.5)).foregroundStyle(theme.quiet)
            ForEach(line.missing.prefix(6), id: \.self) { name in
                chip(name, help: "Add the line \(name) = 1") {
                    model.define([name], before: entry.id)
                }
            }
            if line.missing.count > 1 {
                chip("all", help: "Add a line = 1 for each of them") {
                    model.define(line.missing, before: entry.id)
                }
            }
        }
    }

    private func chip(_ title: String, help: String, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Text(title)
                .font(.system(size: 11.5, weight: .medium)).foregroundStyle(theme.ink)
                .padding(.horizontal, 9).padding(.vertical, 3)
                .background(
                    RoundedRectangle(cornerRadius: 6).fill(theme.sheet)
                        .overlay(RoundedRectangle(cornerRadius: 6).stroke(theme.majorGrid)))
        }
        .buttonStyle(.plain)
        .help(help)
    }

    private var slider: some View {
        let range = model.sliderRange(for: entry.id, value: line.value)
        let id = entry.id
        return HStack(spacing: 8) {
            Text(NumberText.short(range.lowerBound))
            Slider(
                value: Binding(get: { line.value }, set: { model.slide(id, to: $0) }), in: range,
                onEditingChanged: { editing in
                    if editing { model.slideStarted(id) } else { model.slideEnded(id) }
                }
            )
            .controlSize(.small)
            .accessibilityLabel(line.name)
            Text(NumberText.short(range.upperBound))
        }
        .font(.system(size: 11).monospacedDigit())
        .foregroundStyle(theme.quiet)
    }

    @ViewBuilder private var deleteButton: some View {
        if !(isLast && entry.text.isEmpty) {
            let shown = hovering || focused
            Button {
                model.remove(entry.id)
            } label: {
                Image(systemName: "xmark")
                    .font(.system(size: 10, weight: .semibold)).foregroundStyle(theme.quiet)
                    .frame(width: 22, height: 22).contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .help("Delete this line")
            .opacity(shown ? 1 : 0)
            .allowsHitTesting(shown)
        }
    }
}
