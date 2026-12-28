// The checks of points on the graph (docs/07-mac-app.md, section 3, step 22): lines such as (2, 3),
// and the numbers of tables.
import AppKit

extension SelfTestRun {
    private var size: CGSize { graphView?.bounds.size ?? .zero }
    private var plane: Plane { model.viewport.plane }
    private var series: [DotCache.Series] {
        model.dots.series(of: model, plane: plane, size: size)
    }
    /// The points that the graph has of line i, or of a column of the table there.
    private func points(_ i: Int, _ column: Int? = nil) -> [XY]? {
        series.first { $0.points.source == Drawing(id: id(i), column: column) }?.points.at
    }
    private func isSeen(_ x: Double, _ y: Double) -> Bool {
        CGRect(origin: .zero, size: size).contains(plane.point(x, y, in: size))
    }
    /// All points of the table at line i can be seen, and they fill the graph.
    private func showsWell(_ i: Int) -> Bool {
        let extent = Extent(series.filter { $0.points.source.id == id(i) }.map(\.points))
        return extent.map { plane.shows($0, in: size) && plane.isFilled(by: $0, in: size) } ?? false
    }

    private func clickGraph(_ x: Double, _ y: Double) {
        guard let graph = graphView else { return }
        let p = plane.point(x, y, in: size)
        graph.mouseDown(with: mouse(.leftMouseDown, at: p, in: graph))
        graph.mouseUp(with: mouse(.leftMouseUp, at: p, in: graph))
        settle()
    }
    /// What the graph says beside the pointer about the dot there.
    private func words(_ x: Double, _ y: Double) -> [String] {
        let p = plane.point(x, y, in: size)
        let mark = model.points.mark(near: p, of: model, plane: plane, size: size, within: 9)
        return model.dots.dot(at: p, before: mark, of: model, plane: plane, size: size, within: 9)
            .map { model.dots.words(of: $0.series, $0.dot, in: model) } ?? []
    }

    /// What color a point of the graph has.
    private func color(_ x: Double, _ y: Double) -> NSColor? {
        guard let graph = graphView else { return nil }
        let place = CGRect(origin: plane.point(x, y, in: size), size: CGSize(width: 1, height: 1))
        let part = graph.convert(place, to: host)
        guard let picture = host.bitmapImageRepForCachingDisplay(in: part) else { return nil }
        host.cacheDisplay(in: part, to: picture)
        return picture.colorAt(x: 0, y: 0)?.usingColorSpace(.sRGB)
    }

    /// A click on the dot in a heading.
    private func clickDot(_ i: Int, _ column: Int) {
        guard let grid = grid(i), let dot = grid.dotRect(column) else {
            return check("column \(column) has a dot", false)
        }
        let p = CGPoint(x: dot.midX, y: dot.midY)
        grid.mouseDown(with: mouse(.leftMouseDown, at: p, in: grid))
        grid.mouseUp(with: mouse(.leftMouseUp, at: p, in: grid))
        settle()
    }
    private func dots(_ i: Int) -> [ColumnDot?] {
        model.table(id(i)).map(model.columnDots) ?? []
    }

    private static let trolley = """
        t (s)\tv (m/s)
        0\t0.31
        0.5\t1.22
        1\t2.28
        1.5\t3.16
        2\t4.27
        2.5\t5.09
        3\t6.21
        3.5\t7.05
        4\t8.12
        4.5\t8.94
        """

    // MARK: Whatever is done

    /// Clicks on one of the dots on the graph.
    func clickAnyDot(_ dice: inout Dice) {
        let places = series.flatMap(\.dots).map(\.at)
        guard !places.isEmpty, let graph = graphView else { return }
        let p = dice.pick(places)
        graph.mouseDown(with: mouse(.leftMouseDown, at: p, in: graph))
        graph.mouseUp(with: mouse(.leftMouseUp, at: p, in: graph))
    }

    /// What is wrong with the dots on the graph, or nil.
    func troubleWithDots() -> String? {
        for entry in model.entries {
            guard let table = model.table(entry.id) else { continue }
            for (c, dot) in model.columnDots(table).enumerated() {
                let shown = series.contains { $0.points.source == Drawing(id: entry.id, column: c) }
                if shown != (dot?.shown ?? false) { return "the dots of column \(c) are wrong" }
            }
        }
        if !series.allSatisfy({ (0..<Theme.curveCount).contains($0.points.color) }) {
            return "dots without a color"
        }
        let p = plane
        let numbers = [p.centerX, p.centerY, p.scaleX, p.scaleY]
        if !numbers.allSatisfy(\.isFinite) || p.scaleX <= 0 || p.scaleY <= 0 {
            return "the graph shows no part of the plane"
        }
        return nil
    }

