// What the graph shows and where: the part of the plane, the curves in points on the screen, the
// grid, and numbers written for the axes and for the value under the pointer.
import CalcSheetC
import CoreGraphics
import Foundation
import SwiftUI  // Path

/// The part of the plane that the graph shows: the point in its middle, and how many points on the
/// screen one unit takes, for x and for y separately.
struct Plane: Equatable, Codable {
    static let standardScale = 72.0
    /// The numbers of a table can be the masses of electrons, or of stars.
    private static let scales = 1e-90...1e90
    private static let farthest = 1e100  // the middle stays within this distance of the origin

    /// The largest scale around `center`: a number has about 16 digits, so a smaller part of the
    /// plane would show nothing but how they are rounded.
    private static func largest(around center: Double) -> Double {
        let size = abs(center)
        let largest = size <= 1 ? 1e9 / max(size, 1e-90) : size <= 1e5 ? 1e9 : 1e14 / size
        return min(largest, scales.upperBound)
    }

    var centerX = 0.0
    var centerY = 0.0
    var scaleX = Plane.standardScale
    var scaleY = Plane.standardScale

    /// Where (x, y) is in a view of this size; y grows downward in views.
    func point(_ x: Double, _ y: Double, in size: CGSize) -> CGPoint {
        CGPoint(
            x: size.width / 2 + (x - centerX) * scaleX, y: size.height / 2 - (y - centerY) * scaleY)
    }

    func x(at h: Double, in size: CGSize) -> Double { centerX + (h - size.width / 2) / scaleX }
    func y(at v: Double, in size: CGSize) -> Double { centerY - (v - size.height / 2) / scaleY }
    func xRange(in size: CGSize) -> ClosedRange<Double> {
        x(at: 0, in: size)...x(at: size.width, in: size)
    }
    func yRange(in size: CGSize) -> ClosedRange<Double> {
        y(at: size.height, in: size)...y(at: 0, in: size)
    }

    /// Moves the picture by (dx, dy) points, as a drag does.
    mutating func move(dx: Double, dy: Double) {
        centerX -= dx / scaleX
        centerY += dy / scaleY
        clamp()
    }

    /// Zooms in (factor > 1) or out; the point of the plane under `p` stays where it is.
    mutating func zoom(by factor: Double, at p: CGPoint, in size: CGSize) {
        guard factor.isFinite, factor > 0 else { return }
        let dx = p.x - size.width / 2
        let dy = p.y - size.height / 2
        var zoomed = self
        zoomed.centerX += dx / scaleX - dx / (scaleX * factor)
        zoomed.centerY -= dy / scaleY - dy / (scaleY * factor)
        zoomed.scaleX *= factor
        zoomed.scaleY *= factor
        // It ends where x or y comes to a limit: with only one of them, a circle would be no
        // circle any more.
        if zoomed == zoomed.clamped() { self = zoomed }
    }

    /// Shows y from range.lowerBound to range.upperBound over the whole height; x stays.
    mutating func fitY(_ range: ClosedRange<Double>, in size: CGSize) {
        guard range.upperBound > range.lowerBound, size.height > 0 else { return }
        centerY = (range.lowerBound + range.upperBound) / 2
        scaleY = size.height / (range.upperBound - range.lowerBound)
        clamp()
    }

    /// Keeps the numbers usable: a saved file or many zooms cannot make them 0, NaN or huge.
    mutating func clamp() {
        func limit(_ scale: inout Double, _ center: inout Double) {
            if !center.isFinite { center = 0 }
            center = min(max(center, -Plane.farthest), Plane.farthest)
            if !scale.isFinite || scale <= 0 { scale = Plane.standardScale }
            scale = min(max(scale, Plane.scales.lowerBound), Plane.largest(around: center))
        }
        limit(&scaleX, &centerX)
        limit(&scaleY, &centerY)
    }

    func clamped() -> Plane {
        var plane = self
        plane.clamp()
        return plane
    }
}

/// The part of the plane on the screen. Separate from the sheet, so that moving the graph does not
/// redraw the lines.
@MainActor
final class Viewport: ObservableObject {
    @Published var plane = Plane() {
        didSet {
            guard plane != oldValue else { return }
            moved = true
            changed?()
        }
    }
    /// The graph was moved or zoomed. Until then, it shows the standard view of the sheet, which
    /// changes with the sheet (SheetModel.standardPlane).
    private(set) var moved = false
    /// Where the numbers of the tables are, if the standard view shows just them; nil if it is the
    /// usual one, from −5 to 5.
    var data: Extent?
    /// And where the random variables, histograms and box plots are, if it shows just them.
    var places: Extent?
    /// Shown instead of `plane` for a moment: where the distribution is that the pointer is on in
    /// their list.
    @Published var preview: Plane?
    var shown: Plane { preview ?? plane }
    var changed: (() -> Void)?

    func showStandard(_ standard: Plane) {
        if plane != standard { plane = standard }
        moved = false
    }
}

