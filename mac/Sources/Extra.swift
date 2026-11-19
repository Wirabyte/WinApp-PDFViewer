// Organize Pages grid, reduce file size, digital signature check, document properties, preferences,
// conversion of presentations and spreadsheets, and the simulated mouse used by the test switches.
import Cocoa
import PDFKit
import Quartz
import Security
import UniformTypeIdentifiers

/// Settings kept between runs.
enum Prefs {
    private static var d: UserDefaults { .standard }
    static var language: String { d.string(forKey: "language") ?? "system" }          // system, en, th
    static var author: String { let s = d.string(forKey: "author") ?? ""; return s.isEmpty ? NSFullUserName() : s }
    static var zoom: Int { d.integer(forKey: "zoom") }                                // 0 fit width, 1 fit page, 2 actual size
    static var layout: Int { d.integer(forKey: "layout") }                            // 0 single, 1 two pages, 2 book
    static var continuous: Bool { d.object(forKey: "continuous") as? Bool ?? true }
    static var showPane: Bool { d.object(forKey: "showPane") as? Bool ?? true }
    static var inkWidth: CGFloat { let v = d.double(forKey: "inkWidth"); return v > 0 ? CGFloat(v) : 2.0 }
    static func color(_ key: String, _ fallback: NSColor) -> NSColor {
        guard let a = d.array(forKey: key) as? [Double], a.count == 3 else { return fallback }
        return NSColor(srgbRed: CGFloat(a[0]), green: CGFloat(a[1]), blue: CGFloat(a[2]), alpha: 1)
    }
    static func setColor(_ key: String, _ c: NSColor) {
        guard let s = c.usingColorSpace(.sRGB) else { return }
        d.set([Double(s.redComponent), Double(s.greenComponent), Double(s.blueComponent)], forKey: key)
    }
    static var highlight: NSColor { color("highlightColor", .systemYellow) }
    static var ink: NSColor { color("inkColor", rgb(26, 26, 26)) }
}

extension ViewerWindowController {
    // MARK: Organize Pages grid

    func setupGrid() {
        grid.thumbnailSize = NSSize(width: 150, height: 200)
        grid.backgroundColor = .clear
        grid.allowsDragging = true
        grid.allowsMultipleSelection = true

        grid.isHidden = true
        NotificationCenter.default.addObserver(forName: .PDFThumbnailViewDocumentEdited, object: grid, queue: .main) { [weak self] _ in
            DispatchQueue.main.async { self?.pagesWereDragged(); self?.updatePageDisplay() }
        }
    }
    @objc func toggleGrid(_ sender: Any?) {
        guard hasDoc || gridMode else { return }
        gridMode.toggle()
        if gridMode { armedTool = 0; selectObject(nil) }
        refreshChrome()                              // gives the grid its size first, so it lays out in columns
        grid.pdfView = gridMode ? pdfView : nil
    }
    func gridRefresh() { if gridMode { grid.pdfView = nil; grid.pdfView = pdfView } }
    /// Pages picked in the grid, or the current page when nothing is picked.
    private var gridPages: [PDFPage] {
        let sel = grid.selectedPages ?? []
        return sel.isEmpty ? [pdfView.currentPage].compactMap { $0 } : sel
    }
    func rotatePages(_ pages: [PDFPage], by degrees: Int) {
        guard !pages.isEmpty else { return }
        for p in pages { p.rotation = ((p.rotation + degrees) % 360 + 360) % 360 }
        undo?.registerUndo(withTarget: self) { me in me.rotatePages(pages, by: -degrees) }
        undo?.setActionName(L("Rotate Pages", "หมุนหน้า"))
        refreshAfterPageChange()
    }
    func gridRotate(_ degrees: Int) { rotatePages(gridPages, by: degrees) }
    func gridDelete() {
        guard let doc else { return }
        let idx = gridPages.map { doc.index(for: $0) }.filter { $0 >= 0 && $0 < doc.pageCount }.sorted(by: >)
        guard !idx.isEmpty, idx.count < doc.pageCount else { showInfo(L("Cannot delete", "ลบไม่ได้"), L("A document needs at least one page.", "เอกสารต้องมีอย่างน้อย 1 หน้า")); return }
        dropPages(idx, name: L("Delete Pages", "ลบหน้า"))
    }
    func gridExtract() {
        guard let doc else { return }
        let picked = gridPages.map { doc.index(for: $0) }.filter { $0 >= 0 && $0 < doc.pageCount }.sorted()
        if let raw = subset(picked), let made = PDFDocument(data: raw) { Self.openNew(made, name: baseName + " " + L("pages", "บางหน้า")); return }
        let pages = gridPages.sorted { doc.index(for: $0) < doc.index(for: $1) }.compactMap { $0.copy() as? PDFPage }
        guard !pages.isEmpty else { return }
        let d = PDFDocument()
        for (i, p) in pages.enumerated() { d.insert(p, at: i) }
        Self.openNew(d, name: baseName + " " + L("pages", "บางหน้า"))
    }
    func gridButtons() -> [(String, String, () -> Void)] {
        [("arrow.counterclockwise", L("Rotate left", "หมุนซ้าย"), { [unowned self] in gridRotate(-90) }),
         ("arrow.clockwise", L("Rotate right", "หมุนขวา"), { [unowned self] in gridRotate(90) }),
         ("trash", L("Delete", "ลบ"), { [unowned self] in gridDelete() }),
         ("doc.badge.arrow.up", L("Extract", "แยกเป็นไฟล์ใหม่"), { [unowned self] in gridExtract() }),
         ("doc.badge.plus", L("Insert files", "แทรกไฟล์"), { [unowned self] in if let p = gridPages.last { pdfView.go(to: p) }; insertFiles(nil) }),
         ("checkmark", L("Done", "เสร็จสิ้น"), { [unowned self] in toggleGrid(nil) })]
    }

