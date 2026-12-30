// How the keypad looks (Keypad.swift says what is on it): its keys, the list of functions, and the
// button in the lower left corner that opens it.
import AppKit
import SwiftUI

struct KeypadView: View {
    let model: SheetModel
    let layout: KeypadLayout
    let theme: Theme

    var body: some View {
        KeyGridView(
            content: KeyGrid.Content(
                places: layout.places, gap: layout.gap, letterSize: layout.letterSize, theme: theme),
            label: "Keypad", press: model.press
        )
        .frame(width: layout.size.width, height: layout.size.height)
        .background(theme.keypad)
        .overlay(alignment: .top) { theme.majorGrid.frame(height: 1) }
    }
}

/// The list over the functions key: as high as there is room for, and it scrolls.
struct FunctionListView: View {
    let model: SheetModel
    let theme: Theme
    let space: CGSize  // for it, with its margins
    private let layout: FunctionLayout

    init(model: SheetModel, theme: Theme, space: CGSize) {
        self.model = model
        self.theme = theme
        self.space = space
        layout = FunctionLayout(width: space.width)
    }

    var body: some View {
        ScrollView(.vertical) {
            KeyGridView(
                content: KeyGrid.Content(
                    places: layout.places, titles: layout.titles, gap: FunctionLayout.gap,
                    letterSize: 15, theme: theme),
                label: "Functions", press: model.press
            )
            .frame(width: layout.size.width, height: layout.size.height)
        }
        .frame(width: layout.size.width, height: layout.height(in: space.height))
        .background(theme.keypadList)
        .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
        .modifier(ListCard(theme: theme))
    }
}

/// Opens and closes the keypad: a button in the corner, or a tab on the keypad while that is open.
struct KeypadToggle: View {
    let isOpen: Bool
    let theme: Theme
    let action: () -> Void
    @LocalState private var hovering = false

    /// How much of the sheet is behind it, from below.
    static func height(isOpen: Bool) -> CGFloat { isOpen ? 28 : 46 }

    var body: some View {
        let corner: CGFloat = 8
        let shape = UnevenRoundedRectangle(
            topLeadingRadius: corner, bottomLeadingRadius: isOpen ? 0 : corner,
            bottomTrailingRadius: isOpen ? 0 : corner, topTrailingRadius: corner, style: .continuous
        )
        Button {
            if !isSecondClick() { action() }
        } label: {
            HStack(spacing: 6) {
                Image(systemName: "keyboard").font(.system(size: 17))
                Image(systemName: isOpen ? "arrowtriangle.down.fill" : "arrowtriangle.up.fill")
                    .font(.system(size: 7))
            }
            .foregroundStyle(hovering ? theme.ink : theme.quiet)
            .frame(width: 58, height: isOpen ? 26 : 36)
            .background {
                shape.fill(theme.keypad)
                    .shadow(
                        color: .black.opacity(isOpen ? 0 : theme.dark ? 0.5 : 0.14), radius: 2, y: 1
                    )
            }
            .overlay { shape.stroke(theme.majorGrid) }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .onHover { hovering = $0 }
        // The lines under it would show the pointer for text.
        .onContinuousHover { if case .active = $0 { NSCursor.arrow.set() } }
        .help(isOpen ? "Hide the keypad (⌘K)" : "Show the keypad (⌘K)")
        .accessibilityLabel(isOpen ? "Hide Keypad" : "Show Keypad")
        .padding(.leading, 8)
        .padding(.bottom, isOpen ? 0 : 8)
    }
}

/// Tells the keypad which window it types in.
struct KeypadWindow: NSViewRepresentable {
    let keypad: Keypad

    func makeNSView(context: Context) -> Finder {
        let view = Finder()
        view.keypad = keypad
        return view
    }
    func updateNSView(_ view: Finder, context: Context) {}

    final class Finder: NSView {
        weak var keypad: Keypad?

        override func viewDidMoveToWindow() {
            super.viewDidMoveToWindow()
            if let window { keypad?.window = window }
        }
        override func hitTest(_ point: NSPoint) -> NSView? { nil }
    }
}

// MARK: The keys

/// Keys side by side. This is a view of AppKit: a key does its work when it is pressed, as on a
/// keyboard, and not when it is let go, and one that is held down can go on. It never takes the
/// keyboard, so the cursor stays where it is.
final class KeyGrid: NSView, NSViewToolTipOwner {
    struct Content: Equatable {
        var places: [KeyPlace] = []
        var titles: [FunctionLayout.Title] = []
        var gap: CGFloat = 0
        var letterSize: CGFloat = 0
        var theme = Theme(dark: false)
    }
    var content = Content() {
        didSet {
            guard content != oldValue else { return }
            if content.places.map(\.frame) != oldValue.places.map(\.frame) { release() }
            hovered = placeUnderPointer
            elements = []
            placeToolTips()
            needsDisplay = true
        }
    }
    var press: @MainActor (KeypadKey) -> Void = { _ in }
    var label = ""