/// Where the pointer is over the graph, in points from the top left; nil when it is not there.
/// Only the hover layer watches it: a move of the pointer does not draw the curves again.
@MainActor
final class Hover: ObservableObject {
    @Published var location: CGPoint?
    /// The line whose curve the pointer is dragging a point along, while it does.
    @Published var traced: Int?
    /// The line of the integral whose end the pointer is dragging, while it does (step 20).
    @Published var edge: Int?
}

/// The curves on the screen, in points. The graph and the value under the pointer both need them,
/// so they are worked out once for each sheet, plane and size.
@MainActor
final class CurveCache {
    struct Curve {
        var id: Int  // of the line
        var line: Int  // where the line is in the sheet
        var color: Int
        var pieces: [[CGPoint]]
        /// It is the curve of a random variable, as of X ~ N(100, 15).
        var random: RandomVariable?
        /// Only whole numbers x have a value, as in y = x!: each piece is a point.
        var isDots = false

        /// Whether it goes through a rectangle.
        func meets(_ rect: CGRect) -> Bool {
            pieces.contains { piece in
                if piece.count == 1 { return rect.contains(piece[0]) }
                return zip(piece, piece.dropFirst()).contains { a, b in
                    a.x <= rect.maxX && b.x >= rect.minX && min(a.y, b.y) <= rect.maxY
                        && max(a.y, b.y) >= rect.minY
                }
            }
        }

        /// The dots do not touch each other while there is room for that.
        var dotRadius: CGFloat {
            guard pieces.count > 1 else { return 4 }
            return min(4, max(1, (pieces[1][0].x - pieces[0][0].x) * 0.35))
        }
    }

    private var key: (version: Int, plane: Plane, size: CGSize)?
    private var cached: [Curve] = []

    /// The same with four places for each point across: for paper, where a curve is smooth also
    /// when it is made larger.
    static func fine(of model: SheetModel, plane: Plane, size: CGSize) -> [Curve] {
        var larger = plane
        (larger.scaleX, larger.scaleY) = (4 * plane.scaleX, 4 * plane.scaleY)
        let curves = CurveCache().curves(
            of: model, plane: larger, size: CGSize(width: 4 * size.width, height: 4 * size.height))
        return curves.map { curve in
            var smaller = curve
            smaller.pieces = curve.pieces.map { piece in
                piece.map { CGPoint(x: $0.x / 4, y: $0.y / 4) }
            }
            return smaller
        }
    }

    func curves(of model: SheetModel, plane: Plane, size: CGSize) -> [Curve] {
        if let key, key.version == model.version, key.plane == plane, key.size == size {
            return cached
        }
        var curves: [Curve] = []
        for (i, line) in model.lines.enumerated() where !model.entries[i].hidden {
            let entry = model.entries[i]
            let random = model.drawnVariable(i)
            let isDots = line.shape == CalcCurveDots
            let pieces: [[CGPoint]]
            if line.hasCurve {
                let found = CurveCache.pieces(of: i, in: model.sheet, plane: plane, size: size)
                pieces = isDots ? found.joined().map { [$0] } : found
            } else if let random, !random.distribution.isDiscrete {
                pieces = CurveCache.pieces(of: random.distribution, plane: plane, size: size)
            } else {
                continue
            }
            curves.append(
                Curve(
                    id: entry.id, line: i, color: entry.color ?? 0, pieces: pieces,
                    random: random, isDots: isDots))
        }
        key = (model.version, plane, size)
        cached = curves
        return curves
    }

    /// The curve of one line: points to connect, in pieces if it has gaps.
    static func pieces(of line: Int, in sheet: Sheet, plane: Plane, size: CGSize) -> [[CGPoint]] {
        let xs = plane.xRange(in: size)
        let ys = plane.yRange(in: size)
        let points = sheet.curve(
            line, from: xs.lowerBound, to: xs.upperBound,
            count: max(2, Int(size.width.rounded()) + 1),  // one for each point across
            smallestJump: (ys.upperBound - ys.lowerBound) / 50)
        return pieces(points, plane: plane, size: size)
    }

    /// The curve of a random variable that has no line of its own.
    static func pieces(of distribution: Distribution, plane: Plane, size: CGSize) -> [[CGPoint]] {
        let points = stride(from: 0, through: size.width, by: 1).map { h in
            let x = plane.x(at: h, in: size)
            return CalcPoint(x: x, y: distribution.density(at: x))
        }
        return pieces(points, plane: plane, size: size)
    }

    private static func pieces(_ points: [CalcPoint], plane: Plane, size: CGSize) -> [[CGPoint]] {
        // Far outside the view, y is clamped: Core Graphics draws badly with huge numbers.
        let top = -10 * size.height
        let bottom = 11 * size.height
        var pieces: [[CGPoint]] = []
        var piece: [CGPoint] = []
        for p in points {
            guard p.y.isFinite else {
                if !piece.isEmpty { pieces.append(piece) }
                piece = []
                continue
            }
            var q = plane.point(p.x, p.y, in: size)
            q.y = min(max(q.y, top), bottom)
            piece.append(q)
        }
        if !piece.isEmpty { pieces.append(piece) }
        return pieces
    }

