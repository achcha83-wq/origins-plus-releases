// The TV launcher's pictures for Android TV and Google TV, drawn from assets/logo.png in the app's own font (Inter):
//   res/drawable-xhdpi/banner.png       640x360  (the 320x180 dp app banner: Apps, Favourites, Google TV's Your apps)
//   res/drawable-xxhdpi/banner.png      960x540  (4K launchers)
//   res/drawable-nodpi/channel_logo.png 320x320  (the logo of the app's row on the home screen; HomeRows)
//   res/mipmap-{xhdpi,xxhdpi,xxxhdpi}/ic_launcher.png 96, 144, 192 (square fallback with the ORIGINS+ caption)
// Opaque, an indigo ground that stays visible on a black launcher, the mark and name large and kept clear of the edges
// (Google TV rounds the corners and scales the focused banner up).   swift tools/androidtv/make-banner.swift
import AppKit
import CoreText

let root = URL(fileURLWithPath: CommandLine.arguments.count > 1 ? CommandLine.arguments[1] : FileManager.default.currentDirectoryPath)
let res = root.appendingPathComponent("androidtv/app/src/main/res")
CTFontManagerRegisterFontsForURL(root.appendingPathComponent("assets/fonts/InterVariable.ttf") as CFURL, .process, nil)
guard let logo = NSImage(contentsOf: root.appendingPathComponent("assets/logo.png")) else { fatalError("no assets/logo.png") }

func inter(_ size: CGFloat, _ weight: CGFloat) -> NSFont {
  let wght = 0x77676874 // 'wght'
  let d = CTFontDescriptorCreateWithAttributes([kCTFontFamilyNameAttribute: "Inter Variable", kCTFontVariationAttribute: [wght: weight]] as CFDictionary)
  return CTFontCreateWithFontDescriptor(d, size, nil) as NSFont
}
func ground(_ ctx: CGContext, _ w: CGFloat, _ h: CGFloat) {
  let cs = CGColorSpaceCreateDeviceRGB()
  let g = CGGradient(colorsSpace: cs, colors: [NSColor(srgbRed: 0.17, green: 0.13, blue: 0.40, alpha: 1).cgColor, NSColor(srgbRed: 0.075, green: 0.06, blue: 0.15, alpha: 1).cgColor] as CFArray, locations: [0, 1])!
  ctx.drawLinearGradient(g, start: CGPoint(x: 0, y: h), end: CGPoint(x: w, y: 0), options: [])
}
// the mark: logo.png's circle (centre 256,212 of 512, radius 166, top-left origin) at diameter d, centred on (cx, cy)
func mark(_ cx: CGFloat, _ cy: CGFloat, _ d: CGFloat, caption: Bool) {
  let s = d / 332, side = 512 * s
  let r = NSRect(x: cx - 256 * s, y: cy - (512 - 212) * s, width: side, height: side)
  if caption { logo.draw(in: r) }
  else { // the circle alone
    NSGraphicsContext.saveGraphicsState(); NSBezierPath(ovalIn: NSRect(x: cx - d / 2, y: cy - d / 2, width: d, height: d)).addClip(); logo.draw(in: r); NSGraphicsContext.restoreGraphicsState() }
}
func render(_ w: Int, _ h: Int, _ draw: (CGContext, CGFloat, CGFloat) -> Void) -> Data {
  let rep = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: w, pixelsHigh: h, bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
  NSGraphicsContext.saveGraphicsState(); let g = NSGraphicsContext(bitmapImageRep: rep)!; NSGraphicsContext.current = g; g.imageInterpolation = .high
  draw(g.cgContext, CGFloat(w), CGFloat(h)); g.flushGraphics(); NSGraphicsContext.restoreGraphicsState()
  return rep.representation(using: .png, properties: [:])!
}
func banner(_ k: CGFloat) -> Data {
  return render(Int(640 * k), Int(360 * k)) { ctx, w, h in
    ground(ctx, w, h)
    let d = 142 * k, gap = 30 * k
    let name = NSAttributedString(string: "Origins+", attributes: [.font: inter(83 * k, 735), .foregroundColor: NSColor.white, .kern: -2 * k])
    let x = (w - name.size().width - d - gap) / 2
    mark(x + d / 2, h / 2, d, caption: false)
    name.draw(at: NSPoint(x: x + d + gap, y: (h - name.size().height) / 2 + 4 * k))
  }
}
let logoData = render(320, 320) { ctx, w, h in
  // the row's logo: the mark alone, full and centred on the ground's colour in a circle (launchers show it round or square)
  ground(ctx, w, h); mark(w / 2, h / 2, 236, caption: false)
}
// The square tile has room for the wordmark below the play symbol. Keep the
// entire lockup within the canvas, including the plus on the right.
func icon(_ px: Int) -> Data {
  render(px, px) { _, w, h in
    let scale = w / 464
    mark(w / 2, h / 2 + 44 * scale, 332 * scale, caption: true)
  }
}
func put(_ d: Data, _ path: String) { let u = res.appendingPathComponent(path); try! FileManager.default.createDirectory(at: u.deletingLastPathComponent(), withIntermediateDirectories: true); try! d.write(to: u); print(path) }
put(banner(1), "drawable-xhdpi/banner.png")
put(banner(1.5), "drawable-xxhdpi/banner.png")
put(logoData, "drawable-nodpi/channel_logo.png")
put(icon(96), "mipmap-xhdpi/ic_launcher.png")
put(icon(144), "mipmap-xxhdpi/ic_launcher.png")
put(icon(192), "mipmap-xxxhdpi/ic_launcher.png")
