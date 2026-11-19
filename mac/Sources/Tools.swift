// Tools of the document window: annotations, page operations, combine and split, and password protection.
import Cocoa
import PDFKit
import UniformTypeIdentifiers

/// Asks for one line of text in a small dialog. Returns nil when cancelled.
func promptText(_ title: String, _ info: String, value: String = "", secure: Bool = false, ok: String? = nil) -> String? {
    let a = NSAlert()
    a.messageText = title
    a.informativeText = info
    a.addButton(withTitle: ok ?? L("OK", "ตกลง"))
    a.addButton(withTitle: L("Cancel", "ยกเลิก"))
    let f: NSTextField = secure ? NSSecureTextField(frame: NSRect(x: 0, y: 0, width: 300, height: 24)) : NSTextField(frame: NSRect(x: 0, y: 0, width: 300, height: 24))
    f.stringValue = value.isEmpty && PDFDoc.testMode && !secure ? "Test" : value   // tests get a default answer
    a.accessoryView = f
    a.window.initialFirstResponder = f
    return runAlert(a) == .alertFirstButtonReturn ? f.stringValue : nil
}

func showInfo(_ title: String, _ info: String) {
    let a = NSAlert()
    a.messageText = title
    a.informativeText = info
    runAlert(a)
}

func sizeText(_ bytes: Int) -> String {
    ByteCountFormatter.string(fromByteCount: Int64(bytes), countStyle: .file)
}

/// Builds a bookmark tree from the document's own contents page when the file carries no outline.
/// Uses the links of the contents page, so every entry knows its exact target page.
enum ContentsOutline {
    static func title(from raw: String) -> String {
        var s = raw.replacingOccurrences(of: "\n", with: " ").replacingOccurrences(of: "\r", with: " ")
        for cut in ["...", ". . .", "…"] { if let r = s.range(of: cut) { s = String(s[..<r.lowerBound]) } }
        return s.trimmingCharacters(in: CharacterSet.whitespaces.union(CharacterSet(charactersIn: ".")))
    }
    /// "1.2 Title" is level 1, "1.2.3 Title" level 2, a title without a leading number level 0.
    static func level(of t: String) -> Int {
        var dots = 0, digit = false
        let chars = Array(t)
        for (i, c) in chars.enumerated() {
            if c.isNumber { digit = true } else if c == "." { if i + 1 < chars.count, chars[i + 1].isNumber { dots += 1 } } else { break }
        }
        return digit ? min(dots, 4) : 0
    }
    static func build(for doc: PDFDocument) -> PDFOutline? {
        struct Entry { let title: String; let dest: PDFDestination }
        var entries: [Entry] = []
        for i in 0..<min(doc.pageCount, 30) {
            guard let page = doc.page(at: i) else { continue }
            var rows: [(y: CGFloat, e: Entry)] = []
            for a in page.annotations where a.type == "Link" {
                guard let dest = a.destination ?? (a.action as? PDFActionGoTo)?.destination, dest.page != nil else { continue }
                let t = title(from: page.selection(for: a.bounds.insetBy(dx: -1, dy: -1))?.string ?? "")
                if t.count < 2 || t.allSatisfy({ $0.isNumber }) { continue }
                if rows.contains(where: { abs($0.y - a.bounds.midY) < 3 }) { continue }   // one line may carry several links
                rows.append((a.bounds.midY, Entry(title: t, dest: dest)))
            }
            if rows.count < 4 { continue }   // not a contents page
            entries += rows.sorted { $0.y > $1.y }.map { $0.e }
        }
        guard !entries.isEmpty else { return nil }
        let minLevel = entries.map { level(of: $0.title) }.min() ?? 0
        let root = PDFOutline()
        var last: [PDFOutline] = []   // most recent node of each level
        for e in entries {
            let lv = min(level(of: e.title) - minLevel, last.count)
            let node = PDFOutline()
            node.label = e.title
            node.destination = e.dest
            let parent = lv > 0 ? last[lv - 1] : root
            parent.insertChild(node, at: parent.numberOfChildren)
            last = Array(last.prefix(lv)) + [node]
        }
        return root
    }
}

extension ViewerWindowController {
    var doc: PDFDocument? { pdfView.document }
    var pageIndex: Int { pdfView.currentPage.flatMap { doc?.index(for: $0) } ?? 0 }
    var undo: UndoManager? { document?.undoManager }

    func refreshAfterPageChange() {
        pdfView.layoutDocumentView()
        sidebarRefresh()
        updatePageDisplay()
    }

    // MARK: annotations

