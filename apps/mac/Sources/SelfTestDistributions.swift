// The checks of random variables (docs/07-mac-app.md, section 3, step 23), with real clicks on the
// buttons and drags on the graph. The probabilities themselves, and what the lines mean, are checked
// in tests/distribution_tests.cpp and tests/random_tests.cpp.
import AppKit
import CalcSheetC

extension SelfTestRun {
    private var size: CGSize { graphView?.bounds.size ?? .zero }
    private var plane: Plane { model.viewport.plane }
    private func line(_ i: Int) -> LineInfo? { model.lines[safe: i] }
    /// The text of line i without its spaces: numbers typed over others leave theirs.
    private func text(_ i: Int) -> String { SheetModel.compact(texts[safe: i] ?? "") }
    private func result(_ i: Int) -> String { line(i)?.resultText ?? "" }
    private func color(_ i: Int) -> Int? { model.entries[safe: i]?.color }
    private var hidden: [Bool] { model.entries.map(\.hidden) }

    private func shade(_ i: Int) -> Shade? {
        model.shades.shades(of: model, plane: plane, size: size).first { $0.id == id(i) }
    }
    private func edge(_ i: Int, _ end: IntegralEnd) -> Shade.Edge? {
        shade(i)?.edges.first { $0.end == end }
    }
    private func bars(_ i: Int) -> Bars? {
        model.bars.bars(of: model, plane: plane, size: size).first { $0.id == id(i) }
    }
    /// The numbers whose bars are dark.
    private func dark(_ i: Int) -> [Double] {
        bars(i).map { bars in bars.bars.filter(bars.isInPart).map(\.k) } ?? []
    }
    private func curve(_ i: Int) -> CurveCache.Curve? {
        model.curves.curves(of: model, plane: plane, size: size).first { $0.id == id(i) }
    }
    /// The graph shows all of X, and not just as a small heap.
    private func showsWell(_ i: Int) -> Bool {
        let distribution = line(i)?.distribution ?? line(i)?.probability?.distribution
        guard let view = distribution?.view else { return false }
        return plane.shows(view, in: size) && plane.isFilled(by: view, in: size)
    }

    /// What the card says at a place of the graph.
    private func card(_ x: Double, _ y: Double) -> [String] {
        let p = plane.point(x, y, in: size)
        if let info = HoverInfo.find(model, plane: plane, size: size, at: p) {
            let q = plane.point(info.x, info.y, in: size)
            if hypot(q.x - p.x, q.y - p.y) <= 8 {
                return [info.text, info.second].compactMap { $0 }
            }
        }
        if let shade = model.shades.shade(at: p, of: model, plane: plane, size: size) {
            return Shade.card(of: shade, in: model)
        }
        return model.bars.bar(at: p, of: model, plane: plane, size: size)
            .map { $0.bars.card(of: $0.bar, in: model.sheet) } ?? []
    }

    /// Drags an edge of the P( ) at line i to these x, one after the other.
    private func drag(_ i: Int, _ end: IntegralEnd, to xs: Double..., letsGo: Bool = true) {
        guard let graph = graphView, let handle = edge(i, end)?.handle else {
            return check("line \(i) has an edge to drag", false)
        }
        var p = CGPoint(x: handle.midX, y: handle.midY)
        graph.mouseDown(with: mouse(.leftMouseDown, at: p, in: graph))
        for x in xs {
            p.x = plane.point(x, 0, in: size).x
            graph.mouseDragged(with: mouse(.leftMouseDragged, at: p, in: graph))
            settle(0.05)
        }
        guard letsGo else { return }
        graph.mouseUp(with: mouse(.leftMouseUp, at: p, in: graph))
        settle()
    }

    private func clickGraph(_ x: Double, _ y: Double) {
        guard let graph = graphView else { return }
        let p = plane.point(x, y, in: size)
        graph.mouseDown(with: mouse(.leftMouseDown, at: p, in: graph))
        graph.mouseUp(with: mouse(.leftMouseUp, at: p, in: graph))
        settle()
    }

    private enum Button { case probability, table }
    /// Clicks one of the two buttons at the right end of X ~ N(100, 15).
    private func click(_ button: Button, of i: Int) {
        guard let line = field(i) else { return check("line \(i) is there", false) }
        let right = ContentView.sheetWidth(for: host.bounds.width) - RowView.deleteColumn
        let x =
            button == .table
            ? right - SignButtonSize.width / 2
            : right - DistributionButtons.width + DistributionButtons.probabilityWidth / 2
        click(CGPoint(x: x, y: line.convert(line.bounds, to: host).midY))
    }

