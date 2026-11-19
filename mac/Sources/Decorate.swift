// Things written into the pages (header and footer, page numbers, watermark), export, extra page operations,
// bookmark editing and the list of comments.
import Cocoa
import PDFKit
import UniformTypeIdentifiers

extension ViewerWindowController {
    // MARK: writing onto pages

    /// A copy of the page with extra drawing added to its content. `draw` works in the page as seen on screen:
    /// origin at the bottom left, size as given. Text drawn there is real text: it can be searched and copied.
    static func baked(_ page: PDFPage, raw: (() -> Void)? = nil, draw: (NSSize) -> Void) -> PDFPage? {
        let rot = ((page.rotation % 360) + 360) % 360
        let anns = page.annotations
        for a in anns { page.removeAnnotation(a) }      // annotations are carried over, not flattened
        page.rotation = 0
        defer { page.rotation = rot; for a in anns { page.addAnnotation(a) } }
        var box = page.bounds(for: .mediaBox)
        let crop = page.bounds(for: .cropBox)
        let data = NSMutableData()
        guard let consumer = CGDataConsumer(data: data as CFMutableData), let ctx = CGContext(consumer: consumer, mediaBox: &box, nil) else { return nil }
        ctx.beginPDFPage(nil)
        ctx.saveGState()
        // The original page is embedded as it is, which keeps its fonts and so its searchable text. (PDFPage.draw
        // redraws the glyphs without their character codes: the text of the page could no longer be found or copied.)
        if let ref = page.pageRef, ref.rotationAngle == 0 { ctx.drawPDFPage(ref) } else { page.draw(with: .mediaBox, to: ctx) }
        ctx.restoreGState()
        if let raw {   // extra drawing in plain page coordinates
            NSGraphicsContext.saveGraphicsState()
            NSGraphicsContext.current = NSGraphicsContext(cgContext: ctx, flipped: false)
            raw()
            NSGraphicsContext.restoreGraphicsState()
        }
        ctx.translateBy(x: crop.minX, y: crop.minY)
        var size = crop.size
        switch rot {
        case 90: ctx.translateBy(x: crop.width, y: 0); ctx.rotate(by: .pi / 2); size = NSSize(width: crop.height, height: crop.width)
        case 180: ctx.translateBy(x: crop.width, y: crop.height); ctx.rotate(by: .pi)
        case 270: ctx.translateBy(x: 0, y: crop.height); ctx.rotate(by: -.pi / 2); size = NSSize(width: crop.height, height: crop.width)
        default: break
        }
        NSGraphicsContext.saveGraphicsState()
        NSGraphicsContext.current = NSGraphicsContext(cgContext: ctx, flipped: false)
        draw(size)
        NSGraphicsContext.restoreGraphicsState()
        ctx.endPDFPage()
        ctx.closePDF()
        guard let np = PDFDocument(data: data as Data)?.page(at: 0) else { return nil }
        np.setBounds(crop, for: .cropBox)
        np.rotation = rot
        for a in anns { if let c = a.copy() as? PDFAnnotation { np.addAnnotation(c) } }
        return np
    }
    private func bakeAll(name: String, _ draw: (Int, Int, NSSize) -> Void) {
        if overlayAll(name: name, draw) { return }   // the normal way; what follows is the fallback
        guard let doc else { return }
        let n = doc.pageCount
        var swaps: [(Int, PDFPage)] = []
        for i in 0..<n {
            guard let page = doc.page(at: i), let np = Self.baked(page, draw: { draw(i, n, $0) }) else { continue }
            swaps.append((i, np))
        }
        swapPages(swaps, name: name)
    }

