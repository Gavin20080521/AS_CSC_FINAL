// The graph on the right of the window: grid, axes, the curves of the sheet, their names, their
// zeros, maxima, minima and crossings, the numbers of tables and points such as (2, 3) as dots, the
// solutions of equations as dashed vertical lines, the shaded areas of integrals, the bars and
// probabilities of random variables, histograms and box plots, the value and slope under the
// pointer, the names of the axes, the buttons that copy and zoom it, and the name of the sheet.
// Dragging and two fingers move it; pinching and the mouse wheel zoom at the pointer. Dragging on a
// curve moves a point along it; dragging an edge of a shaded area moves that end of the integral.
// A click on the name of an axis changes it.
import AppKit
import SwiftUI

struct GraphView: View {
    let sheets: Sheets  // only for the name of the sheet
    @ObservedObject var model: SheetModel
    @ObservedObject var viewport: Viewport
    @ObservedObject var points: PointCache  // a click that fixes a label draws the graph again
    let theme: Theme
    // Kept, but not watched here: a move of the pointer draws only the hover layer.
    @LocalState private var hover = Hover()

    var body: some View {
        GeometryReader { geometry in
            let size = geometry.size
            ZStack(alignment: .topLeading) {
                Canvas { context, size in
                    GraphPainter(model: model, plane: viewport.shown, theme: theme, size: size)
                        .paint(context)
                }
                HoverLayer(
                    model: model, viewport: viewport, points: points, hover: hover, theme: theme)
                GraphEvents(model: model, hover: hover)
                if let axis = model.namedAxis {
                    let painter = GraphPainter(
                        model: model, plane: viewport.shown, theme: theme, size: size)
                    ForEach(painter.axisLabels.filter { $0.axis == axis }) {
                        AxisNameField(model: model, label: $0, theme: theme)
                    }
                }
                SheetButton(sheets: sheets, title: model.title, size: size, theme: theme)
            }
            .onAppear { model.graphSize = size }
            .onChange(of: size) { _, new in model.graphSize = new }
        }
        .background(theme.paper)
        .overlay(alignment: .bottomTrailing) {
            GraphButtons(model: model, copied: model.copiedID == SheetModel.graphID, theme: theme)
                .padding(14)
        }
        .accessibilityElement(children: .contain)
        .accessibilityLabel("Graph")
    }
}

/// Above the button that copied the graph, for a second.
private struct CopiedNote: View {
    let theme: Theme

    var body: some View {
        Text("Copied").font(.system(size: 12, weight: .medium)).foregroundStyle(theme.ink)
            .padding(.horizontal, 10).frame(height: 26)
            .background {
                let shape = RoundedRectangle(cornerRadius: 8)
                shape.fill(theme.sheet)
                shape.stroke(theme.majorGrid)
            }
    }
}

/// What is worked out to draw the graph: the curves, and where everything goes.
@MainActor
struct GraphParts {
    var curves = CurveCache()
    var names = NamePlaces()
    var dots = DotCache()
    var shades = ShadeCache()
    var bars = BarCache()
    var boxes = BoxCache()
    var axes = AxisCache()
}

/// Draws the graph on the screen, or for a page if the theme is for paper: then only what belongs
/// to the sheet, and nothing that is chosen, can be dragged or is not written yet.
@MainActor
struct GraphPainter {
    let model: SheetModel
    let plane: Plane
    let theme: Theme
    let size: CGSize

    /// How many times the graph was drawn on the screen: the self-test checks that it is drawn when
    /// it changes, and only then.
    static var paintCount = 0

    /// What is worked out for the screen is kept until it changes. A page has its own.
    private var parts: GraphParts { theme.printed ? GraphParts() : model.parts }
    private var place: AxisPlace {
        AxisPlace(
            plane: plane, size: size, degrees: model.xInDegrees, printed: theme.printed,
            title: theme.printed ? "" : model.title)
    }
    private var chosenID: Int? { theme.printed ? nil : model.selectedID }

    /// All that the graph shows, apart from the axes.
    private struct Contents {
        var bars: [Bars]
        var boxes: [BoxPicture]
        var shades: [Shade]
        var solutions: [SolutionLine]
        var curves: [CurveCache.Curve]
        var series: [DotCache.Series]
        var marks: [PointCache.Mark]
    }

    private func contents(_ parts: GraphParts) -> Contents {
        // A page marks the same points as the screen.
        let (seen, room) = theme.printed ? (model.viewport.plane, model.graphSize) : (plane, size)
        return Contents(
            bars: parts.bars.bars(of: model, plane: plane, size: size),
            boxes: parts.boxes.boxes(of: model, plane: plane, size: size),
            shades: parts.shades.drawn(of: model, plane: plane, size: size),
            solutions: SolutionLine.lines(of: model, plane: plane, size: size),
            curves: theme.printed
                ? CurveCache.fine(of: model, plane: plane, size: size)
                : parts.curves.curves(of: model, plane: plane, size: size),
            series: parts.dots.series(of: model, plane: plane, size: size),
            marks: model.points.marks(of: model, plane: seen, size: room).filter {
                visible(plane.point($0.x, $0.y, in: size))
            })
    }

    /// Nothing but the axes is seen.
    var isBlank: Bool {
        let all = contents(parts)
        let seen = CGRect(origin: .zero, size: size)
        return all.bars.isEmpty && all.boxes.isEmpty && all.shades.isEmpty && all.solutions.isEmpty
            && all.marks.isEmpty && !all.curves.contains { $0.meets(seen) }
            && !all.series.contains { $0.dots.contains { seen.contains($0.at) } }
    }

    /// The names of the axes, where no curve goes through them if there is such a place.
    private func axisLabels(_ parts: GraphParts, _ contents: Contents) -> [AxisLabel] {
        parts.axes.labels(of: model, place) { frame in
            func isIn(_ q: CGPoint, _ radius: CGFloat) -> Bool {
                frame.insetBy(dx: -radius, dy: -radius).contains(q)
            }
            return !contents.curves.contains { $0.meets(frame.insetBy(dx: -2, dy: -2)) }
                && !contents.series.contains { one in
                    one.dots.contains { isIn($0.at, one.radius + 2) }
                }
                && !contents.marks.contains { isIn(plane.point($0.x, $0.y, in: size), 7) }
                && !contents.solutions.contains {
                    (frame.minX - 2...frame.maxX + 2).contains(plane.point($0.x, 0, in: size).x)
                }
                && !contents.bars.contains { $0.bars.contains { $0.frame.intersects(frame) } }
                && !contents.boxes.contains { $0.frame.intersects(frame) }
                && !contents.shades.contains { shade in
                    shade.edges.contains { edge in
                        CGRect(
                            x: edge.x, y: edge.top, width: 0, height: edge.bottom - edge.top
                        ).union(edge.handle).insetBy(dx: -2, dy: -2).intersects(frame)
                    }
                }
        }
    }

