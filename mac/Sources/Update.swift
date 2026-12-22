// Looks for a newer release on GitHub. The app is not signed with an Apple Developer ID, so it does not
// replace itself: it tells the user and opens the download page.
import Cocoa

enum Updater {
    // GitHub answers releases/latest with a redirect to releases/tag/v<version>, so the version is read from
    // the address the request ends at. No API call (no rate limit) and no JSON.
    static let page = URL(string: "https://github.com/Wirabyte/WinApp-PDFViewer/releases/latest")!
    static let image = URL(string: "https://github.com/Wirabyte/WinApp-PDFViewer/releases/latest/download/W-PDFViewer-macOS.dmg")!
    private static var busy = false

    static var current: String { Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "0" }
    private static var today: Int { Int(Date().timeIntervalSince1970 / 86400) }

    /// Once a day when the app starts, unless switched off with: defaults write <bundle id> autoUpdate -bool false
    static func checkOnLaunch() {
        let d = UserDefaults.standard
        if d.object(forKey: "autoUpdate") != nil && !d.bool(forKey: "autoUpdate") { return }
        if d.integer(forKey: "updateDay") == today { return }
        check(manual: false)
    }

    private static func head(_ url: URL, done: @escaping (HTTPURLResponse?) -> Void) {
        var req = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 15)
        req.httpMethod = "HEAD"
        URLSession.shared.dataTask(with: req) { _, resp, _ in done(resp as? HTTPURLResponse) }.resume()
    }

    /// manual: the user chose Check for Updates, so every outcome is reported.
    static func check(manual: Bool) {
        if busy { return }
        busy = true
        head(page) { resp in
            var found: String?
            if let u = resp?.url, u.pathComponents.count >= 2, u.pathComponents[u.pathComponents.count - 2] == "tag" {
                var v = u.lastPathComponent
                if v.hasPrefix("v") || v.hasPrefix("V") { v.removeFirst() }
                if !v.isEmpty, v.count <= 20, v.allSatisfy({ ("0"..."9").contains($0) || $0 == "." }) { found = v }
            }
            guard let v = found, v.compare(current, options: .numeric) == .orderedDescending else {
                DispatchQueue.main.async { busy = false; report(found, hasImage: false, manual: manual) }
                return
            }
            // A release can be for Windows only: it counts for the Mac only when it carries the disk image.
            head(image) { r in
                DispatchQueue.main.async { busy = false; report(v, hasImage: r?.statusCode == 200, manual: manual) }
            }
        }
    }

    private static func say(_ text: String) {
        let a = NSAlert()
        a.messageText = "W-PDFViewer"
        a.informativeText = text
        a.runModal()
    }

    private static func report(_ found: String?, hasImage: Bool, manual: Bool) {
        let d = UserDefaults.standard
        guard let v = found else {
            if manual { say(L("Could not check for updates. Check your internet connection and try again.", "ตรวจหารุ่นใหม่ไม่สำเร็จ กรุณาตรวจการเชื่อมต่ออินเทอร์เน็ตแล้วลองอีกครั้ง")) }
            return
        }
        d.set(today, forKey: "updateDay")
        guard hasImage else {
            if manual { say(L("You have the latest version: \(current)", "คุณใช้รุ่นล่าสุดอยู่แล้ว: \(current)")) }
            return
        }
        if !manual && (d.string(forKey: "updateSkip") == v || NSApp.modalWindow != nil) { return }   // answered Not Now before, or a dialog is open
        let a = NSAlert()
        a.messageText = L("A new version of W-PDFViewer is available: \(v)", "มี W-PDFViewer รุ่นใหม่: \(v)")
        a.informativeText = L("Your version: \(current)\n\nOpen the download page?", "รุ่นที่ใช้อยู่: \(current)\n\nต้องการเปิดหน้าดาวน์โหลดหรือไม่?")
        a.addButton(withTitle: L("Open Download Page", "เปิดหน้าดาวน์โหลด"))
        a.addButton(withTitle: L("Not Now", "ไว้ทีหลัง"))
        if a.runModal() == .alertFirstButtonReturn { NSWorkspace.shared.open(page) }
        else if !manual { d.set(v, forKey: "updateSkip") }
    }
}

extension AppDelegate {
    @objc func checkForUpdates(_ sender: Any?) { Updater.check(manual: true) }
}
