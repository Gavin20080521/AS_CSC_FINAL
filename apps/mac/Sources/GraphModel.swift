// What the graph draws, and which part of the plane it shows: the colors of the lines and columns,
// which of them are hidden, the standard view, and Zoom to Fit.
import AppKit
import Foundation

/// Something that the graph draws and that can be hidden: a line, or the values of a column.
struct Drawing: Equatable {
    var id: Int  // of the line or the table
    var column: Int?
}

/// The dot at the top of a column whose values the graph can show: a ring while it does not.
struct ColumnDot: Equatable {
    var color: Int
    var shown: Bool
}

extension SheetModel {
    // MARK: Colors

    /// What has a color of its own, the oldest first: each curve, each equation for x, each line
    /// with points, each integral, each random variable, each picture of a list and each column of
    /// numbers.
    private static func colorOwners(_ entries: [Entry], _ sheet: Sheet, _ places: [Int: Int])
        -> [(i: Int, column: Int?)]
    {
        var owners: [(i: Int, column: Int?)] = []
        let variables = variableOwners(entries, sheet.lines)
        for i in entries.indices.sorted(by: { entries[$0].id < entries[$1].id }) {
            guard let table = entries[i].table else {
                if sheet.lines[i].hasColor && variables[i, default: i] == i {
                    owners.append((i, nil))
                }
                continue
            }
            let info = places[entries[i].id].flatMap { sheet.tables[safe: $0] }
            for c in table.columns.indices.dropFirst() {
                // The values of a curve have the color of that curve.
                guard let column = info?.columns[safe: c], column.kind != .words,
                    column.curve == nil
                else { continue }
                owners.append((i, c))
            }
        }
        return owners
    }

    private static func color(_ owner: (i: Int, column: Int?), _ entries: [Entry]) -> Int? {
        guard let column = owner.column else { return entries[owner.i].color }
        return entries[owner.i].table?.columns[column].color
    }

    /// The color that a new curve will get.
    var nextColor: Int {
        var used = [Int](repeating: 0, count: Theme.curveCount)
        for owner in SheetModel.colorOwners(entries, sheet, tablePlaces) {
            if let color = SheetModel.color(owner, entries) { used[color] += 1 }
        }
        return used.indices.min { used[$0] < used[$1] } ?? 0
    }

    /// Everything gets a color of its own while there are enough. Older ones keep theirs first, so
    /// a new curve never takes the color of one that is already on the screen.
    static func assignColors(_ entries: inout [Entry], _ sheet: Sheet, _ places: [Int: Int]) {
        var used = [Int](repeating: 0, count: Theme.curveCount)
        var others: [(i: Int, column: Int?)] = []
        for owner in colorOwners(entries, sheet, places) {
            if let color = color(owner, entries), used[color] == 0 {
                used[color] += 1
            } else {
                others.append(owner)
            }
        }
        for owner in others {
            let color = used.indices.min { used[$0] < used[$1] } ?? 0  // the first least used
            if let column = owner.column {
                entries[owner.i].table?.columns[column].color = color
            } else {
                entries[owner.i].color = color
            }
            used[color] += 1
        }
        // A P( ) has the color of the random variable that it is about.
        for (i, x) in variableOwners(entries, sheet.lines)
        where entries[i].color != entries[x].color {
            entries[i].color = entries[x].color
        }
    }

    /// The dots at the top of the columns: none for the first one, which is the horizontal axis,
    /// and none where the graph has nothing to show.
    func columnDots(_ table: TableState) -> [ColumnDot?] {
        table.info.columns.enumerated().map { c, info in
            guard c > 0, info.kind != .words, info.problem.isEmpty,
                let column = table.typed.columns[safe: c],
                let color = info.curve.flatMap({ entries[safe: $0]?.color }) ?? column.color
            else { return nil }
            return ColumnDot(color: color, shown: column.shown ?? info.plotted)
        }
    }

    // MARK: The view