    func add(_ a: PDFAnnotation, to page: PDFPage, name: String) {
        a.userName = Prefs.author
        a.modificationDate = Date()
        Self.hideOwn(a)
        page.addAnnotation(a)
        overlay.needsDisplay = true
        undo?.registerUndo(withTarget: self) { me in me.remove(a, from: page, name: name) }
        undo?.setActionName(name)
    }
    func remove(_ a: PDFAnnotation, from page: PDFPage, name: String) {
        page.removeAnnotation(a)
        overlay.needsDisplay = true
        undo?.registerUndo(withTarget: self) { me in
            page.addAnnotation(a)
            me.overlay.needsDisplay = true
            me.undo?.registerUndo(withTarget: me) { me2 in me2.remove(a, from: page, name: name) }
        }
        undo?.setActionName(name)
    }

    /// Highlight, underline or strike through the selected text: one annotation per line.
    func markup(_ type: PDFAnnotationSubtype, color: NSColor, name: String) {
        guard let sel = pdfView.currentSelection, !(sel.string ?? "").isEmpty else { NSSound.beep(); return }
        undo?.beginUndoGrouping()
        for line in sel.selectionsByLine() {
            for page in line.pages {
                let b = line.bounds(for: page)
                guard b.width > 0.5, b.height > 0.5 else { continue }
                let a = PDFAnnotation(bounds: b, forType: type, withProperties: nil)
                a.color = color
                add(a, to: page, name: name)
            }
        }
        undo?.endUndoGrouping()
        pdfView.clearSelection()
    }
    @objc func underlineSelection(_ sender: Any?) { markup(.underline, color: .systemRed, name: L("Underline", "ขีดเส้นใต้")) }
    @objc func strikeSelection(_ sender: Any?) { markup(.strikeOut, color: .systemRed, name: L("Strikethrough", "ขีดฆ่า")) }

    /// Where a new note or text box goes: beside the selected text, otherwise near the top of the visible page.
    private func anchor(size: NSSize, atRight: Bool = false) -> (PDFPage, NSRect)? {
        if let sel = pdfView.currentSelection, let page = sel.pages.first {
            let b = sel.bounds(for: page)
            return (page, NSRect(x: b.maxX + 4, y: b.maxY - size.height, width: size.width, height: size.height))
        }
        guard let page = pdfView.currentPage else { return nil }
        let box = page.bounds(for: pdfView.displayBox)
        let visible = pdfView.convert(pdfView.bounds, to: page).intersection(box)
        let area = visible.isEmpty ? box : visible
        // A note goes to the right margin, a text box to the middle, so the two never land on top of each other.
        let x = atRight ? area.maxX - size.width - 36 : area.midX - size.width / 2
        return (page, NSRect(x: x, y: area.maxY - size.height - 48, width: size.width, height: size.height))
    }

    /// The menu commands arm the tool: the note or text is then typed on the page where it is clicked, as on Windows.
    @objc func addNote(_ sender: Any?) { if armedTool != 4 { useTool(4) } }
    func addNote(text: String, at place: (PDFPage, NSPoint)? = nil) {
        guard let (page, rect) = place.map({ ($0.0, NSRect(x: $0.1.x - 11, y: $0.1.y - 11, width: 22, height: 22)) }) ?? anchor(size: NSSize(width: 22, height: 22), atRight: true) else { return }
        let a = PDFAnnotation(bounds: rect, forType: .text, withProperties: nil)
        a.contents = text
        a.color = .systemYellow
        add(a, to: page, name: L("Add Note", "เพิ่มโน้ต"))
    }

    @objc func addTextBox(_ sender: Any?) { if armedTool != 5 { useTool(5) } }
    func addTextBox(text: String, at place: (PDFPage, NSPoint)? = nil) {
        let font = NSFont.systemFont(ofSize: 14)
        let w = min(360, max(80, (text as NSString).size(withAttributes: [.font: font]).width + 16))
        guard let (page, rect) = place.map({ ($0.0, NSRect(x: $0.1.x, y: $0.1.y - 13, width: w, height: 26)) }) ?? anchor(size: NSSize(width: w, height: 26)) else { return }
        let a = PDFAnnotation(bounds: rect, forType: .freeText, withProperties: nil)
        a.contents = text
        a.font = font
        a.fontColor = .black
        a.color = .clear
        a.setValue(Self.textMark, forAnnotationKey: .name)
        ts.texts.append(a)
        add(a, to: page, name: L("Add Text", "เพิ่มข้อความ"))
    }

