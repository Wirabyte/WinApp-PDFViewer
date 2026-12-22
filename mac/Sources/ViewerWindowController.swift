// The one application window. Its look follows the Windows app: a row with Menu, document tabs and Create;
// a row of mode tabs with the find box; the tools pane on the left; a floating tool strip over the page;
// an icon rail on the right with the page number; a status bar with the zoom slider.
// Everything except the PDF view, the thumbnail and bookmark lists and two text boxes is drawn by ChromeView.
import Cocoa
import PDFKit

/// One open document and the view state it had when it was last shown.
final class Tab {
    let doc: PDFDoc
    var scale: CGFloat = 1, auto = true
    var mode: PDFDisplayMode = .singlePageContinuous
    var book = false
    var dest: PDFDestination?
    var outline: PDFOutline?
    var fromContents = false, outlineLoaded = false
    var diskSeen: Date?, diskSkip: Date?   // file date seen on the last check / a changed file that was looked at and not loaded
    init(_ d: PDFDoc) {
        doc = d
        auto = Prefs.zoom != 2
        book = Prefs.layout == 2
        mode = Prefs.layout > 0 ? (Prefs.continuous ? .twoUpContinuous : .twoUp) : (Prefs.continuous ? .singlePageContinuous : .singlePage)
    }
}

enum BtnStyle { case plain, docTab, modeTab, row, header, icon, primary, link, swatch, label }

struct Btn {
    var rect: NSRect
    var style: BtnStyle
    var icon = ""
    var text = ""
    var tint: NSColor? = nil
    var active = false
    var disabled = false
    var tip = ""
    var close = NSRect.zero            // close cross of a document tab
    var action: (() -> Void)? = nil
    var closeAction: (() -> Void)? = nil
}

/// A view that draws a list of buttons itself and reports clicks. Coordinates start at the top left.
class BtnView: NSView {
    var btns: [Btn] = []
    var hot = -1, down = -1
    private var tracking: NSTrackingArea?
    override var isFlipped: Bool { true }

    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        if let t = tracking { removeTrackingArea(t) }
        let t = NSTrackingArea(rect: .zero, options: [.mouseMoved, .mouseEnteredAndExited, .activeInKeyWindow, .inVisibleRect], owner: self, userInfo: nil)
        addTrackingArea(t)
        tracking = t
    }
    func hit(_ p: NSPoint) -> Int { btns.lastIndex { $0.action != nil && !$0.disabled && $0.rect.contains(p) } ?? -1 }
    override func mouseMoved(with e: NSEvent) {
        let h = hit(convert(e.locationInWindow, from: nil))
        if h != hot { hot = h; needsDisplay = true }
    }
    override func mouseExited(with e: NSEvent) { if hot != -1 { hot = -1; needsDisplay = true } }
    override func mouseDown(with e: NSEvent) {
        down = hit(convert(e.locationInWindow, from: nil))
        needsDisplay = true
        if down < 0 { backgroundMouseDown(with: e) }
    }
    func backgroundMouseDown(with e: NSEvent) {}
    override func mouseUp(with e: NSEvent) {
        let p = convert(e.locationInWindow, from: nil), was = down
        down = -1
        needsDisplay = true
        guard was >= 0, was < btns.count, hit(p) == was else { return }
        let b = btns[was]
        if b.closeAction != nil, b.close.contains(p) { b.closeAction?() } else { b.action?() }
    }
    func setTips() {
        removeAllToolTips()
        for (i, b) in btns.enumerated() where !b.tip.isEmpty { addToolTip(b.rect, owner: self, userData: UnsafeMutableRawPointer(bitPattern: i + 1)) }
    }
    @objc func view(_ view: NSView, stringForToolTip tag: NSView.ToolTipTag, point: NSPoint, userData data: UnsafeMutableRawPointer?) -> String {
        let i = Int(bitPattern: data) - 1
        return i >= 0 && i < btns.count ? btns[i].tip : ""
    }

    func draw(_ b: Btn, index i: Int, theme t: Theme) {
        let isHot = i == hot && !b.disabled && b.action != nil, isDown = i == down
        let r = b.rect
        switch b.style {
        case .header:
            drawText(b.text, in: r, font: Fonts.medium(12), color: t.muted)
        case .plain:
            if isHot { fillRound(r, 6, isDown ? t.press : t.hover) }
            var x = r.minX + 10
            if !b.icon.isEmpty { drawSymbol(b.icon, in: NSRect(x: x, y: r.minY, width: 18, height: r.height), size: 14, color: t.text, weight: .medium); x += 26 }
            drawText(b.text, in: NSRect(x: x, y: r.minY, width: r.maxX - x - 6, height: r.height), font: Fonts.medium(13), color: b.disabled ? t.disabled : t.text)
        case .docTab:
            if b.active { fillRound(NSRect(x: r.minX, y: r.minY + 5, width: r.width, height: r.height + 3), 8, t.bar) }
            else if isHot { fillRound(NSRect(x: r.minX, y: r.minY + 5, width: r.width, height: r.height - 9), 8, t.hover.withAlphaComponent(0.6)) }
            drawText(b.text, in: NSRect(x: r.minX + 12, y: r.minY + 3, width: r.width - 44, height: r.height - 3), font: Fonts.medium(13), color: b.active ? t.text : t.muted)
            if b.active || isHot { drawSymbol("xmark", in: b.close, size: 9, color: t.muted, weight: .semibold) }
        case .modeTab:
            drawText(b.text, in: r, font: Fonts.medium(13), color: b.active ? t.text : (isHot ? t.text : t.muted), align: .center)
            if b.active { fillRound(NSRect(x: r.minX + 4, y: r.maxY - 3, width: r.width - 8, height: 3), 1.5, t.accent) }
        case .row:
            if b.active { fillRound(r, 6, t.accentSoft, border: t.accentLine) } else if isHot { fillRound(r, 6, isDown ? t.press : t.hover) }
            drawSymbol(b.icon, in: NSRect(x: r.minX + 10, y: r.minY, width: 22, height: r.height), size: 15, color: b.disabled ? t.disabled : (b.tint ?? t.icon))
            drawText(b.text, in: NSRect(x: r.minX + 42, y: r.minY, width: r.width - 50, height: r.height), font: Fonts.body(14), color: b.disabled ? t.disabled : t.text)
        case .icon:
            if b.active { fillRound(r, 7, t.accentSoft) } else if isHot { fillRound(r, 7, isDown ? t.press : t.hover) }
            drawSymbol(b.icon, in: r, size: 15, color: b.disabled ? t.disabled : (b.active ? t.accent : t.icon))
        case .primary:
            fillRound(r, 7, isHot ? t.accentHot : t.accent)
            drawText(b.text, in: r, font: Fonts.medium(13), color: t.onAccent, align: .center)
        case .swatch:   // a round colour of the option bar; the chosen one carries a ring
            if b.active { fillRound(r.insetBy(dx: -3, dy: -3), r.width / 2 + 3, nil, border: t.accent, width: 2) }
            fillRound(r, r.width / 2, b.tint ?? .black, border: t.line)
        case .label:
            drawText(b.text, in: r, font: Fonts.medium(13), color: b.disabled ? t.disabled : t.text, align: .center)
        case .link:
            if isHot { fillRound(r, 6, t.hover) }
            drawSymbol(b.icon, in: NSRect(x: r.minX + 6, y: r.minY, width: 22, height: r.height), size: 15, color: b.tint ?? t.icon)
            drawText(b.text, in: NSRect(x: r.minX + 36, y: r.minY, width: r.width - 42, height: r.height), font: Fonts.body(14), color: t.text)
        }
    }
}

/// The floating strip of comment tools over the top left of the page.
final class FloatStrip: BtnView {
    override func draw(_ dirty: NSRect) {
        let t = Theme.current
        fillRound(bounds, 9, t.bar, border: t.line)
        for (i, b) in btns.enumerated() { draw(b, index: i, theme: t) }
    }
}

final class ChromeView: BtnView {
    unowned let c: ViewerWindowController
    static let topH: CGFloat = 38, modeH: CGFloat = 44, optH: CGFloat = 38, statusH: CGFloat = 30, paneW: CGFloat = 262, railW: CGFloat = 46, sideW: CGFloat = 244
    var rcOpt = NSRect.zero, rcView = NSRect.zero, rcPane = NSRect.zero, rcRail = NSRect.zero, rcSide = NSRect.zero, rcFind = NSRect.zero, rcPageBox = NSRect.zero, rcTrack = NSRect.zero
    private var dragZoom = false
    var paneScroll: CGFloat = 0, paneContentH: CGFloat = 0

    init(controller: ViewerWindowController) { c = controller; super.init(frame: .zero) }
    required init?(coder: NSCoder) { fatalError("not used") }

    override func viewDidChangeEffectiveAppearance() { c.themeChanged() }
    override func layout() { super.layout(); rebuild() }