    func zoom(by factor: Double) {
        let middle = CGPoint(x: graphSize.width / 2, y: graphSize.height / 2)
        viewport.plane.zoom(by: factor, at: middle, in: graphSize)
    }

    func standardView() {
        guard hasGraph else { return }
        viewport.places = placesInView
        viewport.data = viewport.places == nil ? dataInView : nil
        viewport.showStandard(standardPlane)
    }

    /// The numbers of the tables that fill the standard view, or nil if that is the usual one. What
    /// was there first decides: the usual view stays if it shows new numbers well, and a new curve
    /// does not take the graph away from the numbers.
    private var dataInView: Extent? {
        let points = dots.points(of: self).filter { $0.source.column != nil }
        guard let data = Extent(points) else {
            // Nothing moves when the last points are hidden, to see a curve without them.
            let hides = entries.contains { entry in
                guard let table = table(entry.id) else { return false }
                return zip(columnDots(table), table.info.columns).contains {
                    $0?.shown == false && $1.plotted
                }
            }
            return hides ? viewport.data : nil
        }
        let hasCurves = lines.contains { $0.isDrawn && !$0.hasPoints }
        let isWell =
            data.isPoint
            || (viewport.data == nil && hasCurves && usualPlane.isFilled(by: data, in: graphSize))
        return isWell && usualPlane.shows(data, in: graphSize) ? nil : data
    }

    /// What the graph shows until it is moved.
    private var standardPlane: Plane {
        if let places = viewport.places { return plane(showing: places, from: Plane()) }
        // A point such as (20, 30) is there too; (a, f(a)) goes with its slider where one wants.
        let typed = Extent(
            dots.points(of: self).filter {
                $0.source.column == nil && lines[safe: $0.line]?.constant == true
            })
        guard let data = viewport.data else {
            return typed.map { usualPlane.zoomedOut(to: $0, evenly: !xInDegrees, in: graphSize) }
                ?? usualPlane
        }
        var plane = usualPlane
        plane.fit(x: Extent.neat(data.x), y: Extent.neat(data.y), in: graphSize)
        if let typed, !plane.shows(typed, in: graphSize) {
            let all = data.with(typed)
            plane.fit(x: Extent.neat(all.x), y: Extent.neat(all.y), in: graphSize)
        }
        return plane
    }

    /// The view for a sheet without numbers. Where x is an angle in degrees, sin(x) would look like
    /// a straight line from −5 to 5, so there x goes from −360 to 360, with room for these numbers.
    private var usualPlane: Plane {
        var plane = Plane()
        if xInDegrees { plane.scaleX = max(Double(graphSize.width) - 48, 48) / 720 }
        return plane
    }

    /// Shows all points, random variables, histograms and box plots, and the curves from top to
    /// bottom. x stays as it is if it shows the points well already.
    func zoomToFit() {
        var plane = viewport.plane
        var points = Extent(dots.points(of: self))
        if let places = placesExtent { points = points?.with(places) ?? places }
        if let points {
            let xs = plane.xRange(in: graphSize)
            let isSeen = xs.contains(points.x.lowerBound) && xs.contains(points.x.upperBound)
            let width = (points.x.upperBound - points.x.lowerBound) * plane.scaleX
            if !isSeen || (width > 0 && width < graphSize.width / 4) {
                plane.fit(x: Extent.neat(points.x), in: graphSize)
            }
        }
        let xs = plane.xRange(in: graphSize)
        var low = points?.y.lowerBound ?? .infinity
        var high = points?.y.upperBound ?? -.infinity
        for (i, line) in lines.enumerated() where line.hasCurve && !entries[i].hidden {
            guard let range = sheet.goodRange(i, from: xs.lowerBound, to: xs.upperBound) else {
                continue
            }
            low = min(low, range.lowerBound)
            high = max(high, range.upperBound)
        }
        guard low.isFinite && high.isFinite else {
            NSSound.beep()
            return
        }
        if points != nil {
            plane.fit(y: Extent.neat(low...high), in: graphSize, below: boxRoom)
        } else {
            if high - low < 1e-9 * max(1, abs(low)) {  // a flat line
                low -= 1
                high += 1
            }
            let margin = (high - low) * 0.08
            plane.fitY((low - margin)...(high + margin), in: graphSize)
        }
        viewport.plane = plane
    }