    /// Clicks button k in the gray row under line i, whether it is beside the text or below it.
    private func clickNote(of i: Int, _ button: Int = 0) {
        guard let field = field(i) else { return check("line \(i) is there", false) }
        let width = { (text: String, size: CGFloat, weight: NSFont.Weight) -> CGFloat in
            let font = NSFont.systemFont(ofSize: size, weight: weight)
            return NSAttributedString(string: text, attributes: [.font: font]).size().width
        }
        let note = line(i)?.note
        var titles = [note?.button ?? ""].filter { !$0.isEmpty }
        if model.lost.contains(id(i)) { titles.append("Find on Graph") }
        let widths = titles.map { width($0, 11.5, .medium) + 18 }
        guard widths.indices.contains(button) else {
            return check("line \(i) has \(button + 1) buttons", false, "\(titles)")
        }
        let message = width(note?.message ?? "", 12, .regular)
        let room =
            ContentView.sheetWidth(for: host.bounds.width) - RowView.dotColumn
            - RowView.deleteColumn
        let all = widths.reduce(0, +) + CGFloat(widths.count - 1) * 6
        let isBeside = message + 8 + all <= room
        let frame = field.convert(field.bounds, to: host)
        let left = widths.prefix(button).reduce(0) { $0 + $1 + 6 } + widths[button] / 2
        click(
            CGPoint(
                x: frame.minX + (isBeside ? message + 8 : 0) + left,
                y: frame.maxY + (isBeside ? 17 : 36)))
    }

    // MARK: Whatever is done

    /// Types a line about a random variable, or uses one of the buttons for them, or drags an edge.
    func anythingRandom(_ dice: inout Dice) {
        let variables = model.lines.indices.filter { line($0)?.distribution != nil }
        let chances = model.lines.indices.filter { line($0)?.probability != nil }
        let i = dice.pick(variables + chances + [0])
        let what = dice(13)
        trace("distributions \(what) at \(i) of \(texts)")
        switch what {
        case 0: model.showDistributions()
        case 1:
            model.showDistributions()
            guard model.distributions != nil else { return }  // it was open
            settle(0.01)
            for _ in 0...dice(4) { pressKey(dice(3) == 0 ? 126 : 125, "\u{F701}") }
            if dice(3) > 0 { pressKey(dice(3) == 0 ? 53 : 36, "\r") }
        case 2:
            model.showDistributions()
            model.selectDistribution(dice(DistributionName.all.count))
        case 3: model.addDistribution(dice.pick(DistributionName.all).kind)
        case 4: model.addArea()
        case 5: model.addProbability(of: id(i))
        case 6: model.addValues(of: id(i))
        case 7: model.writeNote(id(i))
        case 8: model.findOnGraph(id(i))
        case 9:
            if let i = model.lines.indices.first(where: { line($0)?.added.isEmpty == false }) {
                model.addMissing(before: id(i))
            }
        case 10: chances.isEmpty ? model.select(nil) : model.select(id(dice.pick(chances)))
        case 11:
            guard let i = chances.first(where: { shade($0) != nil }) else { return }
            let end = dice.pick([IntegralEnd.from, .to])
            guard edge(i, end)?.draggable == true else { return }
            let xs = plane.xRange(in: size)
            for _ in 0...dice(3) {
                let x = xs.lowerBound + (xs.upperBound - xs.lowerBound) * Double(dice(100)) / 100
                if edge(i, end)?.draggable == true { drag(i, end, to: x) }
            }
        default:
            model.requestFocus(id(model.entries.count - 1), caret: .end)
            settle(0.01)
            type(
                dice.pick([
                    "X ~ N(100, 15)", "X ~ B(12, a/9)", "Y~Geo(1/6)", "T ~ t(", "P(X < a) = 0.9",
                    "P(X <= 3)", "1 - P(2 < X < 5)", "P(-1.5 < Z", "P(Y = 2)", "P(X > ",
                    "y = P(X < x)", "a!", "10 nCr a", "P(W > 1)", "mean = E(X)",
                ]))
        }
    }

