// W-PDFViewer for macOS: native AppKit + PDFKit. No Electron, no web runtime.
// Entry point, application delegate and main menu.
import Cocoa
import PDFKit

/// Picks the English or Thai text from the system language (Thai only when the user's first language is Thai).
let uiThai: Bool = {
    let p = UserDefaults.standard.string(forKey: "language") ?? "system"   // set in Preferences
    return p == "th" || (p != "en" && (Locale.preferredLanguages.first ?? "en").hasPrefix("th"))
}()
func L(_ en: String, _ th: String) -> String {
    uiThai ? th : en
}

final class AppDelegate: NSObject, NSApplicationDelegate {
    private var shotPath: String?

    func applicationDidFinishLaunching(_ note: Notification) {
        Fonts.register()
        // The icon is read from the bundle itself: the system's icon cache can hand back a blank placeholder after a rebuild.
        if let u = Bundle.main.url(forResource: "AppIcon", withExtension: "icns"), let img = NSImage(contentsOf: u) { NSApp.applicationIconImage = img }
        if let saved = UserDefaults.standard.string(forKey: "theme") { NSApp.appearance = NSAppearance(named: saved == "dark" ? .darkAqua : .aqua) }
        NSApp.mainMenu = MainMenu.build()
        let main = ViewerWindowController.shared   // the one window: documents open in it as tabs
        main.showWindow(nil)
        // Test switch: --shot out.png saves a picture of the window and quits.
        let args = CommandLine.arguments
        if let i = args.firstIndex(of: "--shot"), i + 1 < args.count { shotPath = args[i + 1] }
        for a in args.dropFirst() where a.lowercased().hasSuffix(".pdf") {
            NSDocumentController.shared.openDocument(withContentsOf: URL(fileURLWithPath: a), display: true) { _, _, _ in }
        }
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.3) { NSApp.activate(ignoringOtherApps: true) }
        // Test switch: --do "step,step" runs window actions one after another (see runTestStep), before the picture is taken.
        var steps: [String] = []
        if let i = args.firstIndex(of: "--do"), i + 1 < args.count { steps = args[i + 1].split(separator: ",").map(String.init) }
        for (n, step) in steps.enumerated() {
            DispatchQueue.main.asyncAfter(deadline: .now() + 1.2 + Double(n) * 0.7) { main.runTestStep(step) }
        }
        let wait = 1.2 + Double(steps.count) * 0.7
        if shotPath == nil && steps.isEmpty { DispatchQueue.main.asyncAfter(deadline: .now() + 3) { Updater.checkOnLaunch() } }   // not in a test run
        if let p = shotPath {
            DispatchQueue.main.asyncAfter(deadline: .now() + wait + 1.5) { Self.saveShot(to: p) }
            DispatchQueue.main.asyncAfter(deadline: .now() + wait + 3) { exit(0) }   // a test run must never stay open
            DispatchQueue.global().asyncAfter(deadline: .now() + wait + (steps.contains { $0.hasPrefix("appconv") || $0.hasPrefix("osa") || $0.hasPrefix("officetab") } ? 120 : 12)) { exit(0) }   // not even when a dialog blocks the main thread
        }
    }

    func applicationShouldOpenUntitledFile(_ sender: NSApplication) -> Bool { false }
    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows flag: Bool) -> Bool {
        if !flag { ViewerWindowController.shared.showWindow(nil) }
        return false
    }
    func applicationSupportsSecureRestorableState(_ app: NSApplication) -> Bool { true }

    /// Draws the window into a PNG file. Used only by --shot.
    static func saveShot(to path: String) {
        let wc = ViewerWindowController.shared
        // The frame view (parent of the content view, same size) is captured so the window's own close, minimise and zoom buttons show too.
        guard let w = wc.window, let v = w.contentView, let fv = v.superview ?? w.contentView, let rep = fv.bitmapImageRepForCachingDisplay(in: fv.bounds) else { return }
        fv.cacheDisplay(in: fv.bounds, to: rep)
        // PDFView draws its pages on tiled layers that cacheDisplay does not see, so the visible pages are drawn here
        // at the positions PDFView reports. The picture then shows the real layout and the real PDFKit rendering.
        let pv = wc.pdfView
        if !pv.isHidden, let ctx = NSGraphicsContext(bitmapImageRep: rep) {
            NSGraphicsContext.saveGraphicsState()
            NSGraphicsContext.current = ctx
            // The bitmap has its origin at the bottom left; the content view counts from the top.
            let flip = { (r: NSRect) -> NSRect in NSRect(x: r.minX, y: v.bounds.height - r.maxY, width: r.width, height: r.height) }
            NSGraphicsContext.saveGraphicsState()
            NSBezierPath(rect: flip(pv.frame)).addClip()
            for page in pv.visiblePages {
                let r = pv.convert(pv.convert(page.bounds(for: pv.displayBox), from: page), to: v)
                let img = page.thumbnail(of: NSSize(width: r.width * 2, height: r.height * 2), for: pv.displayBox)
                img.draw(in: flip(r))
            }
            NSGraphicsContext.restoreGraphicsState()
            // The edit frames, the selection and the typing box live in a layer over the page: drawn again on top of the pages.
            let over = wc.overlay
            if !over.isHidden, let orep = over.bitmapImageRepForCachingDisplay(in: over.bounds) {
                over.cacheDisplay(in: over.bounds, to: orep)
                orep.draw(in: flip(over.frame), from: .zero, operation: .sourceOver, fraction: 1, respectFlipped: false, hints: nil)
            }
            // The floating tool strip lies over the page, so it is drawn again on top.
            let strip = wc.strip
            if let srep = strip.bitmapImageRepForCachingDisplay(in: strip.bounds) {
                strip.cacheDisplay(in: strip.bounds, to: srep)
                srep.draw(in: flip(strip.frame))
            }
            NSGraphicsContext.restoreGraphicsState()
        }
        if let data = rep.representation(using: .png, properties: [:]) { try? data.write(to: URL(fileURLWithPath: path)) }
    }
}

