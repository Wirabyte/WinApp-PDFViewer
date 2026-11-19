// Which font a piece of page text is set in, so that editing it keeps the look of the document.
// PDFKit only reports the font it would draw with, which is often a stand-in. Here the page's drawing commands are read
// for the font and size in force where the text starts; the font is then looked for on this Mac by its name, and when it
// is not installed the copy embedded in the PDF is used, provided it can show the characters of the text.
import Cocoa
import PDFKit
import CoreText

struct PageFont {
    var font: NSFont
    var bold: Bool
    var italic: Bool
    var source: String      // "installed" or "embedded", for the test log
    var pdfName: String
}

private final class FontScan {
    var ctm = CGAffineTransform.identity, stack: [CGAffineTransform] = []
    var tm = CGAffineTransform.identity, tlm = CGAffineTransform.identity
    var leading: CGFloat = 0, size: CGFloat = 0
    var font: CGPDFDictionaryRef?
    var cs: CGPDFContentStreamRef?
    var runs: [(font: CGPDFDictionaryRef, size: CGFloat, at: CGPoint)] = []
    func move(_ tx: CGFloat, _ ty: CGFloat) { tlm = CGAffineTransform(translationX: tx, y: ty).concatenating(tlm); tm = tlm }
    func show() {
        guard let font else { return }
        let m = tm.concatenating(ctm)
        runs.append((font, size * abs(m.a * m.d - m.b * m.c).squareRoot(), CGPoint.zero.applying(m)))
    }
}
private func fontScan(_ info: UnsafeMutableRawPointer?) -> FontScan { Unmanaged<FontScan>.fromOpaque(info!).takeUnretainedValue() }
private func fontNumbers(_ sc: CGPDFScannerRef, _ n: Int) -> [CGFloat]? {
    var v = [CGPDFReal](repeating: 0, count: n)
    for i in (0..<n).reversed() { if !CGPDFScannerPopNumber(sc, &v[i]) { return nil } }
    return v
}
enum PageFonts {
    private static var runCache: [ObjectIdentifier: [(font: CGPDFDictionaryRef, size: CGFloat, at: CGPoint)]] = [:]
    private static var keep: [CGPDFPage] = []   // the font dictionaries above belong to these pages

