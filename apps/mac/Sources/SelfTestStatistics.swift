// The checks of lists and statistics (docs/07-mac-app.md, section 3, step 23), with real keys and
// clicks on the buttons. The numbers themselves, and what the lines mean, are checked in
// tests/summary_tests.cpp and tests/list_tests.cpp.
import AppKit

extension SelfTestRun {
    private var size: CGSize { graphView?.bounds.size ?? .zero }
    private var plane: Plane { model.viewport.plane }
    private func line(_ i: Int) -> LineInfo? { model.lines[safe: i] }
    private func text(_ i: Int) -> String { SheetModel.compact(texts[safe: i] ?? "") }
    private func rows(_ i: Int) -> [String] { line(i)?.rows.map(\.text) ?? [] }
    private var selected: String { model.editor?.state.selectedText ?? "" }

    private func bars(_ i: Int) -> Bars? {
        model.bars.bars(of: model, plane: plane, size: size).first { $0.id == id(i) }
    }
    private func box(_ i: Int) -> BoxPicture? {
        model.boxes.boxes(of: model, plane: plane, size: size).first { $0.id == id(i) }
    }
    /// How many numbers are in each bar.
    private func counts(_ i: Int) -> [Double] { line(i)?.histogram?.bars ?? [] }
    /// The numbers of stats(v) with their names: "mean 72.91666667".
    private func statistics(_ i: Int) -> [String] {
        line(i)?.statistics?.rows.map { "\($0.label.isEmpty ? $0.sign : $0.label) \($0.text)" }
            ?? []
    }
    private func dotsShown(_ i: Int) -> [Bool?] {
        model.table(id(i)).map { model.columnDots($0).map { $0?.shown } } ?? []
    }
    /// The graph shows all of a histogram, and not just as a small heap.
    private func showsWell(_ i: Int) -> Bool {
        guard let view = line(i)?.histogram?.view else { return false }
        return plane.shows(view, in: size) && plane.isFilled(by: view, in: size)
    }
    /// It shows all of a box plot, above the zoom buttons.
    private func showsBox(_ i: Int) -> Bool {
        guard let box = box(i) else { return false }
        let ends = [box.from, box.to] + box.outliers.map(\.x)
        return ends.allSatisfy { $0 > 20 && $0 < size.width - 20 }
            && box.box.minY > plane.point(0, 0, in: size).y + 26
            && box.box.maxY < size.height - 44
    }

    private static let scores = """
        score
        72
        85
        64
        91
        77
        58
        69
        83
        75
        31
        88
        70
        66
        79
        74
        97
        61
        81
        73
        68
        76
        63
        78
        71
        """
    private static let trolley = "t\tv\n0\t1\n1\t3.1\n2\t4.9\n3\t7.2\n4\t9.1\n5\t10.8"

    /// A sheet with a table and these lines under it.
    private func openTable(_ text: String, _ lines: [String] = [], height: CGFloat = 1100) {
        open([""], height: height)
        paste(text)
        for line in lines {
            model.requestFocus(id(model.entries.count - 1), caret: .end)
            settle(0.02)
            type(line)
        }
        showFarAway()  // which gives the keyboard to the first line or table
        model.requestFocus(id(model.entries.count - 1), caret: .end)
        settle()
    }

    // MARK: Clicks

    /// Clicks "Statistics" under a table without points, below "Show All 24 Rows" if that is there.
    private func clickStatistics(ofTable i: Int, x: CGFloat = 30) {
        guard let grid = grid(i) else { return check("table \(i) is there", false) }
        let frame = grid.convert(grid.bounds, to: host)
        let table = model.table(id(i))
        let rows = table?.info.rows ?? 0
        let isFolded = rows > table?.typed.shownRows(of: rows) ?? 0
        click(CGPoint(x: frame.minX + x, y: frame.maxY + 18 + (isFolded ? 28 : 0)))
    }
    private enum Button { case histogram, boxPlot }
    /// Clicks one of the two buttons under stats(v) in line i.
    private func click(_ button: Button, under i: Int) {
        guard let next = field(i + 1) else { return check("line \(i + 1) is there", false) }
        let frame = next.convert(next.bounds, to: host)
        // The next line is higher if it has a tall formula, so this one must have none.
        let bottom = frame.minY - 2 * RowView.padding - 1
        click(CGPoint(x: frame.minX + (button == .histogram ? 35 : 114), y: bottom - 10))
    }
    /// Clicks x̄ at the right end of a line with a list.
    private func clickMean(_ i: Int) {
        guard let line = field(i) else { return check("line \(i) is there", false) }
        let right = ContentView.sheetWidth(for: host.bounds.width) - RowView.deleteColumn
        click(
            CGPoint(
                x: right - SignButtonSize.width / 2, y: line.convert(line.bounds, to: host).midY))
    }
    private func clickGraph(_ p: CGPoint) {
        guard let graph = graphView else { return }
        graph.mouseDown(with: mouse(.leftMouseDown, at: p, in: graph))
        graph.mouseUp(with: mouse(.leftMouseUp, at: p, in: graph))
        settle()
    }