enum MainMenu {
    private static func item(_ title: String, _ action: Selector?, _ key: String = "", _ mods: NSEvent.ModifierFlags = .command) -> NSMenuItem {
        let it = NSMenuItem(title: title, action: action, keyEquivalent: key)
        it.keyEquivalentModifierMask = mods
        return it
    }
    private static func menu(_ title: String, _ items: [NSMenuItem]) -> NSMenuItem {
        let top = NSMenuItem(title: title, action: nil, keyEquivalent: "")
        let m = NSMenu(title: title)
        items.forEach { m.addItem($0) }
        top.submenu = m
        return top
    }

    static func build() -> NSMenu {
        let main = NSMenu()
        let name = "W-PDFViewer"
        main.addItem(menu(name, [
            item(L("About \(name)", "เกี่ยวกับ \(name)"), #selector(NSApplication.orderFrontStandardAboutPanel(_:))),
            item(L("Check for Updates…", "ตรวจหารุ่นใหม่…"), #selector(AppDelegate.checkForUpdates(_:))),
            .separator(),
            item(L("Preferences…", "การตั้งค่า…"), #selector(ViewerWindowController.showPreferences(_:)), ","),
            item(L("Save as W-PDF in Print Dialogs", "Save as W-PDF ในหน้าต่างพิมพ์"), #selector(ViewerWindowController.togglePrintService(_:))),
            item(L("W-PDF Tab in Word, Excel and PowerPoint", "แท็บ W-PDF ใน Word, Excel และ PowerPoint"), #selector(ViewerWindowController.toggleOfficeTab(_:))),
            .separator(),
            item(L("Hide \(name)", "ซ่อน \(name)"), #selector(NSApplication.hide(_:)), "h"),
            item(L("Hide Others", "ซ่อนแอปอื่น"), #selector(NSApplication.hideOtherApplications(_:)), "h", [.command, .option]),
            item(L("Show All", "แสดงทั้งหมด"), #selector(NSApplication.unhideAllApplications(_:))),
            .separator(),
            item(L("Quit \(name)", "ออกจาก \(name)"), #selector(NSApplication.terminate(_:)), "q")]))

        // The system fills this submenu with recent documents once it carries the standard menu name.
        let recent = NSMenu(title: L("Open Recent", "เปิดไฟล์ล่าสุด"))
        recent.perform(NSSelectorFromString("_setMenuName:"), with: "NSRecentDocumentsMenu")
        recent.addItem(item(L("Clear Menu", "ล้างรายการ"), #selector(NSDocumentController.clearRecentDocuments(_:))))
        let recentItem = NSMenuItem(title: recent.title, action: nil, keyEquivalent: "")
        recentItem.submenu = recent
        main.addItem(menu(L("File", "ไฟล์"), [
            item(L("Open…", "เปิด…"), #selector(NSDocumentController.openDocument(_:)), "o"),
            recentItem,
            .separator(),
            item(L("Close Tab", "ปิดแท็บ"), #selector(ViewerWindowController.closeCurrentTab(_:)), "w"),
            item(L("Save", "บันทึก"), #selector(NSDocument.save(_:)), "s"),
            item(L("Save As…", "บันทึกเป็น…"), #selector(NSDocument.saveAs(_:)), "s", [.command, .shift]),
            .separator(),
            item(L("Print…", "พิมพ์…"), #selector(NSDocument.printDocument(_:)), "p"),
            .separator(),
            item(L("Properties…", "คุณสมบัติเอกสาร…"), #selector(ViewerWindowController.showProperties(_:)), "d")]))

        main.addItem(menu(L("Edit", "แก้ไข"), [
            item(L("Undo", "เลิกทำ"), Selector(("undo:")), "z"),
            item(L("Redo", "ทำซ้ำ"), Selector(("redo:")), "z", [.command, .shift]),
            .separator(),
            item(L("Copy", "คัดลอก"), #selector(NSText.copy(_:)), "c"),
            item(L("Select All", "เลือกทั้งหมด"), #selector(NSText.selectAll(_:)), "a"),
            .separator(),
            item(L("Find…", "ค้นหา…"), #selector(ViewerWindowController.focusSearch(_:)), "f"),
            item(L("Find Next", "ค้นหาถัดไป"), #selector(ViewerWindowController.findNext(_:)), "g"),
            item(L("Find Previous", "ค้นหาก่อนหน้า"), #selector(ViewerWindowController.findPrevious(_:)), "g", [.command, .shift]),
            .separator(),
            item(L("Highlight Selection", "ไฮไลต์ข้อความที่เลือก"), #selector(ViewerWindowController.highlightSelection(_:)), "h", [.command, .control]),
            item(L("Underline Selection", "ขีดเส้นใต้ข้อความที่เลือก"), #selector(ViewerWindowController.underlineSelection(_:)), "u", [.command, .control]),
            item(L("Strike Through Selection", "ขีดฆ่าข้อความที่เลือก"), #selector(ViewerWindowController.strikeSelection(_:))),
            item(L("Add Note…", "เพิ่มโน้ต…"), #selector(ViewerWindowController.addNote(_:)), "n", [.command, .control]),
            item(L("Add Text…", "เพิ่มข้อความ…"), #selector(ViewerWindowController.addTextBox(_:)), "t", [.command, .control]),
            item(L("Remove Annotations on This Page", "ลบ comment ในหน้านี้"), #selector(ViewerWindowController.removeAnnotationsOnPage(_:)))]))

        main.addItem(menu(L("View", "มุมมอง"), [
            item(L("Tools Pane", "แผงเครื่องมือ"), #selector(ViewerWindowController.togglePane), "s", [.command, .control]),
            item(L("Organize Pages", "จัดการหน้าแบบกริด"), #selector(ViewerWindowController.toggleGrid(_:)), "g", [.command, .shift, .option]),
            item(L("Thumbnails", "ภาพย่อหน้า"), #selector(ViewerWindowController.showThumbnails(_:)), "1", [.command, .option]),
            item(L("Bookmarks", "Bookmarks"), #selector(ViewerWindowController.showBookmarks(_:)), "2", [.command, .option]),
            .separator(),
            item(L("Zoom In", "ขยาย"), #selector(ViewerWindowController.zoomIn(_:)), "+"),
            item(L("Zoom Out", "ย่อ"), #selector(ViewerWindowController.zoomOut(_:)), "-"),
            item(L("Actual Size", "ขนาดจริง 100%"), #selector(ViewerWindowController.actualSize(_:)), "0"),
            item(L("Fit Width", "พอดีความกว้าง"), #selector(ViewerWindowController.fitWidth(_:)), "9"),
            item(L("Fit Page", "พอดีทั้งหน้า"), #selector(ViewerWindowController.fitPage(_:)), "8"),
            .separator(),
            item(L("Single Page", "หน้าเดียว"), #selector(ViewerWindowController.modeSingle(_:))),
            item(L("Two Pages", "สองหน้า"), #selector(ViewerWindowController.modeTwo(_:))),
            item(L("Book (Cover Page Alone)", "แบบหนังสือ (หน้าปกเดี่ยว)"), #selector(ViewerWindowController.modeBook(_:))),
            item(L("Continuous Scrolling", "เลื่อนหน้าต่อเนื่อง"), #selector(ViewerWindowController.toggleContinuous(_:))),
            .separator(),
            item(L("Enter Full Screen", "เต็มจอ"), #selector(NSWindow.toggleFullScreen(_:)), "f", [.command, .control])]))

        main.addItem(menu(L("Go", "ไปที่"), [
            item(L("Next Page", "หน้าถัดไป"), #selector(ViewerWindowController.nextPage(_:)), String(Character(UnicodeScalar(NSRightArrowFunctionKey)!)), [.command]),
            item(L("Previous Page", "หน้าก่อนหน้า"), #selector(ViewerWindowController.previousPage(_:)), String(Character(UnicodeScalar(NSLeftArrowFunctionKey)!)), [.command]),
            item(L("First Page", "หน้าแรก"), #selector(ViewerWindowController.firstPage(_:)), String(Character(UnicodeScalar(NSUpArrowFunctionKey)!)), [.command]),
            item(L("Last Page", "หน้าสุดท้าย"), #selector(ViewerWindowController.lastPage(_:)), String(Character(UnicodeScalar(NSDownArrowFunctionKey)!)), [.command]),
            .separator(),
            item(L("Back", "ย้อนกลับ"), #selector(ViewerWindowController.goBack(_:)), "["),
            item(L("Forward", "ไปข้างหน้า"), #selector(ViewerWindowController.goForward(_:)), "]"),
            item(L("Go to Page…", "ไปที่หน้า…"), #selector(ViewerWindowController.focusPageField(_:)), "g", [.command, .option])]))

        main.addItem(menu(L("Tools", "เครื่องมือ"), [
            item(L("Rotate Right", "หมุนขวา"), #selector(ViewerWindowController.rotateRight(_:)), "r"),
            item(L("Rotate Left", "หมุนซ้าย"), #selector(ViewerWindowController.rotateLeft(_:)), "l"),
            item(L("Delete This Page", "ลบหน้านี้"), #selector(ViewerWindowController.deletePage(_:))),
            item(L("Extract This Page…", "แยกหน้านี้เป็นไฟล์ใหม่…"), #selector(ViewerWindowController.extractPage(_:))),
            item(L("Insert Files After This Page…", "แทรกไฟล์ต่อจากหน้านี้…"), #selector(ViewerWindowController.insertFiles(_:))),
            item(L("Crop Pages…", "ครอบตัดหน้า…"), #selector(ViewerWindowController.cropPages(_:))),
            .separator(),
            item(L("Combine Files…", "รวมไฟล์เป็น PDF เดียว…"), #selector(ViewerWindowController.combineFiles(_:))),
            item(L("Split PDF…", "แยกไฟล์ PDF…"), #selector(ViewerWindowController.splitDocument(_:))),
            item(L("Compare with Another File…", "เปรียบเทียบกับไฟล์อื่น…"), #selector(ViewerWindowController.compareFiles(_:))),
            .separator(),
            item(L("Protect with Password…", "ใส่รหัสผ่าน…"), #selector(ViewerWindowController.protectWithPassword(_:))),
            item(L("Reduce File Size…", "ลดขนาดไฟล์…"), #selector(ViewerWindowController.reduceFileSize(_:))),
            item(L("Digital Signatures…", "ลายเซ็นดิจิทัล…"), #selector(ViewerWindowController.showSignatures(_:)))]))

        let window = menu(L("Window", "หน้าต่าง"), [
            item(L("Minimize", "ย่อหน้าต่าง"), #selector(NSWindow.performMiniaturize(_:)), "m"),
            item(L("Zoom", "ขยายหน้าต่าง"), #selector(NSWindow.performZoom(_:))),
            .separator(),
            item(L("Next Tab", "แท็บถัดไป"), #selector(ViewerWindowController.nextTab(_:)), "\t", [.control])])
        main.addItem(window)
        NSApp.windowsMenu = window.submenu
        return main
    }
}

// Test switches read before anything opens: AppKit opens a file given on the command line before the app delegate runs.
// --password pw opens protected files without asking; --shot marks a test run, which never shows a password dialog.
if let i = CommandLine.arguments.firstIndex(of: "--password"), i + 1 < CommandLine.arguments.count { PDFDoc.testPassword = CommandLine.arguments[i + 1] }
PDFDoc.testMode = CommandLine.arguments.contains("--shot")

let app = NSApplication.shared
let delegate = AppDelegate()
app.delegate = delegate
app.setActivationPolicy(.regular)
app.run()
