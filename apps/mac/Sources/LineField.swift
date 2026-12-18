// The text field of a line. It is an AppKit field rather than a SwiftUI TextField, because the keys
// of the sheet need to know where the cursor is (Return splits a line, Backspace at the start joins
// two), pasting several lines needs to make several lines, and smart quotes must be off: f'(2)
// needs a straight '.
import AppKit
import SwiftUI

/// The editor of a line's text field. Each field has its own, set up for typing mathematics.
final class LineEditor: NSTextView {
    /// Where Paste reads from; the self-test uses its own, to leave the user's clipboard alone.
    static var pasteboard = NSPasteboard.general
    /// The field being edited (its cell says so when it hands out the editor).
    weak var field: LineTextField?

    static func make() -> LineEditor {
        let editor = LineEditor(frame: .zero)
        editor.isFieldEditor = true
        editor.isRichText = false
        editor.importsGraphics = false
        editor.allowsUndo = false  // the sheet undoes typing, together with its other changes
        editor.isAutomaticQuoteSubstitutionEnabled = false
        editor.isAutomaticDashSubstitutionEnabled = false
        editor.isAutomaticTextReplacementEnabled = false
        editor.isAutomaticSpellingCorrectionEnabled = false
        editor.isContinuousSpellCheckingEnabled = false
        editor.isGrammarCheckingEnabled = false
        editor.isAutomaticDataDetectionEnabled = false
        editor.isAutomaticLinkDetectionEnabled = false
        editor.isAutomaticTextCompletionEnabled = false
        editor.smartInsertDeleteEnabled = false
        editor.inlinePredictionType = .no
        if #available(macOS 15.0, *) { editor.writingToolsBehavior = .none }
        return editor
    }

    override func paste(_ sender: Any?) {
        if !pasteLines() { super.paste(sender) }
    }

    override func pasteAsPlainText(_ sender: Any?) {
        if !pasteLines() { super.pasteAsPlainText(sender) }
    }

    /// Text with line breaks becomes several lines. False for other text, which pastes as usual.
    private func pasteLines() -> Bool {
        guard let text = LineEditor.pasteboard.string(forType: .string),
            text.contains(where: \.isNewline), let field, let model = field.model
        else { return false }
        model.paste(text, into: field.lineID, replacing: selectedRange())
        return true
    }
}

final class LineCell: NSTextFieldCell {
    private var editor: LineEditor?

    /// Mathematics is typed with Latin letters: with a Chinese input method on, macOS switches to a
    /// Latin one while a line has the cursor, and back afterwards, as it does for passwords. (The
    /// cell gives this to its editor when editing begins; set on the editor, it would be replaced.)
    func typeLatinLetters() {
        allowedInputSourceLocales = [NSAllRomanInputSourcesLocaleIdentifier]
    }

    override func fieldEditor(for controlView: NSView) -> NSTextView? {
        let editor = self.editor ?? LineEditor.make()
        self.editor = editor
        editor.field = controlView as? LineTextField
        return editor
    }
}

final class LineTextField: NSTextField {
    var lineID = 0
    weak var model: SheetModel?

    override class var cellClass: AnyClass? {
        get { LineCell.self }
        set {}
    }

    override func becomeFirstResponder() -> Bool {
        let accepted = super.becomeFirstResponder()
        if accepted { model?.fieldBegan(lineID) }
        return accepted
    }

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        take(pending)
    }

    private var pending: SheetModel.FocusRequest?
    private var taken = 0  // the serial of the last request handled

    /// Gets the cursor when the sheet asks for it, as after Return. Later, not now: this is called
    /// while SwiftUI updates the window, and the cursor changes what the window shows.
    func take(_ request: SheetModel.FocusRequest?) {
        guard let request, request.serial != taken else { return }
        pending = request
        guard window != nil else { return }  // viewDidMoveToWindow comes back here
        taken = request.serial
        onMain { [weak self] in
            guard let self, let window = self.window, let model = self.model,
                model.focusRequest == request
            else { return }
            if self.currentEditor() == nil { window.makeFirstResponder(self) }
            if let editor = self.currentEditor() {
                let length = (self.stringValue as NSString).length
                editor.selectedRange = NSRange(location: min(request.caret, length), length: 0)
            }
            model.focusRequestDone(request)
        }
    }
}