    /// texts: header left, centre, right, then footer left, centre, right. {page} {pages} {date} are filled in.
    func addHeaderFooter(_ texts: [String], size: CGFloat = 10, margin: CGFloat = 28, first: Int = 1, name: String? = nil) {
        guard texts.contains(where: { !$0.isEmpty }) else { return }
        let f = DateFormatter(); f.dateStyle = .medium
        let date = f.string(from: Date())
        let attrs: [NSAttributedString.Key: Any] = [.font: NSFont(name: "Helvetica Neue", size: size) ?? .systemFont(ofSize: size), .foregroundColor: NSColor(white: 0.2, alpha: 1)]
        bakeAll(name: name ?? L("Header and Footer", "หัวกระดาษและท้ายกระดาษ")) { i, n, sz in
            for (k, raw) in texts.enumerated() where k < 6 && !raw.isEmpty {
                let s = raw.replacingOccurrences(of: "{page}", with: "\(i + first)").replacingOccurrences(of: "{pages}", with: "\(n + first - 1)").replacingOccurrences(of: "{date}", with: date) as NSString
                let w = s.size(withAttributes: attrs).width
                let x = k % 3 == 0 ? margin : (k % 3 == 1 ? (sz.width - w) / 2 : sz.width - margin - w)
                s.draw(at: NSPoint(x: x, y: k < 3 ? sz.height - margin - size : margin), withAttributes: attrs)
            }
        }
    }
    @objc func headerFooter(_ sender: Any?) {
        let a = NSAlert()
        a.messageText = L("Header and Footer", "หัวกระดาษและท้ายกระดาษ")
        a.informativeText = L("Use {page} for the page number, {pages} for the page count and {date} for today's date.", "ใช้ {page} แทนเลขหน้า {pages} แทนจำนวนหน้า และ {date} แทนวันที่วันนี้")
        let box = NSView(frame: NSRect(x: 0, y: 0, width: 460, height: 96))
        var fields: [NSTextField] = []
        for row in 0..<2 {
            let label = NSTextField(labelWithString: row == 0 ? L("Header", "หัวกระดาษ") : L("Footer", "ท้ายกระดาษ"))
            label.frame = NSRect(x: 0, y: CGFloat(70 - row * 32), width: 76, height: 18)
            box.addSubview(label)
            for col in 0..<3 {
                let f = NSTextField(frame: NSRect(x: 80 + CGFloat(col) * 128, y: CGFloat(66 - row * 32), width: 122, height: 24))
                f.placeholderString = [L("left", "ซ้าย"), L("centre", "กลาง"), L("right", "ขวา")][col]
                box.addSubview(f); fields.append(f)
            }
        }
        let sizeLabel = NSTextField(labelWithString: L("Text size", "ขนาดตัวอักษร")); sizeLabel.frame = NSRect(x: 0, y: 4, width: 100, height: 18)
        let size = NSTextField(frame: NSRect(x: 104, y: 0, width: 50, height: 24)); size.stringValue = "10"
        box.addSubview(sizeLabel); box.addSubview(size)
        a.accessoryView = box
        a.addButton(withTitle: L("Add", "เพิ่ม"))
        a.addButton(withTitle: L("Cancel", "ยกเลิก"))
        guard runAlert(a) == .alertFirstButtonReturn else { return }
        addHeaderFooter(fields.map { $0.stringValue }, size: max(5, min(40, CGFloat(Double(size.stringValue) ?? 10))))
    }
    @objc func pageNumbers(_ sender: Any?) {
        let a = NSAlert()
        a.messageText = L("Add Page Numbers", "ใส่เลขหน้า")
        let box = NSView(frame: NSRect(x: 0, y: 0, width: 320, height: 92))
        let pos = NSPopUpButton(frame: NSRect(x: 0, y: 64, width: 320, height: 26))
        pos.addItems(withTitles: [L("Bottom centre", "ล่าง กลาง"), L("Bottom right", "ล่าง ขวา"), L("Bottom left", "ล่าง ซ้าย"), L("Top centre", "บน กลาง"), L("Top right", "บน ขวา"), L("Top left", "บน ซ้าย")])
        let fmt = NSPopUpButton(frame: NSRect(x: 0, y: 32, width: 320, height: 26))
        fmt.addItems(withTitles: ["1", "1 / N", L("Page 1", "หน้า 1"), L("Page 1 of N", "หน้า 1 จาก N")])
        let label = NSTextField(labelWithString: L("Start at", "เริ่มที่เลข")); label.frame = NSRect(x: 0, y: 4, width: 90, height: 18)
        let start = NSTextField(frame: NSRect(x: 94, y: 0, width: 60, height: 24)); start.stringValue = "1"
        for v in [pos, fmt, label, start] as [NSView] { box.addSubview(v) }
        a.accessoryView = box
        a.addButton(withTitle: L("Add", "เพิ่ม"))
        a.addButton(withTitle: L("Cancel", "ยกเลิก"))
        guard runAlert(a) == .alertFirstButtonReturn else { return }
        let text = ["{page}", "{page} / {pages}", L("Page {page}", "หน้า {page}"), L("Page {page} of {pages}", "หน้า {page} จาก {pages}")][fmt.indexOfSelectedItem]
        var texts = [String](repeating: "", count: 6)
        texts[[4, 5, 3, 1, 2, 0][pos.indexOfSelectedItem]] = text
        addHeaderFooter(texts, first: Int(start.stringValue) ?? 1, name: L("Page Numbers", "เลขหน้า"))
    }
    func addWatermark(_ text: String) {
        guard !text.isEmpty else { return }
        bakeAll(name: L("Watermark", "ลายน้ำ")) { _, _, sz in
            let diag = hypot(sz.width, sz.height)
            var fs: CGFloat = 80
            let probe = (text as NSString).size(withAttributes: [.font: NSFont.boldSystemFont(ofSize: fs)])
            if probe.width > 0 { fs = max(12, min(200, fs * diag * 0.62 / probe.width)) }
            let attrs: [NSAttributedString.Key: Any] = [.font: NSFont.boldSystemFont(ofSize: fs), .foregroundColor: NSColor(white: 0.45, alpha: 0.22)]
            let s = (text as NSString).size(withAttributes: attrs)
            let t = NSAffineTransform()
            t.translateX(by: sz.width / 2, yBy: sz.height / 2)
            t.rotate(byRadians: atan2(sz.height, sz.width))
            t.concat()
            (text as NSString).draw(at: NSPoint(x: -s.width / 2, y: -s.height / 2), withAttributes: attrs)
        }
    }
    @objc func watermark(_ sender: Any?) {
        guard let t = promptText(L("Add Watermark", "ใส่ลายน้ำ"), L("The text is written diagonally across every page.", "ข้อความจะถูกเขียนเฉียงทับทุกหน้า"), value: L("CONFIDENTIAL", "ลับ")) else { return }
        addWatermark(t)
    }

