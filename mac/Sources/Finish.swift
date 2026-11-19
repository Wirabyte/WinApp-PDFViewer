// Pieces that make saved files behave like the Windows app's: edited text becomes real page text on save, pages that
// were replaced keep their bookmarks and links, redacted pages stay searchable outside the black boxes.
// Also the dialog runner used by tests, the Preferences window and the "Save as W-PDF" print service.
import Cocoa
import PDFKit
import CoreText

var dialogShots = 0
/// Runs the body a moment later even while a dialog is open. (Blocks queued on the main dispatch queue do not run then.)
func afterModal(_ delay: TimeInterval, _ body: @escaping () -> Void) {
    let t = Timer(timeInterval: delay, repeats: false) { _ in body() }
    RunLoop.main.add(t, forMode: .common)
}
/// Shows a dialog in the app's own look (Dialog.swift). In a test run its picture is saved and its first button pressed.
@discardableResult func runAlert(_ a: NSAlert) -> NSApplication.ModalResponse { ThemedAlert.run(a) }
func snapshot(_ w: NSWindow, to path: String) {
    guard let v = w.contentView?.superview ?? w.contentView, let rep = v.bitmapImageRepForCachingDisplay(in: v.bounds) else { return }
    v.cacheDisplay(in: v.bounds, to: rep)
    try? rep.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: path))
}

extension ViewerWindowController {
    // MARK: bookmarks and links follow replaced pages

    /// After pages were swapped (old, new), bookmarks and links that pointed at an old page point at the new one.
    static func retarget(_ doc: PDFDocument, _ pairs: [(PDFPage, PDFPage)]) {
        guard !pairs.isEmpty else { return }
        func moved(_ d: PDFDestination?) -> PDFDestination? {
            guard let d, let p = d.page, let np = pairs.first(where: { $0.0 === p })?.1 else { return nil }
            return PDFDestination(page: np, at: d.point)
        }
        func walk(_ node: PDFOutline) {
            if let nd = moved(node.destination) { node.destination = nd }
            else if let act = node.action as? PDFActionGoTo, let nd = moved(act.destination) { node.action = PDFActionGoTo(destination: nd) }
            for i in 0..<node.numberOfChildren { if let c = node.child(at: i) { walk(c) } }
        }
        if let root = doc.outlineRoot { walk(root) }
        for i in 0..<doc.pageCount {
            guard let page = doc.page(at: i) else { continue }
            for a in page.annotations where a.type == "Link" {
                if let nd = moved(a.destination) { a.destination = nd }
                else if let act = a.action as? PDFActionGoTo, let nd = moved(act.destination) { a.action = PDFActionGoTo(destination: nd) }
            }
        }
    }

    // MARK: edited text becomes page text when saving

    /// Draws a text box the way it shows on screen, in page coordinates.
    static func drawTextBox(_ a: PDFAnnotation) {
        if a.color.alphaComponent > 0.01 { a.color.setFill(); a.bounds.fill() }
        let p = NSMutableParagraphStyle()
        p.alignment = a.alignment
        let s = NSAttributedString(string: a.contents ?? "", attributes: [.font: a.font ?? NSFont.systemFont(ofSize: 12), .foregroundColor: a.fontColor ?? NSColor.black, .paragraphStyle: p])
        s.draw(in: a.bounds.insetBy(dx: 2, dy: 1))
    }
    // MARK: invisible text over a redacted page

