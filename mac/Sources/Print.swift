// The app's own print dialog, like on Windows: pages per sheet, booklet, odd or even pages, greyscale, two-sided,
// with a live preview of the sheets. The sheets are composed here and sent to the printer as they are.
import Cocoa
import PDFKit

struct PrintOptions {
    var printer = ""
    var copies = 1
    var range = 0                 // 0 all, 1 current page, 2 custom
    var custom = ""               // "1-3,5"
    var subset = 0                // 0 all, 1 odd, 2 even
    var perSheet = 1              // 1, 2, 4, 6, 9, 16
    var booklet = false
    var gray = false
    var duplex = 0                // 0 off, 1 long edge, 2 short edge
    var reverse = false
    var border = false
}

enum PrintJob {
    /// Page indexes chosen by range and subset, in printing order.
    static func pages(count: Int, current: Int, _ o: PrintOptions) -> [Int] {
        var list: [Int] = []
        switch o.range {
        case 1: list = [current]
        case 2:
            for part in o.custom.split(whereSeparator: { $0 == "," || $0 == " " }) {
                let ends = part.split(separator: "-").compactMap { Int($0) }
                if ends.count == 1, ends[0] >= 1, ends[0] <= count { list.append(ends[0] - 1) }
                if ends.count == 2, ends[0] >= 1, ends[1] >= ends[0] { list += (ends[0]...min(ends[1], count)).map { $0 - 1 } }
            }
        default: list = Array(0..<count)
        }
        if o.subset == 1 { list = list.filter { $0 % 2 == 0 } }      // odd page numbers
        if o.subset == 2 { list = list.filter { $0 % 2 == 1 } }
        if o.reverse { list.reverse() }
        return list
    }
    /// The pages on each side of each sheet. nil is an empty place.
    static func sheets(_ pages: [Int], _ o: PrintOptions) -> [[Int?]] {
        if o.booklet {
            var p: [Int?] = pages
            while p.count % 4 != 0 { p.append(nil) }
            let n = p.count
            return (0..<(n / 2)).map { s in s % 2 == 0 ? [p[n - 1 - s], p[s]] : [p[s], p[n - 1 - s]] }
        }
        let per = max(1, o.perSheet)
        return stride(from: 0, to: pages.count, by: per).map { i in Array(pages[i..<min(i + per, pages.count)]) }
    }
    static func grid(_ o: PrintOptions) -> (cols: Int, rows: Int, landscape: Bool?) {
        if o.booklet { return (2, 1, true) }
        switch o.perSheet {
        case 2: return (2, 1, true)
        case 4: return (2, 2, false)
        case 6: return (3, 2, true)
        case 9: return (3, 3, false)
        case 16: return (4, 4, false)
        default: return (1, 1, nil)     // one page per sheet: the sheet turns with the page
        }
    }
    static func pageSize(_ page: PDFPage) -> NSSize {
        let b = page.bounds(for: .cropBox)
        return page.rotation % 180 != 0 ? NSSize(width: b.height, height: b.width) : b.size
    }
    /// The size of sheet k for the given paper (portrait size).
    static func sheetSize(_ doc: PDFDocument, _ sheet: [Int?], _ o: PrintOptions, paper: NSSize) -> NSSize {
        let g = grid(o)
        var land = g.landscape ?? false
        if g.landscape == nil, let i = sheet.first ?? nil, let p = doc.page(at: i) { let s = pageSize(p); land = s.width > s.height }
        return land ? NSSize(width: paper.height, height: paper.width) : paper
    }
    /// Draws one side of a sheet into the current graphics context (origin bottom left).
    static func draw(_ doc: PDFDocument, _ sheet: [Int?], _ o: PrintOptions, size: NSSize) {
        guard let ctx = NSGraphicsContext.current?.cgContext else { return }
        let g = grid(o), margin: CGFloat = g.cols * g.rows > 1 ? 18 : 0, gap: CGFloat = g.cols * g.rows > 1 ? 10 : 0
        let cw = (size.width - margin * 2 - gap * CGFloat(g.cols - 1)) / CGFloat(g.cols), ch = (size.height - margin * 2 - gap * CGFloat(g.rows - 1)) / CGFloat(g.rows)
        for (k, item) in sheet.enumerated() {
            guard let i = item, let page = doc.page(at: i), k < g.cols * g.rows else { continue }
            let col = k % g.cols, row = k / g.cols
            let cell = NSRect(x: margin + CGFloat(col) * (cw + gap), y: size.height - margin - CGFloat(row + 1) * ch - CGFloat(row) * gap, width: cw, height: ch)
            let ps = pageSize(page)
            let s = min(cell.width / ps.width, cell.height / ps.height)
            let w = ps.width * s, h = ps.height * s
            let box = NSRect(x: cell.midX - w / 2, y: cell.midY - h / 2, width: w, height: h)
            ctx.saveGState()
            if o.gray, let img = grayImage(page, scale: max(1, s * 200 / 72)) {
                ctx.draw(img, in: box)
            } else {
                ctx.translateBy(x: box.minX, y: box.minY)
                ctx.scaleBy(x: s, y: s)
                ctx.concatenate(page.transform(for: .cropBox))
                ViewerWindowController.showingOwn(page) { page.draw(with: .cropBox, to: ctx) }
            }
            ctx.restoreGState()
            if o.border { ctx.setStrokeColor(CGColor(gray: 0.55, alpha: 1)); ctx.setLineWidth(0.6); ctx.stroke(box) }
        }
    }
    static func grayImage(_ page: PDFPage, scale: CGFloat) -> CGImage? {
        let ps = pageSize(page), w = Int(ps.width * scale), h = Int(ps.height * scale)
        guard w > 0, h > 0, w * h < 40_000_000, let ctx = CGContext(data: nil, width: w, height: h, bitsPerComponent: 8, bytesPerRow: 0, space: CGColorSpaceCreateDeviceGray(), bitmapInfo: CGImageAlphaInfo.none.rawValue) else { return nil }
        ctx.setFillColor(gray: 1, alpha: 1); ctx.fill(CGRect(x: 0, y: 0, width: w, height: h))
        ctx.scaleBy(x: scale, y: scale)
        ctx.concatenate(page.transform(for: .cropBox))
        ViewerWindowController.showingOwn(page) { page.draw(with: .cropBox, to: ctx) }
        return ctx.makeImage()
    }
    /// All sheets as one PDF, ready for the printer.
    static func compose(_ doc: PDFDocument, current: Int, _ o: PrintOptions, paper: NSSize) -> Data? {
        let all = sheets(pages(count: doc.pageCount, current: current, o), o)
        guard !all.isEmpty else { return nil }
        let data = NSMutableData()
        var first = CGRect(origin: .zero, size: sheetSize(doc, all[0], o, paper: paper))
        guard let consumer = CGDataConsumer(data: data as CFMutableData), let ctx = CGContext(consumer: consumer, mediaBox: &first, nil) else { return nil }
        for sheet in all {
            let size = sheetSize(doc, sheet, o, paper: paper)
            var box = CGRect(origin: .zero, size: size)
            ctx.beginPDFPage([kCGPDFContextMediaBox as String: NSData(bytes: &box, length: MemoryLayout<CGRect>.size)] as CFDictionary)
            NSGraphicsContext.saveGraphicsState()
            NSGraphicsContext.current = NSGraphicsContext(cgContext: ctx, flipped: false)
            draw(doc, sheet, o, size: size)
            NSGraphicsContext.restoreGraphicsState()
            ctx.endPDFPage()
        }
        ctx.closePDF()
        return data as Data
    }
    static func paper(for printer: String) -> NSSize {
        let info = NSPrintInfo.shared.copy() as! NSPrintInfo
        if let p = NSPrinter(name: printer) { info.printer = p }
        let s = info.paperSize
        return s.width > 10 && s.height > 10 ? NSSize(width: min(s.width, s.height), height: max(s.width, s.height)) : NSSize(width: 595, height: 842)
    }
    @discardableResult static func send(_ data: Data, _ o: PrintOptions, window: NSWindow?) -> Bool {
        guard let d = PDFDocument(data: data) else { return false }
        let info = NSPrintInfo.shared.copy() as! NSPrintInfo
        if let p = NSPrinter(name: o.printer) { info.printer = p }
        info.topMargin = 0; info.bottomMargin = 0; info.leftMargin = 0; info.rightMargin = 0
        info.dictionary()[NSPrintInfo.AttributeKey.copies] = max(1, o.copies)
        info.printSettings["com_apple_print_PrintSettings_PMDuplexing"] = [1, 2, 3][max(0, min(2, o.duplex))]
        guard let op = d.printOperation(for: info, scalingMode: .pageScaleToFit, autoRotate: true) else { return false }
        op.showsPrintPanel = NSPrinter(name: o.printer) == nil   // no printer installed: the macOS panel lets the user save a PDF instead
        op.showsProgressPanel = true
        return op.run()
    }
}

