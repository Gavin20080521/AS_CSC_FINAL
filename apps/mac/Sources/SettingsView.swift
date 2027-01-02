// The window Settings (⌘,): the shortcut of Quick Calc, whether Calc stays in the menu bar, and
// whether it opens at login (docs/07-mac-app.md, section 3, step 24).
import AppKit
import ServiceManagement
import SwiftUI

struct SettingsView: View {
    let app: AppDelegate
    @ObservedObject var remembered: Remembered
    /// How macOS has it: it can be changed in the System Settings, too.
    @LocalState private var opensAtLogin = LoginItem.isOn
    @LocalState private var problem = ""

    var body: some View {
        let inMenuBar = remembered.state.staysOpen
        Form {
            row("Quick Calc", "Opens the small window over any app") {
                ShortcutField(
                    shortcut: remembered.state.quickShortcut,
                    recording: { app.useShortcut(!$0) }, set: app.setShortcut)
            }
            Toggle(isOn: Binding(get: { inMenuBar }, set: setInMenuBar)) {
                words(
                    "Show Calc in the menu bar",
                    "Calc stays ready when its window is closed. ⌘Q quits it")
            }
            VStack(alignment: .leading, spacing: 6) {
                Toggle(isOn: Binding(get: { opensAtLogin }, set: setOpensAtLogin)) {
                    words("Open at login", "Without a window, only in the menu bar")
                }
                .disabled(!inMenuBar)
                if !problem.isEmpty {
                    Text(problem).font(.callout).foregroundStyle(.red)
                        .fixedSize(horizontal: false, vertical: true)
                }
                if opensAtLogin && LoginItem.waits {
                    HStack {
                        Text("macOS wants you to allow it.").font(.callout)
                        Button("Login Items…") { SMAppService.openSystemSettingsLoginItems() }
                    }
                }
            }
        }
        .formStyle(.grouped)
        .scrollDisabled(true)
        .frame(width: 430)
        .fixedSize()
        .onAppear { opensAtLogin = LoginItem.isOn }
    }

    private func words(_ title: String, _ text: String) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(title)
            Text(text).font(.callout).foregroundStyle(.secondary)
                .fixedSize(horizontal: false, vertical: true)
        }
    }

    private func row(_ title: String, _ text: String, @ViewBuilder _ control: () -> some View)
        -> some View
    {
        HStack(alignment: .firstTextBaseline) {
            words(title, text)
            Spacer()
            control()
        }
    }

    /// Without the icon, a Calc that opens at login would only be a window that nobody asked for.
    private func setInMenuBar(_ on: Bool) {
        app.setStaysOpen(on)
        if !on && opensAtLogin { setOpensAtLogin(false) }
    }

    private func setOpensAtLogin(_ on: Bool) {
        do {
            try LoginItem.set(on)
            problem = ""
        } catch {
            problem = "This did not work: \(error.localizedDescription)"
        }
        opensAtLogin = LoginItem.isOn
    }
}

/// Calc in the list of login items of macOS
@MainActor
enum LoginItem {
    static var isOn: Bool { [.enabled, .requiresApproval].contains(SMAppService.mainApp.status) }
    static var waits: Bool { SMAppService.mainApp.status == .requiresApproval }

    static func set(_ on: Bool) throws {
        if on { try SMAppService.mainApp.register() } else { try SMAppService.mainApp.unregister() }
    }

    /// Whether macOS started Calc at login. It is known once the app has begun to start.
    static var startedIt: Bool {
        let event = NSAppleEventManager.shared().currentAppleEvent
        return event?.eventID == AEEventID(kAEOpenApplication)
            && event?.paramDescriptor(forKeyword: keyAEPropData)?.enumCodeValue
                == keyAELaunchedAsLogInItem
    }
}
