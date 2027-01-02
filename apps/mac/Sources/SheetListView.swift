// The name of the sheet at the upper left of the graph, and the list of all sheets that it opens
// (docs/07-mac-app.md, section 3, step 24). What the list does is in Sheets.swift.
import AppKit
import SwiftUI

/// The window: one sheet at a time, and the list of all of them over it.
struct MainView: View {
    @ObservedObject var sheets: Sheets
    /// Light or dark for pictures; nil follows the system.
    var dark: Bool?
    @Environment(\.colorScheme) private var colorScheme

    var body: some View {
        ContentView(sheets: sheets, model: sheets.current, dark: dark)
            .id(sheets.shown)
            .overlayPreferenceValue(SheetButtonPlace.self) { place in
                GeometryReader { geometry in
                    if let place, let list = sheets.list {
                        openList(list, under: geometry[place], in: geometry.size)
                    }
                }
                .ignoresSafeArea()
            }
            .modifier(WindowTitle(model: sheets.current))
    }

    private func openList(_ list: SheetList, under button: CGRect, in size: CGSize) -> some View {
        let margin = OpenListPlace.margin
        let below = size.height - button.maxY - 5 - margin
        // If there are only a few points under the button, the list goes over it.
        let space = CGSize(
            width: size.width - 2 * margin,
            height: below >= 200 ? below : min(300, size.height - 2 * margin))
        return OpenList(button: button, press: sheets.pressInList, close: sheets.closeList) {
            SheetListView(
                sheets: sheets, list: list, theme: Theme(dark: dark ?? (colorScheme == .dark)),
                space: space)
        }
    }
}

/// For Mission Control and the Dock: the window itself does not show it.
private struct WindowTitle: ViewModifier {
    @ObservedObject var model: SheetModel

    func body(content: Content) -> some View {
        content.navigationTitle(model.title.isEmpty ? "Calc" : model.title)
    }
}

/// Where the button is, for its list.
struct SheetButtonPlace: PreferenceKey {
    static let defaultValue: Anchor<CGRect>? = nil
    static func reduce(value: inout Anchor<CGRect>?, nextValue: () -> Anchor<CGRect>?) {
        value = value ?? nextValue()
    }
}

/// The name of the sheet. A click opens the list, and another one closes it.
struct SheetButton: View {
    let sheets: Sheets  // only for what a click does
    let title: String
    let size: CGSize  // of the graph
    let theme: Theme
    @LocalState private var hovering = false

    private static let font = NSFont.systemFont(ofSize: 13, weight: .semibold)

    /// Where it is on the graph: nothing else goes there. A long name is cut off.
    static func frame(_ title: String, in size: CGSize) -> CGRect {
        let text = NSAttributedString(
            string: title.isEmpty ? SheetList.untitled : title, attributes: [.font: font])
        let width = min(ceil(text.size().width) + 37, 260, size.width - 22)
        return CGRect(x: 11, y: 10, width: max(width, 0), height: 28)
    }

    var body: some View {
        let frame = SheetButton.frame(title, in: size)
        Button(action: sheets.toggleList) {
            HStack(spacing: 6) {
                Text(title.isEmpty ? SheetList.untitled : title)
                    .font(Font(SheetButton.font)).lineLimit(1)
                Image(systemName: "chevron.down").font(.system(size: 9, weight: .bold))
                    .foregroundStyle(hovering ? theme.ink : theme.quiet)
            }
            .foregroundStyle(theme.ink)
            .frame(width: frame.width, height: frame.height)
            .background {
                let shape = RoundedRectangle(cornerRadius: 8)
                shape.fill(hovering ? theme.chosen : theme.sheet)
                shape.stroke(theme.majorGrid)
            }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .onHover { hovering = $0 }
        .onContinuousHover { if case .active = $0 { NSCursor.arrow.set() } }
        .help("All sheets (⌘O), and a new one (⌘N)")
        .accessibilityLabel("Sheet: \(title.isEmpty ? SheetList.untitled : title)")
        .overlay { RightClick { sheets.menu() } }
        .anchorPreference(key: SheetButtonPlace.self, value: .bounds) { $0 }
        .offset(x: frame.minX, y: frame.minY)
    }
}

/// A new sheet, and all there are: the one that was changed last is at the top.
struct SheetListView: View {
    let sheets: Sheets  // only for what clicks do
    let list: SheetList
    let theme: Theme
    let space: CGSize
    private static let rowHeight: CGFloat = 54
    private static let margin: CGFloat = 5

    private var width: CGFloat { min(360, space.width) }

