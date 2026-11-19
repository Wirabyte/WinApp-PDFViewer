// Editing tools that work on the page with the mouse: draw, place pictures, stamps and signatures, select and move
// objects, change existing text, mark areas for redaction, make links. Also the dialogs these tools need.
import Cocoa
import PDFKit
import UniformTypeIdentifiers

/// A picture placed on a page (image, stamp, signature). PDFKit stores what it draws as the annotation's appearance.
final class ImageAnnot: PDFAnnotation {
    var image: NSImage?
    convenience init(image: NSImage, bounds: NSRect) {
        self.init(bounds: bounds, forType: .stamp, withProperties: nil)
        self.image = image
    }
    override func draw(with box: PDFDisplayBox, in context: CGContext) {
        guard let cg = image?.cgImage(forProposedRect: nil, context: nil, hints: nil) else { super.draw(with: box, in: context); return }
        context.draw(cg, in: bounds)
    }
    override func copy(with zone: NSZone? = nil) -> Any {
        let c = super.copy(with: zone)
        (c as? ImageAnnot)?.image = image
        return c
    }
}

/// What the armed tool is in the middle of.
struct ToolState {
    var dragging = false
    var page: PDFPage?
    var start = NSPoint.zero
    var pts: [NSPoint] = []
    var temp: PDFAnnotation?            // shown only while dragging
    var selected: PDFAnnotation?        // object picked with the edit tool
    var frame: PDFAnnotation?           // dashed frame around it
    var oldBounds = NSRect.zero
    var resizing = false, moved = false
    var grab = NSPoint.zero
    var image: NSImage?                 // picture waiting to be placed
    var imageWidth: CGFloat = 180
    var imageName = ""
    var redacts: [(PDFPage, PDFAnnotation)] = []   // areas marked for redaction, not yet applied
    var texts: [PDFAnnotation] = []                // text boxes made in this session: written into the page on save
}

struct TextStyle {
    var text = ""
    var family = "Helvetica Neue"
    var size: CGFloat = 14
    var bold = false, italic = false
    var align = 0                       // 0 left, 1 centre, 2 right
    var color = NSColor.black
    var font: NSFont {
        var traits: NSFontTraitMask = []
        if bold { traits.insert(.boldFontMask) }
        if italic { traits.insert(.italicFontMask) }
        return NSFontManager.shared.font(withFamily: family, traits: traits, weight: bold ? 9 : 5, size: size) ?? .systemFont(ofSize: size)
    }
}

/// The Add Text / Edit Text dialog: text, font, size, bold, italic, alignment and colour.
func textDialog(_ title: String, _ style: TextStyle) -> TextStyle? {
    let a = NSAlert()
    a.messageText = title
    let box = NSView(frame: NSRect(x: 0, y: 0, width: 420, height: 176))
    let scroll = NSScrollView(frame: NSRect(x: 0, y: 66, width: 420, height: 110))
    let tv = NSTextView(frame: NSRect(x: 0, y: 0, width: 404, height: 110))
    tv.string = style.text.isEmpty && PDFDoc.testMode ? "Test text ทดสอบ" : style.text
    tv.font = .systemFont(ofSize: 14)
    tv.isRichText = false
    tv.autoresizingMask = [.width]
    scroll.documentView = tv
    scroll.hasVerticalScroller = true
    scroll.borderType = .bezelBorder
    let fonts = NSPopUpButton(frame: NSRect(x: 0, y: 32, width: 230, height: 26))
    fonts.addItems(withTitles: NSFontManager.shared.availableFontFamilies)
    if fonts.itemTitles.contains(style.family) { fonts.selectItem(withTitle: style.family) } else { fonts.selectItem(withTitle: "Helvetica Neue") }
    let size = NSTextField(frame: NSRect(x: 240, y: 33, width: 52, height: 24))
    size.stringValue = String(format: "%g", Double(style.size))
    let pt = NSTextField(labelWithString: "pt"); pt.frame = NSRect(x: 296, y: 35, width: 24, height: 18)
    let well = NSColorWell(frame: NSRect(x: 330, y: 32, width: 44, height: 26))
    well.color = style.color
    let bold = NSButton(checkboxWithTitle: L("Bold", "ตัวหนา"), target: nil, action: nil); bold.frame = NSRect(x: 0, y: 2, width: 80, height: 22)
    bold.state = style.bold ? .on : .off
    let italic = NSButton(checkboxWithTitle: L("Italic", "ตัวเอียง"), target: nil, action: nil); italic.frame = NSRect(x: 84, y: 2, width: 90, height: 22)
    italic.state = style.italic ? .on : .off
    let align = NSSegmentedControl(labels: [L("Left", "ซ้าย"), L("Centre", "กลาง"), L("Right", "ขวา")], trackingMode: .selectOne, target: nil, action: nil)
    align.frame = NSRect(x: 190, y: 0, width: 230, height: 26)
    align.selectedSegment = style.align
    for v in [scroll, fonts, size, pt, well, bold, italic, align] as [NSView] { box.addSubview(v) }
    a.accessoryView = box
    a.window.initialFirstResponder = tv
    a.addButton(withTitle: L("OK", "ตกลง"))
    a.addButton(withTitle: L("Cancel", "ยกเลิก"))
    guard runAlert(a) == .alertFirstButtonReturn, !tv.string.isEmpty else { return nil }
    var s = style
    s.text = tv.string
    s.family = fonts.titleOfSelectedItem ?? style.family
    s.size = max(4, min(400, CGFloat(Double(size.stringValue.replacingOccurrences(of: ",", with: ".")) ?? Double(style.size))))
    s.bold = bold.state == .on; s.italic = italic.state == .on
    s.align = max(0, align.selectedSegment)
    s.color = well.color.usingColorSpace(.sRGB) ?? .black
    return s
}

