// Turns the app icon artwork (a full-bleed square PNG) into a macOS .iconset: the artwork is clipped to a rounded tile
// on Apple's 1024 px icon grid (824 px body, 100 px margins) with a drop shadow, at every size. `make app` then turns
// the .iconset into AppIcon.icns with iconutil.
//
//   swift tools/make_icon.swift assets/AppIcon.png build/AppIcon.iconset
import AppKit

let args = CommandLine.arguments
guard args.count == 3, let art = NSImage(contentsOfFile: args[1]),
      let cgArt = art.cgImage(forProposedRect: nil, context: nil, hints: nil) else {
    FileHandle.standardError.write("usage: make_icon.swift <artwork.png> <out.iconset>\n".data(using: .utf8)!)
    exit(1)
}
let outDir = args[2]
try? FileManager.default.createDirectory(atPath: outDir, withIntermediateDirectories: true)

// Draws on a 1024 x 1024 canvas; the caller scales the context.
func draw(_ c: CGContext) {
    let body = CGRect(x: 100, y: 100, width: 824, height: 824)
    let tile = CGPath(roundedRect: body, cornerWidth: 185, cornerHeight: 185, transform: nil)

    c.saveGState()
    c.setShadow(offset: CGSize(width: 0, height: -12), blur: 28, color: CGColor(gray: 0, alpha: 0.35))
    c.addPath(tile)
    c.setFillColor(CGColor(gray: 0, alpha: 1))
    c.fillPath()
    c.restoreGState()

    c.saveGState()
    c.addPath(tile)
    c.clip()
    c.interpolationQuality = .high
    c.draw(cgArt, in: body)
    c.restoreGState()
}

func writePNG(pixels: Int, to path: String) {
    let rep = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: pixels, pixelsHigh: pixels, bitsPerSample: 8,
                               samplesPerPixel: 4, hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB,
                               bytesPerRow: 0, bitsPerPixel: 0)!
    let ctx = NSGraphicsContext(bitmapImageRep: rep)!
    let c = ctx.cgContext
    c.scaleBy(x: CGFloat(pixels) / 1024, y: CGFloat(pixels) / 1024)
    draw(c)
    ctx.flushGraphics()
    try! rep.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: path))
}

for size in [16, 32, 128, 256, 512] {
    writePNG(pixels: size, to: "\(outDir)/icon_\(size)x\(size).png")
    writePNG(pixels: size * 2, to: "\(outDir)/icon_\(size)x\(size)@2x.png")
}
