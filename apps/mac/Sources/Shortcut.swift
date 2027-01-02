// The keys that open Quick Calc in every app, such as ⌃⌥C (docs/07-mac-app.md, section 3, step 24),
// and the field in the settings where one types others.
import AppKit
import Carbon.HIToolbox
import SwiftUI

struct Shortcut: Codable, Equatable {
    var code: Int  // the place of the key on the keyboard
    var flags: UInt  // ⌃⌥⇧⌘, as NSEvent.ModifierFlags has them
    var key: String  // what is on it: "C", "Space"; "" if there is no shortcut

    static let standard = Shortcut(
        code: kVK_ANSI_C, flags: NSEvent.ModifierFlags([.control, .option]).rawValue, key: "C")
    static let none = Shortcut(code: 0, flags: 0, key: "")

    private static let signs: [(NSEvent.ModifierFlags, String)] = [
        (.control, "⌃"), (.option, "⌥"), (.shift, "⇧"), (.command, "⌘"),
    ]
    private static let named = [
        kVK_Space: "Space", kVK_Return: "↩", kVK_Tab: "⇥", kVK_LeftArrow: "←",
        kVK_RightArrow: "→", kVK_UpArrow: "↑", kVK_DownArrow: "↓", kVK_F1: "F1", kVK_F2: "F2",
        kVK_F3: "F3", kVK_F4: "F4", kVK_F5: "F5", kVK_F6: "F6", kVK_F7: "F7", kVK_F8: "F8",
        kVK_F9: "F9", kVK_F10: "F10", kVK_F11: "F11", kVK_F12: "F12", kVK_F13: "F13",
        kVK_F14: "F14", kVK_F15: "F15", kVK_F16: "F16", kVK_F17: "F17", kVK_F18: "F18",
        kVK_F19: "F19",
    ]

    var modifiers: NSEvent.ModifierFlags { NSEvent.ModifierFlags(rawValue: flags) }
    static func text(_ modifiers: NSEvent.ModifierFlags) -> String {
        signs.filter { modifiers.contains($0.0) }.map(\.1).joined()
    }
    /// As menus write it: ⌃⌥C
    var text: String { Shortcut.text(modifiers) + key }

    /// For an item of a menu; nil for a key that is no letter.
    @MainActor var inMenu: KeyboardShortcut? {
        guard key.count == 1, let letter = key.lowercased().first else { return nil }
        var flags: SwiftUI.EventModifiers = []
        if modifiers.contains(.control) { flags.insert(.control) }
        if modifiers.contains(.option) { flags.insert(.option) }
        if modifiers.contains(.shift) { flags.insert(.shift) }
        if modifiers.contains(.command) { flags.insert(.command) }
        return KeyboardShortcut(KeyEquivalent(letter), modifiers: flags)
    }

    /// The keys that were pressed, or why they cannot be the shortcut.
    enum Typed: Equatable {
        case shortcut(Shortcut)
        case wrong(String)
    }
    static func typed(_ event: NSEvent) -> Typed {
        let code = Int(event.keyCode)
        let flags = event.modifierFlags.intersection([.control, .option, .shift, .command])
        let letter = event.charactersIgnoringModifiers?.uppercased() ?? ""
        let key = named[code] ?? letter.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !key.isEmpty else { return .wrong("This key cannot be used.") }
        let shortcut = Shortcut(code: code, flags: flags.rawValue, key: key)
        // One that is only a letter with ⌘ would be gone in all other apps, and with ⌥ or ⌃ alone it
        // types something.
        let isOnlyLetter = named[code] == nil || code == kVK_Return || code == kVK_Tab
        let strong = flags.subtracting(.shift)
        if isOnlyLetter && [[], .control, .option, .command].contains(strong) {
            return .wrong("Use two of ⌃, ⌥ and ⌘ with it, as in ⌃⌥C.")
        }
        if strong.isEmpty && !key.hasPrefix("F") { return .wrong("Use ⌃, ⌥ or ⌘ with it.") }
        if shortcut.isOfSystem { return .wrong("macOS uses \(shortcut.text) itself.") }
        return .shortcut(shortcut)
    }

    /// Whether macOS has it for something: Spotlight, screenshots and so on.
    private var isOfSystem: Bool {
        var list: Unmanaged<CFArray>?
        guard CopySymbolicHotKeys(&list) == noErr,
            let all = list?.takeRetainedValue() as? [[String: Any]]
        else { return false }
        return all.contains {
            $0[kHISymbolicHotKeyEnabled] as? Bool == true
                && $0[kHISymbolicHotKeyCode] as? Int == code
                && ($0[kHISymbolicHotKeyModifiers] as? Int).map { $0 & 0x1F00 } == carbonFlags
        }
    }