    // MARK: Whatever is done

    /// Types a line with a list, or uses one of the buttons for statistics.
    func anythingStatistical(_ dice: inout Dice) {
        let i = dice(model.entries.count)
        let what = dice(10)
        trace("statistics \(what) at \(i) of \(texts)")
        switch what {
        case 0: model.addStatistics()
        case 1: model.addStatistics(of: id(i))
        case 2:
            let tables = model.entries.indices.filter { model.entries[$0].table != nil }
            if !tables.isEmpty { model.addStatistics(ofTable: id(dice.pick(tables))) }
        case 3, 4, 5:
            guard let i = model.lines.indices.last(where: { line($0)?.statistics != nil }) else {
                return
            }
            dice(2) == 0 ? model.addHistogram(of: id(i)) : model.addBoxPlot(of: id(i))
            settle(0.01)
            if dice(2) == 0 { keys(dice.pick(["2", "0", "0.5", "⌫", "x"]), wait: 0) }
        default:
            model.requestFocus(id(model.entries.count - 1), caret: .end)
            settle(0.01)
            type(
                dice.pick([
                    "[3, 5, 8]", "L = [1...9]", "2L + a", "L[2", "{1, a", "mean(L)", "sum(v^2)",
                    "stats(v)", "stats([a, 2a, 9])", "histogram(L", "histogram(t, 1)",
                    "boxplot(v)", "boxplot([1, 2, 3, 40])", "histogram([1...50], 0.01)", "f(L)",
                    "v/2", "max(v, 3)",
                ]))
        }
    }

    /// What is wrong with the histograms and the box plots, or nil.
    func troubleWithPictures() -> String? {
        for i in model.lines.indices {
            guard let entry = model.entries[safe: i], let line = line(i),
                line.histogram != nil || line.boxPlot != nil
            else { continue }
            if entry.color == nil { return "the picture in line \(i) has no color" }
            guard let histogram = line.histogram else { continue }
            let isLost = !entry.hidden && !plane.showsWell(histogram.view, in: size)
            if isLost != model.lost.contains(entry.id) { return "line \(i) is lost, or is not" }
        }
        let shown = model.boxes.boxes(of: model, plane: plane, size: size)
        for (one, next) in zip(shown, shown.dropFirst()) where one.box.maxY >= next.box.minY {
            return "two box plots are at the same place"
        }
        return nil
    }

    // MARK: The numbers of a table

    func statistics() {
        openTable(SelfTestRun.scores)
        check(
            "a column that is pasted becomes a table with one column",
            headings(0) == ["score"] && shown(0, 0).count == 24 && texts == ["", ""],
            "\(headings(0)), \(texts)")
        clickStatistics(ofTable: 0)
        check(
            "the button Statistics adds stats(score) below",
            texts == ["", "stats(score)", ""] && cursorLine == id(1)
                && model.undoName == "Add Statistics", "\(texts)")
        check(
            "it shows the ten numbers, the first five on the left",
            statistics(1) == [
                "n 24", "mean 72.91666667", "SD (sample) 13.09137342",
                "SD (population) 12.81573469", "sum 1750", "min 31", "Q1 67", "median 73.5",
                "Q3 80", "max 97",
            ] && line(1)?.statistics?.firstCount == 5, "\(statistics(1))")
        clickStatistics(ofTable: 0)
        check("and goes there the next time", texts.count == 3 && cursorLine == id(1), "\(texts)")
        histogram()
        boxPlot()
        severalColumns()
        howOften()
    }