    /// What is wrong with the random variables, or nil.
    func troubleWithDistributions() -> String? {
        let chances = model.lines.indices.filter { line($0)?.probability != nil }
        if chances.filter({ !hidden[$0] }).count > 1 { return "two P( ) are shaded" }
        for i in chances {
            guard let x = line(i)?.probability?.line else { continue }
            guard line(x)?.distribution != nil else { return "line \(i) is about no variable" }
            if color(i) != color(x) { return "line \(i) does not have the color of X" }
        }
        for i in model.lines.indices where model.drawnVariable(i) != nil && color(i) == nil {
            return "line \(i) has no color"
        }
        for i in model.lines.indices where line(i)?.distribution != nil && !hidden[i] {
            guard let view = line(i)?.distribution?.view else { continue }
            let isLost = !plane.showsWell(view, in: size)
            if isLost != model.lost.contains(id(i)) { return "line \(i) is lost, or is not" }
        }
        if model.distributions == nil && model.viewport.preview != nil {
            return "the graph shows a distribution of a list that is closed"
        }
        return nil
    }

    // MARK: X ~ N(100, 15)

    func distributions() {
        open(["X ~ N(100, 15)", "P(85 < X < 115)", ""])
        showFarAway()
        let first = plane
        check("the graph goes to where X is", showsWell(0), "\(first)")
        check(
            "X has a curve, and says its mean and its standard deviation",
            curve(0)?.pieces.first?.isEmpty == false
                && line(0)?.note?.message == "mean 100, standard deviation 15",
            line(0)?.note?.message)
        check(
            "a P( ) has a value and the color of X",
            result(1) == "0.6826894921" && color(1) != nil && color(1) == color(0),
            "\(result(1)), \(model.entries.map(\.color))")
        let path = shade(1)?.path
        let isIn = { (x: Double, y: Double) in
            path?.contains(self.plane.point(x, y, in: self.size)) == true
        }
        check(
            "its area under the curve is shaded",
            isIn(86, 0.01) && isIn(114, 0.01) && isIn(100, 0.025) && !isIn(84, 0.01)
                && !isIn(116, 0.01) && !isIn(100, 0.028))
        let ends = shade(1)?.ends(in: model)
        check(
            "with the two numbers beside its edges",
            ends?.map(\.text) == ["85", "115"] && ends?.map(\.onLeft) == [true, false],
            "\(ends?.map(\.text) ?? [])")
        check(
            "the pointer in the area shows the probability",
            card(100, 0.01) == ["P(85 < X < 115) = 0.6826894921"], "\(card(100, 0.01))")
        let height = line(0)?.distribution?.density(at: 130) ?? 0
        check(
            "and on the curve, how likely less and more are",
            card(130, height) == ["P(X < 130) = 0.9772498681", "P(X > 130) = 0.02275013195"],
            "\(card(130, height))")
        dragEdges()
        buttonsOfX()
        oneIsShaded()
        waysToWriteX()
    }

    private func dragEdges() {
        let first = plane
        drag(1, .to, to: 120, 129.4, letsGo: false)
        check(
            "an edge can be dragged, and stops 2 standard deviations from the mean",
            texts[safe: 1] == "P(85 < X < 130)" && result(1) == "0.8185946141"
                && model.dragging && plane == first, "\(texts), \(result(1))")
        check("the card at the pointer is that of the P( )", graphView?.hover?.edge == id(1))
        graphView?.mouseUp(with: mouse(.leftMouseUp, at: .zero, in: host))
        settle()
        check(
            "one drag is one step to undo",
            model.undoName == "Drag Probability" && model.selectedID == id(1) && !model.dragging,
            model.undoName)
        drag(1, .from, to: 107.2)
        check(
            "elsewhere the number is a neat one", texts[safe: 1] == "P(107 < X < 130)", "\(texts)")
        drag(1, .from, to: 150)
        check(
            "an edge stops at the other one",
            texts[safe: 1] == "P(130 < X < 130)" && result(1) == "0", "\(texts)")
        drag(1, .to, to: 122.1)
        check(
            "from there, one can go to the left", texts[safe: 1] == "P(122 < X < 130)", "\(texts)")
        drag(1, .from, to: 150)
        drag(1, .from, to: 141.9)
        check("or to the right", texts[safe: 1] == "P(130 < X < 142)", "\(texts)")
        for _ in 0..<6 { model.undo() }
        settle()
        check("Undo takes all of it back", texts[safe: 1] == "P(85 < X < 115)", "\(texts)")

        // Where the number is a name, or a part of a calculation
        open(["X ~ N(100, 15)", "m = 110", "P(m < X < 100 + 30)", "P(X < a) = 0.95", ""])
        model.select(id(2))
        settle()
        check(
            "an edge written with a name cannot be dragged",
            edge(2, .from)?.draggable == false && edge(2, .to)?.draggable == true)
        drag(2, .to, to: 119)
        check(
            "but one that is only calculated can", texts[safe: 2] == "P(m < X < 119)", "\(texts)")
        model.select(id(3))
        settle()
        check(
            "a number that is asked for is found, and where it is cannot be dragged",
            line(3)?.rows.map(\.text) == ["a = 124.6728044"] && edge(3, .to)?.draggable == false,
            "\(line(3)?.rows.map(\.text) ?? [])")
    }

