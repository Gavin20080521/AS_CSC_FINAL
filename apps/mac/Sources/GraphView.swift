// The graph on the right of the window: grid, axes, the curves of the sheet, their names, the value
// under the pointer, and the zoom buttons. Dragging and two fingers move it; pinching and the mouse
// wheel zoom at the pointer.
import AppKit
import SwiftUI

struct GraphView: View {
    @ObservedObject var model: SheetModel
    @ObservedObject var viewport: Viewport
    let theme: Theme
    @StateObject private var hover = Hover()

    var body: some View {
        GeometryReader { geometry in
            let size = geometry.size
            ZStack(alignment: .topLeading) {
                Canvas { context, size in
                    GraphPainter(model: model, plane: viewport.plane, theme: theme, size: size)
                        .paint(context)
                }
                HoverLayer(model: model, viewport: viewport, hover: hover, theme: theme)
                GraphEvents(model: model, hover: hover)
            }
            .onAppear { model.graphSize = size }
            .onChange(of: size) { _, new in model.graphSize = new }
        }
        .background(theme.paper)
        .overlay(alignment: .bottomTrailing) {
            ZoomButtons(model: model, theme: theme).padding(14)
        }
        .accessibilityElement(children: .contain)
        .accessibilityLabel("Graph")
    }
}

/// The bottom right corner, where the zoom buttons are: no labels go there.
private let buttonsCorner = CGSize(width: 190, height: 64)

@MainActor
struct GraphPainter {
    let model: SheetModel
    let plane: Plane
    let theme: Theme
    let size: CGSize

    func paint(_ g: GraphicsContext) {
        grid(g)
        let curves = model.curves.curves(of: model, plane: plane, size: size)
        // The chosen curve last, so that it is on top.
        for curve in curves.sorted(by: { ($0.id == model.selectedID ? 1 : 0) < ($1.id == model.selectedID ? 1 : 0) }) {
            var path = Path()
            for piece in curve.pieces {
                if piece.count == 1 {
                    path.addEllipse(
                        in: CGRect(x: piece[0].x - 1.5, y: piece[0].y - 1.5, width: 3, height: 3))
                } else {
                    path.addLines(piece)
                }
            }
            let chosen = curve.id == model.selectedID
            g.stroke(
                path, with: .color(theme.curve(curve.color)),
                style: StrokeStyle(lineWidth: chosen ? 3 : 2, lineCap: .round, lineJoin: .round))
        }
        names(curves, g)
    }

