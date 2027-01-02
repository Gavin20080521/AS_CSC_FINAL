// Formulas set the way a textbook sets them: fractions stacked, powers raised, roots with a sign.
// libs/sheet says what the formula is: a result (Formula), or a line as it is typed (TypedRow).
// This file only places and draws it, in the STIX Two fonts that come with macOS.
import AppKit
import SwiftUI

/// A formula placed for drawing: its width, how far it reaches above and below the baseline, and
/// how to draw it with the start of its baseline at a point.
struct Box {
    var width: CGFloat
    var ascent: CGFloat
    var descent: CGFloat
    var draw: (CGContext, CGPoint) -> Void
    /// Where the cursor can be in it, if it is a line as it is typed.
    var stops: [Stop] = []

    var height: CGFloat { ascent + descent }

    /// A smaller one, to look at only: it has no stops.
    func scaled(by factor: CGFloat) -> Box {
        Box(width: width * factor, ascent: ascent * factor, descent: descent * factor) { cg, p in
            cg.saveGState()
            cg.translateBy(x: p.x, y: p.y)
            cg.scaleBy(x: factor, y: factor)
            draw(cg, .zero)
            cg.restoreGState()
        }
    }

    /// The stops, for a box that has this one in it at a point.
    fileprivate func stops(at p: CGPoint) -> [Stop] {
        stops.map { stop in
            var moved = stop
            moved.x += p.x
            moved.y += p.y
            return moved
        }
    }
}

/// A place where the cursor can be in a line.
struct Stop: Equatable {
    var place: Int  // its number, as in TypedItem.place
    var row: Int  // the first place of the row that it is in, so stops of one row have the same
    var isInPart = true  // the row is a part of something, such as a denominator
    var x: CGFloat  // from the start of the baseline of the line; y is down
    var y: CGFloat  // the baseline of its row
    var size: CGFloat  // of the letters of its row
    var ascent: CGFloat  // of its row
    var descent: CGFloat
}

/// The colors of a formula.
struct FormulaStyle: Equatable {
    var ink: CGColor
    var quiet: CGColor  // a ) that is not typed yet
    var wrong: CGColor  // a sign without a meaning, and the part of a line that is wrong
    var emptyBox: CGColor
    var wrongPart: Range<Int>?  // of a line as it is typed: where that part is, in bytes

    init(ink: CGColor) {
        self.ink = ink
        quiet = ink
        wrong = ink
        emptyBox = ink
    }

    init(_ theme: Theme) {
        ink = theme.inkCG
        quiet = theme.unfinishedCG
        wrong = theme.badCG
        emptyBox = theme.emptyBoxCG
    }

    /// The colors for an item, and for what is in it: all of it is wrong, or only a part of it, or
    /// nothing.
    func style(of item: TypedItem) -> FormulaStyle {
        guard let part = wrongPart, part.overlaps(item.bytes) || item.bytes.isEmpty else {
            return self
        }
        let inside =
            item.bytes.isEmpty
            ? part.lowerBound < item.bytes.lowerBound && item.bytes.lowerBound < part.upperBound
            : part.lowerBound <= item.bytes.lowerBound && item.bytes.upperBound <= part.upperBound
        guard inside else { return self }
        var style = self
        style.ink = wrong
        style.quiet = wrong
        style.wrongPart = nil
        return style
    }
}

struct FormulaLayout {
    /// The size of the letters of the whole formula. Those of its exponents are smaller, but not
    /// too small to read.
    let base: CGFloat
    let style: FormulaStyle

    /// How much room the letters of a line have above and below the baseline, for size 1. With
    /// that, the line does not move when an exponent is typed.
    static let lineAscent: CGFloat = 0.96
    static let lineDescent: CGFloat = 0.34

    /// A result, or a label on the graph.
    static func box(_ formula: Formula, size: CGFloat, color: CGColor) -> Box {
        FormulaLayout(base: size, style: FormulaStyle(ink: color)).box(formula, size)
    }

    /// A line as it is typed, with its stops.
    static func box(_ line: TypedRow, size: CGFloat, style: FormulaStyle) -> Box {
        FormulaLayout(base: size, style: style).line(line, size)
    }

    /// Formulas one below the other, behind a brace: the numbers that solve a system.
    static func system(_ rows: [Formula], size: CGFloat, color: CGColor) -> Box {
        let layout = FormulaLayout(base: size, style: FormulaStyle(ink: color))
        return layout.system(rows.map { layout.box($0, size) }, size)
    }

    // MARK: Results