    /// Every place on the page where text starts, with the font and the size in page units.
    private static func runs(_ page: PDFPage) -> [(font: CGPDFDictionaryRef, size: CGFloat, at: CGPoint)] {
        if let c = runCache[ObjectIdentifier(page)] { return c }
        guard let ref = page.pageRef, let t = CGPDFOperatorTableCreate() else { return [] }
        let st = FontScan()
        CGPDFOperatorTableSetCallback(t, "q") { _, i in let s = fontScan(i); s.stack.append(s.ctm) }
        CGPDFOperatorTableSetCallback(t, "Q") { _, i in let s = fontScan(i); if let l = s.stack.popLast() { s.ctm = l } }
        CGPDFOperatorTableSetCallback(t, "cm") { sc, i in
            guard let v = fontNumbers(sc, 6) else { return }
            let s = fontScan(i); s.ctm = CGAffineTransform(a: v[0], b: v[1], c: v[2], d: v[3], tx: v[4], ty: v[5]).concatenating(s.ctm)
        }
        CGPDFOperatorTableSetCallback(t, "BT") { _, i in let s = fontScan(i); s.tm = .identity; s.tlm = .identity }
        CGPDFOperatorTableSetCallback(t, "Tf") { sc, i in
            let s = fontScan(i)
            var size: CGPDFReal = 0, name: UnsafePointer<CChar>?
            guard CGPDFScannerPopNumber(sc, &size), CGPDFScannerPopName(sc, &name), let name, let cs = s.cs, let obj = CGPDFContentStreamGetResource(cs, "Font", name) else { return }
            var d: CGPDFDictionaryRef?
            if CGPDFObjectGetValue(obj, .dictionary, &d), let d { s.font = d; s.size = size }
        }
        CGPDFOperatorTableSetCallback(t, "Td") { sc, i in if let v = fontNumbers(sc, 2) { fontScan(i).move(v[0], v[1]) } }
        CGPDFOperatorTableSetCallback(t, "TD") { sc, i in if let v = fontNumbers(sc, 2) { let s = fontScan(i); s.leading = -v[1]; s.move(v[0], v[1]) } }
        CGPDFOperatorTableSetCallback(t, "TL") { sc, i in if let v = fontNumbers(sc, 1) { fontScan(i).leading = v[0] } }
        CGPDFOperatorTableSetCallback(t, "Tm") { sc, i in
            guard let v = fontNumbers(sc, 6) else { return }
            let s = fontScan(i); s.tlm = CGAffineTransform(a: v[0], b: v[1], c: v[2], d: v[3], tx: v[4], ty: v[5]); s.tm = s.tlm
        }
        CGPDFOperatorTableSetCallback(t, "T*") { _, i in let s = fontScan(i); s.move(0, -s.leading) }
        CGPDFOperatorTableSetCallback(t, "Tj") { _, i in fontScan(i).show() }
        CGPDFOperatorTableSetCallback(t, "TJ") { _, i in fontScan(i).show() }
        CGPDFOperatorTableSetCallback(t, "'") { _, i in let s = fontScan(i); s.move(0, -s.leading); s.show() }
        CGPDFOperatorTableSetCallback(t, "\"") { _, i in let s = fontScan(i); s.move(0, -s.leading); s.show() }
        let cs = CGPDFContentStreamCreateWithPage(ref)
        st.cs = cs
        let scanner = CGPDFScannerCreate(cs, t, Unmanaged.passUnretained(st).toOpaque())
        CGPDFScannerScan(scanner)
        CGPDFScannerRelease(scanner)
        CGPDFContentStreamRelease(cs)
        CGPDFOperatorTableRelease(t)
        keep.append(ref)
        runCache[ObjectIdentifier(page)] = st.runs
        return st.runs
    }

    private static func name(_ d: CGPDFDictionaryRef, _ key: String) -> String? {
        var p: UnsafePointer<CChar>?
        return CGPDFDictionaryGetName(d, key, &p) ? p.map { String(cString: $0) } : nil
    }
    /// The font program stored in the PDF for a font, when there is one.
    private static func program(_ font: CGPDFDictionaryRef) -> Data? {
        var holder = font
        var kids: CGPDFArrayRef?
        if CGPDFDictionaryGetArray(font, "DescendantFonts", &kids), let kids {   // composite font: the real one is its descendant
            var d: CGPDFDictionaryRef?
            if CGPDFArrayGetDictionary(kids, 0, &d), let d { holder = d }
        }
        var desc: CGPDFDictionaryRef?
        guard CGPDFDictionaryGetDictionary(holder, "FontDescriptor", &desc), let desc else { return nil }
        for key in ["FontFile2", "FontFile3", "FontFile"] {
            var s: CGPDFStreamRef?
            var format = CGPDFDataFormat.raw
            if CGPDFDictionaryGetStream(desc, key, &s), let s, let data = CGPDFStreamCopyData(s, &format) { return data as Data }
        }
        return nil
    }
    private static var registered: [String: String] = [:]   // PDF font name: PostScript name it was registered under ("" = unusable)

