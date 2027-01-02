// Where the graph shows random variables, histograms and box plots (docs/07-mac-app.md, section 3,
// step 23), as an extension of SheetModel. Unlike a curve, each of them is at one place only: the
// standard view goes there, or else the button "Find on Graph" under its line does.
import AppKit

/// A line with something that has its place on the graph.
private struct Placed {
    var i: Int
    var view: Extent  // the part of the plane that shows it, y from 0
    var box: Int?  // it is a box plot: which one from above. Then only the x of `view` count.
}

extension SheetModel {
    /// The box plots that the graph draws, from above: their lines.
    var shownBoxes: [Int] {
        lines.indices.filter { lines[$0].boxPlot != nil && entries[safe: $0]?.hidden == false }
    }

    /// All that is on the graph: X ~ N(100, 15), or a P( ) if that one is hidden or not there; the
    /// histograms and the box plots.
    private var placed: [Placed] {
        let boxes = shownBoxes
        return lines.indices.compactMap { i in
            if let variable = drawnVariable(i) {
                return Placed(i: i, view: variable.distribution.view)
            }
            guard entries[safe: i]?.hidden == false else { return nil }
            if let histogram = lines[i].histogram { return Placed(i: i, view: histogram.view) }
            if let box = lines[i].boxPlot {
                let view = Extent(x: box.range, y: 0...0)
                return Placed(i: i, view: view, box: boxes.firstIndex(of: i))
            }
            guard let probability = lines[i].probability, let x = probability.line,
                entries[safe: x]?.hidden == true
            else { return nil }
            return Placed(i: i, view: probability.distribution.view)
        }
    }

    /// Line `i` has something of this kind, also if it is hidden.
    private func isPlaced(_ i: Int) -> Bool {
        isRandom(i) || lines[safe: i]?.histogram != nil || lines[safe: i]?.boxPlot != nil
    }

    /// The part of the plane that shows all of it.
    var placesExtent: Extent? { placed.map(\.view).reduce(nil) { $0?.with($1) ?? $1 } }

    /// The same, if the standard view shows just this. What was there first decides: these do not
    /// take the graph away from another curve or from the numbers of a table, unless they are a
    /// picture of those numbers; and a curve such as y = P(X < x) does not take it away from them.
    var placesInView: Extent? {
        let all = placed
        guard let first = all.map({ entries[$0.i].id }).min() else {
            // Nothing moves while X ~ N(100, is typed, or when X is hidden, to see the rest. After
            // Undo, the line that was typed in can be gone.
            let typed = editor.flatMap { index(of: $0.id) }.map { entries[$0].text } ?? ""
            let isTyped = ["~", "histogram", "boxplot"].contains { typed.contains($0) }
            return isTyped || lines.indices.contains(where: isPlaced) ? viewport.places : nil
        }
        if viewport.places == nil {
            let own = Set(
                all.compactMap { lines[$0.i].histogram?.table ?? lines[$0.i].boxPlot?.table })
            let tables = Set(own.compactMap { sheet.tables[safe: $0]?.line }.map { entries[$0].id })
            let curves = lines.indices.filter { i in
                lines[i].drawsMore && !entries[i].hidden
                    && lines[i].fit.map { own.contains($0.table) } != true
            }
            let points = dots.points(of: self).map(\.source.id).filter { !tables.contains($0) }
            if (curves.map { entries[$0].id } + points).contains(where: { $0 < first }) {
                return nil
            }
        }
        guard let together = placesExtent else { return nil }
        // Box plots are there to be compared, and they can be narrow.
        let isWell = { (one: Placed) in
            one.box != nil
                ? one.view.width >= together.width / 15
                : one.view.width >= together.width / 5 && one.view.height >= together.height / 5
        }
        if all.allSatisfy(isWell) { return together }
        // They are far from each other, or one is much higher than the others: the last one chosen
        return all.last { entries[$0.i].id == lastPlaced }?.view ?? all.last?.view
    }

    /// The graph with this from side to side, above the numbers along the x axis and the box plots.
    /// If only those are to be seen, up and down stay as they are in `plane`, if that shows them.
    func plane(showing view: Extent, from plane: Plane) -> Plane {
        var plane = plane
        let room = boxRoom
        if view.height > 0 {
            plane.fit(x: view.x, y: 0...view.y.upperBound * 1.1, in: graphSize, below: room)
            return plane
        }
        plane.fit(x: view.x, in: graphSize)
        let axis = plane.point(0, 0, in: graphSize).y
        let lowest = graphSize.height - room
        if axis < 0 || axis > lowest {
            plane.centerY =
                (min(graphSize.height / 2, lowest) - graphSize.height / 2) / plane.scaleY
        }
        return plane.clamped()
    }

    /// The room that the box plots need below the x axis.
    var boxRoom: CGFloat {
        let count = shownBoxes.count
        return BoxRows(count, in: graphSize).room(count)
    }

    /// Another line is chosen. A P( ) is shaded then, and the graph goes to its random variable
    /// unless the user moved it. None of this is a step to undo.
    func placedLineChosen() {
        guard hasGraph else { return }
        guard let i = selectedID.flatMap(index), let line = lines[safe: i], isPlaced(i) else {
            return
        }
        lastPlaced = entries[line.probability?.line ?? i].id
        if line.probability != nil && entries[i].hidden {
            shadeOnly(i)
            drawAgain()
        }
        if !viewport.moved && !dragging { standardView() }
        findLost()
    }

    /// Which lines have something that cannot be seen well where the graph is now: too flat, too
    /// narrow, or somewhere else.
    func findLost() {
        guard hasGraph else { return }
        let ids = placed.filter { !isSeen($0) }.map { entries[$0.i].id }
        if lost != Set(ids) { lost = Set(ids) }
    }

    private func isSeen(_ one: Placed) -> Bool {
        let plane = viewport.plane
        guard let box = one.box else { return plane.showsWell(one.view, in: graphSize) }
        let rows = BoxRows(shownBoxes.count, in: graphSize)
        let y = plane.point(0, 0, in: graphSize).y + rows.middle(box)
        // Below are the zoom buttons.
        return plane.showsWell(one.view.x, in: graphSize) && y >= rows.half
            && y + rows.half <= graphSize.height - 40
    }

    /// The button "Find on Graph" of such a line.
    func findOnGraph(_ id: Int) {
        guard let found = placed.first(where: { entries[$0.i].id == id }) else {
            return NSSound.beep()
        }
        viewport.plane = plane(showing: found.view, from: viewport.plane)
    }
}

extension Extent {
    var width: Double { x.upperBound - x.lowerBound }
    var height: Double { y.upperBound - y.lowerBound }
}

extension Plane {
    /// Whether enough of this can be seen: not just a flat line on the x axis.
    func showsWell(_ view: Extent, in size: CGSize) -> Bool {
        let top = point(0, view.y.upperBound, in: size).y
        let height = min(point(0, view.y.lowerBound, in: size).y, size.height) - max(top, 0)
        return showsWell(view.x, in: size) && height >= min(40, size.height / 3)
    }

    fileprivate func showsWell(_ xs: ClosedRange<Double>, in size: CGSize) -> Bool {
        let left = point(xs.lowerBound, 0, in: size).x
        let width = min(point(xs.upperBound, 0, in: size).x, size.width) - max(left, 0)
        return width >= min(60, size.width / 3)
    }
}