    /// The name of an axis under the pointer, or the place for one.
    func axisLabel(at p: CGPoint) -> AxisLabel? {
        let parts = parts
        return axisLabels(parts, contents(parts)).first {
            $0.frame.insetBy(dx: -4, dy: -4).contains(p)
        }
    }

    var axisLabels: [AxisLabel] {
        let parts = parts
        return axisLabels(parts, contents(parts))
    }

    func paint(_ g: GraphicsContext) {
        if !theme.printed { GraphPainter.paintCount += 1 }
        let parts = parts
        let contents = contents(parts)
        let (bars, boxes, curves) = (contents.bars, contents.boxes, contents.curves)
        let (series, marks) = (contents.series, contents.marks)
        let labels = axisLabels(parts, contents)
        grid(g)
        for one in bars.sorted(by: { isBefore($0.id, $1.id) }) {
            GraphPainter.draw(one, chosen: one.id == chosenID, g, theme)
        }
        // Those of the distribution under the pointer in the list
        if !theme.printed, let one = model.distributions?.bars(plane: plane, size: size) {
            GraphPainter.draw(one, chosen: false, g, theme)
        }
        numbers(parts.axes.numbers(place), labels, g)
        for box in boxes {
            GraphPainter.draw(box, chosen: box.id == chosenID, g, theme)
            name(box, g)
        }
        for shade in contents.shades {
            GraphPainter.fill(shade, chosen: shade.id == chosenID, g, theme)
        }
        for line in contents.solutions {
            GraphPainter.stroke(
                line, plane: plane, size: size, wide: line.id == chosenID, g, theme)
        }
        for curve in curves.sorted(by: { isBefore($0.id, $1.id) }) {
            // The curve of a Z without a line stays thin when its P( ) is chosen: only what is
            // shaded has a thicker one.
            let isOfPart = model.lines[safe: curve.line]?.probability != nil
            GraphPainter.draw(curve, chosen: curve.id == chosenID && !isOfPart, g, theme)
        }
        // That of a formula which could be taken for a table, or of a distribution
        let preview = theme.printed ? nil : model.formulas?.preview(plane: plane, size: size)
        let other = theme.printed ? nil : model.distributions?.curve(plane: plane, size: size)
        for curve in [preview, other] {
            if let curve { GraphPainter.draw(curve, chosen: true, g, theme) }
        }
        for one in series { GraphPainter.connect(one, g, theme) }
        for one in series where !one.hasRings {
            GraphPainter.draw(one, big: isChosen(one), g, theme)
        }
        let chosen = contents.shades.first { $0.id == chosenID }
        // The handles of the chosen integral are on top of the curves, with the values of its ends.
        let values = chosen.map { ends(of: $0, g) } ?? []
        for edge in chosen?.edges ?? [] {
            GraphPainter.stroke(edge, color: theme.curve(chosen?.color ?? 0), .chosen, g, theme)
        }
        for (mark, small) in beads(marks, curves: curves.count) {
            GraphPainter.bead(
                mark, at: plane.point(mark.x, mark.y, in: size), small ? .small : .normal, g, theme)
        }
        // The user's own points are on top of those that the graph marks by itself, unless there
        // are so many that they would hide them.
        for one in series where one.hasRings {
            GraphPainter.draw(one, big: isChosen(one), g, theme)
        }
        if !theme.printed {
            GraphPainter.draw(parts.dots.rings(of: model, plane: plane, size: size), g, theme)
        }
        let others = labels.filter { $0.name.formula != nil }.map(\.frame) + values.map(\.frame)
        names(
            curves, preview, series, bars, marks,
            others + boxes.map { $0.frame.insetBy(dx: -4, dy: -2) }, parts.names, g)
        for (text, frame) in values {
            g.fill(
                Path(roundedRect: frame, cornerRadius: 4), with: .color(theme.paper.opacity(0.85)))
            g.draw(text, at: CGPoint(x: frame.midX, y: frame.midY))
        }
        for mark in marks where model.points.isPinned(mark) {
            Card.draw(
                GraphPainter.label(of: mark), near: plane.point(mark.x, mark.y, in: size), g,
                size: size, theme: theme)
        }
    }

    /// What belongs to the chosen line comes last, so that it is on top.
    private func isBefore(_ one: Int, _ other: Int) -> Bool {
        one != chosenID && other == chosenID
    }

    static func draw(
        _ curve: CurveCache.Curve, chosen: Bool, _ g: GraphicsContext, _ theme: Theme
    ) {
        let color = GraphicsContext.Shading.color(theme.curve(curve.color))
        var path = Path()
        if curve.isDots {
            let radius = curve.dotRadius + (chosen ? 1 : 0)
            for piece in curve.pieces { path.addEllipse(in: square(piece[0], radius)) }
            return g.fill(path, with: color)
        }
        for piece in curve.pieces {
            if piece.count == 1 {
                path.addEllipse(in: square(piece[0], 1.5))
            } else {
                path.addLines(piece)
            }
        }
        g.stroke(
            path, with: color,
            style: StrokeStyle(lineWidth: chosen ? 3 : 2, lineCap: .round, lineJoin: .round))
    }

    /// The bars of a random variable or a histogram: those that the shaded P( ) is not about are
    /// pale.
    static func draw(_ bars: Bars, chosen: Bool, _ g: GraphicsContext, _ theme: Theme) {
        let color = theme.curve(bars.color)
        for isInPart in [false, true] {
            let these = bars.bars.filter { bars.isInPart($0) == isInPart }
            guard !these.isEmpty else { continue }
            var inside = Path()
            var outline = Path()
            if bars.areNarrow {
                var end: CGPoint?
                for frame in these.map(\.frame) {
                    inside.addRect(frame)
                    let start = CGPoint(x: frame.minX, y: frame.minY)
                    if end?.x == start.x {
                        outline.addLine(to: start)
                    } else {
                        outline.move(to: start)
                    }
                    end = CGPoint(x: frame.maxX, y: frame.minY)
                    outline.addLine(to: CGPoint(x: frame.maxX, y: frame.minY))
                }
            } else {
                for bar in these { inside.addPath(shape(bar.frame)) }
                outline = inside
            }
            var opacity = isInPart ? (theme.dark ? 0.55 : 0.5) : (theme.dark ? 0.2 : 0.14)
            // The grid behind a histogram shows how high its bars are.
            if bars.histogram != nil { opacity = theme.dark ? 0.4 : 0.32 }
            g.fill(inside, with: .color(color.opacity(opacity)))
            g.stroke(
                outline, with: .color(color.opacity(isInPart ? 1 : 0.55)),
                lineWidth: chosen ? 2 : 1.25)
        }
    }