    // MARK: reduce file size

    /// The document written through a Quartz filter that re-compresses and shrinks its pictures.
    static func reduced(_ doc: PDFDocument, quality: Double, maxPixels: Int) -> Data? {
        let plist: [String: Any] = [
            "Domains": ["Applications": true, "Printing": true], "FilterType": 1, "Name": "W-PDFViewer Reduce",
            "FilterData": ["ColorSettings": ["ImageSettings": ["Compression Quality": quality, "ImageCompression": "ImageJPEGCompress",
                                                                "ImageScaleSettings": ["ImageScaleFactor": 1.0, "ImageSizeMax": maxPixels, "ImageSizeMin": 128]]]]]
        let tmp = FileManager.default.temporaryDirectory
        let f = tmp.appendingPathComponent(UUID().uuidString + ".qfilter"), out = tmp.appendingPathComponent(UUID().uuidString + ".pdf")
        defer { try? FileManager.default.removeItem(at: f); try? FileManager.default.removeItem(at: out) }
        guard (plist as NSDictionary).write(to: f, atomically: true), let filter = QuartzFilter(url: f) else { return nil }
        guard doc.write(to: out, withOptions: [PDFDocumentWriteOption(rawValue: "QuartzFilter"): filter]) else { return nil }
        return try? Data(contentsOf: out)
    }
    /// Returns (size before, size after), or nil when nothing smaller could be made.
    @discardableResult func reduceNow(level: Int) -> (Int, Int)? {
        guard let doc else { return nil }
        let carried = detachPictures()
        let bytes = cleanData()
        restorePictures(carried)
        guard let plain = bytes else { return nil }
        // "Before" is the size of the file on disk when there is one: that is the number the user knows.
        let onDisk = tab?.doc.fileURL.flatMap { (try? FileManager.default.attributesOfItem(atPath: $0.path))?[.size] as? Int }
        let before = onDisk ?? plain.count
        let (q, px) = [(0.6, 2600), (0.4, 1800), (0.25, 1200)][max(0, min(2, level))]
        guard let data = Shrinker.shrink(plain, quality: q, maxPixels: px), data.count < before, let nd = PDFDocument(data: data), nd.pageCount == doc.pageCount else { return nil }
        attachPictures(carried, to: nd)
        replaceDocument(nd, name: L("Reduce File Size", "ลดขนาดไฟล์"))
        return (before, data.count)
    }
    /// Swaps the whole PDF of the current tab. Undo brings the previous one back.
    func replaceDocument(_ nd: PDFDocument, name: String, goTo: Int? = nil, undoTo: PDFDocument? = nil) {
        guard let t = tab, let current = t.doc.pdf else { return }
        let old = undoTo ?? current, page = goTo ?? pageIndex
        selectObject(nil)
        t.doc.pdf = nd
        pdfView.document = nd
        t.outlineLoaded = false
        undo?.registerUndo(withTarget: self) { me in me.replaceDocument(old, name: name) }
        undo?.setActionName(name)
        t.doc.updateChangeCount(.changeDone)
        refreshAfterPageChange()
        if let p = nd.page(at: min(page, nd.pageCount - 1)) { pdfView.go(to: p) }
    }
    @objc func reduceFileSize(_ sender: Any?) {
        let a = NSAlert()
        a.messageText = L("Reduce File Size", "ลดขนาดไฟล์")
        a.informativeText = L("Pictures in the document are compressed again. Text stays sharp and searchable.", "รูปภาพในเอกสารจะถูกบีบอัดใหม่ ข้อความยังคมชัดและค้นหาได้เหมือนเดิม")
        let pop = NSPopUpButton(frame: NSRect(x: 0, y: 0, width: 320, height: 26))
        pop.addItems(withTitles: [L("High quality (larger file)", "คุณภาพสูง (ไฟล์ใหญ่กว่า)"), L("Balanced", "สมดุล"), L("Smallest file", "ไฟล์เล็กที่สุด")])
        pop.selectItem(at: 1)
        a.accessoryView = pop
        a.addButton(withTitle: L("Reduce", "ลดขนาด"))
        a.addButton(withTitle: L("Cancel", "ยกเลิก"))
        guard runAlert(a) == .alertFirstButtonReturn else { return }
        if let (b, n) = reduceNow(level: pop.indexOfSelectedItem) {
            showInfo(L("Reduced from \(sizeText(b)) to \(sizeText(n))", "ลดจาก \(sizeText(b)) เหลือ \(sizeText(n))"), L("Save the file to keep the smaller version. Undo brings the original back.", "บันทึกไฟล์เพื่อเก็บฉบับที่เล็กลง กดเลิกทำเพื่อกลับเป็นฉบับเดิม"))
        } else {
            showInfo(L("This file cannot be made smaller", "ไฟล์นี้ลดขนาดเพิ่มไม่ได้"), L("Its pictures are already compressed.", "รูปภาพในไฟล์ถูกบีบอัดอยู่แล้ว"))
        }
    }

