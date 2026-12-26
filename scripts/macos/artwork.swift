// SPDX-License-Identifier: GPL-3.0-only
// The play mark uses the same proportions as scripts/make-icon.py.
import AppKit

let output = URL(fileURLWithPath: CommandLine.arguments[1], isDirectory: true)
let iconset = output.appendingPathComponent("Orange.iconset")
try FileManager.default.createDirectory(at: iconset, withIntermediateDirectories: true)

func render(_ url: URL, _ width: Int, _ height: Int, scale: CGFloat, _ draw: () -> Void) throws {
    let bitmap = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: width, pixelsHigh: height,
        bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
        colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: bitmap)
    NSGraphicsContext.current!.cgContext.scaleBy(x: scale, y: scale)
    draw()
    NSGraphicsContext.restoreGraphicsState()
    try bitmap.representation(using: .png, properties: [:])!.write(to: url)
}

func rgb(_ r: CGFloat, _ g: CGFloat, _ b: CGFloat) -> NSColor {
    NSColor(srgbRed: r / 255, green: g / 255, blue: b / 255, alpha: 1)
}

func drawIcon() {
    let tile = NSBezierPath(roundedRect: NSRect(x: 100, y: 100, width: 824, height: 824),
                            xRadius: 186, yRadius: 186)
    NSGraphicsContext.saveGraphicsState()
    let shadow = NSShadow()
    shadow.shadowOffset = NSSize(width: 0, height: -10)
    shadow.shadowBlurRadius = 21
    shadow.shadowColor = NSColor.black.withAlphaComponent(0.24)
    shadow.set()
    rgb(230, 78, 17).setFill()
    tile.fill()
    NSGraphicsContext.restoreGraphicsState()
    NSGradient(colors: [rgb(255, 161, 39), rgb(255, 106, 25), rgb(234, 61, 13)])!
        .draw(in: tile, angle: -60)
    NSColor.white.withAlphaComponent(0.25).setStroke()
    tile.lineWidth = 4
    tile.stroke()
    rgb(255, 212, 140).setFill()
    NSBezierPath(roundedRect: NSRect(x: 272, y: 335, width: 45, height: 354),
                 xRadius: 20, yRadius: 20).fill()
    let play = NSBezierPath()
    play.move(to: NSPoint(x: 365, y: 731))
    play.line(to: NSPoint(x: 736, y: 512))
    play.line(to: NSPoint(x: 365, y: 293))
    play.close()
    NSColor.white.set()
    play.lineJoinStyle = .round
    play.lineWidth = 30
    play.fill()
    play.stroke()
}

for size in [16, 32, 128, 256, 512] {
    for factor in 1...2 {
        let n = size * factor
        let filename = "icon_\(size)x\(size)" + (factor == 2 ? "@2x.png" : ".png")
        try render(iconset.appendingPathComponent(filename), n, n, scale: CGFloat(n)/1024, drawIcon)
    }
}

// The icon coordinates in the DMG layout are measured from the top left.
for factor in 1...2 {
    let file = factor == 1 ? "install.png" : "install@2x.png"
    try render(output.appendingPathComponent(file), 540 * factor, 308 * factor, scale: CGFloat(factor)) {
        NSGradient(colors: [rgb(255, 252, 249), rgb(255, 239, 225)])!
            .draw(in: NSRect(x: 0, y: 0, width: 540, height: 308), angle: -90)
        let arrow = NSBezierPath()
        arrow.move(to: NSPoint(x: 239, y: 180))
        arrow.line(to: NSPoint(x: 301, y: 180))
        arrow.move(to: NSPoint(x: 285, y: 196))
        arrow.line(to: NSPoint(x: 301, y: 180))
        arrow.line(to: NSPoint(x: 285, y: 164))
        arrow.lineWidth = 5
        arrow.lineJoinStyle = .round
        arrow.lineCapStyle = .round
        rgb(238, 97, 20).setStroke()
        arrow.stroke()
        let title = "将 Orange Encoder 拖入「应用程序」" as NSString
        let attributes: [NSAttributedString.Key: Any] = [
            .font: NSFont.systemFont(ofSize: 15, weight: .medium),
            .foregroundColor: rgb(106, 64, 40)
        ]
        title.draw(at: NSPoint(x: (540 - title.size(withAttributes: attributes).width)/2, y: 34),
                   withAttributes: attributes)
    }
}