    /// A bar, with a little of its two upper corners cut off
    static func shape(_ frame: CGRect) -> Path {
        let radius = min(4, frame.width / 4, frame.height / 2)
        return UnevenRoundedRectangle(topLeadingRadius: radius, topTrailingRadius: radius)
            .path(in: frame)
    }

    /// A line with points is chosen: then they are bigger, as its curve would be thicker. In a
    /// table, a ring shows what is chosen.
    private func isChosen(_ series: DotCache.Series) -> Bool {
        series.points.source == chosenID.map { Drawing(id: $0) }
    }

    /// The lines from point to point of a column, if they are connected.
    static func connect(_ series: DotCache.Series, _ g: GraphicsContext, _ theme: Theme) {
        guard !series.lines.isEmpty else { return }
        var path = Path()
        for line in series.lines { path.addLines(line) }
        g.stroke(
            path, with: .color(theme.curve(series.points.color)),
            style: StrokeStyle(lineWidth: 2, lineCap: .round, lineJoin: .round))
    }

    /// The dots of a column or a line. A ring of paper keeps each apart from the others and from a
    /// curve that goes through them.
    static func draw(
        _ series: DotCache.Series, big: Bool, _ g: GraphicsContext, _ theme: Theme
    ) {
        let color = theme.curve(series.points.color)
        let radius = series.radius + (big ? 1.5 : 0)
        if series.hasRings {
            for q in series.drawn { dot(at: q, radius: radius, ring: 2, color, g, theme) }
        } else {
            var path = Path()
            for q in series.drawn { path.addEllipse(in: square(q, radius)) }
            g.fill(path, with: .color(color))
        }
    }

    private static func square(_ q: CGPoint, _ radius: CGFloat) -> CGRect {
        CGRect(x: q.x - radius, y: q.y - radius, width: 2 * radius, height: 2 * radius)
    }

    static func dot(
        at q: CGPoint, radius: CGFloat, ring: CGFloat, _ color: Color, _ g: GraphicsContext,
        _ theme: Theme
    ) {
        g.fill(Path(ellipseIn: square(q, radius + ring)), with: .color(theme.paper))
        g.fill(Path(ellipseIn: square(q, radius)), with: .color(color))
    }

    /// The points of the chosen cells, in rings. First the paper for all of them, so that none
    /// covers the next one.
    static func draw(_ rings: [DotCache.Ring], _ g: GraphicsContext, _ theme: Theme) {
        for ring in rings {
            g.fill(Path(ellipseIn: square(ring.at, 11.5)), with: .color(theme.paper))
        }
        for ring in rings {
            let color = GraphicsContext.Shading.color(theme.curve(ring.color))
            g.stroke(Path(ellipseIn: square(ring.at, 9)), with: color, lineWidth: 2)
            g.fill(Path(ellipseIn: square(ring.at, 4)), with: color)
        }
    }

    private func visible(_ q: CGPoint) -> Bool {
        q.x > -8 && q.x < size.width + 8 && q.y > -8 && q.y < size.height + 8
    }

    /// The dots to draw. Where no curve is chosen, the points of all curves are marked: with more
    /// than three curves, by small dots, and by one where several would lie on each other. The
    /// pointer still finds each point, and a chosen curve has large dots.
    func beads(_ marks: [PointCache.Mark], curves: Int)
        -> [(mark: PointCache.Mark, small: Bool)]
    {
        guard model.chosenCurve == nil && curves > 3 else { return marks.map { ($0, false) } }
        var drawn: [CGPoint] = []
        var beads: [(mark: PointCache.Mark, small: Bool)] = []
        // The zeros, maxima and minima come first, then the crossings.
        for mark in marks.filter({ $0.otherID == nil }) + marks.filter({ $0.otherID != nil }) {
            let q = plane.point(mark.x, mark.y, in: size)
            let pinned = model.points.isPinned(mark)
            guard pinned || !drawn.contains(where: { hypot($0.x - q.x, $0.y - q.y) < 6 }) else {
                continue
            }
            drawn.append(q)
            beads.append((mark, !pinned))
        }
        return beads
    }

    enum BeadSize { case small, normal, big }

    /// A point that the graph marks: a dot in the color of its curve (in ink where two cross),
    /// with a ring of paper around it so that it stands out from the curve.
    static func bead(
        _ mark: PointCache.Mark, at q: CGPoint, _ bead: BeadSize, _ g: GraphicsContext,
        _ theme: Theme
    ) {
        let radius: CGFloat
        let ring: CGFloat
        switch bead {
        case .small: (radius, ring) = (2.75, 4)
        case .normal: (radius, ring) = (4.5, 6.5)
        case .big: (radius, ring) = (6, 8.5)
        }
        let crossing = bead == .small ? theme.quiet : theme.ink
        g.fill(
            Path(
                ellipseIn: CGRect(x: q.x - ring, y: q.y - ring, width: 2 * ring, height: 2 * ring)),
            with: .color(theme.paper))
        g.fill(
            Path(
                ellipseIn: CGRect(
                    x: q.x - radius, y: q.y - radius, width: 2 * radius, height: 2 * radius)),
            with: .color(mark.color.map { theme.curve($0) } ?? crossing))
    }

    /// The area of an integral, in the color of its line: lighter than the curves, so that the
    /// grid shows through it. The curve that is integrated goes along its top, and its ends are
    /// lines; an end that can be dragged has a handle (`Shade.Edge.handle`).
    static func fill(_ shade: Shade, chosen: Bool, _ g: GraphicsContext, _ theme: Theme) {
        let color = theme.curve(shade.color)
        g.fill(shade.path, with: .color(color.opacity(theme.dark ? 0.3 : 0.22)))
        for top in shade.tops {
            var path = Path()
            path.addLines(top)
            g.stroke(
                path, with: .color(color),
                style: StrokeStyle(lineWidth: chosen ? 3 : 2, lineCap: .round, lineJoin: .round))
        }
        for edge in shade.edges { stroke(edge, color: color, .plain, g, theme) }
    }

    /// The values of the ends of the chosen integral, and where they go: outside of the area, beside
    /// the handles.
    private func ends(of shade: Shade, _ g: GraphicsContext)
        -> [(text: GraphicsContext.ResolvedText, frame: CGRect)]
    {
        shade.ends(in: model).map { end in
            let text = g.resolve(
                Text(end.text).font(.system(size: 13, weight: .semibold))
                    .foregroundColor(Color(cgColor: theme.nameCG(shade.color))))
            let measured = text.measure(in: size)
            let width = measured.width + 6
            let left = end.edge.x - Shade.arrows - 3 - width
            let right = end.edge.x + Shade.arrows + 3
            let fits = end.onLeft ? left >= 4 : right + width <= size.width - 4
            let y = end.edge.draggable ? end.edge.handle.midY : (end.edge.top + end.edge.bottom) / 2
            return (
                text,
                CGRect(
                    x: end.onLeft == fits ? left : right, y: y - measured.height / 2 - 1,
                    width: width, height: measured.height + 2)
            )
        }
    }

