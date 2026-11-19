// Compare two PDF files page by page: both pages side by side, differing areas shaded red. Also the crop tool.
import Cocoa
import PDFKit

enum Comparer {
    static let scale: CGFloat = 110.0 / 72.0   // rendering resolution of the comparison
    static let block = 6                        // differences are detected and marked in blocks of this many pixels

    /// The page drawn in grey on a white canvas of w x h pixels (top row first). A missing page gives a white canvas.
    private static func gray(_ page: PDFPage?, _ w: Int, _ h: Int) -> [UInt8] {
        var buf = [UInt8](repeating: 255, count: w * h)
        guard let page else { return buf }
        buf.withUnsafeMutableBytes { raw in
            guard let ctx = CGContext(data: raw.baseAddress, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w,
                                      space: CGColorSpaceCreateDeviceGray(), bitmapInfo: CGImageAlphaInfo.none.rawValue) else { return }
            let b = page.bounds(for: .cropBox)
            let rotated = page.rotation % 180 != 0
            let pw = (rotated ? b.height : b.width) * scale, ph = (rotated ? b.width : b.height) * scale
            ctx.translateBy(x: 0, y: CGFloat(h) - ph)          // top-left corner of the canvas
            ctx.setFillColor(gray: 1, alpha: 1)
            ctx.fill(CGRect(x: 0, y: 0, width: pw, height: ph))
            ctx.scaleBy(x: scale, y: scale)
            ViewerWindowController.showingOwn(page) { page.draw(with: .cropBox, to: ctx) }
        }
        return buf
    }

    /// Builds the comparison document. Returns it with the number of pages that differ.
    static func compare(_ a: PDFDocument, _ b: PDFDocument, nameA: String, nameB: String) -> (PDFDocument, Int)? {
        let out = PDFDocument()
        var differing = 0
        let n = max(a.pageCount, b.pageCount)
        let gap = 26, head = 44
        for i in 0..<n {
            let pa = a.page(at: i), pb = b.page(at: i)
            func size(_ p: PDFPage?) -> CGSize {
                guard let p else { return .zero }
                let r = p.bounds(for: .cropBox)
                return p.rotation % 180 != 0 ? CGSize(width: r.height, height: r.width) : r.size
            }
            let sa = size(pa), sb = size(pb)
            let w = max(1, Int(max(sa.width, sb.width) * scale)), h = max(1, Int(max(sa.height, sb.height) * scale))
            if w * h > 12_000_000 { return nil }
            let ga = gray(pa, w, h), gb = gray(pb, w, h)
            let bw = (w + block - 1) / block, bh = (h + block - 1) / block
            var diff = [Bool](repeating: pa == nil || pb == nil, count: bw * bh)
            if pa != nil && pb != nil {
                for y in 0..<h { for x in 0..<w where abs(Int(ga[y * w + x]) - Int(gb[y * w + x])) > 56 { diff[(y / block) * bw + x / block] = true } }
            }
            let flagged = diff.contains(true)
            if flagged { differing += 1 }
            let W = w * 2 + gap * 3, H = h + head + gap
            var rgb = [UInt8](repeating: 255, count: W * H * 4)
            for side in 0..<2 {
                let g = side == 0 ? ga : gb, missing = side == 0 ? pa == nil : pb == nil
                let ox = gap + side * (w + gap), oy = head
                for y in 0..<h { for x in 0..<w {
                    let v = g[y * w + x], o = ((oy + y) * W + ox + x) * 4
                    if x == 0 || y == 0 || x == w - 1 || y == h - 1 { rgb[o] = 150; rgb[o + 1] = 150; rgb[o + 2] = 150 }
                    else if missing { rgb[o] = 232; rgb[o + 1] = 232; rgb[o + 2] = 232 }
                    else if diff[(y / block) * bw + x / block] { rgb[o] = UInt8(255 - (255 - Int(v)) / 2); rgb[o + 1] = UInt8(Int(v) * 6 / 10); rgb[o + 2] = UInt8(Int(v) * 6 / 10) }
                    else { rgb[o] = v; rgb[o + 1] = v; rgb[o + 2] = v }
                } }
            }
            var image: CGImage?
            rgb.withUnsafeMutableBytes { raw in
                guard let ctx = CGContext(data: raw.baseAddress, width: W, height: H, bitsPerComponent: 8, bytesPerRow: W * 4,
                                          space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue) else { return }
                // File name and page number above each side.
                NSGraphicsContext.saveGraphicsState()
                NSGraphicsContext.current = NSGraphicsContext(cgContext: ctx, flipped: false)
                let attrs: [NSAttributedString.Key: Any] = [.font: NSFont.boldSystemFont(ofSize: 15), .foregroundColor: flagged ? NSColor(red: 0.75, green: 0.12, blue: 0.12, alpha: 1) : NSColor.darkGray]
                for side in 0..<2 {
                    let missing = side == 0 ? pa == nil : pb == nil
                    let label = (side == 0 ? nameA : nameB) + "   " + (missing ? L("(no such page)", "(ไม่มีหน้านี้)") : L("Page \(i + 1)", "หน้า \(i + 1)"))
                    (label as NSString).draw(at: NSPoint(x: gap + side * (w + gap), y: H - head + 12), withAttributes: attrs)
                }
                NSGraphicsContext.restoreGraphicsState()
                image = ctx.makeImage()
            }
            guard let cg = image, let page = PDFPage(image: NSImage(cgImage: cg, size: NSSize(width: CGFloat(W) / scale, height: CGFloat(H) / scale))) else { return nil }
            out.insert(page, at: out.pageCount)
        }
        return (out, differing)
    }
}