    /// The point of a curve nearest to `p`, if one is at most `within` points away.
    static func nearest(to p: CGPoint, in curves: [Curve], within: CGFloat)
        -> (curve: Curve, point: CGPoint)?
    {
        var best: (curve: Curve, point: CGPoint, distance: CGFloat)?
        for curve in curves {
            for piece in curve.pieces {
                if piece.count == 1 {
                    let d = hypot(piece[0].x - p.x, piece[0].y - p.y)
                    if d <= (best?.distance ?? within) { best = (curve, piece[0], d) }
                    continue
                }
                for (a, b) in zip(piece, piece.dropFirst()) {
                    let limit = best?.distance ?? within
                    if min(a.x, b.x) - limit > p.x || max(a.x, b.x) + limit < p.x { continue }
                    if min(a.y, b.y) - limit > p.y || max(a.y, b.y) + limit < p.y { continue }
                    let q = closest(on: a, b, to: p)
                    let d = hypot(q.x - p.x, q.y - p.y)
                    if d <= limit { best = (curve, q, d) }
                }
            }
        }
        return best.map { ($0.curve, $0.point) }
    }

    private static func closest(on a: CGPoint, _ b: CGPoint, to p: CGPoint) -> CGPoint {
        let dx = b.x - a.x
        let dy = b.y - a.y
        let length = dx * dx + dy * dy
        guard length > 0 else { return a }
        let t = min(max(((p.x - a.x) * dx + (p.y - a.y) * dy) / length, 0), 1)
        return CGPoint(x: a.x + t * dx, y: a.y + t * dy)
    }
}

/// One of the two ends of an integral, or of a P( ).
enum IntegralEnd: Equatable {
    case from, to
}

/// The shaded area of a line that is just an integral (step 20): between the curve of what it
/// integrates and the x axis, or between two curves for ∫(f(x) - g(x), …), from one end to the
/// other. Or what a P( ) is about (step 23, in GraphDistributions.swift). In points on the screen.
struct Shade {
    struct Edge {
        var end: IntegralEnd
        var value: Double  // the x of the end
        var x: CGFloat
        var top: CGFloat  // the edge goes down from top to bottom
        var bottom: CGFloat
        var draggable: Bool
        // What the pointer takes to drag the end. On a tall edge, in its middle; on a short one,
        // as at a zero, it hangs from the edge into the area, so that the point that the graph
        // marks there does not hide it.
        var handle = CGRect.zero

        /// The edge and its handle: the line from the one to the other is drawn.
        var reach: ClosedRange<CGFloat> { min(top, handle.minY)...max(bottom, handle.maxY) }

        mutating func setHandle(at middle: CGFloat, size: CGSize) {
            let middle = min(max(middle, 12), size.height - 12)
            handle = CGRect(x: x - 3.5, y: middle - 11, width: 7, height: 22)
        }
    }

    var id: Int  // of the line of the integral
    var line: Int  // where it is in the sheet
    var color: Int
    var outlines: [[CGPoint]]  // closed, one for each piece where the curves have values
    var tops: [[CGPoint]]  // the curve that is integrated, which may be on the sheet nowhere else
    var edges: [Edge]  // the ends that the graph shows
    var probability: ProbabilityInfo?  // if it is that of a P( )

    var path: Path {
        var path = Path()
        for outline in outlines where outline.count > 2 {
            path.addLines(outline)
            path.closeSubpath()
        }
        return path
    }

    /// What the card of a shaded area says: "∫ = 1/3 ≈ 0.3333333333", or "A = 2" for
    /// A = ∫(…); and the area when a part of it is below the x axis, where the integral counts it
    /// negative: "Area = 4".
    @MainActor static func card(of shade: Shade, in model: SheetModel) -> [String] {
        if let probability = shade.probability { return [probability.text] }
        guard let line = model.lines[safe: shade.line], let integral = line.integral else {
            return []
        }
        guard line.message.isEmpty else { return [line.message] }  // "This integral is infinite"
        let name = line.kind == .variable && !line.name.isEmpty ? line.name : "∫"
        var card = ["\(name) = \(line.resultText)"]
        if integral.below && !integral.areaText.isEmpty {
            card.append("Area = \(integral.areaText)")
        }
        return card
    }

    /// How far the arrows beside a handle go from the edge.
    static let arrows: CGFloat = 12