    /// `.chosen`: of the chosen integral; `.held`: under the pointer.
    enum EdgeStyle { case plain, chosen, held }

    static func stroke(
        _ edge: Shade.Edge, color: Color, _ style: EdgeStyle, _ g: GraphicsContext, _ theme: Theme
    ) {
        let hasHandle = edge.draggable && !theme.printed
        let reach = hasHandle ? edge.reach : edge.top...edge.bottom
        var line = Path()
        line.move(to: CGPoint(x: edge.x, y: reach.lowerBound))
        line.addLine(to: CGPoint(x: edge.x, y: reach.upperBound))
        g.stroke(line, with: .color(color), lineWidth: style == .held ? 3 : 1.5)
        guard hasHandle else { return }
        let handle = Path(roundedRect: edge.handle, cornerRadius: 3.5)
        g.fill(handle, with: .color(color))
        g.stroke(handle, with: .color(theme.paper), lineWidth: 1.5)
        guard style != .plain else { return }
        // An arrow on each side says which way it goes.
        var arrows = Path()
        for side in [-1.0, 1.0] {
            let tip = CGPoint(x: edge.x + side * Shade.arrows, y: edge.handle.midY)
            arrows.move(to: CGPoint(x: tip.x - side * 4, y: tip.y - 4.5))
            arrows.addLine(to: tip)
            arrows.addLine(to: CGPoint(x: tip.x - side * 4, y: tip.y + 4.5))
        }
        let round = { (width: CGFloat) in
            StrokeStyle(lineWidth: width, lineCap: .round, lineJoin: .round)
        }
        g.stroke(arrows, with: .color(theme.paper), style: round(5))
        g.stroke(arrows, with: .color(color), style: round(2))
    }

    /// A dashed vertical line at a solution, in the color of its equation. The dashes move with
    /// the graph.
    static func stroke(
        _ line: SolutionLine, plane: Plane, size: CGSize, wide: Bool, _ g: GraphicsContext,
        _ theme: Theme
    ) {
        let origin = plane.point(line.x, 0, in: size)
        var path = Path()
        path.move(to: CGPoint(x: origin.x, y: 0))
        path.addLine(to: CGPoint(x: origin.x, y: size.height))
        g.stroke(
            path, with: .color(theme.curve(line.color)),
            style: StrokeStyle(
                lineWidth: wide ? 3 : 2, dash: [8, 6],
                dashPhase: -origin.y.truncatingRemainder(dividingBy: 14)))
    }

    static func label(of mark: PointCache.Mark) -> [Text] {
        [
            Text(mark.title).font(.system(size: 12, weight: .semibold)),
            Text(mark.coordinates).font(.system(size: 13).monospacedDigit()),
        ]
    }

    private func grid(_ g: GraphicsContext) {
        let xs = plane.xRange(in: size)
        let ys = plane.yRange(in: size)
        let (stepX, stepY) = gridSteps(place)
        // On the screen, each line has whole points for itself.
        func round(_ x: CGFloat) -> CGFloat { theme.printed ? x : x.rounded() }
        func lines(_ dx: Double, _ dy: Double, _ color: Color, _ width: CGFloat) {
            var path = Path()
            for x in multiples(of: dx, in: xs) {
                let h = round(plane.point(x, 0, in: size).x)
                path.move(to: CGPoint(x: h, y: 0))
                path.addLine(to: CGPoint(x: h, y: size.height))
            }
            for y in multiples(of: dy, in: ys) {
                let v = round(plane.point(0, y, in: size).y)
                path.move(to: CGPoint(x: 0, y: v))
                path.addLine(to: CGPoint(x: size.width, y: v))
            }
            g.stroke(path, with: .color(color), lineWidth: theme.printed ? width : 1)
        }
        lines(stepX.minor, stepY.minor, theme.minorGrid, 0.5)
        lines(stepX.major, stepY.major, theme.majorGrid, 0.75)

        let origin = plane.point(0, 0, in: size)
        var axes = Path()
        if origin.y >= 0 && origin.y <= size.height {
            axes.move(to: CGPoint(x: 0, y: round(origin.y)))
            axes.addLine(to: CGPoint(x: size.width, y: round(origin.y)))
        }
        if origin.x >= 0 && origin.x <= size.width {
            axes.move(to: CGPoint(x: round(origin.x), y: 0))
            axes.addLine(to: CGPoint(x: round(origin.x), y: size.height))
        }
        g.stroke(axes, with: .color(theme.axis), lineWidth: 1.25)
    }

    /// The numbers along the axes, and what the axes are called, with a soft background, so that
    /// they stay readable over grid lines.
    private func numbers(_ numbers: AxisNumbers, _ names: [AxisLabel], _ g: GraphicsContext) {
        func background(_ frame: CGRect) {
            g.fill(
                Path(roundedRect: frame.insetBy(dx: -2, dy: -0.5), cornerRadius: 3),
                with: .color(theme.paper.opacity(0.85)))
        }
        for number in numbers.all {
            background(number.frame)
            g.draw(
                Text(number.text).font(Font(numbers.font)).foregroundStyle(theme.tick),
                at: CGPoint(x: number.frame.midX, y: number.frame.midY))
        }
        for name in names where theme.printed || name.axis != model.namedAxis {
            guard let box = name.box(theme.inkCG) else { continue }
            background(name.frame)
            g.withCGContext { cg in
                box.draw(cg, CGPoint(x: name.frame.minX + 3, y: name.frame.minY + 1 + box.ascent))
            }
        }
    }

