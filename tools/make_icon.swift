// Draws the app icon and writes a macOS .iconset (all sizes). `make app` turns it into AppIcon.icns with iconutil.
//
//   swift tools/make_icon.swift build/AppIcon.iconset
//
// The design: a head seen from the front, with a tilted ring around it carrying three glowing tracking dots, on a
// dark blue rounded square laid out on Apple's 1024 px icon grid (824 px body, 100 px margins).
import AppKit

let outDir = CommandLine.arguments.count > 1 ? CommandLine.arguments[1] : "AppIcon.iconset"
try? FileManager.default.createDirectory(atPath: outDir, withIntermediateDirectories: true)

func color(_ hex: UInt32, _ alpha: CGFloat = 1) -> CGColor {
    CGColor(srgbRed: CGFloat((hex >> 16) & 0xff) / 255, green: CGFloat((hex >> 8) & 0xff) / 255,
            blue: CGFloat(hex & 0xff) / 255, alpha: alpha)
}

// Draws on a 1024 x 1024 canvas (origin bottom left); the caller scales the context.
func draw(_ c: CGContext) {
    let body = CGRect(x: 100, y: 100, width: 824, height: 824)
    let shape = CGPath(roundedRect: body, cornerWidth: 185, cornerHeight: 185, transform: nil)

    // Drop shadow under the tile.
    c.saveGState()
    c.setShadow(offset: CGSize(width: 0, height: -12), blur: 28, color: color(0x000000, 0.35))
    c.addPath(shape)
    c.setFillColor(color(0x10162e))
    c.fillPath()
    c.restoreGState()

    // Background: deep blue gradient with a soft light from the top.
    c.saveGState()
    c.addPath(shape)
    c.clip()
    let space = CGColorSpace(name: CGColorSpace.sRGB)!
    let bg = CGGradient(colorsSpace: space, colors: [color(0x2a3f8f), color(0x0e1430)] as CFArray,
                        locations: [0, 1])!
    c.drawLinearGradient(bg, start: CGPoint(x: 512, y: 924), end: CGPoint(x: 512, y: 100), options: [])
    let glow = CGGradient(colorsSpace: space, colors: [color(0x5b8cff, 0.35), color(0x5b8cff, 0)] as CFArray,
                          locations: [0, 1])!
    c.drawRadialGradient(glow, startCenter: CGPoint(x: 512, y: 640), startRadius: 0,
                         endCenter: CGPoint(x: 512, y: 640), endRadius: 430, options: [])
    c.restoreGState()

    let ringCenter = CGPoint(x: 512, y: 612)
    let tilt = CGAffineTransform(translationX: ringCenter.x, y: ringCenter.y).rotated(by: 0.18)
    let ellipse = CGAffineTransform(scaleX: 300, y: 92).concatenating(tilt)
    // Half of the ring: angles 0...pi are the far side (behind the head), pi...2pi the near side.
    func ringHalf(near: Bool) -> CGPath {
        let path = CGMutablePath()
        path.addArc(center: .zero, radius: 1, startAngle: near ? .pi : 0, endAngle: near ? 2 * .pi : .pi,
                    clockwise: false, transform: ellipse)
        return path
    }
    c.setLineCap(.butt)

    // Far half of the ring, dimmer, drawn before the head so the head covers it.
    c.addPath(ringHalf(near: false))
    c.setStrokeColor(color(0x5ee7ff, 0.45))
    c.setLineWidth(22)
    c.strokePath()

    // Head and shoulders.
    let head = CGMutablePath()
    head.addEllipse(in: CGRect(x: 512 - 150, y: 470, width: 300, height: 340))
    let shoulders = CGMutablePath()
    shoulders.move(to: CGPoint(x: 232, y: 100))
    shoulders.addCurve(to: CGPoint(x: 512, y: 430), control1: CGPoint(x: 240, y: 330), control2: CGPoint(x: 380, y: 430))
    shoulders.addCurve(to: CGPoint(x: 792, y: 100), control1: CGPoint(x: 644, y: 430), control2: CGPoint(x: 784, y: 330))
    shoulders.closeSubpath()
    let person = CGGradient(colorsSpace: space, colors: [color(0xf4f7ff), color(0xb9c6ea)] as CFArray,
                            locations: [0, 1])!
    c.saveGState()
    c.addPath(shape)
    c.clip()
    c.addPath(head)
    c.addPath(shoulders)
    c.clip()
    c.drawLinearGradient(person, start: CGPoint(x: 512, y: 810), end: CGPoint(x: 512, y: 100), options: [])
    c.restoreGState()

    // Near half of the ring, glowing, over the head.
    c.saveGState()
    c.setShadow(offset: .zero, blur: 18, color: color(0x5ee7ff, 0.8))
    c.addPath(ringHalf(near: true))
    c.setStrokeColor(color(0x5ee7ff))
    c.setLineWidth(26)
    c.strokePath()
    c.restoreGState()

    // Three tracking dots on the front of the ring.
    for angle in [-2.35, -1.57, -0.79] {
        let p = CGPoint(x: cos(angle), y: sin(angle)).applying(ellipse)
        c.saveGState()
        c.setShadow(offset: .zero, blur: 30, color: color(0x9dffb0, 1))
        c.setFillColor(color(0xd8ffe0))
        c.fillEllipse(in: CGRect(x: p.x - 34, y: p.y - 34, width: 68, height: 68))
        c.restoreGState()
        c.setFillColor(color(0x3ef07a))
        c.fillEllipse(in: CGRect(x: p.x - 22, y: p.y - 22, width: 44, height: 44))
        c.setFillColor(color(0xffffff, 0.9))
        c.fillEllipse(in: CGRect(x: p.x - 9, y: p.y - 2, width: 14, height: 14))
    }
}

func writePNG(pixels: Int, to path: String) {
    let rep = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: pixels, pixelsHigh: pixels, bitsPerSample: 8,
                               samplesPerPixel: 4, hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB,
                               bytesPerRow: 0, bitsPerPixel: 0)!
    let ctx = NSGraphicsContext(bitmapImageRep: rep)!
    let c = ctx.cgContext
    c.interpolationQuality = .high
    c.scaleBy(x: CGFloat(pixels) / 1024, y: CGFloat(pixels) / 1024)
    draw(c)
    ctx.flushGraphics()
    try! rep.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: path))
}

for size in [16, 32, 128, 256, 512] {
    writePNG(pixels: size, to: "\(outDir)/icon_\(size)x\(size).png")
    writePNG(pixels: size * 2, to: "\(outDir)/icon_\(size)x\(size)@2x.png")
}
