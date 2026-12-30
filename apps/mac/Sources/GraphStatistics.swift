// What the graph shows of a box plot (docs/07-mac-app.md, section 3, step 23): the box with its
// lines below the x axis, and what it says under the pointer. The bars of a histogram are drawn as
// those of a random variable (Bars in GraphDistributions.swift).
import CoreGraphics
import SwiftUI

/// How the box plots are one under the other, below the numbers of the x axis. They are as high
/// wherever the graph is, because up and down mean nothing in them.
struct BoxRows {
    let half: CGFloat  // of the height of a box
    private let step: CGFloat  // from one to the next
    private static let above: CGFloat = 42  // the numbers of the axis are there,
    private static let below: CGFloat = 48  // and the zoom buttons here

    /// Many are lower, so that they do not take more than three fifths of the graph.
    init(_ count: Int, in size: CGSize) {
        let free = size.height * 0.6 - BoxRows.above - BoxRows.below
        step = min(56, max(14, free / (CGFloat(max(1, count)) - 2 / 7)))
        half = step * 5 / 14
    }

    /// From the x axis down to the middle of box plot k.
    func middle(_ k: Int) -> CGFloat { BoxRows.above + half + CGFloat(k) * step }
    /// The room that so many need below the x axis.
    func room(_ count: Int) -> CGFloat {
        count == 0 ? 0 : middle(count - 1) + half + BoxRows.below
    }
}

/// A box plot on the screen.
struct BoxPicture {
    var id: Int  // of the line
    var line: Int  // where it is in the sheet
    var color: Int
    var info: BoxPlotInfo
    var y: CGFloat  // of its middle
    var half: CGFloat  // of its height
    // Where its numbers are from left to right
    var from: CGFloat
    var lower: CGFloat
    var median: CGFloat
    var upper: CGFloat
    var to: CGFloat
    var outliers: [CGPoint]

    /// `down`: from the x axis to its middle.
    init(
        id: Int, line: Int, color: Int, info: BoxPlotInfo, down: CGFloat, half: CGFloat,
        plane: Plane, size: CGSize
    ) {
        (self.id, self.line, self.color, self.info, self.half) = (id, line, color, info, half)
        // Far outside of the graph it is cut off: Core Graphics draws badly with huge numbers.
        let x = { (value: Double) in
            min(max(plane.point(value, 0, in: size).x, -60), size.width + 60)
        }
        let y = plane.point(0, 0, in: size).y + down
        self.y = min(max(y, -1000), size.height + 1000)
        (from, lower, median) = (x(info.from), x(info.lower), x(info.median))
        (upper, to) = (x(info.upper), x(info.to))
        outliers = info.outliers.map { [y = self.y] in CGPoint(x: x($0), y: y) }
    }

    var box: CGRect { CGRect(x: lower, y: y - half, width: upper - lower, height: 2 * half) }
    /// All of it but the points.
    var frame: CGRect { CGRect(x: from, y: y - half, width: to - from, height: 2 * half) }

    /// The point at `p`: which of the outliers.
    func outlier(at p: CGPoint) -> Int? {
        let near = outliers.indices.min { abs(outliers[$0].x - p.x) < abs(outliers[$1].x - p.x) }
        return near.flatMap { hypot(outliers[$0].x - p.x, outliers[$0].y - p.y) <= 10 ? $0 : nil }
    }
    func contains(_ p: CGPoint) -> Bool { frame.insetBy(dx: -8, dy: -4).contains(p) }

    /// "24 numbers", and below it the five of the box; or what a point is.
    func card(outlier: Int?) -> [String] {
        if let outlier {
            return [
                NumberText.short(info.outliers[outlier], digits: 10),
                "More than 1.5 box lengths from the box",
            ]
        }
        let count = NumberText.short(info.count, digits: 10)
        return [info.count == 1 ? "1 number" : "\(count) numbers"]
            + info.rows.map { "\($0.label) \($0.text)" }
    }
}

/// The box plots for each sheet, plane and size, as CurveCache keeps the curves.
@MainActor
final class BoxCache {
    private var key: (version: Int, plane: Plane, size: CGSize)?
    private var cached: [BoxPicture] = []

