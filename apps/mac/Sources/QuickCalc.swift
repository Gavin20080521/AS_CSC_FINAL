// Quick Calc: a small window that ⌃⌥C opens over any app, for a calculation beside the homework
// (docs/07-mac-app.md, section 3, step 24). It has a sheet of its own. How it looks is in
// QuickCalcView.swift, and how it takes over names from the large window in Borrowing.swift.
import AppKit
import SwiftUI

@MainActor
final class QuickCalc: NSObject, ObservableObject {
    /// Keys that are typed are for its sheet, and so are the menus.
    @Published private(set) var hasKeyboard = false
    /// Shows the large window, which gets the lines with ⤢.
    var showLargeWindow: () -> Void = {}

    private let sheets: Sheets
    private var loaded: SheetModel?
    private(set) var panel: QuickPanel?
    /// How far the window went up to have room for its keypad.
    private var raised: CGFloat = 0

    init(_ sheets: Sheets) { self.sheets = sheets }

    /// Its sheet, which nobody reads from the disk before the window is opened.
    var model: SheetModel {
        if let loaded { return loaded }
        let storage = sheets.storage(Storage.quick)?.starting()
        let model = SheetModel(
            storage: storage, saved: storage?.load() ?? SavedSheet(lines: []), hasGraph: false)
        model.lender = { [weak self] in self?.sheets.current }
        model.closeWindow = { [weak self] in self?.close() }
        model.copiedResult = { [weak self] in self?.close() }
        model.keypad.opened = { [weak self] in self?.keypadChanged() }
        loaded = model
        return model
    }

    var isOpen: Bool { panel?.isVisible ?? false }

    // MARK: Opening and closing

    /// ⌃⌥C. If the window is open but something else has the keyboard, it gets that first.
    func toggle() { isOpen && hasKeyboard ? close() : open() }

    func open() {
        let panel = panel ?? makePanel()
        if !panel.isVisible {
            if model.isBlank { model.setUnit(degrees: sheets.current.degrees) }
            raised = 0
            panel.setFrame(frame(on: QuickCalc.screen), display: false)
        }
        // The cursor is in the empty line at the end: the next keys are for it.
        if !panel.isVisible || model.cursor == nil, let last = model.entries.last {
            model.requestFocus(last.id, caret: .end)
        }
        panel.contentView?.layoutSubtreeIfNeeded()
        panel.makeKeyAndOrderFront(nil)
        model.typist()
        if AppDelegate.isTest { gotKeyboard() }
    }

    func close() {
        guard let panel, panel.isVisible else { return }
        keepPlace()
        model.leave()
        panel.orderOut(nil)
        lostKeyboard()
    }

    func gotKeyboard() {
        if !hasKeyboard { hasKeyboard = true }
        model.findBorrowed()  // the large window can have something else now
    }

    /// It stays open: one can look at it while one writes somewhere else.
    func lostKeyboard() {
        if hasKeyboard { hasKeyboard = false }
        model.closeLists()
    }

    /// `dark` is for pictures.
    @discardableResult
    func makePanel(dark: Bool? = nil) -> QuickPanel {
        let panel = QuickPanel()
        panel.contentView = QuickPanel.Content(
            rootView: QuickCalcView(quick: self, model: model, keypad: model.keypad, dark: dark))
        panel.closes = { [weak self] in self?.close() }
        panel.delegate = self
        self.panel = panel
        return panel
    }

    /// On the way out. Returns its sheet if it cannot be saved and something would be lost.
    func saveBeforeQuitting() -> [SheetModel] {
        if isOpen { keepPlace() }
        return [loaded].compactMap { $0 }.filter { !$0.saveBeforeQuitting() }
    }

    // MARK: What its buttons do

    /// ⤢: the lines become a new sheet in the large window, which has a graph. ⌘Z brings them back
    /// here.
    func expand() {
        model.openCell?.take()
        let lines = model.isBlank ? nil : model.saved
        close()
        if let lines, sheets.open(lines) { model.clear() }
        showLargeWindow()
    }

    func clear() {
        model.openCell?.take()
        model.clear()
    }

    // MARK: Where it is

    /// The part of the active screen where windows are.
    private static var screen: CGRect {
        NSScreen.main?.visibleFrame ?? CGRect(x: 0, y: 0, width: 1280, height: 720)
    }

    private func keypadHeight(_ width: CGFloat) -> CGFloat {
        model.keypad.isOpen ? QuickCalcView.keys(model.keypad, width: width).size.height : 0
    }

    private func frame(on screen: CGRect) -> CGRect {
        let place = sheets.remembered.state.quick ?? QuickPlace()
        var frame = place.frame(on: screen)
        frame.addBelow(keypadHeight(frame.width))
        return frame.movedUp(into: screen)
    }