    /// Removes notes, text boxes and markup from the current page. Links and form fields are kept.
    @objc func removeAnnotationsOnPage(_ sender: Any?) {
        guard let page = pdfView.currentPage else { return }
        let kinds: Set<String> = ["Highlight", "Underline", "StrikeOut", "Text", "FreeText", "Ink", "Popup"]
        let list = page.annotations.filter { kinds.contains($0.type ?? "") }
        guard !list.isEmpty else { NSSound.beep(); return }
        undo?.beginUndoGrouping()
        for a in list { remove(a, from: page, name: L("Remove Annotations", "ลบ comment")) }
        undo?.endUndoGrouping()
    }

    // MARK: pages

    private func rotate(_ page: PDFPage, by degrees: Int) {
        page.rotation = ((page.rotation + degrees) % 360 + 360) % 360
        undo?.registerUndo(withTarget: self) { me in me.rotate(page, by: -degrees) }
        undo?.setActionName(L("Rotate Page", "หมุนหน้า"))
        refreshAfterPageChange()
    }
    @objc func rotateRight(_ sender: Any?) { if let p = pdfView.currentPage { rotate(p, by: 90) } }
    @objc func rotateLeft(_ sender: Any?) { if let p = pdfView.currentPage { rotate(p, by: -90) } }

    private func insert(_ pages: [PDFPage], at index: Int, name: String) {
        guard let doc else { return }
        for (k, p) in pages.enumerated() { doc.insert(p, at: index + k) }
        undo?.registerUndo(withTarget: self) { me in me.removePages(at: index, count: pages.count, name: name) }
        undo?.setActionName(name)
        refreshAfterPageChange()
        if let first = pages.first { pdfView.go(to: first) }
    }
    func removePages(at index: Int, count: Int, name: String) {
        guard let doc, count > 0, index >= 0, index + count <= doc.pageCount else { return }
        var removed: [PDFPage] = []
        for _ in 0..<count { if let p = doc.page(at: index) { removed.append(p); doc.removePage(at: index) } }
        undo?.registerUndo(withTarget: self) { me in me.insert(removed, at: index, name: name) }
        undo?.setActionName(name)
        refreshAfterPageChange()
    }
    @objc func deletePage(_ sender: Any?) {
        guard let doc, doc.pageCount > 1 else { showInfo(L("Cannot delete", "ลบไม่ได้"), L("A document needs at least one page.", "เอกสารต้องมีอย่างน้อย 1 หน้า")); return }
        dropPages([pageIndex], name: L("Delete Page", "ลบหน้า"))
    }

    /// Pages of a PDF file, or one page made from an image file.
    static func pages(from url: URL) -> [PDFPage] {
        if let d = PDFDocument(url: url) {
            return (0..<d.pageCount).compactMap { d.page(at: $0)?.copy() as? PDFPage }
        }
        if let img = NSImage(contentsOf: url), let p = PDFPage(image: img) { return [p] }
        return []
    }
    func chooseFiles(_ message: String) -> [URL] {
        let p = NSOpenPanel()
        p.allowsMultipleSelection = true
        p.canChooseDirectories = false
        p.allowedContentTypes = [.pdf, .png, .jpeg, .tiff, .bmp, .gif]
        p.message = message
        return p.runModal() == .OK ? p.urls.sorted { $0.lastPathComponent.localizedStandardCompare($1.lastPathComponent) == .orderedAscending } : []
    }
    @objc func insertFiles(_ sender: Any?) {
        let urls = chooseFiles(L("Choose PDF or image files to insert after this page", "เลือกไฟล์ PDF หรือรูปภาพที่จะแทรกต่อจากหน้านี้"))
        insertPages(from: urls)
    }
    func legacyInsertPages(from urls: [URL]) {
        let pages = urls.flatMap { Self.pages(from: $0) }
        guard !pages.isEmpty else { return }
        insert(pages, at: pageIndex + 1, name: L("Insert Files", "แทรกไฟล์"))
    }

    @objc func extractPage(_ sender: Any?) {
        guard let page = pdfView.currentPage?.copy() as? PDFPage else { return }
        let s = NSSavePanel()
        s.allowedContentTypes = [.pdf]
        s.nameFieldStringValue = "\(baseName)-\(pageIndex + 1).pdf"
        guard s.runModal() == .OK, let url = s.url else { return }
        let d = PDFDocument()
        d.insert(page, at: 0)
        if let raw = subset([pageIndex]), (try? raw.write(to: url)) != nil { return }   // keeps the text searchable
        if !d.write(to: url) { showInfo(L("Could not save", "บันทึกไม่สำเร็จ"), url.path) }
    }