    // MARK: Lines

    func points() {
        open(["P = (2, 3)", "a = 1", "(a, a^2)", "(-3, 1), (-2, 2)", ""])
        model.select(nil)
        settle()
        let usual = plane
        check(
            "P = (2, 3) is a dot on the graph with a color of its own",
            points(0) == [XY(x: 2, y: 3)] && model.entries[safe: 0]?.color == 0
                && model.lines[safe: 0]?.rows.isEmpty == true,
            "\(String(describing: points(0)))")
        let name = model.namePlaces.frames[id(0)]
        let place = plane.point(2, 3, in: size)
        check(
            "with its name beside it",
            name.map { !$0.contains(place) && $0.insetBy(dx: -24, dy: -24).contains(place) }
                ?? false, "\(String(describing: name)), \(place)")
        check(
            "(a, a^2) says where it is", model.lines[safe: 2]?.rows.map(\.text) == ["(1, 1)"],
            "\(model.lines[safe: 2]?.rows.map(\.text) ?? [])")
        check(
            "a line can have more than one",
            points(3) == [XY(x: -3, y: 1), XY(x: -2, y: 2)], "\(String(describing: points(3)))")

        model.slideStarted(id(1))
        model.slide(id(1), to: 2)
        settle()
        check(
            "a point goes with the slider, and the graph stays",
            points(2) == [XY(x: 2, y: 4)] && plane == usual, "\(String(describing: points(2)))")
        model.slideEnded(id(1))
        check(
            "the pointer on it shows its numbers",
            words(2, 4) == ["(2, 4)"] && words(2, 3) == ["P = (2, 3)"], "\(words(2, 3))")
        clickGraph(-2, 2)
        check("a click on it chooses its line", model.selectedID == id(3))
        model.toggleHidden(id(0))
        settle()
        check("it can be hidden", points(0) == nil && model.namePlaces.frames[id(0)] == nil)

        model.requestFocus(id(4), caret: .end)
        settle()
        type("(20, 30)")
        check("a point far away is shown at once", isSeen(20, 30) && isSeen(-3, 1), "\(plane)")
        type(", (1")
        check(
            "also while the next one is typed", isSeen(20, 30) && points(4) == [XY(x: 20, y: 30)],
            texts[safe: 4])
        while texts[safe: 4] != "" && model.undoName != nil { model.undo() }
        settle()
        check("without it the graph is as before", plane == usual, "\(texts)")

        open(["f(x) = 2sin(1.5x)", "P = (1, f(1))", ""])
        model.select(nil)
        settle(0.3)
        let color = color(1, 2 * sin(1.5))
        check(
            "a point is on top of the maximum that the graph marks beside it",
            model.points.marks(of: model, plane: plane, size: size).contains {
                hypot(($0.x - 1) * plane.scaleX, ($0.y - 2 * sin(1.5)) * plane.scaleY) < 5
            } && color.map { $0.redComponent > $0.blueComponent + 0.3 } ?? false,
            String(describing: color))
        numbers()
        curvesAndNumbers()
        largeAndSmall()
        manyPoints()
    }

    // MARK: The numbers of tables