    /// Each curve's name beside it, in its color, near the right edge where there is room: f for
    /// f(x) = …, the whole formula for a short line such as y = x^2, and that of a fit with its
    /// numbers. And P beside P = (2, 3), X beside the curve or over the bars of X ~ N(100, 15), and
    /// v over those of histogram(v, 5). `ends`: other things that no name should cover.
    private func names(
        _ curves: [CurveCache.Curve], _ preview: CurveCache.Curve?, _ dots: [DotCache.Series],
        _ bars: [Bars], _ marks: [PointCache.Mark], _ ends: [CGRect], _ places: NamePlaces,
        _ g: GraphicsContext
    ) {
        let points = dots.filter { $0.points.source.column == nil }.compactMap { one in
            one.dots.first.map {
                CurveCache.Curve(
                    id: one.points.source.id, line: one.points.line, color: one.points.color,
                    pieces: [[$0.at]])
            }
        }
        let corners = bars.map { one in  // the upper left ones
            CurveCache.Curve(
                id: one.id, line: one.line, color: one.color,
                pieces: one.bars.map { [CGPoint(x: $0.frame.minX, y: $0.frame.minY)] })
        }
        // The chosen line has the first choice, then the points: a curve has many places.
        let all = points + corners + curves
        let curves = curves + [preview].compactMap { $0 }
        let sorted =
            [preview].compactMap { $0 } + all.filter { $0.id == chosenID }
            + all.filter { $0.id != chosenID }
        let named = sorted.compactMap { curve -> (curve: CurveCache.Curve, box: Box)? in
            let line =
                curve.id == preview?.id
                ? model.formulas?.sheet?.lines[curve.line] : model.lines[curve.line]
            guard let line, let formula = GraphPainter.name(of: line) else { return nil }
            let box = FormulaLayout.box(
                formula, size: theme.printed ? 14 : 17, color: theme.nameCG(curve.color))
            if line.fit == nil { return box.width < 160 ? (curve, box) : nil }
            // The numbers of a fit are what one looks for, so they can take more room.
            let scale = min(1, size.width * 0.6 / box.width)
            return scale > 0.7 ? (curve, box.scaled(by: scale)) : nil
        }
        // Not on the points, the numbers along the axes, the solutions or the buttons.
        let origin = plane.point(0, 0, in: size)
        let across = min(max(origin.y, 0), size.height - 20)
        let down = min(max(origin.x - 36, 0), size.width - 38)
        var others =
            [
                CGRect(x: 0, y: across, width: size.width, height: 20),
                CGRect(x: down, y: 0, width: 38, height: size.height),
            ] + place.buttons + ends
        for mark in marks {
            let q = plane.point(mark.x, mark.y, in: size)
            others.append(CGRect(x: q.x - 6, y: q.y - 6, width: 12, height: 12))
        }
        for one in dots { others += one.drawn.map { GraphPainter.square($0, one.radius + 1) } }
        for one in bars { others += one.bars.map(\.frame) }
        for curve in curves where curve.isDots {
            others += curve.pieces.map { GraphPainter.square($0[0], curve.dotRadius + 1) }
        }
        for line in SolutionLine.lines(of: model, plane: plane, size: size) {
            let h = plane.point(line.x, 0, in: size).x
            others.append(CGRect(x: h - 1, y: 0, width: 2, height: size.height))
        }
        places.place(
            named.map {
                .init(
                    curve: $0.curve,
                    size: CGSize(width: $0.box.width + 4, height: $0.box.height + 2)
                )
            }, curves: curves, others: others, plane: plane, size: size)
        for (curve, box) in named {
            guard let frame = places.frames[curve.id] else { continue }
            g.fill(
                Path(roundedRect: frame, cornerRadius: 4),
                with: .color(theme.paper.opacity(0.8)))
            g.withCGContext { cg in
                box.draw(cg, CGPoint(x: frame.minX + 2, y: frame.minY + 1 + box.ascent))
            }
        }
    }

    /// The name of a curve on the graph: f for f(x) = …, f′ for the line f'(x), y′ for y', the
    /// formula for y = x^2 and 2x + y = 5, and y = … for a line such as x^2 − 2, and for (x^2)',
    /// which is y = 2x.
    /// For a fit such as v = u + a t, v = 0.3071 + 1.937t. And P for P = (2, 3), w for w = 3 + 4i,
    /// X for X ~ N(100, 15), Z for P(Z > 1.96), if no line says what Z is, and v for
    /// histogram(v, 5). The solutions for z have none.
    static func name(of line: LineInfo) -> Formula? {
        if let label = line.fit?.label { return label }
        if line.distribution != nil { return line.formula?.parts.first }
        if let histogram = line.histogram { return histogram.label }
        if let variable = line.probability?.variable {
            return Formula(kind: .name, text: variable.name)
        }
        guard let formula = line.formula else { return nil }
        if line.hasPoints && line.name.isEmpty { return nil }
        if line.kind == .function || line.hasPoints {
            return formula.kind == .row ? formula.parts.first : nil
        }
        // f(x) or f′(x): a name, with its primes, and (x)
        if formula.kind == .row, formula.parts.count == 2, formula.parts[1].kind == .parentheses,
            formula.parts[1].parts.first?.text == "x",
            formula.parts[0].kind == .name
                || (formula.parts[0].kind == .row && formula.parts[0].parts.first?.kind == .name)
        {
            return formula.parts[0]
        }
        if formula.kind == .row, let first = formula.parts.first,
            first.kind == .name && first.text == "y"
                || formula.parts.contains(where: { $0.kind == .operatorSign && $0.text == "=" })
        {
            return formula
        }
        return Formula(
            kind: .row,
            parts: [
                Formula(kind: .name, text: "y"), Formula(kind: .operatorSign, text: "="),
                line.result ?? formula,
            ])
    }
}

/// The point of the nearest curve under the pointer, its value and its slope. While a point is
/// dragged along a curve (`traced`), the point of that curve at the pointer's x.
@MainActor
struct HoverInfo {
    var curve: CurveCache.Curve
    var x: Double
    var y: Double
    var slope: Double  // NaN where the curve has none, as |x| at 0
    var text: String  // f(1) = −2, or (1, −2) for a curve without a name, or P(X < 110) = 0.747…
    var second: String?  // f′(1) = 0, or slope 0, or P(X > 110) = 0.252…

    @MainActor
    static func find(
        _ model: SheetModel, plane: Plane, size: CGSize, at location: CGPoint, traced: Int? = nil
    ) -> HoverInfo? {
        let curves = model.curves.curves(of: model, plane: plane, size: size)
        let curve: CurveCache.Curve
        let x: Double
        var y: Double
        if let traced {
            guard let found = curves.first(where: { $0.id == traced }) else { return nil }
            curve = found
            let at = plane.x(at: location.x, in: size)
            if let random = curve.random { return info(random, curve, at: at, plane) }
            x = curve.isDots ? at.rounded() : at
            y = model.sheet.value(curve.line, at: x)
            guard y.isFinite else { return nil }
        } else {
            guard let (found, point) = CurveCache.nearest(to: location, in: curves, within: 24)
            else { return nil }
            curve = found
            let at = plane.x(at: point.x, in: size)
            if let random = curve.random { return info(random, curve, at: at, plane) }
            x = curve.isDots ? at.rounded() : at
            y = model.sheet.value(curve.line, at: x)
            if !y.isFinite { y = plane.y(at: point.y, in: size) }
        }
        let slope = model.sheet.slope(curve.line, at: x)
        let name = model.lines[safe: curve.line].flatMap {
            $0.curveName.isEmpty ? nil : $0.curveName.replacingOccurrences(of: "'", with: "′")
        }
        let xText = NumberText.coordinate(x, scale: plane.scaleX)
        let yText = NumberText.short(y)
        let text = name.map { "\($0)(\(xText)) = \(yText)" } ?? "(\(xText), \(yText))"
        var slopeText: String?
        if slope.isFinite {
            let m = NumberText.short(slope)
            slopeText = name.map { "\($0)′(\(xText)) = \(m)" } ?? "slope \(m)"
        }
        return HoverInfo(curve: curve, x: x, y: y, slope: slope, text: text, second: slopeText)
    }

