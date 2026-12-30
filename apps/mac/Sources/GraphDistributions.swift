// What the graph shows of random variables (docs/07-mac-app.md, section 3, step 23): the bars of
// X ~ B(10, 1/4), which those of a histogram look like, and the part of a curve or of the bars that
// a P( ) is about, with edges to drag. The curve of X ~ N(100, 15) is one of the curves in
// Graph.swift. GraphView.swift draws them.
import CalcSheetC
import CoreGraphics
import Foundation

extension SheetModel {
    /// The random variable whose curve or bars the graph draws for line `i`: that of
    /// X ~ N(100, 15), or of P(Z > 1.96) where no line says what Z is.
    func drawnVariable(_ i: Int) -> RandomVariable? {
        guard let line = lines[safe: i], entries[safe: i]?.hidden == false else { return nil }
        if let distribution = line.distribution {
            return RandomVariable(name: line.name, distribution: distribution)
        }
        guard let probability = line.probability, probability.line == nil else { return nil }
        return probability.variable
    }

    /// The line of the P( ) that the graph shades. There is only one at a time (`shade`).
    var shadedLine: Int? {
        lines.indices.first { lines[$0].probability != nil && entries[safe: $0]?.hidden == false }
    }
}

/// The bars of a random variable that has only whole numbers: one for each, as high as its
/// probability. Or those of a histogram.
struct Bars {
    struct Bar {
        var k: Double  // its number; in a histogram, which one it is
        var frame: CGRect
    }

    var id: Int  // of the line
    var line: Int  // where it is in the sheet
    var color: Int
    var variable: RandomVariable?  // or it is a histogram:
    private(set) var histogram: HistogramInfo?
    /// The P( ) that is shaded, if it is about this variable: the bars outside of it are pale.
    var part: ProbabilityInfo?
    private(set) var bars: [Bar]  // that can be seen, from left to right
    /// They would be narrower than 4 points. Then there is one for each point across, and all of
    /// them have one outline.
    let areNarrow: Bool

    /// `onlyPart`: the bars outside of the shaded part are left out.
    init(
        id: Int, line: Int, color: Int, variable: RandomVariable, part: ProbabilityInfo? = nil,
        onlyPart: Bool = false, plane: Plane, size: CGSize
    ) {
        (self.id, self.line, self.color) = (id, line, color)
        (self.variable, self.part) = (variable, part)
        areNarrow = plane.scaleX < 4
        let distribution = variable.distribution
        func bar(_ k: Double, from left: CGFloat, to right: CGFloat) -> Bar? {
            if onlyPart && part?.contains(k) != true { return nil }
            return Bars.bar(
                k, as: distribution.density(at: k), from: left, to: right, plane: plane, size: size)
        }
        let xs = plane.xRange(in: size)
        if areNarrow {
            bars = (0..<max(0, Int(size.width))).compactMap { h in
                let k = plane.x(at: Double(h) + 0.5, in: size).rounded()
                return bar(k, from: CGFloat(h), to: CGFloat(h) + 1)
            }
        } else {
            let gap = min(1.5, plane.scaleX * 0.08)  // on each side
            bars = multiples(of: 1, in: xs.lowerBound - 0.5...xs.upperBound + 0.5).compactMap { k in
                bar(
                    k, from: plane.point(k - 0.5, 0, in: size).x + gap,
                    to: plane.point(k + 0.5, 0, in: size).x - gap)
            }
        }
    }

    init(
        id: Int, line: Int, color: Int, histogram: HistogramInfo, plane: Plane, size: CGSize
    ) {
        (self.id, self.line, self.color, self.histogram) = (id, line, color, histogram)
        let width = histogram.width * plane.scaleX
        areNarrow = width < 4
        let gap = areNarrow ? 0 : min(1.5, width * 0.08)
        let start = { (k: Int) in plane.point(histogram.start(of: k), 0, in: size).x }
        bars = histogram.bars.indices.compactMap { k in
            let (left, right) = (start(k) + gap, start(k + 1) - gap)
            guard right > 0, left < size.width else { return nil }
            return Bars.bar(
                Double(k), as: histogram.bars[k], from: max(left, -20),
                to: min(right, size.width + 20), plane: plane, size: size)
        }
    }

