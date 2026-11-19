// What makes editing look and feel like the Windows app: the frames around page content, the selection frame with its
// handles, the box that text is typed into on the page itself, the option bar of the armed tool and the page's own
// right-click menu. The mouse and keyboard work is in Edit.swift (handleTool).
import Cocoa
import PDFKit

/// The PDF view with the app's own right-click menu.
final class PageView: PDFView {
    weak var owner: ViewerWindowController?
    override func menu(for event: NSEvent) -> NSMenu? { owner?.pageMenu(for: event) ?? super.menu(for: event) }
}

/// A see-through layer over the PDF view. It draws the edit frames and holds the typing box; clicks go through it.
final class EditOverlay: NSView {
    weak var c: ViewerWindowController?
    override var isFlipped: Bool { true }
    override func viewDidMoveToSuperview() { if #available(macOS 14.0, *) { clipsToBounds = true } }   // keeps the typing box inside the page area
    override func hitTest(_ p: NSPoint) -> NSView? { let v = super.hitTest(p); return v === self ? nil : v }
    override func draw(_ r: NSRect) { c?.drawEditMarks() }
}

/// The text being typed on the page: where it goes and what it replaces.
final class Typing: NSObject, NSTextViewDelegate {
    let view = NSTextView(frame: NSRect(x: 0, y: 0, width: 100, height: 20))
    let page: PDFPage
    var topLeft: NSPoint                 // in page coordinates
    var wrap: CGFloat?                   // width in page units when the text has to wrap
    var style: TextStyle
    var replacing: PDFAnnotation?        // text typed earlier that is being changed
    var coverBounds: NSRect?             // the page's own text that the new text takes the place of
    var cover = NSColor.white
    var note = false
    var autoWrap = false                 // the wrap width is only the room to the page margin: short text keeps its own width
    weak var c: ViewerWindowController?
    init(page: PDFPage, topLeft: NSPoint, style: TextStyle) { self.page = page; self.topLeft = topLeft; self.style = style }
    func textDidChange(_ n: Notification) { c?.placeTyping() }
}

extension ViewerWindowController {
    // MARK: entering and leaving

    func enterEdit() {
        guard hasDoc, !gridMode, armedTool != 9 else { return }
        endTyping(commit: true)
        selectObject(nil)
        armedTool = 9
        pdfView.clearSelection()
    }
    /// Back to the select tool: Done, Esc, another tab, the pane's close cross.
    func leaveTool() {
        endTyping(commit: true)
        disarm()
    }
    func undoLast() {
        endTyping(commit: true)
        selectObject(nil)
        tab?.doc.undoManager?.undo()
        lineCache.removeAll()
        refreshChrome()
    }
    func installEditObservers() {
        // The frames and the typing box follow the page when it scrolls.
        NotificationCenter.default.addObserver(forName: NSView.boundsDidChangeNotification, object: nil, queue: .main) { [weak self] n in
            guard let self, let clip = n.object as? NSClipView, clip.isDescendant(of: self.pdfView) else { return }
            self.overlay.needsDisplay = true
            self.placeTyping()
        }
    }

    // MARK: option bar

    static let palette = [rgb(26, 26, 26), rgb(29, 78, 216), rgb(220, 38, 38), rgb(22, 163, 74), rgb(234, 179, 8), rgb(219, 39, 119)]
    var showOptionBar: Bool { hasDoc && !gridMode && ((armedTool != 0 && armedTool != 11) || typing != nil) }
    /// Font, style and alignment are offered while text is being typed or about to be.
    var textOptions: Bool { typing.map { !$0.note } ?? (armedTool == 5) }
    var optionHintWidth: CGFloat { textWidth(toolHint, Fonts.bold(14.5)) + 6 }