    private func box(_ formula: Formula, _ size: CGFloat) -> Box {
        let parts = formula.parts
        switch formula.kind {
        case .number, .function, .text:  // text: words, as in "No solution"
            return upright(formula.text, size)
        case .name:
            return padded(italic(formula.text, size), size * 0.03, size * 0.03)
        case .operatorSign:
            let pad = operatorPad(formula.text, size)
            return padded(upright(formula.text, size), pad, pad)
        case .space:
            return Box(width: size * 0.17, ascent: 0, descent: 0) { _, _ in }
        case .power where parts.count == 2:
            let base = box(parts[0], size)
            let raised = exponent(box(parts[1], smaller(size)), over: base.ascent, size)
            return join([base, padded(raised, size * 0.03, 0)])
        case .subscripted where parts.count == 2:
            return join([
                box(parts[0], size), padded(lowered(box(parts[1], size * 0.7), size), 0, 0),
            ])
        case .fraction where parts.count == 2:
            let inner = fractionSize(size)
            return fraction(box(parts[0], inner), box(parts[1], inner), size)
        case .root where !parts.isEmpty:
            return root(
                box(parts[0], size), index: parts.count > 1 ? box(parts[1], indexSize(size)) : nil,
                size)
        case .choice where parts.count == 2:
            return choice(formula.text, size) { box(parts[$0], $1) }
        case .parentheses where !parts.isEmpty:
            return parentheses(box(parts[0], size), size, closing: style.ink)
        case .brackets where !parts.isEmpty:
            return brackets(box(parts[0], size), size, closing: style.ink)
        case .absolute where !parts.isEmpty:
            return bars(box(parts[0], size), size, closing: style.ink)
        case .integral where parts.count == 4:
            let small = smaller(size)
            return integral(
                lower: box(parts[0], small), upper: box(parts[1], small), box(parts[2], size),
                over: box(parts[3], size), size)
        case .system:
            return system(parts.map { box($0, size) }, size)
        case .lines:
            return lines(parts.map { box($0, size) }, size)
        case .matrix where !parts.isEmpty:
            return matrix(parts.map { box($0, size) }, formula.text, size, closing: style.ink)
        default:  // a row, or a part missing (which libs/sheet never sends)
            return join(parts.map { box($0, size) })
        }
    }

    // MARK: A line as it is typed

    /// All of it, or the equations of a system, each in a row of its own.
    private func line(_ line: TypedRow, _ size: CGFloat) -> Box {
        let ends = line.items.indices.filter { line.items[$0].kind == .nextRow }
        guard !ends.isEmpty else { return row(line, size, role: .line) }
        var rows: [Box] = []
        var start = 0
        for end in ends + [line.items.count] {
            let equation = TypedRow(
                items: Array(line.items[start..<end]),
                end: end < line.items.count ? line.items[end].place : line.end,
                afterResult: start == 0 && line.afterResult)
            rows.append(row(equation, size, role: .equation))
            start = end + 1
        }
        return system(rows, size)
    }

    private enum RowRole {
        case line, equation  // of a system
        case part, allInParentheses
    }

    private func row(_ row: TypedRow, _ size: CGFloat, role: RowRole = .part) -> Box {
        let first = row.items.first?.place ?? row.end
        let isInPart = role != .line && role != .equation
        if row.items.isEmpty && !row.afterResult && role != .line {
            return emptyBox(first, size, isInPart: isInPart)
        }

        var boxes: [(box: Box, x: CGFloat)] = []
        var edges: [CGFloat] = []  // where the cursor is before each item, and behind the last
        var x: CGFloat = 0
        if row.afterResult {
            let ans = upright("Ans", size, color: style.quiet)
            boxes.append((ans, 0))
            x = ans.width + (row.items.first?.kind == .operatorSign ? 0 : size * 0.16)
        }
        for i in row.items.indices {
            let item = FormulaLayout(base: base, style: style.style(of: row.items[i]))
                .box(
                    row.items[i], over: boxes.last?.box.ascent, size,
                    inParentheses: role == .allInParentheses && row.items.count == 1)
            var (before, after) = gaps(row.items, i, size)
            if i == 0 && !row.afterResult { before = 0 }
            if i == row.items.count - 1 && row.items[i].kind == .upright { after = size * 0.03 }
            edges.append(x + before / 2)
            x += before
            boxes.append((item, x))
            x += item.width + after
        }
        edges.append(x + (boxes.isEmpty ? 0 : size * 0.05))  // not on the last letter

        // At least as tall as letters, so that a row stays where it is while it is typed.
        let ascent = boxes.map(\.box.ascent).reduce(size * 0.74, max)
        let descent = boxes.map(\.box.descent).reduce(size * 0.22, max)
        let places = row.items.map(\.place) + [row.end]
        var stops = zip(places, edges).map { place, x in
            Stop(
                place: place, row: first, isInPart: isInPart, x: x, y: 0, size: size,
                ascent: ascent, descent: descent)
        }
        for (box, x) in boxes { stops += box.stops(at: CGPoint(x: x, y: 0)) }
        return Box(
            width: x, ascent: ascent, descent: descent,
            draw: { cg, p in
                for (box, x) in boxes { box.draw(cg, CGPoint(x: p.x + x, y: p.y)) }
            }, stops: stops)
    }

