// The W-PDF tab inside Word, Excel and PowerPoint, the Mac counterpart of the Windows Office add-in (native/src/addin.cpp).
// Office for Mac has no COM add-ins. A ribbon tab comes from a template with customUI XML that Office loads from its Startup
// folder, and its buttons call VBA, which hands over to an AppleScript file in ~/Library/Application Scripts/<app>/ (the one
// place a sandboxed Office app may run a script from). The templates are built by mac/tools/make_addins.py and travel in the
// app bundle (Resources/Office/en and th); installing means copying three files per Office app.
import Cocoa

extension ViewerWindowController {
    struct OfficeApp { let id: String, name: String, folder: String, file: String }
    static let officeApps = [OfficeApp(id: "com.microsoft.Word", name: "Word", folder: "Word", file: "W-PDF.dotm"),
                             OfficeApp(id: "com.microsoft.Excel", name: "Excel", folder: "Excel", file: "W-PDF.xlam"),
                             OfficeApp(id: "com.microsoft.Powerpoint", name: "PowerPoint", folder: "PowerPoint", file: "W-PDF.ppam")]

    private static var home: URL { FileManager.default.homeDirectoryForCurrentUser }
    private static var officeStartup: URL { home.appendingPathComponent("Library/Group Containers/UBF8T346G9.Office/User Content.localized/Startup.localized") }
    private static func officeScript(_ app: OfficeApp) -> URL { home.appendingPathComponent("Library/Application Scripts/\(app.id)/WPDFViewer.scpt") }
    private static var officeResources: URL? { Bundle.main.resourceURL?.appendingPathComponent("Office") }

    /// Why the last installation failed, for the log of a test run.
    static var officeProblem = ""

    /// The script file is the marker: unlike Office's own folders it is always readable for this app.
    static var officeTabInstalled: Bool { officeApps.contains { FileManager.default.fileExists(atPath: officeScript($0).path) } }

    /// Office's folders are closed to other apps: macOS answers "Operation not permitted", also when the Finder is asked to copy
    /// on this app's behalf. The way macOS offers is the user's own choice of the folder in an open panel, so that is asked once
    /// per run when a first write is refused.
    private static func canWrite(_ dir: URL) -> Bool {
        let probe = dir.appendingPathComponent(".wpdf-probe")
        guard (try? Data().write(to: probe)) != nil else { return false }
        try? FileManager.default.removeItem(at: probe)
        return true
    }
    private static func startupAccess() -> Bool {
        if canWrite(officeStartup) { return true }
        let p = NSOpenPanel()
        p.canChooseDirectories = true; p.canChooseFiles = false; p.allowsMultipleSelection = false; p.showsHiddenFiles = true
        p.directoryURL = officeStartup
        p.message = L("Office keeps its add-ins in this Startup folder. Press \"Use This Folder\" to let W-PDFViewer put the W-PDF tab there.",
                      "Office เก็บ add-in ไว้ในโฟลเดอร์ Startup นี้ กด \"ใช้โฟลเดอร์นี้\" เพื่ออนุญาตให้ W-PDFViewer วางแท็บ W-PDF ลงไป")
        p.prompt = L("Use This Folder", "ใช้โฟลเดอร์นี้")
        guard p.runModal() == .OK, let u = p.url else { officeProblem += "folder not chosen. "; return false }
        if u.standardizedFileURL.path != officeStartup.standardizedFileURL.path { officeProblem += "other folder chosen: \(u.path). " }
        let ok = canWrite(officeStartup)
        if !ok { officeProblem += "still no access after the choice. " }
        return ok
    }
    private static func place(_ src: URL, in dir: URL) -> Bool {
        let fm = FileManager.default, dst = dir.appendingPathComponent(src.lastPathComponent)
        try? fm.createDirectory(at: dir, withIntermediateDirectories: true)
        try? fm.removeItem(at: dst)
        do { try fm.copyItem(at: src, to: dst); return true } catch { officeProblem += "copy: \(error.localizedDescription) "; return false }
    }