    private func grid(_ g: GraphicsContext) {
        let xs = plane.xRange(in: size)
        let ys = plane.yRange(in: size)
        let stepX = gridSteps(scale: plane.scaleX)
        let stepY = gridSteps(scale: plane.scaleY)
        func lines(_ dx: Double, _ dy: Double, _ color: Color) {
            var path = Path()
            for x in multiples(of: dx, in: xs) {
                let h = plane.point(x, 0, in: size).x.rounded()
                path.move(to: CGPoint(x: h, y: 0))
                path.addLine(to: CGPoint(x: h, y: size.height))
            }
            for y in multiples(of: dy, in: ys) {
                let v = plane.point(0, y, in: size).y.rounded()
                path.move(to: CGPoint(x: 0, y: v))
                path.addLine(to: CGPoint(x: size.width, y: v))
            }
            g.stroke(path, with: .color(color), lineWidth: 1)
        }
        lines(stepX.minor, stepY.minor, theme.minorGrid)
        lines(stepX.major, stepY.major, theme.majorGrid)

        let origin = plane.point(0, 0, in: size)
        var axes = Path()
        if origin.y >= 0 && origin.y <= size.height {
            axes.move(to: CGPoint(x: 0, y: origin.y.rounded()))
            axes.addLine(to: CGPoint(x: size.width, y: origin.y.rounded()))
        }
        if origin.x >= 0 && origin.x <= size.width {
            axes.move(to: CGPoint(x: origin.x.rounded(), y: 0))
            axes.addLine(to: CGPoint(x: origin.x.rounded(), y: size.height))
        }
        g.stroke(axes, with: .color(theme.axis), lineWidth: 1.25)

        // Numbers along the axes; along the edge when an axis is out of sight.
        let corner = CGRect(
            x: size.width - buttonsCorner.width, y: size.height - buttonsCorner.height,
            width: buttonsCorner.width, height: buttonsCorner.height)
        let labelY: CGFloat
        let anchorX: UnitPoint
        if origin.y < 0 {
            (labelY, anchorX) = (5, .top)
        } else if origin.y > size.height - 22 {
            (labelY, anchorX) = (size.height - 5, .bottom)
        } else {
            (labelY, anchorX) = (origin.y + 5, .top)
        }
        for x in multiples(of: stepX.major, in: xs) where abs(x) > stepX.major / 2 {
            let h = plane.point(x, 0, in: size).x
            label(NumberText.axis(x, step: stepX.major), at: CGPoint(x: h, y: labelY), anchorX, g, avoiding: corner)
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
        for y in multiples(of: stepY.major, in: ys) where abs(y) > stepY.major / 2 {
            let v = plane.point(0, y, in: size).y
            label(NumberText.axis(y, step: stepY.major), at: CGPoint(x: labelX, y: v), anchorY, g, avoiding: corner)
        }
        if origin.x > 12 && origin.x < size.width && origin.y >= 0 && origin.y < size.height - 18 {
            label("0", at: CGPoint(x: origin.x - 5, y: origin.y + 4), .topTrailing, g, avoiding: corner)
        }
    }

    /// A number with a soft background, so that it stays readable over grid lines.
    private func label(
        _ text: String, at p: CGPoint, _ anchor: UnitPoint, _ g: GraphicsContext,
        avoiding corner: CGRect
    ) {
        let resolved = g.resolve(Text(text).font(.system(size: 11)).foregroundStyle(theme.tick))
        let measured = resolved.measure(in: CGSize(width: 400, height: 100))
        let frame = CGRect(
            x: p.x - anchor.x * measured.width, y: p.y - anchor.y * measured.height,
            width: measured.width, height: measured.height)
        guard !frame.intersects(corner) else { return }
        g.fill(
            Path(roundedRect: frame.insetBy(dx: -2, dy: -0.5), cornerRadius: 3),
            with: .color(theme.paper.opacity(0.85)))
        g.draw(resolved, at: p, anchor: anchor)
    }

    /// Each curve's name next to it, near the right edge where there is room: f for f(x) = …, the
    /// whole formula for a short line such as y = x^2.
    private func names(_ curves: [CurveCache.Curve], _ g: GraphicsContext) {
        var taken = [
            CGRect(
                x: size.width - buttonsCorner.width, y: size.height - buttonsCorner.height,
                width: buttonsCorner.width, height: buttonsCorner.height)
        ]
        for curve in curves {
            guard let formula = GraphPainter.name(of: model.lines[curve.line]) else { continue }
            let box = FormulaLayout.box(formula, size: 17, color: theme.inkCG)
            guard box.width < 160 else { continue }
            let points = curve.pieces.flatMap { $0 }.sorted { $0.x > $1.x }
            for p in points.enumerated().filter({ $0.offset % 8 == 0 }).map(\.element) {
                let frame = CGRect(
                    x: p.x + 8, y: p.y - 10 - box.height, width: box.width + 4, height: box.height + 2)
                guard frame.minX > 10, frame.maxX < size.width - 10, frame.minY > 10,
                    frame.maxY < size.height - 10, !taken.contains(where: { $0.intersects(frame) })
                else { continue }
                taken.append(frame.insetBy(dx: -6, dy: -4))
                g.fill(
                    Path(roundedRect: frame.insetBy(dx: -3, dy: -1), cornerRadius: 4),
                    with: .color(theme.paper.opacity(0.8)))
                g.withCGContext { cg in
                    box.draw(cg, CGPoint(x: frame.minX + 2, y: frame.minY + 1 + box.ascent))
                }
                break
            }
        }
    }

    /// The name of a curve on the graph: f for f(x) = …, the formula for y = x^2, and y = … for a
    /// line such as x^2 − 2.
    static func name(of line: LineInfo) -> Formula? {
        guard let formula = line.formula else { return nil }
        if line.kind == .function {
            return formula.kind == .row ? formula.parts.first : nil
        }
        if formula.kind == .row, let first = formula.parts.first, first.kind == .name,
            first.text == "y"
        {
            return formula
        }
        return Formula(
            kind: .row,
            parts: [Formula(kind: .name, text: "y"), Formula(kind: .operatorSign, text: "="), formula])
    }
}

/// The point of the nearest curve under the pointer, and its value.
@MainActor
struct HoverInfo {
    var curve: CurveCache.Curve
    var x: Double
    var y: Double
    var text: String