    private func box(
        _ item: TypedItem, over ascent: CGFloat?, _ size: CGFloat, inParentheses: Bool
    ) -> Box {
        let rows = item.rows
        switch item.kind {
        case .letter, .word:
            return italic(item.text, size)
        case .lowered:
            let digit = item.text.first?.isNumber ?? false
            let letter = digit ? upright(item.text, size * 0.7) : italic(item.text, size * 0.7)
            return lowered(letter, size)
        case .wrong:
            return upright(item.text, size, color: style.wrong)
        case .fraction where rows.count == 2:
            let inner = fractionSize(size)
            return fraction(row(rows[0], inner), row(rows[1], inner), size)
        case .power where rows.count == 1:
            return exponent(row(rows[0], smaller(size)), over: ascent ?? size * 0.74, size)
        case .root where !rows.isEmpty:
            let index =
                rows.count > 1
                ? row(rows[1], indexSize(size))
                : item.text.isEmpty ? nil : upright(item.text, indexSize(size))
            return root(row(rows[0], size), index: index, size)
        case .choice where rows.count == 2:
            return choice(item.text, size, inParentheses: inParentheses) { row(rows[$0], $1) }
        case .parentheses where !rows.isEmpty, .brackets where !rows.isEmpty:
            var inside: [Box] = []
            for (k, part) in rows.enumerated() {
                if k > 0 { inside.append(padded(upright(",", size), 0, size * 0.22)) }
                // f() has nothing between its parentheses, so there is a box for it.
                inside.append(row(part, size, role: rows.count == 1 ? .allInParentheses : .part))
            }
            let closing = item.open ? style.quiet : style.ink
            return item.kind == .brackets
                ? brackets(join(inside), size, closing: closing)
                : parentheses(join(inside), size, closing: closing)
        case .matrix where !rows.isEmpty:
            return matrix(
                rows.map { row($0, size) }, item.text, size,
                closing: item.open ? style.quiet : style.ink)
        case .bars where !rows.isEmpty:
            return bars(row(rows[0], size), size, closing: item.open ? style.quiet : style.ink)
        case .integral where rows.count == 3:
            let small = smaller(size)
            return integral(
                lower: row(rows[0], small), upper: row(rows[1], small), row(rows[2], size),
                over: item.text.isEmpty ? nil : italic(item.text, size), size)
        default:
            return upright(item.text, size)
        }
    }

    /// The space before and after an item. Without it, 2 sin x would be 2sinx.
    private func gaps(_ items: [TypedItem], _ i: Int, _ size: CGFloat) -> (CGFloat, CGFloat) {
        let item = items[i]
        let previous = i > 0 ? items[i - 1] : nil
        let thin = size * 0.16
        let behindIntegral = size * 0.3  // so that the r of ∫ x dx r is no part of the dx
        switch item.kind {
        case .operatorSign:
            let pad = operatorPad(item.text, size)
            return (pad, pad)
        case .relation:
            return (size * 0.28, size * 0.28)
        case .comma, .nextRow:
            return (0, size * 0.35)
        case .dots:  // of [1…10]; in [1, …, 10] nothing else is between the commas
            return (previous == nil ? 0 : thin, i == items.count - 1 ? 0 : thin)
        case .differential:
            return (thin, 0)
        case .wrong:
            return (size * 0.06, size * 0.06)
        case .digit where item.space && previous?.kind == .digit:
            return (size * 0.3, 0)
        case .power:
            return (size * 0.03, size * 0.03)
        case .matrix:
            guard let previous else { return (0, 0) }
            switch previous.kind {
            case .operatorSign, .relation, .comma, .nextRow, .sign, .dots, .wrong: return (0, 0)
            case .integral: return (behindIntegral, 0)
            default: return (thin, 0)
            }
        // An italic f leans over to the (, more so to a tall one.
        case .parentheses, .brackets, .bars:
            if previous?.kind == .integral { return (behindIntegral, 0) }
            if previous?.kind == .matrix { return (thin, 0) }
            guard let previous, previous.kind == .letter || previous.kind == .word else {
                return (0, 0)
            }
            let tall = item.rows.contains { $0.items.contains { $0.kind == .fraction } }
            return (size * (tall ? 0.12 : 0.05), 0)
        case .mark, .lowered:
            return (0, 0)
        case .letter, .word, .upright, .digit, .sign, .fraction, .root, .choice, .integral:
            var before: CGFloat = item.kind == .integral && previous != nil ? thin : 0
            if let previous, !item.joined {
                switch previous.kind {
                case .word, .upright, .mark, .matrix:
                    before = thin
                case .integral:
                    before = behindIntegral
                case .letter, .digit, .lowered, .parentheses, .brackets, .bars, .fraction, .root,
                    .choice:
                    if item.kind == .word || item.kind == .upright { before = thin }
                case .power:  // sin²x, and x² sin x
                    let function = i > 1 && items[i - 2].kind == .upright
                    if function || item.kind == .word || item.kind == .upright { before = thin }
                default:
                    break
                }
            }
            return (before, item.kind == .letter || item.kind == .word ? size * 0.03 : 0)
        }
    }

    // MARK: Parts

    private func smaller(_ size: CGFloat) -> CGFloat { max(base * 0.65, size * 0.72) }
    /// Above and below the line of a fraction. Only a fraction in a fraction or in an exponent is
    /// much smaller.
    private func fractionSize(_ size: CGFloat) -> CGFloat {
        size == base ? base * 0.94 : smaller(size)
    }
    private func indexSize(_ size: CGFloat) -> CGFloat { max(base * 0.55, size * 0.6) }

