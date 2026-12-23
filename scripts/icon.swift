import AppKit

let base = URL(fileURLWithPath: CommandLine.arguments[1])
for size in [16, 32, 128, 256, 512] {
  for scale in [1, 2] {
    let n = size * scale
    let image = NSBitmapImageRep(
      bitmapDataPlanes: nil, pixelsWide: n, pixelsHigh: n, bitsPerSample: 8, samplesPerPixel: 4,
      hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
    let context = NSGraphicsContext(bitmapImageRep: image)!
    NSGraphicsContext.current = context
    let c = context.cgContext
    c.scaleBy(x: CGFloat(n) / 1024, y: CGFloat(n) / 1024)
    let path = NSBezierPath(
      roundedRect: NSRect(x: 65, y: 65, width: 894, height: 894), xRadius: 211, yRadius: 211)
    NSGradient(
      starting: NSColor(srgbRed: 0.19, green: 0.24, blue: 0.43, alpha: 1),
      ending: NSColor(srgbRed: 0.05, green: 0.07, blue: 0.15, alpha: 1))!.draw(in: path, angle: -75)
    let colors = [0x3de1bc, 0x68b4ff, 0xffffff, 0x9d8aff, 0xff8678]
    for (i, h) in [144, 312, 526, 348, 176].enumerated() {
      let v = colors[i]
      NSColor(
        srgbRed: CGFloat(v >> 16) / 255, green: CGFloat((v >> 8) & 255) / 255,
        blue: CGFloat(v & 255) / 255, alpha: 1
      ).setFill()
      NSBezierPath(
        roundedRect: NSRect(x: 219 + i * 124, y: 512 - h / 2, width: 88, height: h), xRadius: 42,
        yRadius: 42
      ).fill()
      if i == 0 || i == 4 {
        for y in [270, 668] {
          NSBezierPath(
            roundedRect: NSRect(x: 219 + i * 124, y: y, width: 88, height: 88), xRadius: 15,
            yRadius: 15
          ).fill()
        }
      }
    }
    let name = "icon_\(size)x\(size)" + (scale == 1 ? "" : "@2x") + ".png"
    try image.representation(using: .png, properties: [:])!.write(
      to: base.appendingPathComponent(name))
  }
}