    private var pressed: Int? { didSet { redraw(oldValue, pressed) } }
    private var hovered: Int? { didSet { redraw(oldValue, hovered) } }
    private var presses = 0  // counts them
    private var repeater: Timer?

    override var isFlipped: Bool { true }
    override var mouseDownCanMoveWindow: Bool { false }
    /// A click that brings the window to the front types, too.
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }

    // MARK: The mouse

    /// The key at a point. The gaps between keys belong to the nearest one.
    private func place(at point: CGPoint) -> Int? {
        let reach = -content.gap / 2
        return content.places.firstIndex {
            $0.frame.insetBy(dx: reach, dy: reach).contains(point)
        }
    }
    private var placeUnderPointer: Int? {
        guard let window, window.isVisible, NSApp.isActive else { return nil }
        let point = convert(window.mouseLocationOutsideOfEventStream, from: nil)
        return visibleRect.contains(point) ? place(at: point) : nil
    }

    override func mouseDown(with event: NSEvent) {
        guard let i = place(at: convert(event.locationInWindow, from: nil)) else { return }
        let key = content.places[i].key
        if event.clickCount > 1 {
            // The first click of a double click was on the button that opened the keypad, or has
            // turned the page already.
            if presses == 0 || key.isSwitch { return }
        }
        presses += 1
        pressed = i
        press(key)
        guard key.repeats else { return }
        let timer = Timer(
            fire: Date().addingTimeInterval(NSEvent.keyRepeatDelay),
            interval: NSEvent.keyRepeatInterval, repeats: true
        ) { [weak self] _ in MainActor.assumeIsolated { self?.press(key) } }
        RunLoop.main.add(timer, forMode: .common)
        repeater = timer
    }

    override func mouseDragged(with event: NSEvent) {
        if place(at: convert(event.locationInWindow, from: nil)) != pressed { release() }
    }

    override func mouseUp(with event: NSEvent) {
        stopRepeating()
        // A short click can be seen, too.
        let press = presses
        onMain(after: 0.08) { [weak self] in
            if let self, self.presses == press { self.pressed = nil }
        }
    }

    private func release() {
        stopRepeating()
        pressed = nil
    }

    private func stopRepeating() {
        repeater?.invalidate()
        repeater = nil
    }