    private func histogram() {
        click(.histogram, under: 1)
        check(
            "the button Histogram adds one, with the width of its bars selected",
            texts == ["", "stats(score)", "histogram(score, 5)", ""] && cursorLine == id(2)
                && selected == "5" && model.undoName == "Add Histogram", "\(texts), \(selected)")
        check(
            "with 14 bars, from 30 to 100",
            counts(2) == [1, 0, 0, 0, 0, 1, 3, 3, 5, 5, 2, 2, 1, 1]
                && line(2)?.histogram?.start(of: 0) == 30 && bars(2)?.bars.count == 10,
            "\(counts(2))")
        check("the graph goes there", showsWell(2) && model.lost.isEmpty, "\(plane)")
        let bar = bars(2)?.bars.first { $0.k == 9 }
        check(
            "a bar is as wide and as high as its numbers say",
            bar.map {
                abs($0.frame.minX - self.plane.point(75, 5, in: self.size).x) < 3
                    && abs($0.frame.maxX - self.plane.point(80, 5, in: self.size).x) < 3
                    && abs($0.frame.minY - self.plane.point(75, 5, in: self.size).y) < 0.01
            } == true, String(describing: bar))
        let card = bar.flatMap { bars(2)?.card(of: $0, in: model.sheet) } ?? []
        check(
            "the pointer on it shows from where to where it goes, and how many numbers it has",
            card == ["75 ≤ score < 80", "5 of 24 numbers"], "\(card)")
        keys("10")
        check(
            "one types another width, and the graph shows it at once",
            texts[safe: 2] == "histogram(score,10)" && counts(2) == [1, 0, 1, 6, 10, 4, 2]
                && showsWell(2), "\(texts), \(counts(2)), \(plane)")
        keys("⌫⌫0", wait: 1)
        check(
            "with 0 there are no bars, and the line says why",
            line(2)?.histogram == nil && line(2)?.message.contains("greater than 0") == true
                && line(2)?.problem.instead == "5",
            "\(line(2)?.message ?? ""), \(line(2)?.problem.instead ?? "")")
        model.correct(id(2))
        settle()
        check("a button writes a good width", counts(2).count == 14, "\(texts)")
        let before = plane
        model.select(nil)
        clickGraph(plane.point(77, 2, in: size))
        check(
            "a click on a bar chooses the line", model.selectedID == id(2) && plane == before,
            "\(String(describing: model.selectedID))")
    }

    private func boxPlot() {
        click(.boxPlot, under: 1)
        check(
            "the button Box Plot adds one below the histogram",
            texts.count == 5 && text(2) == "histogram(score,5)" && text(3) == "boxplot(score)"
                && cursorLine == id(3) && model.undoName == "Add Box Plot", "\(texts)")
        check(
            "it is below the numbers of the x axis, and the graph makes room for it",
            showsBox(3) && showsWell(2) && model.lost.isEmpty, "\(plane), \(size)")
        let picture = box(3)
        let x = { (value: Double) in self.plane.point(value, 0, in: self.size).x }
        check(
            "the box goes from Q1 to Q3, the lines to the last number that is near, 31 is a point",
            picture.map {
                [$0.from - x(58), $0.lower - x(67), $0.median - x(73.5), $0.upper - x(80)]
                    .allSatisfy { abs($0) < 0.01 } && abs($0.to - x(97)) < 0.01
            } == true && picture?.outliers.map { ($0.x - x(31)).rounded() } == [0],
            String(describing: picture))
        guard let picture else { return }
        let middle = CGPoint(x: picture.lower + 5, y: picture.y)
        let card = { (p: CGPoint) in
            self.model.boxes.box(at: p, of: self.model, plane: self.plane, size: self.size)
                .map { $0.box.card(outlier: $0.outlier) } ?? []
        }
        check(
            "the pointer on it shows its five numbers",
            card(middle) == ["24 numbers", "min 31", "Q1 67", "median 73.5", "Q3 80", "max 97"],
            "\(card(middle))")
        check(
            "and on the point, which number it is",
            card(picture.outliers[0]) == ["31", "More than 1.5 box lengths from the box"],
            "\(card(picture.outliers[0]))")
        model.select(nil)
        clickGraph(middle)
        check("a click on it chooses the line", model.selectedID == id(3))
        let colors = [2, 3].map { model.entries[safe: $0]?.color }
        check("both have colors", colors[0] != nil && colors[1] != nil && colors[0] != colors[1])

        model.toggleHidden(id(3))
        settle()
        check(
            "hidden, it is gone, and the graph has more room for the bars",
            box(3) == nil && showsWell(2), "\(plane)")
        model.undo()
        settle()
        for text in ["boxplot(score/2)", "boxplot([20, 30, 35, 40, 90])"] {
            model.requestFocus(id(model.entries.count - 1), caret: .end)
            settle(0.02)
            type(text)
        }
        settle()
        check(
            "three of them are one below the other",
            (3...5).allSatisfy(showsBox) && troubleWithPictures() == nil
                && [3, 4, 5].compactMap { self.box($0)?.y }.sorted()
                    == [3, 4, 5].compactMap { self.box($0)?.y },
            "\([3, 4, 5].map { self.box($0)?.box ?? .null }), \(plane)")
        check(
            "on the graph they have the names of their lists",
            line(3)?.boxPlot?.label != nil && line(4)?.boxPlot?.label != nil
                && line(5)?.boxPlot?.label == nil)
        model.saveNow()
        let again = SheetModel(storage: Storage(folder: folder))
        check(
            "opened again, the sheet shows the same",
            again.lines.map(\.boxPlot) == model.lines.map(\.boxPlot)
                && again.lines[safe: 2]?.histogram == line(2)?.histogram)
        while model.undoName != nil { model.undo() }
        settle()
        check("Undo takes all of it away", model.entries.count == 1, "\(texts)")
    }