    /// Recomputes every rectangle and button from the current state. Called on resize and after any state change.
    func rebuild() {
        let c = self.c
        let W = bounds.width, H = bounds.height, has = c.hasDoc
        btns.removeAll()
        // --- row 1: Menu, document tabs, Create, theme switch ---
        var x: CGFloat = 78   // room for the window's close, minimise and zoom buttons
        let menuW = 42 + textWidth("Menu", Fonts.medium(13))
        btns.append(Btn(rect: NSRect(x: x, y: 5, width: menuW, height: 28), style: .plain, icon: "line.3.horizontal", text: "Menu", action: { [unowned c] in c.showMainMenu(at: NSPoint(x: 78, y: 36)) }))
        x += menuW + 8
        let createW = 42 + textWidth(L("Create", "สร้าง"), Fonts.medium(13))
        let room = W - x - createW - 60
        let tabW = c.tabs.isEmpty ? 0 : min(220, max(90, room / CGFloat(c.tabs.count)))
        for (i, tab) in c.tabs.enumerated() {
            let r = NSRect(x: x, y: 0, width: tabW - 2, height: Self.topH)
            let title = (tab.doc.isDocumentEdited ? "*" : "") + (tab.doc.displayName ?? "")
            btns.append(Btn(rect: r, style: .docTab, text: title, active: i == c.current, tip: title, close: NSRect(x: r.maxX - 26, y: r.minY + 12, width: 18, height: 18),
                            action: { [unowned c] in c.select(i) }, closeAction: { [unowned c] in c.closeTab(i) }))
            x += tabW
        }
        let createX = x + 4
        btns.append(Btn(rect: NSRect(x: createX, y: 5, width: createW, height: 28), style: .plain, icon: "plus", text: L("Create", "สร้าง"), action: { [unowned c] in c.showCreateMenu(at: NSPoint(x: createX, y: 36)) }))
        btns.append(Btn(rect: NSRect(x: W - 40, y: 5, width: 28, height: 28), style: .icon, icon: Theme.current.dark ? "sun.max" : "moon", tip: L("Switch between dark and light", "สลับธีมมืดและสว่าง"), action: { [unowned c] in c.toggleTheme() }))

        // --- row 2: mode tabs, find box, open / save / print ---
        let y2 = Self.topH
        x = 14
        for (i, name) in c.paneNames.enumerated() {
            let w = textWidth(name, Fonts.medium(13)) + 14
            btns.append(Btn(rect: NSRect(x: x, y: y2, width: w, height: Self.modeH), style: .modeTab, text: name, active: c.showPane && c.paneTab == i, action: { [unowned c] in c.selectPane(i) }))
            x += w + 12
        }
        var rx = W - 12 - 30
        let right: [(String, String, () -> Void)] = [
            ("printer", L("Print", "พิมพ์"), { [unowned c] in c.printCurrent() }),
            ("square.and.arrow.down", L("Save", "บันทึก"), { [unowned c] in c.saveCurrent() }),
            ("folder", L("Open", "เปิด"), { NSDocumentController.shared.openDocument(nil) })]
        for (icon, tip, act) in right {
            btns.append(Btn(rect: NSRect(x: rx, y: y2 + 7, width: 30, height: 30), style: .icon, icon: icon, disabled: icon != "folder" && !has, tip: tip, action: act))
            rx -= 36
        }
        rcFind = NSRect(x: rx - 210 + 24, y: y2 + 7, width: 210, height: 30)
        if has, c.matchCount > 0 {
            var fx = rcFind.minX - 34
            btns.append(Btn(rect: NSRect(x: fx, y: y2 + 9, width: 26, height: 26), style: .icon, icon: "chevron.down", tip: L("Next match", "ผลถัดไป"), action: { [unowned c] in c.findNext(nil) })); fx -= 28
            btns.append(Btn(rect: NSRect(x: fx, y: y2 + 9, width: 26, height: 26), style: .icon, icon: "chevron.up", tip: L("Previous match", "ผลก่อนหน้า"), action: { [unowned c] in c.findPrevious(nil) }))
        }

        // --- body rectangles ---
        // The option bar of the armed tool (hint, text or pen settings, Undo, Done) pushes everything below it down, as on Windows.
        rcOpt = c.showOptionBar ? NSRect(x: 0, y: Self.topH + Self.modeH, width: W, height: Self.optH) : .zero
        if !rcOpt.isEmpty { btns.append(contentsOf: c.optionButtons(in: rcOpt)) }
        let bodyTop = Self.topH + Self.modeH + rcOpt.height, bodyBottom = H - Self.statusH
        rcPane = c.showPane ? NSRect(x: 0, y: bodyTop, width: Self.paneW, height: bodyBottom - bodyTop) : .zero
        rcRail = NSRect(x: W - Self.railW, y: bodyTop, width: Self.railW, height: bodyBottom - bodyTop)
        rcSide = has && c.sideMode != 0 ? NSRect(x: rcRail.minX - Self.sideW, y: bodyTop, width: Self.sideW, height: bodyBottom - bodyTop) : .zero
        let vx = rcPane.maxX, vr = rcSide.isEmpty ? rcRail.minX : rcSide.minX
        rcView = NSRect(x: vx, y: bodyTop, width: max(0, vr - vx), height: bodyBottom - bodyTop)

        // --- tools pane ---
        if c.showPane {
            btns.append(Btn(rect: NSRect(x: rcPane.maxX - 38, y: rcPane.minY + 10, width: 28, height: 28), style: .icon, icon: "xmark", tip: L("Close the pane", "ปิดแผง"), action: { [unowned c] in c.togglePane() }))
            var py = rcPane.minY + 50 - paneScroll
            for item in c.paneItems() {
                let h: CGFloat = item.header ? 32 : 37
                if py + h <= rcPane.maxY, py + h > rcPane.minY + 46 {
                    if item.header {
                        btns.append(Btn(rect: NSRect(x: 16, y: py + 4, width: Self.paneW - 32, height: 24), style: .header, text: item.title))
                    } else {
                        let r = NSRect(x: 10, y: py, width: Self.paneW - 24, height: 36)
                        btns.append(Btn(rect: r, style: .row, icon: item.icon, text: item.title, tint: item.tint, active: item.active, disabled: item.needsDoc && !has, action: r.minY >= rcPane.minY + 40 ? item.action : nil))
                    }
                }
                py += h
            }
            paneContentH = py + paneScroll - (rcPane.minY + 50) + 12
        }

        if has, c.gridMode {   // bar of the Organize Pages grid
            var gx = rcView.minX + 14
            for (icon, title, act) in c.gridButtons() {
                let w = 44 + textWidth(title, Fonts.medium(13))
                btns.append(Btn(rect: NSRect(x: gx, y: rcView.minY + 8, width: w, height: 30), style: .plain, icon: icon, text: title, action: act))
                gx += w + 6
            }
        }

        // --- right rail ---
        var ry = rcRail.minY + 10
        let top: [(String, String, Bool, () -> Void)] = [
            ("square.on.square", L("Page thumbnails", "ภาพย่อหน้า"), c.sideMode == 1, { [unowned c] in c.toggleSide(1) }),
            ("bookmark", "Bookmarks", c.sideMode == 2, { [unowned c] in c.toggleSide(2) }),
            ("book", L("Page layout", "การจัดหน้า"), false, { [unowned c] in c.showLayoutMenu() })]
        for (icon, tip, on, act) in top {
            btns.append(Btn(rect: NSRect(x: rcRail.minX + 7, y: ry, width: 32, height: 32), style: .icon, icon: icon, active: on && has, disabled: !has, tip: tip, action: act)); ry += 36
        }
        var by = rcRail.maxY - 10 - 32
        let bottom: [(String, String, Bool, () -> Void)] = [
            ("arrow.up.and.down.square", L("Fit page", "พอดีทั้งหน้า"), c.fitMode == 2, { [unowned c] in c.fitPage(nil) }),
            ("arrow.left.and.right.square", L("Fit width", "พอดีความกว้าง"), c.fitMode == 1, { [unowned c] in c.fitWidth(nil) }),
            ("arrow.clockwise", L("Rotate this page", "หมุนหน้านี้"), false, { [unowned c] in c.rotateRight(nil) }),
            ("chevron.down", L("Next page", "หน้าถัดไป"), false, { [unowned c] in c.nextPage(nil) }),
            ("chevron.up", L("Previous page", "หน้าก่อนหน้า"), false, { [unowned c] in c.previousPage(nil) })]
        for (icon, tip, on, act) in bottom {
            btns.append(Btn(rect: NSRect(x: rcRail.minX + 7, y: by, width: 32, height: 32), style: .icon, icon: icon, active: on && has, disabled: !has, tip: tip, action: act))
            by -= icon == "arrow.left.and.right.square" ? 46 : 36
        }
        rcPageBox = NSRect(x: rcRail.minX + 5, y: by - 20, width: 36, height: 28)

        // --- status bar: zoom ---
        let sy = H - Self.statusH
        rcTrack = NSRect(x: W - 60 - 30 - 120, y: sy + 6, width: 120, height: 18)
        btns.append(Btn(rect: NSRect(x: rcTrack.minX - 30, y: sy + 3, width: 24, height: 24), style: .icon, icon: "minus", disabled: !has, tip: L("Zoom out", "ย่อ"), action: { [unowned c] in c.zoomOut(nil) }))
        btns.append(Btn(rect: NSRect(x: rcTrack.maxX + 6, y: sy + 3, width: 24, height: 24), style: .icon, icon: "plus", disabled: !has, tip: L("Zoom in", "ขยาย"), action: { [unowned c] in c.zoomIn(nil) }))

        // --- welcome screen ---
        if !has {
            let cx = rcView.midX, cy = rcView.midY - 60
            let bw = textWidth(L("Open a PDF", "เปิดไฟล์ PDF"), Fonts.medium(13)) + 44
            btns.append(Btn(rect: NSRect(x: cx - bw / 2, y: cy + 66, width: bw, height: 34), style: .primary, text: L("Open a PDF", "เปิดไฟล์ PDF"), action: { NSDocumentController.shared.openDocument(nil) }))
            let recent = Array(NSDocumentController.shared.recentDocumentURLs.prefix(6))
            if !recent.isEmpty {
                btns.append(Btn(rect: NSRect(x: cx - 230, y: cy + 124, width: 300, height: 24), style: .header, text: L("Recent files", "ไฟล์ที่เปิดล่าสุด")))
                for (i, u) in recent.enumerated() {
                    btns.append(Btn(rect: NSRect(x: cx - 236, y: cy + 152 + CGFloat(i) * 32, width: 472, height: 30), style: .link, icon: "doc", text: u.lastPathComponent, tint: Tint.red, tip: u.path,
                                    action: { NSDocumentController.shared.openDocument(withContentsOf: u, display: true) { _, _, _ in } }))
                }
            }
        }
        setTips()
        c.placeSubviews()
        needsDisplay = true
    }

