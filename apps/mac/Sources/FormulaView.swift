// Formulas set the way a textbook sets them: fractions stacked, powers raised, roots with a sign.
// libs/sheet says what the formula is (Formula); this file only places and draws it, in the STIX
// Two fonts that come with macOS.
import AppKit
import SwiftUI

/// A formula placed for drawing: its width, how far it reaches above and below the baseline, and
/// how to draw it with the start of its baseline at a point.
struct Box {
    var width: CGFloat
    var ascent: CGFloat
    var descent: CGFloat
    var draw: (CGContext, CGPoint) -> Void

    var height: CGFloat { ascent + descent }
}

enum FormulaLayout {
    static func box(_ formula: Formula, size: CGFloat, color: CGColor) -> Box {
        let parts = formula.parts
        // Fraction lines go at the height of the middle of + and −.
        let axis = size * 0.25
        let rule = max(1, size * 0.055)
        func child(_ part: Formula, _ partSize: CGFloat) -> Box {
            box(part, size: partSize, color: color)
        }
        switch formula.kind {
        case .number, .function, .text:  // text: words, as in "No solution"
            return text(formula.text, font: upright(size), color: color)
        case .name:
            return text(formula.text, font: italic(size), color: color, pad: size * 0.03)
        case .operatorSign:
            let pad = formula.text == "·" ? size * 0.12 : size * 0.22
            return text(formula.text, font: upright(size), color: color, pad: pad)
        case .space:
            return Box(width: size * 0.17, ascent: 0, descent: 0) { _, _ in }
        case .power where parts.count == 2:
            let base = child(parts[0], size)
            let exponent = child(parts[1], max(10, size * 0.7))
            let lift = max(size * 0.36, base.ascent - exponent.ascent * 0.7)
            let gap = size * 0.04
            return Box(
                width: base.width + gap + exponent.width,
                ascent: max(base.ascent, lift + exponent.ascent),
                descent: max(base.descent, exponent.descent - lift)
            ) { cg, p in
                base.draw(cg, p)
                exponent.draw(cg, CGPoint(x: p.x + base.width + gap, y: p.y - lift))
            }
        case .subscripted where parts.count == 2:
            let name = child(parts[0], size)
            let lowered = child(parts[1], max(10, size * 0.7))
            let drop = size * 0.22
            let gap = size * 0.02
            return Box(
                width: name.width + gap + lowered.width,
                ascent: max(name.ascent, lowered.ascent - drop),
                descent: max(name.descent, drop + lowered.descent)
            ) { cg, p in
                name.draw(cg, p)
                lowered.draw(cg, CGPoint(x: p.x + name.width + gap, y: p.y + drop))
            }
        case .fraction where parts.count == 2:
            let top = child(parts[0], max(11, size * 0.82))
            let bottom = child(parts[1], max(11, size * 0.82))
            let width = max(top.width, bottom.width) + size * 0.3
            let gap = size * 0.16
            let side = size * 0.06
            return Box(
                width: width + 2 * side,
                ascent: axis + gap + top.descent + top.ascent,
                descent: max(0, gap + bottom.ascent + bottom.descent - axis)
            ) { cg, p in
                top.draw(
                    cg,
                    CGPoint(
                        x: p.x + side + (width - top.width) / 2, y: p.y - axis - gap - top.descent))
                bottom.draw(
                    cg,
                    CGPoint(
                        x: p.x + side + (width - bottom.width) / 2,
                        y: p.y - axis + gap + bottom.ascent))
                cg.setFillColor(color)
                cg.fill(CGRect(x: p.x + side, y: p.y - axis - rule / 2, width: width, height: rule))
            }
        case .root where !parts.isEmpty:
            let inside = child(parts[0], size)
            let index = parts.count > 1 ? child(parts[1], max(9, size * 0.5)) : nil
            let over = inside.ascent + size * 0.16  // the height of the line over the inside
            let lead = size * 0.52  // the width of the sign before the inside
            let shift = index.map { max(0, $0.width - lead * 0.5) } ?? 0
            let indexLift = size * 0.42
            return Box(
                width: shift + lead + inside.width + size * 0.1,
                ascent: max(over + rule, index.map { indexLift + $0.ascent } ?? 0),
                descent: inside.descent
            ) { cg, p in
                let x = p.x + shift
                cg.setStrokeColor(color)
                cg.setLineWidth(rule)
                cg.setLineJoin(.miter)
                cg.setLineCap(.butt)
                cg.move(to: CGPoint(x: x + size * 0.04, y: p.y - size * 0.22))
                cg.addLine(to: CGPoint(x: x + size * 0.15, y: p.y - size * 0.29))
                cg.addLine(to: CGPoint(x: x + size * 0.29, y: p.y + inside.descent * 0.8))
                cg.addLine(to: CGPoint(x: x + lead - size * 0.06, y: p.y - over))
                cg.addLine(to: CGPoint(x: x + lead + inside.width + size * 0.08, y: p.y - over))
                cg.strokePath()
                inside.draw(cg, CGPoint(x: x + lead, y: p.y))
                if let index {
                    index.draw(cg, CGPoint(x: x + lead * 0.5 - index.width, y: p.y - indexLift))
                }
            }
        case .parentheses where !parts.isEmpty:
            let inside = child(parts[0], size)
            // Taller parentheses for a fraction inside: the font is made larger and lowered.
            let tall = max(inside.ascent - axis, inside.descent + axis) / (size * 0.5)
            let big = size * max(1, tall * 1.02)
            let shift = big > size ? (big - size) * 0.25 : 0
            let open = text("(", font: upright(big), color: color)
            let close = text(")", font: upright(big), color: color)
            return Box(
                width: open.width + inside.width + close.width,
                ascent: max(inside.ascent, open.ascent - shift),
                descent: max(inside.descent, open.descent + shift)
            ) { cg, p in
                open.draw(cg, CGPoint(x: p.x, y: p.y + shift))
                inside.draw(cg, CGPoint(x: p.x + open.width, y: p.y))
                close.draw(cg, CGPoint(x: p.x + open.width + inside.width, y: p.y + shift))
            }
        case .absolute where !parts.isEmpty:
            let inside = child(parts[0], size)
            return Box(
                width: inside.width + size * 0.4, ascent: inside.ascent + size * 0.08,
                descent: inside.descent
            ) { cg, p in
                cg.setFillColor(color)
                for dx in [size * 0.08, inside.width + size * 0.28] {
                    cg.fill(
                        CGRect(
                            x: p.x + dx, y: p.y - inside.ascent - size * 0.06, width: rule,
                            height: inside.ascent + inside.descent + size * 0.06))
                }
                inside.draw(cg, CGPoint(x: p.x + size * 0.2, y: p.y))
            }
        case .integral where parts.count == 4:
            // ∫ with its ends at the right of its top and bottom, what it integrates, then dx. The
            // sign is as tall as what it integrates, and its middle is on the axis, as the line
            // of a fraction is. The ∫ of STIX Two Math reaches 0.477 of its size above and below
            // its middle, which is 0.25 of its size above its baseline.
            let small = max(9, size * 0.62)
            let lower = child(parts[0], small)
            let upper = child(parts[1], small)
            let inside = child(parts[2], size)
            let d = join([
                text("d", font: upright(size), color: color, pad: size * 0.03),
                child(parts[3], size),
            ])
            let reach = max(inside.ascent - axis, inside.descent + axis)
            let big = max(size * 1.8, reach * 2.3)
            let sign = text("∫", font: math(big), color: color)
            let half = big * 0.477
            let lift = big * 0.25 - axis  // how far the sign's baseline is below the line's
            let top = axis + half  // the top of the sign, above the baseline
            let bottom = half - axis  // its bottom, below the baseline
            let upperX = big * 0.64
            let lowerX = big * 0.34
            let start = max(sign.width, upperX + upper.width, lowerX + lower.width) + size * 0.12
            let gap = size * 0.17
            return Box(
                width: start + inside.width + gap + d.width,
                ascent: max(top, inside.ascent, d.ascent) + size * 0.04,
                descent: max(bottom + lower.descent, inside.descent, d.descent)
            ) { cg, p in
                sign.draw(cg, CGPoint(x: p.x, y: p.y + lift))
                upper.draw(cg, CGPoint(x: p.x + upperX, y: p.y - top + upper.ascent * 0.8))
                lower.draw(cg, CGPoint(x: p.x + lowerX, y: p.y + bottom - lower.descent * 0.3))
                inside.draw(cg, CGPoint(x: p.x + start, y: p.y))
                d.draw(cg, CGPoint(x: p.x + start + inside.width + gap, y: p.y))
            }
        default:  // a row, or a part missing (which libs/sheet never sends)
            return join(parts.map { child($0, size) })
        }
    }