    func boxes(of model: SheetModel, plane: Plane, size: CGSize) -> [BoxPicture] {
        if let key, key.version == model.version, key.plane == plane, key.size == size {
            return cached
        }
        key = (model.version, plane, size)
        let shown = model.shownBoxes
        let rows = BoxRows(shown.count, in: size)
        cached = shown.enumerated().compactMap { k, i in
            guard let info = model.lines[i].boxPlot else { return nil }
            let entry = model.entries[i]
            return BoxPicture(
                id: entry.id, line: i, color: entry.color ?? 0, info: info, down: rows.middle(k),
                half: rows.half, plane: plane, size: size)
        }
        return cached
    }

    /// The box plot at `p`, and which of its points, if it is one.
    func box(at p: CGPoint, of model: SheetModel, plane: Plane, size: CGSize)
        -> (box: BoxPicture, outlier: Int?)?
    {
        for box in boxes(of: model, plane: plane, size: size) {
            if let outlier = box.outlier(at: p) { return (box, outlier) }
            if box.contains(p) { return (box, nil) }
        }
        return nil
    }
}

extension GraphPainter {
    static func draw(_ box: BoxPicture, chosen: Bool, _ g: GraphicsContext, _ theme: Theme) {
        let color = GraphicsContext.Shading.color(theme.curve(box.color))
        let width: CGFloat = chosen ? 3 : 2
        let style = StrokeStyle(lineWidth: width, lineCap: .round, lineJoin: .round)
        var lines = Path()
        for (end, side) in [(box.from, box.lower), (box.to, box.upper)] {
            lines.move(to: CGPoint(x: end, y: box.y))
            lines.addLine(to: CGPoint(x: side, y: box.y))
            lines.move(to: CGPoint(x: end, y: box.y - box.half * 0.45))
            lines.addLine(to: CGPoint(x: end, y: box.y + box.half * 0.45))
        }
        g.stroke(lines, with: color, style: style)
        let inside = Path(roundedRect: box.box, cornerRadius: min(4, box.box.width / 4))
        g.fill(inside, with: .color(theme.paper))  // the grid does not go through it
        g.fill(inside, with: .color(theme.curve(box.color).opacity(theme.dark ? 0.3 : 0.22)))
        g.stroke(inside, with: color, style: style)
        var median = Path()
        median.move(to: CGPoint(x: box.median, y: box.box.minY))
        median.addLine(to: CGPoint(x: box.median, y: box.box.maxY))
        g.stroke(median, with: color, lineWidth: width + 1)
        for q in box.outliers {
            dot(at: q, radius: chosen ? 5 : 4, ring: 1.5, theme.curve(box.color), g, theme)
        }
    }

    /// What the numbers of a box plot are, beside one of its ends where there is room, or else over
    /// the box.
    func name(_ box: BoxPicture, _ g: GraphicsContext) {
        guard let label = box.info.label, box.to > 0, box.from < size.width else { return }
        let name = FormulaLayout.box(label, size: 17, color: theme.nameCG(box.color))
        guard name.width < 160 else { return }
        let points = box.outliers.map(\.x)
        // Beside a point, it would look like the name of this point.
        let free = { (x: CGFloat) in
            x >= 8 && x + name.width <= size.width - 8
                && !points.contains { $0 > x - 16 && $0 < x + name.width + 16 }
        }
        let x = [box.from - 14 - name.width, box.to + 14].first(where: free)
        let at = CGPoint(
            x: x ?? min(max(box.lower, 8), size.width - 8 - name.width),
            y: x == nil
                ? box.box.minY - 5 - name.descent : box.y + (name.ascent - name.descent) / 2)
        let frame = CGRect(
            x: at.x - 2, y: at.y - name.ascent - 1, width: name.width + 4, height: name.height + 2)
        g.fill(
            Path(roundedRect: frame, cornerRadius: 4), with: .color(theme.paper.opacity(0.8)))
        g.withCGContext { cg in name.draw(cg, at) }
    }
}