    private func buttonsOfX() {
        open(["X ~ N(100, 15)", ""])
        showFarAway()
        click(.probability, of: 0)
        check(
            "the button P( ) adds a probability below, with its first number selected",
            texts == ["X ~ N(100, 15)", "P(85 < X < 115)", ""] && cursorLine == id(1)
                && model.editor?.state.selectedText == "85" && model.undoName == "Add Probability",
            "\(texts), \(model.editor?.state.selectedText ?? "")")
        keys("90⇥120")
        check(
            "one types over it, and Tab goes to the second one",
            text(1) == "P(90<X<120)" && result(1) == "0.6562962427", "\(texts), \(result(1))")
        keys("⇧⇥⇧⇥")
        check(
            "⇧Tab goes back, also into X ~ N(100, 15) above",
            cursorLine == id(0) && model.editor?.state.selectedText == "15",
            "\(model.editor?.state.selectedText ?? "")")
        keys("10⇥")
        check(
            "and Tab from there into the P( )",
            text(0) == "X~N(100,10)" && cursorLine == id(1)
                && model.editor?.state.selectedText == "90", "\(texts)")
        check(
            "the graph follows X while nobody moved it", showsWell(0),
            "\(plane), \(String(describing: line(0)?.distribution?.view))")
        click(.table, of: 0)
        check(
            "the button for a table adds one of probabilities",
            headings(1) == ["x", "P(X<x)"] && cells(1).allSatisfy { !$0.contains("1") }
                && shown(1, 0).first == "70" && shown(1, 0).last == "130"
                && shown(1, 1)[safe: 6] == "0.5",
            "\(headings(1)), \(shown(1, 0)), \(shown(1, 1))")
        while model.undoName != nil { model.undo() }
        settle()
        check("Undo takes all of it away", texts == ["X ~ N(100, 15)", ""], "\(texts)")

        clickNote(of: 0)
        check(
            "15 Is the Variance writes the standard deviation as its root",
            texts[safe: 0] == "X ~ N(100, sqrt(15))" && model.undoName == "Correction"
                && line(0)?.note?.message == "mean 100, standard deviation 3.872983346"
                && line(0)?.note?.button == "",
            "\(texts), \(line(0)?.note?.message ?? "")")
        model.addArea()
        settle()
        check(
            "⌘I adds a P( ) too, 1 standard deviation to both sides in neat numbers",
            texts[safe: 1] == "P(96.1 < X < 103.9)" && cursorLine == id(1), "\(texts)")
        model.requestFocus(id(0), caret: .end)
        settle()
        model.addArea()
        settle()
        check("and goes there the next time", texts.count == 3 && cursorLine == id(1), "\(texts)")
    }