    private static func join(_ boxes: [Box]) -> Box {
        Box(
            width: boxes.reduce(0) { $0 + $1.width }, ascent: boxes.map(\.ascent).max() ?? 0,
            descent: boxes.map(\.descent).max() ?? 0
        ) { cg, p in
            var x = p.x
            for box in boxes {
                box.draw(cg, CGPoint(x: x, y: p.y))
                x += box.width
            }
        }
    }

    private static func text(_ string: String, font: NSFont, color: CGColor, pad: CGFloat = 0)
        -> Box
    {
        let attributes: [NSAttributedString.Key: Any] = [
            .font: font, NSAttributedString.Key(kCTForegroundColorAttributeName as String): color,
        ]
        let line = CTLineCreateWithAttributedString(
            NSAttributedString(string: string, attributes: attributes))
        let width = CGFloat(CTLineGetTypographicBounds(line, nil, nil, nil))
        // The same height for every text of a size, so that baselines line up.
        let size = font.pointSize
        return Box(width: width + 2 * pad, ascent: size * 0.74, descent: size * 0.22) { cg, p in
            cg.textMatrix = CGAffineTransform(scaleX: 1, y: -1)  // views here have y downward
            cg.textPosition = CGPoint(x: p.x + pad, y: p.y)
            CTLineDraw(line, cg)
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

    var body: some View {
        let scale = box.width > maxWidth ? max(0.6, maxWidth / max(box.width, 1)) : 1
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
        .accessibilityElement()
        .accessibilityLabel(label)
    }
}