    /// Adds or removes the tab for every Office app that is installed. Returns the names it worked for and the ones it failed for.
    @discardableResult static func setOfficeTab(installed: Bool) -> (done: [String], failed: [String]) {
        let fm = FileManager.default
        var done: [String] = [], failed: [String] = []
        guard let res = officeResources, var text = try? String(contentsOf: res.appendingPathComponent("WPDFViewer.applescript"), encoding: .utf8) else { return ([], officeApps.map(\.name)) }
        for (token, value) in ["%NODOC%": L("Open a document first.", "กรุณาเปิดเอกสารก่อน"), "%FAILED%": L("Could not create the PDF.", "สร้าง PDF ไม่สำเร็จ"),
                               "%PROMPT%": L("Save as PDF (W-PDFViewer)", "บันทึกเป็น PDF (W-PDFViewer)")] { text = text.replacingOccurrences(of: token, with: value) }
        let source = fm.temporaryDirectory.appendingPathComponent("WPDFViewer.applescript")
        let present = officeApps.filter { NSWorkspace.shared.urlForApplication(withBundleIdentifier: $0.id) != nil }
        officeProblem = ""
        guard !present.isEmpty else { return ([], []) }
        let access = startupAccess()
        for app in present {
            let script = officeScript(app), template = officeStartup.appendingPathComponent(app.folder).appendingPathComponent(app.file)
            if !installed {
                // Without the script the buttons do nothing, so removing it is enough even when the template has to stay.
                try? fm.removeItem(at: script)
                if access { try? fm.removeItem(at: template) }
                done.append(app.name)
                continue
            }
            guard access else { failed.append(app.name); continue }
            var ok = false
            do {
                try fm.createDirectory(at: script.deletingLastPathComponent(), withIntermediateDirectories: true)
                try text.write(to: source, atomically: true, encoding: .utf8)
                let p = Process()
                p.executableURL = URL(fileURLWithPath: "/usr/bin/osacompile")
                p.arguments = ["-o", script.path, source.path]
                try p.run(); p.waitUntilExit()
                ok = p.terminationStatus == 0
                if !ok { officeProblem += "osacompile \(p.terminationStatus). " }
            } catch { ok = false; officeProblem += "script: \(error.localizedDescription). " }
            ok = ok && place(res.appendingPathComponent(uiThai ? "th" : "en").appendingPathComponent(app.file), in: template.deletingLastPathComponent())
            if ok { done.append(app.name) } else { try? fm.removeItem(at: script); failed.append(app.name) }
        }
        try? fm.removeItem(at: source)
        return (done, failed)
    }

    @objc func toggleOfficeTab(_ sender: Any?) {
        let on = !Self.officeTabInstalled
        let r = Self.setOfficeTab(installed: on)
        let a = NSAlert()
        if r.done.isEmpty && r.failed.isEmpty {
            a.messageText = L("Microsoft Office was not found", "ไม่พบ Microsoft Office")
            a.informativeText = L("The W-PDF tab needs Word, Excel or PowerPoint in the Applications folder.", "แท็บ W-PDF ต้องมี Word, Excel หรือ PowerPoint ในโฟลเดอร์ Applications")
        } else if !on {
            a.messageText = L("The W-PDF tab was removed", "นำแท็บ W-PDF ออกแล้ว")
            a.informativeText = L("Quit and reopen the Office apps to see the change.", "ปิดแล้วเปิดแอป Office ใหม่เพื่อให้มีผล")
        } else {
            a.messageText = r.done.isEmpty ? L("Could not add the W-PDF tab", "เพิ่มแท็บ W-PDF ไม่สำเร็จ") : L("The W-PDF tab was added to ", "เพิ่มแท็บ W-PDF ใน ") + r.done.joined(separator: ", ") + L("", " แล้ว")
            var info = r.done.isEmpty ? "" : L("Quit and reopen the Office apps. The W-PDF tab has Create PDF, Save as PDF only, Create and Attach to Email and Open W-PDFViewer.",
                                             "ปิดแล้วเปิดแอป Office ใหม่ แท็บ W-PDF มีปุ่ม สร้าง PDF, บันทึกเป็น PDF อย่างเดียว, สร้างและแนบอีเมล และ เปิด W-PDFViewer")
            if !r.failed.isEmpty { info += (info.isEmpty ? "" : "\n\n") + L("Not added for: ", "เพิ่มไม่สำเร็จสำหรับ: ") + r.failed.joined(separator: ", ") + L(". Try again and press \"Use This Folder\" when the Startup folder of Office is shown.", " ลองอีกครั้งแล้วกด \"ใช้โฟลเดอร์นี้\" เมื่อโฟลเดอร์ Startup ของ Office แสดงขึ้นมา") }
            a.informativeText = info
        }
        runAlert(a)
    }
}