    private func operatorPad(_ sign: String, _ size: CGFloat) -> CGFloat {
        let wide = sign == "·" ? 0.14 : 0.24
        return size * (size < base * 0.9 ? wide * 0.6 : wide)  // closer in an exponent
    }

    private func emptyBox(_ place: Int, _ size: CGFloat, isInPart: Bool = true) -> Box {
        let width = size * 0.56
        let side = size * 0.04
        let frame = CGRect(x: side, y: -size * 0.66, width: width, height: size * 0.78)
        let color = style.emptyBox
        return Box(
            width: width + 2 * side, ascent: size * 0.74, descent: size * 0.22,
            draw: { cg, p in
                cg.setFillColor(color)
                cg.addPath(
                    CGPath(
                        roundedRect: frame.offsetBy(dx: p.x, dy: p.y), cornerWidth: size * 0.1,
                        cornerHeight: size * 0.1, transform: nil))
                cg.fillPath()
            },
            stops: [
                Stop(
                    place: place, row: place, isInPart: isInPart, x: side + width / 2, y: 0,
                    size: size, ascent: size * 0.74, descent: size * 0.22)
            ])
    }

    /// What is raised by a power, where what it raises reaches `ascent` above the baseline.
    private func exponent(_ raised: Box, over ascent: CGFloat, _ size: CGFloat) -> Box {
        let lift = max(size * 0.42, ascent - size * 0.35) + max(0, raised.descent - size * 0.16)
        return Box(
            width: raised.width, ascent: lift + raised.ascent,
            descent: max(0, raised.descent - lift),
            draw: { cg, p in raised.draw(cg, CGPoint(x: p.x, y: p.y - lift)) },
            stops: raised.stops(at: CGPoint(x: 0, y: -lift)))
    }

    private func lowered(_ box: Box, _ size: CGFloat) -> Box {
        let drop = size * 0.18  // as low as the row of a line reaches: v₀ makes it no higher
        return Box(
            width: box.width, ascent: max(0, box.ascent - drop), descent: box.descent + drop,
            draw: { cg, p in box.draw(cg, CGPoint(x: p.x, y: p.y + drop)) },
            stops: box.stops(at: CGPoint(x: 0, y: drop)))
    }

    /// Fraction lines go at the height of the middle of + and −.
    private func axis(_ size: CGFloat) -> CGFloat { size * 0.25 }
    private func rule(_ size: CGFloat) -> CGFloat { max(1, size * 0.055) }

    private func fraction(_ top: Box, _ bottom: Box, _ size: CGFloat) -> Box {
        let axis = axis(size)
        let rule = rule(size)
        let width = max(top.width, bottom.width) + size * 0.3
        let gap = size * 0.14
        let side = size * 0.08
        let above = CGPoint(x: side + (width - top.width) / 2, y: -axis - gap - top.descent)
        let below = CGPoint(x: side + (width - bottom.width) / 2, y: -axis + gap + bottom.ascent)
        let color = style.ink
        return Box(
            width: width + 2 * side, ascent: axis + gap + top.height,
            descent: max(0, gap + bottom.height - axis),
            draw: { cg, p in
                top.draw(cg, CGPoint(x: p.x + above.x, y: p.y + above.y))
                bottom.draw(cg, CGPoint(x: p.x + below.x, y: p.y + below.y))
                cg.setFillColor(color)
                cg.fill(
                    CGRect(
                        x: p.x + side + size * 0.05, y: p.y - axis - rule / 2,
                        width: width - size * 0.1, height: rule))
            }, stops: top.stops(at: above) + bottom.stops(at: below))
    }

    private func root(_ inside: Box, index: Box?, _ size: CGFloat) -> Box {
        let rule = rule(size)
        let over = inside.ascent + size * 0.14  // the height of the line over the inside
        let lead = size * 0.56  // the width of the sign before the inside
        let left = size * 0.05
        let shift = left + (index.map { max(0, $0.width - lead * 0.45) } ?? 0)
        let indexAt = CGPoint(x: shift + lead * 0.45 - (index?.width ?? 0), y: -size * 0.42)
        let insideAt = CGPoint(x: shift + lead, y: 0)
        let width = shift + lead + inside.width + size * 0.08
        let color = style.ink
        return Box(
            width: width + size * 0.06,
            ascent: max(over + rule, index.map { $0.ascent - indexAt.y } ?? 0),
            descent: inside.descent,
            draw: { cg, p in
                let x = p.x + shift
                cg.setStrokeColor(color)
                cg.setLineWidth(rule)
                cg.setLineJoin(.miter)
                cg.setLineCap(.butt)
                cg.move(to: CGPoint(x: x + size * 0.04, y: p.y - size * 0.22))
                cg.addLine(to: CGPoint(x: x + size * 0.15, y: p.y - size * 0.29))
                cg.addLine(to: CGPoint(x: x + size * 0.31, y: p.y + inside.descent * 0.8))
                cg.addLine(to: CGPoint(x: x + lead - size * 0.06, y: p.y - over))
                cg.addLine(to: CGPoint(x: p.x + width, y: p.y - over))
                cg.strokePath()
                inside.draw(cg, CGPoint(x: p.x + insideAt.x, y: p.y))
                index?.draw(cg, CGPoint(x: p.x + indexAt.x, y: p.y + indexAt.y))
            }, stops: (index?.stops(at: indexAt) ?? []) + inside.stops(at: insideAt))
    }