    /// A font of this Mac for a PDF font name such as "ABCDEF+THSarabunNew-Bold" or "Arial,BoldItalic".
    static func installed(_ pdfName: String, size: CGFloat) -> (NSFont, Bool, Bool)? {
        var n = pdfName
        if let plus = n.firstIndex(of: "+"), n.distance(from: n.startIndex, to: plus) == 6 { n = String(n[n.index(after: plus)...]) }
        let low = n.lowercased()
        let bold = low.contains("bold") || low.contains("black") || low.contains("heavy"), italic = low.contains("italic") || low.contains("oblique")
        if let f = NSFont(name: n, size: size) { return (f, bold, italic) }
        var fam = n
        for sep in [",", "-"] { if let i = fam.firstIndex(of: Character(sep)) { fam = String(fam[..<i]) } }
        for suffix in ["PSMT", "MT", "PS"] where fam.hasSuffix(suffix) && fam.count > suffix.count + 2 { fam.removeLast(suffix.count) }
        for word in ["BoldItalic", "BoldOblique", "SemiBold", "Bold", "Italic", "Oblique", "Regular", "Medium", "Light"] where fam.hasSuffix(word) && fam.count > word.count + 2 { fam.removeLast(word.count) }
        let key = fam.lowercased().filter { $0.isLetter || $0.isNumber }
        guard !key.isEmpty, let family = NSFontManager.shared.availableFontFamilies.first(where: { $0.lowercased().filter { $0.isLetter || $0.isNumber } == key }) else { return nil }
        var traits: NSFontTraitMask = []
        if bold { traits.insert(.boldFontMask) }
        if italic { traits.insert(.italicFontMask) }
        guard let f = NSFontManager.shared.font(withFamily: family, traits: traits, weight: bold ? 9 : 5, size: size) else { return nil }
        return (f, bold, italic)
    }
    /// The embedded copy of a font, made available to this process. Only returned when it can show the given text: the
    /// fonts inside PDFs are usually cut down to the characters the document uses and often carry no character table at all.
    private static func embedded(_ pdfName: String, _ dict: CGPDFDictionaryRef, size: CGFloat, text: String) -> NSFont? {
        if registered[pdfName] == nil {
            registered[pdfName] = ""
            if let data = program(dict), let provider = CGDataProvider(data: data as CFData), let cg = CGFont(provider), CTFontManagerRegisterGraphicsFont(cg, nil),
               let ps = cg.postScriptName as String? { registered[pdfName] = ps }
        }
        guard let ps = registered[pdfName], !ps.isEmpty, let f = NSFont(name: ps, size: size) else { return nil }
        let chars = Array(text.utf16.filter { $0 > 32 })
        guard !chars.isEmpty else { return nil }
        var glyphs = [CGGlyph](repeating: 0, count: chars.count)
        _ = CTFontGetGlyphsForCharacters(f as CTFont, chars, &glyphs, chars.count)
        let shown = glyphs.filter { $0 != 0 }.count
        return Double(shown) >= Double(chars.count) * 0.97 ? f : nil
    }

    /// The font and size of the text line with the given box, looked up where the line starts (or just left of x).
    static func font(on page: PDFPage, line b: NSRect, x: CGFloat, text: String) -> PageFont? {
        let inLine = runs(page).filter { $0.at.y >= b.minY - 2 && $0.at.y <= b.maxY && $0.at.x >= b.minX - 6 && $0.at.x <= b.maxX }
        guard let run = inLine.filter({ $0.at.x <= x + 1 }).max(by: { $0.at.x < $1.at.x }) ?? inLine.min(by: { $0.at.x < $1.at.x }), run.size > 1 else { return nil }
        let pdfName = name(run.font, "BaseFont") ?? ""
        let size = (run.size * 2).rounded() / 2
        if let (f, bold, italic) = installed(pdfName, size: size) { return PageFont(font: f, bold: bold, italic: italic, source: "installed", pdfName: pdfName) }
        if let f = embedded(pdfName, run.font, size: size, text: text) {
            let low = pdfName.lowercased()
            return PageFont(font: f, bold: low.contains("bold"), italic: low.contains("italic") || low.contains("oblique"), source: "embedded", pdfName: pdfName)
        }
        return nil
    }
    /// For the test log: what the page says about the font at a line, found or not.
    static func describe(on page: PDFPage, line b: NSRect, x: CGFloat) -> String {
        let inLine = runs(page).filter { $0.at.y >= b.minY - 2 && $0.at.y <= b.maxY && $0.at.x >= b.minX - 6 && $0.at.x <= b.maxX }
        guard let run = inLine.min(by: { $0.at.x < $1.at.x }) else { return "no run (\(runs(page).count) on page)" }
        return "\(name(run.font, "BaseFont") ?? "?") \(run.size) program=\(program(run.font)?.count ?? -1)"
    }
    static var lastNote = ""
    static func forget() { runCache.removeAll(); keep.removeAll() }
}
