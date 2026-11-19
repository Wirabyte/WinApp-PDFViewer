// Export to Word. The system's own Word writer drops pictures, so the .docx file (a zip of XML files) is written here:
// the text of each page with its fonts, sizes, bold, italic and colours, followed by the pictures of that page.
import Cocoa
import PDFKit

enum Zip {
    private static let table: [UInt32] = (0..<256).map { n -> UInt32 in
        var c = UInt32(n)
        for _ in 0..<8 { c = c & 1 != 0 ? 0xEDB88320 ^ (c >> 1) : c >> 1 }
        return c
    }
    static func crc32(_ d: Data) -> UInt32 {
        var c: UInt32 = 0xFFFFFFFF
        for b in d { c = table[Int((c ^ UInt32(b)) & 0xFF)] ^ (c >> 8) }
        return c ^ 0xFFFFFFFF
    }
    /// A zip archive with the files stored as they are (no compression), which every zip reader understands.
    static func store(_ files: [(String, Data)]) -> Data {
        var out = Data(), central = Data()
        func le16(_ v: Int) -> [UInt8] { [UInt8(v & 255), UInt8(v >> 8 & 255)] }
        func le32(_ v: UInt32) -> [UInt8] { [UInt8(v & 255), UInt8(v >> 8 & 255), UInt8(v >> 16 & 255), UInt8(v >> 24 & 255)] }
        for (name, data) in files {
            let n = Array(name.utf8), crc = crc32(data), size = UInt32(data.count), offset = UInt32(out.count)
            let common = le16(20) + le16(0x0800) + le16(0) + le16(0) + le16(0x21) + le32(crc) + le32(size) + le32(size) + le16(n.count) + le16(0)
            out.append(contentsOf: [0x50, 0x4b, 0x03, 0x04] + common + n)
            out.append(data)
            central.append(contentsOf: [0x50, 0x4b, 0x01, 0x02] + le16(20) + common + le16(0) + le16(0) + le16(0) + le32(0) + le32(offset) + n)
        }
        let start = UInt32(out.count)
        out.append(central)
        out.append(contentsOf: [0x50, 0x4b, 0x05, 0x06] + le16(0) + le16(0) + le16(files.count) + le16(files.count) + le32(UInt32(central.count)) + le32(start) + le16(0))
        return out
    }
}