    // MARK: digital signatures

    struct SigInfo { var signer = ""; var intact = false; var trusted = false; var wholeFile = false; var error = "" }
    /// Finds the signatures in a PDF file and checks each one against the bytes it covers.
    static func signatures(in data: Data) -> [SigInfo] {
        var out: [SigInfo] = []
        guard let text = String(data: data, encoding: .isoLatin1),
              let re = try? NSRegularExpression(pattern: "/ByteRange\\s*\\[\\s*(\\d+)\\s+(\\d+)\\s+(\\d+)\\s+(\\d+)\\s*\\]") else { return out }
        let ns = text as NSString
        for m in re.matches(in: text, range: NSRange(location: 0, length: ns.length)) {
            let v = (1...4).map { Int(ns.substring(with: m.range(at: $0))) ?? -1 }
            guard v[0] >= 0, v[1] > 0, v[2] > v[0] + v[1], v[3] >= 0, v[2] + v[3] <= data.count else { continue }
            var info = SigInfo()
            info.wholeFile = v[0] == 0 && v[2] + v[3] == data.count
            // The signature itself sits between the two ranges as <hex>.
            let hex = ns.substring(with: NSRange(location: v[0] + v[1], length: v[2] - v[0] - v[1])).filter { $0.isHexDigit }
            var sig = [UInt8](); sig.reserveCapacity(hex.count / 2)
            var it = hex.makeIterator()
            while let a = it.next(), let b = it.next() { sig.append(UInt8(String([a, b]), radix: 16) ?? 0) }
            // Cut the zero padding: the real length is in the DER header.
            if sig.count > 4, sig[0] == 0x30 {
                var len = 0, head = 2
                if sig[1] < 0x80 { len = Int(sig[1]) } else { let n = Int(sig[1] & 0x7f); head = 2 + n; for k in 0..<n where 2 + k < sig.count { len = len << 8 | Int(sig[2 + k]) } }
                if head + len <= sig.count { sig = Array(sig.prefix(head + len)) }
            }
            var signed = data.subdata(in: v[0]..<(v[0] + v[1]))
            signed.append(data.subdata(in: v[2]..<(v[2] + v[3])))
            var dec: CMSDecoder?
            guard CMSDecoderCreate(&dec) == errSecSuccess, let dec else { continue }
            guard CMSDecoderUpdateMessage(dec, sig, sig.count) == errSecSuccess, CMSDecoderSetDetachedContent(dec, signed as CFData) == errSecSuccess, CMSDecoderFinalizeMessage(dec) == errSecSuccess else {
                info.error = L("The signature data could not be read.", "อ่านข้อมูลลายเซ็นไม่ได้"); out.append(info); continue
            }
            var status = CMSSignerStatus.unsigned, trust: SecTrust?, verify: OSStatus = 0
            CMSDecoderCopySignerStatus(dec, 0, SecPolicyCreateBasicX509(), false, &status, &trust, &verify)
            info.intact = status == .valid || status == .invalidCert   // invalidCert: the bytes match, only the certificate is not trusted
            if let trust { info.trusted = SecTrustEvaluateWithError(trust, nil) }
            var cert: SecCertificate?
            if CMSDecoderCopySignerCert(dec, 0, &cert) == errSecSuccess, let cert { info.signer = (SecCertificateCopySubjectSummary(cert) as String?) ?? "" }
            out.append(info)
        }
        return out
    }
    func signatureReport() -> String {
        guard let url = tab?.doc.fileURL, let data = try? Data(contentsOf: url) else { return L("Save the document first.", "โปรดบันทึกเอกสารก่อน") }
        let list = Self.signatures(in: data)
        if list.isEmpty { return L("This document has no digital signature.", "เอกสารนี้ไม่มีลายเซ็นดิจิทัล") }
        return list.enumerated().map { i, s in
            var lines = [L("Signature \(i + 1)", "ลายเซ็นที่ \(i + 1)") + (s.signer.isEmpty ? "" : ": " + s.signer)]
            if !s.error.isEmpty { lines.append(s.error) } else {
                lines.append(s.intact ? L("The signed content has not been changed.", "เนื้อหาที่เซ็นไว้ไม่ถูกแก้ไข") : L("The signed content was CHANGED after signing, or the signature is invalid.", "เนื้อหาถูกแก้ไขหลังจากเซ็น หรือลายเซ็นไม่ถูกต้อง"))
                lines.append(s.trusted ? L("The certificate is trusted by this Mac.", "ใบรับรองเป็นที่เชื่อถือของเครื่องนี้") : L("The certificate is not trusted by this Mac (for example self-signed).", "ใบรับรองไม่เป็นที่เชื่อถือของเครื่องนี้ (เช่น ออกเอง)"))
                lines.append(s.wholeFile ? L("It covers the whole file.", "ครอบคลุมทั้งไฟล์") : L("Content was added after this signature.", "มีเนื้อหาถูกเพิ่มหลังลายเซ็นนี้"))
            }
            return lines.joined(separator: "\n")
        }.joined(separator: "\n\n")
    }
    @objc func showSignatures(_ sender: Any?) { showInfo(L("Digital Signatures", "ลายเซ็นดิจิทัล"), signatureReport()) }