    private func numbers() {
        open([""])
        model.addTable()
        settle()
        paste(SelfTestRun.trolley)
        check(
            "the numbers of a table are dots, and the graph shows all of them",
            points(0, 1)?.count == 10 && points(0, 1)?[4] == XY(x: 2, y: 4.27) && showsWell(0)
                && isSeen(0, 0) && !model.viewport.moved, "\(plane)")
        check("the horizontal axis has no dot in its heading", dots(0).first == .some(nil))
        check(
            "the other column has one in the color of its points",
            dots(0)[safe: 1] == ColumnDot(color: 0, shown: true) && series.first?.points.color == 0,
            "\(dots(0))")
        check(
            "the pointer on a dot says where it is, and in which row",
            words(2, 4.27) == ["(2, 4.27)", "v, row 5"], "\(words(2, 4.27))")
        clickGraph(3, 6.21)
        check(
            "a click on a dot chooses its row in the table",
            chosen == "1, 6" && window.firstResponder === grid(0), chosen)
        let rings = { self.model.dots.rings(of: self.model, plane: self.plane, size: self.size) }
        check(
            "which has a ring around it on the graph",
            rings().map(\.at) == [plane.point(3, 6.21, in: size)], "\(rings())")
        keys("⇧↓⇧↓")
        check("three rows have three", rings().count == 3, "\(rings().count)")

        model.addColumn(id(0))
        settle()
        keys("v/t⏎")
        check(
            "a column that is calculated from them is drawn too, without rows that have no value",
            series.count == 2 && points(0, 2)?.count == 10 && series.last?.dots.count == 9
                && dots(0)[safe: 2] == ColumnDot(color: 1, shown: true),
            "\(series.map(\.dots.count))")
        let before = plane
        clickDot(0, 2)
        check(
            "a click on the dot in its heading hides it",
            points(0, 2) == nil && points(0, 1) != nil
                && dots(0)[safe: 2] == ColumnDot(color: 1, shown: false)
                && model.undoName == "Hide on Graph", "\(dots(0)), \(model.undoName ?? "")")
        clickDot(0, 1)
        check("nothing moves when the last one is hidden", series.isEmpty && plane == before)
        model.undo()
        model.undo()
        settle()
        check("Undo shows them again", series.count == 2)

        click(0, 2, ChosenCells.heading)
        check(
            "Hide on Graph in the menu is for the chosen column",
            model.drawnSource == Drawing(id: id(0), column: 2))
        menu(0, 2, ChosenCells.heading, run: "Connect the Points")
        check(
            "the points can be connected, but not over a row without a value",
            series.last?.lines.count == 1 && series.last?.lines.first?.count == 9
                && series.first?.lines.isEmpty == true, "\(series.map(\.lines.count))")
        menu(0, 2, ChosenCells.heading, run: "Hide All Others")
        check("the others can be hidden", points(0, 1) == nil && points(0, 2) != nil)
        model.saveNow()
        let again = SheetModel(storage: Storage(folder: folder))
        check(
            "all this is saved", again.entries[safe: 0]?.table == model.entries[safe: 0]?.table,
            "\(String(describing: again.entries[safe: 0]?.table?.columns.last))")
        model.showAll()
        check("and shown again", points(0, 1) != nil)

        // 1/u and 1/v: the way to a straight line
        menu(0, 1, ChosenCells.heading, run: "Use as Horizontal Axis")
        settle()
        check(
            "another column can be the horizontal axis",
            points(0, 1)?[4] == XY(x: 4.27, y: 2) && showsWell(0), "\(headings(0))")
    }

    private func curvesAndNumbers() {
        open(["f(x) = x^2/2", ""])
        let usual = plane
        model.requestFocus(id(1), caret: .end)
        settle()
        model.addTable()
        settle()
        paste("x\ty\n-2\t1.9\n-1\t0.4\n0\t0.2\n1\t0.6\n2\t2.1")
        check(
            "where a curve was first, the graph stays if it shows the numbers well",
            points(1, 1)?.count == 5 && plane == usual)
        check(
            "the points have another color than the curve",
            dots(1)[safe: 1] == ColumnDot(color: 1, shown: true), "\(dots(1))")
        model.addColumn(id(1))
        settle()
        keys("f(x)⏎")
        check(
            "f(x) is there as a curve, so its values are no dots, but have its color",
            dots(1)[safe: 2] == ColumnDot(color: 0, shown: false) && points(1, 2) == nil,
            "\(dots(1))")
        clickDot(1, 2)
        check("they can be", points(1, 2)?.first == XY(x: -2, y: 2), "\(dots(1))")
        clickDot(1, 2)
        click(1, 2, 0)
        check(
            "a chosen cell of f(x) has its ring on the curve",
            model.dots.rings(of: model, plane: plane, size: size).map(\.at).contains(
                plane.point(-2, 2, in: size)))
        keys("↓↓↓↓", wait: 0.2)
        check("which goes along with the arrow keys", chosen == "2, 4", chosen)
        model.setCell(id(1), 0, 4, to: "60")
        settle()
        check("numbers far away move the graph", plane != usual && showsWell(1), "\(plane)")

        open([""])
        model.addTable()
        settle()
        paste("x\ty\n0\t0\n1\t1.1\n2\t3.8\n3\t3.2")
        let fitted = plane
        check("numbers alone fill the graph", fitted != usual && showsWell(0), "\(fitted)")
        model.requestFocus(id(1), caret: .end)
        settle()
        type("y = x + 0.5")
        check(
            "and a curve does not take it away from them",
            model.lines[safe: 1]?.hasCurve == true && plane == fitted, "\(plane)")
        model.viewport.plane.move(dx: 2000, dy: 0)
        model.zoomToFit()
        settle()
        check("Zoom to Fit shows all points again", isSeen(0, 0) && isSeen(3, 3.2), "\(plane)")
        model.standardView()
        check("and the standard view, too", plane == fitted, "\(plane)")
        window.setContentSize(CGSize(width: 1400, height: 700))
        settle(0.3)
        check("in a window of another size they fill it again", showsWell(0) && plane != fitted)
        model.removeTable(id(0))
        settle(0.3)
        check(
            "without the table, the view is the usual one", plane == Plane(), "\(plane)")
    }