extension ViewerWindowController {
    /// Compares the open document with another file and opens the result as a new untitled document.
    func compare(with url: URL, quiet: Bool = false) {
        guard let mine = pdfView.document, let other = PDFDocument(url: url) else { return }
        if other.isLocked {
            guard !quiet, let pw = promptText(L("This file is protected", "ไฟล์นี้มีรหัสผ่าน"), L("Enter the password to open \(url.lastPathComponent).", "กรอกรหัสผ่านเพื่อเปิด \(url.lastPathComponent)"), secure: true), other.unlock(withPassword: pw) else { return }
        }
        let nameA: String = (document?.displayName).flatMap { $0 } ?? "A", nameB = url.lastPathComponent
        guard let (result, differing) = Comparer.compare(mine, other, nameA: nameA, nameB: nameB) else {
            if !quiet { showInfo(L("Comparison failed", "เปรียบเทียบไม่สำเร็จ"), L("The pages are too large to compare.", "หน้าเอกสารใหญ่เกินกว่าจะเปรียบเทียบได้")) }
            return
        }
        let nd = PDFDoc()
        nd.pdf = result
        nd.displayName = L("Compare", "เปรียบเทียบ") + " " + baseName + " - " + (nameB as NSString).deletingPathExtension
        NSDocumentController.shared.addDocument(nd)
        nd.makeWindowControllers()
        nd.showWindows()
        nd.updateChangeCount(.changeDone)
        if quiet { return }
        let total = max(mine.pageCount, other.pageCount)
        showInfo(differing > 0 ? L("Differences found on \(differing) of \(total) pages", "พบความแตกต่าง \(differing) หน้า จากทั้งหมด \(total) หน้า")
                               : L("No differences found", "ไม่พบความแตกต่าง"),
                 differing > 0 ? L("Differences are shaded red. Left is the open document, right is the chosen file.", "ส่วนที่ต่างกันถูกระบายสีแดง ซ้ายคือเอกสารที่เปิดอยู่ ขวาคือไฟล์ที่เลือก")
                               : L("Both files look the same on every page.", "ทั้งสองไฟล์แสดงผลเหมือนกันทุกหน้า"))
    }
    @objc func compareFiles(_ sender: Any?) {
        let p = NSOpenPanel()
        p.allowedContentTypes = [.pdf]
        p.message = L("Choose the PDF to compare with this document", "เลือกไฟล์ PDF ที่จะเปรียบเทียบกับเอกสารนี้")
        guard p.runModal() == .OK, let url = p.url else { return }
        compare(with: url)
    }