    // MARK: properties

    func propertiesText() -> String {
        guard let doc, let t = tab else { return "" }
        let at = doc.documentAttributes ?? [:]
        func s(_ k: PDFDocumentAttribute) -> String { (at[k] as? String) ?? "" }
        let f = DateFormatter(); f.dateStyle = .medium; f.timeStyle = .short
        func d(_ k: PDFDocumentAttribute) -> String { (at[k] as? Date).map { f.string(from: $0) } ?? "" }
        var rows: [(String, String)] = [(L("File", "ไฟล์"), t.doc.fileURL?.path ?? L("(not saved yet)", "(ยังไม่ได้บันทึก)"))]
        if let url = t.doc.fileURL, let size = (try? FileManager.default.attributesOfItem(atPath: url.path))?[.size] as? Int { rows.append((L("Size", "ขนาด"), sizeText(size))) }
        rows.append((L("Pages", "จำนวนหน้า"), "\(doc.pageCount)"))
        if let p = pdfView.currentPage {
            let b = p.bounds(for: .cropBox)
            rows.append((L("Page size", "ขนาดหน้า"), String(format: "%.0f x %.0f mm", b.width * 25.4 / 72, b.height * 25.4 / 72)))
        }
        rows.append((L("PDF version", "รุ่น PDF"), "\(doc.majorVersion).\(doc.minorVersion)"))
        rows.append((L("Password", "รหัสผ่าน"), (t.doc.savePassword ?? "").isEmpty ? L("None", "ไม่มี") : L("Protected", "มีรหัสผ่าน")))
        for (name, v) in [(L("Title", "ชื่อเรื่อง"), s(.titleAttribute)), (L("Author", "ผู้เขียน"), s(.authorAttribute)), (L("Subject", "หัวเรื่อง"), s(.subjectAttribute)),
                          (L("Created with", "สร้างด้วย"), s(.creatorAttribute)), (L("PDF producer", "ตัวสร้าง PDF"), s(.producerAttribute)),
                          (L("Created", "สร้างเมื่อ"), d(.creationDateAttribute)), (L("Modified", "แก้ไขเมื่อ"), d(.modificationDateAttribute))] where !v.isEmpty { rows.append((name, v)) }
        return rows.map { $0.0 + ":  " + $0.1 }.joined(separator: "\n")
    }
    @objc func showProperties(_ sender: Any?) { if hasDoc { showInfo(L("Document Properties", "คุณสมบัติเอกสาร"), propertiesText()) } }

