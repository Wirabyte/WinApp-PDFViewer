// Page operations done through the structure engine (RawPDF.swift), so the text of the pages stays searchable.
// Each function returns false when the engine cannot be used (for example an encrypted structure); the caller then
// falls back to the plain PDFKit way.
import Cocoa
import PDFKit

extension ViewerWindowController {
    /// The bytes of a document as PDFKit writes them while its page set is untouched. Tool marks are left out.
    func cleanData(of d: PDFDocument? = nil) -> Data? {
        var out: Data?
        withoutToolMarks { out = (d ?? pdfView.document)?.dataRepresentation() }
        return out
    }
    /// A PDF or picture file as plain PDF data.
    static func sourceData(_ url: URL) -> Data? {
        if let d = PDFDocument(url: url) { return d.isLocked ? nil : d.dataRepresentation() }
        guard let img = NSImage(contentsOf: url), let page = PDFPage(image: img) else { return nil }
        let d = PDFDocument()
        d.insert(page, at: 0)
        return d.dataRepresentation()
    }

    /// Replaces the open document by one built from picks (source 0 is the open document, the others are `extra`).
    @discardableResult func rebuild(picks: [(Int, Int)], extra: [Data] = [], overlays: [Int: Data] = [:], name: String, goTo: Int? = nil, base: Data? = nil, undoTo: PDFDocument? = nil) -> Bool {
        guard !picks.isEmpty else { return false }
        // Pictures placed in this session are kept out of the bytes and carried over as they are (see detachPictures).
        let carried = base == nil ? detachPictures() : []
        let main = base ?? cleanData()
        restorePictures(carried)
        guard let main, let rm = RawDoc(main, password: tab?.doc.savePassword) else { return false }
        var sources = [rm]
        for e in extra { guard let r = RawDoc(e) else { return false }; sources.append(r) }
        var ov: [Int: RawDoc] = [:]
        for (k, v) in overlays { guard let r = RawDoc(v) else { return false }; ov[k] = r }
        guard let out = RawPDF.assemble(sources, picks: picks, overlays: ov), let nd = PDFDocument(data: out), nd.pageCount == picks.count else { return false }
        var newIndex: [Int: Int] = [:]
        for (k, pick) in picks.enumerated() where pick.0 == 0 && newIndex[pick.1] == nil { newIndex[pick.1] = k }
        attachPictures(carried, to: nd, newIndex)
        replaceDocument(nd, name: name, goTo: goTo, undoTo: undoTo)
        return true
    }
    /// Pictures, stamps and signatures placed in this session draw themselves. Written to bytes and read back they
    /// would become ordinary stamps whose look other programs (and PDFKit itself) show wrongly, so they never go
    /// through the bytes: they are taken off before a document is serialised and copied onto the new document.
    /// On save they are painted into the page content.
    func detachPictures() -> [(Int, PDFAnnotation)] {
        guard let doc = pdfView.document else { return [] }
        var list: [(Int, PDFAnnotation)] = []
        for i in 0..<doc.pageCount {
            guard let page = doc.page(at: i) else { continue }
            for a in page.annotations where a is ImageAnnot { list.append((i, a)) }
        }
        for (i, a) in list { doc.page(at: i)?.removeAnnotation(a) }
        return list
    }
    func restorePictures(_ list: [(Int, PDFAnnotation)]) {
        guard let doc = pdfView.document else { return }
        for (i, a) in list { doc.page(at: i)?.addAnnotation(a) }
    }
    func attachPictures(_ list: [(Int, PDFAnnotation)], to nd: PDFDocument, _ newIndex: [Int: Int]? = nil) {
        for (i, a) in list {
            guard let k = newIndex == nil ? i : newIndex?[i], let page = nd.page(at: k), let c = a.copy() as? PDFAnnotation else { continue }
            page.addAnnotation(c)
        }
    }
    /// Some pages of the open document as a file of their own.
    func subset(_ indexes: [Int]) -> Data? {
        guard !indexes.isEmpty, let doc = pdfView.document else { return nil }
        // Text and pictures added in this session are painted into the pages first, as when saving.
        if let flat = flattenedData(of: doc), let rf = RawDoc(flat) { return RawPDF.assemble([rf], picks: indexes.map { (0, $0) }, keepCatalog: false) }
        guard let main = cleanData(), let rm = RawDoc(main, password: tab?.doc.savePassword) else { return nil }
        return RawPDF.assemble([rm], picks: indexes.map { (0, $0) }, keepCatalog: false)
    }

    // MARK: delete, move, insert

