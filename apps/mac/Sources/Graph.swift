// What the graph shows and where: the part of the plane, the curves in points on the screen, the
// grid, and numbers written for the axes and for the value under the pointer.
import CalcSheetC
import CoreGraphics
import Foundation

/// The part of the plane that the graph shows: the point in its middle, and how many points on the
/// screen one unit takes, for x and for y separately.
struct Plane: Equatable, Codable {
    static let standardScale = 72.0
    static let scales = 1e-6...1e9
    static let farthest = 1e12  // the middle stays within this distance of the origin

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
        var factor = min(factor, Plane.scales.upperBound / max(scaleX, scaleY))
        factor = max(factor, Plane.scales.lowerBound / min(scaleX, scaleY))
        let dx = p.x - size.width / 2
        let dy = p.y - size.height / 2
        centerX += dx / scaleX - dx / (scaleX * factor)
        centerY -= dy / scaleY - dy / (scaleY * factor)
        scaleX *= factor
        scaleY *= factor
        clamp()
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
        func limit(_ scale: inout Double) {
            if !scale.isFinite || scale <= 0 { scale = Plane.standardScale }
            scale = min(max(scale, Plane.scales.lowerBound), Plane.scales.upperBound)
        }
        func limit(center: inout Double) {
            if !center.isFinite { center = 0 }
            center = min(max(center, -Plane.farthest), Plane.farthest)
        }
        limit(&scaleX)
        limit(&scaleY)
        limit(center: &centerX)
        limit(center: &centerY)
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
        didSet { if plane != oldValue { changed?() } }
    }
    var changed: (() -> Void)?
}

/// Where the pointer is over the graph, in points from the top left; nil when it is not there.
@MainActor
final class Hover: ObservableObject {
    @Published var location: CGPoint?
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
    }

    private var key: (version: Int, plane: Plane, size: CGSize)?
    private var cached: [Curve] = []

    func curves(of model: SheetModel, plane: Plane, size: CGSize) -> [Curve] {
        if let key, key.version == model.version, key.plane == plane, key.size == size {
            return cached
        }
        let xs = plane.xRange(in: size)
        let ys = plane.yRange(in: size)
        let count = max(2, Int(size.width.rounded()) + 1)  // one point for each point across
        let smallestJump = (ys.upperBound - ys.lowerBound) / 50
        // Far outside the view, y is clamped: Core Graphics draws badly with huge numbers.
        let top = -10 * size.height
        let bottom = 11 * size.height
        var curves: [Curve] = []
        for (i, line) in model.lines.enumerated() where line.hasCurve {
            var pieces: [[CGPoint]] = []
            var piece: [CGPoint] = []
            let points = model.sheet.curve(
                i, from: xs.lowerBound, to: xs.upperBound, count: count,
                smallestJump: smallestJump)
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
            let entry = model.entries[i]
            curves.append(Curve(id: entry.id, line: i, color: entry.color ?? 0, pieces: pieces))
        }
        key = (model.version, plane, size)
        cached = curves
        return curves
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

/// The distance between grid lines for `scale` points per unit: 1, 2 or 5 times a power of ten,
/// at least 90 points apart. The thin lines split a step in 5, or a step of 2 in 4.
func gridSteps(scale: Double) -> (major: Double, minor: Double) {
    let wanted = 90 / scale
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
        if abs(value) >= 1e6 || step < 1e-4 {
            let power = Int(floor(log10(abs(value)) + 1e-9))
            return pretty(String(format: "%.*e", max(0, power - stepPower), value))
        }
        return pretty(String(format: "%.*f", max(0, -stepPower), value))
    }

    /// A value with about `digits` significant digits: 1.301, −0.0425, 1.5 × 10²⁰.
    static func short(_ value: Double, digits: Int = 4) -> String {
        if value == 0 { return "0" }
        if value.isNaN { return "no value" }
        if value.isInfinite { return value > 0 ? "∞" : minus + "∞" }
        return pretty(String(format: "%.*g", digits, value))
    }

    /// An x under the pointer, as exact as one point on the screen at `scale` points per unit.
    static func coordinate(_ value: Double, scale: Double) -> String {
        let decimals = Int(ceil(log10(max(scale, 1))))
        if abs(value) >= 1e6 || decimals > 8 { return short(value, digits: 6) }
        var text = String(format: "%.*f", decimals, value)
        if text.contains(".") {
            while text.hasSuffix("0") { text.removeLast() }
            if text.hasSuffix(".") { text.removeLast() }
        }
        if text == "-0" { text = "0" }
        return pretty(text)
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