    @MainActor
    static func find(_ model: SheetModel, plane: Plane, size: CGSize, at location: CGPoint)
        -> HoverInfo?
    {
        let curves = model.curves.curves(of: model, plane: plane, size: size)
        guard let (curve, point) = CurveCache.nearest(to: location, in: curves, within: 24) else {
            return nil
        }
        let x = plane.x(at: point.x, in: size)
        var y = model.sheet.value(curve.line, at: x)
        if !y.isFinite { y = plane.y(at: point.y, in: size) }
        let line = model.lines[curve.line]
        let xText = NumberText.coordinate(x, scale: plane.scaleX)
        let yText = NumberText.short(y)
        let text = line.kind == .function && !line.name.isEmpty
            ? "\(line.name)(\(xText)) = \(yText)" : "(\(xText), \(yText))"
        return HoverInfo(curve: curve, x: x, y: y, text: text)
    }
}

struct HoverLayer: View {
    @ObservedObject var model: SheetModel
    @ObservedObject var viewport: Viewport
    @ObservedObject var hover: Hover
    let theme: Theme

    var body: some View {
        Canvas { g, size in
            guard let location = hover.location,
                let info = HoverInfo.find(model, plane: viewport.plane, size: size, at: location)
            else { return }
            let q = viewport.plane.point(info.x, info.y, in: size)
            guard q.y > -20 && q.y < size.height + 20 else { return }
            g.fill(
                Path(ellipseIn: CGRect(x: q.x - 7, y: q.y - 7, width: 14, height: 14)),
                with: .color(theme.paper))
            g.fill(
                Path(ellipseIn: CGRect(x: q.x - 5, y: q.y - 5, width: 10, height: 10)),
                with: .color(theme.curve(info.curve.color)))
            let text = g.resolve(
                Text(info.text).font(.system(size: 13, weight: .semibold)).foregroundStyle(theme.ink))
            let measured = text.measure(in: size)
            let width = measured.width + 20
            let height = measured.height + 12
            let x = q.x + 16 + width < size.width - 8 ? q.x + 16 : max(8, q.x - 16 - width)
            let y = min(max(q.y - height / 2, 8), size.height - height - 8)
            let card = Path(
                roundedRect: CGRect(x: x, y: y, width: width, height: height), cornerRadius: 8)
            g.fill(card, with: .color(theme.sheet))
            g.stroke(card, with: .color(theme.majorGrid), lineWidth: 1)
            g.draw(text, at: CGPoint(x: x + 10, y: y + 6), anchor: .topLeading)
        }
        .allowsHitTesting(false)
    }
}

/// The mouse and the trackpad on the graph.
final class GraphEventView: NSView {
    weak var model: SheetModel?
    weak var hover: Hover?
    private var pressed: CGPoint?
    private var dragged = false