    func dropPages(_ indexes: [Int], name: String) {
        guard let doc else { return }
        let gone = Set(indexes.filter { $0 >= 0 && $0 < doc.pageCount })
        guard !gone.isEmpty, gone.count < doc.pageCount else { return }
        let keep = (0..<doc.pageCount).filter { !gone.contains($0) }
        if rebuild(picks: keep.map { (0, $0) }, name: name, goTo: min(gone.min() ?? 0, keep.count - 1)) { return }
        undo?.beginUndoGrouping()
        for i in gone.sorted(by: >) { removePages(at: i, count: 1, name: name) }
        undo?.endUndoGrouping()
    }
    func reorder(_ order: [Int], name: String, goTo: Int) -> Bool { rebuild(picks: order.map { (0, $0) }, name: name, goTo: goTo) }

    func insertPages(from urls: [URL]) {
        guard let doc, !urls.isEmpty else { return }
        var extra: [Data] = [], picks: [(Int, Int)] = (0...pageIndex).map { (0, $0) }
        for u in urls {
            guard let data = Self.sourceData(u), let r = RawDoc(data), !r.pageList.isEmpty else { extra = []; break }
            extra.append(data)
            picks += (0..<r.pageList.count).map { (extra.count, $0) }
        }
        picks += ((pageIndex + 1)..<doc.pageCount).map { (0, $0) }
        if !extra.isEmpty, rebuild(picks: picks, extra: extra, name: L("Insert Files", "แทรกไฟล์"), goTo: pageIndex + 1) { return }
        legacyInsertPages(from: urls)
    }
    /// A new untitled document made from whole files, in the given order.
    static func combineRaw(_ urls: [URL]) -> PDFDocument? {
        var sources: [RawDoc] = [], picks: [(Int, Int)] = []
        for u in urls {
            guard let data = sourceData(u), let r = RawDoc(data), !r.pageList.isEmpty else { return nil }
            picks += (0..<r.pageList.count).map { (sources.count, $0) }
            sources.append(r)
        }
        guard !sources.isEmpty, let out = RawPDF.assemble(sources, picks: picks, keepCatalog: false) else { return nil }
        return PDFDocument(data: out)
    }

    /// Puts new pages (made here, for example pictures of redacted pages) in place of pages of the open document.
    func replacePages(_ list: [(Int, PDFPage)], layers: [Int: Data] = [:], name: String) -> Bool {
        guard let doc, !list.isEmpty else { return false }
        let holder = PDFDocument()
        for (k, item) in list.enumerated() { holder.insert(item.1, at: k) }
        let extra = holder.dataRepresentation()
        while holder.pageCount > 0 { holder.removePage(at: 0) }   // the pages stay usable for the fallback
        guard let extra else { return false }
        var picks = (0..<doc.pageCount).map { (0, $0) }
        for (k, item) in list.enumerated() where item.0 >= 0 && item.0 < picks.count { picks[item.0] = (1, k) }
        return rebuild(picks: picks, extra: [extra], overlays: layers, name: name, goTo: pageIndex)
    }

    // MARK: drawing on top of pages

    /// A one-page PDF with the same boxes as the page, holding only what `draw` paints. With pageSpace the drawing
    /// uses the page's own coordinates; otherwise the page as seen on screen (origin bottom left, size given).
    static func overlayData(for page: PDFPage, pageSpace: Bool, draw: (NSSize) -> Void) -> Data? {
        var box = page.bounds(for: .mediaBox)
        let crop = page.bounds(for: .cropBox), rot = ((page.rotation % 360) + 360) % 360
        let data = NSMutableData()
        guard let consumer = CGDataConsumer(data: data as CFMutableData), let ctx = CGContext(consumer: consumer, mediaBox: &box, nil) else { return nil }
        ctx.beginPDFPage(nil)
        var size = crop.size
        if !pageSpace {
            ctx.translateBy(x: crop.minX, y: crop.minY)
            switch rot {
            case 90: ctx.translateBy(x: crop.width, y: 0); ctx.rotate(by: .pi / 2); size = NSSize(width: crop.height, height: crop.width)
            case 180: ctx.translateBy(x: crop.width, y: crop.height); ctx.rotate(by: .pi)
            case 270: ctx.translateBy(x: 0, y: crop.height); ctx.rotate(by: -.pi / 2); size = NSSize(width: crop.height, height: crop.width)
            default: break
            }
        }
        NSGraphicsContext.saveGraphicsState()
        NSGraphicsContext.current = NSGraphicsContext(cgContext: ctx, flipped: false)
        draw(size)
        NSGraphicsContext.restoreGraphicsState()
        ctx.endPDFPage()
        ctx.closePDF()
        return data as Data
    }
    /// Paints on every page (page index, page count, size on screen). The pages keep their own content untouched.
    func overlayAll(name: String, _ draw: (Int, Int, NSSize) -> Void) -> Bool {
        guard let doc else { return false }
        let n = doc.pageCount
        var overlays: [Int: Data] = [:]
        for i in 0..<n {
            guard let page = doc.page(at: i), let d = Self.overlayData(for: page, pageSpace: false, draw: { draw(i, n, $0) }) else { return false }
            overlays[i] = d
        }
        return rebuild(picks: (0..<n).map { (0, $0) }, overlays: overlays, name: name, goTo: pageIndex)
    }

