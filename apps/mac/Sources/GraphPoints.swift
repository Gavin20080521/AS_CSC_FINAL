// The dots on the graph (docs/07-mac-app.md, section 3, step 22): the numbers in the tables, and
// lines such as (2, 3). Where they are on the screen, which one is under the pointer, and what it
// says. GraphView.swift draws them; which ones are hidden is in GraphModel.swift.
import CoreGraphics
import Foundation

/// The dots for each sheet, plane and size, as CurveCache keeps the curves.
@MainActor
final class DotCache {
    /// The points of a column of a table, or of a line.
    struct Points {
        var source: Drawing
        var line: Int  // where the line or the table is in the sheet
        var color: Int
        var at: [XY]  // of a table, one for each row; NaN where there is none
        var connected = false
    }
    struct Dot {
        var at: CGPoint
        var row: Int  // of the table, or which one of the line
    }
    struct Series {
        var points: Points
        var dots: [Dot]  // that can be seen
        var drawn: [CGPoint]  // without those that would lie on another one
        var radius: CGFloat
        var lines: [[CGPoint]]  // from point to point, if they are connected

        /// With more dots than this, a ring of paper around each would cover the others.
        static let fewDots = 200
        var hasRings: Bool { dots.count <= Series.fewDots }
    }

    private var version: Int?
    private var points: [Points] = []
    private var key: (version: Int, plane: Plane, size: CGSize)?
    private var cached: [Series] = []

    /// All that the graph shows as dots.
    func points(of model: SheetModel) -> [Points] {
        if version == model.version { return points }
        version = model.version
        points = model.entries.indices.flatMap { i -> [Points] in
            let entry = model.entries[i]
            if let table = model.table(entry.id) { return columns(of: table, entry.id, model) }
            guard let line = model.lines[safe: i], line.hasPoints, !entry.hidden else { return [] }
            let source = Drawing(id: entry.id)
            return [Points(source: source, line: i, color: entry.color ?? 0, at: line.points)]
        }
        return points
    }

    private func columns(of table: TableState, _ id: Int, _ model: SheetModel) -> [Points] {
        let xs = model.sheet.values(table.place, 0)
        return model.columnDots(table).enumerated().compactMap { c, dot in
            guard let dot, dot.shown else { return nil }
            let ys = model.sheet.values(table.place, c)
            return Points(
                source: Drawing(id: id, column: c), line: table.line, color: dot.color,
                at: zip(xs, ys).map { XY(x: $0, y: $1) },
                connected: table.typed.columns[safe: c]?.connected ?? false)
        }
    }

    func series(of model: SheetModel, plane: Plane, size: CGSize) -> [Series] {
        if let key, key.version == model.version, key.plane == plane, key.size == size {
            return cached
        }
        key = (model.version, plane, size)
        cached = points(of: model).map { DotCache.series($0, plane: plane, size: size) }
        return cached
    }

    private static func series(_ points: Points, plane: Plane, size: CGSize) -> Series {
        let seen = CGRect(origin: .zero, size: size).insetBy(dx: -8, dy: -8)
        var dots: [Dot] = []
        for (row, p) in points.at.enumerated() where p.x.isFinite && p.y.isFinite {
            let q = plane.point(p.x, p.y, in: size)
            if seen.contains(q) { dots.append(Dot(at: q, row: row)) }
        }
        let isFew = dots.count <= Series.fewDots
        // Of many, only one in each square of the size of a dot
        let radius: CGFloat = isFew ? 4 : dots.count <= 1500 ? 3 : 2
        var taken = Set<Int>()
        let drawn = dots.map(\.at).filter { q in
            if isFew { return true }
            let square = Int(q.x + 8) / 2 * 100_000 + Int(q.y + 8) / 2
            return taken.insert(square).inserted
        }
        return Series(
            points: points, dots: dots, drawn: drawn, radius: radius,
            lines: points.connected ? lines(points.at, plane: plane, size: size) : [])
    }

    /// The lines from each point to the next one, with a gap where there is none. Core Graphics
    /// draws badly with huge numbers, so each ends where it leaves the graph.
    private static func lines(_ points: [XY], plane: Plane, size: CGSize) -> [[CGPoint]] {
        let seen = CGRect(origin: .zero, size: size).insetBy(dx: -20, dy: -20)
        var lines: [[CGPoint]] = []
        var last: CGPoint?
        for p in points {
            guard p.x.isFinite && p.y.isFinite else {
                last = nil
                continue
            }
            let q = plane.point(p.x, p.y, in: size)
            if let last, let (from, to) = part(of: last, q, in: seen) {
                if lines.last?.last == from {
                    lines[lines.count - 1].append(to)
                } else {
                    lines.append([from, to])
                }
            }
            last = q
        }
        return lines
    }

    /// The part of the line from `a` to `b` that is in `rect`.
    private static func part(of a: CGPoint, _ b: CGPoint, in rect: CGRect) -> (CGPoint, CGPoint)? {
        let (dx, dy) = (b.x - a.x, b.y - a.y)
        var (first, last) = (0.0, 1.0)
        for (step, room) in [
            (-dx, a.x - rect.minX), (dx, rect.maxX - a.x), (-dy, a.y - rect.minY),
            (dy, rect.maxY - a.y),
        ] {
            if step == 0 && room < 0 { return nil }
            if step < 0 { first = max(first, room / step) }
            if step > 0 { last = min(last, room / step) }
        }
        guard first <= last else { return nil }
        let at = { (t: Double) in CGPoint(x: a.x + t * dx, y: a.y + t * dy) }
        return (first == 0 ? a : at(first), last == 1 ? b : at(last))
    }