    /// The line whose curve is chosen, if the graph draws it: it marks its points then.
    var chosenCurve: Int? {
        guard let id = selectedID, let i = index(of: id), i < lines.count, lines[i].hasFunction,
            !entries[i].hidden
        else { return nil }
        return id
    }

    // MARK: Hiding

    /// What Hide on Graph in the menu works on: in a table the chosen column; otherwise as
    /// `curveSource`, but also an equation, points or an integral.
    var drawnSource: Drawing? {
        guard let cells = chosenCells else {
            return source(where: \.isDrawn).map { Drawing(id: $0) }
        }
        let drawing = Drawing(id: cells.table, column: cells.column)
        return dot(of: drawing) == nil ? nil : drawing
    }

    private func dot(of drawing: Drawing) -> ColumnDot? {
        guard let column = drawing.column, let table = table(drawing.id) else { return nil }
        return columnDots(table)[safe: column] ?? nil
    }

    func isHidden(_ drawing: Drawing?) -> Bool {
        guard let drawing, let i = index(of: drawing.id) else { return false }
        return drawing.column == nil ? entries[i].hidden : dot(of: drawing)?.shown == false
    }

    /// A click on the dot of a line: the graph draws it no more, or again.
    func toggleHidden(_ id: Int) { toggleHidden(Drawing(id: id)) }

    func toggleHidden(_ drawing: Drawing) {
        guard let i = index(of: drawing.id) else { return }
        if let column = drawing.column {
            guard let dot = dot(of: drawing) else { return }
            remember(dot.shown ? "Hide on Graph" : "Show on Graph")
            show(column, ofTable: i, !dot.shown)
        } else {
            remember(entries[i].hidden ? "Show on Graph" : "Hide on Graph")
            entries[i].hidden.toggle()
            if lines[safe: i]?.probability != nil && !entries[i].hidden { shadeOnly(i) }
        }
        changed()
    }

    func show(_ column: Int, ofTable i: Int, _ shown: Bool) {
        let info = table(entries[i].id)?.info.columns[safe: column]
        entries[i].table?.columns[column].shown = shown == info?.plotted ? nil : shown
    }

    /// The graph draws nothing but this.
    func hideOthers(than drawing: Drawing) {
        guard index(of: drawing.id) != nil else { return }
        remember("Hide All Others")
        for i in entries.indices {
            let isIt = entries[i].id == drawing.id
            if let table = table(entries[i].id) {
                for (c, dot) in columnDots(table).enumerated() where dot != nil {
                    show(c, ofTable: i, isIt && c == drawing.column)
                }
            } else {
                entries[i].hidden = !isIt && lines[safe: i]?.isDrawn == true
            }
        }
        changed()
    }

    func showAll() {
        // Of several P( ), one is shaded, and the others are not hidden.
        let shaded = shadedLine
        let stays = { [lines] (i: Int) in shaded != nil && lines[safe: i]?.probability != nil }
        let hides = { [entries] (i: Int) in
            (entries[i].hidden && !stays(i))
                || entries[i].table?.columns.contains { $0.shown == false } == true
        }
        guard entries.indices.contains(where: hides) else { return }
        remember("Show All on Graph")
        for i in entries.indices {
            if !stays(i) { entries[i].hidden = false }
            for c in entries[i].table?.columns.indices ?? 0..<0
            where entries[i].table?.columns[c].shown == false {
                entries[i].table?.columns[c].shown = nil
            }
        }
        changed()
    }

    // MARK: Dots