/// A small pad to draw a signature with the mouse or trackpad.
final class SignPad: NSView {
    var strokes: [[NSPoint]] = []
    override func draw(_ r: NSRect) {
        NSColor.white.setFill(); bounds.fill()
        NSColor.lightGray.setStroke(); NSBezierPath(rect: bounds.insetBy(dx: 0.5, dy: 0.5)).stroke()
        NSColor.lightGray.setFill(); NSRect(x: 20, y: 30, width: bounds.width - 40, height: 1).fill()
        path(scale: 1).map { NSColor(srgbRed: 0.05, green: 0.1, blue: 0.45, alpha: 1).setStroke(); $0.stroke() }
    }
    func path(scale: CGFloat) -> NSBezierPath? {
        guard strokes.contains(where: { $0.count > 1 }) else { return nil }
        let p = NSBezierPath()
        p.lineWidth = 2.2 * scale; p.lineCapStyle = .round; p.lineJoinStyle = .round
        for s in strokes where s.count > 1 {
            p.move(to: NSPoint(x: s[0].x * scale, y: s[0].y * scale))
            for q in s.dropFirst() { p.line(to: NSPoint(x: q.x * scale, y: q.y * scale)) }
        }
        return p
    }
    override func mouseDown(with e: NSEvent) { strokes.append([convert(e.locationInWindow, from: nil)]); needsDisplay = true }
    override func mouseDragged(with e: NSEvent) { if !strokes.isEmpty { strokes[strokes.count - 1].append(convert(e.locationInWindow, from: nil)); needsDisplay = true } }
    /// The drawing on a transparent background, cut to its outline.
    func image() -> NSImage? {
        let all = strokes.flatMap { $0 }
        guard all.count > 1, let p = path(scale: 3) else { return nil }
        let minX = all.map { $0.x }.min()! - 6, maxX = all.map { $0.x }.max()! + 6, minY = all.map { $0.y }.min()! - 6, maxY = all.map { $0.y }.max()! + 6
        let img = NSImage(size: NSSize(width: (maxX - minX) * 3, height: (maxY - minY) * 3))
        img.lockFocus()
        let t = NSAffineTransform(); t.translateX(by: -minX * 3, yBy: -minY * 3); t.concat()
        NSColor(srgbRed: 0.05, green: 0.1, blue: 0.45, alpha: 1).setStroke()
        p.stroke()
        img.unlockFocus()
        return img
    }
}

let stampDefs: [(th: String, en: String, color: NSColor)] = [
    ("อนุมัติ", "APPROVED", rgb(22, 128, 61)), ("ไม่อนุมัติ", "REJECTED", rgb(200, 30, 30)), ("ร่าง", "DRAFT", rgb(37, 99, 235)),
    ("ลับ", "CONFIDENTIAL", rgb(200, 30, 30)), ("สำเนา", "COPY", rgb(90, 98, 115)), ("ต้นฉบับ", "ORIGINAL", rgb(37, 99, 235)),
    ("ชำระแล้ว", "PAID", rgb(22, 128, 61)), ("ตรวจแล้ว", "REVIEWED", rgb(124, 58, 237)), ("ฉบับสมบูรณ์", "FINAL", rgb(22, 128, 61)), ("ยกเลิก", "VOID", rgb(200, 30, 30))]

/// The picture of a ready-made stamp: a rounded frame with the word, and optionally the user's name and the date under it.
func stampImage(_ index: Int, signed: Bool) -> NSImage {
    let d = stampDefs[max(0, min(stampDefs.count - 1, index))]
    let big: [NSAttributedString.Key: Any] = [.font: NSFont.systemFont(ofSize: 54, weight: .heavy), .foregroundColor: d.color]
    let small: [NSAttributedString.Key: Any] = [.font: NSFont.systemFont(ofSize: 20, weight: .semibold), .foregroundColor: d.color]
    let f = DateFormatter(); f.dateFormat = "d MMM yyyy HH:mm"
    let sub = signed ? NSFullUserName() + "   " + f.string(from: Date()) : ""
    let s1 = (d.en as NSString).size(withAttributes: big), s2 = signed ? (sub as NSString).size(withAttributes: small) : .zero
    let w = max(s1.width, s2.width) + 60, h = s1.height + (signed ? s2.height + 4 : 0) + 30
    let img = NSImage(size: NSSize(width: w, height: h))
    img.lockFocus()
    let frame = NSBezierPath(roundedRect: NSRect(x: 5, y: 5, width: w - 10, height: h - 10), xRadius: 14, yRadius: 14)
    d.color.withAlphaComponent(0.08).setFill(); frame.fill()
    d.color.setStroke(); frame.lineWidth = 6; frame.stroke()
    (d.en as NSString).draw(at: NSPoint(x: (w - s1.width) / 2, y: h - 15 - s1.height), withAttributes: big)
    if signed { (sub as NSString).draw(at: NSPoint(x: (w - s2.width) / 2, y: 14), withAttributes: small) }
    img.unlockFocus()
    return img
}