    var body: some View {
        VStack(spacing: 0) {
            NewSheetRow(theme: theme, act: sheets.newSheet)
            theme.rule.frame(height: 1)
            ScrollViewReader { reader in
                ScrollView(.vertical) {
                    LazyVStack(spacing: 0) {
                        ForEach(Array(list.rows.enumerated()), id: \.element.file) { i, row in
                            SheetRow(
                                sheets: sheets, i: i, row: row, isCurrent: sheets.isCurrent(row),
                                isChosen: list.selection == i, isRenamed: list.renamed == i,
                                theme: theme, width: width
                            )
                            .frame(height: SheetListView.rowHeight)
                        }
                    }
                    .padding(.vertical, SheetListView.margin)
                }
                .onChange(of: list.selection) { _, i in
                    if let i, let row = list.rows[safe: i] { reader.scrollTo(row.file) }
                }
            }
            .frame(
                height: min(
                    CGFloat(list.rows.count) * SheetListView.rowHeight + 2 * SheetListView.margin,
                    space.height - NewSheetRow.height - 1))
        }
        .frame(width: width)
        .fixedSize()
        .modifier(ListCard(theme: theme))
    }

    /// "Now" for the sheet in the window, "2:05 PM" for one of today, "Yesterday", "Dec 30", and
    /// after most of a year "Dec 30, 2026".
    static func text(for date: Date?, now: Date = Date()) -> String {
        guard let date else { return "Now" }
        let calendar = Calendar.current
        let days =
            calendar.dateComponents(
                [.day], from: calendar.startOfDay(for: date), to: calendar.startOfDay(for: now)
            ).day ?? 0
        if days == 1 { return "Yesterday" }
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US")
        formatter.dateFormat = days == 0 ? "h:mm a" : days < 300 ? "MMM d" : "MMM d, yyyy"
        return formatter.string(from: date)
    }
}

private struct NewSheetRow: View {
    let theme: Theme
    let act: () -> Void
    @LocalState private var hovering = false
    static let height: CGFloat = 36

    var body: some View {
        Button {
            if !isSecondClick() { act() }
        } label: {
            HStack(spacing: 10) {
                Image(systemName: "plus").font(.system(size: 12, weight: .semibold))
                Text("New Sheet").font(.system(size: 13, weight: .medium))
                Spacer()
                Text("⌘N").font(.system(size: 12)).foregroundStyle(theme.quiet)
            }
            .foregroundStyle(theme.ink)
            .padding(.horizontal, 15)
            .frame(height: NewSheetRow.height)
            .background(hovering ? theme.chosen : .clear)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .clipShape(UnevenRoundedRectangle(topLeadingRadius: 10, topTrailingRadius: 10))
        .onHover { hovering = $0 }
    }
}

/// A sheet in the list: its name, its first lines, and when it was changed. The ⋯ of the chosen one
/// has what can be done with it.
private struct SheetRow: View {
    let sheets: Sheets
    let i: Int
    let row: SheetList.Row
    let isCurrent: Bool
    let isChosen: Bool
    let isRenamed: Bool
    let theme: Theme
    let width: CGFloat
    @LocalState private var overName = false

    private var title: String { row.title.isEmpty ? SheetList.untitled : row.title }

    var body: some View {
        content
            .padding(.leading, 12)
            .padding(.trailing, 42)
            .frame(maxHeight: .infinity)
            // Also beside the field of a name: the same button all the time, or a click there would be
            // lost when the field goes away under it.
            .background { if row.canOpen { opener } }
            .background { ChosenRow(isChosen: isChosen, theme: theme) }
            .overlay { if row.canOpen && !isRenamed { renamer } }
            .overlay { if row.trashed == nil && !isRenamed { RightClick { sheets.menu(i) } } }
            .overlay(alignment: .trailing) { end }
            .onHover { if $0 { sheets.point(at: i) } }
    }

    private var content: some View {
        HStack(spacing: 8) {
            VStack(alignment: .leading, spacing: 2) {
                if isRenamed {
                    TitleField(title: row.title, theme: theme, done: sheets.rename)
                        .frame(height: 18)
                        .background {
                            let shape = RoundedRectangle(cornerRadius: 5)
                            shape.fill(theme.sheet).padding(-3)
                            shape.stroke(theme.curve(0), lineWidth: 1.75).padding(-3)
                        }
                        .padding(.leading, -2)  // its text stays where it was
                } else {
                    Text(title).font(.system(size: 13, weight: .semibold)).lineLimit(1)
                        .foregroundStyle(row.canOpen ? theme.ink : theme.quiet)
                        .underline(overName)
                        .frame(height: 18)
                        .allowsHitTesting(false)  // clicks are for the button behind it
                }
                under.allowsHitTesting(false)
            }
            Spacer(minLength: 0)
            if row.trashed == nil {
                Text(SheetListView.text(for: isCurrent ? nil : row.date)).font(.system(size: 12))
                    .foregroundStyle(theme.quiet).fixedSize().allowsHitTesting(false)
            }
        }
    }

    @ViewBuilder private var under: some View {
        if row.trashed != nil {
            words("In the Trash")
        } else if let preview = row.preview {
            PreviewLine(preview: preview, width: width - 146, theme: theme)
        } else {
            words("Calc cannot read this file")
        }
    }

