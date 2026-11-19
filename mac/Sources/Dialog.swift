// Dialogs in the app's own look. Every dialog of the app is described as an NSAlert (title, text, an optional view with
// controls, buttons) and shown through runAlert, which draws it here with the theme colours and fonts instead of
// letting macOS draw a standard alert.
import Cocoa

final class DialogWindow: NSPanel {
    override var canBecomeKey: Bool { true }
    var onEscape: (() -> Void)?
    override func cancelOperation(_ sender: Any?) { onEscape?() }
}

final class DialogView: BtnView {
    var title = "", info = ""
    var titleRect = NSRect.zero, infoRect = NSRect.zero
    private func paragraph(_ font: NSFont, _ color: NSColor) -> [NSAttributedString.Key: Any] {
        let p = NSMutableParagraphStyle()
        p.lineBreakMode = .byWordWrapping
        return [.font: font, .foregroundColor: color, .paragraphStyle: p]
    }
    static func height(_ s: String, _ font: NSFont, width: CGFloat) -> CGFloat {
        s.isEmpty ? 0 : ceil((s as NSString).boundingRect(with: NSSize(width: width, height: 4000), options: [.usesLineFragmentOrigin], attributes: [.font: font]).height)
    }
    override func draw(_ r: NSRect) {
        let t = Theme.current
        t.panel.setFill(); bounds.fill()
        (title as NSString).draw(with: titleRect, options: [.usesLineFragmentOrigin], attributes: paragraph(Fonts.bold(16), t.text))
        (info as NSString).draw(with: infoRect, options: [.usesLineFragmentOrigin], attributes: paragraph(Fonts.body(13), t.muted))
        t.line.setFill(); NSRect(x: 0, y: bounds.height - 62, width: bounds.width, height: 1).fill()
        for (i, b) in btns.enumerated() {
            if b.style == .plain {   // secondary button: an outlined box with centred text
                fillRound(b.rect, 7, i == hot ? t.hover : t.surface, border: t.line)
                drawText(b.text, in: b.rect, font: Fonts.medium(13), color: t.text, align: .center)
            } else { draw(b, index: i, theme: t) }
        }
    }
}

enum ThemedAlert {
    static func run(_ a: NSAlert) -> NSApplication.ModalResponse {
        let titles = a.buttons.isEmpty ? [L("OK", "ตกลง")] : a.buttons.map { $0.title }
        let acc = a.accessoryView
        let pad: CGFloat = 24
        let width = max(440, (acc?.frame.width ?? 0) + pad * 2)
        let textW = width - pad * 2
        let titleH = DialogView.height(a.messageText, Fonts.bold(16), width: textW)
        let infoH = DialogView.height(a.informativeText, Fonts.body(13), width: textW)
        let accH = acc?.frame.height ?? 0
        var y: CGFloat = 40                                   // room for the window buttons row
        let view = DialogView(frame: .zero)
        view.title = a.messageText; view.info = a.informativeText
        view.titleRect = NSRect(x: pad, y: y, width: textW, height: titleH); y += titleH + (titleH > 0 ? 8 : 0)
        view.infoRect = NSRect(x: pad, y: y, width: textW, height: infoH); y += infoH + (infoH > 0 ? 14 : 6)
        let accY = y
        y += accH + (accH > 0 ? 18 : 0)
        let height = y + 62
        view.frame = NSRect(x: 0, y: 0, width: width, height: height)

        let win = DialogWindow(contentRect: view.frame, styleMask: [.titled, .closable, .fullSizeContentView], backing: .buffered, defer: false)
        win.titlebarAppearsTransparent = true
        win.titleVisibility = .hidden
        win.isMovableByWindowBackground = true
        win.standardWindowButton(.miniaturizeButton)?.isHidden = true
        win.standardWindowButton(.zoomButton)?.isHidden = true
        win.contentView = view
        if let acc {
            acc.removeFromSuperview()
            let host = FlippedHost(frame: NSRect(x: pad, y: accY, width: acc.frame.width, height: accH))
            acc.setFrameOrigin(.zero)
            host.addSubview(acc)
            view.addSubview(host)
        }
        var result = NSApplication.ModalResponse.alertFirstButtonReturn
        func finish(_ i: Int) { result = NSApplication.ModalResponse(rawValue: NSApplication.ModalResponse.alertFirstButtonReturn.rawValue + i); NSApp.stopModal() }
        var x = width - pad
        for (i, title) in titles.enumerated() {
            let w = max(88, textWidth(title, Fonts.medium(13)) + 36)
            x -= w
            view.btns.append(Btn(rect: NSRect(x: x, y: height - 47, width: w, height: 32), style: i == 0 ? .primary : .plain, text: title, action: { finish(i) }))
            x -= 10
        }
        // Return presses the first button, Escape the last one (when there is more than one) or closes.
        let press = ActionTarget { finish(0) }
        let key = NSButton(title: "", target: press, action: #selector(ActionTarget.fire(_:)))
        key.frame = NSRect(x: -200, y: -200, width: 10, height: 10)   // not visible: it only carries the Return key
        key.keyEquivalent = "\r"
        view.addSubview(key)
        win.onEscape = { finish(max(0, titles.count - 1)) }
        let closer = CloseWatcher { finish(max(0, titles.count - 1)) }
        win.delegate = closer
        if let first = a.window.initialFirstResponder { win.initialFirstResponder = first }
        win.center()
        if PDFDoc.testMode {
            afterModal(0.4) {
                dialogShots += 1
                snapshot(win, to: "/tmp/wpdf/dlg-\(dialogShots).png")
                finish(0)
            }
        }
        NSApp.runModal(for: win)
        win.delegate = nil
        // The controls go back to no window, but stay alive: the caller reads their values after this returns.
        acc?.removeFromSuperview()
        win.orderOut(nil)
        return result
    }
}

/// Holds an accessory view whose own coordinates start at the bottom, inside the top-down dialog view.
final class FlippedHost: NSView {}

final class ActionTarget: NSObject {
    let run: () -> Void
    init(_ f: @escaping () -> Void) { run = f }
    @objc func fire(_ sender: Any?) { run() }
}

final class CloseWatcher: NSObject, NSWindowDelegate {
    let closed: () -> Void
    init(_ f: @escaping () -> Void) { closed = f }
    func windowShouldClose(_ sender: NSWindow) -> Bool { closed(); return false }
}