    override func draw(_ dirty: NSRect) {
        let t = Theme.current, W = bounds.width, H = bounds.height, has = c.hasDoc
        t.bg.setFill(); bounds.fill()
        // row 1 with its soft gradient
        NSGradient(starting: t.tabBar, ending: t.tabBarTint)?.draw(in: NSRect(x: 0, y: 0, width: W, height: Self.topH), angle: 0)
        // row 2
        t.bar.setFill(); NSRect(x: 0, y: Self.topH, width: W, height: Self.modeH).fill()
        t.line.setFill(); NSRect(x: 0, y: Self.topH + Self.modeH - 1, width: W, height: 1).fill()
        fillRound(rcFind, 8, t.surface, border: t.line)
        drawSymbol("magnifyingglass", in: NSRect(x: rcFind.minX + 6, y: rcFind.minY, width: 22, height: rcFind.height), size: 13, color: t.muted)
        if has, !c.searchStatus.isEmpty {
            let w = textWidth(c.searchStatus, Fonts.body(12)) + 8
            let x = rcFind.minX - (c.matchCount > 0 ? 66 : 8) - w
            drawText(c.searchStatus, in: NSRect(x: x, y: rcFind.minY, width: w, height: rcFind.height), font: Fonts.body(12), color: t.muted, align: .right)
        }
        if !rcOpt.isEmpty {
            t.accentSoft.setFill(); rcOpt.fill()
            t.accentLine.setFill(); NSRect(x: 0, y: rcOpt.maxY - 1, width: W, height: 1).fill()
            drawText(c.toolHint, in: NSRect(x: 12, y: rcOpt.minY, width: c.optionHintWidth, height: rcOpt.height), font: Fonts.bold(14.5), color: t.accent)
            if !c.fontBox.isEmpty {
                fillRound(c.fontBox, 5, t.surface, border: t.line)
                drawSymbol("chevron.down", in: NSRect(x: c.fontBox.maxX - 22, y: c.fontBox.minY, width: 18, height: c.fontBox.height), size: 9, color: t.muted, weight: .semibold)
            }
        }
        // pane
        if c.showPane {
            t.bar.setFill(); rcPane.fill()
            t.line.setFill(); NSRect(x: rcPane.maxX - 1, y: rcPane.minY, width: 1, height: rcPane.height).fill()
        }
        if has, c.gridMode {
            t.bar.setFill(); NSRect(x: rcView.minX, y: rcView.minY, width: rcView.width, height: 46).fill()
            t.line.setFill(); NSRect(x: rcView.minX, y: rcView.minY + 45, width: rcView.width, height: 1).fill()
        }
        // rail, side panel, status bar
        t.bar.setFill(); rcRail.fill()
        t.line.setFill(); NSRect(x: rcRail.minX, y: rcRail.minY, width: 1, height: rcRail.height).fill()
        if !rcSide.isEmpty {
            t.panel.setFill(); rcSide.fill()
            t.line.setFill(); NSRect(x: rcSide.minX, y: rcSide.minY, width: 1, height: rcSide.height).fill()
            drawText(c.sideMode == 1 ? L("Pages", "หน้า") : "Bookmarks", in: NSRect(x: rcSide.minX + 14, y: rcSide.minY + 8, width: 140, height: 30), font: Fonts.bold(15), color: t.text)
            if c.sideMode == 2, c.tab?.fromContents == true {
                drawText(L("from contents page", "จากหน้าสารบัญ"), in: NSRect(x: rcSide.minX + 116, y: rcSide.minY + 10, width: rcSide.width - 124, height: 28), font: Fonts.body(11), color: t.muted)
            }
            if c.sideMode == 2, (c.tab?.outline?.numberOfChildren ?? 0) == 0 {
                drawText(L("This document has no bookmarks", "เอกสารนี้ไม่มี bookmark"), in: NSRect(x: rcSide.minX + 14, y: rcSide.minY + 48, width: rcSide.width - 24, height: 24), font: Fonts.body(13), color: t.muted)
            }
        }
        t.bar.setFill(); NSRect(x: 0, y: H - Self.statusH, width: W, height: Self.statusH).fill()
        t.line.setFill(); NSRect(x: 0, y: H - Self.statusH, width: W, height: 1).fill()
        if has {
            drawText(L("Page \(c.pageNumber) / \(c.pageCount)", "หน้า \(c.pageNumber) / \(c.pageCount)"), in: NSRect(x: 14, y: H - Self.statusH, width: 260, height: Self.statusH), font: Fonts.body(12), color: t.muted)
            // zoom slider: track, 100% tick and thumb
            let cy = rcTrack.midY, tickX = rcTrack.minX + rcTrack.width * ViewerWindowController.sliderPos(100)
            let grey = t.dark ? rgb(110, 114, 124) : rgb(170, 175, 186)
            grey.setFill(); NSRect(x: rcTrack.minX, y: cy - 1, width: rcTrack.width, height: 2).fill(); NSRect(x: tickX - 1, y: cy - 5, width: 2, height: 10).fill()
            let tx = rcTrack.minX + rcTrack.width * ViewerWindowController.sliderPos(c.zoomPercent)
            fillRound(NSRect(x: tx - 4, y: cy - 9, width: 9, height: 18), 3, dragZoom ? t.accentHot : t.accent)
            drawText("\(Int(c.zoomPercent.rounded()))%", in: NSRect(x: W - 56, y: H - Self.statusH, width: 46, height: Self.statusH), font: Fonts.body(12), color: t.text, align: .right)
            // page number box and count on the rail
            fillRound(rcPageBox, 6, t.surface, border: t.line)
            drawText("\(c.pageCount)", in: NSRect(x: rcRail.minX, y: rcPageBox.maxY + 1, width: rcRail.width, height: 18), font: Fonts.body(11), color: t.muted, align: .center)
        }
        for (i, b) in btns.enumerated() { draw(b, index: i, theme: t) }
        // pane title, drawn over rows that have scrolled under it
        if c.showPane {
            t.bar.setFill(); NSRect(x: 0, y: rcPane.minY, width: rcPane.width - 1, height: 46).fill()
            drawText(c.paneNames[c.paneTab], in: NSRect(x: 16, y: rcPane.minY + 8, width: 180, height: 32), font: Fonts.bold(16), color: t.text)
            if let i = btns.firstIndex(where: { $0.icon == "xmark" && $0.style == .icon }) { draw(btns[i], index: i, theme: t) }
        }
        // welcome screen
        if !has {
            let cx = rcView.midX, cy = rcView.midY - 60
            NSApp.applicationIconImage.draw(in: NSRect(x: cx - 40, y: cy - 86, width: 80, height: 80), from: .zero, operation: .sourceOver, fraction: 1, respectFlipped: true, hints: nil)
            drawText("W-PDFViewer", in: NSRect(x: rcView.minX, y: cy, width: rcView.width, height: 32), font: Fonts.bold(20), color: t.text, align: .center)
            drawText(L("Drop a PDF here, or use the button below to open one", "ลากไฟล์ PDF มาวางที่นี่ หรือกดปุ่มด้านล่างเพื่อเปิดไฟล์"), in: NSRect(x: rcView.minX, y: cy + 32, width: rcView.width, height: 24), font: Fonts.body(13), color: t.muted, align: .center)
        }
    }

