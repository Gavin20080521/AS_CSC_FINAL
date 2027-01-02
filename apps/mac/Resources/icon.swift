// Draws the icon of Calc, two curves on graph paper that cross like an x, in the sizes that macOS
// wants. Calc.icns is made with it, and only again when something here changes:
//
//     xcrun swift apps/mac/Resources/icon.swift /tmp/Calc.iconset
//     iconutil -c icns /tmp/Calc.iconset -o apps/mac/Resources/Calc.icns
import AppKit

func color(_ value: UInt32) -> CGColor {
    CGColor(
        srgbRed: CGFloat(value >> 16 & 0xFF) / 255, green: CGFloat(value >> 8 & 0xFF) / 255,
        blue: CGFloat(value & 0xFF) / 255, alpha: 1)
}

/// Apple's template for macOS 11 and later: on 1024 points, a square of 824 whose corners are
/// rounded a little softer than by a circle. `corner` is the lower left one, counterclockwise, in
/// parts of its radius; the others are the same, turned around.
func square(_ rect: CGRect) -> CGPath {
    let radius: CGFloat = 185.4
    let corner: [(CGFloat, CGFloat)] = [
        (0, 1.528665),
        (0, 1.08849296), (0, 0.86840694), (0.07491139, 0.63149379),
        (0.16905956, 0.37282383), (0.37282383, 0.16905956), (0.63149379, 0.07491139),
        (0.86840694, 0), (1.08849296, 0), (1.528665, 0),
    ]
    let path = CGMutablePath()
    for turn in 0..<4 {
        let points = corner.map { x, y in
            var p = CGPoint(x: x * radius - rect.width / 2, y: y * radius - rect.height / 2)
            for _ in 0..<turn { p = CGPoint(x: -p.y, y: p.x) }
            return CGPoint(x: rect.midX + p.x, y: rect.midY + p.y)
        }
        if turn == 0 { path.move(to: points[0]) } else { path.addLine(to: points[0]) }
        for i in stride(from: 1, to: points.count, by: 3) {
            path.addCurve(to: points[i + 2], control1: points[i], control2: points[i + 1])
        }
    }
    path.closeSubpath()
    return path
}

func draw(_ g: CGContext, in square: CGRect, pixels: Int) {
    let isSmall = pixels <= 32  // only what can be seen there: no grid, no point, and wider lines
    func stroke(_ path: CGPath, _ value: UInt32, _ width: CGFloat) {
        g.addPath(path)
        g.setStrokeColor(color(value))
        g.setLineWidth(width)
        g.setLineCap(.round)
        g.setLineJoin(.round)
        g.strokePath()
    }
    func cross(at distance: CGFloat, _ value: UInt32, _ width: CGFloat) {
        for d in Set([-distance, distance]) {
            let path = CGMutablePath()
            path.move(to: CGPoint(x: square.midX + d, y: square.minY))
            path.addLine(to: CGPoint(x: square.midX + d, y: square.maxY))
            path.move(to: CGPoint(x: square.minX, y: square.midY + d))
            path.addLine(to: CGPoint(x: square.maxX, y: square.midY + d))
            stroke(path, value, width)
        }
    }
    func curve(_ sign: CGFloat, _ value: UInt32) {
        let half = square.width / 2
        let path = CGMutablePath()
        for i in 0...200 {
            let x = -0.66 + 1.32 * CGFloat(i) / 200
            let p = CGPoint(
                x: square.midX + x * half, y: square.midY + sign * 0.6 * tanh(2.35 * x) * half)
            if i == 0 { path.move(to: p) } else { path.addLine(to: p) }
        }
        stroke(path, value, isSmall ? 108 : 78)
    }
    func dot(_ radius: CGFloat, _ value: UInt32) {
        g.setFillColor(color(value))
        g.fillEllipse(
            in: CGRect(
                x: square.midX - radius, y: square.midY - radius, width: 2 * radius,
                height: 2 * radius))
    }

    let paper = CGGradient(
        colorsSpace: CGColorSpace(name: CGColorSpace.sRGB),
        colors: [color(0xFFFFFF), color(0xE4EEE2)] as CFArray, locations: [0, 1])!
    g.drawLinearGradient(
        paper, start: CGPoint(x: square.midX, y: square.maxY),
        end: CGPoint(x: square.midX, y: square.minY), options: [])
    if !isSmall {
        cross(at: square.width / 5, 0xCBDDC8, 5)
        cross(at: square.width * 2 / 5, 0xCBDDC8, 5)
    }
    cross(at: 0, 0x93AC99, isSmall ? 20 : 9)
    curve(-1, 0xF47230)
    curve(1, 0x257DE0)
    if !isSmall {
        dot(72, 0xFFFFFF)
        dot(52, 0x16211B)
    }
}

func icon(pixels: Int) -> NSBitmapImageRep {
    let g = CGContext(
        data: nil, width: pixels, height: pixels, bitsPerComponent: 8, bytesPerRow: 0,
        space: CGColorSpace(name: CGColorSpace.sRGB)!,
        bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    let scale = CGFloat(pixels) / 1024
    g.scaleBy(x: scale, y: scale)
    let rect = CGRect(x: 100, y: 100, width: 824, height: 824)
    let shape = square(rect)
    g.saveGState()
    g.setShadow(
        offset: CGSize(width: 0, height: -10 * scale), blur: 20 * scale,
        color: CGColor(gray: 0, alpha: 0.3))
    g.addPath(shape)
    g.setFillColor(color(0xFFFFFF))
    g.fillPath()
    g.restoreGState()
    g.addPath(shape)
    g.clip()
    draw(g, in: rect, pixels: pixels)
    return NSBitmapImageRep(cgImage: g.makeImage()!)
}

guard CommandLine.arguments.count == 2 else {
    print("usage: icon.swift FOLDER.iconset")
    exit(2)
}
let folder = URL(fileURLWithPath: CommandLine.arguments[1])
try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
for points in [16, 32, 128, 256, 512] {
    for scale in [1, 2] {
        let name = "icon_\(points)x\(points)\(scale == 2 ? "@2x" : "").png"
        let png = icon(pixels: points * scale).representation(using: .png, properties: [:])!
        try png.write(to: folder.appendingPathComponent(name))
    }
}