    private func severalColumns() {
        openTable(SelfTestRun.trolley, ["v = u + a t"])
        check(
            "without a chosen cell, the statistics are about the second column",
            model.table(id(0)).flatMap(model.statisticsColumn) == 1 && dotsShown(0) == [nil, true],
            "\(dotsShown(0)), \(chosen)")
        let points = plane
        // Beside "Fit a Line" and "Fit a Curve"
        clickStatistics(ofTable: 0, x: 230)
        check(
            "so the button adds stats(v)", texts == ["", "stats(v)", "v=u+a t", ""], "\(texts)")
        click(.histogram, under: 1)
        check(
            "a histogram hides the points of the table and their curve, which have other axes",
            texts[safe: 2] == "histogram(v, 2)" && dotsShown(0) == [nil, false]
                && model.entries[safe: 3]?.hidden == true && showsWell(2)
                && counts(2) == [1, 1, 1, 1, 1, 1], "\(texts), \(dotsShown(0)), \(counts(2))")
        model.undo()
        settle()
        check(
            "one Undo shows them again",
            texts.count == 4 && dotsShown(0) == [nil, true]
                && model.entries[safe: 2]?.hidden == false && plane == points,
            "\(texts), \(dotsShown(0)), \(plane)")
        click(0, 0, 2)
        check(
            "with a cell of t chosen, the button is about t",
            model.table(id(0)).flatMap(model.statisticsColumn) == 0
                && model.statisticsSource == id(0))
        model.addStatistics()
        settle()
        check(
            "and so is Add Statistics in the menu", texts[safe: 1] == "stats(t)", "\(texts)")

        // Typed by hand, the points stay, but the graph goes to the bars.
        openTable(SelfTestRun.trolley, ["histogram(v, 3)"])
        check(
            "a histogram that is typed does not hide the points, and the graph shows it",
            dotsShown(0) == [nil, true] && showsWell(1),
            "\(texts), \(dotsShown(0)), \(plane)")
        open(["y = x^2 - 2", "histogram([100...150], 10)", ""])
        check(
            "one that was typed below a curve can be found",
            model.lost == [id(1)] && !showsWell(1), "\(model.lost), \(plane)")
        model.findOnGraph(id(1))
        settle()
        check("with Find on Graph", showsWell(1) && model.lost.isEmpty, "\(plane)")
    }

    /// A column f says how often the others are there.
    private func howOften() {
        openTable("k\tf\n1\t4\n2\t9\n3\t6\n4\t1")
        click(0, 1, 1)
        check(
            "the button is never about f",
            model.table(id(0)).flatMap(model.statisticsColumn) == 0,
            "\(String(describing: model.table(id(0)).flatMap(model.statisticsColumn)))")
        model.addStatistics(ofTable: id(0))
        settle()
        check(
            "a column f says how often the numbers are there",
            texts[safe: 1] == "stats(k, f)" && statistics(1).prefix(2) == ["n 20", "mean 2.2"],
            "\(texts), \(statistics(1))")
        click(.histogram, under: 1)
        check(
            "also in a histogram",
            texts[safe: 2] == "histogram(k, f, 1)" && counts(2) == [4, 9, 6, 1],
            "\(texts), \(counts(2))")
    }

    // MARK: Lists