    // MARK: text boxes become page text when saving

    static let textMark = "wpdf-text"
    static let coverMark = "wpdf-cover"
    /// Runs a page rendering (bitmap, print, export) with the app's own objects handed back to PDFKit for its duration.
    static func showingOwn(_ page: PDFPage, _ body: () -> Void) {
        let hidden = page.annotations.filter { ownOnScreen($0) && !$0.shouldDisplay }
        for a in hidden { a.shouldDisplay = true }
        body()
        for a in hidden { a.shouldDisplay = false }
    }
    static func isOwnText(_ a: PDFAnnotation) -> Bool { a.type == "FreeText" && (a.value(forAnnotationKey: .name) as? String) == textMark }
    /// Things made with the edit tools that belong into the page content: text boxes, pictures, and white covers.
    static func isOwnObject(_ a: PDFAnnotation) -> Bool { isOwnText(a) || a is ImageAnnot || (a.value(forAnnotationKey: .name) as? String) == coverMark }
    static func drawOwnObject(_ a: PDFAnnotation) {
        if let img = a as? ImageAnnot, let ctx = NSGraphicsContext.current?.cgContext {
            img.paint(in: ctx)
        } else if isOwnText(a) {
            drawTextBox(a)
        } else {
            (a.interiorColor ?? .white).setFill(); a.bounds.fill()   // a cover, in the colour of the paper around it
        }
    }
    /// The file to save: text added or changed with the edit tools is written into the page content, so it can be
    /// searched and copied like the rest. Returns nil when there is no such text or the engine cannot be used.
    func flattenedData(of doc: PDFDocument) -> Data? {
        var own: [(PDFPage, [PDFAnnotation])] = []
        for i in 0..<doc.pageCount {
            guard let page = doc.page(at: i) else { continue }
            let list = page.annotations.filter { Self.isOwnObject($0) }
            if !list.isEmpty { own.append((page, list)) }
        }
        guard !own.isEmpty else { return nil }
        var overlays: [Int: Data] = [:]
        for (page, list) in own {
            guard let d = Self.overlayData(for: page, pageSpace: true, draw: { _ in for a in list { Self.drawOwnObject(a) } }) else { return nil }
            overlays[doc.index(for: page)] = d
        }
        // The boxes themselves are left out of the saved file: their text is in the page now.
        for (page, list) in own { for a in list { page.removeAnnotation(a) } }
        let main = cleanData(of: doc)
        for (page, list) in own { for a in list { page.addAnnotation(a) } }
        guard let main, let rm = RawDoc(main, password: (ViewerWindowController.shared.tabs.first { $0.doc.pdf === doc })?.doc.savePassword) else { return nil }
        var ov: [Int: RawDoc] = [:]
        for (k, v) in overlays { guard let r = RawDoc(v) else { return nil }; ov[k] = r }
        return RawPDF.assemble([rm], picks: (0..<rm.pageList.count).map { (0, $0) }, overlays: ov)
    }

    // MARK: pages dragged in the thumbnail views

    /// Called when the mouse goes down in a thumbnail view: remembers the document as it is, in case pages get dragged.
    func rememberBeforeDrag() {
        guard let doc, doc.pageCount <= 2000, let data = cleanData() else { preDrag = nil; return }
        preDrag = (data, (0..<doc.pageCount).compactMap { doc.page(at: $0) })
    }
    /// PDFKit has just moved pages. That move would cost the text its searchability on the next save, so the same
    /// order is built again from the remembered bytes.
    func pagesWereDragged() {
        guard let pre = preDrag, let doc, doc.pageCount == pre.1.count else { tab?.doc.updateChangeCount(.changeDone); return }
        let order = (0..<doc.pageCount).compactMap { i in pre.1.firstIndex { $0 === doc.page(at: i) } }
        preDrag = nil
        guard order.count == doc.pageCount, order != Array(0..<order.count) else { return }
        let before = PDFDocument(data: pre.0)
        if !rebuild(picks: order.map { (0, $0) }, name: L("Move Page", "ย้ายหน้า"), goTo: pageIndex, base: pre.0, undoTo: before) { tab?.doc.updateChangeCount(.changeDone) }
    }
}