    // MARK: preferences

    @objc func showPreferences(_ sender: Any?) { _ = PrefsWindow().run() }

    // MARK: presentations and spreadsheets

    /// Runs an AppleScript and returns the error text, nil when it went through.
    static func runScript(_ src: String) -> String? {
        var err: NSDictionary?
        NSAppleScript(source: src)?.executeAndReturnError(&err)
        return err.map { "\($0[NSAppleScript.errorMessage] ?? "error") (\($0[NSAppleScript.errorNumber] ?? 0))" }
    }
    /// Test aid: notes every window an Office app puts on screen (owner, size, time), so a run without a person can tell
    /// whether a permission dialog came up. Window titles of other apps are not readable, sizes are.
    static func watchWindows(to path: String) {
        DispatchQueue.global().async {
            var seen = Set<String>(), lines = ["start"]
            let t0 = Date()
            while true {
                for w in (CGWindowListCopyWindowInfo([.optionOnScreenOnly], kCGNullWindowID) as? [[String: Any]]) ?? [] {
                    guard let o = w[kCGWindowOwnerName as String] as? String, o.contains("Microsoft"), let b = w[kCGWindowBounds as String] as? [String: Any] else { continue }
                    let key = "\(o) \(b["Width"] ?? 0)x\(b["Height"] ?? 0) layer \(w[kCGWindowLayer as String] ?? 0) \(w[kCGWindowName as String] ?? "")"
                    if seen.insert(key).inserted { lines.append(String(format: "%.1f ", Date().timeIntervalSince(t0)) + key) }
                }
                try? lines.joined(separator: "\n").write(toFile: path, atomically: true, encoding: .utf8)
                Thread.sleep(forTimeInterval: 0.25)
            }
        }
    }
    static var lastConvertError = ""
    static func isRunning(_ id: String) -> Bool { !NSRunningApplication.runningApplications(withBundleIdentifier: id).isEmpty }

