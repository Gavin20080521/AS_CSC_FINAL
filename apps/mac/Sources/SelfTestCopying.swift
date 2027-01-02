// The checks of what can be copied (docs/07-mac-app.md, section 3, step 24), with real keys and
// clicks. Which texts, LaTeX and MathML a line gives is checked in tests/copying_tests.cpp.
import AppKit
import PDFKit

extension SelfTestRun {
    private var copied: String { pasteboard.string(forType: .string) ?? "nothing" }
    private func titles(_ menu: NSMenu?) -> [String] { menu?.items.map(\.title) ?? [] }

    /// Chooses an item of a menu, as a click on it does.
    private func choose(_ title: String, in menu: NSMenu?) {
        pasteboard.clearContents()
        guard let item = menu?.items.first(where: { $0.title == title }), let action = item.action
        else { return }
        NSApp.sendAction(action, to: item.target, from: item)
        settle()
    }

    /// Clicks the ⧉ of line or table i, and returns the menu that opens, which is not shown. `y` is
    /// the middle of the button, in the window.
    private func menu(at y: CGFloat) -> NSMenu? {
        var opened: NSMenu?
        let show = MenuPlace.show
        MenuPlace.show = { menu, _, _ in opened = menu }
        defer { MenuPlace.show = show }
        let right = ContentView.sheetWidth(for: host.bounds.width)
        click(CGPoint(x: right - 36, y: y))
        return opened
    }
    private func menu(ofLine i: Int) -> NSMenu? {
        field(i).flatMap { menu(at: $0.convert($0.bounds, to: host).midY) }
    }

    func copying() {
        open([
            "L = [3, 5, 8, 13]", "stdev(L)", "f(x) = x^2/4 - 1", "x^2 = 2", "w = 3 + 4i", "a = ",
            "",
        ])
        showFarAway()
        copyingWithKeys()
        copyingWithTheMenu()
        copyingTables()
    }

    /// Chooses anything in the menu of any line, or of a table.
    func anythingCopied(_ dice: inout Dice) {
        let i = dice(model.entries.count)
        let isTable = model.entries[i].table != nil
        let menu = isTable ? model.copyTableMenu(of: id(i)) : model.copyMenu(of: id(i))
        let items = menu.items.flatMap { [$0] + ($0.submenu?.items ?? []) }
            .filter { $0.action != nil && !$0.hasSubmenu }
        guard !items.isEmpty else {
            uncopied = model.entries[i].isBlank ? nil : "\(model.entries[i]) has nothing to copy"
            return
        }
        let item = dice.pick(items)
        trace("\(item.title) of \(i) of \(texts)")
        pasteboard.clearContents()
        NSApp.sendAction(item.action!, to: item.target, from: item)
        if pasteboard.types?.isEmpty != false {
            uncopied = "\(item.title) of \(model.entries[i]) copied nothing"
        }
    }