    /// The numbers of physics are not all between −5 and 5.
    private func largeAndSmall() {
        for (text, what) in [
            ("r\tT\n5.79e10\t7.6e6\n1.496e11\t3.16e7\n7.785e11\t3.74e8", "the planets"),
            ("x\tE\n4.05e-7\t4.9e-19\n5.46e-7\t3.64e-19", "light"),
            ("year\tpeople\n1950\t2500000000\n2020\t7840000000", "all people"),
            ("x\ty\n1000000\t3\n1000001\t4\n1000003\t7", "large numbers close together"),
        ] {
            open([""])
            model.addTable()
            settle()
            paste(text)
            check("the graph can show the numbers of \(what)", showsWell(0), "\(plane)")
        }
        let labels = [
            NumberText.axis(1_000_001, step: 1), NumberText.axis(2_000_000, step: 1_000_000),
            NumberText.axis(5.00001, step: 0.00001), NumberText.axis(0.00002, step: 0.00001),
            NumberText.axis(2.5, step: 0.5), NumberText.axis(-6e11, step: 2e11),
        ]
        check(
            "and writes them in the shortest way",
            labels == ["1000001", "2 × 10⁶", "5.00001", "2 × 10⁻⁵", "2.5", "−6 × 10¹¹"],
            "\(labels)")

        open(["f(x) = x^2/10^15 - 10^7", ""])
        model.viewport.plane.fit(x: 0...2e11, y: -2e7...4e7, in: size)
        let marks = model.points.marks(of: model, plane: plane, size: size)
        check(
            "the points of a curve are found there too",
            marks.contains { $0.kinds.contains(.zero) && abs($0.x - 1e11) < 1 }, "\(marks)")
        guard let graph = graphView else { return }
        for _ in 0..<400 { graph.zoom(by: 1.5, at: CGPoint(x: 200, y: 200)) }
        let near = plane
        for _ in 0..<2000 { graph.zoom(by: 1 / 1.5, at: CGPoint(x: 500, y: 300)) }
        check(
            "zooming ends where numbers have no more digits, and a circle stays a circle",
            [near, plane].allSatisfy { $0 == $0.clamped() && $0.scaleX.isNormal }
                && abs(near.scaleX / near.scaleY / (plane.scaleX / plane.scaleY) - 1) < 1e-9,
            "\(near), \(plane)")
    }

    private func manyPoints() {
        open([""])
        model.addTable()
        settle()
        paste(
            "x\ty\n"
                + (0..<10000).map { i in
                    let x = Double(i) / 1000
                    return "\(x)\t\(sin(x) + Double((i * 7919) % 1000) / 2000)"
                }.joined(separator: "\n"))
        guard let graph = graphView else { return }
        let begin = Date()
        for _ in 0..<20 {
            graph.move(dx: 3, dy: 1)
            host.layoutSubtreeIfNeeded()
            host.display()
        }
        let each = Date().timeIntervalSince(begin) * 1000 / 20
        let start = Date()
        for k in 0..<100 { _ = words(Double(k) / 10, 0.5) }
        let pointer = Date().timeIntervalSince(start) * 1000 / 100
        check(
            "ten thousand points are drawn, each place once",
            series.first?.dots.count ?? 0 > 9000 && series.first?.drawn.count ?? 0 < 9000,
            "\(series.first?.dots.count ?? 0), \(series.first?.drawn.count ?? 0)")
        print(
            String(
                format:
                    "      10000 points: %.1f ms for each step of a drag, %.1f ms for the pointer",
                each, pointer))
    }
}
