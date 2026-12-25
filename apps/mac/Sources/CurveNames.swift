// Where the names of the curves go on the graph: beside their curves, where they cover no curve, no
// marked point and no other name.
import CoreGraphics

/// Finds a place for each name. While the graph moves, a name stays beside the same point of its
/// curve, until something is in its way there.
@MainActor
final class NamePlaces {
    struct Name {
        var curve: CurveCache.Curve
        var size: CGSize
    }

    private enum Side: CaseIterable {
        case aboveRight, belowRight, aboveLeft, belowLeft
    }
    private struct Place {
        var x: Double  // of the point of the curve that the name is beside
        var side: Side
        var gap: CGFloat  // between the name and that point
    }
    private var last: [Int: Place] = [:]  // for each line
    /// Where the names are now, for each line: a name without a free place is left out.
    private(set) var frames: [Int: CGRect] = [:]

    private static let gaps: [CGFloat] = [8, 3]  // 3 only if there is no free place with 8
    private static let step = 8  // points of the curve from one place that is tried to the next
    // Squares of 4 points that may have something on them under a name:
    private static let mostCovered = 6  // if there is no free place
    private static let fewCovered = 3  // while it stays: it does not jump away for a trifle

    /// The first names choose first. `others` is what else no name should cover.
    func place(
        _ names: [Name], curves: [CurveCache.Curve], others: [CGRect], plane: Plane, size: CGSize
    ) {
        let covered = Covered(size: size, curves: curves, others: others)
        let view = CGRect(origin: .zero, size: size).insetBy(dx: 10, dy: 10)
        var taken: [CGRect] = []
        frames = [:]
        for name in names {
            var best: (place: Place, frame: CGRect, covered: Int)?
            /// Whether nothing better has to be looked for.
            func look(at p: CGPoint, _ side: Side, _ gap: CGFloat) -> Bool {
                let frame = NamePlaces.frame(name.size, at: p, side, gap)
                guard view.contains(frame), !taken.contains(where: { $0.intersects(frame) }) else {
                    return false
                }
                let count = covered.count(in: frame)
                if count < best?.covered ?? NamePlaces.mostCovered + 1 {
                    let place = Place(x: plane.x(at: p.x, in: size), side: side, gap: gap)
                    best = (place, frame, count)
                }
                return count == 0
            }
            let curve = name.curve
            if let old = last[curve.id],
                let point = curve.point(at: plane.point(old.x, 0, in: size).x)
            {
                _ = look(at: point, old.side, old.gap)
            }
            let kept = best
            if kept?.covered ?? .max > NamePlaces.fewCovered {
                best = nil
                search: for gap in NamePlaces.gaps {
                    for piece in curve.pieces.reversed() {  // from the right
                        for i in stride(from: piece.count - 1, through: 0, by: -NamePlaces.step) {
                            for side in Side.allCases where look(at: piece[i], side, gap) {
                                break search
                            }
                        }
                    }
                }
                if let kept, best?.covered != 0 { best = kept }
            }
            last[curve.id] = best?.place
            guard let frame = best?.frame else { continue }
            frames[curve.id] = frame
            taken.append(frame.insetBy(dx: -6, dy: -4))
        }
        let shown = Set(names.map(\.curve.id))
        last = last.filter { shown.contains($0.key) }
    }

    private static func frame(
        _ size: CGSize, at p: CGPoint, _ side: Side, _ gap: CGFloat
    ) -> CGRect {
        let right = side == .aboveRight || side == .belowRight
        let above = side == .aboveRight || side == .aboveLeft
        return CGRect(
            x: right ? p.x + gap : p.x - gap - size.width,
            y: above ? p.y - gap - size.height : p.y + gap, width: size.width, height: size.height)
    }
}

/// What is on the graph already, in squares of 4 points.
private struct Covered {
    private static let side: CGFloat = 4
    private let columns: Int
    private let rows: Int
    /// For each corner of a square, how many squares above it and to the left have something on
    /// them: with four of these numbers, it takes no time to count those in a frame.
    private var sums: [Int32]

    init(size: CGSize, curves: [CurveCache.Curve], others: [CGRect]) {
        columns = Int(size.width / Covered.side) + 1
        rows = Int(size.height / Covered.side) + 1
        sums = [Int32](repeating: 0, count: (columns + 1) * (rows + 1))
        for curve in curves {
            for piece in curve.pieces {
                for (a, b) in zip(piece, piece.dropFirst()) {
                    cover(
                        CGRect(x: a.x, y: min(a.y, b.y), width: b.x - a.x, height: abs(a.y - b.y))
                            .insetBy(dx: -1, dy: -1.5))
                }
            }
        }
        for rect in others { cover(rect) }
        for row in 1...rows {
            var inRow: Int32 = 0
            for column in 1...columns {
                let i = row * (columns + 1) + column
                inRow += sums[i]
                sums[i] = sums[i - columns - 1] + inRow
            }
        }
    }

    private func squares(_ rect: CGRect) -> (columns: Range<Int>, rows: Range<Int>) {
        func range(_ from: CGFloat, _ to: CGFloat, _ count: Int) -> Range<Int> {
            let most = CGFloat(count) * Covered.side
            let first = Int(max(0, min(from, most)) / Covered.side)
            let last = Int((max(0, min(to, most)) / Covered.side).rounded(.up))
            return first..<max(first, last)
        }
        return (range(rect.minX, rect.maxX, columns), range(rect.minY, rect.maxY, rows))
    }

    private mutating func cover(_ rect: CGRect) {
        let found = squares(rect)
        for row in found.rows {
            for column in found.columns { sums[(row + 1) * (columns + 1) + column + 1] = 1 }
        }
    }

    func count(in frame: CGRect) -> Int {
        let found = squares(frame)
        func sum(_ row: Int, _ column: Int) -> Int { Int(sums[row * (columns + 1) + column]) }
        return sum(found.rows.upperBound, found.columns.upperBound)
            - sum(found.rows.lowerBound, found.columns.upperBound)
            - sum(found.rows.upperBound, found.columns.lowerBound)
            + sum(found.rows.lowerBound, found.columns.lowerBound)
    }
}

extension CurveCache.Curve {
    /// The point of the curve at `x` on the screen; nil where it has none.
    fileprivate func point(at x: CGFloat) -> CGPoint? {
        guard let piece = pieces.last(where: { $0[0].x <= x + 0.5 }),
            piece[piece.count - 1].x >= x - 0.5
        else { return nil }
        var low = 0
        var high = piece.count - 1
        while low < high {
            let middle = (low + high) / 2
            if piece[middle].x < x { low = middle + 1 } else { high = middle }
        }
        return piece[low]
    }
}