final class PrintPreview: NSView {
    var doc: PDFDocument?
    var sheet: [Int?] = []
    var options = PrintOptions()
    var sheetSize = NSSize(width: 595, height: 842)
    override func draw(_ r: NSRect) {
        let t = Theme.current
        t.bg.setFill(); bounds.fill()
        guard let doc, !sheet.isEmpty else { return }
        let s = min((bounds.width - 40) / sheetSize.width, (bounds.height - 40) / sheetSize.height)
        let w = sheetSize.width * s, h = sheetSize.height * s
        let box = NSRect(x: bounds.midX - w / 2, y: bounds.midY - h / 2, width: w, height: h)
        t.pageShadow.setFill(); box.offsetBy(dx: 2, dy: -2).fill()
        NSColor.white.setFill(); box.fill()
        guard let ctx = NSGraphicsContext.current?.cgContext else { return }
        ctx.saveGState()
        ctx.translateBy(x: box.minX, y: box.minY)
        ctx.scaleBy(x: s, y: s)
        var o = options
        if o.gray { o.gray = false }   // the preview shows colour pages through a grey filter below, which is much faster
        PrintJob.draw(doc, sheet, o, size: sheetSize)
        ctx.restoreGState()
        if options.gray { ctx.saveGState(); ctx.setBlendMode(.saturation); ctx.setFillColor(gray: 0.5, alpha: 1); ctx.fill(box); ctx.restoreGState() }
    }
}

