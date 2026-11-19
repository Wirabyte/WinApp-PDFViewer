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
    /// A piece of a page lifted with the edit tool is not a picture of it: it is the page's own drawing again, cut to the piece.
    /// Text stays text and lines stay lines, so it is as sharp as the rest of the page at any zoom and in print.
    var sourcePage: CGPDFPage?
    var sourceRect = NSRect.zero
    /// The colour of the paper where the piece came from. On screen PDFKit shows what an annotation draws from a low
    /// resolution copy, so the window paints lifted pieces itself, sharp, over that copy (drawEditMarks): this colour hides the copy.
    var paper: NSColor?

    func paint(in ctx: CGContext) {
        if let src = sourcePage, sourceRect.width > 0, sourceRect.height > 0 {
            ctx.saveGState()
            ctx.clip(to: bounds)
            ctx.translateBy(x: bounds.minX, y: bounds.minY)
            ctx.scaleBy(x: bounds.width / sourceRect.width, y: bounds.height / sourceRect.height)
            ctx.translateBy(x: -sourceRect.minX, y: -sourceRect.minY)
            ctx.drawPDFPage(src)
            ctx.restoreGState()
        } else if let cg = image?.cgImage(forProposedRect: nil, context: nil, hints: nil) {
            ctx.interpolationQuality = .high
            ctx.draw(cg, in: bounds)
        }
    }
    override func draw(with box: PDFDisplayBox, in context: CGContext) {
        if sourcePage == nil, image == nil { super.draw(with: box, in: context) } else { paint(in: context) }
    }
    override func copy(with zone: NSZone? = nil) -> Any {
        let c = super.copy(with: zone)
        if let c = c as? ImageAnnot { c.image = image; c.sourcePage = sourcePage; c.sourceRect = sourceRect; c.paper = paper }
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
    var frame: PDFAnnotation?           // no longer used: the overlay draws the selection
    var box: NSRect?                    // a piece of the page itself picked with the edit tool (nothing changed yet)
    var boxPage: PDFPage?
    var boxDrag = false                 // the mouse went down on that piece: dragging lifts it
    var editDrag = false                // this press belongs to select / move / resize
    var startView = NSPoint.zero        // where the press began, in view points
    var oldFont: NSFont?
    var liftGroup = false               // an undo group opened by a lift is still open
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
    var family = "Tahoma"               // the defaults are those of the Windows app
    var size: CGFloat = 14
    var bold = false, italic = false
    var align = 0                       // 0 left, 1 centre, 2 right, 3 justified
    var color = rgb(26, 26, 26)
    /// The exact font (PostScript name) when the text keeps the font of the document or of the box it came from, with the
    /// weight and slant that font has by itself. Choosing another family in the option bar clears it.
    var exact: String?
    var exactBold = false, exactItalic = false
    var font: NSFont {
        if let exact, var f = NSFont(name: exact, size: size) {
            let fm = NSFontManager.shared
            if bold != exactBold { f = bold ? fm.convert(f, toHaveTrait: .boldFontMask) : fm.convert(f, toNotHaveTrait: .boldFontMask) }
            if italic != exactItalic { f = italic ? fm.convert(f, toHaveTrait: .italicFontMask) : fm.convert(f, toNotHaveTrait: .italicFontMask) }
            return f
        }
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

    // MARK: mouse and keyboard on the page
    // The behaviour follows the Windows app (OnLDown, OnMove, OnLUp, OnKey in native/src/main.cpp): the edit tool picks page
    // content with one click, drags it away, edits text on a double click; text is typed on the page itself.

    func handleTool(_ e: NSEvent) -> NSEvent? {
        guard e.window === window, hasDoc, !gridMode else { return e }
        if e.type == .keyDown {
            if let t = typing, window?.firstResponder === t.view {
                if e.keyCode == 53 { endTyping(commit: false); return nil }                                         // Esc: give up the typing only
                if e.keyCode == 36, e.modifierFlags.contains(.command) { endTyping(commit: true); return nil }     // Cmd+Return: done
                return e
            }
            if window?.firstResponder is NSTextView { return e }   // typing in the find or page box
            if e.keyCode == 53 {
                if armedTool != 0 { leaveTool(); return nil }
                if ts.selected != nil || ts.box != nil { selectObject(nil); return nil }
                return e
            }
            if e.keyCode == 51 || e.keyCode == 117, deleteSelected() { return nil }
            return e
        }
        let p = chrome.convert(e.locationInWindow, from: nil)
        let inside = chrome.rcView.contains(p) && !strip.frame.contains(p)
        let vp = pdfView.convert(e.locationInWindow, from: nil)
        let overTyping = typing.map { $0.view.frame.contains(overlay.convert(e.locationInWindow, from: nil)) } ?? false
        if e.type == .mouseMoved {   // the cursor of the tool, as on Windows; PDFView would put its own back
            guard inside, !overTyping, armedTool != 0, !ts.dragging else { return e }
            switch armedTool {
            case 9: NSCursor.arrow.set()
            case 11: NSCursor.openHand.set()
            case 4, 6, 7, 8: NSCursor.crosshair.set()
            default: return e
            }
            return nil
        }
        if typing != nil, e.type == .leftMouseDown {
            if overTyping, inside { return e }                 // a click in the box being typed in
            if !inside {
                if chrome.rcOpt.contains(p) { return e }       // colour, font, size, alignment apply to the open box
                endTyping(commit: true)
                return e
            }
            endTyping(commit: true)                            // a click anywhere else on the page finishes the text
            return nil
        }
        if armedTool == 11 {   // hand: drag the page around
            switch e.type {
            case .leftMouseDown:
                guard inside else { return e }
                ts.dragging = true; ts.grab = e.locationInWindow
                NSCursor.closedHand.set()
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
            let pt = pdfView.convert(vp, to: page)
            if armedTool == 0 {   // select tool: what was added with the app can still be picked, moved, resized and edited
                guard beginEdit(page, pt, originals: false) else { return e }
                ts.dragging = true; ts.editDrag = true; ts.page = page; ts.start = pt; ts.startView = vp; ts.moved = false
                return nil
            }
            if armedTool <= 3 { return e }   // PDFView makes the text selection itself
            ts.dragging = true; ts.editDrag = armedTool == 9; ts.page = page; ts.start = pt; ts.startView = vp; ts.pts = [pt]; ts.moved = false
            if armedTool == 9 { _ = beginEdit(page, pt, originals: true) }
            return nil
        case .leftMouseDragged:
            guard ts.dragging, let page = ts.page else { return e }
            let pt = pdfView.convert(vp, to: page)
            if hypot(vp.x - ts.startView.x, vp.y - ts.startView.y) > 4 { ts.moved = true }
            if ts.editDrag { dragEdit(pt); return nil }
            switch armedTool {
            case 6: ts.pts.append(pt); showTemp(inkAnnotation(ts.pts), on: page)
            case 7, 8: showTemp(rectAnnotation(ts.start, pt, redact: armedTool == 7), on: page)
            default: break
            }
            return nil
        case .leftMouseUp:
            if armedTool >= 1, armedTool <= 3 {
                let tool = armedTool
                if inside { DispatchQueue.main.async { [weak self] in self?.markSelection(tool) } }
                return e
            }
            guard ts.dragging, let page = ts.page else { return e }
            ts.dragging = false
            let pt = pdfView.convert(vp, to: page), start = ts.start, tool = armedTool, clicks = e.clickCount
            clearTemp()
            if ts.editDrag {
                ts.editDrag = false
                endEdit(page, pt, clicks: clicks, oneLine: e.modifierFlags.contains(.option))
                return nil
            }
            switch tool {
            case 4:   // a note is typed in a pale yellow box where it was clicked
                var s = TextStyle(); s.size = 11
                beginTyping(on: page, topLeft: start, style: s, wrap: 220, note: true)
            case 5:   // the box reaches to the right margin of the page, as on Windows; the text wraps there
                beginTyping(on: page, topLeft: start, style: lastTextStyle, wrap: max(120, page.bounds(for: .cropBox).maxX - 36 - start.x), autoWrap: true)
            case 6:
                if ts.pts.count > 1 { add(inkAnnotation(ts.pts), to: page, name: L("Draw", "วาด")) }
            case 7:
                let a = rectAnnotation(start, pt, redact: true)
                if a.bounds.width > 4, a.bounds.height > 4 { page.addAnnotation(a); ts.redacts.append((page, a)); refreshChrome() }
            case 8:
                let r = rectAnnotation(start, pt, redact: false).bounds
                if r.width > 4, r.height > 4 { armedTool = 0; refreshChrome(); DispatchQueue.main.async { [weak self] in self?.askLink(on: page, rect: r) } }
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
        ts.dragging = false; ts.editDrag = false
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
        Self.hideOwn(a)
        page.addAnnotation(a)
        ts.temp = a
        overlay.needsDisplay = true
    }
    private func clearTemp() {
        if let t = ts.temp { t.page?.removeAnnotation(t); overlay.needsDisplay = true }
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
        let border = PDFBorder(); border.lineWidth = inkWidth   // colour and width come from the option bar
        a.border = border
        a.color = inkColor
        a.setValue(Self.inkMark, forAnnotationKey: .name)   // painted by the app's own layer, sharp at any zoom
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

    private func isCover(_ a: PDFAnnotation) -> Bool { (a.value(forAnnotationKey: .name) as? String) == Self.coverMark }
    /// Anything the edit tool may pick up.
    private func editable(_ a: PDFAnnotation) -> Bool {
        if a === ts.temp || isCover(a) || ts.redacts.contains(where: { $0.1 === a }) { return false }
        return ["FreeText", "Stamp", "Ink", "Text", "Square", "Circle", "Line"].contains(a.type ?? "")
    }
    /// What the app itself put on the page: these can be handled with the plain select tool too.
    private func isAdded(_ a: PDFAnnotation) -> Bool { a is ImageAnnot || Self.isOwnText(a) }

    /// The selection is drawn by the overlay (frame and handles), so nothing is added to the page for it.
    func selectObject(_ a: PDFAnnotation?) {
        ts.selected = a
        ts.box = nil; ts.boxPage = nil; ts.boxDrag = false
        overlay.needsDisplay = true
    }
    /// The grab area of the lower right handle, the only one that resizes (HandleRect on Windows).
    private func onHandle(_ r: NSRect, _ pt: NSPoint) -> Bool {
        let s = 1 / max(0.1, pdfView.scaleFactor)
        return NSRect(x: r.maxX - 4 * s, y: r.minY - 12 * s, width: 16 * s, height: 16 * s).contains(pt)
    }
    private func startMove(_ a: PDFAnnotation, _ pt: NSPoint, resize: Bool) {
        ts.oldBounds = a.bounds; ts.oldFont = a.font
        ts.resizing = resize
        ts.grab = NSPoint(x: pt.x - a.bounds.minX, y: pt.y - a.bounds.minY)
    }
    /// Mouse down with the edit tool (or the select tool, for added things only). Returns whether something was hit.
    private func beginEdit(_ page: PDFPage, _ pt: NSPoint, originals: Bool) -> Bool {
        ts.resizing = false
        if let a = ts.selected, a.page === page {
            let kind = a.type ?? ""
            if kind != "Text", kind != "Ink", onHandle(a.bounds, pt) { startMove(a, pt, resize: true); return true }
            if a.bounds.insetBy(dx: -4, dy: -4).contains(pt) { startMove(a, pt, resize: false); return true }
        }
        if let hit = page.annotations.reversed().first(where: { (originals ? editable($0) : isAdded($0)) && $0.bounds.insetBy(dx: -4, dy: -4).contains(pt) }) {
            selectObject(hit)
            startMove(hit, pt, resize: false)
            return true
        }
        guard originals else {
            if ts.selected != nil { selectObject(nil) }
            return false
        }
        if let b = ts.box, ts.boxPage === page, onHandle(b, pt), let img = lift(page, b) {   // resize a piece of the page itself: it is lifted first
            startMove(img, pt, resize: true)
            return true
        }
        if let b = objectAt(page, pt) {   // a line of the page's own text: picked, nothing is changed yet
            selectObject(nil)
            ts.box = b; ts.boxPage = page; ts.boxDrag = true
            ts.grab = NSPoint(x: pt.x - b.minX, y: pt.y - b.minY)
            overlay.needsDisplay = true
            return true
        }
        selectObject(nil)
        return false
    }
    /// Lifts a piece of the page as one undo step together with the move or resize that follows.
    private func lift(_ page: PDFPage, _ b: NSRect) -> PDFAnnotation? {
        undo?.beginUndoGrouping()
        ts.liftGroup = true
        guard let img = liftRegion(on: page, rect: b.insetBy(dx: -1, dy: -1)) else { undo?.endUndoGrouping(); ts.liftGroup = false; return nil }
        return img
    }
    private func dragEdit(_ pt: NSPoint) {
        guard ts.moved else { return }
        if ts.boxDrag, let b = ts.box, let page = ts.boxPage {   // dragging page content away: it becomes a picture that follows the mouse
            let grab = ts.grab
            ts.boxDrag = false
            guard let img = lift(page, b) else { return }
            startMove(img, pt, resize: false)
            ts.grab = NSPoint(x: grab.x + 1, y: grab.y + 1)
        }
        guard let a = ts.selected else { return }
        let o = ts.oldBounds
        if ts.resizing {   // always in proportion, anchored at the top left
            let k = max(0.05, (pt.x - o.minX) / max(1, o.width))
            let w = o.width * k, h = o.height * k
            a.bounds = NSRect(x: o.minX, y: o.maxY - h, width: w, height: h)
            if a.type == "FreeText", let f = ts.oldFont { a.font = NSFont(descriptor: f.fontDescriptor, size: f.pointSize * k) }
        } else {
            a.bounds = NSRect(x: pt.x - ts.grab.x, y: pt.y - ts.grab.y, width: o.width, height: o.height)
        }
        overlay.needsDisplay = true
    }
    private func endEdit(_ page: PDFPage, _ pt: NSPoint, clicks: Int, oneLine: Bool) {
        ts.boxDrag = false
        if let a = ts.selected {
            if ts.moved, a.bounds != ts.oldBounds {
                let old = ts.oldBounds, font = ts.oldFont
                undo?.registerUndo(withTarget: self) { me in me.setBounds(a, old, font) }
                undo?.setActionName(ts.resizing ? L("Resize", "ปรับขนาด") : L("Move", "ย้าย"))
                tab?.doc.updateChangeCount(.changeDone)
            } else if clicks >= 2, Self.isOwnText(a) {
                DispatchQueue.main.async { [weak self] in self?.editAddedText(a) }
            }
        } else if ts.box != nil, clicks >= 2, !ts.moved {
            DispatchQueue.main.async { [weak self] in self?.editExistingText(on: page, at: pt, oneLine: oneLine) }
        }
        if ts.liftGroup { undo?.endUndoGrouping(); ts.liftGroup = false }
        overlay.needsDisplay = true
    }
    /// Delete: an added object goes away; a piece of the page itself is covered in the colour around it. Both can be undone.
    @discardableResult func deleteSelected() -> Bool {
        if let a = ts.selected, let page = a.page {
            selectObject(nil)
            remove(a, from: page, name: L("Delete", "ลบ"))
            return true
        }
        if let b = ts.box, let page = ts.boxPage {
            selectObject(nil)
            add(coverAnnotation(b.insetBy(dx: -1, dy: -1), on: page), to: page, name: L("Delete", "ลบ"))
            tab?.doc.updateChangeCount(.changeDone)
            overlay.needsDisplay = true
            return true
        }
        return false
    }
    /// A rectangle in the colour of the paper around it, painted into the page on save.
    func coverAnnotation(_ r: NSRect, on page: PDFPage, bitmap: (CGImage, NSRect, CGFloat)? = nil) -> PDFAnnotation {
        let cover = PDFAnnotation(bounds: r, forType: .square, withProperties: nil)
        let color = Self.paperColor(around: r, bitmap: bitmap ?? Self.pageBitmap(page))
        cover.color = color; cover.interiorColor = color
        let none = PDFBorder(); none.lineWidth = 0
        cover.border = none
        cover.setValue(Self.coverMark, forAnnotationKey: .name)
        return cover
    }
    /// The colour just outside the corners of an area: the background a cover has to match. White when it cannot be read.
    static func paperColor(around r: NSRect, bitmap: (CGImage, NSRect, CGFloat)?) -> NSColor {
        guard let (cg, box, s) = bitmap else { return .white }
        let rep = NSBitmapImageRep(cgImage: cg)
        var votes: [String: (NSColor, Int)] = [:]
        for (x, y) in [(r.minX - 1.5, r.maxY + 1.5), (r.maxX + 1.5, r.maxY + 1.5), (r.minX - 1.5, r.minY - 1.5), (r.maxX + 1.5, r.minY - 1.5), (r.midX, r.maxY + 1.5), (r.midX, r.minY - 1.5)] {
            let px = Int((x - box.minX) * s), py = Int((box.maxY - y) * s)
            guard px >= 0, py >= 0, px < rep.pixelsWide, py < rep.pixelsHigh, let c = rep.colorAt(x: px, y: py)?.usingColorSpace(.sRGB) else { continue }
            let key = "\(Int(c.redComponent * 255) / 4)-\(Int(c.greenComponent * 255) / 4)-\(Int(c.blueComponent * 255) / 4)"
            votes[key] = (c, (votes[key]?.1 ?? 0) + 1)
        }
        return votes.values.max { $0.1 < $1.1 }?.0.withAlphaComponent(1) ?? .white
    }
    /// Turns an area of the page (a line of text, a picture, a logo) into a picture that can be moved, resized or
    /// deleted. The original place is covered in the colour of the paper; the page content itself is not rewritten.
    @discardableResult func liftRegion(on page: PDFPage, rect r: NSRect) -> PDFAnnotation? {
        selectObject(nil)
        guard let bitmap = Self.pageBitmap(page) else { return nil }
        guard let part = Self.regionBitmap(page, r) else { return nil }
        let cover = coverAnnotation(r, on: page, bitmap: bitmap)
        let img = ImageAnnot(image: NSImage(cgImage: part, size: r.size), bounds: r)   // the picture is only the fallback
        img.sourcePage = page.pageRef
        img.sourceRect = r
        img.paper = cover.interiorColor
        undo?.beginUndoGrouping()
        add(cover, to: page, name: L("Move", "ย้าย"))
        add(img, to: page, name: L("Move", "ย้าย"))
        undo?.endUndoGrouping()
        tab?.doc.updateChangeCount(.changeDone)
        selectObject(img)
        return img
    }
    /// The lines around a point that belong to one paragraph: same height, close together, similar left edge.
    func paragraph(on page: PDFPage, at pt: NSPoint, oneLine: Bool = false) -> (text: String, bounds: NSRect, first: PDFSelection, lines: Int)? {
        guard let line = page.selectionForLine(at: pt), !(line.string ?? "").trimmingCharacters(in: .whitespacesAndNewlines).isEmpty else { return nil }
        let b0 = line.bounds(for: page)
        guard b0.insetBy(dx: -2, dy: -2).contains(pt) else { return nil }
        let h = b0.height
        var lines: [(NSRect, String)] = [(b0, (line.string ?? "").trimmingCharacters(in: .whitespacesAndNewlines))]   // top to bottom
        for dir in oneLine ? [] : [1, -1] {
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
    private func setBounds(_ a: PDFAnnotation, _ r: NSRect, _ font: NSFont? = nil) {
        let now = a.bounds, nowFont = a.font
        a.bounds = r
        if a.type == "FreeText", let font { a.font = font }
        overlay.needsDisplay = true
        undo?.registerUndo(withTarget: self) { me in me.setBounds(a, now, nowFont) }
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
        a.alignment = [NSTextAlignment.left, .center, .right, .justified][max(0, min(3, s.align))]
        a.color = background
        a.setValue(Self.textMark, forAnnotationKey: .name)   // marks the box as text to write into the page on save
        return a
    }
    func style(of a: PDFAnnotation) -> TextStyle {
        var s = TextStyle()
        s.text = a.contents ?? ""
        if let f = a.font {
            s.family = f.familyName ?? s.family
            s.size = f.pointSize
            let t = NSFontManager.shared.traits(of: f)
            s.bold = t.contains(.boldFontMask); s.italic = t.contains(.italicFontMask)
            s.exact = f.fontName; s.exactBold = s.bold; s.exactItalic = s.italic   // editing a box again keeps its very font
        }
        s.color = a.fontColor ?? .black
        s.align = a.alignment == .center ? 1 : (a.alignment == .right ? 2 : (a.alignment == .justified ? 3 : 0))
        return s
    }
    /// Double click on text typed with the app: the typing box opens again with the same text and settings.
    private func editAddedText(_ a: PDFAnnotation) {
        guard let page = a.page else { return }
        let s = style(of: a)
        let oneLineHeight = s.font.ascender - s.font.descender + s.font.leading
        let wrapped = !s.text.contains("\n") && a.bounds.height > oneLineHeight * 1.9
        beginTyping(on: page, topLeft: NSPoint(x: a.bounds.minX, y: a.bounds.maxY), style: s, wrap: wrapped ? a.bounds.width : nil, replacing: a)
    }
    /// Double click on the page's own text: the whole paragraph (one line with Option held) opens in the typing box with the font,
    /// size and colour it has. The old text is covered only when the typing is finished; Esc leaves the page as it was.
    func editExistingText(on page: PDFPage, at pt: NSPoint, oneLine: Bool = false) {
        guard let para = paragraph(on: page, at: pt, oneLine: oneLine) else { return }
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
        // The document's own font first: the one the page names where this line starts, taken from this Mac when it is installed
        // and otherwise from the copy inside the PDF. Its size is the real one from the page.
        PageFonts.lastNote = PageFonts.describe(on: page, line: line.bounds(for: page), x: pt.x)
        if let own = PageFonts.font(on: page, line: line.bounds(for: page), x: pt.x, text: para.text) {
            s.exact = own.font.fontName; s.exactBold = own.bold; s.exactItalic = own.italic
            s.family = own.font.familyName ?? s.family
            s.size = own.font.pointSize; s.bold = own.bold; s.italic = own.italic
            PageFonts.lastNote += " used=\(own.source):\(own.font.fontName)"
        } else {
            // No such font here and none usable in the file: a stand-in runs wider or narrower at the same point size, so the size
            // is set to make the clicked line as wide as it is on the page. The text then wraps where it did before.
            // For Thai text the stand-in is Sarabun, which comes with the app and is close to the Thai fonts documents use.
            if para.text.unicodeScalars.contains(where: { $0.value >= 0x0E00 && $0.value <= 0x0E7F }), NSFontManager.shared.availableFontFamilies.contains("Sarabun") { s.family = "Sarabun" }
            let sample = (line.string ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
            let now = (sample as NSString).size(withAttributes: [.font: s.font]).width
            let target = line.bounds(for: page).width
            if now > 1, target > 1, sample.count >= 4 { s.size = max(5, (s.size * min(1.6, max(0.5, target / now)) * 2).rounded() / 2) }
            PageFonts.lastNote += " used=stand-in:\(s.font.fontName)"
        }
        selectObject(nil)
        beginTyping(on: page, topLeft: NSPoint(x: b.minX - 2, y: b.maxY + 2), style: s, wrap: para.lines > 1 ? b.width + 4 : nil, coverBounds: b,
                    cover: Self.paperColor(around: b, bitmap: Self.pageBitmap(page)))
    }
    /// Covers the given area of the page text and writes the new text there. A paragraph is wrapped to the old width.
    @discardableResult func replaceLine(on page: PDFPage, bounds b: NSRect, with s: TextStyle, wrap: Bool = false, cover: NSColor = .white) -> PDFAnnotation {
        let a = textAnnotation(s, topLeft: NSPoint(x: b.minX - 2, y: b.maxY + 2), background: cover, minSize: NSSize(width: b.width + 4, height: b.height + 4), wrapWidth: wrap ? b.width + 4 : nil)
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
    /// A picture, stamp or signature goes straight to the middle of the visible page, selected and ready to be dragged into
    /// place, and the select tool takes over (the same as on Windows). A width of 0 means 40% of the page width.
    func armImage(_ img: NSImage, width: CGFloat, name: String) {
        guard let page = pdfView.currentPage else { return }
        endTyping(commit: true)
        let box = page.bounds(for: .cropBox)
        var c = pdfView.convert(NSPoint(x: pdfView.bounds.midX, y: pdfView.bounds.midY), to: page)
        if !box.contains(c) { c = NSPoint(x: box.midX, y: box.midY) }
        ts.image = img; ts.imageWidth = width > 0 ? width : box.width * 0.4; ts.imageName = name
        armedTool = 0
        let a = placeImage(on: page, at: c)
        tab?.doc.updateChangeCount(.changeDone)
        selectObject(a)
        refreshChrome()
    }
    @objc func insertImage(_ sender: Any?) {
        let p = NSOpenPanel()
        p.allowedContentTypes = [.png, .jpeg, .tiff, .bmp, .gif, .heic]
        p.message = L("Choose a picture to put on the page", "เลือกรูปภาพที่จะวางบนหน้า")
        guard p.runModal() == .OK, let url = p.url, let img = NSImage(contentsOf: url) else { return }
        armImage(img, width: 0, name: L("Insert Image", "แทรกรูปภาพ"))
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
        // Pen strokes are hidden from PDFKit's display while the app paints them itself; in a written file they must show.
        var shown: [PDFAnnotation] = []
        if let d = pdfView.document {
            for i in 0..<d.pageCount { for a in d.page(at: i)?.annotations ?? [] where Self.ownOnScreen(a) && !a.shouldDisplay { a.shouldDisplay = true; shown.append(a) } }
        }
        body()
        for a in shown { a.shouldDisplay = false }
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
        var swaps: [(Int, PDFPage)] = [], layers: [Int: Data] = [:]
        for page in pages {
            let marks = mine.filter { $0.0 === page }
            for (_, m) in marks { page.removeAnnotation(m) }
            let rects = marks.map { $0.1.bounds }, lines = Self.linesOutside(page, rects), origin = page.bounds(for: .mediaBox).origin
            if let raster = Self.rasterized(page, black: rects) {
                // The text outside the black boxes is put back as an invisible text layer, so the page can still be searched.
                let index = doc.index(for: page)
                if !lines.isEmpty { layers[index] = Self.textLayer(lines, box: raster.bounds(for: .mediaBox), offset: origin) }
                swaps.append((index, raster))
            }
        }
        ts.redacts.removeAll { $0.0.document === doc || $0.0.document == nil }
        if !replacePages(swaps, layers: layers, name: L("Redact", "ปกปิดข้อมูล")) { swapPages(swaps, name: L("Redact", "ปกปิดข้อมูล")) }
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
    /// One area of a page as a sharp picture: 600 dpi, less only when the area is very large. A lifted line of text has to stay
    /// crisp when the page is zoomed in on a Retina display, which the 200 dpi picture of the whole page is not.
    static func regionBitmap(_ page: PDFPage, _ r: NSRect) -> CGImage? {
        let rot = page.rotation
        page.rotation = 0
        defer { page.rotation = rot }
        let k = min(600.0 / 72.0, (24_000_000 / max(1, r.width * r.height)).squareRoot())
        let w = Int((r.width * k).rounded()), h = Int((r.height * k).rounded())
        guard w > 0, h > 0,
              let ctx = CGContext(data: nil, width: w, height: h, bitsPerComponent: 8, bytesPerRow: 0, space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue) else { return nil }
        ctx.setFillColor(CGColor(gray: 1, alpha: 1)); ctx.fill(CGRect(x: 0, y: 0, width: w, height: h))
        ctx.interpolationQuality = .high
        ctx.scaleBy(x: CGFloat(w) / r.width, y: CGFloat(h) / r.height)
        ctx.translateBy(x: -r.minX, y: -r.minY)
        showingOwn(page) { page.draw(with: .mediaBox, to: ctx) }
        return ctx.makeImage()
    }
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
        ctx.saveGState(); showingOwn(page) { page.draw(with: .mediaBox, to: ctx) }; ctx.restoreGState()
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