    /// Where the ends are, as the graph writes it beside the handles of the chosen integral: "−√2"
    /// on the left of the left one, "√2" on the right of the right one. Bars need no such numbers:
    /// those of the axis are under them.
    @MainActor func ends(in model: SheetModel) -> [(text: String, edge: Edge, onLeft: Bool)] {
        guard let line = model.lines[safe: line] else { return [] }
        let left: IntegralEnd
        if let probability {
            if probability.distribution.isDiscrete { return [] }
            left = probability.outside ? .to : .from
        } else {
            guard let integral = line.integral else { return [] }
            left = integral.from <= integral.to ? .from : .to
        }
        return edges.map {
            (NumberText.exact($0.value, unless: line.decimal), $0, $0.end == left)
        }
    }

    /// What the card at an edge says: "x = √3 ≈ 1.732051", or for a P( ) all of it.
    @MainActor func label(of edge: Edge, in model: SheetModel) -> String {
        if let probability { return probability.text }
        let line = model.lines[safe: line]
        return Shade.label(
            of: edge, exact: !(line?.decimal ?? true), variable: line?.integral?.variable ?? "x")
    }

    /// An end as the card at its edge says it: "x = √3 ≈ 1.732051", "x = 1.25".
    static func label(of edge: Edge, exact: Bool, variable: String) -> String {
        let decimal = NumberText.short(edge.value, digits: 7)
        if exact, let form = Sheet.exactLabel(edge.value), form != decimal {
            return "\(variable) = \(form) ≈ \(decimal)"
        }
        return "\(variable) = \(decimal)"
    }
}

/// The shaded integrals for each sheet, plane and size, as CurveCache keeps the curves.
@MainActor
final class ShadeCache {
    private var key: (version: Int, plane: Plane, size: CGSize)?
    private var cached: [Shade] = []
    /// How often the shades were worked out: the self-test checks that a move of the pointer does
    /// not do it again.
    private(set) var builds = 0

    func shades(of model: SheetModel, plane: Plane, size: CGSize) -> [Shade] {
        if let key, key.version == model.version, key.plane == plane, key.size == size {
            return cached
        }
        builds += 1
        let count = min(model.entries.count, model.lines.count)
        cached = (0..<count).compactMap {
            ShadeCache.shade(of: $0, model, plane: plane, size: size)
        }
        key = (model.version, plane, size)
        return cached
    }

    private static func shade(of i: Int, _ model: SheetModel, plane: Plane, size: CGSize)
        -> Shade?
    {
        let entry = model.entries[i]
        guard !entry.hidden, let color = entry.color else { return nil }
        if let probability = model.lines[i].probability {
            return shade(
                of: probability, line: i, id: entry.id, color: color, plane: plane, size: size)
        }
        guard let integral = model.lines[i].integral else { return nil }
        let left = min(integral.from, integral.to)
        let right = max(integral.from, integral.to)
        let xs = plane.xRange(in: size)
        let low = max(left, xs.lowerBound)
        let high = min(right, xs.upperBound)
        // From a to a there is no area, but the ends are there, to drag them apart again.
        guard low < high || (left == right && xs.contains(left)) else { return nil }
        // The curves at one x: what is integrated and 0, or the two curves.
        let sheet = model.sheet
        func ends(at x: Double) -> (Double, Double) {
            if let first = integral.first, let second = integral.second {
                return (sheet.value(first, at: x), sheet.value(second, at: x))
            }
            return (sheet.integrandValue(i, at: x), 0)
        }
        let (outlines, tops) = area(from: low, to: high, plane: plane, size: size, ends)
        // The edges at the ends that the graph shows, as high as the area there.
        var edges: [Shade.Edge] = []
        let axis = min(max(plane.point(0, 0, in: size).y, 0), size.height)
        for (end, value) in [(IntegralEnd.from, integral.from), (.to, integral.to)] {
            guard xs.contains(value) else { continue }
            let h = plane.point(value, 0, in: size).x
            let piece = outlines.indices.first { j in
                let edgeX = value == left ? tops[j].first!.x : tops[j].last!.x
                return abs(edgeX - h) < 2
            }
            var span = (axis, axis)
            var inside = axis + 1  // the middle of the area a few points inside the end
            if let j = piece {
                let n = tops[j].count
                let at = value == left ? 0 : n - 1
                let near = value == left ? min(3, n - 1) : max(n - 4, 0)
                let m = outlines[j].count
                span = (tops[j][at].y, outlines[j][m - 1 - at].y)
                inside = (tops[j][near].y + outlines[j][m - 1 - near].y) / 2
            }
            // Only what the graph shows, so that the handle is on the screen.
            let shown = { (y: CGFloat) in min(max(y, 0), size.height) }
            var edge = Shade.Edge(
                end: end, value: value, x: h, top: shown(min(span.0, span.1)),
                bottom: shown(max(span.0, span.1)),
                draggable: end == .from ? integral.fromDraggable : integral.toDraggable)
            var middle = (edge.top + edge.bottom) / 2
            if edge.bottom - edge.top < 44 {
                // Below the x axis, it hangs under the numbers there.
                let isOnAxis = abs(edge.bottom - axis) < 8
                middle = inside < middle ? edge.top - 20 : edge.bottom + (isOnAxis ? 33 : 20)
            }
            edge.setHandle(at: middle, size: size)
            edges.append(edge)
        }
        let between = integral.first != nil
        return Shade(
            id: entry.id, line: i, color: color, outlines: outlines,
            tops: between ? [] : tops, edges: edges)
    }