    /// Of several P( ), the graph shades the one that is chosen.
    private func oneIsShaded() {
        open(["X ~ N(100, 15)", "P(X < 90)", "P(X > 130)", "P(90 < X < 130)", ""])
        check(
            "of several P( ), the last one is shaded, and the dots of the others are rings",
            hidden == [false, true, true, false, false] && shade(3) != nil && shade(1) == nil,
            "\(hidden)")
        model.requestFocus(id(1), caret: .end)
        settle()
        check(
            "the one with the cursor is shaded then, and that is no step to undo",
            hidden == [false, false, true, true, false] && shade(1) != nil && shade(3) == nil
                && model.undoName == nil, "\(hidden), \(model.undoName ?? "")")
        model.requestFocus(id(4), caret: .end)
        settle()
        check("and stays so when the cursor leaves it", shade(1) != nil)
        model.toggleHidden(id(2))
        settle()
        check(
            "a click on another dot shades that one", hidden == [false, true, false, true, false],
            "\(hidden)")
        model.toggleHidden(id(2))
        settle()
        check(
            "and one more shades none", hidden == [false, true, true, true, false], "\(hidden)")
        model.showAll()
        settle()
        check(
            "Show All shades one of them again", hidden == [false, true, true, false, false],
            "\(hidden)")
        model.showAll()
        check("and does no more then", model.undoName == "Show All on Graph")
        model.undo()
        model.undo()
        let before = plane
        model.toggleHidden(id(0))
        settle()
        check(
            "without the curve of X, the area is still there, where it was",
            curve(0) == nil && shade(2) != nil && plane == before, "\(hidden)")
        clickGraph(135, 0.0005)
        check("a click in it chooses nothing", model.selectedID == nil)
        clickGraph(130, 0.001)
        check("and one on its edge its line", model.selectedID == id(2))

        // After saving
        model.saveNow()
        let again = SheetModel(storage: Storage(folder: folder))
        check(
            "the same one is shaded when the sheet is opened again",
            again.entries.map(\.hidden) == hidden, "\(again.entries.map(\.hidden))")
    }

    private func waysToWriteX() {
        // Z needs no line, and a name without one can get it.
        open(["P(Z > 1.96)", "P(W < 3)", ""])
        check(
            "P(Z > 1.96) needs no line for Z, and has the curve of N(0, 1)",
            result(0) == "0.02499789515" && curve(0)?.random?.name == "Z" && shade(0) != nil,
            result(0))
        check("the graph shows Z", showsWell(0), "\(plane)")
        check(
            "P(W < 3) says that W has no distribution",
            line(1)?.message == "W has no distribution yet" && line(1)?.added == "W ~ N(0, 1)",
            "\(line(1)?.message ?? ""), \(line(1)?.added ?? "")")
        model.addMissing(before: id(1))
        settle()
        check(
            "the button beside it adds one",
            texts == ["P(Z > 1.96)", "W ~ N(0, 1)", "P(W < 3)", ""]
                && result(2) == "0.998650102" && model.undoName == "Add Distribution",
            "\(texts), \(result(2))")

        // On a sheet with a curve, and where the user moved the graph
        open(["y = x^2 - 2", "X ~ N(100, 15)", ""])
        showFarAway()
        let usual = plane
        check(
            "a new X does not take the graph away from a curve that was there",
            usual.point(0, 0, in: size).x == size.width / 2 && model.lost == [id(1)],
            "\(usual), \(model.lost)")
        clickNote(of: 1, 1)
        check(
            "but Find on Graph goes there",
            showsWell(1) && model.lost.isEmpty && model.viewport.moved, "\(plane)")
        model.standardView()
        settle()
        check("and the standard view back to the curve", plane == usual, "\(plane)")

        open(["y = 0.02", "X ~ N(100, 15)", ""])
        model.zoomToFit()
        settle()
        check("Zoom to Fit shows both", showsWell(1) && model.lost.isEmpty, "\(plane)")
    }

    // MARK: X ~ B(10, 1/4)