    /// Word, Excel and PowerPoint make the PDF themselves when Microsoft Office is installed: the result looks exactly like the document.
    /// The Office apps are sandboxed and ask the user before touching a file they were not handed by the user. Their sandbox makes one
    /// exception: files whose name starts with "~$" (their own lock files) may be read and written anywhere. The copy and the PDF use
    /// such names, so the conversion runs without a "Grant File Access" question. (Office's shared folder is closed to other apps.)
    static func convertWithOffice(_ url: URL) -> PDFDocument? {
        let ext = url.pathExtension.lowercased()
        let id: String, body: String
        let fm = FileManager.default
        // Excel is the exception to the above: it asks "replace?" for a prepared file and wants the folder granted when it saves.
        // Its files therefore live in one fixed folder of this app, which the user grants once ("Grant File Access"); Excel remembers it.
        let excel = ["xlsx", "xls", "csv"].contains(ext)
        let support = (fm.urls(for: .applicationSupportDirectory, in: .userDomainMask).first ?? fm.temporaryDirectory).appendingPathComponent("W-PDFViewer/Office")
        let box = excel ? support : fm.temporaryDirectory.appendingPathComponent("wpdf-office"), key = "~$" + UUID().uuidString.prefix(8)
        let src = box.appendingPathComponent(key + "." + ext), out = box.appendingPathComponent(key + ".pdf")
        let q = { (u: URL) in "\"" + u.path.replacingOccurrences(of: "\\", with: "\\\\").replacingOccurrences(of: "\"", with: "\\\"") + "\"" }
        if ["docx", "doc", "rtf", "odt"].contains(ext) {
            id = "com.microsoft.Word"
            body = "open POSIX file \(q(src))\nsave as active document file name \(q(out)) file format format PDF\ntry\nclose active document saving no\nend try"
        } else if excel {
            id = "com.microsoft.Excel"
            body = "open POSIX file \(q(src))\nsave workbook as active workbook filename \(q(out)) file format PDF file format\ntry\nclose active workbook saving no\nend try"
        } else if ["pptx", "ppt"].contains(ext) {
            id = "com.microsoft.Powerpoint"
            body = "open POSIX file \(q(src))\ndelay 1\nsave active presentation in (POSIX file \(q(out))) as save as PDF\ntry\nclose active presentation saving no\nend try"
        } else { return nil }
        guard NSWorkspace.shared.urlForApplication(withBundleIdentifier: id) != nil else { return nil }
        do { try fm.createDirectory(at: box, withIntermediateDirectories: true); try fm.copyItem(at: url, to: src); if !excel { try Data().write(to: out) } } catch { lastConvertError = "copy: \(error.localizedDescription)"; return nil }
        let ours = !isRunning(id)
        defer { try? fm.removeItem(at: src); try? fm.removeItem(at: out); if ours { _ = runScript("tell application id \"\(id)\" to quit saving no") } }
        if let e = runScript("with timeout of 120 seconds\ntell application id \"\(id)\"\n\(body)\nend tell\nend timeout") { lastConvertError = "\(id): \(e)"; return nil }
        // PowerPoint returns before the file is complete.
        for _ in 0..<40 where ((try? fm.attributesOfItem(atPath: out.path))?[.size] as? Int ?? 0) == 0 { Thread.sleep(forTimeInterval: 0.25) }
        guard let data = try? Data(contentsOf: out), !data.isEmpty else { lastConvertError = "\(id): no file"; return nil }
        return PDFDocument(data: data)
    }

    /// Any office file to PDF: Microsoft Office when it is there, otherwise Keynote and Numbers, otherwise the system's text engine.
    static func convertOffice(_ url: URL) -> PDFDocument? {
        lastConvertError = ""
        if let d = convertWithOffice(url), d.pageCount > 0 { return d }
        let viaApp = ["pptx", "ppt", "key", "xlsx", "xls", "numbers"].contains(url.pathExtension.lowercased())
        return viaApp ? convertWithApp(url) : officeToPDF(url)
    }