    private func words(_ text: String) -> some View {
        Text(text).font(.system(size: 12)).foregroundStyle(theme.quiet).frame(height: 20)
    }

    /// A click brings the sheet into the window.
    private var opener: some View {
        Button {
            if !isSecondClick() { sheets.open(i) }
        } label: {
            Color.clear.contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel("\(title), \(SheetListView.text(for: isCurrent ? nil : row.date))")
    }

    /// Over the name of the sheet that is there already: a click changes it.
    @ViewBuilder private var renamer: some View {
        if isCurrent {
            Button {
                sheets.startRenaming(i)
            } label: {
                Text(title).font(.system(size: 13, weight: .semibold)).lineLimit(1).opacity(0)
                    .frame(height: 20).contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .onHover { overName = $0 }
            .help("Click to change the name")
            .accessibilityLabel("Rename")
            .padding(.leading, 12).padding(.trailing, 110).padding(.top, 6)
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        }
    }

    @ViewBuilder private var end: some View {
        if row.trashed != nil {
            Chip(title: "Undo", help: "Take it out of the Trash again (⌘Z)", theme: theme) {
                sheets.putBack(i)
            }
            .padding(.trailing, 14)
        } else if isChosen && !isRenamed {
            MenuButton(theme: theme, menu: { sheets.menu(i) }) {
                Image(systemName: "ellipsis").font(.system(size: 13, weight: .bold))
            }
            .help("Rename, duplicate or delete this sheet")
            .accessibilityLabel("More")
            .padding(.trailing, 10)
        }
    }
}

/// The first lines of a sheet beside each other, as many as there is room for.
private struct PreviewLine: View {
    let preview: SheetList.Preview
    let width: CGFloat
    let theme: Theme
    private static let highest: CGFloat = 26  // a higher formula is smaller

    var body: some View {
        let boxes = boxes
        if boxes.isEmpty {
            Text("Empty").font(.system(size: 12)).foregroundStyle(theme.quiet).frame(height: 20)
        } else {
            HStack(spacing: 14) {
                ForEach(boxes.indices, id: \.self) { BoxView(box: boxes[$0], maxWidth: width) }
            }
            .frame(minHeight: 20)
            .accessibilityHidden(true)
        }
    }

    private var boxes: [Box] {
        var boxes: [Box] = []
        var room = width
        for formula in preview.formulas {
            var box = FormulaLayout.box(formula, size: 13, color: theme.quietCG)
            let height = box.ascent + box.descent
            if height > PreviewLine.highest { box = box.scaled(by: PreviewLine.highest / height) }
            guard boxes.isEmpty || box.width <= room else { break }
            boxes.append(box)
            room -= box.width + 14
        }
        return boxes
    }
}

/// The name of a sheet while it is typed, in any language. Return or a click elsewhere takes it, and
/// Esc leaves the old one.
private struct TitleField: NSViewRepresentable {
    let title: String
    let theme: Theme
    let done: (String?) -> Void

    func makeCoordinator() -> Coordinator { Coordinator(done) }

    func makeNSView(context: Context) -> SheetTitleField {
        let view = SheetTitleField(string: title)
        view.placeholderString = SheetList.untitled
        view.isBordered = false
        view.drawsBackground = false
        view.focusRingType = .none
        view.font = .systemFont(ofSize: 13, weight: .semibold)
        view.textColor = theme.inkNS
        view.usesSingleLineMode = true
        view.lineBreakMode = .byClipping
        view.cell?.isScrollable = true
        view.delegate = context.coordinator
        view.setAccessibilityLabel("Name of the sheet")
        return view
    }

    func updateNSView(_ view: SheetTitleField, context: Context) {}

    @MainActor
    final class Coordinator: NSObject, NSTextFieldDelegate {
        private var done: ((String?) -> Void)?  // nil when it has been called

        init(_ done: @escaping (String?) -> Void) { self.done = done }

        private func finish(_ title: String?) {
            let done = done
            self.done = nil
            done?(title)
        }

        func control(
            _ control: NSControl, textView: NSTextView, doCommandBy selector: Selector
        ) -> Bool {
            switch selector {
            case #selector(NSResponder.insertNewline(_:)), #selector(NSResponder.insertTab(_:)):
                finish(textView.string)
            case #selector(NSResponder.cancelOperation(_:)): finish(nil)
            default: return false
            }
            return true
        }

        func controlTextDidEndEditing(_ note: Notification) {
            finish((note.object as? NSTextField)?.stringValue)
        }
    }
}

final class SheetTitleField: NSTextField {
    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        guard window != nil else { return }
        onMain { [weak self] in
            guard let self, currentEditor() == nil else { return }
            window?.makeFirstResponder(self)  // which selects all of it
        }
    }
}