    /// The area between two curves, from x = `low` to x = `high`: closed outlines, one for each
    /// piece where both curves have values, and the first curve along each. `ends` gives the two
    /// curves at one x.
    static func area(
        from low: Double, to high: Double, plane: Plane, size: CGSize,
        _ ends: (Double) -> (Double, Double)
    ) -> (outlines: [[CGPoint]], tops: [[CGPoint]]) {
        // One x for each point across, and the ends themselves. Far outside the view, y is
        // clamped: Core Graphics draws badly with huge numbers.
        let count = max(2, Int(((high - low) * plane.scaleX).rounded()) + 1)
        let top = -10 * size.height
        let bottom = 11 * size.height
        var outlines: [[CGPoint]] = []
        var tops: [[CGPoint]] = []
        var upper: [CGPoint] = []
        var lower: [CGPoint] = []
        func close() {
            if upper.count > 1 {
                outlines.append(upper + lower.reversed())
                tops.append(upper)
            }
            upper = []
            lower = []
        }
        for k in 0..<count {
            let x = k == count - 1 ? high : low + (high - low) * Double(k) / Double(count - 1)
            let (a, b) = ends(x)
            guard a.isFinite && b.isFinite else {
                close()
                continue
            }
            var p = plane.point(x, a, in: size)
            var q = plane.point(x, b, in: size)
            p.y = min(max(p.y, top), bottom)
            q.y = min(max(q.y, top), bottom)
            upper.append(p)
            lower.append(q)
        }
        close()
        return (outlines, tops)
    }

    /// The shades from the back to the front, as they are drawn: that of the chosen line is in
    /// front of the others.
    func drawn(of model: SheetModel, plane: Plane, size: CGSize) -> [Shade] {
        var shades = shades(of: model, plane: plane, size: size)
        if let i = shades.firstIndex(where: { $0.id == model.selectedID }) {
            shades.append(shades.remove(at: i))
        }
        return shades
    }

    /// The shade whose area holds `p`: the one in front, if several do.
    func shade(at p: CGPoint, of model: SheetModel, plane: Plane, size: CGSize) -> Shade? {
        drawn(of: model, plane: plane, size: size).last { $0.path.contains(p) }
    }

    /// The edge that can be dragged at `p`, if one is at most `within` points beside it and not far
    /// above or below it: the one whose handle is under `p`, then the nearest, then the one in
    /// front.
    func edge(near p: CGPoint, of model: SheetModel, plane: Plane, size: CGSize, within: CGFloat)
        -> (shade: Shade, edge: Shade.Edge)?
    {
        var best: (shade: Shade, edge: Shade.Edge, rank: (Int, CGFloat))?
        for shade in drawn(of: model, plane: plane, size: size) {
            for edge in shade.edges where edge.draggable {
                let reach = edge.reach
                let distance = abs(p.x - edge.x)
                guard distance <= within, p.y >= reach.lowerBound - 6, p.y <= reach.upperBound + 6
                else { continue }
                let onHandle = edge.handle.insetBy(dx: -4, dy: -4).contains(p)
                let rank = (onHandle ? 1 : 0, -distance.rounded())
                if best.map({ rank >= $0.rank }) ?? true { best = (shade, edge, rank) }
            }
        }
        return best.map { ($0.shade, $0.edge) }
    }
}

/// The points that the graph marks: zeros, maxima, minima and crossings (calc_sheet_points). With a
/// chosen curve, its points, where it crosses the others, and the points whose labels a click has
/// fixed; with none, the points of all curves.
///
/// They are found for three times the width of the graph and kept while the graph moves within
/// that and its scale changes less than twice: a point stays where it is when the graph moves,
/// and only finer steps could find more.
@MainActor
final class PointCache: ObservableObject {
    /// Counts the clicks that fix or free a label, so that the graph is drawn again. Nothing else
    /// here is published: marks(of:) runs while the graph is drawn.
    @Published private(set) var revision = 0

    enum Kind: Int {
        case maximum, minimum, zero, crossing  // in the order of a title: "Minimum · Zero"

        var name: String {
            switch self {
            case .zero: return "Zero"
            case .maximum: return "Maximum"
            case .minimum: return "Minimum"
            case .crossing: return "Intersection"
            }
        }
    }

    struct Mark: Equatable {
        var x: Double
        var y: Double
        var kinds: [Kind]  // a minimum that touches the x axis is a zero too
        var id: Int  // of the line of the curve
        var otherID: Int?  // of the line of the other curve, at a crossing
        var color: Int?  // of the curve; nil at a crossing
        var exact = true  // no line of its curves has a decimal such as 2.5 (step 20)