    var baseName: String {
        ((document?.displayName ?? "document") as NSString).deletingPathExtension
    }

    /// Opens a new untitled document made from the given files, in the given order.
    static func combine(_ urls: [URL]) {
        if let made = combineRaw(urls) { openNew(made, name: L("Combined", "ไฟล์ที่รวมแล้ว")); return }   // keeps the text searchable
        let pages = urls.flatMap { Self.pages(from: $0) }
        guard !pages.isEmpty else { return }
        let d = PDFDocument()
        for (i, p) in pages.enumerated() { d.insert(p, at: i) }
        let nd = PDFDoc()
        nd.pdf = d
        nd.displayName = L("Combined", "ไฟล์ที่รวมแล้ว")
        NSDocumentController.shared.addDocument(nd)
        nd.makeWindowControllers()
        nd.showWindows()
        nd.updateChangeCount(.changeDone)
    }
    @objc func combineFiles(_ sender: Any?) {
        Self.combine(chooseFiles(L("Choose the files to combine (they are joined in name order)", "เลือกไฟล์ที่จะรวม (เรียงตามชื่อไฟล์)")))
    }

    /// Splits the document into files of n pages each, or one file per top-level bookmark when n is 0. Returns the number of files written.
    @discardableResult func split(every n: Int, into dir: URL) -> Int {
        guard let doc else { return 0 }
        var parts: [(name: String, range: Range<Int>)] = []
        if n > 0 {
            var i = 0
            while i < doc.pageCount { let e = min(doc.pageCount, i + n); parts.append(("\(baseName)-\(i + 1)" + (e - i > 1 ? "-\(e)" : ""), i..<e)); i = e }
        } else if let root = sidebarOutlineRoot, root.numberOfChildren > 0 {
            var starts: [(Int, String)] = []
            for k in 0..<root.numberOfChildren {
                guard let node = root.child(at: k), let p = node.destination?.page else { continue }
                let idx = doc.index(for: p)
                if starts.last?.0 != idx { starts.append((idx, node.label ?? "")) }
            }
            starts.sort { $0.0 < $1.0 }
            if !starts.isEmpty { starts[0].0 = 0 }   // pages before the first bookmark (a cover) go into the first file
            for (k, s) in starts.enumerated() {
                let end = k + 1 < starts.count ? starts[k + 1].0 : doc.pageCount
                if end > s.0 { parts.append(("\(baseName)-\(k + 1) \(s.1)", s.0..<end)) }
            }
        }
        var written = 0
        for part in parts {
            let d = PDFDocument()
            for (k, i) in part.range.enumerated() { if let p = doc.page(at: i)?.copy() as? PDFPage { d.insert(p, at: k) } }
            var safe = part.name.map { "\\/:*?\"<>|".contains($0) || $0.isNewline ? "_" : $0 }.reduce(into: "") { $0.append($1) }
            if safe.count > 100 { safe = String(safe.prefix(100)) }
            let target = dir.appendingPathComponent(safe + ".pdf")
            if let raw = subset(Array(part.range)), (try? raw.write(to: target)) != nil { written += 1 } else if d.write(to: target) { written += 1 }
        }
        return written
    }
    @objc func splitDocument(_ sender: Any?) {
        let a = NSAlert()
        a.messageText = L("Split PDF", "แยกไฟล์ PDF")
        a.informativeText = L("Choose how to split, then pick a folder for the new files.", "เลือกวิธีแยก แล้วเลือกโฟลเดอร์สำหรับเก็บไฟล์ใหม่")
        let pop = NSPopUpButton(frame: NSRect(x: 0, y: 30, width: 320, height: 26))
        pop.addItems(withTitles: [L("Every N pages", "ทุก N หน้า"), L("One file per top-level bookmark", "bookmark ระดับบนสุด หัวข้อละ 1 ไฟล์")])
        let field = NSTextField(frame: NSRect(x: 0, y: 0, width: 80, height: 24))
        field.stringValue = "1"
        let box = NSView(frame: NSRect(x: 0, y: 0, width: 320, height: 58))
        box.addSubview(pop); box.addSubview(field)
        a.accessoryView = box
        a.addButton(withTitle: L("Split", "แยกไฟล์"))
        a.addButton(withTitle: L("Cancel", "ยกเลิก"))
        guard runAlert(a) == .alertFirstButtonReturn else { return }
        let n = pop.indexOfSelectedItem == 0 ? max(1, Int(field.stringValue) ?? 1) : 0
        let p = NSOpenPanel()
        p.canChooseFiles = false; p.canChooseDirectories = true; p.canCreateDirectories = true
        p.message = L("Choose a folder for the split files", "เลือกโฟลเดอร์สำหรับเก็บไฟล์ที่แยก")
        guard p.runModal() == .OK, let dir = p.url else { return }
        let count = split(every: n, into: dir)
        showInfo(count > 0 ? L("Split into \(count) files", "แยกแล้ว \(count) ไฟล์") : L("Nothing to split", "ไม่มีอะไรให้แยก"),
                 count > 0 ? dir.path : L("This document has no bookmarks to split by.", "เอกสารนี้ไม่มี bookmark ให้ใช้แยก"))
    }