    /// On the curve of a random variable: how likely it is to be below this x. The x is a neat
    /// number, so that one can point at 110 and not only at 109.93.
    private static func info(
        _ random: RandomVariable, _ curve: CurveCache.Curve, at x: Double, _ plane: Plane
    ) -> HoverInfo? {
        let x = SheetModel.neat(x, scale: plane.scaleX)
        let y = random.distribution.density(at: x)
        guard y.isFinite else { return nil }
        return HoverInfo(
            curve: curve, x: x, y: y, slope: .nan, text: random.text(.below(x)),
            second: random.text(.above(x)))
    }
}

/// A small card with lines of text beside a point of the graph, on the side where it fits.
@MainActor
enum Card {
    /// `kept`: what it should not cover. Then it is above that, or below where there is no room.
    static func draw(
        _ lines: [Text], near q: CGPoint, keeping kept: CGRect? = nil, _ g: GraphicsContext,
        size: CGSize, theme: Theme
    ) {
        let resolved = lines.map { g.resolve($0.foregroundStyle(theme.ink)) }
        let measured = resolved.map { $0.measure(in: size) }
        let width = (measured.map(\.width).max() ?? 0) + 20
        let height = measured.reduce(0) { $0 + $1.height } + 12 + CGFloat(lines.count - 1) * 2
        let x = q.x + 16 + width < size.width - 8 ? q.x + 16 : max(8, q.x - 16 - width)
        var y = min(max(q.y - height / 2, 8), size.height - height - 8)
        if let kept, CGRect(x: x, y: y, width: width, height: height).intersects(kept) {
            let above = kept.minY - 8 - height
            y = above >= 8 ? above : min(kept.maxY + 8, size.height - height - 8)
        }
        let card = Path(
            roundedRect: CGRect(x: x, y: y, width: width, height: height), cornerRadius: 8)
        g.fill(card, with: .color(theme.sheet))
        g.stroke(card, with: .color(theme.majorGrid), lineWidth: 1)
        var top = y + 6
        for (text, measure) in zip(resolved, measured) {
            g.draw(text, at: CGPoint(x: x + 10, y: top), anchor: .topLeading)
            top += measure.height + 2
        }
    }
}

struct HoverLayer: View {
    @ObservedObject var model: SheetModel
    @ObservedObject var viewport: Viewport
    @ObservedObject var points: PointCache  // a point with a fixed label has no hover card
    @ObservedObject var hover: Hover
    let theme: Theme

    var body: some View {
        Canvas { g, size in
            // An open list has the pointer, also where it lies over the graph.
            guard let location = hover.location, model.distributions == nil,
                model.formulas == nil, model.matrixSizes == nil
            else { return }
            let plane = viewport.plane
            // While an end of an integral is dragged, its card follows the pointer.
            if let id = hover.edge {
                if let shade = model.shades.shades(of: model, plane: plane, size: size).first(
                    where: { $0.id == id })
                {
                    highlight(shade, g)
                    Card.draw(card(of: shade), near: location, g, size: size, theme: theme)
                }
                return
            }
            // A marked point under the pointer says what it is, and so does a dot that is nearer.
            let mark =
                hover.traced != nil
                ? nil
                : model.points.mark(
                    near: location, of: model, plane: plane, size: size, within: 9)
            if hover.traced == nil,
                let (series, dot) = model.dots.dot(
                    at: location, before: mark, of: model, plane: plane, size: size, within: 9)
            {
                let color = theme.curve(series.points.color)
                GraphPainter.dot(at: dot.at, radius: 6, ring: 2.5, color, g, theme)
                let words = model.dots.words(of: series, dot, in: model)
                Card.draw(
                    HoverLayer.texts(words), near: dot.at, g, size: size, theme: theme)
                return
            }
            if let mark {
                let q = plane.point(mark.x, mark.y, in: size)
                GraphPainter.bead(mark, at: q, .big, g, theme)
                if !model.points.isPinned(mark) {
                    Card.draw(GraphPainter.label(of: mark), near: q, g, size: size, theme: theme)
                }
                return
            }
            // The name of an axis, or the place for one, says that it can be changed.
            let painter = GraphPainter(model: model, plane: plane, theme: theme, size: size)
            if hover.traced == nil, let label = painter.axisLabel(at: location) {
                draw(label, g, size)
                return
            }
            // An end that can be dragged says where it is.
            if hover.traced == nil,
                let (shade, edge) = model.shades.edge(
                    near: location, of: model, plane: plane, size: size, within: 6)
            {
                GraphPainter.stroke(edge, color: theme.curve(shade.color), .held, g, theme)
                Card.draw(
                    [
                        Text(shade.label(of: edge, in: model))
                            .font(.system(size: 13, weight: .semibold)),
                        Text("Drag to move this end").font(.system(size: 12)),
                    ], near: CGPoint(x: edge.x, y: location.y), g, size: size, theme: theme)
                return
            }
            let info = HoverInfo.find(
                model, plane: plane, size: size, at: location, traced: hover.traced)
            let curve = info.map {  // how far the curve under the pointer is
                let q = plane.point($0.x, $0.y, in: size)
                return hypot(q.x - location.x, q.y - location.y)
            }
            // A solution line under the pointer says where it is, unless a curve is nearer.
            if hover.traced == nil,
                let line = SolutionLine.nearest(
                    to: location, of: model, plane: plane, size: size, within: 6)
            {
                let h = plane.point(line.x, 0, in: size).x
                if abs(h - location.x) <= curve ?? .infinity {
                    GraphPainter.stroke(line, plane: plane, size: size, wide: true, g, theme)
                    let q = CGPoint(x: h, y: location.y)
                    g.fill(
                        Path(ellipseIn: CGRect(x: q.x - 7, y: q.y - 7, width: 14, height: 14)),
                        with: .color(theme.paper))
                    g.fill(
                        Path(ellipseIn: CGRect(x: q.x - 5, y: q.y - 5, width: 10, height: 10)),
                        with: .color(theme.curve(line.color)))
                    Card.draw(
                        [Text(line.label).font(.system(size: 13, weight: .semibold))], near: q, g,
                        size: size, theme: theme)
                    return
                }
            }
            // Inside a shaded area, its integral, unless the pointer is on a curve: a curve says
            // what it is up to 24 points away, but a thin area must show its integral too.
            if hover.traced == nil, (curve ?? .infinity) > 8,
                let shade = model.shades.shade(at: location, of: model, plane: plane, size: size)
            {
                highlight(shade, g)
                Card.draw(card(of: shade), near: location, g, size: size, theme: theme)
                return
            }
            // A bar says how likely its number is.
            if hover.traced == nil, (curve ?? .infinity) > 8,
                let (bars, bar) = model.bars.bar(at: location, of: model, plane: plane, size: size)
            {
                let color = theme.curve(bars.color)
                let shape =
                    bars.areNarrow
                    ? Path(bar.frame.insetBy(dx: -1, dy: 0)) : GraphPainter.shape(bar.frame)
                g.fill(shape, with: .color(color.opacity(bars.areNarrow ? 1 : 0.25)))
                g.stroke(shape, with: .color(color), lineWidth: 2)
                Card.draw(
                    HoverLayer.texts(bars.card(of: bar, in: model.sheet)),
                    near: CGPoint(x: bar.frame.maxX - 14, y: location.y), g, size: size,
                    theme: theme)
                return
            }
            // A box plot shows its numbers, and one of its points which number it is.
            if hover.traced == nil, (curve ?? .infinity) > 8,
                let (box, outlier) = model.boxes.box(
                    at: location, of: model, plane: plane, size: size)
            {
                GraphPainter.draw(box, chosen: true, g, theme)
                if let outlier {
                    let q = box.outliers[outlier]
                    GraphPainter.dot(at: q, radius: 6, ring: 2.5, theme.curve(box.color), g, theme)
                }
                Card.draw(
                    HoverLayer.texts(box.card(outlier: outlier)), near: location,
                    keeping: box.frame, g, size: size, theme: theme)
                return
            }
            guard let info else { return }
            let q = plane.point(info.x, info.y, in: size)
            guard q.y > -20 && q.y < size.height + 20 else { return }
            let color = theme.curve(info.curve.color)
            if info.curve.random != nil {  // down to its x
                var down = Path()
                down.move(to: q)
                down.addLine(to: plane.point(info.x, 0, in: size))
                g.stroke(
                    down, with: .color(theme.ink.opacity(0.55)),
                    style: StrokeStyle(lineWidth: 1.5, lineCap: .round, dash: [6, 4]))
            }
            if info.slope.isFinite {  // the tangent, 280 points long
                let dx = plane.scaleX
                let dy = -info.slope * plane.scaleY
                let length = hypot(dx, dy)
                let half = 140.0
                var tangent = Path()
                tangent.move(to: CGPoint(x: q.x - dx / length * half, y: q.y - dy / length * half))
                tangent.addLine(
                    to: CGPoint(x: q.x + dx / length * half, y: q.y + dy / length * half))
                g.stroke(  // in ink, so that it stands apart from the curve it touches
                    tangent, with: .color(theme.ink.opacity(0.55)),
                    style: StrokeStyle(lineWidth: 1.5, lineCap: .round, dash: [6, 4]))
            }
            g.fill(
                Path(ellipseIn: CGRect(x: q.x - 7, y: q.y - 7, width: 14, height: 14)),
                with: .color(theme.paper))
            g.fill(
                Path(ellipseIn: CGRect(x: q.x - 5, y: q.y - 5, width: 10, height: 10)),
                with: .color(color))
            Card.draw(
                HoverLayer.texts([info.text, info.second].compactMap { $0 }), near: q, g,
                size: size, theme: theme)
        }
        .allowsHitTesting(false)
    }

