// Colours, fonts and small drawing helpers shared by the whole window. The values match the Windows app (ui.h).
import Cocoa

func rgb(_ r: Int, _ g: Int, _ b: Int, _ a: CGFloat = 1) -> NSColor {
    NSColor(srgbRed: CGFloat(r) / 255, green: CGFloat(g) / 255, blue: CGFloat(b) / 255, alpha: a)
}

struct Theme {
    let dark: Bool
    var accent: NSColor { dark ? rgb(140, 150, 255) : rgb(79, 70, 229) }
    var accentHot: NSColor { dark ? rgb(165, 173, 255) : rgb(67, 56, 202) }
    var accentSoft: NSColor { dark ? rgb(50, 53, 88) : rgb(238, 242, 255) }
    var accentLine: NSColor { dark ? rgb(72, 78, 130) : rgb(199, 210, 254) }
    var onAccent: NSColor { dark ? rgb(18, 20, 38) : .white }
    var bg: NSColor { dark ? rgb(28, 29, 32) : rgb(233, 235, 239) }
    var panel: NSColor { dark ? rgb(38, 40, 44) : rgb(247, 248, 250) }
    var bar: NSColor { dark ? rgb(43, 45, 49) : .white }
    var tabBar: NSColor { dark ? rgb(24, 25, 28) : rgb(226, 229, 235) }
    var tabBarTint: NSColor { dark ? rgb(46, 42, 78) : rgb(206, 212, 246) }   // right end of the tab row gradient
    var surface: NSColor { dark ? rgb(30, 31, 34) : .white }
    var line: NSColor { dark ? rgb(64, 67, 74) : rgb(218, 221, 228) }
    var text: NSColor { dark ? rgb(230, 232, 236) : rgb(31, 36, 48) }
    var muted: NSColor { dark ? rgb(152, 158, 170) : rgb(107, 114, 128) }
    var hover: NSColor { dark ? rgb(60, 63, 70) : rgb(236, 238, 242) }
    var press: NSColor { dark ? rgb(76, 79, 87) : rgb(220, 223, 230) }
    var icon: NSColor { dark ? rgb(206, 210, 218) : rgb(60, 66, 80) }
    var disabled: NSColor { dark ? rgb(102, 106, 115) : rgb(175, 180, 190) }
    var pageShadow: NSColor { dark ? rgb(12, 12, 14) : rgb(196, 200, 208) }

    static var current: Theme { Theme(dark: NSApp.effectiveAppearance.bestMatch(from: [.darkAqua, .aqua]) == .darkAqua) }
}

/// Tool colours of the left pane, the same set as on Windows.
enum Tint {
    static let red = rgb(220, 68, 55), green = rgb(5, 150, 105), blue = rgb(59, 130, 246), violet = rgb(139, 92, 246)
    static let teal = rgb(8, 145, 178), pink = rgb(219, 39, 119), amber = rgb(217, 150, 10), orange = rgb(234, 120, 20)
}

enum Fonts {
    /// The app's own fonts (Sarabun for text, Prompt for headings) are bundled in the app and registered for this process only.
    static func register() {
        guard let dir = Bundle.main.resourceURL else { return }
        for name in ["Sarabun-Regular", "Prompt-Medium", "Prompt-SemiBold"] {
            CTFontManagerRegisterFontsForURL(dir.appendingPathComponent(name + ".ttf") as CFURL, .process, nil)
        }
    }
    // Callers pass the nominal size; the real size is a little smaller because both faces look large next to the system font.
    static func body(_ size: CGFloat = 13) -> NSFont { NSFont(name: "Sarabun-Regular", size: size - 1) ?? .systemFont(ofSize: size - 2) }
    static func medium(_ size: CGFloat = 13) -> NSFont { NSFont(name: "Prompt-Medium", size: size - 2) ?? .systemFont(ofSize: size - 2, weight: .medium) }
    static func bold(_ size: CGFloat = 13) -> NSFont { NSFont(name: "Prompt-SemiBold", size: size - 2.5) ?? .systemFont(ofSize: size - 2.5, weight: .semibold) }
}

/// Draws one line of text inside a rectangle, vertically centred, cut with an ellipsis when too long.
func drawText(_ s: String, in r: NSRect, font: NSFont, color: NSColor, align: NSTextAlignment = .left) {
    let p = NSMutableParagraphStyle()
    p.alignment = align
    p.lineBreakMode = .byTruncatingTail
    let attrs: [NSAttributedString.Key: Any] = [.font: font, .foregroundColor: color, .paragraphStyle: p]
    let h = ceil((s as NSString).size(withAttributes: attrs).height)
    (s as NSString).draw(in: NSRect(x: r.minX, y: r.midY - h / 2, width: r.width, height: h), withAttributes: attrs)
}
func textWidth(_ s: String, _ font: NSFont) -> CGFloat { ceil((s as NSString).size(withAttributes: [.font: font]).width) }

/// Draws an SF Symbol tinted with one colour, centred in the rectangle.
func drawSymbol(_ name: String, in r: NSRect, size: CGFloat, color: NSColor, weight: NSFont.Weight = .regular) {
    let cfg = NSImage.SymbolConfiguration(pointSize: size, weight: weight).applying(NSImage.SymbolConfiguration(paletteColors: [color]))
    guard let img = NSImage(systemSymbolName: name, accessibilityDescription: nil)?.withSymbolConfiguration(cfg) else { return }
    let s = img.size
    img.draw(in: NSRect(x: r.midX - s.width / 2, y: r.midY - s.height / 2, width: s.width, height: s.height), from: .zero, operation: .sourceOver, fraction: 1, respectFlipped: true, hints: nil)
}

func fillRound(_ r: NSRect, _ radius: CGFloat, _ fill: NSColor?, border: NSColor? = nil, width: CGFloat = 1) {
    let p = NSBezierPath(roundedRect: border == nil ? r : r.insetBy(dx: width / 2, dy: width / 2), xRadius: radius, yRadius: radius)
    if let fill { fill.setFill(); p.fill() }
    if let border { border.setStroke(); p.lineWidth = width; p.stroke() }
}