    /// [ ] around a list
    private func brackets(_ inside: Box, _ size: CGFloat, closing: CGColor) -> Box {
        let pad = size * 0.05
        return parentheses(padded(inside, pad, pad), size, closing: closing, signs: ("[", "]"))
    }

    private func parentheses(
        _ inside: Box, _ size: CGFloat, closing: CGColor, signs: (String, String) = ("(", ")")
    ) -> Box {
        // Taller parentheses for a fraction inside: the font is made larger and lowered. They may
        // be a little shorter than what is inside, as in (x²).
        let axis = axis(size)
        let tall = max(inside.ascent - axis, inside.descent + axis) / (size * 0.5)
        let big = size * max(1, tall * 0.92)
        let shift = big > size ? (big - size) * 0.25 : 0
        let open = upright(signs.0, big)
        let close = upright(signs.1, big, color: closing)
        let end = open.width + inside.width + size * 0.04  // the cursor fits before the )
        return Box(
            width: end + close.width, ascent: max(inside.ascent, open.ascent - shift),
            descent: max(inside.descent, open.descent + shift),
            draw: { cg, p in
                open.draw(cg, CGPoint(x: p.x, y: p.y + shift))
                inside.draw(cg, CGPoint(x: p.x + open.width, y: p.y))
                close.draw(cg, CGPoint(x: p.x + end, y: p.y + shift))
            }, stops: inside.stops(at: CGPoint(x: open.width, y: 0)))
    }

    /// 10 nCr 3 as in a textbook: the 10 above the 3 between parentheses. And 10 nPr 3: both
    /// lowered, on the two sides of a P. `part(0, size)` is the 10, `part(1, size)` the 3. If
    /// (10 nCr 3) was typed, one pair of parentheses is enough.
    private func choice(
        _ sign: String, _ size: CGFloat, inParentheses: Bool = false,
        _ part: (Int, CGFloat) -> Box
    ) -> Box {
        if sign == "P" {
            let small = smaller(size)
            return join([
                padded(lowered(part(0, small), size), 0, size * 0.03), italic(sign, size),
                lowered(part(1, small), size),
            ])
        }
        let inner = fractionSize(size)
        let (top, bottom) = (part(0, inner), part(1, inner))
        let gap = size * 0.1
        let axis = axis(size)
        let half = (top.height + gap + bottom.height) / 2
        let width = max(top.width, bottom.width)
        let above = CGPoint(x: (width - top.width) / 2, y: -axis - half + top.ascent)
        let below = CGPoint(x: (width - bottom.width) / 2, y: -axis + half - bottom.descent)
        let both = Box(
            width: width, ascent: axis + half, descent: half - axis,
            draw: { cg, p in
                top.draw(cg, CGPoint(x: p.x + above.x, y: p.y + above.y))
                bottom.draw(cg, CGPoint(x: p.x + below.x, y: p.y + below.y))
            }, stops: top.stops(at: above) + bottom.stops(at: below))
        return inParentheses ? both : parentheses(both, size, closing: style.ink)
    }

    /// Where the baselines are of formulas that are one below the other, from that of the first one.
    private func baselines(of rows: [Box], _ size: CGFloat) -> [CGFloat] {
        let (up, down) = (size * FormulaLayout.lineAscent, size * FormulaLayout.lineDescent)
        var baselines: [CGFloat] = [0]
        for (above, row) in zip(rows, rows.dropFirst()) {
            baselines.append(
                baselines[baselines.count - 1] + max(down, above.descent + size * 0.12)
                    + max(up, row.ascent + size * 0.2))
        }
        return baselines
    }

    /// An equation and its solutions, for another program.
    private func lines(_ rows: [Box], _ size: CGFloat) -> Box {
        let baselines = baselines(of: rows, size)
        return Box(
            width: rows.map(\.width).max() ?? 0, ascent: rows.first?.ascent ?? 0,
            descent: (baselines.last ?? 0) + (rows.last?.descent ?? 0)
        ) { cg, p in
            for (row, y) in zip(rows, baselines) { row.draw(cg, CGPoint(x: p.x, y: p.y + y)) }
        }
    }

    /// Equations one below the other, with a brace in front of them. Their middle is where the bar
    /// of a fraction goes. They are as far from each other as lines are, and further if something
    /// tall is in them.
    private func system(_ rows: [Box], _ size: CGFloat) -> Box {
        guard let first = rows.first, let last = rows.last else { return join([]) }
        let (up, down) = (size * FormulaLayout.lineAscent, size * FormulaLayout.lineDescent)
        let baselines = baselines(of: rows, size)
        let end = baselines[baselines.count - 1]
        let height = first.ascent + end + last.descent
        let top = -axis(size) - height / 2
        let start = top + first.ascent  // the baseline of the first one
        let left = size * 0.6
        let places = baselines.map { CGPoint(x: left, y: start + $0) }
        let color = style.ink
        return Box(
            width: left + (rows.map(\.width).max() ?? 0), ascent: max(up, first.ascent) - start,
            descent: start + end + max(down, last.descent),
            draw: { cg, p in
                for (row, place) in zip(rows, places) {
                    row.draw(cg, CGPoint(x: p.x + place.x, y: p.y + place.y))
                }
                cg.setStrokeColor(color)
                cg.setLineWidth(size * 0.07)
                cg.setLineCap(.round)
                let frame = CGRect(x: size * 0.08, y: top, width: size * 0.34, height: height)
                cg.addPath(
                    FormulaLayout.brace(
                        frame.insetBy(dx: 0, dy: size * 0.04).offsetBy(dx: p.x, dy: p.y), size))
                cg.strokePath()
            }, stops: zip(rows, places).flatMap { $0.stops(at: $1) })
    }

