// What the axes of the graph are called (docs/07-mac-app.md, section 3, step 24): x and y, or t for
// functions of t, or the headings of the table whose points the graph shows, such as t (s). A click
// on a name changes it. How a name is set is decided in C++ (axis_name in heading.cpp).
import AppKit
import CalcSheetC
import SwiftUI

enum Axis: CaseIterable {
    case x, y
}

/// The names that the user gave. Nil: the name that fits the sheet; "": none.
struct AxisNames: Equatable {
    var x: String?
    var y: String?

    subscript(axis: Axis) -> String? {
        get { axis == .x ? x : y }
        set {
            switch axis {
            case .x: x = newValue
            case .y: y = newValue
            }
        }
    }
}

/// What an axis is called.
struct AxisName: Equatable {
    var text = ""  // as it is typed: "v_0 (m/s)"
    var formula: Formula?  // nil if the axis has no name
}

extension Sheet {
    /// A name as it is set: calc_sheet_axis_name.
    func axisName(_ text: String) -> AxisName {
        let text = text.trimmingCharacters(in: .whitespaces)
        guard !text.isEmpty else { return AxisName() }
        return AxisName(
            text: text, formula: calc_sheet_axis_name(pointer, text).map { Sheet.formula($0) })
    }
}

extension SheetModel {
    /// What stands at the end of an axis.
    func name(of axis: Axis) -> AxisName { axes.names(of: self)[axis == .x ? 0 : 1] }

    /// A click on the name of an axis: a field opens there.
    func openName(of axis: Axis) {
        if namedAxis == nil { beforeName = cursor }
        namedAxis = axis
    }

    /// After Return and Esc, the cursor goes back to where it was.
    private func nameIsDone() {
        if let place = beforeName { requestFocus(place.id, caret: place.caret) }
        beforeName = nil
    }

    /// A field for the name of `axis`. Tab goes to that of the other one.
    fileprivate func nameField(
        _ axis: Axis, _ name: AxisName, help: String, _ theme: Theme
    ) -> NumberField {
        NumberField(
            shown: .init(label: name.text, input: name.text),
            name: axis == .x ? "Name of the horizontal axis" : "Name of the vertical axis",
            help: help, group: -1, order: 0, framed: true, theme: theme, narrowest: 90,
            widest: 300, takesCursor: true, began: {},
            accept: { [weak self] in
                self?.setName(of: axis, $0)
                return true
            }, done: { [weak self] in self?.nameIsDone() },
            tabbed: { [weak self] in self?.openName(of: axis == .x ? .y : .x) },
            left: { [weak self] in
                if self?.namedAxis == axis { self?.namedAxis = nil }
            })
    }

    /// What was typed there. The name that fits anyway stays one that changes with the sheet.
    func setName(of axis: Axis, _ text: String) {
        let typed = String(text.trimmingCharacters(in: .whitespaces).prefix(100))
        let name = typed == fittingName(of: axis).text ? nil : typed
        guard axisNames[axis] != name else { return }
        remember("Axis Name")
        axisNames[axis] = name
        drawAgain()
    }

    /// x and y; or if all that the graph shows is about something else, that.
    func fittingName(of axis: Axis) -> AxisName {
        let drawn = lines.indices.filter { entries[safe: $0]?.hidden == false }
        let functions = drawn.filter { lines[$0].hasFunction }
        let random = drawn.filter { drawnVariable($0) != nil }
        let pictures = drawn.filter { lines[$0].histogram != nil || lines[$0].boxPlot != nil }
        let dots = dots.points(of: self)
        let columns = dots.filter { $0.source.column != nil }
        let onlyDots = functions.isEmpty && random.isEmpty && pictures.isEmpty

        if onlyDots, !dots.isEmpty, dots.allSatisfy({ lines[$0.line].hasComplexPoints }) {
            let text = axis == .x ? "Re" : "Im"
            return AxisName(text: text, formula: Formula(kind: .function, text: text))
        }
        if random.isEmpty && pictures.isEmpty, let id = columns.first?.source.id,
            columns.allSatisfy({ $0.source.id == id }), let table = table(id)
        {
            return name(of: axis, from: table, columns.compactMap(\.source.column), functions)
        }
        if functions.isEmpty && random.isEmpty && dots.isEmpty, let first = pictures.first {
            let names = pictures.map { self.name(of: lines[$0]) }
            guard axis == .x else {
                let counts = pictures.contains { lines[$0].histogram != nil }
                return counts ? sheet.axisName("Frequency") : AxisName()
            }
            return names.allSatisfy { $0 == names[0] } ? self.name(of: lines[first]) : AxisName()
        }
        if functions.isEmpty && pictures.isEmpty && dots.isEmpty, let first = random.first,
            axis == .y
        {
            // The height of a bar is a probability, but that of a curve is none.
            let bars = random.count == 1 ? drawnVariable(first) : nil
            guard let bars, bars.distribution.isDiscrete else { return AxisName() }
            return sheet.axisName("P(\(bars.name) = x)")
        }
        return sheet.axisName(axis == .y ? "y" : letter(of: functions) ?? "x")
    }

