// Complex numbers in the app (docs/07-mac-app.md, step 23): the button of an equation that has
// solutions which are not real, and how the graph writes the number at a point.
import SwiftUI

extension SheetModel {
    /// "Show 2 Complex Solutions" under an equation, and back.
    func showSolutions(_ id: Int, all: Bool) {
        openCell?.take()
        guard let i = index(of: id), entries[i].allSolutions != all else { return }
        remember(all ? "Show Complex Solutions" : "Hide Complex Solutions")
        entries[i].allSolutions = all
        changed()
    }
}

/// Under the solutions of an equation: shows those that are not real numbers too, or hides them.
struct SolutionsButton: View {
    let model: SheetModel  // only for what a click does
    let id: Int
    let title: String  // LineInfo.complexButton
    let showsAll: Bool
    let theme: Theme

    var body: some View {
        Chip(
            title: title,
            help: showsAll
                ? "Hide the solutions that are not real numbers"
                : "The equation has solutions with i, too", theme: theme
        ) { model.showSolutions(id, all: !showsAll) }
    }
}

extension NumberText {
    /// The complex number at a point of the graph: "3 + 4i", "−√3 i".
    static func complex(_ at: XY, unless decimal: Bool) -> String {
        let text = { exact($0, unless: decimal, digits: 6) }
        if at.y == 0 { return text(at.x) }
        var times = text(abs(at.y))
        if times == "1" {
            times = ""
        } else if times.contains(" + ") || times.contains(" \(minus) ") {
            times = "(\(times)) "
        } else if !times.allSatisfy({ $0.isNumber || $0 == "." }) {
            times += " "
        }
        if at.x == 0 { return (at.y < 0 ? minus : "") + times + "i" }
        return "\(text(at.x)) \(at.y < 0 ? minus : "+") \(times)i"
    }
}