        /// "Maximum", "Minimum · Zero"
        var title: String { kinds.map(\.name).joined(separator: " · ") }
        /// "(−1, 2)", "(√3, 0)", "(1/3, 4/27)": a decimal of at most 6 digits if it is exact, else
        /// the exact number if there is one, else 6 digits, as exact as a number someone reads off.
        var coordinates: String { "(\(text(x)), \(text(y)))" }

        private func text(_ value: Double) -> String {
            (exact ? Sheet.exactLabel(value) : nil) ?? NumberText.short(value, digits: 6)
        }
    }

    /// The label of a point, fixed by a click. It follows its point when a slider moves the curve.
    struct Pin {
        var id: Int
        var otherID: Int?
        var kind: Kind
        var x: Double
        var y: Double
    }

    private var key: (version: Int, chosen: Int?, scaleX: Double, scaleY: Double, size: CGSize)?
    private var covered: ClosedRange<Double> = 0...0
    private var found: [Mark] = []  // of the chosen curve and of the curves with fixed labels
    private(set) var pins: [Pin] = []

    /// The marks on the graph.
    func marks(of model: SheetModel, plane: Plane, size: CGSize) -> [Mark] {
        let xs = plane.xRange(in: size)
        let chosen = model.chosenCurve
        if key == nil || key?.version != model.version || key?.chosen != chosen
            || key?.size != size || !covered.contains(xs.lowerBound)
            || !covered.contains(xs.upperBound)
            || max(key!.scaleX / plane.scaleX, plane.scaleX / key!.scaleX) >= 2
            || max(key!.scaleY / plane.scaleY, plane.scaleY / key!.scaleY) >= 2
        {
            find(model, plane: plane, size: size, chosen: chosen)
        }
        guard let chosen else { return found }
        return found.filter { $0.id == chosen || $0.otherID == chosen || isPinned($0) }
    }

    private func find(_ model: SheetModel, plane: Plane, size: CGSize, chosen: Int?) {
        let xs = plane.xRange(in: size)
        let width = xs.upperBound - xs.lowerBound
        covered = (xs.lowerBound - width)...(xs.upperBound + width)
        key = (model.version, chosen, plane.scaleX, plane.scaleY, size)

        let count = min(model.entries.count, model.lines.count)
        let all = (0..<count).filter { model.lines[$0].hasFunction && !model.entries[$0].hidden }
        // A crossing is found with either of its curves; a pin keeps the first of them.
        let wanted = chosen.map { Set([$0] + pins.map(\.id)) }
        let points = model.sheet.points(
            of: wanted.map { ids in all.filter { ids.contains(model.entries[$0].id) } } ?? all,
            crossing: all, from: covered.lowerBound, to: covered.upperBound,
            count: min(max(Int(size.width * 1.5), 30), 3000),
            yScale: Double(size.height) / plane.scaleY)
        var marks: [Mark] = []
        for point in points where point.line < count && point.other < count {
            let crossing = point.kind == CalcPointIntersection
            let kind = PointCache.kind(point.kind)
            let entry = model.entries[point.line]
            let other = crossing ? model.entries[point.other].id : nil
            // Two kinds at one place are one mark: x^2 has a minimum and a zero at 0.
            if let same = marks.firstIndex(where: {
                $0.id == entry.id && $0.otherID == other && $0.x == point.x && $0.y == point.y
            }) {
                marks[same].kinds.append(kind)
                marks[same].kinds.sort { $0.rawValue < $1.rawValue }
                continue
            }
            let exact =
                !model.lines[point.line].decimal && !(crossing && model.lines[point.other].decimal)
            marks.append(
                Mark(
                    x: point.x, y: point.y, kinds: [kind], id: entry.id, otherID: other,
                    color: crossing ? nil : entry.color, exact: exact))
        }
        found = marks
        follow(marks, curves: Set(all.map { model.entries[$0].id }), within: width / 5)
    }

    /// The mark nearest to `p`, if one is at most `within` points away.
    func mark(near p: CGPoint, of model: SheetModel, plane: Plane, size: CGSize, within: CGFloat)
        -> Mark?
    {
        var best: (mark: Mark, distance: CGFloat)?
        for mark in marks(of: model, plane: plane, size: size) {
            let q = plane.point(mark.x, mark.y, in: size)
            let distance = hypot(q.x - p.x, q.y - p.y)
            if distance <= (best?.distance ?? within) { best = (mark, distance) }
        }
        return best?.mark
    }

    func isPinned(_ mark: Mark) -> Bool { pins.contains { PointCache.matches($0, mark) } }

    func togglePin(_ mark: Mark) {
        if let i = pins.firstIndex(where: { PointCache.matches($0, mark) }) {
            pins.remove(at: i)
        } else {
            pins.append(
                Pin(id: mark.id, otherID: mark.otherID, kind: mark.kinds[0], x: mark.x, y: mark.y))
        }
        revision += 1
    }