    /// For the points of one table, with the curves that were fitted to them, or that are functions
    /// of the same letter.
    private func name(
        of axis: Axis, from table: TableState, _ shown: [Int], _ functions: [Int]
    ) -> AxisName {
        let info = table.info.columns
        let others = functions.filter { lines[$0].fit?.table != table.place }
        switch axis {
        case .x:
            let fits = others.isEmpty || letter(of: others) == info[0].name
            return fits ? name(of: info[0]) : sheet.axisName(letter(of: functions) ?? "x")
        case .y:
            guard shown.count == 1, let column = info[safe: shown[0]],
                others.allSatisfy({ $0 == column.curve || lines[$0].name == column.name })
            else { return sheet.axisName("y") }
            return name(of: column)
        }
    }

    private func name(of column: TableInfo.Column) -> AxisName {
        let note = column.note.isEmpty ? "" : " " + column.note
        return AxisName(
            text: column.heading,
            formula: note.isEmpty
                ? column.formula
                : Formula(
                    kind: .row, parts: [column.formula, Formula(kind: .function, text: note)]))
    }

    /// What the numbers of a histogram or of a box plot are: v (m/s), if they are a column of a
    /// table, or the name of a list.
    private func name(of line: LineInfo) -> AxisName {
        guard let label = line.histogram?.label ?? line.boxPlot?.label else { return AxisName() }
        let table = (line.histogram?.table ?? line.boxPlot?.table).flatMap {
            sheet.tables[safe: $0]
        }
        if let column = table?.columns.first(where: { $0.formula == label }) {
            return name(of: column)
        }
        return label.kind == .name ? AxisName(text: label.text, formula: label) : AxisName()
    }

    /// The t of h(t) = …, if it is the same for all these curves. The line h'(x) is about t then
    /// too.
    private func letter(of curves: [Int]) -> String? {
        let letters = Set(
            curves.map { i in
                let line = lines[i]
                let of = line.curveName.prefix { $0 != "'" }
                let source = line.name.isEmpty ? lines.first { $0.name == of && !of.isEmpty } : nil
                return (source ?? line).parameter
            })
        return letters.count == 1 ? letters.first : nil
    }
}

/// The part of the plane that has the axes, and how its numbers and names go there.
struct AxisPlace: Equatable {
    var plane: Plane
    var size: CGSize
    var degrees: Bool  // x is an angle in degrees
    var printed: Bool  // on a page, where the graph is smaller and has no buttons
    var title = ""  // of the sheet, which is on one of the buttons

    /// How far the numbers are from each other at least.
    var apart: CGFloat { printed ? 45 : 90 }
    var numberFont: NSFont { .systemFont(ofSize: printed ? 10 : 11) }
    /// The letters of the names
    var fontSize: CGFloat { printed ? 14 : 16 }
    /// Where nothing else goes
    @MainActor var buttons: [CGRect] {
        printed ? [] : AxisPlace.buttons(in: size, title: title)
    }
    @MainActor func isOnButton(_ frame: CGRect) -> Bool {
        buttons.contains { $0.intersects(frame) }
    }

