// Compares the icon that macOS shows for an app with the drawings it was made from, at the sizes it is
// shown at: check-icon APP PICTURE.png DRAWING.png... An icon file can be whole and still come out as
// noise, when a picture in it is under a type that macOS reads as another format. Which drawing it uses
// at which size is up to it, so each size may be like any of them. The picture has macOS's icon in its top
// row and a drawing in each row below.
import AppKit

guard CommandLine.arguments.count > 3 else { exit (2) }

let app = CommandLine.arguments[1]
let drawings = CommandLine.arguments[3...].compactMap { NSImage (contentsOfFile: $0) }
let sizes = [16, 32, 44, 64, 128, 256]

func bitmap (_ width: Int, _ height: Int, _ draw: () -> Void) -> NSBitmapImageRep
{
    let made = NSBitmapImageRep (bitmapDataPlanes: nil, pixelsWide: width, pixelsHigh: height, bitsPerSample: 8, samplesPerPixel: 4,
                                 hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: width * 4, bitsPerPixel: 32)!
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = NSGraphicsContext (bitmapImageRep: made)
    NSGraphicsContext.current?.imageInterpolation = .high
    NSColor.white.setFill()
    NSRect (x: 0, y: 0, width: width, height: height).fill()
    draw()
    NSGraphicsContext.restoreGraphicsState()
    return made
}

// The mean over every colour of every pixel, from 0 to 255.
func difference (_ a: NSImage, _ b: NSImage, _ size: Int) -> Double
{
    let square = NSRect (x: 0, y: 0, width: size, height: size)
    let first = bitmap (size, size) { a.draw (in: square) }
    let second = bitmap (size, size) { b.draw (in: square) }
    guard let one = first.bitmapData, let other = second.bitmapData else { return 255 }

    var sum = 0

    for i in 0 ..< size * size * 4 { sum += abs (Int (one[i]) - Int (other[i])) }

    return Double (sum) / Double (size * size * 3) // none of it is see-through
}

var icon = NSImage()
var wrong: [Int] = []

// macOS may still be getting to know an app that was only just installed.
for _ in 1 ... 10
{
    icon = NSWorkspace.shared.icon (forFile: app)
    let differences = sizes.map { size in drawings.map { difference (icon, $0, size) }.min() ?? 255 }
    wrong = zip (sizes, differences).filter { $0.1 > 25 }.map { $0.0 } // the right one has about 5, noise about 100
    print ("The icon's difference from its drawings: " + zip (sizes, differences).map { "\($0.0) px " + String (format: "%.1f", $0.1) }.joined (separator: ", "))

    if wrong.isEmpty { break }

    Thread.sleep (forTimeInterval: 2)
}

let row = 256 + 16
let sheet = bitmap (sizes.reduce (8) { $0 + $1 + 8 }, row * (1 + drawings.count))
{
    for (line, image) in ([icon] + drawings).reversed().enumerated()
    {
        var x = 8

        for size in sizes
        {
            image.draw (in: NSRect (x: x, y: line * row + 8, width: size, height: size))
            x += size + 8
        }
    }
}

try sheet.representation (using: .png, properties: [:])?.write (to: URL (fileURLWithPath: CommandLine.arguments[2]))

if !wrong.isEmpty
{
    print ("macOS shows another icon than the one that was drawn at these sizes: \(wrong)")
    exit (1)
}
