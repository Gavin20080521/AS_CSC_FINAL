// A number that becomes a text field when it is clicked: the ends and the step of a slider, and of
// the x of a table (docs/07-mac-app.md, section 3, step 22). What is typed counts after Return, Tab
// or a click elsewhere; Esc takes it back. It can be mathematics, such as 2pi.
import AppKit
import SwiftUI

struct NumberField: View {
    /// What is seen, "2π", and what the cursor finds, "2pi".
    struct Shown: Equatable {
        var label = ""
        var input = ""

        /// Nil: an empty field.
        static func number(_ number: TypedNumber?) -> Shown {
            guard let number else { return Shown() }
            let label = number.label
            // What is seen can be typed too, if it can be read back.
            let isSame = TypedNumber(label, degrees: false)?.value == number.value
            return Shown(label: label, input: isSame ? label : number.text)
        }

        /// A text that can also have names of the sheet: a + 1.
        static func typed(_ text: String) -> Shown {
            Shown(label: TypedNumber(text, degrees: false)?.label ?? text, input: text)
        }
    }
    let shown: Shown
    let name: String  // for VoiceOver
    let help: String
    /// Tab goes from one field to the next in the same group, and from the last one back to its line.
    let group: Int
    let order: Int
    let framed: Bool
    let theme: Theme
    var narrowest: CGFloat = 26
    var widest: CGFloat = 96
    /// The cursor goes here as soon as the field is there.
    var takesCursor = false
    /// The cursor is here now.
    let began: () -> Void
    /// Takes what was typed; false if it cannot be that.
    let accept: (String) -> Bool
    /// The cursor goes back to where it came from.
    let done: () -> Void
    /// Tab, if no other field of the group is there; nil: the same as Return.
    var tabbed: (() -> Void)?
    /// The cursor is somewhere else, whatever brought it there.
    var left: () -> Void = {}

    @LocalState private var typed: String?  // while the cursor is here
    @LocalState private var isWrong = false

    static let height: CGFloat = 20
    private static let font = NSFont.monospacedDigitSystemFont(ofSize: 12, weight: .regular)

    var body: some View {
        let width = NSAttributedString(
            string: typed ?? shown.label, attributes: [.font: NumberField.font]
        ).size().width
        Field(
            shown: shown, name: name, help: help, group: group, order: order,
            takesCursor: takesCursor, font: NumberField.font,
            color: isWrong ? theme.bad : framed || typed != nil ? theme.ink : theme.quiet,
            changed: {
                typed = $0
                isWrong = false
            }, began: began,
            accept: { text in
                let isRight = accept(text)
                isWrong = !isRight
                return isRight
            },
            ended: {
                typed = nil
                isWrong = false
                left()
            }, done: done, tabbed: tabbed ?? done
        )
        .frame(width: max(narrowest, min(widest, ceil(width) + 16)), height: 16)
        // A click here is not one on the row as well: that would move the cursor into its line.
        .onTapGesture {}
        .padding(.vertical, (NumberField.height - 16) / 2)
        .background {
            let shape = RoundedRectangle(cornerRadius: 5)
            if typed != nil {
                shape.fill(theme.sheet)
                shape.stroke(isWrong ? theme.bad : theme.curve(0), lineWidth: 1.75)
            } else if framed {
                shape.fill(theme.sheet)
                shape.stroke(theme.majorGrid)
            }
        }
    }

    fileprivate struct Field: NSViewRepresentable {
        let shown: Shown
        let name: String
        let help: String
        let group: Int
        let order: Int
        let takesCursor: Bool
        let font: NSFont
        let color: Color
        let changed: (String) -> Void
        let began: () -> Void
        let accept: (String) -> Bool
        let ended: () -> Void
        let done: () -> Void
        let tabbed: () -> Void

        func makeCoordinator() -> Coordinator { Coordinator(self) }

        func makeNSView(context: Context) -> NumberTextField {
            let view = NumberTextField()
            view.takesCursor = takesCursor
            view.isBordered = false
            view.drawsBackground = false
            view.focusRingType = .none
            view.alignment = .center
            view.usesSingleLineMode = true
            view.offerNothing()
            view.lineBreakMode = .byClipping
            view.cell?.isScrollable = true
            view.delegate = context.coordinator
            view.coordinator = context.coordinator
            updateNSView(view, context: context)
            return view
        }

        func updateNSView(_ view: NumberTextField, context: Context) {
            context.coordinator.field = self
            view.group = group
            view.order = order
            view.font = font
            view.textColor = NSColor(color)
            view.toolTip = help
            view.setAccessibilityLabel(name)
            if view.currentEditor() == nil && view.stringValue != shown.label {
                view.stringValue = shown.label
            }
        }
    }

    @MainActor
    final class Coordinator: NSObject, NSTextFieldDelegate {
        fileprivate var field: Field
        private var atStart: String?  // the text when the cursor came; nil if it is not here

        fileprivate init(_ field: Field) { self.field = field }

        func began(_ view: NumberTextField) {
            atStart = field.shown.input
            view.stringValue = field.shown.input
            field.changed(field.shown.input)
            field.began()
        }