    /// The name of the sheet at the upper left, and the other buttons at the lower right
    @MainActor static func buttons(in size: CGSize, title: String) -> [CGRect] {
        let corner = GraphButtons.corner
        return [
            SheetButton.frame(title, in: size).insetBy(dx: -3, dy: -3),
            CGRect(
                x: size.width - corner.width, y: size.height - corner.height, width: corner.width,
                height: corner.height),
        ]
    }
}

/// The name of an axis on the graph.
struct AxisLabel: Identifiable {
    var axis: Axis
    var id: Axis { axis }
    var name: AxisName
    var fontSize: CGFloat
    var scale: CGFloat  // a name that is too long is smaller
    /// Where it is. An axis without a name has a place for one, which the pointer finds.
    var frame: CGRect

    func box(_ color: CGColor) -> Box? {
        name.formula.map {
            let box = FormulaLayout.box($0, size: fontSize, color: color)
            return scale < 1 ? box.scaled(by: scale) : box
        }
    }
}

/// The names of the axes for a sheet, and where they and the numbers go.
@MainActor
final class AxisCache {
    private var named: (version: Int, typed: AxisNames, names: [AxisName])?
    private var counted: (place: AxisPlace, numbers: AxisNumbers)?
    private struct PlacedKey: Equatable {
        var names: [AxisName]
        var place: AxisPlace
        var version: Int
        var chosen: Int?
    }
    private var placed: (key: PlacedKey, labels: [AxisLabel])?

    func names(of model: SheetModel) -> [AxisName] {
        if let named, named.version == model.version, named.typed == model.axisNames {
            return named.names
        }
        let names = Axis.allCases.map { axis in
            model.axisNames[axis].map(model.sheet.axisName) ?? model.fittingName(of: axis)
        }
        named = (model.version, model.axisNames, names)
        return names
    }

    func numbers(_ place: AxisPlace) -> AxisNumbers {
        if let counted, counted.place == place { return counted.numbers }
        let numbers = AxisNumbers(place)
        counted = (place, numbers)
        return numbers
    }

    /// The names, each at the end of its axis: where the first place is free, or else where the
    /// second one is.
    func labels(
        of model: SheetModel, _ place: AxisPlace, isFree: (CGRect) -> Bool
    ) -> [AxisLabel] {
        let key = PlacedKey(
            names: names(of: model), place: place, version: model.version, chosen: model.selectedID)
        if let placed, placed.key == key { return placed.labels }
        var labels: [AxisLabel] = []
        for (axis, name) in zip(Axis.allCases, key.names) {
            var label = AxisLabel(
                axis: axis, name: name, fontSize: place.fontSize, scale: 1, frame: .zero)
            let box = label.box(CGColor(gray: 0, alpha: 1))
            let width = (box?.width ?? 12) + 6
            label.scale = min(1, place.size.width * 0.8 / width)
            let size = CGSize(
                width: width * label.scale, height: (box?.height ?? 16) * label.scale + 2)
            let frames = frames(axis, size, place)
            let isApart = { (frame: CGRect) in !labels.contains { $0.frame.intersects(frame) } }
            label.frame =
                frames.first { isApart($0) && isFree($0) } ?? frames.first(where: isApart)
                ?? frames[0]
            labels.append(label)
        }
        placed = (key, labels)
        return labels
    }

    /// The places for the name of an axis, the best first: at its end, on the one side or the other,
    /// and then farther inside. If the axis is out of sight, they are beside its numbers.
    private func frames(_ axis: Axis, _ label: CGSize, _ place: AxisPlace) -> [CGRect] {
        let size = place.size
        let origin = place.plane.point(0, 0, in: size)
        let room = CGRect(origin: .zero, size: size).insetBy(dx: 3, dy: 3)
        var frames: [CGRect] = []
        func add(_ x: CGFloat, _ y: CGFloat) {
            let frame = CGRect(x: x, y: y, width: label.width, height: label.height)
            if room.contains(frame) && !place.isOnButton(frame) { frames.append(frame) }
        }
        switch axis {
        case .x:  // at the right, above the axis or below its numbers
            let numberHeight: CGFloat = 14
            let above = min(origin.y - 5, size.height - 8 - numberHeight) - label.height
            let below = max(origin.y, 0) + 8 + numberHeight
            for inside in stride(from: 7, to: size.width / 2, by: 8) {
                add(size.width - inside - label.width, above)
                add(size.width - inside - label.width, below)
            }
        case .y:  // at the top, to the right of the axis or to the left of its numbers
            let numbers = numbers(place).y.map(\.frame)
            for y in stride(from: 6, to: size.height / 2, by: 8) {
                let beside = numbers.filter { $0.minY < y + label.height && $0.maxY > y }
                var right = max(origin.x, 0) + 8
                for number in beside where number.maxX > right - 4 { right = number.maxX + 6 }
                add(right, y)
                let left = (beside.map(\.minX) + [min(origin.x, size.width)]).min()!
                add(left - 8 - label.width, y)
            }
        }
        return frames.isEmpty ? [CGRect(origin: room.origin, size: label)] : frames
    }
}

