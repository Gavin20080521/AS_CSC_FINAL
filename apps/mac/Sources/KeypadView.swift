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

/// The list over the functions key: as wide and as high as there is room for. It scrolls if that is
/// too little.
struct FunctionListView: View {
    let model: SheetModel
    let theme: Theme
    let space: CGSize  // for it, with its margins
    private let layout: FunctionLayout

    init(model: SheetModel, theme: Theme, space: CGSize) {
        self.model = model
        self.theme = theme
        self.space = space
        layout = FunctionLayout(
            width: space.width,
            names: model.definedKeys(2 * FunctionLayout.keysInRow(width: space.width)),
            size: model.editor?.matrixSize)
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
    static let titleFont = NSFont.systemFont(ofSize: 11, weight: .medium)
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
    /// The pointer came to another one of the squares for the size of a matrix.
    var choose: @MainActor (MatrixSize) -> Void = { _ in }
    var label = ""

    private var pressed: Int? { didSet { redraw(oldValue, pressed) } }
    private var hovered: Int? { didSet { redraw(oldValue, hovered) } }
    private var hoveredSize: MatrixSize? {
        didSet {
            guard hoveredSize != oldValue else { return }
            redraw(hovered)
            if let hoveredSize { choose(hoveredSize) }
        }
    }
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
        guard let window, window.isVisible, NSApp.isActive || window.worksAlways else {
            return nil
        }
        let point = convert(window.mouseLocationOutsideOfEventStream, from: nil)
        return visibleRect.contains(point) ? place(at: point) : nil
    }

    /// What a click at a point presses: one of the squares for the size of a matrix has that size.
    private func key(of place: KeyPlace, at point: CGPoint) -> KeypadKey {
        var key = place.key
        if let squares = place.squares { key.action = .matrix(squares.size(at: point)) }
        return key
    }

    override func mouseDown(with event: NSEvent) {
        let point = convert(event.locationInWindow, from: nil)
        guard let i = place(at: point) else { return }
        let key = key(of: content.places[i], at: point)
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
        let active: NSTrackingArea.Options =
            window?.worksAlways == true ? .activeAlways : .activeInActiveApp
        addTrackingArea(
            NSTrackingArea(
                rect: .zero,
                options: [.mouseMoved, .mouseEnteredAndExited, active, .inVisibleRect], owner: self)
        )
    }
    override func mouseEntered(with event: NSEvent) { hover(event) }
    override func mouseMoved(with event: NSEvent) { hover(event) }
    override func mouseExited(with event: NSEvent) { (hovered, hoveredSize) = (nil, nil) }
    private func hover(_ event: NSEvent) {
        NSCursor.arrow.set()
        let point = convert(event.locationInWindow, from: nil)
        let now = place(at: point)
        if now != hovered { hovered = now }
        hoveredSize = now.flatMap { content.places[$0].squares?.size(at: point) }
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
                    .font: KeyGrid.titleFont,
                    .foregroundColor: NSColor(cgColor: theme.quietCG) ?? .secondaryLabelColor,
                ]
            ).draw(at: CGPoint(x: title.frame.minX, y: title.frame.minY + 4))
        }
        for (i, place) in content.places.enumerated()
        where place.frame.insetBy(dx: -2, dy: -3).intersects(dirtyRect) {
            let state: Theme.KeyState =
                i == pressed || place.isOn ? .pressed : i == hovered ? .hovered : .normal
            if !place.isBare {
                cg.saveGState()
                cg.setShadow(
                    offset: CGSize(width: 0, height: -1), blur: 1, color: theme.keyShadowCG)
                cg.setFillColor(theme.keyCG(place.key.tone, state))
                cg.addPath(
                    CGPath(
                        roundedRect: place.frame, cornerWidth: 5, cornerHeight: 5, transform: nil))
                cg.fillPath()
                cg.restoreGState()
            }
            let ink = theme.keyInkCG(place.key.tone)
            if let squares = place.squares {
                draw(squares, i == hovered ? hoveredSize : place.size, ink, cg)
            } else {
                draw(place.key.face, in: place.frame, ink, cg)
            }
        }
    }

    private func draw(
        _ squares: SizeSquares, _ chosen: MatrixSize?, _ ink: CGColor, _ cg: CGContext
    ) {
        for size in squares.all {
            let isChosen =
                chosen.map { size.rows <= $0.rows && size.columns <= $0.columns } ?? false
            cg.setFillColor(
                isChosen
                    ? NSColor.controlAccentColor.cgColor : ink.copy(alpha: 0.14) ?? ink)
            cg.fill(squares.square(size))
        }
        let text = NSAttributedString(
            string: chosen?.text ?? "New",
            attributes: [
                .font: NSFont.systemFont(ofSize: content.letterSize * 0.74),
                .foregroundColor: NSColor(cgColor: ink) ?? .labelColor,
            ])
        let area = text.size()
        text.draw(
            at: CGPoint(
                x: squares.footer.midX - area.width / 2, y: squares.footer.midY - area.height / 2))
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
        case .title(let title):
            // All of a group in one size, and the longest one has some room beside it.
            box = FormulaLayout.box(
                Formula(kind: .function, text: title), size: min(size, 13), color: ink)
        case .letter(let letter):
            box = FormulaLayout.box(Formula(kind: .name, text: letter), size: size, color: ink)
        case .line(let text):
            box = FormulaLayout.box(
                KeyGrid.row(text), size: size * 0.9, style: FormulaStyle(ink: ink))
        case .call(let name):
            box = FormulaLayout.function(
                KeyGrid.row(name), size: size * 0.9, style: FormulaStyle(ink: ink))
        case .squares: return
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
            grid?.placeForVoiceOver(place.frame) ?? .zero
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
        if elements.isEmpty {
            elements = content.places.flatMap { place in
                guard let squares = place.squares else { return [KeyElement(self, place)] }
                return squares.all.map { size in
                    let key = KeypadKey(
                        face: .words(size.text), action: .matrix(size),
                        name: "Matrix with \(size.words)")
                    return KeyElement(self, KeyPlace(key: key, frame: squares.square(size)))
                }
            }
        }
        return elements
    }
}

extension KeyPlace {
    /// Where the squares for the size of a matrix are, if the key has them.
    var squares: SizeSquares? {
        guard case .squares(let most) = key.face else { return nil }
        return SizeSquares(most, in: frame)
    }
}

struct KeyGridView: NSViewRepresentable {
    let content: KeyGrid.Content
    let label: String
    let press: @MainActor (KeypadKey) -> Void
    var choose: @MainActor (MatrixSize) -> Void = { _ in }

    func makeNSView(context: Context) -> KeyGrid {
        let view = KeyGrid(frame: .zero)
        update(view)
        return view
    }
    func updateNSView(_ view: KeyGrid, context: Context) { update(view) }

    private func update(_ view: KeyGrid) {
        view.press = press
        view.choose = choose
        view.label = label
        view.content = content
    }
}