    // MARK: password

    @objc func protectWithPassword(_ sender: Any?) {
        guard let d = document as? PDFDoc else { return }
        guard let p1 = promptText(L("Protect with a Password", "ใส่รหัสผ่านให้ไฟล์"), L("Anyone opening the file must enter this password. Leave empty to remove the protection.", "ผู้ที่จะเปิดไฟล์ต้องกรอกรหัสผ่านนี้ เว้นว่างเพื่อยกเลิกการใส่รหัสผ่าน"), secure: true) else { return }
        if p1.isEmpty { d.savePassword = nil; return }
        guard let p2 = promptText(L("Confirm the Password", "ยืนยันรหัสผ่าน"), L("Type the same password again.", "พิมพ์รหัสผ่านเดิมอีกครั้ง"), secure: true) else { return }
        guard p1 == p2 else { showInfo(L("The passwords do not match", "รหัสผ่านทั้งสองครั้งไม่ตรงกัน"), ""); return }
        d.savePassword = p1
        d.updateChangeCount(.changeDone)
        showInfo(L("Password set", "ตั้งรหัสผ่านแล้ว"), L("The file is encrypted when you save. Keep the password safe: without it the file cannot be opened again.", "ไฟล์จะถูกเข้ารหัสเมื่อบันทึก โปรดจำรหัสผ่านให้ดี หากลืมจะเปิดไฟล์นี้ไม่ได้อีก"))
    }

    // MARK: appearance and test steps