    func chances() {
        open(["X ~ B(10, 1/4)", "P(X >= 4)", ""])
        showFarAway()
        check(
            "a variable with whole numbers has bars",
            curve(0) == nil && bars(0)?.bars.map(\.k) == (0...8).map(Double.init) && showsWell(0),
            "\(bars(0)?.bars.map(\.k) ?? [])")
        let tallest = bars(0)?.bars.max { $0.frame.height < $1.frame.height }
        check(
            "as high as the numbers are likely",
            tallest?.k == 2
                && abs((tallest?.frame.height ?? 0) - 0.2815675735 * plane.scaleY) < 0.01
                && abs((tallest?.frame.midX ?? 0) - plane.point(2, 0, in: size).x) < 0.01,
            String(describing: tallest))
        check(
            "those that the P( ) is about are dark",
            dark(0) == [4, 5, 6, 7, 8] && result(1) == "0.2241249084", "\(dark(0)), \(result(1))")
        check(
            "the pointer on a bar shows three probabilities",
            card(3, 0.05) == [
                "P(X = 3) = 0.2502822876", "P(X ≤ 3) = 0.7758750916", "P(X ≥ 3) = 0.474407196",
            ], "\(card(3, 0.05))")
        clickGraph(3, 0.05)
        check("a click on a bar chooses X", model.selectedID == id(0))
        check(
            "the edge of the P( ) is between two bars",
            edge(1, .from).map { abs($0.x - plane.point(3.5, 0, in: size).x) < 0.01 } ?? false)
        drag(1, .from, to: 3.1, 2.4)
        check(
            "and goes from one to the next", texts[safe: 1] == "P(X >= 3)" && dark(0).first == 3,
            "\(texts)")
        drag(1, .from, to: -3)
        check("but not further than the numbers", texts[safe: 1] == "P(X >= 0)", "\(texts)")
        model.undo()
        model.undo()
        settle()

        let others = [
            ("P(X > 4)", IntegralEnd.from, 6.2, "P(X > 6)", [7.0, 8]),
            ("P(X < 4)", .to, 2.2, "P(X < 3)", [0, 1, 2]),
            ("P(X = 4)", .to, 2.2, "P(X = 2)", [2]),
            ("1 - P(X = 0)", .to, 1.8, "1 - P(X = 1)", [0, 2, 3, 4, 5, 6, 7, 8]),
        ]
        for (typed, end, x, wanted, bars) in others {
            open(["X ~ B(10, 1/4)", typed, ""])
            drag(1, end, to: x)
            check(
                "\(typed) can become \(wanted)", texts[safe: 1] == wanted && dark(0) == bars,
                "\(texts), \(dark(0))")
        }

        // Asking for a number
        open(["X ~ B(10, 1/4)", "P(X <= k) = 0.9", ""])
        check(
            "where no number fits, the two beside it are there",
            line(1)?.rows.map(\.text) == [
                "P(X <= 3) = 0.7758750916", "P(X <= 4) = 0.9218730927",
            ], "\(line(1)?.rows.map(\.text) ?? [])")

        // The same from its formula. (10 nCr 3) has one pair of parentheses, as 10 nCr 3 has.
        open(["10 nCr 3", "(10 nCr 3)", ""])
        let widths = model.lines.prefix(2).map {
            FormulaLayout.box($0.typed, size: 20, style: FormulaStyle(ink: .black)).width
        }
        check("(10 nCr 3) looks as 10 nCr 3 does", abs(widths[0] - widths[1]) < 1, "\(widths)")
        type("(10 nCr 3) 0.25^3 0.75^7")
        check(
            "and can be multiplied without a sign",
            texts[safe: 2] == "(nCr(10,3))0.25^3*0.75^7" && result(2) == "0.2502822876",
            "\(texts), \(result(2))")

        // Very many bars, narrower than a point can show
        open(["X ~ B(100000, 1/2)", "P(X < 50100)", ""])
        let many = bars(0)
        check(
            "many bars become an area", many?.areNarrow == true && (many?.bars.count ?? 0) > 300,
            "\(many?.bars.count ?? 0)")
        if let bar = many?.bars.first(where: { $0.k >= 49990 }) {
            let words = card(plane.x(at: bar.frame.midX, in: size), 0.001)
            check(
                "with a card for the number under the pointer",
                words.first?.hasPrefix(String(format: "P(X = %.0f) = 0.0025", bar.k)) == true,
                "\(words)")
        }

        // y = P(X <= x) and y = x!
        open(["X ~ B(10, 1/4)", "y = P(X <= x)", "y = 10 nCr x", ""])
        let steps = curve(1)?.pieces ?? []
        let ends = steps.prefix(4).map { piece in
            [piece.first, piece.last].compactMap { $0.map { plane.x(at: $0.x, in: size) } }
        }
        check(
            "P(X ≤ x) goes up in steps, which begin at the whole numbers",
            ends.count == 4
                && zip(ends.dropFirst(), 0...).allSatisfy { step, k in
                    abs(step[0] - Double(k)) < 0.02 && abs(step[1] - Double(k + 1)) < 0.02
                }, "\(ends)")
        check(
            "so it has no derivative and no integral",
            line(1)?.hasDerivative == false && model.derivativeText(for: id(1)) == nil)
        let dots = curve(2)
        check(
            "a curve that has only whole numbers x is a row of dots",
            dots?.isDots == true && dots?.pieces.allSatisfy { $0.count == 1 } == true
                && (dots?.pieces.count ?? 0) >= 11, "\(dots?.pieces.count ?? 0)")
        model.requestFocus(id(2), caret: .end)
        settle()
        check(
            "which has none either: ⌘D and ⌘I do nothing",
            model.curveSource == nil && model.areaSource == nil)
    }