    /// Each label goes to the nearest point of its kind on its curve, which a slider may have
    /// moved; it goes away with its point, or with its curve. A label far outside the graph stays
    /// as it is: its point is looked for when the graph gets there.
    private func follow(_ marks: [Mark], curves: Set<Int>, within distance: Double) {
        pins = pins.compactMap { pin in
            guard curves.contains(pin.id), pin.otherID.map(curves.contains) ?? true else {
                return nil
            }
            guard covered.contains(pin.x) else { return pin }
            let near = marks.filter {
                $0.id == pin.id && $0.otherID == pin.otherID && $0.kinds.contains(pin.kind)
            }
            guard let nearest = near.min(by: { abs($0.x - pin.x) < abs($1.x - pin.x) }),
                abs(nearest.x - pin.x) <= distance
            else { return nil }
            var moved = pin
            moved.x = nearest.x
            moved.y = nearest.y
            return moved
        }
    }

    private static func matches(_ pin: Pin, _ mark: Mark) -> Bool {
        pin.id == mark.id && pin.otherID == mark.otherID && mark.kinds.contains(pin.kind)
            && pin.x == mark.x && pin.y == mark.y
    }

    private static func kind(_ kind: CalcPointKind) -> Kind {
        switch kind {
        case CalcPointMaximum: return .maximum
        case CalcPointMinimum: return .minimum
        case CalcPointIntersection: return .crossing
        default: return .zero
        }
    }
}

/// A dashed vertical line at a solution of an equation for x (step 20): one for x = 2, two for
/// x^2 = 2, and for sin(x) = 0 one at each kπ that the graph shows.
struct SolutionLine: Equatable {
    var id: Int  // of the line of the equation
    var color: Int
    var x: Double
    var exact: Bool  // the equation has no decimal such as 2.5, so x can be written exactly

    /// What the pointer on the line shows: "x = √2 ≈ 1.414214", "x = 2.5", "x ≈ 1.259921".
    var label: String {
        let decimal = NumberText.short(x, digits: 7)
        if exact, let form = Sheet.exactLabel(x), form != decimal {
            return "x = \(form) ≈ \(decimal)"
        }
        let read = Double(decimal.replacingOccurrences(of: NumberText.minus, with: "-"))
        let same = read.map { abs($0 - x) <= 1e-12 * abs(x) } ?? false
        return "x \(same ? "=" : "≈") \(decimal)"
    }

    /// The lines that the graph shows. A solution that comes again after each period has a line in
    /// each period, unless they would be closer than 4 points: then it has none.
    @MainActor
    static func lines(of model: SheetModel, plane: Plane, size: CGSize) -> [SolutionLine] {
        let xs = plane.xRange(in: size)
        var found: [SolutionLine] = []
        let count = min(model.entries.count, model.lines.count)
        for i in 0..<count where model.lines[i].hasSolutionLines && !model.entries[i].hidden {
            let line = model.lines[i]
            let entry = model.entries[i]
            for solution in line.solutions {
                var at: [Double] = []
                if solution.period > 0 {
                    guard solution.period * plane.scaleX >= 4 else { continue }
                    let first = ceil((xs.lowerBound - solution.value) / solution.period)
                    let last = floor((xs.upperBound - solution.value) / solution.period)
                    if first <= last {
                        at = stride(from: first, through: last, by: 1).map {
                            solution.value + $0 * solution.period
                        }
                    }
                } else if xs.contains(solution.value) {
                    at = [solution.value]
                }
                found += at.map {
                    SolutionLine(id: entry.id, color: entry.color ?? 0, x: $0, exact: !line.decimal)
                }
            }
        }
        return found
    }

    /// The line nearest to `p`, if one is at most `within` points away from it.
    @MainActor
    static func nearest(
        to p: CGPoint, of model: SheetModel, plane: Plane, size: CGSize, within: CGFloat
    ) -> SolutionLine? {
        var best: (line: SolutionLine, distance: CGFloat)?
        for line in lines(of: model, plane: plane, size: size) {
            let distance = abs(plane.point(line.x, 0, in: size).x - p.x)
            if distance <= (best?.distance ?? within) { best = (line, distance) }
        }
        return best?.line
    }
}

typealias GridSteps = (major: Double, minor: Double)

func gridSteps(_ place: AxisPlace) -> (x: GridSteps, y: GridSteps) {
    (
        gridSteps(scale: place.plane.scaleX, degrees: place.degrees, apart: place.apart),
        gridSteps(scale: place.plane.scaleY, apart: place.apart)
    )
}