    /// Nil for one that cannot be seen.
    private static func bar(
        _ k: Double, as value: Double, from left: CGFloat, to right: CGFloat, plane: Plane,
        size: CGSize
    ) -> Bar? {
        let axis = plane.point(0, 0, in: size).y
        // Far outside of the graph they are cut off: Core Graphics draws badly with huge numbers.
        let shown = { (y: CGFloat) in min(max(y, -20), size.height + 20) }
        let height = value * plane.scaleY
        guard height >= 0.25 else { return nil }
        let (top, bottom) = (shown(axis - max(1, height)), shown(axis))
        guard top < bottom else { return nil }
        return Bar(k: k, frame: CGRect(x: left, y: top, width: right - left, height: bottom - top))
    }

    /// Whether the P( ) that is shaded is about this bar; without one, all bars are the same.
    func isInPart(_ bar: Bar) -> Bool { part?.contains(bar.k) ?? true }

    /// The bar at `p`, or just under it: the low ones are easy to miss.
    func bar(at p: CGPoint) -> Bar? {
        let gap = areNarrow ? 0 : 1.5  // where there is one between two bars, it belongs to both
        return bars.first {
            let frame = $0.frame.insetBy(dx: -gap, dy: 0)
            return frame.minX <= p.x && p.x < frame.maxX && frame.minY - 12 <= p.y
                && p.y <= frame.maxY + 8
        }
    }

    /// "P(X = 3) = 0.2502822876", "P(X ≤ 3) = …", "P(X ≥ 3) = …"; or "5 ≤ v < 10" and
    /// "3 of 24 numbers".
    func card(of bar: Bar, in sheet: Sheet) -> [String] {
        if let histogram, let count = histogram.bars[safe: Int(bar.k)] {
            let (some, all) = (
                NumberText.short(count, digits: 10), NumberText.short(histogram.count, digits: 10)
            )
            return [
                sheet.barText(line, Int(bar.k)),
                "\(some) of \(all) number" + (histogram.count == 1 ? "" : "s"),
            ]
        }
        return [.equal(bar.k), .below(bar.k, orEqual: true), .above(bar.k, orEqual: true)]
            .compactMap { variable?.text($0) }
    }
}

/// The bars for each sheet, plane and size, as CurveCache keeps the curves.
@MainActor
final class BarCache {
    private var key: (version: Int, plane: Plane, size: CGSize)?
    private var cached: [Bars] = []

    func bars(of model: SheetModel, plane: Plane, size: CGSize) -> [Bars] {
        if let key, key.version == model.version, key.plane == plane, key.size == size {
            return cached
        }
        key = (model.version, plane, size)
        let shaded = model.shadedLine
        let part = shaded.flatMap { model.lines[$0].probability }
        cached = model.entries.indices.compactMap { i in
            let entry = model.entries[i]
            if let variable = model.drawnVariable(i), variable.distribution.isDiscrete {
                return Bars(
                    id: entry.id, line: i, color: entry.color ?? 0, variable: variable,
                    part: part?.line == i ? part : nil, plane: plane, size: size)
            }
            if let histogram = model.lines[i].histogram, !entry.hidden {
                return Bars(
                    id: entry.id, line: i, color: entry.color ?? 0, histogram: histogram,
                    plane: plane, size: size)
            }
            // The line of X is hidden, but not the P( ) about it.
            guard i == shaded, let part, part.distribution.isDiscrete, let x = part.line,
                model.entries[safe: x]?.hidden == true
            else { return nil }
            return Bars(
                id: entry.id, line: i, color: entry.color ?? 0, variable: part.variable,
                part: part, onlyPart: true, plane: plane, size: size)
        }
        return cached
    }

    /// The bar at `p`, of the line in front if several have one there.
    func bar(at p: CGPoint, of model: SheetModel, plane: Plane, size: CGSize)
        -> (bars: Bars, bar: Bars.Bar)?
    {
        let all = bars(of: model, plane: plane, size: size)
        for bars in all.filter({ $0.id == model.selectedID }) + all.reversed() {
            if let bar = bars.bar(at: p) { return (bars, bar) }
        }
        return nil
    }
}

extension Distribution {
    /// The smallest and the largest whole number that a discrete one can have
    fileprivate var numbers: ClosedRange<Double> {
        switch kind {
        case CalcBinomial: return 0...max(0, first)
        case CalcGeometric: return 1...Double.infinity
        default: return 0...Double.infinity
        }
    }
}

extension ProbabilityInfo {
    /// Where the edge of the shaded part is: at the number itself, or beside the last bar that is
    /// in it.
    func edge(_ end: IntegralEnd) -> Double {
        let value = end == .from ? event.from : event.to
        guard distribution.isDiscrete else { return value }
        return end == .from
            ? (event.withFrom ? value.rounded(.up) : value.rounded(.down) + 1) - 0.5
            : (event.withTo ? value.rounded(.down) : value.rounded(.up) - 1) + 0.5
    }