struct LineField: NSViewRepresentable {
    let model: SheetModel
    let id: Int
    let text: String
    let placeholder: String
    /// The sheet's request for the cursor, if it is for this line.
    let request: SheetModel.FocusRequest?
    let theme: Theme

    static let fontSize: CGFloat = 17

    func makeCoordinator() -> Coordinator { Coordinator() }

    func makeNSView(context: Context) -> LineTextField {
        let field = LineTextField(frame: .zero)
        field.model = model
        field.lineID = id
        field.delegate = context.coordinator
        field.isBordered = false
        field.isBezeled = false
        field.drawsBackground = false
        field.focusRingType = .none
        field.usesSingleLineMode = true
        field.lineBreakMode = .byClipping
        field.cell?.isScrollable = true
        field.cell?.wraps = false
        field.font = NSFont.systemFont(ofSize: LineField.fontSize)
        (field.cell as? LineCell)?.typeLatinLetters()
        field.setContentHuggingPriority(.defaultLow, for: .horizontal)
        field.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
        field.setAccessibilityLabel("Line")
        update(field)
        field.take(request)
        return field
    }

    func updateNSView(_ field: LineTextField, context: Context) {
        update(field)
        field.take(request)
    }

    private func update(_ field: LineTextField) {
        field.lineID = id
        if field.stringValue != text { field.stringValue = text }
        if field.textColor != theme.inkNS { field.textColor = theme.inkNS }
        if field.placeholderAttributedString?.string != placeholder {
            field.placeholderAttributedString = NSAttributedString(
                string: placeholder,
                attributes: [.font: NSFont.systemFont(ofSize: 15), .foregroundColor: theme.quietNS])
        }
    }

    func sizeThatFits(_ proposal: ProposedViewSize, nsView: LineTextField, context: Context)
        -> CGSize?
    {
        CGSize(width: proposal.width ?? 200, height: ceil(nsView.intrinsicContentSize.height))
    }

    @MainActor
    final class Coordinator: NSObject, NSTextFieldDelegate {
        func controlTextDidChange(_ notification: Notification) {
            guard let field = notification.object as? LineTextField else { return }
            field.model?.type(field.stringValue, in: field.lineID)
        }

        func controlTextDidEndEditing(_ notification: Notification) {
            guard let field = notification.object as? LineTextField, let model = field.model else {
                return
            }
            // This can come while SwiftUI takes the field out of the window.
            let id = field.lineID
            onMain { model.fieldEnded(id) }
        }

        /// The keys that move between lines. True if the sheet handled the key.
        func control(_ control: NSControl, textView: NSTextView, doCommandBy selector: Selector)
            -> Bool
        {
            guard let field = control as? LineTextField, let model = field.model else {
                return false
            }
            let id = field.lineID
            let selection = textView.selectedRange()
            let length = (textView.string as NSString).length
            // Going to another line keeps the cursor's place; from the end, to the end.
            let caret = selection.location >= length ? Int.max : selection.location
            switch selector {
            case #selector(NSResponder.insertNewline(_:)),
                #selector(NSResponder.insertNewlineIgnoringFieldEditor(_:)),
                #selector(NSResponder.insertLineBreak(_:)):
                model.newLine(at: id, selection: selection)
                return true
            case #selector(NSResponder.moveUp(_:)):
                return model.moveFocus(from: id, by: -1, caret: caret)
            case #selector(NSResponder.moveDown(_:)):
                return model.moveFocus(from: id, by: 1, caret: caret)
            case #selector(NSResponder.insertTab(_:)):
                return model.moveFocus(from: id, by: 1, caret: Int.max)
            case #selector(NSResponder.insertBacktab(_:)):
                return model.moveFocus(from: id, by: -1, caret: Int.max)
            case #selector(NSResponder.insertTabIgnoringFieldEditor(_:)):
                return true  // no tab characters in a line
            case #selector(NSResponder.deleteBackward(_:)):
                guard selection.length == 0 && selection.location == 0 else { return false }
                return model.backspaceAtStart(of: id)
            case #selector(NSResponder.deleteForward(_:)):
                guard selection.length == 0 && selection.location == length else { return false }
                return model.deleteAtEnd(of: id)
            case #selector(NSResponder.cancelOperation(_:)):
                field.window?.makeFirstResponder(nil)
                return true
            default:
                return false
            }
        }
    }
}