/// The distance between grid lines for `scale` points per unit: 1, 2 or 5 times a power of ten,
/// at least `apart` points. The thin lines split a step in 5, or a step of 2 in 4. For angles in
/// degrees, it is 90, 180 and such.
func gridSteps(scale: Double, degrees: Bool = false, apart: Double = 90) -> GridSteps {
    let wanted = apart / scale
    if degrees && wanted > 10 {
        let steps = [(15.0, 5.0), (30, 10), (45, 15), (90, 30), (180, 45), (360, 90), (720, 180)]
        // These numbers are short, so they can be closer to each other.
        if let step = steps.first(where: { $0.0 * scale >= apart * 2 / 3 }) { return step }
    }
    let power = pow(10, floor(log10(wanted)))
    for m in [1.0, 2, 5] where m * power >= wanted * 0.999 {
        return (m * power, m * power / (m == 2 ? 4 : 5))
    }
    return (10 * power, 2 * power)
}

/// The multiples of `step` in `range`, at most `limit` of them.
func multiples(of step: Double, in range: ClosedRange<Double>, limit: Int = 2000) -> [Double] {
    guard step > 0, step.isFinite else { return [] }
    let first = ceil(range.lowerBound / step)
    let last = floor(range.upperBound / step)
    guard first <= last, last - first < Double(limit) else { return [] }
    return stride(from: first, through: last, by: 1).map { $0 * step }
}

/// Numbers as the graph writes them: a real minus sign, and 1.5 × 10⁻⁷ instead of 1.5e-07.
enum NumberText {
    static let minus = "\u{2212}"

    /// A label on an axis whose grid lines are `step` apart.
    static func axis(_ value: Double, step: Double) -> String {
        if abs(value) < step * 1e-6 { return "0" }
        let stepPower = Int(floor(log10(step) + 1e-9))
        let power = Int(floor(log10(abs(value)) + 1e-9))
        // 2 × 10⁶, but 1000001 and 5.00001: with a power of ten, so many digits would be longer.
        let digits = power - stepPower
        let isUsual = abs(value) < 1e6 && step >= 1e-4
        return isUsual || (digits > 3 && (-4..<12).contains(power))
            ? pretty(String(format: "%.*f", max(0, -stepPower), value))
            : pretty(String(format: "%.*e", max(0, digits), value))
    }

    /// A value with about `digits` significant digits: 1.301, −0.0425, 1.5 × 10²⁰.
    static func short(_ value: Double, digits: Int = 4) -> String {
        if value == 0 { return "0" }
        if value.isNaN { return "no value" }
        if value.isInfinite { return value > 0 ? "∞" : minus + "∞" }
        return pretty(String(format: "%.*g", digits, value))
    }

    /// "√2" or "−π/2" if there is such a form, unless the number comes from a decimal such as 2.5;
    /// otherwise with at most `digits` digits.
    static func exact(_ value: Double, unless decimal: Bool, digits: Int = 5) -> String {
        (decimal ? nil : Sheet.exactLabel(value)) ?? short(value, digits: digits)
    }

    /// An x under the pointer, as exact as one point on the screen at `scale` points per unit.
    static func coordinate(_ value: Double, scale: Double) -> String {
        let decimals = Int(ceil(log10(max(scale, 1))))
        if abs(value) >= 1e6 || decimals > 8 { return short(value, digits: 6) }
        return pretty(trimmed(String(format: "%.*f", decimals, value)))
    }

    /// Without zeros that say nothing: "3.70" → "3.7", "-0.00" → "0", "1.50e-07" → "1.5e-07".
    static func trimmed(_ text: String) -> String {
        let end = text.firstIndex(of: "e") ?? text.endIndex
        var digits = text[..<end]
        if digits.contains(".") {
            while digits.hasSuffix("0") { digits.removeLast() }
            if digits.hasSuffix(".") { digits.removeLast() }
        }
        return digits == "-0" ? "0" : String(digits + text[end...])
    }

    /// "-1.5e-07" → "−1.5 × 10⁻⁷", "1e+06" → "10⁶".
    static func pretty(_ text: String) -> String {
        var text = text
        if let e = text.firstIndex(where: { $0 == "e" || $0 == "E" }) {
            var mantissa = String(text[..<e])
            var exponent = String(text[text.index(after: e)...])
            var negative = false
            if exponent.hasPrefix("+") || exponent.hasPrefix("-") {
                negative = exponent.hasPrefix("-")
                exponent.removeFirst()
            }
            while exponent.count > 1 && exponent.hasPrefix("0") { exponent.removeFirst() }
            if mantissa.contains(".") {
                while mantissa.hasSuffix("0") { mantissa.removeLast() }
                if mantissa.hasSuffix(".") { mantissa.removeLast() }
            }
            let power = "10" + (negative ? "⁻" : "") + superscript(exponent)
            switch mantissa {
            case "1": text = power
            case "-1": text = "-" + power
            default: text = mantissa + " × " + power
            }
        }
        return text.replacingOccurrences(of: "-", with: minus)
    }

    private static func superscript(_ digits: String) -> String {
        let small = Array("⁰¹²³⁴⁵⁶⁷⁸⁹")
        return String(digits.map { $0.wholeNumberValue.map { small[$0] } ?? $0 })
    }
}