    override var isFlipped: Bool { true }
    override var mouseDownCanMoveWindow: Bool { false }
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }

    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        trackingAreas.forEach(removeTrackingArea)
        addTrackingArea(
            NSTrackingArea(
                rect: bounds, options: [.mouseMoved, .mouseEnteredAndExited, .activeInKeyWindow],
                owner: self))
    }

    func location(of event: NSEvent) -> CGPoint { convert(event.locationInWindow, from: nil) }

    func move(dx: CGFloat, dy: CGFloat) { model?.viewport.plane.move(dx: dx, dy: dy) }

    func zoom(by factor: Double, at point: CGPoint) {
        model?.viewport.plane.zoom(by: factor, at: point, in: bounds.size)
    }

    override func mouseDown(with event: NSEvent) {
        pressed = location(of: event)
        dragged = false
    }

    override func mouseDragged(with event: NSEvent) {
        if !dragged, let pressed {
            let p = location(of: event)
            if hypot(p.x - pressed.x, p.y - pressed.y) >= 3 {
                dragged = true
                NSCursor.closedHand.set()
                hover?.location = nil
            }
        }
        move(dx: event.deltaX, dy: event.deltaY)
    }

    override func mouseUp(with event: NSEvent) {
        if dragged {
            NSCursor.arrow.set()
        } else if let model {
            // A click on a curve chooses its line.
            let size = bounds.size
            let curves = model.curves.curves(of: model, plane: model.viewport.plane, size: size)
            if let (curve, _) = CurveCache.nearest(to: location(of: event), in: curves, within: 8) {
                window?.makeFirstResponder(nil)
                model.select(curve.id)
            }
        }
        pressed = nil
        dragged = false
    }

    override func scrollWheel(with event: NSEvent) {
        if event.hasPreciseScrollingDeltas {  // two fingers on a trackpad
            move(dx: event.scrollingDeltaX, dy: event.scrollingDeltaY)
        } else if event.scrollingDeltaY != 0 {  // a mouse wheel
            zoom(by: pow(1.1, event.scrollingDeltaY), at: location(of: event))
        } else {
            move(dx: event.scrollingDeltaX * 20, dy: 0)
        }
        hover?.location = location(of: event)
    }

    override func magnify(with event: NSEvent) {
        zoom(by: 1 + event.magnification, at: location(of: event))
    }

    override func mouseMoved(with event: NSEvent) { hover?.location = location(of: event) }
    override func mouseExited(with event: NSEvent) { hover?.location = nil }
}

struct GraphEvents: NSViewRepresentable {
    let model: SheetModel
    let hover: Hover

    func makeNSView(context: Context) -> GraphEventView {
        let view = GraphEventView()
        view.model = model
        view.hover = hover
        return view
    }

    func updateNSView(_ view: GraphEventView, context: Context) {
        view.model = model
        view.hover = hover
    }
}

struct ZoomButtons: View {
    let model: SheetModel
    let theme: Theme

    var body: some View {
        HStack(spacing: 0) {
            button("minus", "Zoom Out (⌘−)") { model.zoom(by: 1 / 1.5) }
            Divider().frame(height: 16)
            button("plus", "Zoom In (⌘+)") { model.zoom(by: 1.5) }
            Divider().frame(height: 16)
            button("arrow.up.and.down", "Fit the Curves (⌥⌘0)") { model.fitCurves() }
            Divider().frame(height: 16)
            button("scope", "Standard View (⌘0)") { model.standardView() }
        }
        .background(
            RoundedRectangle(cornerRadius: 8).fill(theme.sheet)
                .overlay(RoundedRectangle(cornerRadius: 8).stroke(theme.majorGrid)))
    }

    private func button(_ symbol: String, _ help: String, _ action: @escaping () -> Void)
        -> some View
    {
        Button(action: action) {
            Image(systemName: symbol)
                .font(.system(size: 12, weight: .medium)).foregroundStyle(theme.ink)
                .frame(width: 34, height: 28).contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .help(help)
        .accessibilityLabel(help)
    }
}