    private func keepPlace() {
        guard let panel else { return }
        var frame = panel.frame
        frame.origin.y -= raised
        frame.addBelow(-keypadHeight(frame.width))
        let place = QuickPlace(frame, on: panel.screen?.visibleFrame ?? QuickCalc.screen)
        if sheets.remembered.state.quick != place { sheets.remembered.state.quick = place }
    }

    /// The window gets higher by the keypad, downwards if there is room, and lower again.
    private func keypadChanged() {
        guard let panel else { return }
        var frame = panel.frame
        let keys = QuickCalcView.keys(model.keypad, width: frame.width).size.height
        if model.keypad.isOpen {
            frame.addBelow(keys)
            let placed = frame.movedUp(into: panel.screen?.visibleFrame ?? frame)
            raised = placed.minY - frame.minY
            frame = placed
        } else {
            frame.addBelow(-keys)
            frame.origin.y -= raised
            raised = 0
        }
        panel.fit(keypad: keypadHeight(frame.width))
        panel.setFrame(frame, display: true)
    }
}

extension QuickCalc: NSWindowDelegate {
    func windowDidBecomeKey(_ notification: Notification) { gotKeyboard() }
    func windowDidResignKey(_ notification: Notification) { lostKeyboard() }

    func windowWillStartLiveResize(_ notification: Notification) { raised = 0 }

    func windowWillMove(_ notification: Notification) { raised = 0 }  // somebody drags it
}

/// Where the small window was, for the next time. That can be on another screen: so its place is a
/// part of the room around it.
struct QuickPlace: Codable, Equatable {
    var x = 0.97  // 0 at the left edge of the screen, 1 at the right one
    var y = 0.04  // 0 at the top
    var width = 400.0
    var height = 231.0  // without the keypad
    static let least = CGSize(width: 320, height: 131)

    init() {}

    init(_ frame: CGRect, on screen: CGRect) {
        func part(_ distance: CGFloat, of room: CGFloat) -> Double {
            room > 0 ? min(max(distance / room, 0), 1) : 0
        }
        x = part(frame.minX - screen.minX, of: screen.width - frame.width)
        y = part(screen.maxY - frame.maxY, of: screen.height - frame.height)
        (width, height) = (frame.width, frame.height)
    }

    func frame(on screen: CGRect) -> CGRect {
        let width = min(max(width, QuickPlace.least.width), screen.width)
        let height = min(max(height, QuickPlace.least.height), screen.height)
        return CGRect(
            x: (screen.minX + x * (screen.width - width)).rounded(),
            y: (screen.maxY - y * (screen.height - height) - height).rounded(), width: width,
            height: height)
    }
}

extension CGRect {
    /// The same top edge, and more below it. y goes up, as on the screen.
    fileprivate mutating func addBelow(_ more: CGFloat) {
        origin.y -= more
        size.height += more
    }

    fileprivate func movedUp(into screen: CGRect) -> CGRect {
        offsetBy(dx: 0, dy: max(0, min(screen.minY - minY, screen.maxY - maxY)))
    }
}

/// A window that stays over the others and gets the keyboard without making Calc the active app: the
/// cursor in the homework stays where it is.
final class QuickPanel: NSPanel {
    final class Content: NSHostingView<QuickCalcView> {
        /// The click that gives the window the keyboard counts, too.
        override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }
    }
    var closes: () -> Void = {}

    init() {
        super.init(
            contentRect: CGRect(x: 0, y: 0, width: QuickPlace().width, height: QuickPlace().height),
            styleMask: [.nonactivatingPanel, .titled, .closable, .resizable, .fullSizeContentView],
            backing: .buffered, defer: true)
        title = "Quick Calc"  // for VoiceOver
        titleVisibility = .hidden
        titlebarAppearsTransparent = true
        for button in [NSWindow.ButtonType.closeButton, .miniaturizeButton, .zoomButton] {
            standardWindowButton(button)?.isHidden = true
        }
        level = .floating
        hidesOnDeactivate = false
        canHide = false  // ⌘H hides the large window, and ⌃⌥C still opens this one
        collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary, .canJoinAllApplications]
        animationBehavior = .none
        isReleasedWhenClosed = false
        fit(keypad: 0)
    }

    /// It cannot be made so small that no line would be there.
    func fit(keypad height: CGFloat) {
        contentMinSize = CGSize(
            width: QuickPlace.least.width, height: QuickPlace.least.height + height)
    }

    /// Not in the self-test: it would take the keyboard away from whoever uses the Mac.
    override var canBecomeKey: Bool { !AppDelegate.isTest }
    override var canBecomeMain: Bool { false }

    // ⌘W, and Esc while no line has the cursor
    override func performClose(_ sender: Any?) { closes() }
    override func cancelOperation(_ sender: Any?) { closes() }
}