    /// PowerPoint, Keynote, Excel and Numbers files are converted by Keynote or Numbers, which come with macOS.
    static func convertWithApp(_ url: URL) -> PDFDocument? {
        let ext = url.pathExtension.lowercased()
        let name = ["pptx", "ppt", "key"].contains(ext) ? "Keynote" : (["xlsx", "xls", "numbers", "csv"].contains(ext) ? "Numbers" : "Pages")
        // The apps are addressed by bundle id: their names differ between versions ("Keynote", "Keynote Creator Studio").
        guard let id = ["com.apple.\(name)", "com.apple.iWork.\(name)"].first(where: { NSWorkspace.shared.urlForApplication(withBundleIdentifier: $0) != nil }) else { return nil }
        let app = "id \"\(id)\""
        let out = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString + ".pdf")
        let esc = { (s: String) in s.replacingOccurrences(of: "\\", with: "\\\\").replacingOccurrences(of: "\"", with: "\\\"") }
        let src = """
        tell application \(app)
            set d to open POSIX file "\(esc(url.path))"
            export d to POSIX file "\(esc(out.path))" as PDF
            close d saving no
        end tell
        """
        // An app this conversion started is closed again afterwards (Keynote would otherwise leave its Warnings window on screen).
        let ours = !isRunning(id)
        var err: NSDictionary?
        NSAppleScript(source: src)?.executeAndReturnError(&err)
        defer { try? FileManager.default.removeItem(at: out); if ours { _ = runScript("tell application \(app) to quit saving no") } }
        guard err == nil, let data = try? Data(contentsOf: out) else { return nil }
        return PDFDocument(data: data)
    }

    // MARK: simulated mouse (test switches)

    /// Real mouse events put into the application's queue, so they travel the whole way a hardware click does:
    /// event monitors, the window, the view under the pointer, tracking loops. Coordinates are fractions of the window.
    func postMouse(_ x1: CGFloat, _ y1: CGFloat, _ x2: CGFloat, _ y2: CGFloat) {
        guard let w = window else { return }
        let b = chrome.bounds
        func point(_ fx: CGFloat, _ fy: CGFloat) -> NSPoint { chrome.convert(NSPoint(x: b.width * fx, y: b.height * fy), to: nil) }
        var t = ProcessInfo.processInfo.systemUptime
        func post(_ type: NSEvent.EventType, _ p: NSPoint) {
            t += 0.01
            if let e = NSEvent.mouseEvent(with: type, location: p, modifierFlags: [], timestamp: t, windowNumber: w.windowNumber, context: nil, eventNumber: 0, clickCount: 1, pressure: type == .leftMouseUp ? 0 : 1) { NSApp.postEvent(e, atStart: false) }
        }
        let a = point(x1, y1), c = point(x2, y2)
        post(.leftMouseDown, a)
        if a != c { for k in 1...12 { let f = CGFloat(k) / 12; post(.leftMouseDragged, NSPoint(x: a.x + (c.x - a.x) * f, y: a.y + (c.y - a.y) * f)) } }
        post(.leftMouseUp, c)
    }

    /// Presses at (x1, y1), drags to (x2, y2) and releases, through the same code as a real mouse.
    /// Coordinates are fractions of the page area: 0,0 is its top left and 1,1 its bottom right.
    func simulateDrag(_ x1: CGFloat, _ y1: CGFloat, _ x2: CGFloat, _ y2: CGFloat, clicks: Int = 1) {
        guard let w = window else { return }
        let r = chrome.rcView
        func point(_ fx: CGFloat, _ fy: CGFloat) -> NSPoint { chrome.convert(NSPoint(x: r.minX + r.width * fx, y: r.minY + r.height * fy), to: nil) }
        func send(_ type: NSEvent.EventType, _ p: NSPoint) {
            if let e = NSEvent.mouseEvent(with: type, location: p, modifierFlags: [], timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: w.windowNumber, context: nil, eventNumber: 0, clickCount: clicks, pressure: 1) { _ = handleTool(e) }
        }
        let a = point(x1, y1), b = point(x2, y2)
        send(.leftMouseDown, a)
        if a != b { for k in 1...10 { let t = CGFloat(k) / 10; send(.leftMouseDragged, NSPoint(x: a.x + (b.x - a.x) * t, y: a.y + (b.y - a.y) * t)) } }
        send(.leftMouseUp, b)
    }
}