    private func draw(_ label: AxisLabel, _ g: GraphicsContext, _ size: CGSize) {
        guard label.axis != model.namedAxis else { return }
        let frame = label.frame.insetBy(dx: -1, dy: -1)
        let shape = Path(roundedRect: frame, cornerRadius: 5)
        if label.name.formula == nil { g.fill(shape, with: .color(theme.sheet)) }
        g.stroke(shape, with: .color(theme.axis), lineWidth: 1)
        let title =
            label.name.formula == nil ? "Click to name this axis" : "Click to change this name"
        Card.draw(
            HoverLayer.texts([title, "Such as t (s) or Height (m)"]),
            near: CGPoint(x: frame.midX, y: frame.maxY + 30), keeping: frame, g, size: size,
            theme: theme)
    }

    private func highlight(_ shade: Shade, _ g: GraphicsContext) {
        g.fill(shade.path, with: .color(theme.curve(shade.color).opacity(0.14)))
    }

    private func card(of shade: Shade) -> [Text] {
        HoverLayer.texts(Shade.card(of: shade, in: model))
    }

    /// The lines of a card: the first one says the most.
    private static func texts(_ lines: [String]) -> [Text] {
        lines.enumerated().map { k, line in
            Text(line).font(.system(size: k == 0 ? 13 : 12, weight: k == 0 ? .semibold : .regular))
        }
    }
}

/// The mouse and the trackpad on the graph.
final class GraphEventView: NSView {
    weak var model: SheetModel?
    weak var hover: Hover?
    private var pressed: CGPoint?
    private var dragged = false
    private var tracing: Int?  // the line of the curve that was pressed: dragging follows it
    private var edge: Int?  // the line of the integral whose end was pressed: dragging moves it
    private var overEdge = false  // the pointer shows that an end can be dragged, or a name changed