    /// A { as high as the frame. Its curves are as large as in a brace for one row, however high
    /// it is, so that it does not get wider.
    private static func brace(_ frame: CGRect, _ size: CGFloat) -> CGPath {
        let path = CGMutablePath()
        let stem = frame.midX
        let bend = min(size * 0.42, frame.height / 4)
        // From the end at the top right to the point at the left, and the same upside down.
        for (end, sign) in [(frame.minY, 1.0), (frame.maxY, -1.0)] {
            let bend = bend * sign
            path.move(to: CGPoint(x: frame.maxX, y: end))
            path.addCurve(
                to: CGPoint(x: stem, y: end + bend),
                control1: CGPoint(x: stem + frame.width * 0.15, y: end),
                control2: CGPoint(x: stem, y: end + bend * 0.35))
            path.addLine(to: CGPoint(x: stem, y: frame.midY - bend))
            path.addCurve(
                to: CGPoint(x: frame.minX, y: frame.midY),
                control1: CGPoint(x: stem, y: frame.midY - bend * 0.35),
                control2: CGPoint(x: stem - frame.width * 0.15, y: frame.midY))
        }
        return path
    }

    /// The boxes of a matrix row by row, `columns` ("3") beside each other: each column around its
    /// middle and each row on one baseline, between brackets. An empty box is as wide as any number
    /// of one digit, so that nothing moves when one is typed there. As with a fraction, the middle
    /// of it all is where the middle of + and − is.
    private func matrix(_ cells: [Box], _ columns: String, _ size: CGFloat, closing: CGColor)
        -> Box
    {
        let columns = max(1, Int(columns) ?? 1)
        let rows = stride(from: 0, to: cells.count, by: columns).map {
            cells[$0..<min($0 + columns, cells.count)]
        }
        let pad = size * 0.3  // between a bracket and the numbers
        let gapX = size * 0.75
        let gapY = size * 0.24
        var x = pad
        let middles = (0..<columns).map { column in
            let width = rows.reduce(size * 0.64) { widest, row in
                column < row.count ? max(widest, row[row.startIndex + column].width) : widest
            }
            defer { x += width + gapX }
            return x + width / 2
        }
        let width = x - gapX + pad
        var y: CGFloat = -gapY
        let baselines = rows.map { row in
            y += gapY + (row.map(\.ascent).max() ?? 0)
            defer { y += row.map(\.descent).max() ?? 0 }
            return y
        }
        let height = y
        let top = -axis(size) - height / 2
        let places = cells.indices.map { k in
            CGPoint(
                x: middles[k % columns] - cells[k].width / 2, y: top + baselines[k / columns])
        }
        let rule = rule(size) * 1.1
        let foot = size * 0.18
        let over = size * 0.05  // how far the brackets reach over the numbers
        let side = size * 0.05
        let color = style.ink
        return Box(
            width: width + 2 * side, ascent: -top + over + rule, descent: top + height + over,
            draw: { cg, p in
                for (cell, place) in zip(cells, places) {
                    cell.draw(cg, CGPoint(x: p.x + side + place.x, y: p.y + place.y))
                }
                let frame = CGRect(
                    x: p.x + side, y: p.y + top - over, width: width, height: height + 2 * over)
                for (color, x, feet) in [
                    (color, frame.minX, frame.minX),
                    (closing, frame.maxX - rule, frame.maxX - foot),
                ] {
                    cg.setFillColor(color)
                    cg.fill(CGRect(x: x, y: frame.minY, width: rule, height: frame.height))
                    for y in [frame.minY, frame.maxY - rule] {
                        cg.fill(CGRect(x: feet, y: y, width: foot, height: rule))
                    }
                }
            },
            stops: zip(cells, places).flatMap { cell, place in
                cell.stops(at: CGPoint(x: side + place.x, y: place.y))
            })
    }

    private func bars(_ inside: Box, _ size: CGFloat, closing: CGColor) -> Box {
        let rule = rule(size)
        let color = style.ink
        let start = size * 0.1 + rule + size * 0.1
        let end = start + inside.width + size * 0.13
        return Box(
            width: end + rule + size * 0.1, ascent: inside.ascent + size * 0.08,
            descent: inside.descent,
            draw: { cg, p in
                for (dx, color) in [(size * 0.1, color), (end, closing)] {
                    cg.setFillColor(color)
                    cg.fill(
                        CGRect(
                            x: p.x + dx, y: p.y - inside.ascent - size * 0.06, width: rule,
                            height: inside.height + size * 0.06))
                }
                inside.draw(cg, CGPoint(x: p.x + start, y: p.y))
            }, stops: inside.stops(at: CGPoint(x: start, y: 0)))
    }

