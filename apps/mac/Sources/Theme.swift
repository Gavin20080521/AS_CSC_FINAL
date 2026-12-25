// The colors of the window in light and dark mode.
import AppKit
import SwiftUI

struct Theme: Equatable {
    var dark: Bool

    /// The curves take these colors in this order. Next to each other, they stay apart for people
    /// with the common kinds of color blindness too.
    static let curveCount = 8
    private static let lightCurves: [UInt32] = [
        0x257DE0, 0xF47230, 0x00B894, 0xF2A600, 0xEE7FAC, 0x008A17, 0x6A4CE2, 0xEC4647,
    ]
    private static let darkCurves: [UInt32] = [
        0x338CED, 0xE76624, 0x00A888, 0xD28E05, 0xE24D8B, 0x0AAC23, 0x9887EF, 0xEB6263,
    ]

    var paper: Color { color(0xF7FAF6, 0x121A16) }  // behind the graph
    var minorGrid: Color { color(0xE7F0E5, 0x1A251F) }
    var majorGrid: Color { color(0xD0E0CE, 0x283830) }
    var axis: Color { color(0x7E9A86, 0x6F8A78) }
    var tick: Color { color(0x5F7266, 0x93A69A) }
    var sheet: Color { color(0xFFFFFF, 0x18211C) }  // behind the lines
    var chosen: Color { color(0xF1F6F0, 0x202C26) }  // behind the line that is chosen
    var rule: Color { color(0xE6ECE5, 0x26322B) }  // between lines
    var ink: Color { color(0x16211B, 0xE9F0EB) }
    var quiet: Color { color(0x64736A, 0x95A49B) }
    var bad: Color { color(0xB3372F, 0xF08A7E) }

    var inkCG: CGColor { Theme.cgColor(pick(0x16211B, 0xE9F0EB)) }
    var badCG: CGColor { Theme.cgColor(pick(0xB3372F, 0xF08A7E)) }
    // In a line that is typed: a ) that is not typed yet, a place where something is missing, and
    // the part that the cursor is in, such as a denominator
    var unfinishedCG: CGColor { Theme.cgColor(pick(0xA9B8AD, 0x5F7267)) }
    var emptyBoxCG: CGColor { Theme.cgColor(pick(0xD3E0D1, 0x3A4C42)) }
    var partCG: CGColor { Theme.cgColor(pick(0xE1ECDF, 0x2B3A32)) }
    var sheetCG: CGColor { Theme.cgColor(pick(0xFFFFFF, 0x18211C)) }
    var chosenCG: CGColor { Theme.cgColor(pick(0xF1F6F0, 0x202C26)) }
    var quietCG: CGColor { Theme.cgColor(pick(0x64736A, 0x95A49B)) }
    var inkNS: NSColor { NSColor(cgColor: inkCG) ?? .textColor }
    var quietNS: NSColor { NSColor(cgColor: quietCG) ?? .secondaryLabelColor }

    func curve(_ index: Int) -> Color {
        let colors = dark ? Theme.darkCurves : Theme.lightCurves
        return Theme.color(
            colors[((index % Theme.curveCount) + Theme.curveCount) % Theme.curveCount])
    }

    private func pick(_ light: UInt32, _ night: UInt32) -> UInt32 { dark ? night : light }
    private func color(_ light: UInt32, _ night: UInt32) -> Color {
        Theme.color(pick(light, night))
    }

    static func color(_ rgb: UInt32) -> Color {
        Color(
            .sRGB, red: Double(rgb >> 16 & 0xFF) / 255, green: Double(rgb >> 8 & 0xFF) / 255,
            blue: Double(rgb & 0xFF) / 255)
    }

    static func cgColor(_ rgb: UInt32) -> CGColor {
        CGColor(
            srgbRed: CGFloat(rgb >> 16 & 0xFF) / 255, green: CGFloat(rgb >> 8 & 0xFF) / 255,
            blue: CGFloat(rgb & 0xFF) / 255, alpha: 1)
    }
}