    // MARK: The list

    func choosingDistributions() {
        open(["2 + 3", ""])
        showFarAway()
        let button = CGPoint(x: ContentView.sheetWidth(for: 1180) - 200, y: 20)
        let usual = plane
        click(button)
        check(
            "the button Distribution opens a list, and adds nothing",
            model.distributions?.selection == nil && model.distributions != nil
                && texts == ["2 + 3", ""], "\(texts)")
        let names = DistributionName.all.map(\.title)
        check(
            "of nine distributions",
            names == [
                "Normal", "Binomial", "Geometric", "Poisson", "Student’s t", "Chi-squared", "F",
                "Uniform", "Exponential",
            ], "\(names)")
        model.selectDistribution(1)
        settle()
        let start = DistributionName.all[1].start
        check(
            "the graph shows the one under the pointer",
            model.distributions?.bars(plane: model.viewport.shown, size: size)?.bars.count == 11
                && model.viewport.shown.shows(start.view, in: size) && plane == usual,
            "\(model.viewport.shown)")
        pressKey(125, "\u{F701}")
        pressKey(125, "\u{F701}")
        check("↓ goes through the list", model.distributions?.selection == 3)
        pressKey(126, "\u{F700}")
        check("and ↑ back", model.distributions?.selection == 2)
        pressKey(53, "\u{1B}")
        check(
            "Esc closes it, and the graph is where it was",
            model.distributions == nil && model.viewport.shown == usual && texts.count == 2)

        click(button)
        let place = { (k: Int) in  // the middle of row k
            CGPoint(x: button.x + 60, y: button.y + 12 + 5 + 6 + 42 * (CGFloat(k) + 0.5))
        }
        click(place(1))
        check(
            "a click adds X ~ and a P( ), with the first number selected",
            texts == ["2 + 3", "X ~ B(10, 1/2)", "P(4 <= X <= 6)", ""]
                && model.distributions == nil && cursorLine == id(1)
                && model.editor?.state.selectedText == "10"
                && model.undoName == "Add Distribution", "\(texts)")
        check("and the graph goes there", showsWell(1) && dark(1) == [4, 5, 6], "\(plane)")
        keys("20⇥0.3⇥3")
        check(
            "the numbers are typed one after the other, with Tab",
            text(1) == "X~B(20,0.3)" && text(2) == "P(3<=X<=6)" && result(2) == "0.5725266799",
            "\(texts), \(result(2))")
        click(button)
        pressKey(125, "\u{F701}")
        pressKey(36, "\r")
        check(
            "the next one has another letter, and Return takes it",
            texts[safe: 3] == "Y ~ N(0, 1)" && texts[safe: 4] == "P(-1 < Y < 1)"
                && cursorLine == id(3) && hidden == [false, false, true, false, false, false],
            "\(texts), \(hidden)")
        click(button)
        click(button)
        check("a second click on the button closes the list", model.distributions == nil)
        click(button)
        click(CGPoint(x: 900, y: 500))
        check("and so does one elsewhere", model.distributions == nil && texts.count == 6)
        click(button)
        pressKey(0, "a")
        check("or another key", model.distributions == nil)
        for _ in 0..<20 where texts.count > 2 { model.undo() }
        settle()
        check("Undo takes all of it away", texts == ["2 + 3", ""], "\(texts)")

        // In a narrow window, the buttons above the sheet are signs without words.
        window.setContentSize(CGSize(width: 380, height: 420))
        settle(0.3)
        for x in stride(from: 380.0 - 130, to: 380 - 190, by: -6) where model.distributions == nil {
            click(CGPoint(x: x, y: 20))
        }
        check("in a narrow window, the button is there too", model.distributions != nil)
        model.selectDistribution(0)
        settle()
        model.closeDistributions()
        settle()
    }
}
