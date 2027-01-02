// √x in the menu bar, while Calc stays open without a window (docs/07-mac-app.md, section 3, step
// 24). A click opens Quick Calc, and a right click the menu.
import AppKit
import SwiftUI

@MainActor
final class MenuBarIcon: NSObject {
    struct Choice {
        let title: String
        var key = ""
        let act: @MainActor () -> Void
    }
    private let click: () -> Void
    private let choices: [Choice]
    private var item: NSStatusItem?
    private var rightClicks: Any?
    private var message: NSPopover?

    init(click: @escaping () -> Void, choices: [Choice]) {
        (self.click, self.choices) = (click, choices)
    }

    /// What one can press instead of a click: ⌃⌥C
    var shortcut = Shortcut.standard { didSet { item?.button?.toolTip = toolTip } }
    private var toolTip: String {
        shortcut.key.isEmpty ? "Quick Calc" : "Quick Calc (\(shortcut.text))"
    }

    var isShown: Bool {
        get { item != nil }
        set {
            guard newValue != isShown else { return }
            guard newValue else {
                closeMessage()
                item.map(NSStatusBar.system.removeStatusItem)
                rightClicks.map(NSEvent.removeMonitor)
                (item, rightClicks) = (nil, nil)
                return
            }
            let item = NSStatusBar.system.statusItem(withLength: NSStatusItem.squareLength)
            let image = NSImage(systemSymbolName: "x.squareroot", accessibilityDescription: nil)
            image?.isTemplate = true
            item.button?.image = image
            item.button?.toolTip = toolTip
            item.button?.setAccessibilityLabel("Quick Calc")
            item.button?.target = self
            item.button?.action = #selector(clicked)
            item.button?.sendAction(on: .leftMouseDown)
            self.item = item
            // Before the button gets them: it would wait until the mouse button is let go, which the
            // menu has seen already, and Calc would hang until the next click.
            rightClicks = NSEvent.addLocalMonitorForEvents(
                matching: [.leftMouseDown, .rightMouseDown]
            ) { [weak self] event in
                let isRight =
                    event.type == .rightMouseDown || event.modifierFlags.contains(.control)
                guard let self, isRight, let window = event.window,
                    window === self.item?.button?.window
                else { return event }
                self.openMenu()
                return nil
            }
        }
    }

    /// What `say` shows is read, or is not right any more.
    func closeMessage() { message?.close() }

    @objc private func clicked() { click() }

    private func openMenu() {
        closeMessage()
        item?.menu = menu
        item?.button?.performClick(nil)
        item?.menu = nil  // the next click is for Quick Calc again
    }

    var menu: NSMenu {
        let menu = NSMenu()
        for choice in choices {
            if choice.title.hasPrefix("Quit") { menu.addItem(.separator()) }
            let item = ActionItem(choice.title, choice.act)
            item.keyEquivalent = choice.key
            menu.addItem(item)
        }
        return menu
    }

    /// Under the icon, until it is clicked or for 15 seconds: where Calc is now that its window is
    /// closed.
    func say(_ title: String, _ text: String) {
        guard let button = item?.button, button.window?.screen != nil else { return }
        let popover = NSPopover()
        popover.behavior = .applicationDefined
        popover.contentViewController = NSHostingController(
            rootView: VStack(alignment: .leading, spacing: 5) {
                Text(title).font(.headline)
                Text(text).fixedSize(horizontal: false, vertical: true)
            }
            .frame(width: 250, alignment: .leading).padding(14).contentShape(Rectangle())
            .onTapGesture { [weak popover] in popover?.close() })
        message = popover
        popover.show(relativeTo: button.bounds, of: button, preferredEdge: .minY)
        onMain(after: 15) { [weak popover] in popover?.close() }
    }
}