extension ViewerWindowController {
    private static var signatureURL: URL {
        let dir = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0].appendingPathComponent("W-PDFViewer")
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        return dir.appendingPathComponent("signature.png")
    }

    // MARK: mouse and keyboard while a tool is armed

    func handleTool(_ e: NSEvent) -> NSEvent? {
        guard e.window === window, hasDoc, armedTool != 0 else { return e }
        if e.type == .keyDown {
            if window?.firstResponder is NSTextView { return e }   // typing in the find or page box
            if e.keyCode == 53 { disarm(); return nil }
            if e.keyCode == 51 || e.keyCode == 117, armedTool == 9, let a = ts.selected, let page = a.page {
                selectObject(nil)
                remove(a, from: page, name: L("Delete", "ลบ"))
                return nil
            }
            return e
        }
        let p = chrome.convert(e.locationInWindow, from: nil)
        let inside = chrome.rcView.contains(p) && !strip.frame.contains(p)
        let vp = pdfView.convert(e.locationInWindow, from: nil)
        if armedTool == 11 {   // hand: drag the page around
            switch e.type {
            case .leftMouseDown:
                guard inside else { return e }
                ts.dragging = true; ts.grab = e.locationInWindow
                return nil
            case .leftMouseDragged:
                guard ts.dragging else { return e }
                let l = e.locationInWindow
                scrollPage(dx: l.x - ts.grab.x, dy: ts.grab.y - l.y)
                ts.grab = l
                return nil
            default:
                let was = ts.dragging
                ts.dragging = false
                return was ? nil : e
            }
        }
        switch e.type {
        case .leftMouseDown:
            guard inside, let page = pdfView.page(for: vp, nearest: true) else { return e }
            if armedTool <= 3 { return e }   // PDFView makes the text selection itself
            let pt = pdfView.convert(vp, to: page)
            ts.dragging = true; ts.page = page; ts.start = pt; ts.pts = [pt]; ts.moved = false
            if armedTool == 9 { beginEdit(page, pt) }
            return nil
        case .leftMouseDragged:
            guard ts.dragging, let page = ts.page else { return e }
            let pt = pdfView.convert(vp, to: page)
            if hypot(pt.x - ts.start.x, pt.y - ts.start.y) > 2 { ts.moved = true }
            switch armedTool {
            case 6: ts.pts.append(pt); showTemp(inkAnnotation(ts.pts), on: page)
            case 7, 8: showTemp(rectAnnotation(ts.start, pt, redact: armedTool == 7), on: page)
            case 9: dragEdit(pt)
            default: break
            }
            return nil
        case .leftMouseUp:
            if armedTool <= 3 {
                let tool = armedTool
                if inside { DispatchQueue.main.async { [weak self] in self?.markSelection(tool) } }
                return e
            }
            guard ts.dragging, let page = ts.page else { return e }
            ts.dragging = false
            let pt = pdfView.convert(vp, to: page), start = ts.start, tool = armedTool, clicks = e.clickCount
            clearTemp()
            switch tool {
            case 4, 5:
                armedTool = 0; refreshChrome()
                DispatchQueue.main.async { [weak self] in self?.place(tool, on: page, at: start) }
            case 10:
                if let a = placeImage(on: page, at: start) { armedTool = 9; selectObject(a); refreshChrome() }
            case 6:
                if ts.pts.count > 1 { add(inkAnnotation(ts.pts), to: page, name: L("Draw", "วาด")) }
            case 7:
                let a = rectAnnotation(start, pt, redact: true)
                if a.bounds.width > 4, a.bounds.height > 4 { page.addAnnotation(a); ts.redacts.append((page, a)); refreshChrome() }
            case 8:
                let r = rectAnnotation(start, pt, redact: false).bounds
                if r.width > 4, r.height > 4 { armedTool = 0; refreshChrome(); DispatchQueue.main.async { [weak self] in self?.askLink(on: page, rect: r) } }
            case 9: endEdit(page, pt, clicks: clicks)
            default: break
            }
            return nil
        default: return e
        }
    }

    func scrollPage(dx: CGFloat, dy: CGFloat) {
        guard let dv = pdfView.documentView, let sv = dv.enclosingScrollView else { return }
        var o = sv.contentView.bounds.origin
        o.x -= dx
        o.y += dv.isFlipped ? -dy : dy
        sv.contentView.scroll(to: sv.contentView.constrainBoundsRect(NSRect(origin: o, size: sv.contentView.bounds.size)).origin)
        sv.reflectScrolledClipView(sv.contentView)
    }
    func disarm() {
        armedTool = 0
        selectObject(nil)
        clearTemp()
        ts.dragging = false
        refreshChrome()
    }
    private func markSelection(_ tool: Int) {
        guard !((pdfView.currentSelection?.string ?? "").isEmpty) else { return }
        switch tool {
        case 1: highlightSelection(nil)
        case 2: underlineSelection(nil)
        default: strikeSelection(nil)
        }
    }
    private func showTemp(_ a: PDFAnnotation, on page: PDFPage) {
        clearTemp()
        page.addAnnotation(a)
        ts.temp = a
    }
    private func clearTemp() {
        if let t = ts.temp { t.page?.removeAnnotation(t) }
        ts.temp = nil
    }

    private func inkAnnotation(_ pts: [NSPoint]) -> PDFAnnotation {
        let xs = pts.map { $0.x }, ys = pts.map { $0.y }
        let b = NSRect(x: xs.min()! - 4, y: ys.min()! - 4, width: xs.max()! - xs.min()! + 8, height: ys.max()! - ys.min()! + 8)
        let a = PDFAnnotation(bounds: b, forType: .ink, withProperties: nil)
        let path = NSBezierPath()
        path.lineCapStyle = .round; path.lineJoinStyle = .round
        path.move(to: NSPoint(x: pts[0].x - b.minX, y: pts[0].y - b.minY))
        for q in pts.dropFirst() { path.line(to: NSPoint(x: q.x - b.minX, y: q.y - b.minY)) }
        a.add(path)
        let border = PDFBorder(); border.lineWidth = Prefs.inkWidth
        a.border = border
        a.color = Prefs.ink
        return a
    }
    private func rectAnnotation(_ p: NSPoint, _ q: NSPoint, redact: Bool) -> PDFAnnotation {
        let r = NSRect(x: min(p.x, q.x), y: min(p.y, q.y), width: abs(p.x - q.x), height: abs(p.y - q.y))
        let a = PDFAnnotation(bounds: r, forType: .square, withProperties: nil)
        a.color = redact ? rgb(200, 30, 30) : rgb(37, 99, 235)
        a.interiorColor = redact ? NSColor.black.withAlphaComponent(0.45) : rgb(37, 99, 235).withAlphaComponent(0.15)
        return a
    }

    // MARK: select, move, resize, delete

    private func editable(_ a: PDFAnnotation) -> Bool {
        if a === ts.frame || a === ts.temp || ts.redacts.contains(where: { $0.1 === a }) { return false }
        return ["FreeText", "Stamp", "Ink", "Text", "Square", "Circle", "Line"].contains(a.type ?? "")
    }
    func selectObject(_ a: PDFAnnotation?) {
        if let f = ts.frame { f.page?.removeAnnotation(f) }
        ts.frame = nil
        ts.selected = a
        guard let a, let page = a.page else { return }
        let f = PDFAnnotation(bounds: a.bounds.insetBy(dx: -3, dy: -3), forType: .square, withProperties: nil)
        let border = PDFBorder(); border.lineWidth = 1; border.style = .dashed; border.dashPattern = [4, 3]
        f.border = border
        f.color = Theme(dark: false).accent
        page.addAnnotation(f)
        ts.frame = f
    }
    private func beginEdit(_ page: PDFPage, _ pt: NSPoint) {
        let hit = page.annotations.reversed().first { editable($0) && $0.bounds.insetBy(dx: -4, dy: -4).contains(pt) }
        selectObject(hit)
        guard let a = hit else { return }
        ts.oldBounds = a.bounds
        let kind = a.type ?? ""
        ts.resizing = kind != "Text" && kind != "Ink" && hypot(pt.x - a.bounds.maxX, pt.y - a.bounds.minY) < 10
        ts.grab = NSPoint(x: pt.x - a.bounds.minX, y: pt.y - a.bounds.minY)
    }
    private func dragEdit(_ pt: NSPoint) {
        guard ts.moved else { return }
        guard let a = ts.selected else {   // dragging on the page itself: a box around the area to lift
            if let page = ts.page { showTemp(rectAnnotation(ts.start, pt, redact: false), on: page) }
            return
        }
        let o = ts.oldBounds
        if ts.resizing {
            let w = max(12, pt.x - o.minX), bottom = min(o.maxY - 12, pt.y)
            a.bounds = NSRect(x: o.minX, y: bottom, width: w, height: o.maxY - bottom)
        } else {
            a.bounds = NSRect(x: pt.x - ts.grab.x, y: pt.y - ts.grab.y, width: o.width, height: o.height)
        }
        ts.frame?.bounds = a.bounds.insetBy(dx: -3, dy: -3)
    }
    private func endEdit(_ page: PDFPage, _ pt: NSPoint, clicks: Int) {
        if let a = ts.selected {
            if ts.moved, a.bounds != ts.oldBounds {
                let old = ts.oldBounds
                undo?.registerUndo(withTarget: self) { me in me.setBounds(a, old) }
                undo?.setActionName(L("Move", "ย้าย"))
                tab?.doc.updateChangeCount(.changeDone)
            } else if clicks >= 2, a.type == "FreeText" {
                DispatchQueue.main.async { [weak self] in self?.editTextBox(a) }
            }
        } else if !ts.moved {
            DispatchQueue.main.async { [weak self] in self?.editExistingText(on: page, at: pt) }
        } else {
            let r = rectAnnotation(ts.start, pt, redact: false).bounds
            if r.width > 8, r.height > 8 { liftRegion(on: page, rect: r) }
        }
    }
    /// Turns an area of the page (a picture, a logo, a block of text) into a picture that can be moved, resized or
    /// deleted. The original place is covered in white; the page content itself is not rewritten.
    @discardableResult func liftRegion(on page: PDFPage, rect r: NSRect) -> PDFAnnotation? {
        selectObject(nil)
        guard let (cg, box, s) = Self.pageBitmap(page) else { return nil }
        let px = CGRect(x: (r.minX - box.minX) * s, y: (box.maxY - r.maxY) * s, width: r.width * s, height: r.height * s).integral
        guard let part = cg.cropping(to: px) else { return nil }
        let cover = PDFAnnotation(bounds: r, forType: .square, withProperties: nil)
        cover.color = .white; cover.interiorColor = .white
        let none = PDFBorder(); none.lineWidth = 0
        cover.border = none
        cover.setValue(Self.coverMark, forAnnotationKey: .name)   // painted into the page on save
        let img = ImageAnnot(image: NSImage(cgImage: part, size: r.size), bounds: r)
        undo?.beginUndoGrouping()
        add(cover, to: page, name: L("Lift Area", "ยกบริเวณเป็นรูป"))
        add(img, to: page, name: L("Lift Area", "ยกบริเวณเป็นรูป"))
        undo?.endUndoGrouping()
        selectObject(img)
        return img
    }
    /// The lines around a point that belong to one paragraph: same height, close together, similar left edge.
    func paragraph(on page: PDFPage, at pt: NSPoint) -> (text: String, bounds: NSRect, first: PDFSelection, lines: Int)? {
        guard let line = page.selectionForLine(at: pt), !(line.string ?? "").trimmingCharacters(in: .whitespacesAndNewlines).isEmpty else { return nil }
        let b0 = line.bounds(for: page)
        guard b0.insetBy(dx: -2, dy: -2).contains(pt) else { return nil }
        let h = b0.height
        var lines: [(NSRect, String)] = [(b0, (line.string ?? "").trimmingCharacters(in: .whitespacesAndNewlines))]   // top to bottom
        for dir in [1, -1] {
            var cur = b0
            for _ in 0..<60 {
                let probe = NSPoint(x: cur.minX + min(cur.width / 2, h), y: dir > 0 ? cur.maxY + h * 0.7 : cur.minY - h * 0.7)
                guard let l = page.selectionForLine(at: probe) else { break }
                let lb = l.bounds(for: page), s = (l.string ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
                let gap = dir > 0 ? lb.minY - cur.maxY : cur.minY - lb.maxY
                guard !s.isEmpty, abs(lb.height - h) < h * 0.25, gap > -h * 0.3, gap < h * 0.9, abs(lb.minX - cur.minX) < h * 3,
                      !lines.contains(where: { abs($0.0.midY - lb.midY) < 1 }) else { break }
                if dir > 0 { lines.insert((lb, s), at: 0) } else { lines.append((lb, s)) }
                cur = lb
            }
        }
        var text = ""
        for (_, s) in lines {
            if let last = text.last, last.isASCII, last != "-" { text += " " }   // Thai lines join without a space
            text += s
        }
        return (text, lines.dropFirst().reduce(lines[0].0) { $0.union($1.0) }, line, lines.count)
    }
    private func setBounds(_ a: PDFAnnotation, _ r: NSRect) {
        let now = a.bounds
        a.bounds = r
        if ts.selected === a { ts.frame?.bounds = r.insetBy(dx: -3, dy: -3) }
        undo?.registerUndo(withTarget: self) { me in me.setBounds(a, now) }
    }

    // MARK: text

    /// A text box whose top left corner is at the given point.
    func textAnnotation(_ s: TextStyle, topLeft: NSPoint, background: NSColor = .clear, minSize: NSSize = .zero, wrapWidth: CGFloat? = nil) -> PDFAnnotation {
        let font = s.font
        let size = (s.text as NSString).boundingRect(with: NSSize(width: wrapWidth.map { max(20, $0 - 10) } ?? 2000, height: 20000), options: [.usesLineFragmentOrigin], attributes: [.font: font]).size
        let w = wrapWidth ?? max(minSize.width, ceil(size.width) + 10), h = max(minSize.height, ceil(size.height) + 6)
        let a = PDFAnnotation(bounds: NSRect(x: topLeft.x, y: topLeft.y - h, width: w, height: h), forType: .freeText, withProperties: nil)
        a.contents = s.text
        a.font = font
        a.fontColor = s.color
        a.alignment = [NSTextAlignment.left, .center, .right][max(0, min(2, s.align))]
        a.color = background
        a.setValue(Self.textMark, forAnnotationKey: .name)   // marks the box as text to write into the page on save
        return a
    }
    private func style(of a: PDFAnnotation) -> TextStyle {
        var s = TextStyle()
        s.text = a.contents ?? ""
        if let f = a.font {
            s.family = f.familyName ?? s.family
            s.size = f.pointSize
            let t = NSFontManager.shared.traits(of: f)
            s.bold = t.contains(.boldFontMask); s.italic = t.contains(.italicFontMask)
        }
        s.color = a.fontColor ?? .black
        s.align = a.alignment == .center ? 1 : (a.alignment == .right ? 2 : 0)
        return s
    }
    private func place(_ tool: Int, on page: PDFPage, at pt: NSPoint) {
        if tool == 4 {
            guard let text = promptText(L("Add Note", "เพิ่มโน้ต"), L("The note is saved as a PDF comment with your name and the date.", "โน้ตจะถูกบันทึกเป็น comment ของ PDF พร้อมชื่อและวันที่ของคุณ")), !text.isEmpty else { return }
            addNote(text: text, at: (page, pt))
        } else {
            guard let s = textDialog(L("Add Text", "เพิ่มข้อความ"), lastTextStyle) else { return }
            lastTextStyle = s; lastTextStyle.text = ""
            let a = textAnnotation(s, topLeft: pt)
            ts.texts.append(a)
            add(a, to: page, name: L("Add Text", "เพิ่มข้อความ"))
            armedTool = 9; selectObject(a); refreshChrome()   // ready to be moved or resized
        }
    }
    private func editTextBox(_ a: PDFAnnotation) {
        guard let page = a.page, let s = textDialog(L("Edit Text", "แก้ไขข้อความ"), style(of: a)) else { return }
        let n = textAnnotation(s, topLeft: NSPoint(x: a.bounds.minX, y: a.bounds.maxY), background: a.color)
        ts.texts.append(n)
        selectObject(nil)
        undo?.beginUndoGrouping()
        remove(a, from: page, name: L("Edit Text", "แก้ไขข้อความ"))
        add(n, to: page, name: L("Edit Text", "แก้ไขข้อความ"))
        undo?.endUndoGrouping()
        selectObject(n)
    }
    /// Changes a line of the page's own text: the old line is covered and the new text is put in its place.
    /// (The original page content is never rewritten, the same rule as in the Windows app.)
    private func editExistingText(on page: PDFPage, at pt: NSPoint) {
        guard let para = paragraph(on: page, at: pt) else { return }
        let line = para.first, b = para.bounds
        var s = TextStyle()
        s.text = para.text
        s.size = max(5, (line.bounds(for: page).height * 0.74).rounded())
        if let at = line.attributedString, at.length > 0 {
            if let f = at.attribute(.font, at: 0, effectiveRange: nil) as? NSFont {
                if f.pointSize > 2 { s.size = f.pointSize }
                if let fam = f.familyName, NSFontManager.shared.availableFontFamilies.contains(fam) { s.family = fam }
                let t = NSFontManager.shared.traits(of: f)
                s.bold = t.contains(.boldFontMask); s.italic = t.contains(.italicFontMask)
            }
            if let c = at.attribute(.foregroundColor, at: 0, effectiveRange: nil) as? NSColor { s.color = c.usingColorSpace(.sRGB) ?? .black }
        }
        guard let out = textDialog(L("Edit Text", "แก้ไขข้อความ"), s) else { return }
        replaceLine(on: page, bounds: b, with: out, wrap: para.lines > 1)
    }
    /// Covers the given area of the page text and writes the new text there. A paragraph is wrapped to the old width.
    @discardableResult func replaceLine(on page: PDFPage, bounds b: NSRect, with s: TextStyle, wrap: Bool = false) -> PDFAnnotation {
        let a = textAnnotation(s, topLeft: NSPoint(x: b.minX - 2, y: b.maxY + 2), background: .white, minSize: NSSize(width: b.width + 4, height: b.height + 4), wrapWidth: wrap ? b.width + 4 : nil)
        ts.texts.append(a)
        add(a, to: page, name: L("Edit Text", "แก้ไขข้อความ"))
        if armedTool == 9 { selectObject(a) }
        return a
    }

    // MARK: pictures, stamps, signature

    @discardableResult func placeImage(on page: PDFPage, at pt: NSPoint) -> PDFAnnotation? {
        guard let img = ts.image, img.size.width > 0 else { return nil }
        let w = ts.imageWidth, h = w * img.size.height / img.size.width
        let a = ImageAnnot(image: img, bounds: NSRect(x: pt.x - w / 2, y: pt.y - h / 2, width: w, height: h))
        add(a, to: page, name: ts.imageName)
        return a
    }
    func armImage(_ img: NSImage, width: CGFloat, name: String) {
        ts.image = img; ts.imageWidth = width; ts.imageName = name
        selectObject(nil)
        armedTool = 10
        refreshChrome()
    }
    @objc func insertImage(_ sender: Any?) {
        let p = NSOpenPanel()
        p.allowedContentTypes = [.png, .jpeg, .tiff, .bmp, .gif, .heic]
        p.message = L("Choose a picture to put on the page", "เลือกรูปภาพที่จะวางบนหน้า")
        guard p.runModal() == .OK, let url = p.url, let img = NSImage(contentsOf: url) else { return }
        armImage(img, width: 220, name: L("Insert Image", "แทรกรูปภาพ"))
    }
    @objc func showStampMenu(_ sender: Any?) {
        let m = NSMenu()
        for signed in [false, true] {
            if signed { m.addItem(.separator()); let h = NSMenuItem(title: L("With name and date", "พร้อมชื่อและวันที่"), action: nil, keyEquivalent: ""); h.isEnabled = false; m.addItem(h) }
            for (i, d) in stampDefs.enumerated() {
                let it = NSMenuItem(title: d.en + "   " + d.th, action: #selector(stampChosen(_:)), keyEquivalent: "")
                it.target = self
                it.tag = i + (signed ? 100 : 0)
                m.addItem(it)
            }
        }
        m.popUp(positioning: nil, at: NSPoint(x: chrome.rcView.minX + 60, y: chrome.rcView.minY + 40), in: chrome)
    }
    @objc func stampChosen(_ sender: NSMenuItem) {
        armImage(stampImage(sender.tag % 100, signed: sender.tag >= 100), width: 150, name: L("Stamp", "ตราประทับ"))
    }
    @objc func showSignMenu(_ sender: Any?) {
        let m = NSMenu()
        func item(_ t: String, _ s: Selector) { let it = NSMenuItem(title: t, action: s, keyEquivalent: ""); it.target = self; m.addItem(it) }
        if FileManager.default.fileExists(atPath: Self.signatureURL.path) { item(L("Place my signature", "วางลายเซ็นของฉัน"), #selector(placeSavedSignature(_:))); m.addItem(.separator()) }
        item(L("Draw a new signature…", "วาดลายเซ็นใหม่…"), #selector(drawSignature(_:)))
        item(L("Use a picture of a signature…", "ใช้รูปลายเซ็น…"), #selector(chooseSignature(_:)))
        m.popUp(positioning: nil, at: NSPoint(x: chrome.rcView.minX + 60, y: chrome.rcView.minY + 40), in: chrome)
    }
    @objc func placeSavedSignature(_ sender: Any?) {
        guard let img = NSImage(contentsOf: Self.signatureURL) else { return }
        armImage(img, width: 170, name: L("Sign", "เซ็นเอกสาร"))
    }
    @objc func drawSignature(_ sender: Any?) {
        let a = NSAlert()
        a.messageText = L("Draw your signature", "วาดลายเซ็นของคุณ")
        a.informativeText = L("It is kept on this Mac so you can place it again later.", "ลายเซ็นจะถูกเก็บไว้ในเครื่องนี้ เพื่อใช้ซ้ำครั้งต่อไป")
        let pad = SignPad(frame: NSRect(x: 0, y: 0, width: 440, height: 170))
        if PDFDoc.testMode { pad.strokes = [[NSPoint(x: 30, y: 50), NSPoint(x: 110, y: 130), NSPoint(x: 190, y: 50), NSPoint(x: 270, y: 120), NSPoint(x: 400, y: 70)]] }
        a.accessoryView = pad
        a.addButton(withTitle: L("Use", "ใช้ลายเซ็นนี้"))
        a.addButton(withTitle: L("Cancel", "ยกเลิก"))
        guard runAlert(a) == .alertFirstButtonReturn, let img = pad.image() else { return }
        saveSignature(img)
        armImage(img, width: 170, name: L("Sign", "เซ็นเอกสาร"))
    }
    @objc func chooseSignature(_ sender: Any?) {
        let p = NSOpenPanel()
        p.allowedContentTypes = [.png, .jpeg, .tiff, .heic]
        guard p.runModal() == .OK, let url = p.url, let img = NSImage(contentsOf: url) else { return }
        saveSignature(img)
        armImage(img, width: 170, name: L("Sign", "เซ็นเอกสาร"))
    }
    private func saveSignature(_ img: NSImage) {
        guard let tiff = img.tiffRepresentation, let rep = NSBitmapImageRep(data: tiff), let png = rep.representation(using: .png, properties: [:]) else { return }
        try? png.write(to: Self.signatureURL)
    }

    // MARK: links

    private func askLink(on page: PDFPage, rect: NSRect) {
        guard let t = promptText(L("Create Link", "สร้างลิงก์"), L("Type a page number of this document, or a web address.", "พิมพ์เลขหน้าของเอกสารนี้ หรือที่อยู่เว็บ"))?.trimmingCharacters(in: .whitespaces), !t.isEmpty else { return }
        if !addLink(on: page, rect: rect, target: t) { showInfo(L("That is not a page of this document or a web address", "ไม่ใช่เลขหน้าของเอกสารนี้หรือที่อยู่เว็บ"), t) }
    }
    @discardableResult func addLink(on page: PDFPage, rect: NSRect, target t: String) -> Bool {
        let a = PDFAnnotation(bounds: rect, forType: .link, withProperties: nil)
        if let n = Int(t) {
            guard let doc, n >= 1, n <= doc.pageCount, let dest = doc.page(at: n - 1) else { return false }
            let box = dest.bounds(for: .cropBox)
            a.destination = PDFDestination(page: dest, at: NSPoint(x: box.minX, y: box.maxY))
        } else {
            guard let url = URL(string: t.contains("://") || t.hasPrefix("mailto:") ? t : "https://" + t), url.host != nil || url.scheme == "mailto" else { return false }
            a.url = url
        }
        add(a, to: page, name: L("Create Link", "สร้างลิงก์"))
        return true
    }

    // MARK: redaction

    /// Marks stay out of the saved file: they are taken off the pages for the moment of writing.
    func withoutToolMarks(_ body: () -> Void) {
        var hidden: [(PDFPage, PDFAnnotation)] = ts.redacts.filter { $0.1.page != nil }
        if let f = ts.frame, let p = f.page { hidden.append((p, f)) }
        if let t = ts.temp, let p = t.page { hidden.append((p, t)) }
        for (p, a) in hidden { p.removeAnnotation(a) }
        body()
        for (p, a) in hidden { p.addAnnotation(a) }
    }
    var redactCount: Int { ts.redacts.filter { $0.0.document === pdfView.document && $0.1.page != nil }.count }
    @objc func clearRedaction(_ sender: Any?) {
        for (p, a) in ts.redacts where p.document === pdfView.document { p.removeAnnotation(a) }
        ts.redacts.removeAll { $0.0.document === pdfView.document || $0.0.document == nil }
        refreshChrome()
    }
    @objc func applyRedaction(_ sender: Any?) {
        guard redactCount > 0 else { NSSound.beep(); return }
        let a = NSAlert()
        a.messageText = L("Redact the marked areas permanently?", "ปกปิดบริเวณที่ทำเครื่องหมายอย่างถาวรหรือไม่")
        a.informativeText = L("The pages concerned become pictures, so nothing under the black boxes remains in the file. Text on those pages can no longer be selected or searched.", "หน้าที่เกี่ยวข้องจะถูกแปลงเป็นภาพ จึงไม่มีข้อมูลใต้แถบดำหลงเหลือในไฟล์ ข้อความในหน้านั้นจะเลือกหรือค้นหาไม่ได้อีก")
        a.addButton(withTitle: L("Redact", "ปกปิดถาวร"))
        a.addButton(withTitle: L("Cancel", "ยกเลิก"))
        guard runAlert(a) == .alertFirstButtonReturn else { return }
        redactNow()
    }
    func redactNow() {
        guard let doc else { return }
        let mine = ts.redacts.filter { $0.0.document === doc && $0.1.page != nil }
        var pages: [PDFPage] = []
        for (p, _) in mine where !pages.contains(where: { $0 === p }) { pages.append(p) }
        var swaps: [(Int, PDFPage)] = []
        for page in pages {
            let marks = mine.filter { $0.0 === page }
            for (_, m) in marks { page.removeAnnotation(m) }
            let rects = marks.map { $0.1.bounds }, lines = Self.linesOutside(page, rects), origin = page.bounds(for: .mediaBox).origin
            if let raster = Self.rasterized(page, black: rects) {
                // The text outside the black boxes is put back as invisible text, so the page can still be searched.
                let np = lines.isEmpty ? raster : (Self.baked(raster, raw: { Self.drawInvisible(lines, offset: origin) }, draw: { _ in }) ?? raster)
                swaps.append((doc.index(for: page), np))
            }
        }
        ts.redacts.removeAll { $0.0.document === doc || $0.0.document == nil }
        if !replacePages(swaps, name: L("Redact", "ปกปิดข้อมูล")) { swapPages(swaps, name: L("Redact", "ปกปิดข้อมูล")) }
        disarm()
    }
    /// The page as a picture at 200 dpi with black boxes painted over the given areas.
    static func rasterized(_ page: PDFPage, black rects: [NSRect]) -> PDFPage? {
        guard let (cg, box, _) = pageBitmap(page, black: rects), let np = PDFPage(image: NSImage(cgImage: cg, size: box.size)) else { return nil }
        np.setBounds(page.bounds(for: .cropBox).offsetBy(dx: -box.minX, dy: -box.minY), for: .cropBox)
        np.rotation = page.rotation
        return np
    }
    /// The unrotated page drawn at 200 dpi: the picture, the page's media box and the scale used.
    static func pageBitmap(_ page: PDFPage, black rects: [NSRect] = []) -> (CGImage, NSRect, CGFloat)? {
        let rot = page.rotation
        page.rotation = 0
        defer { page.rotation = rot }
        let box = page.bounds(for: .mediaBox), s: CGFloat = 200.0 / 72.0
        let w = Int(box.width * s), h = Int(box.height * s)
        guard w > 0, h > 0, w * h < 60_000_000,
              let ctx = CGContext(data: nil, width: w, height: h, bitsPerComponent: 8, bytesPerRow: 0, space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue) else { return nil }
        ctx.setFillColor(CGColor(gray: 1, alpha: 1)); ctx.fill(CGRect(x: 0, y: 0, width: w, height: h))
        ctx.scaleBy(x: s, y: s)
        ctx.translateBy(x: -box.minX, y: -box.minY)
        ctx.saveGState(); page.draw(with: .mediaBox, to: ctx); ctx.restoreGState()
        ctx.setFillColor(CGColor(gray: 0, alpha: 1))
        for r in rects { ctx.fill(r) }
        guard let cg = ctx.makeImage() else { return nil }
        return (cg, box, s)
    }

    /// Replaces pages by new ones (index, new page). Undo puts the old pages back.
    func swapPages(_ list: [(Int, PDFPage)], name: String) {
        guard let doc, !list.isEmpty else { return }
        let cur = pageIndex
        var olds: [(Int, PDFPage)] = [], pairs: [(PDFPage, PDFPage)] = []
        for (i, np) in list {
            guard let old = doc.page(at: i) else { continue }
            doc.removePage(at: i)
            doc.insert(np, at: i)
            olds.append((i, old)); pairs.append((old, np))
        }
        Self.retarget(doc, pairs)   // bookmarks and links keep pointing at the right pages
        undo?.registerUndo(withTarget: self) { me in me.swapPages(olds, name: name) }
        undo?.setActionName(name)
        refreshAfterPageChange()
        if let p = doc.page(at: min(cur, doc.pageCount - 1)) { pdfView.go(to: p) }
    }
}
