// SPDX-License-Identifier: MIT
// Draws the app's icon: a road at night in a police car's red and blue light. draw_icon.swift <out.png>, 1024 x 1024.
import AppKit

let side = 1024.0
let context = CGContext(data: nil, width: Int(side), height: Int(side), bitsPerComponent: 8, bytesPerRow: 0,
                        space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!

func color(_ red: Double, _ green: Double, _ blue: Double, _ alpha: Double = 1) -> CGColor {
    CGColor(srgbRed: red, green: green, blue: blue, alpha: alpha)
}
func gradient(_ stops: [(Double, CGColor)]) -> CGGradient {
    CGGradient(colorsSpace: CGColorSpace(name: CGColorSpace.sRGB)!, colors: stops.map { $0.1 } as CFArray, locations: stops.map { CGFloat($0.0) })!
}
func shape(_ points: [(Double, Double)]) -> CGPath {
    let path = CGMutablePath()
    path.addLines(between: points.map { CGPoint(x: $0.0, y: $0.1) })
    path.closeSubpath()
    return path
}
func glow(_ x: Double, _ y: Double, _ radius: Double, _ stops: [(Double, CGColor)]) {
    context.drawRadialGradient(gradient(stops), startCenter: CGPoint(x: x, y: y), startRadius: 0, endCenter: CGPoint(x: x, y: y), endRadius: radius, options: [])
}

// the shape of a Mac's icon: 824 of 1024, with room for the shadow
let tile = CGRect(x: 100, y: 100, width: 824, height: 824)
let outline = CGPath(roundedRect: tile, cornerWidth: 185, cornerHeight: 185, transform: nil)
context.saveGState()
context.setShadow(offset: CGSize(width: 0, height: -10), blur: 24, color: color(0, 0, 0, 0.45))
context.addPath(outline)
context.setFillColor(color(0.02, 0.03, 0.06))
context.fillPath()
context.restoreGState()
context.addPath(outline)
context.clip()

let horizon = 560.0, middle = 512.0
context.drawLinearGradient(gradient([(0, color(0.10, 0.13, 0.24)), (1, color(0.01, 0.01, 0.04))]), start: CGPoint(x: middle, y: horizon), end: CGPoint(x: middle, y: 924), options: [])
context.setFillColor(color(0.03, 0.04, 0.07))
context.fill(CGRect(x: 100, y: 100, width: 824, height: horizon - 100))
context.addPath(shape([(-60, 100), (470, horizon), (554, horizon), (1084, 100)]))
context.setFillColor(color(0.11, 0.12, 0.16))
context.fillPath()

// the road's lines run to one point
let far = horizon + 40
func across(_ at: Double, _ y: Double) -> Double { middle + at * (far - y) }
func line(_ from: Double, _ to: Double, _ low: Double, _ high: Double, _ fill: CGColor) {
    context.addPath(shape([(across(from, low), low), (across(from, high), high), (across(to, high), high), (across(to, low), low)]))
    context.setFillColor(fill)
    context.fillPath()
}
line(-1.03, -0.97, 100, horizon, color(0.92, 0.94, 1, 0.9))
line(0.97, 1.03, 100, horizon, color(0.92, 0.94, 1, 0.9))
for (low, high) in [(100.0, 215.0), (300.0, 380.0), (430.0, 475.0), (503.0, 526.0)] { line(-0.045, 0.045, low, high, color(1, 0.80, 0.18)) }

// the light: red from the left, blue from the right
context.setBlendMode(.screen)
glow(345, horizon + 30, 620, [(0, color(1, 0.10, 0.12, 0.95)), (0.35, color(0.85, 0.02, 0.06, 0.45)), (1, color(0.5, 0, 0, 0))])
glow(679, horizon + 30, 620, [(0, color(0.12, 0.35, 1, 0.95)), (0.35, color(0.03, 0.16, 0.95, 0.45)), (1, color(0, 0, 0.5, 0))])
context.setBlendMode(.normal)

// the light bar
let bar = CGRect(x: 262, y: horizon - 6, width: 500, height: 96)
context.addPath(CGPath(roundedRect: bar, cornerWidth: 34, cornerHeight: 34, transform: nil))
context.setFillColor(color(0.03, 0.03, 0.05))
context.fillPath()
func lamp(_ x: Double, _ dark: CGColor, _ light: CGColor) {
    let box = CGRect(x: x, y: bar.minY + 14, width: 204, height: 68)
    context.saveGState()
    context.addPath(CGPath(roundedRect: box, cornerWidth: 24, cornerHeight: 24, transform: nil))
    context.clip()
    context.setFillColor(dark)
    context.fill(box)
    glow(box.midX, box.midY, 120, [(0, color(1, 1, 1)), (0.35, light), (1, dark)])
    context.restoreGState()
}
lamp(bar.minX + 16, color(0.75, 0, 0.04), color(1, 0.35, 0.32))
lamp(bar.maxX - 220, color(0, 0.12, 0.85), color(0.40, 0.62, 1))

let png = NSBitmapImageRep(cgImage: context.makeImage()!).representation(using: .png, properties: [:])!
try png.write(to: URL(fileURLWithPath: CommandLine.arguments[1]))