    override func viewWillMove(toWindow newWindow: NSWindow?) {
        super.viewWillMove(toWindow: newWindow)
        if newWindow == nil { release() }
    }

    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        trackingAreas.forEach(removeTrackingArea)
        addTrackingArea(
            NSTrackingArea(
                rect: .zero,
                options: [
                    .mouseMoved, .mouseEnteredAndExited, .activeInActiveApp, .inVisibleRect,
                ],
                owner: self))
    }
    override func mouseEntered(with event: NSEvent) { hover(event) }
    override func mouseMoved(with event: NSEvent) { hover(event) }
    override func mouseExited(with event: NSEvent) { hovered = nil }
    private func hover(_ event: NSEvent) {
        NSCursor.arrow.set()
        let now = place(at: convert(event.locationInWindow, from: nil))
        if now != hovered { hovered = now }
    }

    private func placeToolTips() {
        removeAllToolTips()
        for place in content.places where !place.key.help.isEmpty {
            addToolTip(place.frame, owner: self, userData: nil)
        }
    }

    func view(
        _ view: NSView, stringForToolTip tag: NSView.ToolTipTag, point: NSPoint,
        userData data: UnsafeMutableRawPointer?
    ) -> String {
        place(at: point).map { content.places[$0].key.help } ?? ""
    }

    // MARK: Drawing

    private func redraw(_ places: Int?...) {
        for case let i? in places where content.places.indices.contains(i) {
            setNeedsDisplay(content.places[i].frame.insetBy(dx: -2, dy: -3))
        }
    }

    override func draw(_ dirtyRect: NSRect) {
        guard let cg = NSGraphicsContext.current?.cgContext else { return }
        let theme = content.theme
        for title in content.titles where title.frame.intersects(dirtyRect) {
            NSAttributedString(
                string: title.text,
                attributes: [
                    .font: NSFont.systemFont(ofSize: 11, weight: .medium),
                    .foregroundColor: NSColor(cgColor: theme.quietCG) ?? .secondaryLabelColor,
                ]
            ).draw(at: CGPoint(x: title.frame.minX, y: title.frame.minY + 4))
        }
        for (i, place) in content.places.enumerated()
        where place.frame.insetBy(dx: -2, dy: -3).intersects(dirtyRect) {
            let state: Theme.KeyState =
                i == pressed || place.isOn ? .pressed : i == hovered ? .hovered : .normal
            let shape = CGPath(
                roundedRect: place.frame, cornerWidth: 5, cornerHeight: 5, transform: nil)
            cg.saveGState()
            cg.setShadow(offset: CGSize(width: 0, height: -1), blur: 1, color: theme.keyShadowCG)
            cg.setFillColor(theme.keyCG(place.key.tone, state))
            cg.addPath(shape)
            cg.fillPath()
            cg.restoreGState()
            draw(place.key.face, in: place.frame, theme.keyInkCG(place.key.tone), cg)
        }
    }

    private func draw(_ face: KeypadKey.Face, in frame: CGRect, _ ink: CGColor, _ cg: CGContext) {
        let size = content.letterSize
        let box: Box
        switch face {
        case .symbol(let name):
            let color = NSColor(cgColor: ink) ?? .labelColor
            let look = NSImage.SymbolConfiguration(pointSize: size * 0.76, weight: .medium)
                .applying(.init(paletteColors: [color]))
            guard
                let image = NSImage(systemSymbolName: name, accessibilityDescription: nil)?
                    .withSymbolConfiguration(look)
            else { return }
            image.draw(
                in: CGRect(
                    x: frame.midX - image.size.width / 2, y: frame.midY - image.size.height / 2,
                    width: image.size.width, height: image.size.height),
                from: .zero, operation: .sourceOver, fraction: 1, respectFlipped: true, hints: nil)
            return
        case .words(let words):
            func text(_ size: CGFloat) -> NSAttributedString {
                NSAttributedString(
                    string: words,
                    attributes: [
                        .font: NSFont.systemFont(ofSize: size),
                        .foregroundColor: NSColor(cgColor: ink) ?? .labelColor,
                    ])
            }
            let widest = text(12.5).size().width
            let fitting = text(min(12.5, 12.5 * (frame.width - 5) / widest))
            let area = fitting.size()
            fitting.draw(
                at: CGPoint(x: frame.midX - area.width / 2, y: frame.midY - area.height / 2))
            return
        case .sign(let sign):
            // Words such as sin are smaller than signs.
            let isWord = sign.count > 1
            box = FormulaLayout.box(
                Formula(kind: .function, text: sign), size: isWord ? min(size, 16) : size,
                color: ink)
        case .letter(let letter):
            box = FormulaLayout.box(Formula(kind: .name, text: letter), size: size, color: ink)
        case .line(let text):
            box = FormulaLayout.box(
                KeyGrid.row(text), size: size * 0.9, style: FormulaStyle(ink: ink))
        }
        // All are on one line: the middle of a digit is in the middle of the key.
        let scale = min(1, (frame.width - 5) / max(box.width, 1))
        cg.saveGState()
        cg.translateBy(
            x: frame.midX - box.width * scale / 2, y: frame.midY + size * 0.33 * scale)
        cg.scaleBy(x: scale, y: scale)
        box.draw(cg, .zero)
        cg.restoreGState()
    }

    /// How the sheet shows a text.
    private static func row(_ text: String) -> TypedRow {
        if let row = rows[text] { return row }
        let row = Sheet(TypedSheet(texts: [text])).lines[0].typed
        rows[text] = row
        return row
    }
    private static var rows: [String: TypedRow] = [:]

    // MARK: For VoiceOver and other programs: a group of buttons

    final class KeyElement: NSAccessibilityElement {
        private weak var grid: KeyGrid?
        private let place: KeyPlace

        init(_ grid: KeyGrid, _ place: KeyPlace) {
            (self.grid, self.place) = (grid, place)
            super.init()
            setAccessibilityRole(.button)
            setAccessibilityParent(grid)
            setAccessibilityLabel(place.key.name)
            if !place.key.help.isEmpty { setAccessibilityHelp(place.key.help) }
        }

        override func accessibilityFrameInParentSpace() -> NSRect {
            // y goes up there.
            guard let grid else { return .zero }
            var frame = place.frame
            frame.origin.y = grid.bounds.height - frame.maxY
            return frame
        }
        override func accessibilityPerformPress() -> Bool {
            guard let grid else { return false }
            grid.press(place.key)
            return true
        }
    }
    private var elements: [KeyElement] = []

    override func isAccessibilityElement() -> Bool { true }
    override func accessibilityRole() -> NSAccessibility.Role? { .group }
    override func accessibilityLabel() -> String? { label }
    override func accessibilityChildren() -> [Any]? {
        if elements.isEmpty { elements = content.places.map { KeyElement(self, $0) } }
        return elements
    }
}

struct KeyGridView: NSViewRepresentable {
    let content: KeyGrid.Content
    let label: String
    let press: @MainActor (KeypadKey) -> Void

    func makeNSView(context: Context) -> KeyGrid {
        let view = KeyGrid(frame: .zero)
        update(view)
        return view
    }
    func updateNSView(_ view: KeyGrid, context: Context) { update(view) }

    private func update(_ view: KeyGrid) {
        view.press = press
        view.label = label
        view.content = content
    }
}