    // Dragging the empty part of the first row moves the window; the zoom track can be dragged.
    override func backgroundMouseDown(with e: NSEvent) {
        let p = convert(e.locationInWindow, from: nil)
        if rcTrack.insetBy(dx: -8, dy: -6).contains(p), c.hasDoc { dragZoom = true; c.setZoom(fromSlider: (p.x - rcTrack.minX) / rcTrack.width); return }
        if p.y < Self.topH { if e.clickCount == 2 { window?.performZoom(nil) } else { window?.performDrag(with: e) } }
    }
    override func mouseDragged(with e: NSEvent) {
        guard dragZoom else { return }
        let p = convert(e.locationInWindow, from: nil)
        c.setZoom(fromSlider: (p.x - rcTrack.minX) / rcTrack.width)
    }
    override func mouseUp(with e: NSEvent) { if dragZoom { dragZoom = false; needsDisplay = true } else { super.mouseUp(with: e) } }
    override func scrollWheel(with e: NSEvent) {
        let p = convert(e.locationInWindow, from: nil)
        guard rcPane.contains(p) else { super.scrollWheel(with: e); return }
        paneScroll = max(0, min(max(0, paneContentH - (rcPane.height - 50)), paneScroll - e.scrollingDeltaY))
        rebuild()
    }
    // Files dropped on the window open as tabs.
    override func draggingEntered(_ sender: NSDraggingInfo) -> NSDragOperation { .copy }
    override func performDragOperation(_ sender: NSDraggingInfo) -> Bool {
        let urls = (sender.draggingPasteboard.readObjects(forClasses: [NSURL.self], options: [.urlReadingFileURLsOnly: true]) as? [URL]) ?? []
        for u in urls where u.pathExtension.lowercased() == "pdf" { NSDocumentController.shared.openDocument(withContentsOf: u, display: true) { _, _, _ in } }
        return !urls.isEmpty
    }
}

struct PaneItem {
    var header = false
    var title = ""
    var icon = ""
    var tint: NSColor? = nil
    var needsDoc = true
    var active = false
    var action: (() -> Void)? = nil
}

final class ViewerWindowController: NSWindowController, NSWindowDelegate, NSOutlineViewDataSource, NSOutlineViewDelegate, NSTextFieldDelegate {
    static let shared = ViewerWindowController()

    let pdfView = PageView()
    let overlay = EditOverlay()
    let thumbs = PDFThumbnailView()
    let outline = NSOutlineView()
    private let outlineScroll = NSScrollView()
    private let findField = NSTextField()
    private let pageField = NSTextField()
    let strip = FloatStrip()
    private(set) var chrome: ChromeView!

    private(set) var tabs: [Tab] = []
    private(set) var current = -1
    var tab: Tab? { current >= 0 && current < tabs.count ? tabs[current] : nil }
    var hasDoc: Bool { tab != nil }
    var paneTab = 0, showPane = Prefs.showPane
    var sideMode = 0          // right panel: 0 hidden, 1 thumbnails, 2 bookmarks
    private var matches: [PDFSelection] = []
    private var matchIndex = -1
    private var lastQuery = ""
    private(set) var searchStatus = ""
    var matchCount: Int { matches.count }
    /// Comment tool waiting for input on the page: 0 none, 1 highlight, 2 underline, 3 strike, 4 note, 5 text
    var armedTool = 0
    var toolDown = NSPoint.zero
    var ts = ToolState()
    var lastTextStyle = TextStyle()
    var typing: Typing?                 // the box being typed into on the page
    var fontBox = NSRect.zero           // the font field of the option bar
    var menuPoint: (PDFPage, NSPoint)?  // where the page was right-clicked
    var inkColor = Prefs.ink, inkWidth = Prefs.inkWidth   // the colour is shared with typed text
    var lineCache: [ObjectIdentifier: [NSRect]] = [:]   // text lines of pages, for the frames of the edit tool
    var gridMode = false
    let grid = PDFThumbnailView()
    var preDrag: (Data, [PDFPage])?   // the document as it was when the mouse went down in a thumbnail view

    var paneNames: [String] { [L("All tools", "เครื่องมือทั้งหมด"), L("Edit", "แก้ไข"), L("Convert", "แปลงไฟล์"), L("Sign", "เซ็นเอกสาร"), "Comment"] }
    var pageCount: Int { pdfView.document?.pageCount ?? 0 }
    var pageNumber: Int { (pdfView.currentPage.flatMap { pdfView.document?.index(for: $0) } ?? 0) + 1 }
    var zoomPercent: CGFloat { pdfView.scaleFactor * 100 }
    /// 1 = fit width, 2 = fit page, 0 = a fixed zoom
    private(set) var fitMode = 1