    fileprivate var carbonFlags: Int {
        let all: [(NSEvent.ModifierFlags, Int)] = [
            (.control, controlKey), (.option, optionKey), (.shift, shiftKey), (.command, cmdKey),
        ]
        return all.filter { modifiers.contains($0.0) }.reduce(0) { $0 | $1.1 }
    }
}

/// A shortcut that works in every app. It needs no permission of the user. If another app has the
/// same one, macOS does not say so, and both get it.
@MainActor
final class HotKey {
    private var reference: EventHotKeyRef?
    private static var act: () -> Void = {}
    private static var isListening = false

    /// From now on it is this one, or none.
    func set(_ shortcut: Shortcut?, _ act: @escaping () -> Void) {
        if let reference { UnregisterEventHotKey(reference) }
        reference = nil
        guard let shortcut, !shortcut.key.isEmpty else { return }
        HotKey.act = act
        if !HotKey.isListening {
            var pressed = EventTypeSpec(
                eventClass: OSType(kEventClassKeyboard), eventKind: UInt32(kEventHotKeyPressed))
            let status = InstallEventHandler(
                GetApplicationEventTarget(),
                { _, _, _ in
                    MainActor.assumeIsolated { HotKey.act() }
                    return noErr
                }, 1, &pressed, nil, nil)
            HotKey.isListening = status == noErr
        }
        let calc = EventHotKeyID(signature: 0x4361_6C63, id: 1)  // "Calc"
        let status = RegisterEventHotKey(
            UInt32(shortcut.code), UInt32(shortcut.carbonFlags), calc, GetApplicationEventTarget(),
            0, &reference)
        if status != noErr {
            NSLog("Calc cannot have the shortcut %@: %d", shortcut.text, status)
        }
    }
}

/// Where the shortcut is, and where one types another one after a click: Esc leaves it as it was,
/// and the ⊗ takes it away.
struct ShortcutField: View {
    let shortcut: Shortcut
    /// True while one types here: then the keys do nothing else.
    let recording: (Bool) -> Void
    let set: (Shortcut) -> Void
    @LocalState private var isRecording = false
    @LocalState private var held = ""  // ⌃⌥ while the key is still missing
    @LocalState private var wrong = ""
    @LocalState private var monitor: Any?

    var body: some View {
        VStack(alignment: .trailing, spacing: 4) {
            HStack(spacing: 6) {
                Button(action: isRecording ? stop : start) {
                    Text(text).foregroundStyle(isRecording && held.isEmpty ? .secondary : .primary)
                        .frame(minWidth: 62)
                }
                .help("Click here, then press the new keys")
                .accessibilityLabel("Shortcut")
                .accessibilityValue(shortcut.key.isEmpty ? "None" : shortcut.text)
                if !shortcut.key.isEmpty && !isRecording {
                    Button {
                        set(.none)
                    } label: {
                        Image(systemName: "xmark.circle.fill").foregroundStyle(.secondary)
                    }
                    .buttonStyle(.plain)
                    .help("No shortcut")
                    .accessibilityLabel("No Shortcut")
                }
            }
            if !wrong.isEmpty {
                Text(wrong).font(.callout).foregroundStyle(.red)
                    .fixedSize(horizontal: false, vertical: true)
            }
        }
        .onDisappear(perform: stop)
    }

    private var text: String {
        if isRecording { return held.isEmpty ? "Press the keys" : held }
        return shortcut.key.isEmpty ? "None" : shortcut.text
    }

    private func start() {
        isRecording = true
        wrong = ""
        recording(true)
        monitor = NSEvent.addLocalMonitorForEvents(matching: [
            .keyDown, .flagsChanged, .leftMouseDown,
        ]) { event in
            MainActor.assumeIsolated { take(event) } ? nil : event
        }
    }

    private func stop() {
        guard isRecording else { return }
        isRecording = false
        held = ""
        if let monitor { NSEvent.removeMonitor(monitor) }
        monitor = nil
        recording(false)
    }

    /// Whether the event is for the field.
    private func take(_ event: NSEvent) -> Bool {
        switch event.type {
        case .flagsChanged:
            held = Shortcut.text(event.modifierFlags)
            return false
        case .leftMouseDown:  // somewhere else, or on the field
            onMain { stop() }
            return false
        default: break
        }
        if event.keyCode == UInt16(kVK_Escape) {
            stop()
            return true
        }
        switch Shortcut.typed(event) {
        case .shortcut(let new):
            wrong = ""
            stop()
            set(new)
        case .wrong(let reason): wrong = reason
        }
        return true
    }
}