enum Docx {
    static func esc(_ s: String) -> String {
        var out = ""
        for u in s.unicodeScalars {
            switch u {
            case "&": out += "&amp;"
            case "<": out += "&lt;"
            case ">": out += "&gt;"
            case "\"": out += "&quot;"
            default: if u.value >= 0x20 || u == "\t" { out.unicodeScalars.append(u) }   // control characters are not allowed in XML
            }
        }
        return out
    }
    /// The pictures of a page as JPEG files: (object number, bytes, width, height in pixels).
    static func pictures(_ raw: RawDoc, page index: Int) -> [(Int, Data, Int, Int)] {
        guard index < raw.pageList.count else { return [] }
        let res = raw.resolve(raw.pageList[index].dict["Resources"] ?? .null)
        guard case .dict(let items) = raw.resolve(res["XObject"] ?? .null) else { return [] }
        var out: [(Int, Data, Int, Int)] = []
        for (_, v) in items {
            guard case .ref(let n) = v, let (o, range) = raw.obj(n), let range, o["Subtype"]?.nameValue == "Image",
                  let w = o["Width"]?.int, let h = o["Height"]?.int, w >= 24, h >= 24, o["ImageMask"] == nil else { continue }
            let bytes = raw.streamBytes(n, range)
            var filter = ""
            if let f = o["Filter"] { var d = Data(); raw.resolve(f).write(to: &d); filter = String(decoding: d, as: UTF8.self) }
            if filter.contains("DCTDecode"), !filter.contains("Flate") {
                out.append((n, bytes, w, h))
            } else if filter.contains("FlateDecode"), !filter.contains("DCT"), o["DecodeParms"] == nil, bytes.count > 6,
                      let plain = try? (bytes.subdata(in: 2..<bytes.count) as NSData).decompressed(using: .zlib) as Data, plain.count == w * h * 3,
                      let provider = CGDataProvider(data: plain as CFData),
                      let cg = CGImage(width: w, height: h, bitsPerComponent: 8, bitsPerPixel: 24, bytesPerRow: w * 3, space: CGColorSpaceCreateDeviceRGB(),
                                       bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.none.rawValue), provider: provider, decode: nil, shouldInterpolate: true, intent: .defaultIntent),
                      let jpg = NSBitmapImageRep(cgImage: cg).representation(using: .jpeg, properties: [.compressionFactor: 0.9]) {
                out.append((n, jpg, w, h))
            }
        }
        return out.sorted { $0.0 < $1.0 }
    }
    private static func runs(_ text: NSAttributedString) -> String {
        var xml = ""
        let whole = text.string as NSString
        var start = 0
        while start <= whole.length {
            let lineEnd = whole.range(of: "\n", options: [], range: NSRange(location: start, length: whole.length - start)).location
            let end = lineEnd == NSNotFound ? whole.length : lineEnd
            xml += "<w:p>"
            if end > start {
                text.enumerateAttributes(in: NSRange(location: start, length: end - start)) { attrs, range, _ in
                    let piece = whole.substring(with: range)
                    guard !piece.isEmpty else { return }
                    var props = ""
                    if let f = attrs[.font] as? NSFont {
                        let fam = esc(f.familyName ?? f.fontName)
                        props += "<w:rFonts w:ascii=\"\(fam)\" w:hAnsi=\"\(fam)\" w:cs=\"\(fam)\"/>"
                        let traits = NSFontManager.shared.traits(of: f)
                        if traits.contains(.boldFontMask) { props += "<w:b/><w:bCs/>" }
                        if traits.contains(.italicFontMask) { props += "<w:i/><w:iCs/>" }
                        let half = max(8, min(288, Int((f.pointSize * 2).rounded())))
                        props += "<w:sz w:val=\"\(half)\"/><w:szCs w:val=\"\(half)\"/>"
                    }
                    if let c = (attrs[.foregroundColor] as? NSColor)?.usingColorSpace(.sRGB) {
                        let hex = String(format: "%02X%02X%02X", Int(c.redComponent * 255), Int(c.greenComponent * 255), Int(c.blueComponent * 255))
                        if hex != "000000" { props += "<w:color w:val=\"\(hex)\"/>" }
                    }
                    xml += "<w:r><w:rPr>\(props)</w:rPr><w:t xml:space=\"preserve\">\(esc(piece))</w:t></w:r>"
                }
            }
            xml += "</w:p>"
            if lineEnd == NSNotFound { break }
            start = end + 1
        }
        return xml
    }
    static func make(_ doc: PDFDocument, raw: RawDoc?) -> Data {
        var body = "", rels = "", media: [(String, Data)] = [], named: [Int: Int] = [:], drawing = 0
        for i in 0..<doc.pageCount {
            guard let page = doc.page(at: i) else { continue }
            if i > 0 { body += "<w:p><w:r><w:br w:type=\"page\"/></w:r></w:p>" }
            body += runs(page.attributedString ?? NSAttributedString(string: page.string ?? ""))
            guard let raw else { continue }
            for (num, bytes, w, h) in pictures(raw, page: i) {
                if named[num] == nil {
                    named[num] = media.count + 1
                    media.append(("word/media/image\(media.count + 1).jpeg", bytes))
                    rels += "<Relationship Id=\"rIdImg\(media.count)\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/image\" Target=\"media/image\(media.count).jpeg\"/>"
                }
                let id = named[num]!
                drawing += 1
                // Shown at 96 pixels per inch, but never wider than the text area (6.3 inches).
                var cx = w * 9525, cy = h * 9525
                let maxW = 5_760_000
                if cx > maxW { cy = Int(Double(cy) * Double(maxW) / Double(cx)); cx = maxW }
                body += "<w:p><w:r><w:drawing><wp:inline distT=\"0\" distB=\"0\" distL=\"0\" distR=\"0\"><wp:extent cx=\"\(cx)\" cy=\"\(cy)\"/><wp:docPr id=\"\(drawing)\" name=\"Picture \(drawing)\"/>"
                    + "<a:graphic xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\"><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/picture\">"
                    + "<pic:pic xmlns:pic=\"http://schemas.openxmlformats.org/drawingml/2006/picture\"><pic:nvPicPr><pic:cNvPr id=\"\(drawing)\" name=\"image\(id).jpeg\"/><pic:cNvPicPr/></pic:nvPicPr>"
                    + "<pic:blipFill><a:blip r:embed=\"rIdImg\(id)\"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill>"
                    + "<pic:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"\(cx)\" cy=\"\(cy)\"/></a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></pic:spPr></pic:pic>"
                    + "</a:graphicData></a:graphic></wp:inline></w:drawing></w:r></w:p>"
            }
        }
        let head = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        let document = head + "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" xmlns:wp=\"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing\"><w:body>"
            + body + "<w:sectPr><w:pgSz w:w=\"11906\" w:h=\"16838\"/><w:pgMar w:top=\"1134\" w:right=\"1134\" w:bottom=\"1134\" w:left=\"1134\" w:header=\"708\" w:footer=\"708\" w:gutter=\"0\"/></w:sectPr></w:body></w:document>"
        let types = head + "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
            + "<Default Extension=\"xml\" ContentType=\"application/xml\"/><Default Extension=\"jpeg\" ContentType=\"image/jpeg\"/>"
            + "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/></Types>"
        let top = head + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/></Relationships>"
        let docRels = head + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">" + rels + "</Relationships>"
        return Zip.store([("[Content_Types].xml", Data(types.utf8)), ("_rels/.rels", Data(top.utf8)), ("word/document.xml", Data(document.utf8)), ("word/_rels/document.xml.rels", Data(docRels.utf8))] + media)
    }
}