    private func copyingWithKeys() {
        func copy(_ i: Int) -> String {
            pasteboard.clearContents()
            model.requestFocus(id(i), caret: .end)
            settle()
            _ = window.firstResponder?.tryToPerform(#selector(LineView.copy(_:)), with: nil)
            settle()
            return copied
        }
        let result = copy(1)
        check("⌘C copies the number that is seen last", result == "4.34932945", result)
        check("and the line says so", model.copiedID == id(1))
        settle(1.1)
        check("for a second", model.copiedID == nil)
        check("a function copies itself", copy(2) == "f(x) = x^2/4 - 1", copied)
        check(
            "and an equation its solutions", copy(3) == "-1.414213562, 1.414213562", copied)
        check("a line that is not finished copies what is typed", copy(5) == "a =", copied)
        check("and an empty one nothing", copy(6) == "nothing", copied)
        model.requestFocus(id(2), caret: .end)
        settle()
        pressLeft(.shift)
        _ = window.firstResponder?.tryToPerform(#selector(LineView.copy(_:)), with: nil)
        check("what is selected is copied alone", copied == "1", copied)
    }

    private func copyingWithTheMenu() {
        model.requestFocus(id(1), caret: .end)
        settle()
        let all = menu(ofLine: 1)
        check(
            "the ⧉ of a line opens a menu with its result and the whole line",
            titles(all) == [
                "Copy 4.34932945", "Copy √681/6", "Copy Rounded", "", "Copy as Picture",
                "Copy as Word Equation", "Copy as LaTeX",
            ] && all?.items.first?.keyEquivalent == "c", "\(titles(all))")
        let rounded = all?.items.first { $0.hasSubmenu }?.submenu
        check(
            "with 0 to 4 decimals", titles(rounded) == ["4", "4.3", "4.35", "4.349", "4.3493"],
            "\(titles(rounded))")
        choose("4.35", in: rounded)
        check("a click copies what is written there", copied == "4.35", copied)
        check("and the cursor stays", cursorLine == id(1) && model.copiedID == id(1))
        choose("Copy √681/6", in: all)
        check("the exact number too", copied == "√681/6", copied)
        choose("Copy as LaTeX", in: all)
        check(
            "LaTeX is the whole line",
            copied == "\\operatorname{stdev}(L) = \\frac{\\sqrt{681}}{6} \\approx 4.34932945",
            copied)
        choose("Copy as Word Equation", in: all)
        check("and so is the equation for Word", copied.hasPrefix("<math"), copied)
        choose("Copy as Picture", in: all)
        let pdf = pasteboard.data(forType: .pdf).flatMap(PDFDocument.init(data:))
        let page = pdf?.page(at: 0)?.bounds(for: .mediaBox).size ?? .zero
        let dots = pasteboard.data(forType: .png).flatMap(NSBitmapImageRep.init(data:))
        check(
            "a picture is there twice: as a PDF with its text, and sharp in dots",
            pdf?.string?.contains("stdev") == true && page.height < 40 && page.width > 100
                && dots.map { CGFloat($0.pixelsWide) >= 2 * page.width } == true
                && copied == "nothing",
            "\(page), \(String(describing: dots?.pixelsWide)), \(pdf?.string ?? "")")

        model.requestFocus(id(3), caret: .end)
        settle(1.1)
        // A right click: in the line, and on one of its solutions
        let line = field(3)?.menu(
            for: mouse(.rightMouseDown, at: CGPoint(x: 5, y: 15), in: field(3) ?? host))
        check(
            "a right click in a line has the same copies",
            titles(line).prefix(3) == ["Paste", "Select All", ""]
                && titles(line).dropFirst(3) == titles(menu(ofLine: 3))[...], "\(titles(line))")
        let solutions = Offscreen.views(RightClick.Catcher.self, in: host).compactMap {
            titles($0.make?()).first
        }
        check(
            "and one on a solution copies that one",
            solutions.contains("Copy -1.414213562") && solutions.contains("Copy 1.414213562"),
            "\(solutions)")
        model.requestFocus(id(4), caret: .end)
        settle()
        let complex = menu(ofLine: 4)
        check(
            "3 + 4i has its angle there",
            titles(complex).first == "Copy w = 3 + 4i"
                && titles(complex)[safe: 1] == "Copy 5e^(0.927295218i)", "\(titles(complex))")
        check(
            "the icon of the App is in its bundle",
            Bundle.main.bundlePath.hasSuffix(".app")
                && (Bundle.main.object(forInfoDictionaryKey: "CFBundleIconFile") as? String)
                    .flatMap { Bundle.main.url(forResource: $0, withExtension: "icns") }
                    .flatMap(NSImage.init(contentsOf:)) != nil
        )
    }

    private func copyingTables() {
        open([""])
        model.addTable()
        settle()
        paste("t (s)\th (m)\n0\t15\n0.5\t13.775\n1\t10.1\nn/a\t-4.6")
        let table = model.entries.firstIndex { $0.table != nil } ?? 0
        check("a table is pasted", cells(table) == ["0 0.5 1 n/a", "15 13.775 10.1 -4.6"])
        showFarAway()
        click(table, 0, 1)
        let grid = grid(table)
        let heading = grid?.rect(0, -1) ?? .zero
        let y = grid?.convert(CGPoint(x: 0, y: heading.midY), to: host).y ?? 0
        let all = menu(at: y)
        check(
            "the ⧉ of a table opens a menu with all of it, also rounded",
            titles(all) == ["Copy Table", "Copy Rounded"]
                && titles(all?.items.last?.submenu) == [
                    "0 Decimals", "1 Decimal", "2 Decimals", "3 Decimals",
                ],
            "\(titles(all)), \(titles(all?.items.last?.submenu))")
        choose("Copy Table", in: all)
        let html = pasteboard.string(forType: .html) ?? ""
        let rtf = pasteboard.data(forType: .rtf).flatMap {
            NSAttributedString(rtf: $0, documentAttributes: nil)
        }
        let cell = rtf?.attribute(.paragraphStyle, at: 0, effectiveRange: nil) as? NSParagraphStyle
        check(
            "a spreadsheet gets its cells",
            copied == "t (s)\th (m)\n0\t15\n0.5\t13.775\n1\t10.1\nn/a\t-4.6", copied)
        check(
            "and a text program a table",
            html.components(separatedBy: "<tr>").count == 6 && html.contains(">t (s)</th>")
                && cell?.textBlocks.first is NSTextTableBlock, html)
        choose("1 Decimal", in: all?.items.last?.submenu)
        check(
            "rounded, all numbers of a column have as many decimals",
            copied == "t (s)\th (m)\n0.0\t15.0\n0.5\t13.8\n1.0\t10.1\nn/a\t-4.6", copied)

        open(["stats([3, 5, 8, 13])", ""])
        choose("Copy All Numbers", in: model.copyMenu(of: id(0)))
        check(
            "the numbers of stats( ) are a table too",
            copied.hasPrefix("n\t4\nmean\t7.25\n")
                && pasteboard.string(forType: .html)?.contains(">7.25</td>") == true, copied)
    }

    // MARK: The graph

    private var axisNames: [String] { Axis.allCases.map { model.name(of: $0).text } }
    /// The field that opens over the name of an axis.
    private var nameField: NumberTextField? {
        Offscreen.views(NumberTextField.self, in: host).first { $0.group == -1 }
    }
    private func label(_ axis: Axis) -> AxisLabel? {
        GraphPainter(
            model: model, plane: model.viewport.plane, theme: Theme(dark: false),
            size: model.graphSize
        ).axisLabels.first { $0.axis == axis }
    }

    private func clickName(_ axis: Axis) {
        guard let graph = graphView, let frame = label(axis)?.frame else { return }
        let middle = CGPoint(x: frame.midX, y: frame.midY)
        graph.mouseDown(with: mouse(.leftMouseDown, at: middle, in: graph))
        graph.mouseUp(with: mouse(.leftMouseUp, at: middle, in: graph))
        settle(0.2)
    }

    /// Writes `name` in the field that is open, and ends it with a key.
    private func nameAxis(_ name: String, then key: () -> Void) {
        nameField?.currentEditor()?.selectAll(nil)
        (window.firstResponder as? NSTextView)?.insertText(
            name, replacementRange: NSRange(location: NSNotFound, length: 0))
        settle()
        key()
        settle(0.2)
    }

    func axes() {
        fittingNames()
        open(["h(t) = 20t - 4.9t^2", ""])
        model.requestFocus(id(0), caret: .place(3))
        settle()
        clickName(.x)
        check(
            "a click on the name of an axis opens a field with it",
            nameField?.currentEditor()?.string == "t"
                && nameField?.currentEditor()?.selectedRange.length == 1,
            nameField?.stringValue)
        nameAxis("t (s)", then: pressTab)
        check(
            "Tab goes to the name of the other axis",
            model.namedAxis == .y && nameField?.currentEditor()?.string == "y",
            "\(String(describing: model.namedAxis)), \(nameField?.stringValue ?? "no field")")
        nameAxis("h (m)", then: pressReturn)
        check(
            "Return puts the cursor back where it was",
            axisNames == ["t (s)", "h (m)"] && nameField == nil && cursorLine == id(0)
                && editing.caret == 3,
            "\(axisNames), line \(String(describing: cursorLine)), place \(editing.caret)")
        check(
            "the letters are set as in a formula, the units are not",
            model.name(of: .x).formula?.parts.map(\.kind) == [.name, .function],
            "\(String(describing: model.name(of: .x).formula))")

        model.saveNow()
        let again = SheetModel(storage: Storage(folder: folder))
        check(
            "the names are saved with the sheet",
            again.axisNames == AxisNames(x: "t (s)", y: "h (m)"), "\(again.axisNames)")
        model.undo()
        check("Undo takes back one name", axisNames == ["t (s)", "y"], "\(axisNames)")
        check("and the menu says so", model.redoName == "Axis Name", model.redoName)
        model.redo()
        settle()

        clickName(.y)
        nameAxis("s (m)", then: pressEscape)
        check(
            "Esc leaves a name as it was", axisNames == ["t (s)", "h (m)"] && nameField == nil,
            "\(axisNames)")
        clickName(.y)
        nameAxis("", then: pressReturn)
        check("an empty name is none", axisNames == ["t (s)", ""], "\(axisNames)")
        clickName(.y)
        nameAxis("y", then: pressReturn)
        clickName(.x)
        nameAxis("t", then: pressReturn)
        check(
            "the name that fits anyway changes with the sheet again",
            model.axisNames == AxisNames() && axisNames == ["t", "y"], "\(model.axisNames)")
        model.requestFocus(id(0), caret: .end)
        settle()
        model.replaceText(with: "h(x) = 20x - 4.9x^2")
        settle()
        check("so it is x for h(x)", axisNames == ["x", "y"], "\(axisNames)")

        model.setName(of: .x, "Time")
        model.clear()
        check("a cleared sheet has no names", model.axisNames == AxisNames())
        model.undo()
        check("until Undo", model.axisNames.x == "Time", model.axisNames.x)
        namesInTheWay()
        copyingTheGraph()
    }

    /// What the axes are called if the user says nothing.
    private func fittingNames() {
        for (lines, names) in [
            (["y = x^2"], ["x", "y"]),
            (["h(t) = 20t - 4.9t^2", "h'(t)"], ["t", "y"]),
            (["h(t) = 20t - 4.9t^2", "f(x) = x^2"], ["x", "y"]),
            (["z = 3 + 4i"], ["Re", "Im"]),
            (["X ~ B(10, 0.3)"], ["x", "P(X = x)"]),
            (["X ~ N(100, 15)"], ["x", ""]),
            (["L = [1, 2, 2, 3]", "histogram(L)"], ["L", "Frequency"]),
            (["L = [1, 2, 2, 3]", "boxplot(L)"], ["L", ""]),
        ] {
            model = SheetModel(storage: Storage(folder: folder), texts: lines)
            check("the axes of \(lines[lines.count - 1])", axisNames == names, "\(axisNames)")
        }
        open([""])
        model.addTable()
        settle()
        paste("t (s)\tv (m/s^2)\n0\t2.1\n1\t4\n2\t6.2")
        check(
            "those of a table are its headings",
            axisNames == ["t (s)", "v (m/s^2)"]
                && model.name(of: .y).formula?.parts.last?.text == " (m/s²)", "\(axisNames)")
        model.requestFocus(id(model.entries.count - 1), caret: .end)
        settle()
        type("v=u+a t")
        check(
            "also with a fitted line",
            model.lines.contains { $0.fit != nil } && axisNames == ["t (s)", "v (m/s^2)"],
            "\(axisNames)")
        pressReturn()
        type("x^2")
        check("but not with a function of x", axisNames == ["x", "y"], "\(axisNames)")
    }

    private func namesInTheWay() {
        open(["y = 100(x-4.8)", "x = 0.3", ""])
        let curves = model.curves.curves(
            of: model, plane: model.viewport.plane, size: model.graphSize)
        let frames = Axis.allCases.compactMap { label($0)?.frame }
        check(
            "a name is not in the way of a curve",
            frames.count == 2
                && frames.allSatisfy { frame in !curves.contains { $0.meets(frame) } },
            "\(frames)")
        model.setName(of: .x, String(repeating: "Time since the start ", count: 8))
        settle()
        check(
            "a long one is smaller, and stays inside",
            label(.x).map {
                $0.scale < 1 && $0.frame.minX > 0 && $0.frame.maxX < model.graphSize.width
            }
                == true, "\(String(describing: label(.x)?.frame))")
    }

    /// How a picture came out: a PDF and dots, or only one of them.
    private func pages() -> (pdf: PDFPage?, data: Data, dots: NSBitmapImageRep?) {
        let data = pasteboard.data(forType: .pdf) ?? Data()
        return (
            PDFDocument(data: data)?.page(at: 0), data,
            pasteboard.data(forType: .png).flatMap(NSBitmapImageRep.init(data:))
        )
    }

    private func copyingTheGraph() {
        open(["h(t) = 20t - 4.9t^2", "h'(t)", ""])
        showFarAway()
        model.setName(of: .y, "h (m)")
        model.viewport.plane.zoom(by: 1.3, at: CGPoint(x: 10, y: 10), in: model.graphSize)
        settle()
        // The first of the five buttons at the lower right
        pasteboard.clearContents()
        click(CGPoint(x: host.bounds.width - 14 - 4 * 35 - 17, y: host.bounds.height - 28))
        check("the first button of the graph copies it", model.copiedID == SheetModel.graphID)
        let (page, data, dots) = pages()
        let size = page?.bounds(for: .mediaBox).size ?? .zero
        let screen = model.graphSize
        check(
            "as a page that is as wide as a text, or 4 inches high",
            (size.width == 432 || size.height == 288) && size.width <= 432 && size.height <= 288
                && abs(size.width / size.height - screen.width / screen.height) < 0.01,
            "\(size) for \(screen)")
        check(
            "the PDF has lines and letters, no dots: it is sharp in every size",
            page?.string?.contains("(m)") == true
                && data.range(of: Data("/Subtype /Image".utf8)) == nil,
            page?.string)
        // Between the lines of the grid, near the corners
        let corners = [(9, 9), (0.96, 9), (9, 0.97)].compactMap { x, y -> NSColor? in
            guard let dots else { return nil }
            return dots.colorAt(
                x: x < 1 ? Int(x * Double(dots.pixelsWide)) : Int(x),
                y: y < 1 ? Int(y * Double(dots.pixelsHigh)) : Int(y))
        }
        check(
            "the PNG has 4 dots for each point, on white",
            dots.map {
                $0.pixelsWide == Int(size.width) * 4 && $0.pixelsHigh == Int(size.height) * 4
            }
                == true && corners.contains { $0.brightnessComponent > 0.99 },
            "\(dots?.pixelsWide ?? 0) × \(dots?.pixelsHigh ?? 0), \(corners)")

        for name in ["Graph.pdf", "Graph.png"] {
            let file = folder.appendingPathComponent(name)
            do { try model.saveGraph(to: file) } catch { print(error) }
            let saved = (try? Data(contentsOf: file)) ?? Data()
            check(
                "Export Graph… writes \(name)",
                name.hasSuffix("pdf")
                    ? PDFDocument(data: saved)?.pageCount == 1
                    : NSBitmapImageRep(data: saved)?.pixelsWide == dots?.pixelsWide,
                "\(saved.count) bytes")
            try? FileManager.default.removeItem(at: file)
        }
        let graph = graphView
        let all = graph?.menu(
            for: mouse(.rightMouseDown, at: CGPoint(x: 50, y: 50), in: graph ?? host))
        check(
            "a right click on the graph offers the same",
            titles(all) == ["Copy Graph", "Export Graph…", "", "Name the Axes…"], "\(titles(all))")
        choose("Copy Graph", in: all)
        check("Copy Graph copies it", pages().pdf != nil && pages().dots != nil)
        choose("Name the Axes…", in: all)
        settle(0.2)
        check(
            "and Name the Axes… starts with the horizontal one",
            model.namedAxis == .x && nameField?.currentEditor() != nil)
        pressEscape()
    }

    /// Names an axis, or copies the graph, whatever is on it.
    func anythingOnAxes(_ dice: inout Dice) {
        switch dice(4) {
        case 0:
            pasteboard.clearContents()
            model.copyGraph()
            let (page, _, dots) = pages()
            if page == nil || dots == nil { uncopied = "the graph was not copied" }
        case 1:
            clickName(dice.pick(Axis.allCases))
            nameAxis(dice.pick(["t (s)", "", "v_0^2 [m/s", "Zeit", "+", "x"]), then: pressReturn)
        default:
            let names = ["t (s)", "h / m", "", "P(X <= x)", "时间", "))((", "x^2^3_", "  "]
            model.setName(of: dice.pick(Axis.allCases), dice.pick(names))
        }
        trace("axes \(axisNames)")
    }
}