    func optionButtons(in r: NSRect) -> [Btn] {
        var out: [Btn] = []
        var x = 12 + optionHintWidth + 14
        let y = r.minY + 4
        let style = typing?.style ?? lastTextStyle
        fontBox = .zero
        if textOptions || (armedTool == 6 && typing == nil) {
            let current = typing?.style.color ?? inkColor
            for col in Self.palette {
                out.append(Btn(rect: NSRect(x: x, y: r.minY + 8, width: 22, height: 22), style: .swatch, tint: col, active: Self.sameColor(col, current), action: { [unowned self] in setOptionColor(col) }))
                x += 28
            }
            x += 8
            if textOptions {
                fontBox = NSRect(x: x, y: r.minY + 7, width: 190, height: 24)
                let at = NSPoint(x: x, y: r.maxY - 4)
                out.append(Btn(rect: fontBox, style: .label, text: style.family, tip: L("Font", "แบบอักษร"), action: { [unowned self] in showFontMenu(at: at) }))
                x += 198
                out.append(Btn(rect: NSRect(x: x, y: y, width: 30, height: 30), style: .icon, icon: "bold", active: style.bold, tip: L("Bold", "ตัวหนา"), action: { [unowned self] in changeStyle { $0.bold.toggle() } })); x += 32
                out.append(Btn(rect: NSRect(x: x, y: y, width: 30, height: 30), style: .icon, icon: "italic", active: style.italic, tip: L("Italic", "ตัวเอียง"), action: { [unowned self] in changeStyle { $0.italic.toggle() } })); x += 38
                let aligns = [("text.alignleft", L("Align left", "จัดชิดซ้าย")), ("text.aligncenter", L("Center", "จัดกึ่งกลาง")), ("text.alignright", L("Align right", "จัดชิดขวา")), ("text.justify", L("Justify", "จัดเต็มแนว"))]
                for (i, a) in aligns.enumerated() {
                    out.append(Btn(rect: NSRect(x: x, y: y, width: 30, height: 30), style: .icon, icon: a.0, active: style.align == i, tip: a.1, action: { [unowned self] in changeStyle { $0.align = i } })); x += 32
                }
                x += 6
            }
            let value = textOptions ? "\(Int(style.size)) pt" : String(format: "%.1f pt", inkWidth)
            out.append(Btn(rect: NSRect(x: x, y: y, width: 30, height: 30), style: .icon, icon: "minus", tip: L("Smaller", "ลดขนาด"), action: { [unowned self] in stepSize(-1) })); x += 30
            out.append(Btn(rect: NSRect(x: x, y: y, width: 54, height: 30), style: .label, text: value)); x += 54
            out.append(Btn(rect: NSRect(x: x, y: y, width: 30, height: 30), style: .icon, icon: "plus", tip: L("Larger", "เพิ่มขนาด"), action: { [unowned self] in stepSize(1) }))
        }
        let done = L("Done", "เสร็จสิ้น"), dw = textWidth(done, Fonts.medium(13)) + 34
        out.append(Btn(rect: NSRect(x: r.maxX - 12 - dw, y: y, width: dw, height: 30), style: .primary, text: done, action: { [unowned self] in leaveTool() }))
        out.append(Btn(rect: NSRect(x: r.maxX - 12 - dw - 38, y: y, width: 30, height: 30), style: .icon, icon: "arrow.uturn.backward", disabled: !(tab?.doc.undoManager?.canUndo ?? false),
                       tip: L("Undo last item", "เลิกทำรายการล่าสุด"), action: { [unowned self] in undoLast() }))
        return out
    }
    static func sameColor(_ a: NSColor, _ b: NSColor) -> Bool {
        guard let x = a.usingColorSpace(.sRGB), let y = b.usingColorSpace(.sRGB) else { return false }
        return abs(x.redComponent - y.redComponent) + abs(x.greenComponent - y.greenComponent) + abs(x.blueComponent - y.blueComponent) < 0.02
    }
    /// A change of the text settings applies to the open typing box at once and stays for the next text.
    func changeStyle(_ change: (inout TextStyle) -> Void) {
        change(&lastTextStyle)
        if let t = typing { change(&t.style); applyTypingStyle() }
        refreshChrome()
    }
    func setOptionColor(_ c: NSColor) {
        inkColor = c   // one colour for text and pen, as on Windows
        changeStyle { $0.color = c }
    }
    func stepSize(_ d: CGFloat) {
        if textOptions {
            let step = typing != nil ? d : d * 2   // one point at a time while typing, two as the default for new text
            changeStyle { $0.size = max(6, min(96, $0.size + step)) }
        } else {
            inkWidth = max(0.5, min(20, inkWidth + d * 0.5))
            refreshChrome()
        }
    }
    func showFontMenu(at p: NSPoint) {
        let m = NSMenu()
        for fam in NSFontManager.shared.availableFontFamilies.sorted() where !fam.hasPrefix(".") {
            let it = NSMenuItem(title: fam, action: #selector(fontChosen(_:)), keyEquivalent: "")
            it.target = self
            it.state = fam == (typing?.style ?? lastTextStyle).family ? .on : .off
            m.addItem(it)
        }
        m.popUp(positioning: m.items.first { $0.state == .on }, at: p, in: chrome)
        if let t = typing { window?.makeFirstResponder(t.view) }
    }
    @objc func fontChosen(_ sender: NSMenuItem) { changeStyle { $0.family = sender.title; $0.exact = nil } }

    // MARK: typing on the page

    func beginTyping(on page: PDFPage, topLeft: NSPoint, style: TextStyle, wrap: CGFloat? = nil, replacing: PDFAnnotation? = nil,
                     coverBounds: NSRect? = nil, cover: NSColor = .white, note: Bool = false, autoWrap: Bool = false) {
        endTyping(commit: true)
        let t = Typing(page: page, topLeft: topLeft, style: style)
        t.wrap = wrap; t.replacing = replacing; t.coverBounds = coverBounds; t.cover = cover; t.note = note; t.autoWrap = autoWrap; t.c = self
        let tv = t.view
        tv.isRichText = false
        tv.allowsUndo = true
        tv.drawsBackground = true
        tv.backgroundColor = note ? rgb(255, 247, 200) : (coverBounds != nil ? cover : .white)
        tv.insertionPointColor = .black
        tv.textContainerInset = .zero
        tv.textContainer?.lineFragmentPadding = 0
        tv.textContainer?.widthTracksTextView = true
        tv.isHorizontallyResizable = false
        tv.isVerticallyResizable = false
        tv.isAutomaticQuoteSubstitutionEnabled = false
        tv.isAutomaticDashSubstitutionEnabled = false
        tv.isAutomaticSpellingCorrectionEnabled = false
        tv.string = style.text
        tv.delegate = t
        typing = t
        if !note { lastTextStyle = style; lastTextStyle.text = "" }
        overlay.addSubview(tv)
        applyTypingStyle()
        window?.makeFirstResponder(tv)
        tv.setSelectedRange(NSRange(location: (tv.string as NSString).length, length: 0))
        refreshChrome()
    }
    func applyTypingStyle() {
        guard let t = typing else { return }
        let f = t.style.font, k = pdfView.scaleFactor
        t.view.font = NSFont(descriptor: f.fontDescriptor, size: f.pointSize * k) ?? f
        t.view.textColor = t.note ? .black : t.style.color
        t.view.alignment = [NSTextAlignment.left, .center, .right, .justified][max(0, min(3, t.style.align))]
        placeTyping()
    }
    /// Puts the typing box at its place on the page, at the page's zoom, as wide as its text (or the wrap width) and as tall as its lines.
    func placeTyping() {
        guard let t = typing else { return }
        let tv = t.view, k = pdfView.scaleFactor
        if let f = tv.font, abs(f.pointSize - t.style.size * k) > 0.01 { tv.font = NSFont(descriptor: t.style.font.fontDescriptor, size: t.style.size * k) ?? f }
        let font = tv.font ?? t.style.font
        let origin = overlay.convert(pdfView.convert(t.topLeft, from: t.page), from: pdfView)
        var w: CGFloat
        if let wrap = t.wrap { w = wrap * k } else {
            let longest = tv.string.components(separatedBy: "\n").map { ($0 as NSString).size(withAttributes: [.font: font]).width }.max() ?? 0
            w = max(60, ceil(longest) + 14)
        }
        if let b = t.coverBounds { w = max(w, (b.width + 4) * k) }
        tv.frame = NSRect(x: origin.x, y: origin.y, width: w, height: max(tv.frame.height, 10))
        var h = ceil(font.ascender - font.descender + font.leading) + 2
        if let lm = tv.layoutManager, let tc = tv.textContainer {
            tc.containerSize = NSSize(width: w, height: 100000)
            lm.ensureLayout(for: tc)
            h = max(h, ceil(lm.usedRect(for: tc).height))
        }
        if let b = t.coverBounds { h = max(h, (b.height + 4) * k) }
        tv.frame = NSRect(x: origin.x, y: origin.y, width: w, height: h)
        overlay.needsDisplay = true
    }
    /// Finishes the typing: the text becomes part of the page (or a note), or is dropped when cancelled or empty.
    func endTyping(commit: Bool) {
        guard let t = typing else { return }
        typing = nil
        let text = t.view.string
        t.view.delegate = nil
        t.view.removeFromSuperview()
        if window?.firstResponder === t.view || window?.firstResponder == nil { window?.makeFirstResponder(pdfView) }
        defer { overlay.needsDisplay = true; refreshChrome() }
        guard commit, !text.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty else { return }
        if t.note { addNote(text: text, at: (t.page, t.topLeft)); return }
        var s = t.style
        s.text = text
        let a: PDFAnnotation
        if let b = t.coverBounds {
            a = textAnnotation(s, topLeft: t.topLeft, background: t.cover, minSize: NSSize(width: b.width + 4, height: b.height + 4), wrapWidth: t.wrap)
        } else {
            var wrap = t.wrap
            if t.autoWrap, let w = wrap {   // text that never reached the margin gets a box of its own size
                let longest = text.components(separatedBy: "\n").map { ($0 as NSString).size(withAttributes: [.font: s.font]).width }.max() ?? 0
                if longest + 12 < w { wrap = nil }
            }
            a = textAnnotation(s, topLeft: t.topLeft, background: t.replacing?.color ?? .clear, wrapWidth: wrap)
        }
        ts.texts.append(a)
        let name = t.replacing != nil || t.coverBounds != nil ? L("Edit Text", "แก้ไขข้อความ") : L("Add Text", "เพิ่มข้อความ")
        undo?.beginUndoGrouping()
        if let old = t.replacing, let p = old.page { remove(old, from: p, name: name) }
        add(a, to: t.page, name: name)
        undo?.endUndoGrouping()
        tab?.doc.updateChangeCount(.changeDone)
        selectObject(a)   // the new text is left selected, ready to be dragged
    }

    // MARK: frames on the page

    static let inkMark = "wpdf-ink"
    /// Things this layer paints instead of PDFKit: the edit objects that go into the page on save, and pen strokes made here.
    static func ownOnScreen(_ a: PDFAnnotation) -> Bool { isOwnObject(a) || (a.value(forAnnotationKey: .name) as? String) == inkMark }
    /// Takes such a thing away from PDFKit's own (coarse) display. It stays on the page for everything else.
    static func hideOwn(_ a: PDFAnnotation) { if ownOnScreen(a) { a.shouldDisplay = false } }
    /// Paints one of them in page coordinates.
    static func drawOwn(_ a: PDFAnnotation, in ctx: CGContext) {
        if (a.value(forAnnotationKey: .name) as? String) == inkMark {
            ctx.saveGState()
            ctx.translateBy(x: a.bounds.minX, y: a.bounds.minY)
            a.color.setStroke()
            for p in a.paths ?? [] {
                let q = p.copy() as! NSBezierPath
                q.lineWidth = a.border?.lineWidth ?? 1
                q.lineCapStyle = .round; q.lineJoinStyle = .round
                q.stroke()
            }
            ctx.restoreGState()
        } else {
            drawOwnObject(a)
        }
    }

    /// The boxes of the page's own text lines: what the edit tool outlines and lets the user pick.
    func objectBoxes(_ page: PDFPage) -> [NSRect] {
        let key = ObjectIdentifier(page)
        let all: [NSRect]
        if let c = lineCache[key] { all = c } else {
            var list: [NSRect] = []
            if let sel = page.selection(for: page.bounds(for: .mediaBox)) {
                for line in sel.selectionsByLine() where !((line.string ?? "").trimmingCharacters(in: .whitespacesAndNewlines).isEmpty) {
                    let b = line.bounds(for: page)
                    if b.width > 1, b.height > 1 { list.append(b) }
                }
            }
            list += Self.imageBoxes(page)
            lineCache[key] = list
            all = list
        }
        // Lines that were moved away, deleted or rewritten are under a cover or a new text box and no longer count.
        let hidden = page.annotations.filter { (($0.value(forAnnotationKey: .name) as? String) == Self.coverMark) || (Self.isOwnText($0) && ($0.color.alphaComponent > 0.5)) }.map { $0.bounds.insetBy(dx: -1, dy: -1) }
        return hidden.isEmpty ? all : all.filter { b in !hidden.contains { $0.contains(NSPoint(x: b.midX, y: b.midY)) } }
    }
    /// Where the pictures of a page are: the page's drawing commands are read, following the coordinate changes (q, Q, cm) up to
    /// each picture that is painted (Do with an image). PDFKit has no list of them.
    static func imageBoxes(_ page: PDFPage) -> [NSRect] {
        final class Scan { var ctm = CGAffineTransform.identity; var stack: [CGAffineTransform] = []; var boxes: [CGRect] = []; var cs: CGPDFContentStreamRef? }
        guard let ref = page.pageRef, let table = CGPDFOperatorTableCreate() else { return [] }
        let st = Scan()
        CGPDFOperatorTableSetCallback(table, "q") { _, info in
            let s = Unmanaged<Scan>.fromOpaque(info!).takeUnretainedValue()
            s.stack.append(s.ctm)
        }
        CGPDFOperatorTableSetCallback(table, "Q") { _, info in
            let s = Unmanaged<Scan>.fromOpaque(info!).takeUnretainedValue()
            if let last = s.stack.popLast() { s.ctm = last }
        }
        CGPDFOperatorTableSetCallback(table, "cm") { sc, info in
            let s = Unmanaged<Scan>.fromOpaque(info!).takeUnretainedValue()
            var v = [CGPDFReal](repeating: 0, count: 6)
            for i in (0..<6).reversed() { if !CGPDFScannerPopNumber(sc, &v[i]) { return } }
            s.ctm = CGAffineTransform(a: v[0], b: v[1], c: v[2], d: v[3], tx: v[4], ty: v[5]).concatenating(s.ctm)
        }
        CGPDFOperatorTableSetCallback(table, "Do") { sc, info in
            let s = Unmanaged<Scan>.fromOpaque(info!).takeUnretainedValue()
            var name: UnsafePointer<CChar>?
            guard CGPDFScannerPopName(sc, &name), let name, let cs = s.cs, let obj = CGPDFContentStreamGetResource(cs, "XObject", name) else { return }
            var stream: CGPDFStreamRef?
            guard CGPDFObjectGetValue(obj, .stream, &stream), let stream, let dict = CGPDFStreamGetDictionary(stream) else { return }
            var sub: UnsafePointer<CChar>?
            guard CGPDFDictionaryGetName(dict, "Subtype", &sub), let sub, strcmp(sub, "Image") == 0 else { return }
            s.boxes.append(CGRect(x: 0, y: 0, width: 1, height: 1).applying(s.ctm))
        }
        let cs = CGPDFContentStreamCreateWithPage(ref)
        st.cs = cs
        let scanner = CGPDFScannerCreate(cs, table, Unmanaged.passUnretained(st).toOpaque())
        CGPDFScannerScan(scanner)
        CGPDFScannerRelease(scanner)
        CGPDFContentStreamRelease(cs)
        CGPDFOperatorTableRelease(table)
        let area = page.bounds(for: .mediaBox)
        return st.boxes.map { $0.standardized }.filter { $0.width > 4 && $0.height > 4 && $0.intersects(area) }
    }
    /// The text line under a point, the smallest one when several overlap (ObjectAt on Windows).
    func objectAt(_ page: PDFPage, _ pt: NSPoint) -> NSRect? {
        objectBoxes(page).filter { $0.insetBy(dx: -1, dy: -1).contains(pt) }.min { $0.width * $0.height < $1.width * $1.height }
    }
    func drawEditMarks() {
        guard hasDoc, !gridMode else { return }
        pdfView.documentView?.enclosingScrollView?.contentView.postsBoundsChangedNotifications = true
        NSBezierPath(rect: overlay.bounds).addClip()   // views no longer clip their drawing by themselves on recent macOS
        func place(_ r: NSRect, _ page: PDFPage) -> NSRect { overlay.convert(pdfView.convert(r, from: page), from: pdfView) }
        func frame(_ r: NSRect, _ color: NSColor) {
            let q = NSRect(x: r.minX.rounded() + 0.5, y: r.minY.rounded() + 0.5, width: r.width.rounded(), height: r.height.rounded())
            color.setStroke()
            let p = NSBezierPath(rect: q); p.lineWidth = 1; p.stroke()
        }
        let blue = rgb(37, 99, 235)
        // What the app itself put on the page (moved pieces, typed text, pictures, pen strokes, covers) is painted here, at the
        // resolution of the screen. PDFKit shows annotations from a copy made at 100%, coarse as soon as the page is zoomed
        // in, so these are hidden from it (hideOwn) and drawn by this layer instead.
        if let ctx = NSGraphicsContext.current?.cgContext {
            for page in pdfView.visiblePages {
                // Pen strokes of a file saved by this app come back as ordinary annotations: they are taken over here too.
                for a in page.annotations where Self.ownOnScreen(a) && a.shouldDisplay && a !== ts.temp { a.shouldDisplay = false }
                let own = page.annotations.filter { Self.ownOnScreen($0) && !$0.shouldDisplay }
                if own.isEmpty { continue }
                func pt(_ x: CGFloat, _ y: CGFloat) -> NSPoint { overlay.convert(pdfView.convert(NSPoint(x: x, y: y), from: page), from: pdfView) }
                let o = pt(0, 0), ex = pt(1, 0), ey = pt(0, 1)
                ctx.saveGState()
                ctx.concatenate(CGAffineTransform(a: ex.x - o.x, b: ex.y - o.y, c: ey.x - o.x, d: ey.y - o.y, tx: o.x, ty: o.y))   // page units to this layer
                NSGraphicsContext.saveGraphicsState()
                NSGraphicsContext.current = NSGraphicsContext(cgContext: ctx, flipped: false)
                for a in own { Self.drawOwn(a, in: ctx) }
                NSGraphicsContext.restoreGraphicsState()
                ctx.restoreGState()
            }
        }
        if armedTool == 9 {   // every line of text that can be picked carries a thin frame
            let line = Theme.current.dark ? rgb(140, 160, 255, 0.59) : rgb(90, 110, 200, 0.51)
            for page in pdfView.visiblePages {
                for b in objectBoxes(page) {
                    let r = place(b, page).insetBy(dx: -1, dy: -1)
                    if r.intersects(overlay.bounds) { frame(r, line) }
                }
            }
        }
        var sel: NSRect?
        if let a = ts.selected, let p = a.page { sel = place(a.bounds, p) } else if let b = ts.box, let p = ts.boxPage { sel = place(b, p) }
        if let s = sel?.insetBy(dx: -3, dy: -3), s.intersects(overlay.bounds) {   // solid frame, eight handles, the lower right one larger: it resizes
            frame(s, blue)
            func handle(_ x: CGFloat, _ y: CGFloat, _ half: CGFloat) {
                let h = NSRect(x: x.rounded() - half, y: y.rounded() - half, width: half * 2 + 1, height: half * 2 + 1)
                NSColor.white.setFill(); h.insetBy(dx: -1, dy: -1).fill()
                blue.setFill(); h.fill()
            }
            for (x, y) in [(s.minX, s.minY), (s.midX, s.minY), (s.maxX, s.minY), (s.minX, s.midY), (s.maxX, s.midY), (s.minX, s.maxY), (s.midX, s.maxY)] { handle(x, y, 3) }
            handle(s.maxX, s.maxY, 5)
        }
        if let t = typing { frame(t.view.frame.insetBy(dx: -3, dy: -3), blue) }
    }

    // MARK: right-click menu of the page

    func pageMenu(for e: NSEvent) -> NSMenu? {
        guard hasDoc, typing == nil else { return nil }
        let vp = pdfView.convert(e.locationInWindow, from: nil)
        menuPoint = pdfView.page(for: vp, nearest: true).map { ($0, pdfView.convert(vp, to: $0)) }
        let m = NSMenu()
        func add(_ title: String, _ sel: Selector, key: String = "", on: Bool = false) {
            let it = NSMenuItem(title: title, action: sel, keyEquivalent: key)
            it.target = self
            it.state = on ? .on : .off
            m.addItem(it)
        }
        if !((pdfView.currentSelection?.string ?? "").isEmpty) {
            add(L("Copy text", "คัดลอกข้อความ"), #selector(menuCopy(_:)))
            add(L("Highlight selected text", "ไฮไลต์ข้อความที่เลือก"), #selector(highlightSelection(_:)))
            m.addItem(.separator())
        }
        if ts.selected != nil || ts.box != nil {
            add(L("Delete selection", "ลบสิ่งที่เลือก"), #selector(menuDelete(_:)))
            m.addItem(.separator())
        }
        add(L("Add sticky note here", "เพิ่มโน้ตตรงนี้"), #selector(menuNoteHere(_:)))
        add(L("Add text here", "เพิ่มข้อความตรงนี้"), #selector(menuTextHere(_:)))
        add(L("Edit text and images", "แก้ไขข้อความและรูปภาพ"), #selector(menuEdit(_:)), on: armedTool == 9)
        m.addItem(.separator())
        add(L("Create link", "สร้างลิงก์"), #selector(menuLink(_:)), on: armedTool == 8)
        add(L("Mark for redaction", "ทำเครื่องหมายปกปิดข้อมูล"), #selector(menuRedact(_:)), on: armedTool == 7)
        m.addItem(.separator())
        add(L("Zoom in", "ขยาย"), #selector(zoomIn(_:)))
        add(L("Zoom out", "ย่อ"), #selector(zoomOut(_:)))
        add(L("Fit width", "พอดีความกว้าง"), #selector(fitWidth(_:)), on: fitMode == 1)
        add(L("Fit page", "พอดีทั้งหน้า"), #selector(fitPage(_:)), on: fitMode == 2)
        m.addItem(.separator())
        add(L("Rotate this page", "หมุนหน้านี้"), #selector(rotateRight(_:)))
        add(L("Organize pages", "จัดการหน้าแบบกริด"), #selector(toggleGrid(_:)))
        m.addItem(.separator())
        add(L("Find", "ค้นหา"), #selector(focusSearch(_:)))
        add(L("Print", "พิมพ์"), #selector(menuPrint(_:)))
        m.addItem(.separator())
        add(L("Full screen", "โหมดเต็มจอ"), #selector(menuFullScreen(_:)))
        add(L("Document properties", "คุณสมบัติเอกสาร"), #selector(showProperties(_:)))
        return m
    }
    @objc func menuCopy(_ sender: Any?) { pdfView.copy(sender) }
    @objc func menuDelete(_ sender: Any?) { deleteSelected() }
    @objc func menuNoteHere(_ sender: Any?) {
        guard let (page, pt) = menuPoint else { return }
        var s = TextStyle(); s.size = 11
        beginTyping(on: page, topLeft: pt, style: s, wrap: 220, note: true)
    }
    @objc func menuTextHere(_ sender: Any?) {
        guard let (page, pt) = menuPoint else { return }
        beginTyping(on: page, topLeft: pt, style: lastTextStyle, wrap: max(120, page.bounds(for: .cropBox).maxX - 36 - pt.x), autoWrap: true)
    }
    @objc func menuEdit(_ sender: Any?) { useTool(9) }
    @objc func menuLink(_ sender: Any?) { useTool(8) }
    @objc func menuRedact(_ sender: Any?) { useTool(7) }
    @objc func menuPrint(_ sender: Any?) { printCurrent() }
    @objc func menuFullScreen(_ sender: Any?) { window?.toggleFullScreen(sender) }
}