    func lists() {
        open(["", ""])
        showFarAway()
        model.requestFocus(id(0), caret: .end)
        settle()
        keys("L=[3,5,8")
        check(
            "a list has its ] before it is typed",
            text(0) == "L=[3,5,8]" && line(0)?.kind == .list, "\(texts)")
        keys("]⏎")
        check(
            "and ] goes behind it", text(0) == "L=[3,5,8]" && cursorLine == id(1), "\(texts)")
        keys("{1,2,4}", wait: 1)
        check(
            "{ } is a list too", text(1) == "[1,2,4]" && line(1)?.kind == .list, "\(texts)")
        keys("*L")
        check("lists are multiplied number by number", rows(1) == ["[3, 10, 32]"], "\(rows(1))")
        keys("⏎[1..30]⏎")
        check(
            "[1..30] is a list from 1 to 30, and a gray row says how long it is",
            text(2) == "[1...30]" && line(2)?.note?.message == "30 numbers"
                && rows(2).first?.hasSuffix("…, 30]") == true, "\(texts), \(rows(2))")
        clickMean(0)
        check(
            "x̄ at the end of a list adds its statistics",
            texts[safe: 1] == "stats(L)" && cursorLine == id(1)
                && model.undoName == "Add Statistics" && statistics(1).first == "n 3",
            "\(texts), \(statistics(1))")
        clickMean(3)
        check(
            "also of one without a name", text(4) == "stats([1...30])", "\(texts)")
        model.requestFocus(id(0), caret: .end)
        settle()
        check("the menu is about the list with the cursor", model.statisticsSource == id(0))
        model.requestFocus(id(1), caret: .end)
        settle()
        check("and not about another line", model.statisticsSource == nil)

        // Below a table with v(t)
        openTable(SelfTestRun.trolley, ["v = u + a t", "v'(t)"])
        settle(0.8)
        check(
            "v'(t) is a list, one number for each t, and the row below offers its curve",
            line(2)?.kind == .list && line(2)?.note?.message == "6 numbers, one for each t"
                && line(2)?.note?.button == "Draw a Curve", "\(line(2)?.note?.message ?? "")")
        model.writeNote(id(2))
        settle()
        check(
            "Draw a Curve writes v'(x)", texts[safe: 2] == "v'(x)" && line(2)?.hasCurve == true,
            "\(texts)")
        chosenCells()
        oneColumn()
    }

    /// The count, the sum and the mean of several cells.
    private func chosenCells() {
        openTable(SelfTestRun.trolley)
        let summary = { () -> [String] in
            guard let cells = self.model.chosenCells, let table = self.model.table(self.id(0))
            else { return [] }
            return self.model.sheet.summary(table.place, columns: cells.columns, rows: cells.rows)
                .map { "\($0.label) \($0.text)" }
        }
        click(0, 1, 0)
        let one = top(1)
        keys("⇧↓⇧↓")
        check(
            "several cells have a count, a sum and a mean",
            chosen == "1, 0 to 1, 2" && summary() == ["count 3", "sum 9", "mean 3"],
            "\(chosen), \(summary())")
        check("the lines below do not jump then", abs(top(1) - one) < 40, "\(one), \(top(1))")
        keys("⇧←")
        check(
            "also of two columns",
            chosen == "1, 0 to 0, 2" && summary() == ["count 6", "sum 12", "mean 2"],
            "\(chosen), \(summary())")
        click(0, 0, 6)
        keys("⇧→")
        check("empty cells have none", summary().isEmpty, "\(summary())")
    }

    /// One column of numbers, pasted into a cell
    private func oneColumn() {
        open([""])
        paste("4\n5")
        check("two numbers stay lines", texts == ["4", "5", ""], "\(texts)")
        open([""])
        model.addTable()
        settle()
        let empty = headings(0)
        click(0, 1, 0)
        paste("mass (g)\n4.1\n4.3\n3.9")
        check(
            "a column goes into the chosen one with its heading, and the other one stays",
            headings(0) == [empty[0], "mass (g)"]
                && shown(0, 1).prefix(3) == ["4.1", "4.3", "3.9"],
            "\(headings(0)), \(cells(0))")
        click(0, 0, 0)
        paste("7\n8\n9")
        check(
            "numbers without a heading do not change it",
            headings(0) == [empty[0], "mass (g)"] && shown(0, 0).prefix(3) == ["7", "8", "9"],
            "\(headings(0)), \(cells(0))")
    }
}