    // MARK: export

    private func exportPanel(_ ext: String, _ type: UTType) -> URL? {
        let s = NSSavePanel()
        s.allowedContentTypes = [type]
        s.nameFieldStringValue = baseName + "." + ext
        return s.runModal() == .OK ? s.url : nil
    }
    @discardableResult func exportText(to url: URL) -> Bool {
        guard let doc else { return false }
        let parts = (0..<doc.pageCount).map { doc.page(at: $0)?.string ?? "" }
        return (try? parts.joined(separator: "\n\n").write(to: url, atomically: true, encoding: .utf8)) != nil
    }
    @discardableResult func exportWord(to url: URL) -> Bool {
        guard let doc else { return false }
        let out = NSMutableAttributedString()
        for i in 0..<doc.pageCount {
            guard let page = doc.page(at: i) else { continue }
            if i > 0 { out.append(NSAttributedString(string: "\u{000C}")) }   // page break
            out.append(page.attributedString ?? NSAttributedString(string: page.string ?? ""))
        }
        guard let data = try? out.data(from: NSRange(location: 0, length: out.length), documentAttributes: [.documentType: NSAttributedString.DocumentType.officeOpenXML]) else { return false }
        return (try? data.write(to: url)) != nil
    }
    @discardableResult func exportJPG(into dir: URL) -> Int {
        guard let doc else { return 0 }
        var n = 0
        for i in 0..<doc.pageCount {
            guard let page = doc.page(at: i) else { continue }
            let b = page.bounds(for: .cropBox), rotated = page.rotation % 180 != 0
            let size = NSSize(width: (rotated ? b.height : b.width) * 150 / 72, height: (rotated ? b.width : b.height) * 150 / 72)
            let img = page.thumbnail(of: size, for: .cropBox)
            guard let tiff = img.tiffRepresentation, let rep = NSBitmapImageRep(data: tiff), let jpg = rep.representation(using: .jpeg, properties: [.compressionFactor: 0.88]) else { continue }
            let name = String(format: "%@-%03d.jpg", baseName, i + 1)
            if (try? jpg.write(to: dir.appendingPathComponent(name))) != nil { n += 1 }
        }
        return n
    }
    @objc func exportTextFile(_ sender: Any?) {
        guard let url = exportPanel("txt", .plainText) else { return }
        if !exportText(to: url) { showInfo(L("Could not save", "บันทึกไม่สำเร็จ"), url.path) }
    }
    @objc func exportWordFile(_ sender: Any?) {
        guard let url = exportPanel("docx", UTType(filenameExtension: "docx") ?? .data) else { return }
        if !exportWord(to: url) { showInfo(L("Could not save", "บันทึกไม่สำเร็จ"), url.path) }
    }
    @objc func exportJPGFiles(_ sender: Any?) {
        let p = NSOpenPanel()
        p.canChooseFiles = false; p.canChooseDirectories = true; p.canCreateDirectories = true
        p.message = L("Choose a folder for the pictures, one per page", "เลือกโฟลเดอร์สำหรับเก็บรูป หน้าละ 1 รูป")
        guard p.runModal() == .OK, let dir = p.url else { return }
        let n = exportJPG(into: dir)
        showInfo(L("Saved \(n) pictures", "บันทึกแล้ว \(n) รูป"), dir.path)
    }