/// The numbers along the axes; along the edge when an axis is out of sight.
@MainActor
struct AxisNumbers {
    struct Number {
        var text: String
        var frame: CGRect
    }
    var x: [Number] = []
    var y: [Number] = []
    var all: [Number] { x + y }

    let font: NSFont

    fileprivate init(_ place: AxisPlace) {
        let (plane, size) = (place.plane, place.size)
        let font = place.numberFont
        self.font = font
        let origin = plane.point(0, 0, in: size)
        let (stepX, stepY) = gridSteps(place)
        func number(_ text: String, at p: CGPoint, _ anchor: UnitPoint) -> Number? {
            let size = NSAttributedString(string: text, attributes: [.font: font])
                .size()
            let frame = CGRect(
                x: p.x - anchor.x * size.width, y: p.y - anchor.y * size.height, width: size.width,
                height: size.height)
            return place.isOnButton(frame) ? nil : Number(text: text, frame: frame)
        }

        let labelY: CGFloat
        let anchorX: UnitPoint
        if origin.y < 0 {
            (labelY, anchorX) = (5, .top)
        } else if origin.y > size.height - 22 {
            (labelY, anchorX) = (size.height - 5, .bottom)
        } else {
            (labelY, anchorX) = (origin.y + 5, .top)
        }
        x = multiples(of: stepX.major, in: plane.xRange(in: size)).compactMap { value in
            guard abs(value) > stepX.major / 2 else { return nil }
            let h = plane.point(value, 0, in: size).x
            return number(
                NumberText.axis(value, step: stepX.major), at: CGPoint(x: h, y: labelY), anchorX)
        }
        let labelX: CGFloat
        let anchorY: UnitPoint
        if origin.x < 40 {
            (labelX, anchorY) = (6, .leading)
        } else if origin.x > size.width - 6 {
            (labelX, anchorY) = (size.width - 6, .trailing)
        } else {
            (labelX, anchorY) = (origin.x - 6, .trailing)
        }
        y = multiples(of: stepY.major, in: plane.yRange(in: size)).compactMap { value in
            guard abs(value) > stepY.major / 2 else { return nil }
            let v = plane.point(0, value, in: size).y
            return number(
                NumberText.axis(value, step: stepY.major), at: CGPoint(x: labelX, y: v), anchorY)
        }
        if origin.x > 12 && origin.x < size.width && origin.y >= 0 && origin.y < size.height - 18,
            let zero = number("0", at: CGPoint(x: origin.x - 5, y: origin.y + 4), .topTrailing)
        {
            x.append(zero)
        }
    }
}

/// The field that opens over the name of an axis, and what can be written there.
struct AxisNameField: View {
    let model: SheetModel
    let label: AxisLabel
    let theme: Theme

    var body: some View {
        let isX = label.axis == .x
        let words = "Such as t (s) or Height (m). Empty: no name"
        VStack(alignment: isX ? .trailing : .leading, spacing: 4) {
            model.nameField(label.axis, label.name, help: words, theme)
            Text(words).font(.system(size: 11)).foregroundStyle(theme.quiet)
                .padding(.horizontal, 6).padding(.vertical, 2)
                .background(theme.paper.opacity(0.9), in: RoundedRectangle(cornerRadius: 4))
        }
        .fixedSize()
        .frame(width: isX ? label.frame.maxX : nil, alignment: .trailing)
        .offset(x: isX ? 0 : label.frame.minX, y: label.frame.midY - NumberField.height / 2)
    }
}
