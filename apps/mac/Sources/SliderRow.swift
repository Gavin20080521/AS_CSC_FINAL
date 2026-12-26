// The slider under a line such as a = 3: ▶, the slider between its two ends, and its step.
import SwiftUI

struct SliderRow: View {
    let model: SheetModel  // only for what is done with it
    let id: Int
    let name: String  // of the line: a
    let value: Double
    let span: SliderSpan
    let playing: Bool
    let active: Bool  // the line is chosen, or the pointer is over it
    let theme: Theme

    var body: some View {
        HStack(spacing: 7) {
            PlayButton(name: name, playing: playing, theme: theme) { model.play(id) }
            field(
                .low, span.low, "Smallest \(name)", help: "The left end. Click to type another one")
            Slider(
                value: Binding(get: { value }, set: { model.slide(id, to: $0) }),
                in: span.low.value...span.high.value,
                onEditingChanged: { editing in
                    if editing { model.slideStarted(id) } else { model.slideEnded(id) }
                }
            )
            .controlSize(.small)
            .help("Drag, or press ⌥↑ and ⌥↓ in the line")
            .accessibilityLabel(name)
            field(
                .high, span.high, "Largest \(name)",
                help: "The right end. Click to type another one")
            // Its place is always there, so that nothing moves when the line is chosen.
            HStack(spacing: 5) {
                Text("step").font(.system(size: 12)).foregroundStyle(theme.quiet)
                field(
                    .step, span.step, "Step of \(name)",
                    help: "0.5 stops at every 0.5 from the left end. Empty for no stops")
            }
            .opacity(active || span.step != nil ? 1 : 0)
        }
    }

    private func field(
        _ part: SheetModel.SliderPart, _ number: TypedNumber?, _ label: String, help: String
    ) -> some View {
        NumberField(
            shown: .number(number), name: label, help: help, group: id, order: part.rawValue,
            framed: active, theme: theme,
            began: { model.select(id) },
            accept: { model.setSlider(part, of: id, to: $0) },
            done: { model.requestFocus(id, caret: .end) })
    }
}

/// ▶: the slider goes back and forth by itself; ⏸ while it does.
private struct PlayButton: View {
    let name: String
    let playing: Bool
    let theme: Theme
    let action: () -> Void
    @LocalState private var hovering = false

    var body: some View {
        Button(action: action) {
            Image(systemName: playing ? "pause.fill" : "play.fill")
                .font(.system(size: 10.5)).foregroundStyle(theme.ink)
                .frame(width: 26, height: 22)
                .background {
                    let shape = RoundedRectangle(cornerRadius: 6)
                    shape.fill(hovering ? theme.minorGrid : theme.sheet)
                    shape.stroke(theme.majorGrid)
                }
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .onHover { hovering = $0 }
        .help(playing ? "Stop" : "Let \(name) go back and forth")
        .accessibilityLabel(playing ? "Stop \(name)" : "Play \(name)")
    }
}