    // MARK: crop

    /// Cuts the given margins (in points, as seen on screen) off the pages. Undo restores the previous page boxes.
    func crop(top: CGFloat, bottom: CGFloat, left: CGFloat, right: CGFloat, allPages: Bool) {
        guard let doc = pdfView.document else { return }
        let pages: [PDFPage] = allPages ? (0..<doc.pageCount).compactMap { doc.page(at: $0) } : [pdfView.currentPage].compactMap { $0 }
        var old: [(PDFPage, NSRect)] = []
        for page in pages {
            let b = page.bounds(for: .cropBox)
            // Margins are given as seen on screen; map them to the sides of the unrotated page.
            var (l, t, r, bo) = (left, top, right, bottom)
            switch ((page.rotation % 360) + 360) % 360 {
            case 90: (l, t, r, bo) = (top, right, bottom, left)
            case 180: (l, t, r, bo) = (right, bottom, left, top)
            case 270: (l, t, r, bo) = (bottom, left, top, right)
            default: break
            }
            let nb = NSRect(x: b.minX + l, y: b.minY + bo, width: b.width - l - r, height: b.height - t - bo)
            guard nb.width >= 36, nb.height >= 36 else { continue }   // never crop a page down to less than half an inch
            old.append((page, b))
            page.setBounds(nb, for: .cropBox)
        }
        guard !old.isEmpty else { return }
        document?.undoManager?.registerUndo(withTarget: self) { me in me.restoreCrop(old) }
        document?.undoManager?.setActionName(L("Crop Pages", "ครอบตัดหน้า"))
        refreshAfterPageChange()
    }
    private func restoreCrop(_ boxes: [(PDFPage, NSRect)]) {
        let now = boxes.map { ($0.0, $0.0.bounds(for: .cropBox)) }
        for (page, b) in boxes { page.setBounds(b, for: .cropBox) }
        document?.undoManager?.registerUndo(withTarget: self) { me in me.restoreCrop(now) }
        refreshAfterPageChange()
    }
    @objc func cropPages(_ sender: Any?) {
        let a = NSAlert()
        a.messageText = L("Crop Pages", "ครอบตัดหน้า")
        a.informativeText = L("Amount to remove from each edge, in millimetres.", "ระยะที่จะตัดออกจากขอบแต่ละด้าน หน่วยเป็นมิลลิเมตร")
        let names = [L("Top", "ด้านบน"), L("Bottom", "ด้านล่าง"), L("Left", "ด้านซ้าย"), L("Right", "ด้านขวา")]
        let box = NSView(frame: NSRect(x: 0, y: 0, width: 300, height: 150))
        var fields: [NSTextField] = []
        for (i, n) in names.enumerated() {
            let y = CGFloat(150 - 28 * (i + 1))
            let label = NSTextField(labelWithString: n); label.frame = NSRect(x: 0, y: y, width: 120, height: 20)
            let f = NSTextField(frame: NSRect(x: 130, y: y - 2, width: 80, height: 24)); f.stringValue = "0"
            box.addSubview(label); box.addSubview(f); fields.append(f)
        }
        let all = NSButton(checkboxWithTitle: L("Apply to all pages", "ใช้กับทุกหน้า"), target: nil, action: nil)
        all.frame = NSRect(x: 0, y: 4, width: 300, height: 22)
        box.addSubview(all)
        a.accessoryView = box
        a.addButton(withTitle: L("Crop", "ครอบตัด"))
        a.addButton(withTitle: L("Cancel", "ยกเลิก"))
        guard runAlert(a) == .alertFirstButtonReturn else { return }
        let mm = fields.map { max(0, CGFloat(Double($0.stringValue.replacingOccurrences(of: ",", with: ".")) ?? 0)) * 72 / 25.4 }
        crop(top: mm[0], bottom: mm[1], left: mm[2], right: mm[3], allPages: all.state == .on)
    }
}