    /// The text lines of a page that do not touch any of the given areas: (bounds, text).
    static func linesOutside(_ page: PDFPage, _ rects: [NSRect]) -> [(NSRect, String)] {
        guard let all = page.selection(for: page.bounds(for: .mediaBox)) else { return [] }
        var out: [(NSRect, String)] = []
        for line in all.selectionsByLine() {
            let b = line.bounds(for: page), s = (line.string ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
            if s.isEmpty || b.width < 1 || b.height < 1 || rects.contains(where: { $0.insetBy(dx: -2, dy: -2).intersects(b) }) { continue }
            out.append((b, s))
        }
        return out
    }
    /// A one-page PDF that holds the lines as invisible text at their places. It is written by hand, with a font whose
    /// character table says exactly which character each code is: text drawn through CoreGraphics comes back garbled
    /// for Thai (its fonts join letters into combined glyphs that cannot be read back).
    static func textLayer(_ lines: [(NSRect, String)], box: NSRect, offset: NSPoint) -> Data {
        var codes: [UInt16: Int] = [:], order: [UInt16] = []
        var content = ""
        for (b, s) in lines {
            let units = Array(s.utf16)
            guard !units.isEmpty, b.width > 0.5 else { continue }
            var hex = ""
            for u in units {
                if codes[u] == nil { order.append(u); codes[u] = order.count }
                hex += String(format: "%04X", codes[u]!)
            }
            let size = max(4, b.height * 0.8)
            let stretch = max(1, min(2000, b.width / (CGFloat(units.count) * size) * 100))   // every glyph is 1 em wide
            content += String(format: "BT 3 Tr /F1 %.2f Tf %.2f Tz 1 0 0 1 %.2f %.2f Tm <%@> Tj ET\n", size, stretch, b.minX - offset.x, b.minY - offset.y + b.height * 0.22, hex)
        }
        var cmap = "/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n/CMapName /Adobe-Identity-UCS def\n/CMapType 2 def\n1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n"
        var i = 0
        while i < order.count {
            let n = min(100, order.count - i)
            cmap += "\(n) beginbfchar\n"
            for k in i..<(i + n) { cmap += String(format: "<%04X> <%04X>\n", k + 1, order[k]) }
            cmap += "endbfchar\n"
            i += n
        }
        cmap += "endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n"
        let media = String(format: "[%.2f %.2f %.2f %.2f]", box.minX, box.minY, box.maxX, box.maxY)
        let objects = [
            "<< /Type /Catalog /Pages 2 0 R >>",
            "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox \(media) /Contents 4 0 R /Resources << /Font << /F1 5 0 R >> >> >>",
            "<< /Length \(content.utf8.count) >>\nstream\n\(content)\nendstream",
            "<< /Type /Font /Subtype /Type0 /BaseFont /Helvetica /Encoding /Identity-H /DescendantFonts [6 0 R] /ToUnicode 7 0 R >>",
            "<< /Type /Font /Subtype /CIDFontType2 /BaseFont /Helvetica /CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >> /FontDescriptor 8 0 R /DW 1000 /CIDToGIDMap /Identity >>",
            "<< /Length \(cmap.utf8.count) >>\nstream\n\(cmap)\nendstream",
            "<< /Type /FontDescriptor /FontName /Helvetica /Flags 32 /FontBBox [0 -200 1000 900] /ItalicAngle 0 /Ascent 800 /Descent -200 /CapHeight 700 /StemV 80 >>"]
        var out = Data("%PDF-1.7\n".utf8), offsets: [Int] = []
        for (n, o) in objects.enumerated() {
            offsets.append(out.count)
            out.append(Data("\(n + 1) 0 obj\n\(o)\nendobj\n".utf8))
        }
        let xref = out.count
        var table = "xref\n0 \(objects.count + 1)\n0000000000 65535 f \n"
        for o in offsets { table += String(format: "%010d 00000 n \n", o) }
        out.append(Data((table + "trailer\n<< /Size \(objects.count + 1) /Root 1 0 R >>\nstartxref\n\(xref)\n%%EOF\n").utf8))
        return out
    }

    // MARK: "Save as W-PDF" in every print dialog

    private static var serviceURL: URL {
        FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("Library/PDF Services/Save as W-PDF")
    }
    static var serviceInstalled: Bool { (try? FileManager.default.destinationOfSymbolicLink(atPath: serviceURL.path)) != nil }
    /// macOS lists what is in ~/Library/PDF Services in the PDF menu of every print dialog (Word, Excel, PowerPoint,
    /// Safari, anything). Choosing the entry makes the PDF and opens it here. This is the Mac counterpart of the
    /// "Save as W-PDF" button the Windows app adds to Office.
    @discardableResult static func setService(installed: Bool) -> Bool {
        let fm = FileManager.default, link = serviceURL
        try? fm.removeItem(at: link)
        guard installed else { return true }
        try? fm.createDirectory(at: link.deletingLastPathComponent(), withIntermediateDirectories: true)
        return (try? fm.createSymbolicLink(at: link, withDestinationURL: Bundle.main.bundleURL)) != nil
    }
    @objc func togglePrintService(_ sender: Any?) {
        let on = !Self.serviceInstalled
        let ok = Self.setService(installed: on)
        let a = NSAlert()
        a.messageText = !ok ? L("Could not add the print dialog entry", "เพิ่มรายการในหน้าต่างพิมพ์ไม่สำเร็จ") : (on ? L("\"Save as W-PDF\" was added", "เพิ่ม \"Save as W-PDF\" แล้ว") : L("\"Save as W-PDF\" was removed", "นำ \"Save as W-PDF\" ออกแล้ว"))
        a.informativeText = on && ok ? L("In Word, Excel, PowerPoint or any other app choose Print, open the PDF menu at the bottom of the print dialog and pick Save as W-PDF. The document opens here as a PDF.", "ใน Word, Excel, PowerPoint หรือแอปอื่น ให้เลือก พิมพ์ แล้วเปิดเมนู PDF ด้านล่างของหน้าต่างพิมพ์ และเลือก Save as W-PDF เอกสารจะเปิดที่นี่เป็น PDF") : ""
        runAlert(a)
    }
}

/// Preferences with categories on the left, like the Windows app.
final class PrefsWindow: NSObject {
    private let win = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 640, height: 420), styleMask: [.titled, .closable], backing: .buffered, defer: false)
    private let side = PrefsSide(frame: NSRect(x: 0, y: 0, width: 170, height: 420))
    private var panes: [NSView] = []
    private var save: [() -> Void] = []
    private var ok = false
    private var themeChoice: NSPopUpButton!

    private func pane(_ build: (NSView, inout CGFloat) -> Void) -> NSView {
        let v = NSView(frame: NSRect(x: 170, y: 56, width: 470, height: 364))
        var y: CGFloat = 340
        build(v, &y)
        return v
    }
    private func label(_ s: String, _ v: NSView, _ y: CGFloat) {
        let l = NSTextField(labelWithString: s); l.frame = NSRect(x: 24, y: y + 4, width: 180, height: 18); v.addSubview(l)
    }
    private func popup(_ title: String, _ items: [String], _ sel: Int, _ v: NSView, _ y: inout CGFloat) -> NSPopUpButton {
        y -= 36; label(title, v, y)
        let p = NSPopUpButton(frame: NSRect(x: 206, y: y, width: 240, height: 26)); p.addItems(withTitles: items); p.selectItem(at: max(0, min(items.count - 1, sel))); v.addSubview(p); return p
    }
    private func check(_ title: String, _ on: Bool, _ v: NSView, _ y: inout CGFloat) -> NSButton {
        y -= 32; let c = NSButton(checkboxWithTitle: title, target: nil, action: nil); c.frame = NSRect(x: 24, y: y, width: 430, height: 20); c.state = on ? .on : .off; v.addSubview(c); return c
    }
    private func well(_ title: String, _ color: NSColor, _ v: NSView, _ y: inout CGFloat) -> NSColorWell {
        y -= 36; label(title, v, y); let w = NSColorWell(frame: NSRect(x: 208, y: y, width: 54, height: 26)); w.color = color; v.addSubview(w); return w
    }
    private func head(_ s: String, _ v: NSView, _ y: inout CGFloat) {
        y -= 30; let l = NSTextField(labelWithString: s); l.font = Fonts.bold(16); l.frame = NSRect(x: 24, y: y, width: 420, height: 24); v.addSubview(l); y -= 6
    }

    func run(startAt category: Int = 0) -> Bool {
        let ud = UserDefaults.standard
        win.title = L("Preferences", "การตั้งค่า")
        let root = NSView(frame: NSRect(x: 0, y: 0, width: 640, height: 420))
        win.contentView = root
        panes = [
            pane { v, y in
                head(L("General", "ทั่วไป"), v, &y)
                themeChoice = popup(L("Theme", "ธีม"), [L("Same as macOS", "ตาม macOS"), L("Dark", "มืด"), L("Light", "สว่าง")], ["dark": 1, "light": 2][ud.string(forKey: "theme") ?? ""] ?? 0, v, &y)
                let lang = popup(L("Language (after restart)", "ภาษา (มีผลเมื่อเปิดใหม่)"), [L("Same as macOS", "ตาม macOS"), "English", "ไทย"], ["en": 1, "th": 2][Prefs.language] ?? 0, v, &y)
                let pane = check(L("Show the tools pane when the app starts", "แสดงแผงเครื่องมือเมื่อเปิดโปรแกรม"), Prefs.showPane, v, &y)
                let svc = check(L("Show \"Save as W-PDF\" in the print dialog of every app", "แสดง \"Save as W-PDF\" ในหน้าต่างพิมพ์ของทุกแอป"), ViewerWindowController.serviceInstalled, v, &y)
                save.append {
                    ud.set(["system", "en", "th"][lang.indexOfSelectedItem], forKey: "language"); ud.set(pane.state == .on, forKey: "showPane")
                    if (svc.state == .on) != ViewerWindowController.serviceInstalled { ViewerWindowController.setService(installed: svc.state == .on) }
                }
            },
            pane { v, y in
                head(L("Page display", "การแสดงหน้า"), v, &y)
                let zoom = popup(L("Zoom when opening", "ซูมเมื่อเปิดไฟล์"), [L("Fit width", "พอดีความกว้าง"), L("Fit page", "พอดีทั้งหน้า"), L("Actual size", "ขนาดจริง 100%")], Prefs.zoom, v, &y)
                let layout = popup(L("Page layout", "การจัดหน้า"), [L("Single page", "หน้าเดียว"), L("Two pages", "สองหน้า"), L("Book", "แบบหนังสือ")], Prefs.layout, v, &y)
                let cont = check(L("Continuous scrolling", "เลื่อนหน้าต่อเนื่อง"), Prefs.continuous, v, &y)
                save.append { ud.set(zoom.indexOfSelectedItem, forKey: "zoom"); ud.set(layout.indexOfSelectedItem, forKey: "layout"); ud.set(cont.state == .on, forKey: "continuous") }
            },
            pane { v, y in
                head(L("Comments and drawing", "Comment และการวาด"), v, &y)
                y -= 36; label(L("Author name", "ชื่อผู้เขียน"), v, y)
                let author = NSTextField(frame: NSRect(x: 208, y: y + 1, width: 236, height: 24)); author.stringValue = ud.string(forKey: "author") ?? ""; author.placeholderString = NSFullUserName(); v.addSubview(author)
                let hl = well(L("Highlight colour", "สีไฮไลต์"), Prefs.highlight, v, &y)
                let ink = well(L("Pen colour", "สีปากกา"), Prefs.ink, v, &y)
                let width = popup(L("Pen width", "ความหนาปากกา"), ["1", "2", "3", "5", "8"], [1.0, 2.2, 3, 5, 8].firstIndex { $0 >= Double(Prefs.inkWidth) } ?? 1, v, &y)
                save.append { ud.set(author.stringValue, forKey: "author"); Prefs.setColor("highlightColor", hl.color); Prefs.setColor("inkColor", ink.color); ud.set([1.0, 2.2, 3, 5, 8][width.indexOfSelectedItem], forKey: "inkWidth") }
            }]
        side.titles = [(L("General", "ทั่วไป"), "gearshape"), (L("Page display", "การแสดงหน้า"), "doc.text"), (L("Comments", "Comment"), "text.bubble")]
        side.onPick = { [unowned self] i in show(i) }
        root.addSubview(side)
        for p in panes { root.addSubview(p) }
        let okB = NSButton(title: L("OK", "ตกลง"), target: self, action: #selector(done(_:))); okB.frame = NSRect(x: 530, y: 14, width: 96, height: 32); okB.keyEquivalent = "\r"; okB.tag = 1
        let cancel = NSButton(title: L("Cancel", "ยกเลิก"), target: self, action: #selector(done(_:))); cancel.frame = NSRect(x: 428, y: 14, width: 96, height: 32); cancel.keyEquivalent = "\u{1b}"
        root.addSubview(okB); root.addSubview(cancel)
        show(category)
        win.center()
        if PDFDoc.testMode {
            afterModal(0.4) { [self] in dialogShots += 1; snapshot(win, to: "/tmp/wpdf/dlg-\(dialogShots).png"); okB.performClick(nil) }
        }
        NSApp.runModal(for: win)
        win.orderOut(nil)
        guard ok else { return false }
        save.forEach { $0() }
        let c = ViewerWindowController.shared
        switch themeChoice.indexOfSelectedItem {
        case 1: c.setTheme(dark: true)
        case 2: c.setTheme(dark: false)
        default: ud.removeObject(forKey: "theme"); NSApp.appearance = nil; c.themeChanged()
        }
        return true
    }
    private func show(_ i: Int) {
        side.picked = max(0, min(panes.count - 1, i)); side.needsDisplay = true
        for (k, p) in panes.enumerated() { p.isHidden = k != side.picked }
    }
    @objc private func done(_ sender: NSButton) { ok = sender.tag == 1; NSApp.stopModal() }
}

/// The category list of the Preferences window, drawn in the app's own style.
final class PrefsSide: NSView {
    var titles: [(String, String)] = []
    var picked = 0
    var onPick: ((Int) -> Void)?
    override var isFlipped: Bool { true }
    override func draw(_ r: NSRect) {
        let t = Theme.current
        t.panel.setFill(); bounds.fill()
        t.line.setFill(); NSRect(x: bounds.maxX - 1, y: 0, width: 1, height: bounds.height).fill()
        for (i, item) in titles.enumerated() {
            let row = NSRect(x: 10, y: 18 + CGFloat(i) * 40, width: bounds.width - 20, height: 36)
            if i == picked { fillRound(row, 7, t.accentSoft, border: t.accent.withAlphaComponent(0.55)) }
            drawSymbol(item.1, in: NSRect(x: row.minX + 8, y: row.minY, width: 22, height: row.height), size: 14, color: i == picked ? t.accent : t.icon)
            drawText(item.0, in: NSRect(x: row.minX + 38, y: row.minY, width: row.width - 44, height: row.height), font: Fonts.body(14), color: t.text)
        }
    }
    override func mouseDown(with e: NSEvent) {
        let p = convert(e.locationInWindow, from: nil), i = Int((p.y - 18) / 40)
        if p.y >= 18, i >= 0, i < titles.count { onPick?(i) }
    }
}
