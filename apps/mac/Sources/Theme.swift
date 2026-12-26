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
    /// The same for their names: dark enough to read on paper (contrast 4.6:1 or more, which the
    /// dark colors above have as they are).
    private static let lightNames: [UInt32] = [
        0x1370D2, 0xC04D01, 0x018066, 0x996803, 0xB64D7A, 0x028417, 0x6A4CE2, 0xD62F35,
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
    // In a table: the lines between cells, the cells that are chosen together, and the ring around
    // the one that is typed in
    var ruleCG: CGColor { Theme.cgColor(pick(0xE6ECE5, 0x26322B)) }
    var majorGridCG: CGColor { Theme.cgColor(pick(0xD0E0CE, 0x283830)) }
    var selectionCG: CGColor { Theme.cgColor(pick(0xDCE9F8, 0x243A52)) }
    var ringCG: CGColor {
        Theme.cgColor(Theme.pick(0, from: dark ? Theme.darkCurves : Theme.lightCurves))
    }
    var quietCG: CGColor { Theme.cgColor(pick(0x64736A, 0x95A49B)) }
    var inkNS: NSColor { NSColor(cgColor: inkCG) ?? .textColor }

    func curve(_ index: Int) -> Color {
        Theme.color(Theme.pick(index, from: dark ? Theme.darkCurves : Theme.lightCurves))
    }
    func curveCG(_ index: Int) -> CGColor {
        Theme.cgColor(Theme.pick(index, from: dark ? Theme.darkCurves : Theme.lightCurves))
    }
    /// A color from a file, or nil if there is no such color.
    static func known(_ index: Int?) -> Int? {
        index.flatMap { (0..<curveCount).contains($0) ? $0 : nil }
    }
    /// For the name of a curve on the graph.
    func nameCG(_ index: Int) -> CGColor {
        Theme.cgColor(Theme.pick(index, from: dark ? Theme.darkCurves : Theme.lightNames))
    }
    private static func pick(_ index: Int, from colors: [UInt32]) -> UInt32 {
        colors[((index % curveCount) + curveCount) % curveCount]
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
