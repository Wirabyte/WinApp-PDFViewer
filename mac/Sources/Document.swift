// One open PDF file. NSDocument gives Open, Open Recent, Save and printing for free.
import Cocoa
import PDFKit

@objc(PDFDoc) final class PDFDoc: NSDocument {
    var pdf: PDFDocument?
    var savePassword: String?   // set by Protect with Password: the file is encrypted with it on save
    static var testPassword: String?
    static var testMode = false

    override class var autosavesInPlace: Bool { false }

    override func read(from url: URL, ofType typeName: String) throws {
        // PDFDocument(url:) reads pages on demand, so even large files open at once.
        guard let d = PDFDocument(url: url) else {
            throw NSError(domain: NSCocoaErrorDomain, code: NSFileReadCorruptFileError,
                          userInfo: [NSLocalizedDescriptionKey: L("This file is not a valid PDF, or it is damaged.", "ไฟล์นี้ไม่ใช่ PDF ที่ถูกต้อง หรือไฟล์เสียหาย")])
        }
        // A protected file is unlocked before any window exists. (PDFKit's thumbnail view crashes when a document
        // changes from locked to unlocked while it is shown.) The password is kept so a later save stays protected.
        if d.isLocked {
            var password = Self.testPassword
            var open = password.map { d.unlock(withPassword: $0) } ?? false
            while !open {
                if Self.testMode { throw NSError(domain: NSCocoaErrorDomain, code: NSUserCancelledError) }
                guard let typed = promptText(L("This file is protected", "ไฟล์นี้มีรหัสผ่าน"),
                                             L("Enter the password to open \(url.lastPathComponent).", "กรอกรหัสผ่านเพื่อเปิด \(url.lastPathComponent)"),
                                             secure: true, ok: L("Open", "เปิด")) else {
                    throw NSError(domain: NSCocoaErrorDomain, code: NSUserCancelledError)
                }
                password = typed
                open = d.unlock(withPassword: typed)
            }
            savePassword = password
        }
        pdf = d
    }

    override func write(to url: URL, ofType typeName: String) throws {
        var options: [PDFDocumentWriteOption: Any] = [:]
        if let pw = savePassword, !pw.isEmpty { options[.userPasswordOption] = pw; options[.ownerPasswordOption] = pw }
        var ok = false
        if let pdf {
            let wc = ViewerWindowController.shared
            // Text added or changed with the edit tools is written into the page content first (see flattenedData).
            if let flat = wc.flattenedData(of: pdf) {
                if options.isEmpty { ok = (try? flat.write(to: url, options: .atomic)) != nil }
                else if let d = PDFDocument(data: flat) { ok = d.write(to: url, withOptions: options) }
            }
            if !ok { wc.withoutToolMarks { ok = pdf.write(to: url, withOptions: options) } }
        }
        guard ok else {
            throw NSError(domain: NSCocoaErrorDomain, code: NSFileWriteUnknownError,
                          userInfo: [NSLocalizedDescriptionKey: L("The file could not be saved.", "บันทึกไฟล์ไม่สำเร็จ")])
        }
        // PDFKit leaves a dead copy of the loaded file inside what it writes. Drop it, after checking the result still opens.
        if let raw = try? Data(contentsOf: url), let clean = Shrinker.shrink(raw, recompress: false), clean.count < raw.count, let check = PDFDocument(data: clean) {
            if check.isLocked, let pw = savePassword { _ = check.unlock(withPassword: pw) }
            if !check.isLocked, check.pageCount == pdf?.pageCount { try? clean.write(to: url, options: .atomic) }
        }
    }

    // Every document is a tab of the one application window, so it has no window controller of its own.
    override func makeWindowControllers() {}
    override func showWindows() { ViewerWindowController.shared.open(self) }
    override var windowForSheet: NSWindow? { ViewerWindowController.shared.window }
    override func close() {
        super.close()
        ViewerWindowController.shared.removed(self)
    }
    override func updateChangeCount(_ change: NSDocument.ChangeType) {
        super.updateChangeCount(change)
        ViewerWindowController.shared.refreshChrome()   // the tab shows a star while there are unsaved changes
    }

    /// Print opens the app's own print dialog; from there the user can still ask for the macOS one.
    override func printDocument(_ sender: Any?) { ViewerWindowController.shared.showPrintDialog(sender) }
    func systemPrint() { super.printDocument(nil) }

    override func printOperation(withSettings printSettings: [NSPrintInfo.AttributeKey: Any]) throws -> NSPrintOperation {
        let info = printInfo.copy() as! NSPrintInfo
        for (k, v) in printSettings { info.dictionary()[k] = v }
        guard let op = pdf?.printOperation(for: info, scalingMode: .pageScaleDownToFit, autoRotate: true) else {
            throw NSError(domain: NSCocoaErrorDomain, code: NSFeatureUnsupportedError)
        }
        return op
    }
}