        /// ⌘Z in a field where something was typed takes that back, not the last step of the sheet.
        func undoTyping(in view: NumberTextField) -> Bool {
            guard let atStart, let editor = view.currentEditor(), editor.string != atStart else {
                return false
            }
            editor.string = atStart
            editor.selectAll(nil)
            field.changed(atStart)
            return true
        }

        func controlTextDidChange(_ note: Notification) {
            if let view = note.object as? NumberTextField { field.changed(view.stringValue) }
        }

        func control(
            _ control: NSControl, textView: NSTextView, doCommandBy selector: Selector
        ) -> Bool {
            guard let view = control as? NumberTextField else { return false }
            switch selector {
            case #selector(NSResponder.insertNewline(_:)):
                if take(textView.string) { leave(view) }
            case #selector(NSResponder.insertTab(_:)):
                if take(textView.string) { leave(view, by: 1) }
            case #selector(NSResponder.insertBacktab(_:)):
                if take(textView.string) { leave(view, by: -1) }
            case #selector(NSResponder.cancelOperation(_:)):
                atStart = nil
                leave(view)
            default: return false
            }
            return true
        }

        /// False if the text stays in the field, because it cannot be read.
        private func take(_ text: String) -> Bool {
            guard text != atStart else {
                atStart = nil
                return true
            }
            guard field.accept(text) else {
                NSSound.beep()
                return false
            }
            atStart = nil
            return true
        }

        /// Return and Esc go back; Tab goes `step` fields on.
        private func leave(_ view: NumberTextField, by step: Int = 0) {
            let other = step == 0 ? nil : view.neighbor(step)
            view.window?.makeFirstResponder(other)
            if other == nil { step == 0 ? field.done() : field.tabbed() }
        }

        /// The cursor goes elsewhere. This can come while SwiftUI takes the view out of the window,
        /// so what is typed counts a moment later.
        func controlTextDidEndEditing(_ note: Notification) {
            guard let view = note.object as? NumberTextField else { return }
            let text = view.stringValue
            let start = atStart
            atStart = nil
            onMain { [weak self, weak view] in
                guard let self else { return }
                if let start, text != start { _ = self.field.accept(text) }
                self.field.ended()
                if let view, view.currentEditor() == nil {
                    view.stringValue = self.field.shown.label
                }
            }
        }
    }
}

extension NSTextField {
    /// No words to complete what is typed; and no codes out of messages, which macOS offers in a
    /// field where one types digits, unless it holds a kind of content of its own.
    func offerNothing() {
        isAutomaticTextCompletionEnabled = false
        contentType = NSTextContentType(rawValue: "mathematics")
    }
}

extension NSTextView {
    /// What is typed stays as it is typed: no ’ for the ' of f'(x), and no spelling. And as in the
    /// lines, a Latin input method is used.
    func takeMathematics() {
        allowedInputSourceLocales = [NSAllRomanInputSourcesLocaleIdentifier]
        isAutomaticQuoteSubstitutionEnabled = false
        isAutomaticDashSubstitutionEnabled = false
        isAutomaticTextReplacementEnabled = false
        isAutomaticSpellingCorrectionEnabled = false
        isContinuousSpellCheckingEnabled = false
    }
}

final class NumberTextField: NSTextField {
    var group = 0
    var order = 0
    var takesCursor = false
    weak var coordinator: NumberField.Coordinator?
    private var isNew = false  // the cursor came with this event

    override var canBecomeKeyView: Bool { isInShownWindow && super.canBecomeKeyView }

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        guard takesCursor, window != nil else { return }
        onMain { [weak self] in
            guard let self, currentEditor() == nil else { return }
            window?.makeFirstResponder(self)
        }
    }

    override func becomeFirstResponder() -> Bool {
        guard super.becomeFirstResponder() else { return false }
        isNew = true
        onMain { [weak self] in self?.isNew = false }
        coordinator?.began(self)
        (currentEditor() as? NSTextView)?.takeMathematics()
        currentEditor()?.selectAll(nil)
        return true
    }

    /// The first click selects all of it, so that typing replaces it; the next one puts the cursor.
    override func mouseDown(with event: NSEvent) {
        // The window has brought the cursor here already, before it hands over the click.
        if currentEditor() == nil { window?.makeFirstResponder(self) }
        if !isNew { super.mouseDown(with: event) }
    }

    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }
    override func resetCursorRects() { addCursorRect(bounds, cursor: .iBeam) }

    override func performKeyEquivalent(with event: NSEvent) -> Bool {
        let keys = event.modifierFlags.intersection([.command, .shift, .option, .control])
        if currentEditor() != nil, keys == .command, event.charactersIgnoringModifiers == "z",
            coordinator?.undoTyping(in: self) == true
        {
            return true
        }
        return super.performKeyEquivalent(with: event)
    }

    /// The field of the same group that is `step` places after this one.
    func neighbor(_ step: Int) -> NumberTextField? {
        guard let content = window?.contentView else { return nil }
        return Offscreen.views(NumberTextField.self, in: content)
            .first { $0.group == group && $0.order == order + step }
    }
}