    /// Runs one step of the --do test switch, for example "find:word", "goto:5", "two", "rotate", "note:text".
    func runTestStep(_ step: String) {
        let parts = step.split(separator: ":", maxSplits: 1).map(String.init)
        let name = parts[0], arg = parts.count > 1 ? parts[1] : ""
        switch name {
        case "bookmarks": showBookmarks(nil)
        case "thumbs": showThumbnails(nil)
        case "find": testFind(arg)
        case "next": findNext(nil)
        case "goto": if let n = Int(arg), let p = doc?.page(at: n - 1) { pdfView.go(to: p) }
        case "single": modeSingle(nil)
        case "two": modeTwo(nil)
        case "book": modeBook(nil)
        case "continuous": toggleContinuous(nil)
        case "zoomin": zoomIn(nil)
        case "fitpage": fitPage(nil)
        case "fitwidth": fitWidth(nil)
        case "actual": actualSize(nil)
        case "selectall": pdfView.setCurrentSelection(pdfView.currentPage.flatMap { $0.selection(for: $0.bounds(for: .mediaBox)) }, animate: false)
        case "selectword": if let p = pdfView.currentPage, let s = doc?.findString(arg, withOptions: [.caseInsensitive]).first(where: { $0.pages.contains(p) }) { pdfView.setCurrentSelection(s, animate: false) }
        case "highlight": highlightSelection(nil)
        case "underline": underlineSelection(nil)
        case "strike": strikeSelection(nil)
        case "note": addNote(text: arg)
        case "text": addTextBox(text: arg)
        case "rotate": rotateRight(nil)
        case "delete": deletePage(nil)
        case "undo": undo?.undo()
        case "insert": insertPages(from: arg.split(separator: "|").map { URL(fileURLWithPath: String($0)) })
        case "combine": Self.combine(arg.split(separator: "|").map { URL(fileURLWithPath: String($0)) })
        case "split": let a = arg.split(separator: "|").map(String.init); if a.count == 2 { let n = split(every: Int(a[0]) ?? 0, into: URL(fileURLWithPath: a[1])); try? "SPLIT \(n)".write(toFile: a[1] + "/split.log", atomically: true, encoding: .utf8) }
        case "compare": compare(with: URL(fileURLWithPath: arg), quiet: true)
        case "crop": let m = (Double(arg) ?? 20) * 72 / 25.4; crop(top: m, bottom: m, left: m, right: m, allPages: false)
        case "protect": (document as? PDFDoc)?.savePassword = arg
        case "saveas": try? (document as? PDFDoc)?.write(to: URL(fileURLWithPath: arg), ofType: "com.adobe.pdf")
        case "dark": setTheme(dark: true)
        case "light": setTheme(dark: false)
        case "sidebar": togglePane()
        case "tool": useTool(Int(arg) ?? 1)
        case "call": NSApp.sendAction(Selector(arg + ":"), to: self, from: nil)   // call:name runs any menu action
        case "mouse":   // mouse:x1;y1;x2;y2 presses, drags and releases with the armed tool (fractions of the page area)
            let v = arg.split(separator: ";").compactMap { Double($0) }.map { CGFloat($0) }
            if v.count == 4 { simulateDrag(v[0], v[1], v[2], v[3]) } else if v.count == 2 { simulateDrag(v[0], v[1], v[0], v[1]) }
        case "bmgo":   // bmgo:n follows the n-th top bookmark and logs the page it leads to
            if let n = sidebarOutlineRoot?.child(at: Int(arg) ?? 0), let d = n.destination, let p = d.page {
                pdfView.go(to: d)
                try? "BMGO \(n.label ?? "") page=\((doc?.index(for: p) ?? -2) + 1) sameDoc=\(p.document === doc)".write(toFile: "/tmp/wpdf/bmgo.log", atomically: true, encoding: .utf8)
            } else { try? "BMGO none".write(toFile: "/tmp/wpdf/bmgo.log", atomically: true, encoding: .utf8) }
        case "findlog": try? "FIND \(searchStatus)".write(toFile: arg, atomically: true, encoding: .utf8)
        case "dragtest":   // what a drag in the thumbnail view does: PDFKit moves the first page to the end
            rememberBeforeDrag()
            if let d = doc, let p = d.page(at: 0) { d.removePage(at: 0); d.insert(p, at: d.pageCount) }
            pagesWereDragged()
        case "annots": try? "ANNOTS \((0..<(doc?.pageCount ?? 0)).map { (doc?.page(at: $0)?.annotations ?? []).map { $0.type ?? "?" }.joined(separator: "+") })".write(toFile: arg, atomically: true, encoding: .utf8)
        case "image": if let img = NSImage(contentsOfFile: arg) { armImage(img, width: 220, name: "Insert Image") }   // what Insert Image does after the file is chosen
        case "img2pdf": Self.openImages(arg.split(separator: "|").map { URL(fileURLWithPath: String($0)) })
        case "post":   // post:x1;y1;x2;y2 sends real mouse events through the application's event queue (fractions of the window, from the top left)
            let v = arg.split(separator: ";").compactMap { Double($0) }.map { CGFloat($0) }
            if v.count == 4 { postMouse(v[0], v[1], v[2], v[3]) } else if v.count == 2 { postMouse(v[0], v[1], v[0], v[1]) }
        case "printpdf":   // printpdf:nup4+booklet+gray+odd+border|out.pdf writes the composed sheets to a file
            let a = arg.split(separator: "|", maxSplits: 1).map(String.init)
            if a.count == 2, let d = doc {
                var o = PrintOptions()
                for tok in a[0].split(separator: "+") {
                    if tok.hasPrefix("nup") { o.perSheet = Int(tok.dropFirst(3)) ?? 1 }
                    if tok == "booklet" { o.booklet = true }; if tok == "gray" { o.gray = true }; if tok == "odd" { o.subset = 1 }; if tok == "border" { o.border = true }
                }
                try? PrintJob.compose(d, current: pageIndex, o, paper: NSSize(width: 595, height: 842))?.write(to: URL(fileURLWithPath: a[1]))
            }
        case "appconv":   // appconv:file converts through Keynote, Numbers or Pages and logs the outcome
            Self.watchWindows(to: "/tmp/wpdf/win.log")
            let made = Self.convertOffice(URL(fileURLWithPath: arg))
            try? "APPCONV pages=\(made?.pageCount ?? -1) producer=\(made?.documentAttributes?[PDFDocumentAttribute.producerAttribute] ?? "") creator=\(made?.documentAttributes?[PDFDocumentAttribute.creatorAttribute] ?? "") err=\(Self.lastConvertError) text=\((made?.page(at: 0)?.string ?? "").prefix(40))".write(toFile: "/tmp/wpdf/appconv.log", atomically: true, encoding: .utf8)
            if let made { Self.openNew(made, name: "converted") }
        case "osa":   // osa:file runs an AppleScript file from inside the app (so the app's own permissions apply) and logs the outcome
            Self.watchWindows(to: "/tmp/wpdf/win.log")
            let e = Self.runScript((try? String(contentsOfFile: arg, encoding: .utf8)) ?? "")
            try? "OSA \(e ?? "ok")".write(toFile: "/tmp/wpdf/osa.log", atomically: true, encoding: .utf8)
        case "officetab":   // officetab:on or officetab:off installs or removes the Office ribbon tab and logs the outcome
            let r = Self.setOfficeTab(installed: arg != "off")
            try? "OFFICETAB done=\(r.done) failed=\(r.failed) installed=\(Self.officeTabInstalled) problem=\(Self.officeProblem)".write(toFile: "/tmp/wpdf/officetab.log", atomically: true, encoding: .utf8)
        case "dbl":   // dbl:x;y double-clicks on the page (fractions of the page area)
            let v = arg.split(separator: ";").compactMap { Double($0) }.map { CGFloat($0) }
            if v.count == 2 { simulateDrag(v[0], v[1], v[0], v[1]); simulateDrag(v[0], v[1], v[0], v[1], clicks: 2) }
        case "type":   // type:text replaces what is in the open typing box
            if let t = typing { t.view.string = arg.replacingOccurrences(of: "\\n", with: "\n"); placeTyping() }
        case "commit": endTyping(commit: true)
        case "cancel": endTyping(commit: false)
        case "del": deleteSelected()
        case "style":   // style:bold, italic, center, right, justify, bigger, smaller, colorN
            switch arg {
            case "bold": changeStyle { $0.bold.toggle() }
            case "italic": changeStyle { $0.italic.toggle() }
            case "center": changeStyle { $0.align = 1 }
            case "right": changeStyle { $0.align = 2 }
            case "justify": changeStyle { $0.align = 3 }
            case "bigger": stepSize(1)
            case "smaller": stepSize(-1)
            default: if arg.hasPrefix("color"), let i = Int(arg.dropFirst(5)), i < Self.palette.count { setOptionColor(Self.palette[i]) }
            }
        case "editlog":   // editlog:path writes what the edit state is, for checks without a screen
            let sel = ts.selected.map { "\($0.type ?? "?") \(NSStringFromRect($0.bounds))" } ?? "none"
            let box = ts.box.map { NSStringFromRect($0) } ?? "none"
            let lines = pdfView.currentPage.map { "\(objectBoxes($0).count) images=\(Self.imageBoxes($0).count)" } ?? "-1"
            let withPictures = (0..<min(doc?.pageCount ?? 0, 130)).filter { i in doc?.page(at: i).map { !Self.imageBoxes($0).isEmpty } ?? false }.prefix(6).map { $0 + 1 }
            try? "EDIT font=[\(PageFonts.lastNote)] typingFont=\(typing?.view.font?.fontName ?? "-") \(typing?.style.size ?? 0) picturePages=\(withPictures) tool=\(armedTool) pane=\(showPane ? paneTab : -1) bar=\(showOptionBar) typing=\(typing != nil) typed=\(typing?.view.string ?? "") selected=\(sel) box=\(box) lines=\(lines) undo=\(undo?.canUndo ?? false)".write(toFile: arg, atomically: true, encoding: .utf8)
        case "realshot":   // realshot:path saves the window's real pixels, as the window server holds them (what the user sees)
            typealias Fn = @convention(c) (CGRect, UInt32, UInt32, UInt32) -> Unmanaged<CGImage>?
            if let w = window, let sym = dlsym(UnsafeMutableRawPointer(bitPattern: -2), "CGWindowListCreateImage") {
                let f = unsafeBitCast(sym, to: Fn.self)
                // null rect, only this window, ignore its shadow frame, best resolution
                if let cg = f(.null, 1 << 3, UInt32(w.windowNumber), (1 << 0) | (1 << 3))?.takeRetainedValue() {
                    try? NSBitmapImageRep(cgImage: cg).representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: arg))
                } else { try? "no image".write(toFile: arg + ".txt", atomically: true, encoding: .utf8) }
            }
        case "grid": toggleGrid(nil)
        case "gridrotate": gridRotate(90)
        case "compress":
            let before = doc?.dataRepresentation()?.count ?? -1, raw = doc?.dataRepresentation().flatMap { Shrinker.shrink($0, quality: 0.4, maxPixels: 1800) }?.count ?? -1
            let r = reduceNow(level: Int(arg) ?? 1)
            try? "COMPRESS before=\(before) filtered=\(raw) result=\(r?.1 ?? -1) why=\(Shrinker.why)".write(toFile: "/tmp/wpdf/compress.log", atomically: true, encoding: .utf8)
        case "info": try? (propertiesText() + "\n---\n" + signatureReport()).write(toFile: arg, atomically: true, encoding: .utf8)
        case "para":   // para:word|new text replaces the whole paragraph that holds the word
            let a = arg.split(separator: "|", maxSplits: 1).map(String.init)
            if a.count == 2, let p = pdfView.currentPage, let s = doc?.findString(a[0], withOptions: [.caseInsensitive]).first(where: { $0.pages.contains(p) }) {
                let b = s.bounds(for: p)
                if let para = paragraph(on: p, at: NSPoint(x: b.midX, y: b.midY)) { var st = TextStyle(); st.text = a[1]; st.size = max(6, para.first.bounds(for: p).height * 0.74); replaceLine(on: p, bounds: para.bounds, with: st, wrap: para.lines > 1)
                    try? "PARA lines=\(para.lines) text=\(para.text)".write(toFile: "/tmp/wpdf/para.log", atomically: true, encoding: .utf8) } }
        case "stamp":   // stamp:index puts a ready-made stamp in the middle of the current page
            if let p = pdfView.currentPage { let b = p.bounds(for: .cropBox); ts.image = stampImage(Int(arg) ?? 0, signed: true); ts.imageWidth = 170; ts.imageName = "Stamp"; placeImage(on: p, at: NSPoint(x: b.midX, y: b.midY)); disarm() }
        case "ink":
            if let p = pdfView.currentPage { let b = p.bounds(for: .cropBox); let a = PDFAnnotation(bounds: NSRect(x: b.midX - 80, y: b.midY - 140, width: 160, height: 40), forType: .ink, withProperties: nil)
                let path = NSBezierPath(); path.move(to: NSPoint(x: 4, y: 4)); path.curve(to: NSPoint(x: 156, y: 30), controlPoint1: NSPoint(x: 50, y: 60), controlPoint2: NSPoint(x: 100, y: -20)); a.add(path)
                let bd = PDFBorder(); bd.lineWidth = 2.2; a.border = bd; a.color = .systemRed; add(a, to: p, name: "Draw") }
        case "edittext":   // edittext:word|new text replaces the line that holds the word
            let a = arg.split(separator: "|", maxSplits: 1).map(String.init)
            if a.count == 2, let p = pdfView.currentPage, let s = doc?.findString(a[0], withOptions: [.caseInsensitive]).first(where: { $0.pages.contains(p) }) {
                let b = s.bounds(for: p); var st = TextStyle(); st.text = a[1]; st.size = max(6, b.height * 0.74)
                replaceLine(on: p, bounds: p.selectionForLine(at: NSPoint(x: b.midX, y: b.midY))?.bounds(for: p) ?? b, with: st) }
        case "headfoot": addHeaderFooter(["", arg, "", L("Page {page} of {pages}", "Page {page} of {pages}"), "", "{date}"])
        case "watermark": addWatermark(arg)
        case "redact":   // marks the top third of the current page and redacts it
            if let p = pdfView.currentPage { let b = p.bounds(for: .cropBox); let m = PDFAnnotation(bounds: NSRect(x: b.minX + 60, y: b.maxY - 260, width: b.width - 120, height: 90), forType: .square, withProperties: nil)
                p.addAnnotation(m); ts.redacts.append((p, m)); redactNow() }
        case "link": if let p = pdfView.currentPage { let b = p.bounds(for: .cropBox); addLink(on: p, rect: NSRect(x: b.minX + 60, y: b.minY + 60, width: 120, height: 24), target: arg) }
        case "bookmark": addBookmark(title: arg)
        case "rotateall": rotateAll(nil)
        case "movedown": movePageDown(nil)
        case "exporttxt": try? "TXT \(exportText(to: URL(fileURLWithPath: arg)))".write(toFile: arg + ".log", atomically: true, encoding: .utf8)
        case "exportdocx": try? "DOCX \(exportWord(to: URL(fileURLWithPath: arg)))".write(toFile: arg + ".log", atomically: true, encoding: .utf8)
        case "exportjpg": try? FileManager.default.createDirectory(atPath: arg, withIntermediateDirectories: true); try? "JPG \(exportJPG(into: URL(fileURLWithPath: arg)))".write(toFile: arg + "/jpg.log", atomically: true, encoding: .utf8)
        case "office": if let d = Self.officeToPDF(URL(fileURLWithPath: arg)) { Self.openNew(d, name: "office") }
        case "pane": selectPane(Int(arg) ?? 0)
        case "tab": select((Int(arg) ?? 1) - 1)
        case "closetab": closeCurrentTab(nil)
        default: NSLog("unknown test step: \(step)")
        }
    }
}