    override var isFlipped: Bool { true }
    override var mouseDownCanMoveWindow: Bool { false }
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }

    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        trackingAreas.forEach(removeTrackingArea)
        addTrackingArea(
            NSTrackingArea(
                rect: bounds, options: [.mouseMoved, .mouseEnteredAndExited, .activeInKeyWindow],
                owner: self))
    }

    func location(of event: NSEvent) -> CGPoint { convert(event.locationInWindow, from: nil) }

    func move(dx: CGFloat, dy: CGFloat) { model?.viewport.plane.move(dx: dx, dy: dy) }

    func zoom(by factor: Double, at point: CGPoint) {
        model?.viewport.plane.zoom(by: factor, at: point, in: bounds.size)
    }

    override func mouseDown(with event: NSEvent) {
        let p = location(of: event)
        pressed = p
        dragged = false
        tracing = nil
        edge = nil
        // An end of an integral is dragged if the pointer moves; a click there is a click.
        if let model,
            let (shade, found) = model.shades.edge(
                near: p, of: model, plane: model.viewport.plane, size: bounds.size, within: 6)
        {
            edge = shade.id
            model.edgeDragStarted(
                shade.id, end: found.end, plane: model.viewport.plane, size: bounds.size)
            return
        }
        if let model {
            let curves = model.curves.curves(
                of: model, plane: model.viewport.plane, size: bounds.size)
            tracing = CurveCache.nearest(to: p, in: curves, within: 8)?.curve.id
        }
    }

    override func mouseDragged(with event: NSEvent) {
        let p = location(of: event)
        if let edge, let model {
            if !dragged {
                guard let pressed, hypot(p.x - pressed.x, p.y - pressed.y) >= 3 else { return }
                dragged = true
                window?.makeFirstResponder(nil)
                hover?.edge = edge
            }
            hover?.location = p
            let plane = model.viewport.plane
            model.dragEdge(to: plane.x(at: p.x, in: bounds.size), scale: plane.scaleX)
            return
        }
        if !dragged, let pressed, hypot(p.x - pressed.x, p.y - pressed.y) >= 3 {
            dragged = true
            if let tracing {
                hover?.traced = tracing
            } else {
                NSCursor.closedHand.set()
                hover?.location = nil
            }
        }
        if tracing == nil {
            move(dx: event.deltaX, dy: event.deltaY)
        } else if dragged {
            hover?.location = p  // the point goes along the curve, under the pointer
        }
    }

    override func mouseUp(with event: NSEvent) {
        defer {
            pressed = nil
            dragged = false
            tracing = nil
            edge = nil
        }
        guard let model else { return }
        if let edge {
            hover?.edge = nil
            model.edgeDragEnded()
            if dragged {
                model.select(edge)
                showCursor(at: location(of: event))
                return
            }
        }
        if dragged {
            if let tracing {
                hover?.traced = nil
                window?.makeFirstResponder(nil)
                model.select(tracing)
            } else {
                NSCursor.arrow.set()
            }
            return
        }
        // A click on a marked point fixes its label, or frees it, and chooses its curve.
        let p = location(of: event)
        let plane = model.viewport.plane
        window?.makeFirstResponder(nil)
        let mark = model.points.mark(
            near: p, of: model, plane: plane, size: bounds.size, within: 8)
        // A click on a dot chooses its cell in the table, or its line.
        if let (series, dot) = model.dots.dot(
            at: p, before: mark, of: model, plane: plane, size: bounds.size, within: 8)
        {
            model.chooseDot(series.points.source, row: dot.row)
            return
        }
        if let mark {
            model.points.togglePin(mark)
            model.select(mark.id)
            return
        }
        if let label = axisLabel(at: p) {
            model.openName(of: label.axis)
            hover?.location = nil
            return
        }
        // A click on an end of an integral chooses its line.
        if let edge {
            model.select(edge)
            return
        }
        // A click on a curve chooses its line, and so does a click on the line of a solution, on a
        // bar or on a box plot. Elsewhere it chooses none, and the graph marks the points of all
        // curves.
        if tracing == nil,
            let line = SolutionLine.nearest(
                to: p, of: model, plane: plane, size: bounds.size, within: 6)
        {
            model.select(line.id)
            return
        }
        let bars = model.bars.bar(at: p, of: model, plane: plane, size: bounds.size)?.bars
        let box = model.boxes.box(at: p, of: model, plane: plane, size: bounds.size)?.box
        model.select(tracing ?? bars?.id ?? box?.id)
    }

    /// A right click
    override func menu(for event: NSEvent) -> NSMenu? { model?.graphMenu() }

    override func scrollWheel(with event: NSEvent) {
        if event.hasPreciseScrollingDeltas {  // two fingers on a trackpad
            move(dx: event.scrollingDeltaX, dy: event.scrollingDeltaY)
        } else if event.scrollingDeltaY != 0 {  // a mouse wheel
            zoom(by: pow(1.1, event.scrollingDeltaY), at: location(of: event))
        } else {
            move(dx: event.scrollingDeltaX * 20, dy: 0)
        }
        hover?.location = location(of: event)
    }

    override func magnify(with event: NSEvent) {
        zoom(by: 1 + event.magnification, at: location(of: event))
    }

    override func mouseMoved(with event: NSEvent) {
        let p = location(of: event)
        let buttons = AxisPlace.buttons(in: bounds.size, title: model?.title ?? "")
        let isOnButton = buttons.contains { $0.contains(p) }
        hover?.location = isOnButton ? nil : p
        if !isOnButton { showCursor(at: p) }
    }

    override func mouseExited(with event: NSEvent) {
        hover?.location = nil
        if overEdge {
            overEdge = false
            NSCursor.arrow.set()
        }
    }

    private func axisLabel(at p: CGPoint) -> AxisLabel? {
        guard let model else { return nil }
        let painter = GraphPainter(
            model: model, plane: model.viewport.plane, theme: Theme(dark: false), size: bounds.size)
        return painter.axisLabel(at: p)
    }

    /// ↔ over an end of an integral that can be dragged, I over the name of an axis, the arrow
    /// elsewhere.
    private func showCursor(at p: CGPoint) {
        guard let model else { return }
        let onName = axisLabel(at: p) != nil
        let over =
            onName
            || model.shades.edge(
                near: p, of: model, plane: model.viewport.plane, size: bounds.size, within: 6)
                != nil
        if over {
            (onName ? NSCursor.iBeam : .resizeLeftRight).set()
        } else if overEdge {
            NSCursor.arrow.set()
        }
        overEdge = over
    }
}

struct GraphEvents: NSViewRepresentable {
    let model: SheetModel
    let hover: Hover

    func makeNSView(context: Context) -> GraphEventView {
        let view = GraphEventView()
        view.model = model
        view.hover = hover
        return view
    }

    func updateNSView(_ view: GraphEventView, context: Context) {
        view.model = model
        view.hover = hover
    }
}

/// At the lower right of the graph: ⧉ copies it, and the others zoom.
struct GraphButtons: View {
    let model: SheetModel
    let copied: Bool
    let theme: Theme
    /// The corner of the graph where they are: nothing else goes there.
    static let corner = CGSize(width: 228, height: 64)

    var body: some View {
        HStack(spacing: 0) {
            button("square.on.square", "Copy Graph (⇧⌘C)") { model.copyGraph() }
            Divider().frame(height: 16)
            button("minus", "Zoom Out (⌘−)") { model.zoom(by: 1 / 1.5) }
            Divider().frame(height: 16)
            button("plus", "Zoom In (⌘+)") { model.zoom(by: 1.5) }
            Divider().frame(height: 16)
            button("arrow.up.left.and.arrow.down.right", "Zoom to Fit (⌥⌘0)") {
                model.zoomToFit()
            }
            Divider().frame(height: 16)
            button("scope", "Standard View (⌘0)") { model.standardView() }
        }
        .background(
            RoundedRectangle(cornerRadius: 8).fill(theme.sheet)
                .overlay(RoundedRectangle(cornerRadius: 8).stroke(theme.majorGrid))
        )
        .overlay(alignment: .topLeading) {
            if copied { CopiedNote(theme: theme).offset(y: -34) }
        }
    }

    private func button(_ symbol: String, _ help: String, _ action: @escaping () -> Void)
        -> some View
    {
        Button(action: action) {
            Image(systemName: symbol)
                .font(.system(size: 12, weight: .medium)).foregroundStyle(theme.ink)
                .frame(width: 34, height: 28).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .help(help)
        .accessibilityLabel(help)
    }
}