    // MARK: create

    static func openNew(_ d: PDFDocument, name: String) {
        let nd = PDFDoc()
        nd.pdf = d
        nd.displayName = name
        NSDocumentController.shared.addDocument(nd)
        nd.showWindows()
        nd.updateChangeCount(.changeDone)
    }
    @objc func imagesToPDF(_ sender: Any?) {
        let p = NSOpenPanel()
        p.allowsMultipleSelection = true
        p.allowedContentTypes = [.png, .jpeg, .tiff, .bmp, .gif, .heic]
        p.message = L("Choose the pictures, one page each", "เลือกรูปภาพ รูปละ 1 หน้า")
        guard p.runModal() == .OK else { return }
        let urls = p.urls.sorted { $0.lastPathComponent.localizedStandardCompare($1.lastPathComponent) == .orderedAscending }
        let d = PDFDocument()
        for u in urls { if let img = NSImage(contentsOf: u), let page = PDFPage(image: img) { d.insert(page, at: d.pageCount) } }
        if d.pageCount > 0 { Self.openNew(d, name: L("Pictures", "รูปภาพ")) }
    }
    /// Word, RTF, OpenDocument, HTML and text files are laid out on A4 pages by the system's own text engine.
    static func officeToPDF(_ url: URL) -> PDFDocument? {
        guard let text = try? NSAttributedString(url: url, options: [:], documentAttributes: nil) else { return nil }
        let info = NSPrintInfo()
        info.paperSize = NSSize(width: 595, height: 842)
        info.topMargin = 56; info.bottomMargin = 56; info.leftMargin = 56; info.rightMargin = 56
        info.horizontalPagination = .fit; info.verticalPagination = .automatic
        info.isHorizontallyCentered = false; info.isVerticallyCentered = false
        let out = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString + ".pdf")
        info.jobDisposition = .save
        info.dictionary()[NSPrintInfo.AttributeKey.jobSavingURL] = out
        let tv = NSTextView(frame: NSRect(x: 0, y: 0, width: 595 - 112, height: 842 - 112))
        tv.textStorage?.setAttributedString(text)
        tv.sizeToFit()
        let op = NSPrintOperation(view: tv, printInfo: info)
        op.showsPrintPanel = false; op.showsProgressPanel = false
        guard op.run(), let data = try? Data(contentsOf: out) else { return nil }
        try? FileManager.default.removeItem(at: out)
        return PDFDocument(data: data)
    }
    @objc func officeFileToPDF(_ sender: Any?) {
        let p = NSOpenPanel()
        p.allowedContentTypes = ["docx", "doc", "rtf", "rtfd", "odt", "txt", "html", "pptx", "ppt", "key", "xlsx", "xls", "numbers"].compactMap { UTType(filenameExtension: $0) }
        p.message = L("Choose a Word, PowerPoint, Excel, RTF, OpenDocument, HTML or text file", "เลือกไฟล์ Word, PowerPoint, Excel, RTF, OpenDocument, HTML หรือไฟล์ข้อความ")
        guard p.runModal() == .OK, let url = p.url else { return }
        let viaApp = ["pptx", "ppt", "key", "xlsx", "xls", "numbers"].contains(url.pathExtension.lowercased())
        guard let d = viaApp ? Self.convertWithApp(url) : Self.officeToPDF(url), d.pageCount > 0 else { showInfo(L("This file could not be converted", "แปลงไฟล์นี้ไม่สำเร็จ"), url.lastPathComponent); return }
        Self.openNew(d, name: url.deletingPathExtension().lastPathComponent)
    }

    // MARK: more page operations

    @objc func rotateAll(_ sender: Any?) { rotateEvery(by: 90) }
    private func rotateEvery(by degrees: Int) {
        guard let doc else { return }
        for i in 0..<doc.pageCount { if let p = doc.page(at: i) { p.rotation = ((p.rotation + degrees) % 360 + 360) % 360 } }
        undo?.registerUndo(withTarget: self) { me in me.rotateEvery(by: -degrees) }
        undo?.setActionName(L("Rotate All Pages", "หมุนทุกหน้า"))
        refreshAfterPageChange()
    }
    @objc func movePageUp(_ sender: Any?) { movePage(from: pageIndex, by: -1) }
    @objc func movePageDown(_ sender: Any?) { movePage(from: pageIndex, by: 1) }
    private func movePage(from i: Int, by d: Int) {
        guard let doc, i >= 0, i < doc.pageCount, i + d >= 0, i + d < doc.pageCount else { NSSound.beep(); return }
        var order = Array(0..<doc.pageCount)
        order.swapAt(i, i + d)
        if reorder(order, name: L("Move Page", "ย้ายหน้า"), goTo: i + d) { return }
        guard let moving = doc.page(at: i) else { return }
        doc.removePage(at: i)          // exchangePage throws on pages made from pictures
        doc.insert(moving, at: i + d)
        undo?.registerUndo(withTarget: self) { me in me.movePage(from: i + d, by: -d) }
        undo?.setActionName(L("Move Page", "ย้ายหน้า"))
        refreshAfterPageChange()
        if let p = doc.page(at: i + d) { pdfView.go(to: p) }
    }
    @objc func unlockPassword(_ sender: Any?) {
        guard let d = document as? PDFDoc else { return }
        if d.savePassword == nil { showInfo(L("This file has no password", "ไฟล์นี้ไม่มีรหัสผ่าน"), ""); return }
        // PDFKit always writes a document that was opened with a password as an encrypted file again, so the document
        // is rebuilt without encryption first.
        if let doc, doc.isEncrypted, !rebuild(picks: (0..<doc.pageCount).map { (0, $0) }, name: L("Remove Password", "ปลดล็อกรหัสผ่าน")) {
            showInfo(L("The password could not be removed", "ปลดล็อกรหัสผ่านไม่สำเร็จ"), L("This kind of protection is not supported.", "ไม่รองรับการป้องกันรูปแบบนี้"))
            return
        }
        d.savePassword = nil
        d.updateChangeCount(.changeDone)
        showInfo(L("Password removed", "ปลดรหัสผ่านแล้ว"), L("Save the file to keep it without a password.", "บันทึกไฟล์เพื่อเก็บไว้แบบไม่มีรหัสผ่าน"))
    }

    // MARK: bookmarks

    /// The outline that is written to the file. One built from the contents page becomes the file's own once edited.
    private func editableOutline() -> PDFOutline? {
        guard let doc, let t = tab else { return nil }
        let root = t.outline ?? PDFOutline()
        if doc.outlineRoot !== root { doc.outlineRoot = root }
        t.outline = root; t.fromContents = false; t.outlineLoaded = true
        return root
    }
    private func bookmarksChanged() {
        tab?.doc.updateChangeCount(.changeDone)
        outline.reloadData()
        sideMode = 2
        refreshChrome()
    }
    func addBookmark(title: String) {
        guard let root = editableOutline(), let page = pdfView.currentPage else { return }
        let node = PDFOutline()
        node.label = title
        let box = page.bounds(for: .cropBox)
        node.destination = PDFDestination(page: page, at: NSPoint(x: box.minX, y: box.maxY))
        root.insertChild(node, at: root.numberOfChildren)
        bookmarksChanged()
    }
    @objc func addBookmark(_ sender: Any?) {
        guard hasDoc, let t = promptText(L("Add Bookmark", "เพิ่ม bookmark"), L("Name of the bookmark for this page.", "ชื่อ bookmark ของหน้านี้"), value: L("Page \(pageNumber)", "หน้า \(pageNumber)")), !t.isEmpty else { return }
        addBookmark(title: t)
    }
    private var pickedBookmark: PDFOutline? {
        let row = outline.clickedRow >= 0 ? outline.clickedRow : outline.selectedRow
        return row >= 0 ? outline.item(atRow: row) as? PDFOutline : nil
    }
    @objc func renameBookmark(_ sender: Any?) {
        guard let node = pickedBookmark else { NSSound.beep(); return }
        guard let t = promptText(L("Rename Bookmark", "เปลี่ยนชื่อ bookmark"), "", value: node.label ?? ""), !t.isEmpty else { return }
        _ = editableOutline()
        node.label = t
        bookmarksChanged()
    }
    @objc func deleteBookmark(_ sender: Any?) {
        guard let node = pickedBookmark else { NSSound.beep(); return }
        _ = editableOutline()
        node.removeFromParent()
        bookmarksChanged()
    }
    func bookmarkMenu() -> NSMenu {
        let m = NSMenu()
        for (t, s) in [(L("Add Bookmark for This Page…", "เพิ่ม bookmark ของหน้านี้…"), #selector(addBookmark(_:))), (L("Rename…", "เปลี่ยนชื่อ…"), #selector(renameBookmark(_:))), (L("Delete", "ลบ"), #selector(deleteBookmark(_:)))] {
            let it = NSMenuItem(title: t, action: s, keyEquivalent: ""); it.target = self; m.addItem(it)
        }
        return m
    }

    // MARK: comments in the document

    /// Every comment of the document, for the list in the Comment pane.
    func commentList(limit: Int = 200) -> [(title: String, page: PDFPage, ann: PDFAnnotation)] {
        guard let doc else { return [] }
        let kinds: [String: String] = ["Text": L("Note", "โน้ต"), "FreeText": L("Text", "ข้อความ"), "Highlight": L("Highlight", "ไฮไลต์"), "Underline": L("Underline", "ขีดเส้นใต้"),
                                        "StrikeOut": L("Strikethrough", "ขีดฆ่า"), "Ink": L("Drawing", "ลายเส้น"), "Stamp": L("Stamp", "ตราประทับ")]
        var out: [(String, PDFPage, PDFAnnotation)] = []
        for i in 0..<doc.pageCount {
            guard let page = doc.page(at: i) else { continue }
            for a in page.annotations {
                guard let kind = kinds[a.type ?? ""], a !== ts.frame, a !== ts.temp else { continue }
                let text = (a.contents ?? "").replacingOccurrences(of: "\n", with: " ")
                out.append((L("p.\(i + 1)", "น.\(i + 1)") + "  " + kind + (text.isEmpty ? "" : ": " + text), page, a))
                if out.count >= limit { return out }
            }
        }
        return out
    }
    func goToComment(_ a: PDFAnnotation, on page: PDFPage) { pdfView.go(to: a.bounds.insetBy(dx: -40, dy: -60), on: page) }
}