    /// Lines go from each point of the column to the next one.
    func isConnected(_ drawing: Drawing?) -> Bool {
        guard let drawing, let column = drawing.column, let i = index(of: drawing.id) else {
            return false
        }
        return entries[i].table?.columns[safe: column]?.connected ?? false
    }

    func connectPoints(_ drawing: Drawing) {
        guard let column = drawing.column, let i = index(of: drawing.id), dot(of: drawing) != nil
        else { return }
        let connects = !isConnected(drawing)
        remember(connects ? "Connect Points" : "Disconnect Points")
        entries[i].table?.columns[column].connected = connects
        if connects { show(column, ofTable: i, true) }
        changed()
    }

    /// A click on a dot: its cell in the table is chosen, or its line.
    func chooseDot(_ source: Drawing, row: Int) {
        guard let column = source.column, let table = table(source.id) else {
            return select(source.id)
        }
        if row >= table.shownRows { showAllRows(source.id, true) }
        requestFocus(source.id, caret: .cells(ChosenCells(source.id, column, row)))
    }
}

extension Plane {
    /// Shows these parts of the axes with room around them: the numbers along the axes are there,
    /// the name of the sheet and the other buttons. `below`: the least room under the x axis, for
    /// box plots.
    mutating func fit(
        x: ClosedRange<Double>? = nil, y: ClosedRange<Double>? = nil, in size: CGSize,
        below: CGFloat = 0
    ) {
        let (left, right) = (min(56, size.width * 0.2), min(30, size.width * 0.1))
        let (top, bottom) = (min(50, size.height * 0.2), min(84, size.height * 0.2))
        if let x, x.lowerBound < x.upperBound, size.width > 0 {
            scaleX = (size.width - left - right) / (x.upperBound - x.lowerBound)
            centerX = x.lowerBound + (size.width / 2 - left) / scaleX
        }
        if let y, y.lowerBound < y.upperBound, size.height > 0 {
            scaleY = (size.height - top - bottom) / (y.upperBound - y.lowerBound)
            centerY = y.lowerBound + (size.height / 2 - bottom) / scaleY
            if size.height / 2 - centerY * scaleY < below, y.upperBound > 0 {
                scaleY = (size.height - top - below) / y.upperBound
                centerY = (size.height / 2 - below) / scaleY
            }
        }
        clamp()
    }

    /// Whether all of it can be seen, and not only just.
    func shows(_ extent: Extent, in size: CGSize) -> Bool {
        let low = point(extent.x.lowerBound, extent.y.lowerBound, in: size)
        let high = point(extent.x.upperBound, extent.y.upperBound, in: size)
        let seen = CGRect(origin: .zero, size: size).insetBy(dx: 12, dy: 12)
        return seen.contains(low) && seen.contains(high)
    }

    /// Whether these points are more than a small heap somewhere.
    func isFilled(by extent: Extent, in size: CGSize) -> Bool {
        (extent.x.upperBound - extent.x.lowerBound) * scaleX >= size.width / 4
            || (extent.y.upperBound - extent.y.lowerBound) * scaleY >= size.height / 4
    }

    /// The same view from as far as it takes to see these points. `evenly`: for x and y the same,
    /// unless one of them has far larger numbers.
    func zoomedOut(to extent: Extent, evenly: Bool, in size: CGSize) -> Plane {
        guard !shows(extent, in: size) else { return self }
        let farthest = { (range: ClosedRange<Double>) in
            max(abs(range.lowerBound), abs(range.upperBound))
        }
        let x = max(1, farthest(extent.x) * scaleX / max(1, size.width / 2 - 40))
        let y = max(1, farthest(extent.y) * scaleY / max(1, size.height / 2 - 40))
        let together = evenly && max(x, y) <= 20
        var plane = self
        plane.scaleX /= together ? max(x, y) : x
        plane.scaleY /= together ? max(x, y) : y
        return plane.clamped()
    }
}