    /// ∫ with its ends at the right of its top and bottom, what it integrates, then dx (`over` is
    /// the x). The sign is as tall as what it integrates, and its middle is on the axis, as the
    /// line of a fraction is. The ∫ of STIX Two Math reaches 0.477 of its size above and below its
    /// middle, which is 0.25 of its size above its baseline.
    private func integral(lower: Box, upper: Box, _ inside: Box, over: Box?, _ size: CGFloat)
        -> Box
    {
        let axis = axis(size)
        let reach = max(inside.ascent - axis, inside.descent + axis)
        let big = max(size * 1.8, reach * 2.3)
        let sign = text("∫", FormulaLayout.math(big), style.ink)
        let half = big * 0.477
        let lift = big * 0.25 - axis  // how far the sign's baseline is below the line's
        let top = axis + half  // the top of the sign, above the baseline
        let bottom = half - axis  // its bottom, below the baseline
        let upperAt = CGPoint(x: big * 0.67, y: -top + upper.ascent * 0.8)
        let lowerAt = CGPoint(x: big * 0.38, y: bottom - lower.descent * 0.3)
        let start =
            max(sign.width, upperAt.x + upper.width, lowerAt.x + lower.width) + size * 0.12
        let d = over.map { join([padded(upright("d", size), size * 0.17, size * 0.03), $0]) }
        return Box(
            width: start + inside.width + (d?.width ?? 0) + size * 0.06,
            ascent: max(upper.ascent - upperAt.y, top, inside.ascent) + size * 0.04,
            descent: max(lowerAt.y + lower.descent, inside.descent),
            draw: { cg, p in
                sign.draw(cg, CGPoint(x: p.x, y: p.y + lift))
                upper.draw(cg, CGPoint(x: p.x + upperAt.x, y: p.y + upperAt.y))
                lower.draw(cg, CGPoint(x: p.x + lowerAt.x, y: p.y + lowerAt.y))
                inside.draw(cg, CGPoint(x: p.x + start, y: p.y))
                d?.draw(cg, CGPoint(x: p.x + start + inside.width, y: p.y))
            },
            stops: lower.stops(at: lowerAt) + upper.stops(at: upperAt)
                + inside.stops(at: CGPoint(x: start, y: 0)))
    }

    // MARK: Signs on buttons

    /// d over dx, closer together than in a formula. The bar is on the baseline.
    static func derivativeSign(size: CGFloat, color: CGColor) -> Box {
        let layout = FormulaLayout(base: size, style: FormulaStyle(ink: color))
        let d = layout.upright("d", size)
        let dx = layout.join([d, layout.italic("x", size)])
        let gap = size * 0.2
        let reach = gap + size * 0.69  // as high as a d
        return Box(width: dx.width + 3, ascent: reach, descent: reach) { cg, p in
            d.draw(cg, CGPoint(x: p.x + (dx.width + 3 - d.width) / 2, y: p.y - gap))
            dx.draw(cg, CGPoint(x: p.x + 1.5, y: p.y + reach))
            cg.setFillColor(color)
            cg.fill(CGRect(x: p.x, y: p.y - 0.5, width: dx.width + 3, height: 1))
        }
    }

    /// ∫ without its ends. Its middle is on the baseline.
    static func integralSign(size: CGFloat, color: CGColor) -> Box {
        let layout = FormulaLayout(base: size, style: FormulaStyle(ink: color))
        let sign = layout.text("∫", FormulaLayout.math(size), color)
        let reach = size * 0.477
        return Box(width: sign.width, ascent: reach, descent: reach) { cg, p in
            sign.draw(cg, CGPoint(x: p.x, y: p.y + size * 0.25))
        }
    }

    /// P( ) with an empty box.
    static func probabilitySign(size: CGFloat, color: CGColor, emptyBox: CGColor) -> Box {
        var style = FormulaStyle(ink: color)
        style.emptyBox = emptyBox
        let layout = FormulaLayout(base: size, style: style)
        let inside = layout.emptyBox(0, size)
        return layout.join([
            layout.italic("P", size), layout.parentheses(inside, size, closing: color),
        ])
    }

    /// f( ) for a function with this name
    static func function(_ name: TypedRow, size: CGFloat, style: FormulaStyle) -> Box {
        let layout = FormulaLayout(base: size, style: style)
        let inside = Box(width: size * 0.3, ascent: size * 0.74, descent: size * 0.22) { _, _ in }
        return layout.join([
            layout.row(name, size),
            layout.padded(
                layout.parentheses(inside, size, closing: style.ink), size * 0.06, 0),
        ])
    }