    /// The dot nearest to `p`, if one is at most `within` points away: of two at the same place,
    /// the one in front. None if `mark`, such as a zero of a curve, is as near.
    func dot(
        at p: CGPoint, before mark: PointCache.Mark?, of model: SheetModel, plane: Plane,
        size: CGSize, within: CGFloat
    ) -> (series: Series, dot: Dot)? {
        var best: (series: Series, dot: Dot, distance: CGFloat)?
        for series in series(of: model, plane: plane, size: size) {
            for dot in series.dots {
                let distance = hypot(dot.at.x - p.x, dot.at.y - p.y)
                if distance <= (best?.distance ?? within) { best = (series, dot, distance) }
            }
        }
        guard let best else { return nil }
        if let mark {
            let q = plane.point(mark.x, mark.y, in: size)
            if hypot(q.x - p.x, q.y - p.y) <= best.distance + 0.5 { return nil }
        }
        return (best.series, best.dot)
    }

    /// What a dot says: "(2, 4.27)", and below it "v, row 5" or nothing; or "w = 3 + 4i".
    func words(of series: Series, _ dot: Dot, in model: SheetModel) -> [String] {
        let source = series.points.source
        guard let c = source.column else {
            guard let line = model.lines[safe: series.points.line],
                let p = line.points[safe: dot.row]
            else { return [] }
            if line.hasComplexPoints {
                let name = line.kind == .equation ? line.unknown : line.name
                return ["\(name) = \(NumberText.complex(p, unless: line.decimal))"]
            }
            let texts = [p.x, p.y].map {
                NumberText.exact($0, unless: line.decimal, digits: 6)
            }
            let name = line.name.isEmpty ? "" : "\(line.name) = "
            return ["\(name)(\(texts[0]), \(texts[1]))"]
        }
        guard let table = model.table(source.id), let column = table.info.columns[safe: c] else {
            return []
        }
        let texts = [0, c].map { model.sheet.cell(table.place, $0, dot.row).text }
        let name = column.name.isEmpty ? column.heading : column.name
        return ["(\(texts[0]), \(texts[1]))", "\(name), row \(dot.row + 1)"]
    }

    /// Around a point of the chosen cells.
    struct Ring: Equatable {
        var at: CGPoint
        var color: Int
    }

    /// The points of the chosen rows: of each column that the graph shows, as dots or as a curve,
    /// and of the chosen ones.
    func rings(of model: SheetModel, plane: Plane, size: CGSize) -> [Ring] {
        guard let cells = model.chosenCells, let table = model.table(cells.table),
            cells.rows.upperBound >= 0, cells.rows.count <= Series.fewDots
        else { return [] }
        let seen = CGRect(origin: .zero, size: size)
        let rows = max(0, cells.rows.lowerBound)...cells.rows.upperBound
        return model.columnDots(table).enumerated().flatMap { c, dot -> [Ring] in
            guard let dot else { return [] }
            let curve = table.info.columns[safe: c]?.curve
            let isCurve = curve.map { model.entries[safe: $0]?.hidden == false } ?? false
            guard dot.shown || isCurve || cells.columns.contains(c) else { return [] }
            return rows.compactMap { row in
                let x = model.sheet.cell(table.place, 0, row).value
                let y = model.sheet.cell(table.place, c, row).value
                guard x.isFinite && y.isFinite else { return nil }
                let q = plane.point(x, y, in: size)
                return seen.contains(q) ? Ring(at: q, color: dot.color) : nil
            }
        }
    }
}

/// The smallest part of the plane that has all of some points in it.
struct Extent: Equatable {
    var x: ClosedRange<Double>
    var y: ClosedRange<Double>

    init(x: ClosedRange<Double>, y: ClosedRange<Double>) { (self.x, self.y) = (x, y) }

    /// Nil if there is no point.
    init?(_ points: [DotCache.Points]) {
        var (left, right) = (Double.infinity, -Double.infinity)
        var (low, high) = (Double.infinity, -Double.infinity)
        for series in points {
            for p in series.at where p.x.isFinite && p.y.isFinite {
                (left, right) = (min(left, p.x), max(right, p.x))
                (low, high) = (min(low, p.y), max(high, p.y))
            }
        }
        guard left <= right else { return nil }
        (x, y) = (left...right, low...high)
    }

    var isPoint: Bool { x.lowerBound == x.upperBound && y.lowerBound == y.upperBound }

    func with(_ other: Extent) -> Extent {
        Extent(
            x: min(x.lowerBound, other.x.lowerBound)...max(x.upperBound, other.x.upperBound),
            y: min(y.lowerBound, other.y.lowerBound)...max(y.upperBound, other.y.upperBound))
    }

    /// The numbers of an axis that show a range well: from a round number to a round number, and
    /// from 0 if that is near.
    static func neat(_ range: ClosedRange<Double>) -> ClosedRange<Double> {
        var (low, high) = (range.lowerBound, range.upperBound)
        if low == high {  // one number: from 0 to it
            (low, high) = low == 0 ? (-1, 1) : (min(low, 0), max(high, 0))
        }
        let width = high - low
        guard width.isFinite, width > 0 else { return range }
        if low > 0 && low <= width / 2 { low = 0 }
        if high < 0 && -high <= width / 2 { high = 0 }
        let wanted = (high - low) / 10
        let power = pow(10, floor(log10(wanted)))
        let step = [1.0, 2, 5, 10].map { $0 * power }.first { $0 >= wanted * 0.999 } ?? wanted
        let neat =
            (low / step + 1e-9).rounded(.down) * step...(high / step - 1e-9).rounded(.up)
            * step
        // Far from 0, the steps can be too small for a double.
        return neat.lowerBound < neat.upperBound ? neat : low...high
    }
}