    /// Where both edges are at one place, the one that can go to x from there: neither can go past
    /// the other. Nil if they are not.
    func end(toward x: Double) -> IntegralEnd? {
        guard edge(.from) == edge(.to), fromDraggable && toDraggable, !event.exactly else {
            return nil
        }
        return x < edge(.from) ? .from : .to
    }

    /// The number to write for an end whose edge is dragged to x. It stops at the other edge.
    /// `stops`: other places where it stops, as for an integral (SheetModel.edgeText).
    @MainActor func numberText(
        of end: IntegralEnd, at x: Double, stops: [Double], scale: Double
    ) -> String {
        let isFrom = end == .from
        let other = edge(isFrom ? .to : .from)
        var x = x
        if !event.exactly { x = isFrom ? min(x, other) : max(x, other) }
        guard distribution.isDiscrete else {
            var stops = stops
            if other.isFinite && !event.exactly { stops.append(other) }
            if distribution.kind == CalcNormal {  // the mean ± 0, 1, 2 and 3 standard deviations
                stops += (-3...3).map { distribution.first + Double($0) * distribution.second }
                    .filter { Double(String(format: "%.6g", $0)) == $0 }
            }
            return SheetModel.edgeText(x, stops: stops, scale: scale)
        }
        let numbers = distribution.numbers
        let edge = min(
            max(x.rounded(.down) + 0.5, numbers.lowerBound - 0.5), numbers.upperBound + 0.5)
        var number: Double
        if isFrom {
            number = event.withFrom ? edge + 0.5 : edge - 0.5
        } else {
            number = event.withTo ? edge - 0.5 : edge + 0.5
        }
        if event.exactly { number = min(max(number, numbers.lowerBound), numbers.upperBound) }
        return NumberText.trimmed(String(format: "%.0f", number))
    }
}

extension ShadeCache {
    /// What is shaded for a P( ): the area under the curve, or for bars, which are dark there
    /// (`Bars.part`), only the edges.
    static func shade(
        of probability: ProbabilityInfo, line i: Int, id: Int, color: Int, plane: Plane,
        size: CGSize
    ) -> Shade {
        let distribution = probability.distribution
        let event = probability.event
        let xs = plane.xRange(in: size)
        var shade = Shade(
            id: id, line: i, color: color, outlines: [], tops: [], edges: [],
            probability: probability)
        if !distribution.isDiscrete {
            let parts =
                probability.outside
                ? [(-Double.infinity, event.from), (event.to, Double.infinity)]
                : [(event.from, event.to)]
            for (from, to) in parts {
                let (low, high) = (max(from, xs.lowerBound), min(to, xs.upperBound))
                guard low < high else { continue }
                let area = area(from: low, to: high, plane: plane, size: size) {
                    (distribution.density(at: $0), 0)
                }
                shade.outlines += area.outlines
                shade.tops += area.tops
            }
        }
        let axis = plane.point(0, 0, in: size).y
        let shown = { (y: CGFloat) in min(max(y, 0), size.height) }
        for end in [IntegralEnd.from, .to] {
            let value = end == .from ? event.from : event.to
            let at = probability.edge(end)
            guard value.isFinite, xs.contains(at) else { continue }
            if end == .to && event.exactly && !distribution.isDiscrete { continue }  // the same one
            // As high as the curve just inside of the part, where it may jump, or as the higher
            // one of the two bars beside the edge
            let inward = (end == .from) != probability.outside ? 1.0 : -1.0
            let beside =
                distribution.isDiscrete
                ? [at - 0.5, at + 0.5] : [at, at + inward * 1e-9 * max(1, abs(at))]
            let height = beside.map { distribution.density(at: $0) }.max() ?? 0
            var edge = Shade.Edge(
                end: end, value: value, x: plane.point(at, 0, in: size).x,
                top: shown(axis - height * plane.scaleY), bottom: shown(axis),
                draggable: end == .from ? probability.fromDraggable : probability.toDraggable)
            // On a short edge the handle stands on top of it.
            let middle =
                edge.bottom - edge.top < 44 ? edge.top - 20 : (edge.top + edge.bottom) / 2
            edge.setHandle(at: middle, size: size)
            shade.edges.append(edge)
        }
        return shade
    }
}