    /// The sign of one of the numbers of stats(v) (Statistic.sign): n, x̄, s, σ or Σx.
    static func statisticSign(_ sign: String, size: CGFloat, color: CGColor) -> Box {
        let layout = FormulaLayout(base: size, style: FormulaStyle(ink: color))
        if sign == "Σx" {
            return layout.join([layout.upright("Σ", size), layout.italic("x", size)])
        }
        guard sign == "x\u{0304}" else { return layout.italic(sign, size) }
        let x = layout.italic("x", size)
        return Box(width: x.width, ascent: x.ascent, descent: x.descent) { cg, p in
            x.draw(cg, p)
            cg.setFillColor(color)
            cg.fill(
                CGRect(
                    x: p.x + size * 0.09, y: p.y - size * 0.65, width: size * 0.44,
                    height: layout.rule(size)))
        }
    }

    private func join(_ boxes: [Box]) -> Box {
        var x: CGFloat = 0
        let starts = boxes.map { box in
            defer { x += box.width }
            return x
        }
        return Box(
            width: x, ascent: boxes.map(\.ascent).max() ?? 0,
            descent: boxes.map(\.descent).max() ?? 0,
            draw: { cg, p in
                for (box, x) in zip(boxes, starts) { box.draw(cg, CGPoint(x: p.x + x, y: p.y)) }
            }, stops: zip(boxes, starts).flatMap { $0.stops(at: CGPoint(x: $1, y: 0)) })
    }

    private func padded(_ box: Box, _ before: CGFloat, _ after: CGFloat) -> Box {
        Box(
            width: before + box.width + after, ascent: box.ascent, descent: box.descent,
            draw: { cg, p in box.draw(cg, CGPoint(x: p.x + before, y: p.y)) },
            stops: box.stops(at: CGPoint(x: before, y: 0)))
    }

    // MARK: Text

    private func upright(_ string: String, _ size: CGFloat, color: CGColor? = nil) -> Box {
        text(string, FormulaLayout.upright(size), color ?? style.ink)
    }

    private func italic(_ string: String, _ size: CGFloat) -> Box {
        text(string, FormulaLayout.italic(size), style.ink)
    }

    private struct Word: Hashable {
        var string: String
        var font: String
        var size: CGFloat
    }
    /// Words that are set already: the same few signs come again and again while one types.
    private static var words: [Word: (line: CTLine, width: CGFloat)] = [:]

    private func text(_ string: String, _ font: NSFont, _ color: CGColor) -> Box {
        let word = Word(string: string, font: font.fontName, size: font.pointSize)
        let set: (line: CTLine, width: CGFloat)
        if let known = FormulaLayout.words[word] {
            set = known
        } else {
            let line = CTLineCreateWithAttributedString(
                NSAttributedString(
                    string: string,
                    attributes: [
                        .font: font,
                        NSAttributedString.Key(
                            kCTForegroundColorFromContextAttributeName as String): true,
                    ]))
            set = (line, CGFloat(CTLineGetTypographicBounds(line, nil, nil, nil)))
            if FormulaLayout.words.count > 4000 { FormulaLayout.words = [:] }
            FormulaLayout.words[word] = set
        }
        // The same height for every text of a size, so that baselines line up.
        let size = font.pointSize
        return Box(width: set.width, ascent: size * 0.74, descent: size * 0.22) { cg, p in
            cg.setFillColor(color)
            cg.textMatrix = CGAffineTransform(scaleX: 1, y: -1)  // views here have y downward
            cg.textPosition = p
            CTLineDraw(set.line, cg)
        }
    }

    private static func upright(_ size: CGFloat) -> NSFont {
        NSFont(name: "STIXTwoText", size: size) ?? NSFont.systemFont(ofSize: size)
    }

    /// For the ∫, which STIX Two Text does not have.
    private static func math(_ size: CGFloat) -> NSFont {
        NSFont(name: "STIXTwoMath-Regular", size: size) ?? upright(size)
    }

    private static func italic(_ size: CGFloat) -> NSFont {
        NSFont(name: "STIXTwoText-Italic", size: size)
            ?? NSFontManager.shared.convert(
                NSFont.systemFont(ofSize: size), toHaveTrait: .italicFontMask)
    }
}

/// Draws a box. Its baseline is `ascent` points below the top (the box's own ascent if nil), so
/// that boxes side by side can share a baseline. A box wider than `maxWidth` is made smaller, down
/// to 60 %, and then cut off.
struct BoxView: View {
    let box: Box
    var ascent: CGFloat?
    var maxWidth: CGFloat = .infinity
    var label = ""

    /// How much smaller a box has to be for a width.
    static func scale(_ width: CGFloat, in space: CGFloat) -> CGFloat {
        width > space ? max(0.6, space / max(width, 1)) : 1
    }

    var body: some View {
        let scale = BoxView.scale(box.width, in: maxWidth)
        let top = (ascent ?? box.ascent) * scale
        let width = min(ceil(box.width * scale) + 2, maxWidth)
        let height = ceil(top + box.descent * scale) + 2
        Canvas { context, _ in
            context.withCGContext { cg in
                cg.translateBy(x: 1, y: top + 1)
                cg.scaleBy(x: scale, y: scale)
                box.draw(cg, .zero)
            }
        }
        .frame(width: width, height: height, alignment: .leading)
        .clipped()
        .alignmentGuide(.firstTextBaseline) { _ in top + 1 }
        .accessibilityElement()
        .accessibilityLabel(label)
    }
}