final class PrintDialog: NSObject {
    private let win = DialogWindow(contentRect: NSRect(x: 0, y: 0, width: 920, height: 600), styleMask: [.titled, .closable, .fullSizeContentView], backing: .buffered, defer: false)
    private let back = PrintBack(frame: NSRect(x: 0, y: 0, width: 920, height: 600))
    private let preview = PrintPreview(frame: NSRect(x: 350, y: 70, width: 550, height: 480))
    private let doc: PDFDocument
    private let current: Int
    private var o = PrintOptions()
    private var all: [[Int?]] = []
    private var shown = 0
    private var paper = NSSize(width: 595, height: 842)
    private var printer: NSPopUpButton!, copies: NSTextField!, range: NSPopUpButton!, custom: NSTextField!, subset: NSPopUpButton!
    private var perSheet: NSPopUpButton!, booklet: NSButton!, duplex: NSPopUpButton!, gray: NSButton!, reverse: NSButton!, border: NSButton!
    private var result = 0   // 1 print, 2 system dialog

    init(doc: PDFDocument, current: Int) { self.doc = doc; self.current = current }

    private var y: CGFloat = 536
    private func label(_ s: String) { let l = NSTextField(labelWithString: s); l.frame = NSRect(x: 24, y: y + 4, width: 120, height: 18); back.addSubview(l) }
    private func popup(_ title: String, _ items: [String]) -> NSPopUpButton {
        y -= 38; label(title)
        let p = NSPopUpButton(frame: NSRect(x: 146, y: y, width: 184, height: 26)); p.addItems(withTitles: items); p.target = self; p.action = #selector(changed(_:)); back.addSubview(p); return p
    }
    private func field(_ title: String, _ value: String, x: CGFloat = 148, w: CGFloat = 70) -> NSTextField {
        y -= 38; if !title.isEmpty { label(title) }
        let f = NSTextField(frame: NSRect(x: x, y: y + 1, width: w, height: 24)); f.stringValue = value; f.target = self; f.action = #selector(changed(_:)); back.addSubview(f); return f
    }
    private func check(_ title: String) -> NSButton {
        y -= 30; let c = NSButton(checkboxWithTitle: title, target: self, action: #selector(changed(_:))); c.frame = NSRect(x: 24, y: y, width: 306, height: 20); back.addSubview(c); return c
    }

    /// Returns 0 cancelled, 1 printed, 2 the user asked for the macOS print dialog.
    func run() -> Int {
        win.titlebarAppearsTransparent = true
        win.titleVisibility = .hidden
        win.isMovableByWindowBackground = true
        win.standardWindowButton(.miniaturizeButton)?.isHidden = true
        win.standardWindowButton(.zoomButton)?.isHidden = true
        win.contentView = back
        back.title = L("Print", "พิมพ์")
        let names = NSPrinter.printerNames
        printer = popup(L("Printer", "เครื่องพิมพ์"), names.isEmpty ? [L("(no printer installed)", "(ยังไม่มีเครื่องพิมพ์)")] : names)
        if let d = NSPrintInfo.shared.printer.name as String?, names.contains(d) { printer.selectItem(withTitle: d) }
        copies = field(L("Copies", "จำนวนชุด"), "1")
        range = popup(L("Pages", "หน้า"), [L("All \(doc.pageCount) pages", "ทั้งหมด \(doc.pageCount) หน้า"), L("Current page (\(current + 1))", "หน้าปัจจุบัน (\(current + 1))"), L("Custom", "กำหนดเอง")])
        custom = field("", "", x: 148, w: 180); custom.placeholderString = L("for example 1-3, 5", "เช่น 1-3, 5")
        subset = popup(L("Subset", "เลือกเฉพาะ"), [L("All pages in range", "ทุกหน้าในช่วง"), L("Odd pages only", "เฉพาะหน้าคี่"), L("Even pages only", "เฉพาะหน้าคู่")])
        perSheet = popup(L("Pages per sheet", "หน้าต่อแผ่น"), ["1", "2", "4", "6", "9", "16"])
        booklet = check(L("Booklet (fold the stack in the middle)", "เย็บเล่มแบบหนังสือ (พับครึ่งทั้งปึก)"))
        duplex = popup(L("Two-sided", "พิมพ์สองหน้า"), [L("Off", "ปิด"), L("Flip on long edge", "กลับด้านตามขอบยาว"), L("Flip on short edge", "กลับด้านตามขอบสั้น")])
        gray = check(L("Print in greyscale", "พิมพ์ขาวดำ"))
        reverse = check(L("Reverse order", "เรียงจากหน้าหลังไปหน้าแรก"))
        border = check(L("Draw a border around each page", "ตีกรอบรอบแต่ละหน้า"))
        back.addSubview(preview)
        preview.doc = doc
        back.buttons(print: { [unowned self] in finish(1) }, cancel: { [unowned self] in finish(0) }, system: { [unowned self] in finish(2) },
                     prev: { [unowned self] in shown = max(0, shown - 1); refreshPreview() }, next: { [unowned self] in shown = min(all.count - 1, shown + 1); refreshPreview() })
        win.onEscape = { [unowned self] in finish(0) }
        let closer = CloseWatcher { [unowned self] in finish(0) }
        win.delegate = closer
        changed(nil)
        win.center()
        if PDFDoc.testMode { afterModal(0.5) { [self] in dialogShots += 1; snapshot(win, to: "/tmp/wpdf/dlg-\(dialogShots).png"); finish(0) } }
        NSApp.runModal(for: win)
        win.delegate = nil
        win.orderOut(nil)
        if result == 1, let data = PrintJob.compose(doc, current: current, o, paper: paper) { PrintJob.send(data, o, window: nil) }
        return result
    }
    private func finish(_ r: Int) { read(); result = r; NSApp.stopModal() }
    private func read() {
        o.printer = printer.titleOfSelectedItem ?? ""
        o.copies = max(1, min(999, Int(copies.stringValue) ?? 1))
        o.range = range.indexOfSelectedItem; o.custom = custom.stringValue
        o.subset = subset.indexOfSelectedItem
        o.perSheet = [1, 2, 4, 6, 9, 16][max(0, perSheet.indexOfSelectedItem)]
        o.booklet = booklet.state == .on
        o.duplex = o.booklet ? 2 : duplex.indexOfSelectedItem          // a booklet is always flipped on the short edge
        o.gray = gray.state == .on; o.reverse = reverse.state == .on; o.border = border.state == .on
    }
    @objc private func changed(_ sender: Any?) {
        read()
        custom.isEnabled = o.range == 2
        perSheet.isEnabled = !o.booklet; duplex.isEnabled = !o.booklet
        paper = PrintJob.paper(for: o.printer)
        all = PrintJob.sheets(PrintJob.pages(count: doc.pageCount, current: current, o), o)
        shown = max(0, min(all.count - 1, shown))
        refreshPreview()
    }
    private func refreshPreview() {
        preview.options = o
        preview.sheet = all.isEmpty ? [] : all[shown]
        preview.sheetSize = all.isEmpty ? paper : PrintJob.sheetSize(doc, all[shown], o, paper: paper)
        preview.needsDisplay = true
        back.status = all.isEmpty ? L("Nothing to print", "ไม่มีหน้าที่จะพิมพ์") : L("Sheet side \(shown + 1) of \(all.count)", "ด้านที่ \(shown + 1) จาก \(all.count)")
        back.needsDisplay = true
    }
}

/// Background, title and buttons of the print dialog, in the app's own style.
final class PrintBack: BtnView {
    var title = "", status = ""
    override var isFlipped: Bool { false }     // the controls are placed bottom-up, like in the other dialogs
    func buttons(print: @escaping () -> Void, cancel: @escaping () -> Void, system: @escaping () -> Void, prev: @escaping () -> Void, next: @escaping () -> Void) {
        let pw = max(96, textWidth(L("Print", "พิมพ์"), Fonts.medium(13)) + 40), cw = max(96, textWidth(L("Cancel", "ยกเลิก"), Fonts.medium(13)) + 40)
        let sw = textWidth(L("macOS print dialog…", "หน้าต่างพิมพ์ของ macOS…"), Fonts.medium(13)) + 32
        btns = [Btn(rect: NSRect(x: bounds.width - 24 - pw, y: 16, width: pw, height: 32), style: .primary, text: L("Print", "พิมพ์"), action: print),
                Btn(rect: NSRect(x: bounds.width - 34 - pw - cw, y: 16, width: cw, height: 32), style: .plain, text: L("Cancel", "ยกเลิก"), action: cancel),
                Btn(rect: NSRect(x: 24, y: 16, width: sw, height: 32), style: .plain, text: L("macOS print dialog…", "หน้าต่างพิมพ์ของ macOS…"), action: system),
                Btn(rect: NSRect(x: 350, y: 16, width: 32, height: 32), style: .icon, icon: "chevron.left", action: prev),
                Btn(rect: NSRect(x: 386, y: 16, width: 32, height: 32), style: .icon, icon: "chevron.right", action: next)]
    }
    override func draw(_ r: NSRect) {
        let t = Theme.current
        t.panel.setFill(); bounds.fill()
        drawText(title, in: NSRect(x: 24, y: bounds.height - 62, width: 300, height: 28), font: Fonts.bold(18), color: t.text)
        t.line.setFill(); NSRect(x: 0, y: 62, width: bounds.width, height: 1).fill()
        drawText(status, in: NSRect(x: 426, y: 16, width: 240, height: 32), font: Fonts.body(13), color: t.muted)
        for (i, b) in btns.enumerated() {
            if b.style == .plain {
                fillRound(b.rect, 7, i == hot ? t.hover : t.surface, border: t.line)
                drawText(b.text, in: b.rect, font: Fonts.medium(13), color: t.text, align: .center)
            } else { draw(b, index: i, theme: t) }
        }
    }
}

extension ViewerWindowController {
    @objc func showPrintDialog(_ sender: Any?) {
        guard let doc = pdfView.document, let t = tab else { return }
        if PrintDialog(doc: doc, current: pageIndex).run() == 2 { t.doc.systemPrint() }
    }
}