    private init() {
        let w = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 1280, height: 860), styleMask: [.titled, .closable, .miniaturizable, .resizable, .fullSizeContentView], backing: .buffered, defer: false)
        super.init(window: w)
        w.delegate = self
        w.titlebarAppearsTransparent = true
        w.titleVisibility = .hidden
        w.tabbingMode = .disallowed
        w.minSize = NSSize(width: 900, height: 560)
        w.title = "W-PDFViewer"
        w.isReleasedWhenClosed = false
        chrome = ChromeView(controller: self)
        chrome.registerForDraggedTypes([.fileURL])
        w.contentView = chrome

        pdfView.autoScales = true
        pdfView.displayMode = .singlePageContinuous
        pdfView.displaysPageBreaks = true
        pdfView.pageShadowsEnabled = true
        thumbs.thumbnailSize = NSSize(width: 124, height: 168)
        thumbs.backgroundColor = .clear
        thumbs.allowsDragging = true   // drag thumbnails to reorder pages
        let col = NSTableColumn(identifier: NSUserInterfaceItemIdentifier("title"))
        col.resizingMask = .autoresizingMask
        outline.addTableColumn(col)
        outline.outlineTableColumn = col
        outline.headerView = nil
        outline.backgroundColor = .clear
        outline.rowHeight = 28
        outline.indentationPerLevel = 14
        outline.dataSource = self
        outline.delegate = self
        outline.target = self
        outline.action = #selector(outlineClicked(_:))
        outlineScroll.documentView = outline
        outlineScroll.hasVerticalScroller = true
        outlineScroll.drawsBackground = false
        for f in [findField, pageField] {
            f.isBordered = false
            f.drawsBackground = false
            f.focusRingType = .none
            f.font = Fonts.body(13)
            f.delegate = self
            f.target = self
            f.cell?.usesSingleLineMode = true
            f.cell?.isScrollable = true
        }
        findField.placeholderString = L("Find text", "ค้นหาข้อความ")
        findField.action = #selector(searchSubmitted(_:))
        pageField.alignment = .center
        pageField.action = #selector(pageEntered(_:))
        pdfView.owner = self; overlay.c = self
        for v in [pdfView, overlay, grid, thumbs, outlineScroll, strip, findField, pageField] as [NSView] { chrome.addSubview(v) }

        let nc = NotificationCenter.default
        nc.addObserver(self, selector: #selector(viewChanged(_:)), name: .PDFViewPageChanged, object: pdfView)
        nc.addObserver(self, selector: #selector(viewChanged(_:)), name: .PDFViewScaleChanged, object: pdfView)
        nc.addObserver(self, selector: #selector(thumbnailsEdited(_:)), name: .PDFThumbnailViewDocumentEdited, object: thumbs)
        nc.addObserver(self, selector: #selector(foundMatch(_:)), name: .PDFDocumentDidFindMatch, object: nil)
        nc.addObserver(self, selector: #selector(searchEnded(_:)), name: .PDFDocumentDidEndFind, object: nil)
        w.center()
        w.setFrameAutosaveName("MainWindow")
        installToolMonitor()
        themeChanged()
        // Another app may rewrite the open file (an AI tool editing the PDF, a script building it again): show the new contents.
        let poll = Timer(timeInterval: 1.5, repeats: true) { [weak self] _ in self?.checkDisk() }
        RunLoop.main.add(poll, forMode: .common)
    }
    required init?(coder: NSCoder) { fatalError("not used") }

    // MARK: layout of the real subviews

    func placeSubviews() {
        let ch = chrome!, has = hasDoc
        pdfView.isHidden = !has || gridMode
        pdfView.frame = ch.rcView
        overlay.isHidden = pdfView.isHidden
        overlay.frame = ch.rcView
        overlay.needsDisplay = true
        placeTyping()
        grid.isHidden = !(has && gridMode)
        grid.frame = NSRect(x: ch.rcView.minX, y: ch.rcView.minY + 46, width: ch.rcView.width, height: max(0, ch.rcView.height - 46))
        grid.maximumNumberOfColumns = max(1, Int((ch.rcView.width - 40) / 190))
        strip.isHidden = !has || gridMode
        if has {
            // (icon, tip, tool number or -1 for a plain action, action)
            let tools: [(String, String, Int, () -> Void)] = [
                ("cursorarrow", L("Select text and objects", "เลือกข้อความและวัตถุ"), 0, { [unowned self] in leaveTool(); refreshChrome() }),
                ("hand.raised", L("Hand tool: drag to scroll", "เครื่องมือมือ: ลากเพื่อเลื่อนหน้า"), 11, { [unowned self] in useTool(11) }),
                ("character.cursor.ibeam", L("Edit text and images", "แก้ไขข้อความและรูปภาพ"), 9, { [unowned self] in useTool(9) }),
                ("textformat", L("Add text", "เพิ่มข้อความ"), 5, { [unowned self] in useTool(5) }),
                ("pencil.tip", L("Draw", "วาดหรือเขียน"), 6, { [unowned self] in useTool(6) }),
                ("highlighter", L("Highlight text", "ไฮไลต์ข้อความ"), 1, { [unowned self] in useTool(1) }),
                ("note.text", L("Sticky note", "โน้ตแปะ"), 4, { [unowned self] in useTool(4) }),
                ("seal", L("Stamp", "ตราประทับ"), -1, { [unowned self] in showStampMenu(nil) }),
                ("signature", L("Sign", "เซ็นเอกสาร"), -1, { [unowned self] in showSignMenu(nil) }),
                ("photo", L("Insert image or stamp", "แทรกรูปภาพหรือตราประทับ"), -1, { [unowned self] in insertImage(nil) })]
            strip.frame = NSRect(x: ch.rcView.minX + 10, y: ch.rcView.minY + 12, width: 42, height: CGFloat(tools.count) * 36 + 6)
            strip.btns = tools.enumerated().map { i, t in
                Btn(rect: NSRect(x: 4, y: 4 + CGFloat(i) * 36, width: 34, height: 34), style: .icon, icon: t.0, active: t.2 == armedTool, tip: t.1, action: t.3)
            }
            strip.setTips()
            strip.needsDisplay = true
        }
        let side = ch.rcSide, body = NSRect(x: side.minX + 1, y: side.minY + 44, width: max(0, side.width - 1), height: max(0, side.height - 44))
        thumbs.isHidden = !(has && sideMode == 1)
        thumbs.frame = body
        outlineScroll.isHidden = !(has && sideMode == 2 && (tab?.outline?.numberOfChildren ?? 0) > 0)
        outlineScroll.frame = body
        findField.frame = NSRect(x: ch.rcFind.minX + 30, y: ch.rcFind.minY + 6, width: ch.rcFind.width - 38, height: 18)
        pageField.isHidden = !has
        pageField.frame = NSRect(x: ch.rcPageBox.minX + 2, y: ch.rcPageBox.minY + 5, width: ch.rcPageBox.width - 4, height: 18)
    }

    func themeChanged() {
        let t = Theme.current
        pdfView.backgroundColor = t.bg
        findField.textColor = t.text
        pageField.textColor = t.text
        outline.reloadData()
        chrome?.rebuild()
        strip.needsDisplay = true
    }
    func refreshChrome() { chrome.rebuild() }
    @objc func toggleTheme() { setTheme(dark: !Theme.current.dark) }
    func setTheme(dark: Bool) {
        NSApp.appearance = NSAppearance(named: dark ? .darkAqua : .aqua)
        if !PDFDoc.testMode { UserDefaults.standard.set(dark ? "dark" : "light", forKey: "theme") }
        themeChanged()
    }

    // MARK: tabs

    /// Adds a document as a new tab (or shows its tab when it is already open).
    func open(_ doc: PDFDoc) {
        if let i = tabs.firstIndex(where: { $0.doc === doc }) { select(i) }
        else {
            tabs.append(Tab(doc)); select(tabs.count - 1)
            if Prefs.zoom == 1 { DispatchQueue.main.async { [weak self] in self?.fitPage(nil) } }
        }
        showWindow(nil)
        window?.makeKeyAndOrderFront(nil)
    }
    private func saveState() {
        guard let t = tab else { return }
        t.scale = pdfView.scaleFactor; t.auto = pdfView.autoScales; t.mode = pdfView.displayMode; t.book = pdfView.displaysAsBook
        t.dest = pdfView.currentDestination
    }
    func select(_ i: Int) {
        guard i >= 0, i < tabs.count else { return }
        if i != current { saveState() }
        current = i
        let t = tabs[i]
        clearSearch()
        pdfView.document = t.doc.pdf
        thumbs.pdfView = pdfView
        pdfView.displaysAsBook = t.book
        pdfView.displayMode = t.mode
        if t.auto { pdfView.autoScales = true } else { pdfView.autoScales = false; pdfView.scaleFactor = t.scale }
        fitMode = t.auto ? 1 : 0
        if let d = t.dest { pdfView.go(to: d) }
        document = t.doc
        loadOutline()
        refreshChrome()
        updatePageDisplay()
        window?.makeFirstResponder(pdfView)
    }
    /// Loads the file of the current tab again when another app has written it, keeping the page and the zoom.
    /// A document with unsaved changes is left alone: NSDocument warns about the changed file when it is saved.
    func checkDisk() {
        guard let t = tab, let url = t.doc.fileURL, !t.doc.isDocumentEdited else { return }
        guard let date = (try? url.resourceValues(forKeys: [.contentModificationDateKey]))?.contentModificationDate else { return }
        if let known = t.doc.fileModificationDate, abs(date.timeIntervalSince(known)) < 0.01 { t.diskSeen = date; return }
        if t.diskSkip == date { return }
        if t.diskSeen != date { t.diskSeen = date; return }   // just changed: wait one more round so the writer can finish
        // Not in the middle of typing, a drag, a sheet or a dialog. The next round tries again.
        if typing != nil || ts.dragging || NSEvent.pressedMouseButtons != 0 || window?.attachedSheet != nil || NSApp.modalWindow != nil { return }
        t.diskSkip = date   // a file that does not open (half written, another password) is not tried again until it changes
        guard let nd = PDFDocument(url: url), nd.pageCount > 0 else { return }
        if nd.isLocked {
            guard let pw = t.doc.savePassword, nd.unlock(withPassword: pw) else { return }
        }
        let page = pageIndex, point = pdfView.currentDestination?.point
        let auto = pdfView.autoScales, scale = pdfView.scaleFactor
        selectObject(nil)
        clearSearch()
        t.doc.pdf = nd
        pdfView.document = nd
        t.outlineLoaded = false
        t.doc.undoManager?.removeAllActions()
        t.doc.fileModificationDate = date
        t.doc.updateChangeCount(.changeCleared)
        if !auto { pdfView.autoScales = false; pdfView.scaleFactor = scale }
        refreshAfterPageChange()
        loadOutline()
        if let p = nd.page(at: min(page, nd.pageCount - 1)) {
            if let point { pdfView.go(to: PDFDestination(page: p, at: point)) } else { pdfView.go(to: p) }
        }
    }
    /// Asks to save if needed, then closes the document of tab i.
    func closeTab(_ i: Int) {
        guard i >= 0, i < tabs.count else { return }
        select(i)
        tabs[i].doc.canClose(withDelegate: self, shouldClose: #selector(tabDocument(_:shouldClose:contextInfo:)), contextInfo: nil)
    }
    @objc func tabDocument(_ doc: NSDocument, shouldClose: Bool, contextInfo: UnsafeMutableRawPointer?) { if shouldClose { doc.close() } }
    @objc func closeCurrentTab(_ sender: Any?) { if hasDoc { closeTab(current) } else { window?.performClose(nil) } }
    @objc func nextTab(_ sender: Any?) { if tabs.count > 1 { select((current + 1) % tabs.count) } }

    /// Called by the document when it has closed: drops its tab.
    func removed(_ doc: PDFDoc) {
        guard let i = tabs.firstIndex(where: { $0.doc === doc }) else { return }
        tabs.remove(at: i)
        current = -1
        if tabs.isEmpty {
            pdfView.document = nil
            document = nil
            clearSearch()
            refreshChrome()
        } else {
            select(min(i, tabs.count - 1))
        }
    }

    func windowShouldClose(_ sender: NSWindow) -> Bool {
        if tabs.isEmpty { return true }
        NSDocumentController.shared.closeAllDocuments(withDelegate: self, didCloseAllSelector: #selector(documentController(_:didCloseAll:contextInfo:)), contextInfo: nil)
        return false
    }
    @objc func documentController(_ dc: NSDocumentController, didCloseAll: Bool, contextInfo: UnsafeMutableRawPointer?) { if didCloseAll { window?.close() } }
    func windowWillReturnUndoManager(_ window: NSWindow) -> UndoManager? { tab?.doc.undoManager }

    // MARK: tools pane

    @objc func togglePane() {
        showPane.toggle()
        if showPane, paneTab == 1 { enterEdit() } else { leaveTool() }
        refreshChrome()
    }
    /// Opening the Edit tab turns the edit tool on straight away (frames appear, things can be dragged at once); closing it or
    /// going to another tab returns to the select tool. The same as on Windows.
    func selectPane(_ i: Int) {
        if showPane && paneTab == i { showPane = false } else { showPane = true; paneTab = i; chrome.paneScroll = 0 }
        if showPane, paneTab == 1 { enterEdit() } else { leaveTool() }
        refreshChrome()
    }
    func paneItems() -> [PaneItem] {
        func head(_ s: String) -> PaneItem { PaneItem(header: true, title: s) }
        func row(_ s: String, _ icon: String, _ tint: NSColor?, needsDoc: Bool = true, tool: Int = 0, _ a: @escaping () -> Void) -> PaneItem {
            PaneItem(title: s, icon: icon, tint: tint, needsDoc: needsDoc, active: tool != 0 && tool == armedTool, action: a)
        }
        let create = [row(L("Combine files", "รวมไฟล์เป็น PDF เดียว"), "doc.on.doc", Tint.red, needsDoc: false) { [unowned self] in combineFiles(nil) },
                      row(L("Create PDF from images", "สร้าง PDF จากรูปภาพ"), "photo", Tint.green, needsDoc: false) { [unowned self] in imagesToPDF(nil) },
                      row(L("Create PDF from Office files", "สร้าง PDF จากไฟล์ Office"), "doc.richtext", Tint.blue, needsDoc: false) { [unowned self] in officeFileToPDF(nil) }]
        let export = [row(L("Export as JPG pictures", "ส่งออกเป็นรูป JPG"), "photo.on.rectangle", Tint.amber) { [unowned self] in exportJPGFiles(nil) },
                      row(L("Export as Word", "ส่งออกเป็น Word"), "doc.richtext", Tint.blue) { [unowned self] in exportWordFile(nil) },
                      row(L("Export as text (.txt)", "ส่งออกเป็นข้อความ (.txt)"), "doc.plaintext", nil) { [unowned self] in exportTextFile(nil) }]
        let text = row(L("Add text", "เพิ่มข้อความ"), "textformat", Tint.blue, tool: 5) { [unowned self] in useTool(5) }
        let draw = row(L("Draw", "วาดหรือเขียน"), "pencil.tip", Tint.pink, tool: 6) { [unowned self] in useTool(6) }
        let highlight = row(L("Highlight text", "ไฮไลต์ข้อความ"), "highlighter", Tint.amber, tool: 1) { [unowned self] in useTool(1) }
        let image = row(L("Insert image or stamp", "แทรกรูปภาพหรือตราประทับ"), "photo", Tint.green) { [unowned self] in insertImage(nil) }
        let stamp = row(L("Stamp", "ตราประทับ"), "seal", Tint.red) { [unowned self] in showStampMenu(nil) }
        let sign = row(L("Sign document", "เซ็นเอกสาร"), "signature", Tint.violet) { [unowned self] in showSignMenu(nil) }
        let addRows = [text, draw, highlight, image, stamp]
        let decorate = [row(L("Add page numbers", "ใส่เลขหน้า"), "number", Tint.violet) { [unowned self] in pageNumbers(nil) },
                        row(L("Header and footer", "หัวกระดาษและท้ายกระดาษ"), "rectangle.split.1x2", Tint.violet) { [unowned self] in headerFooter(nil) },
                        row(L("Add watermark", "ใส่ลายน้ำ"), "drop", Tint.violet) { [unowned self] in watermark(nil) }]
        let split = row(L("Split PDF", "แยกไฟล์ PDF"), "square.split.2x1", Tint.red) { [unowned self] in splitDocument(nil) }
        let extract = row(L("Extract this page", "แยกหน้านี้เป็นไฟล์ใหม่"), "doc.badge.arrow.up", Tint.red) { [unowned self] in extractPage(nil) }
        let insert = row(L("Insert files after this page", "แทรกไฟล์ต่อจากหน้านี้"), "doc.badge.plus", Tint.red) { [unowned self] in insertFiles(nil) }
        let rotate = row(L("Rotate this page", "หมุนหน้านี้"), "arrow.clockwise", Tint.teal) { [unowned self] in rotateRight(nil) }
        let rotateAllRow = row(L("Rotate all pages", "หมุนทุกหน้า"), "arrow.triangle.2.circlepath", Tint.teal) { [unowned self] in rotateAll(nil) }
        let crop = row(L("Crop pages", "ครอบตัดหน้า"), "crop", Tint.teal) { [unowned self] in cropPages(nil) }
        let delete = row(L("Delete this page", "ลบหน้านี้"), "trash", nil) { [unowned self] in deletePage(nil) }
        let up = row(L("Move this page up", "ย้ายหน้านี้ขึ้น"), "arrow.up", nil) { [unowned self] in movePageUp(nil) }
        let down = row(L("Move this page down", "ย้ายหน้านี้ลง"), "arrow.down", nil) { [unowned self] in movePageDown(nil) }
        let gridRow = row(L("Organize pages in a grid", "จัดการหน้าแบบกริด"), "square.grid.3x3", Tint.violet) { [unowned self] in toggleGrid(nil) }
        let undoRow = row(L("Undo last item", "เลิกทำรายการล่าสุด"), "arrow.uturn.backward", nil) { [unowned self] in undoLast() }
        var security = [row(L("Remove password", "ปลดล็อกรหัสผ่าน"), "lock.open", Tint.orange) { [unowned self] in unlockPassword(nil) },
                        row(L("Protect with password", "ใส่รหัสผ่าน"), "lock", Tint.orange) { [unowned self] in protectWithPassword(nil) },
                        row(L("Redact", "ปกปิดข้อมูล (Redact)"), "rectangle.fill", nil, tool: 7) { [unowned self] in useTool(7) }]
        if redactCount > 0 {
            security.append(row(L("Apply redaction permanently", "ปกปิดถาวรตามที่ทำเครื่องหมาย"), "checkmark", Tint.red) { [unowned self] in applyRedaction(nil) })
            security.append(row(L("Clear redaction marks", "ล้างเครื่องหมายปกปิด"), "xmark", nil) { [unowned self] in clearRedaction(nil) })
        }
        let docTools = [row(L("Reduce file size", "ลดขนาดไฟล์"), "arrow.down.right.and.arrow.up.left", Tint.green) { [unowned self] in reduceFileSize(nil) },
                        row(L("Compare with another file", "เปรียบเทียบกับไฟล์อื่น"), "rectangle.split.2x1", Tint.blue) { [unowned self] in compareFiles(nil) },
                        row(L("Create link", "สร้างลิงก์"), "link", Tint.blue, tool: 8) { [unowned self] in useTool(8) },
                        row(L("Add bookmark for this page", "เพิ่ม bookmark ของหน้านี้"), "bookmark", Tint.amber) { [unowned self] in addBookmark(nil) },
                        row(L("Digital signatures", "ดูลายเซ็นและใบรับรอง"), "checkmark.seal", Tint.orange) { [unowned self] in showSignatures(nil) },
                        row(L("Document properties", "คุณสมบัติเอกสาร"), "info.circle", nil) { [unowned self] in showProperties(nil) }]
        switch paneTab {
        case 1:
            return [head(L("Content editing", "แก้ไขเนื้อหาในหน้า")),
                    row(L("Edit text and images", "แก้ไขข้อความและรูปภาพ"), "cursorarrow", Tint.violet, tool: 9) { [unowned self] in useTool(9) },
                    head(L("Add to page", "เพิ่มลงบนหน้า")), text, draw, highlight, image, undoRow,
                    head(L("Organize pages", "จัดการหน้า")), gridRow, rotate, rotateAllRow, up, down, insert, extract, delete, head(L("Decorate", "ตกแต่ง"))] + decorate
        case 2:
            return [head(L("Create PDF", "สร้าง PDF"))] + create + [head(L("Export from PDF", "ส่งออกจาก PDF"))] + export + [split]
        case 3:
            return [head(L("Sign", "เซ็นเอกสาร")), sign, stamp, image,
                    head(L("Certificates", "ใบรับรอง")), row(L("Digital signatures", "ดูลายเซ็นและใบรับรอง"), "checkmark.seal", Tint.orange) { [unowned self] in showSignatures(nil) }]
        case 4:
            var items = [head(L("Add comments", "เพิ่ม comment")),
                         row(L("Sticky note", "โน้ตแปะ"), "note.text", Tint.amber, tool: 4) { [unowned self] in useTool(4) }, stamp, highlight,
                         row(L("Underline text", "ขีดเส้นใต้ข้อความ"), "underline", Tint.pink, tool: 2) { [unowned self] in useTool(2) },
                         row(L("Strike through text", "ขีดฆ่าข้อความ"), "strikethrough", Tint.pink, tool: 3) { [unowned self] in useTool(3) }, draw, text,
                         row(L("Remove comments on this page", "ลบ comment ในหน้านี้"), "trash", nil) { [unowned self] in removeAnnotationsOnPage(nil) }]
            let list = commentList()
            items.append(head(L("Comments in the document", "comment ในเอกสาร") + " (\(list.count))"))
            for c in list {
                items.append(row(c.title, "text.bubble", nil) { [unowned self] in goToComment(c.ann, on: c.page) })
            }
            return items
        default:
            return [head(L("Create and combine", "สร้างและรวม"))] + create + [head(L("Edit and sign", "แก้ไขและเซ็น"))] + addRows + [sign,
                    head(L("Organize pages", "จัดการหน้า")), gridRow, split, extract, insert, rotate, rotateAllRow, crop, delete,
                    head(L("Export", "ส่งออก"))] + export + [head(L("Decorate and security", "ตกแต่งและความปลอดภัย"))] + decorate + security + [head(L("Document tools", "เครื่องมือเอกสาร"))] + docTools
        }
    }

    // MARK: menus opened from buttons

    private func popUp(_ menu: NSMenu, at p: NSPoint) { menu.popUp(positioning: nil, at: p, in: chrome) }
    /// The Menu button shows the same menus as the menu bar.
    func showMainMenu(at p: NSPoint) {
        let m = NSMenu()
        for top in (NSApp.mainMenu?.items ?? []).dropFirst() { if let c = top.copy() as? NSMenuItem { m.addItem(c) } }
        m.addItem(.separator())
        m.addItem(withTitle: L("About W-PDFViewer", "เกี่ยวกับ W-PDFViewer"), action: #selector(NSApplication.orderFrontStandardAboutPanel(_:)), keyEquivalent: "")
        m.addItem(withTitle: L("Quit", "ออก"), action: #selector(NSApplication.terminate(_:)), keyEquivalent: "")
        popUp(m, at: p)
    }
    private func item(_ title: String, _ sel: Selector, on: Bool = false) -> NSMenuItem {
        let it = NSMenuItem(title: title, action: sel, keyEquivalent: "")
        it.target = self
        it.state = on ? .on : .off
        return it
    }
    func showCreateMenu(at p: NSPoint) {
        let m = NSMenu()
        m.addItem(withTitle: L("Open…", "เปิด…"), action: #selector(NSDocumentController.openDocument(_:)), keyEquivalent: "")
        m.addItem(item(L("Combine Files…", "รวมไฟล์เป็น PDF เดียว…"), #selector(combineFiles(_:))))
        m.addItem(item(L("Create PDF from Images…", "สร้าง PDF จากรูปภาพ…"), #selector(combineFiles(_:))))
        popUp(m, at: p)
    }
    func showLayoutMenu() {
        let two = pdfView.displayMode == .twoUp || pdfView.displayMode == .twoUpContinuous
        let m = NSMenu()
        m.addItem(item(L("Single Page", "หน้าเดียว"), #selector(modeSingle(_:)), on: !two))
        m.addItem(item(L("Two Pages", "สองหน้า"), #selector(modeTwo(_:)), on: two && !pdfView.displaysAsBook))
        m.addItem(item(L("Book (Cover Page Alone)", "แบบหนังสือ (หน้าปกเดี่ยว)"), #selector(modeBook(_:)), on: two && pdfView.displaysAsBook))
        m.addItem(.separator())
        m.addItem(item(L("Continuous Scrolling", "เลื่อนหน้าต่อเนื่อง"), #selector(toggleContinuous(_:)), on: continuous))
        popUp(m, at: NSPoint(x: chrome.rcRail.minX - 4, y: chrome.rcRail.minY + 84))
    }
    func printCurrent() { tab?.doc.printDocument(nil) }
    func saveCurrent() { tab?.doc.save(nil) }

    // MARK: zoom and layout

    static func sliderPos(_ percent: CGFloat) -> CGFloat { max(0, min(1, log(max(10, min(800, percent)) / 10) / log(80))) }
    func setZoom(fromSlider pos: CGFloat) {
        pdfView.autoScales = false
        pdfView.scaleFactor = 10 * pow(80, max(0, min(1, pos))) / 100
        fitMode = 0
        refreshChrome()
    }
    @objc func zoomIn(_ sender: Any?) { pdfView.autoScales = false; pdfView.scaleFactor = min(8, pdfView.scaleFactor * 1.2); fitMode = 0; refreshChrome() }
    @objc func zoomOut(_ sender: Any?) { pdfView.autoScales = false; pdfView.scaleFactor = max(0.1, pdfView.scaleFactor / 1.2); fitMode = 0; refreshChrome() }
    @objc func actualSize(_ sender: Any?) { pdfView.autoScales = false; pdfView.scaleFactor = 1; fitMode = 0; refreshChrome() }
    @objc func fitWidth(_ sender: Any?) { pdfView.autoScales = true; fitMode = 1; refreshChrome() }
    @objc func fitPage(_ sender: Any?) {
        guard let page = pdfView.currentPage else { return }
        let b = page.bounds(for: pdfView.displayBox), vis = pdfView.bounds.size
        let rotated = page.rotation % 180 != 0
        let pw = rotated ? b.height : b.width, ph = rotated ? b.width : b.height
        guard pw > 0, ph > 0 else { return }
        let two = pdfView.displayMode == .twoUp || pdfView.displayMode == .twoUpContinuous
        pdfView.autoScales = false
        pdfView.scaleFactor = max(0.1, min((vis.width - 40) / (pw * (two ? 2 : 1)), (vis.height - 24) / ph))
        fitMode = 2
        refreshChrome()
    }

    private var continuous: Bool { pdfView.displayMode == .singlePageContinuous || pdfView.displayMode == .twoUpContinuous }
    private func setMode(two: Bool, book: Bool, continuous c: Bool) {
        let page = pdfView.currentPage
        pdfView.displaysAsBook = book
        pdfView.displayMode = two ? (c ? .twoUpContinuous : .twoUp) : (c ? .singlePageContinuous : .singlePage)
        if let page { pdfView.go(to: page) }
        refreshChrome()
    }
    @objc func modeSingle(_ sender: Any?) { setMode(two: false, book: false, continuous: continuous) }
    @objc func modeTwo(_ sender: Any?) { setMode(two: true, book: false, continuous: continuous) }
    @objc func modeBook(_ sender: Any?) { setMode(two: true, book: true, continuous: continuous) }
    @objc func toggleContinuous(_ sender: Any?) {
        let two = pdfView.displayMode == .twoUp || pdfView.displayMode == .twoUpContinuous
        setMode(two: two, book: pdfView.displaysAsBook, continuous: !continuous)
    }

    // MARK: right panel (thumbnails, bookmarks)

    func toggleSide(_ mode: Int) { sideMode = sideMode == mode ? 0 : mode; refreshChrome() }
    @objc func showThumbnails(_ sender: Any?) { sideMode = 1; refreshChrome() }
    @objc func showBookmarks(_ sender: Any?) { sideMode = 2; refreshChrome() }

    /// Bookmarks of the current tab: the file's own outline, or one built from its contents page.
    private func loadOutline() {
        guard let t = tab else { outline.reloadData(); return }
        if !t.outlineLoaded {
            t.outlineLoaded = true
            if let real = t.doc.pdf?.outlineRoot, real.numberOfChildren > 0 { t.outline = real; t.fromContents = false }
            else if let d = t.doc.pdf, let built = ContentsOutline.build(for: d) { t.outline = built; t.fromContents = true }
            else { t.outline = nil; t.fromContents = false }
        }
        outline.reloadData()
    }
    func sidebarRefresh() {
        thumbs.pdfView = nil
        thumbs.pdfView = pdfView
        tab?.outlineLoaded = false
        gridRefresh()
        loadOutline()
        refreshChrome()
    }
    var sidebarOutlineRoot: PDFOutline? { tab?.outline }

    func outlineView(_ o: NSOutlineView, numberOfChildrenOfItem item: Any?) -> Int { ((item as? PDFOutline) ?? tab?.outline)?.numberOfChildren ?? 0 }
    func outlineView(_ o: NSOutlineView, child index: Int, ofItem item: Any?) -> Any { ((item as? PDFOutline) ?? tab?.outline)!.child(at: index)! }
    func outlineView(_ o: NSOutlineView, isItemExpandable item: Any) -> Bool { ((item as? PDFOutline)?.numberOfChildren ?? 0) > 0 }
    func outlineView(_ o: NSOutlineView, viewFor tableColumn: NSTableColumn?, item: Any) -> NSView? {
        let id = NSUserInterfaceItemIdentifier("cell")
        let cell = (o.makeView(withIdentifier: id, owner: self) as? NSTableCellView) ?? {
            let c = NSTableCellView()
            let t = NSTextField(labelWithString: "")
            t.lineBreakMode = .byTruncatingTail
            t.translatesAutoresizingMaskIntoConstraints = false
            c.addSubview(t)
            c.textField = t
            NSLayoutConstraint.activate([t.leadingAnchor.constraint(equalTo: c.leadingAnchor, constant: 2), t.trailingAnchor.constraint(equalTo: c.trailingAnchor, constant: -2), t.centerYAnchor.constraint(equalTo: c.centerYAnchor)])
            c.identifier = id
            return c
        }()
        let top = o.level(forItem: item) == 0
        cell.textField?.font = top ? Fonts.medium(12.5) : Fonts.body(13)
        cell.textField?.textColor = Theme.current.text
        cell.textField?.stringValue = (item as? PDFOutline)?.label ?? ""
        return cell
    }
    @objc private func outlineClicked(_ sender: Any?) {
        guard let node = outline.item(atRow: outline.clickedRow) as? PDFOutline else { return }
        if let dest = node.destination { pdfView.go(to: dest) } else if let action = node.action { pdfView.perform(action) }
    }

    // MARK: pages

    @objc func nextPage(_ sender: Any?) { pdfView.goToNextPage(sender) }
    @objc func previousPage(_ sender: Any?) { pdfView.goToPreviousPage(sender) }
    @objc func firstPage(_ sender: Any?) { pdfView.goToFirstPage(sender) }
    @objc func lastPage(_ sender: Any?) { pdfView.goToLastPage(sender) }
    @objc func goBack(_ sender: Any?) { pdfView.goBack(sender) }
    @objc func goForward(_ sender: Any?) { pdfView.goForward(sender) }
    @objc func focusPageField(_ sender: Any?) { window?.makeFirstResponder(pageField) }

    @objc private func pageEntered(_ sender: NSTextField) {
        guard let doc = pdfView.document, let n = Int(sender.stringValue.trimmingCharacters(in: .whitespaces)), n >= 1, n <= doc.pageCount, let p = doc.page(at: n - 1) else { updatePageDisplay(); return }
        pdfView.go(to: p)
        window?.makeFirstResponder(pdfView)
    }
    @objc private func viewChanged(_ note: Notification) { updatePageDisplay(); overlay.needsDisplay = true; placeTyping() }
    @objc private func thumbnailsEdited(_ note: Notification) { DispatchQueue.main.async { [weak self] in self?.pagesWereDragged(); self?.updatePageDisplay() } }   // pages were reordered by dragging
    func updatePageDisplay() {
        if pageField.currentEditor() == nil { pageField.stringValue = hasDoc ? "\(pageNumber)" : "" }
        chrome.needsDisplay = true
    }

    // MARK: search

    @objc func focusSearch(_ sender: Any?) { window?.makeFirstResponder(findField) }
    @objc private func searchSubmitted(_ sender: NSTextField) {
        let q = sender.stringValue.trimmingCharacters(in: .whitespacesAndNewlines)
        if q.isEmpty { clearSearch(); return }
        if q == lastQuery, !matches.isEmpty { findNext(nil); return }
        startSearch(q)
    }
    func testFind(_ q: String) { findField.stringValue = q; startSearch(q) }
    private func startSearch(_ q: String) {
        guard let doc = pdfView.document else { return }
        doc.cancelFindString()
        matches.removeAll(); matchIndex = -1; lastQuery = q
        pdfView.highlightedSelections = nil
        searchStatus = L("Searching…", "กำลังค้นหา…")
        refreshChrome()
        doc.beginFindString(q, withOptions: [.caseInsensitive])
    }
    private func clearSearch() {
        pdfView.document?.cancelFindString()
        matches.removeAll(); matchIndex = -1; lastQuery = ""; searchStatus = ""
        pdfView.highlightedSelections = nil
        pdfView.clearSelection()
        chrome?.rebuild()
    }
    @objc private func foundMatch(_ note: Notification) {
        guard (note.object as? PDFDocument) === pdfView.document, !lastQuery.isEmpty, let sel = note.userInfo?["PDFDocumentFoundSelection"] as? PDFSelection else { return }
        sel.color = NSColor.systemYellow.withAlphaComponent(0.55)
        matches.append(sel)
        if matches.count == 1 { show(match: 0) }
    }
    @objc private func searchEnded(_ note: Notification) {
        guard (note.object as? PDFDocument) === pdfView.document, !lastQuery.isEmpty else { return }
        pdfView.highlightedSelections = matches.isEmpty ? nil : matches
        searchStatus = matches.isEmpty ? L("No matches", "ไม่พบข้อความ") : "\(matchIndex + 1) / \(matches.count)"
        refreshChrome()
    }
    private func show(match i: Int) {
        guard !matches.isEmpty else { return }
        matchIndex = (i % matches.count + matches.count) % matches.count
        let sel = matches[matchIndex]
        pdfView.setCurrentSelection(sel, animate: true)
        pdfView.go(to: sel)
        searchStatus = "\(matchIndex + 1) / \(matches.count)"
        refreshChrome()
    }
    @objc func findNext(_ sender: Any?) { if matches.isEmpty { focusSearch(nil) } else { show(match: matchIndex + 1) } }
    @objc func findPrevious(_ sender: Any?) { if matches.isEmpty { focusSearch(nil) } else { show(match: matchIndex - 1) } }
    func controlTextDidChange(_ note: Notification) {
        if (note.object as? NSTextField) === findField, findField.stringValue.isEmpty { clearSearch() }
    }

    // MARK: comment and edit tools
    // A tool button arms the tool, like on Windows; the mouse work on the page is in handleTool (Edit.swift).
    // Tool numbers: 1 highlight, 2 underline, 3 strike, 4 note, 5 text, 6 draw, 7 mark for redaction, 8 link,
    // 9 edit objects and text, 10 place a picture. Esc ends the tool.

    func useTool(_ n: Int) {
        guard hasDoc else { return }
        if n <= 3, !((pdfView.currentSelection?.string ?? "").isEmpty) {   // text is already selected: mark it straight away
            switch n {
            case 1: highlightSelection(nil)
            case 2: underlineSelection(nil)
            default: strikeSelection(nil)
            }
            return
        }
        endTyping(commit: true)
        selectObject(nil)
        armedTool = armedTool == n ? 0 : n
        if armedTool != 0 { pdfView.clearSelection() }
        refreshChrome()
    }
    /// The bold line at the left of the option bar: the same words as on Windows.
    var toolHint: String {
        switch armedTool {
        case 9, 0: return L("Edit: click to select, drag to move, double-click text to edit", "แก้ไข: คลิกเพื่อเลือก ลากเพื่อย้าย ดับเบิลคลิกข้อความเพื่อแก้")
        case 5: return L("Add text: click on the page and start typing", "เพิ่มข้อความ: คลิกบนหน้าแล้วพิมพ์ได้เลย")
        case 6: return L("Draw: drag on the page", "วาดหรือเขียน: ลากเมาส์บนหน้า")
        case 4: return L("Note: click where you want it, then type", "โน้ต: คลิกตำแหน่งที่ต้องการแล้วพิมพ์")
        case 2: return L("Underline: drag across text", "ขีดเส้นใต้: ลากเลือกข้อความ")
        case 3: return L("Strike through: drag across text", "ขีดฆ่า: ลากเลือกข้อความ")
        case 7: return L("Redact: drag a box over what must be hidden, then choose Apply redaction", "ปกปิดข้อมูล: ลากกรอบคลุมส่วนที่ต้องการปิด แล้วเลือก ปกปิดถาวร")
        case 8: return L("Link: drag a box where the link goes", "ลิงก์: ลากกรอบตรงที่ต้องการวางลิงก์")
        default: return L("Highlight: drag across text", "ไฮไลต์: ลากเลือกข้อความ")
        }
    }
    func installToolMonitor() {
        outline.menu = bookmarkMenu()
        setupGrid()
        NSEvent.addLocalMonitorForEvents(matching: [.leftMouseDown]) { [unowned self] e in
            if e.window === window, hasDoc {
                let p = chrome.convert(e.locationInWindow, from: nil)
                if (!thumbs.isHidden && thumbs.frame.contains(p)) || (!grid.isHidden && grid.frame.contains(p)) { rememberBeforeDrag() }
            }
            return e
        }
        NSEvent.addLocalMonitorForEvents(matching: [.leftMouseDown, .leftMouseDragged, .leftMouseUp, .keyDown, .mouseMoved]) { [unowned self] e in handleTool(e) }
        installEditObservers()
    }

    @objc func highlightSelection(_ sender: Any?) { markup(.highlight, color: Prefs.highlight.withAlphaComponent(0.5), name: L("Highlight", "ไฮไลต์")) }

    // MARK: menu state

    @objc func validateMenuItem(_ item: NSMenuItem) -> Bool {
        let two = pdfView.displayMode == .twoUp || pdfView.displayMode == .twoUpContinuous
        let needsDoc: [Selector] = [#selector(zoomIn(_:)), #selector(zoomOut(_:)), #selector(actualSize(_:)), #selector(fitWidth(_:)), #selector(fitPage(_:)), #selector(nextPage(_:)), #selector(previousPage(_:)),
                                    #selector(firstPage(_:)), #selector(lastPage(_:)), #selector(focusPageField(_:)), #selector(showThumbnails(_:)), #selector(showBookmarks(_:)), #selector(findNext(_:)), #selector(findPrevious(_:)),
                                    #selector(addNote(_:)), #selector(addTextBox(_:)), #selector(removeAnnotationsOnPage(_:)), #selector(rotateRight(_:)), #selector(rotateLeft(_:)), #selector(extractPage(_:)),
                                    #selector(insertFiles(_:)), #selector(cropPages(_:)), #selector(splitDocument(_:)), #selector(compareFiles(_:)), #selector(protectWithPassword(_:))]
        if let a = item.action, needsDoc.contains(a), !hasDoc { return false }
        switch item.action {
        case #selector(modeSingle(_:)): item.state = !two ? .on : .off; return hasDoc
        case #selector(modeTwo(_:)): item.state = two && !pdfView.displaysAsBook ? .on : .off; return hasDoc
        case #selector(modeBook(_:)): item.state = two && pdfView.displaysAsBook ? .on : .off; return hasDoc
        case #selector(toggleContinuous(_:)): item.state = continuous ? .on : .off; return hasDoc
        case #selector(fitWidth(_:)): item.state = fitMode == 1 ? .on : .off
        case #selector(fitPage(_:)): item.state = fitMode == 2 ? .on : .off
        case #selector(togglePane): item.state = showPane ? .on : .off
        case #selector(goBack(_:)): return hasDoc && pdfView.canGoBack
        case #selector(goForward(_:)): return hasDoc && pdfView.canGoForward
        case #selector(highlightSelection(_:)), #selector(underlineSelection(_:)), #selector(strikeSelection(_:)): return hasDoc && !((pdfView.currentSelection?.string ?? "").isEmpty)
        case #selector(deletePage(_:)): return pageCount > 1
        case #selector(nextTab(_:)): return tabs.count > 1
        default: break
        }
        return true
    }
}
