// Reduce File Size: the pictures inside the PDF are compressed again as JPEG (and made smaller when they are huge).
// PDFKit and Quartz filters cannot do this (they make files larger), so the file structure is rewritten here.
// Input is always a file freshly written by PDFKit, whose structure is plain: a classic xref table, no object streams.
import Cocoa
import PDFKit
import ImageIO
import UniformTypeIdentifiers

enum Shrinker {
    static var why = ""   // where the last run stopped, for the test log
    private static func find(_ needle: String, in d: Data, from: Int, to: Int? = nil) -> Int? {
        let n = Data(needle.utf8), end = to ?? d.count
        guard from >= 0, from < end else { return nil }
        return d.range(of: n, options: [], in: from..<end)?.lowerBound
    }
    private static func text(_ d: Data, _ r: Range<Int>) -> String { String(data: d.subdata(in: r), encoding: .isoLatin1) ?? "" }
    private static func firstMatch(_ pattern: String, _ s: String) -> [String]? {
        guard let re = try? NSRegularExpression(pattern: pattern), let m = re.firstMatch(in: s, range: NSRange(location: 0, length: (s as NSString).length)) else { return nil }
        return (0..<m.numberOfRanges).map { m.range(at: $0).location == NSNotFound ? "" : (s as NSString).substring(with: m.range(at: $0)) }
    }
    private static func strip(_ pattern: String, _ s: String) -> String {
        (try? NSRegularExpression(pattern: pattern))?.stringByReplacingMatches(in: s, range: NSRange(location: 0, length: (s as NSString).length), withTemplate: "") ?? s
    }
    private static func jpeg(_ image: CGImage, quality: Double, maxPixels: Int) -> (Data, Int, Int)? {
        var img = image
        let big = max(img.width, img.height)
        if big > maxPixels {
            let k = CGFloat(maxPixels) / CGFloat(big), w = max(1, Int(CGFloat(img.width) * k)), h = max(1, Int(CGFloat(img.height) * k))
            guard let ctx = CGContext(data: nil, width: w, height: h, bitsPerComponent: 8, bytesPerRow: 0, space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue) else { return nil }
            ctx.interpolationQuality = .high
            ctx.draw(img, in: CGRect(x: 0, y: 0, width: w, height: h))
            guard let small = ctx.makeImage() else { return nil }
            img = small
        }
        let out = NSMutableData()
        guard let dest = CGImageDestinationCreateWithData(out, UTType.jpeg.identifier as CFString, 1, nil) else { return nil }
        CGImageDestinationAddImage(dest, img, [kCGImageDestinationLossyCompressionQuality: quality] as CFDictionary)
        guard CGImageDestinationFinalize(dest) else { return nil }
        return (out as Data, img.width, img.height)
    }

    /// Returns the rewritten file, or nil when the structure is not the plain one expected.
    /// With recompress false the pictures are left alone and only unused bytes are dropped (PDFKit keeps a dead copy of
    /// the file it loaded in front of what it writes, which doubles the size of every save).
    static func shrink(_ d: Data, quality: Double = 1, maxPixels: Int = .max, recompress: Bool = true) -> Data? {
        // --- the xref table ---
        guard let sx = d.range(of: Data("startxref".utf8), options: .backwards)?.lowerBound,
              let xrefAt = Int(text(d, (sx + 9)..<min(d.count, sx + 40)).trimmingCharacters(in: .whitespacesAndNewlines).components(separatedBy: .newlines).first ?? ""),
              xrefAt > 0, xrefAt < d.count, text(d, xrefAt..<min(d.count, xrefAt + 4)) == "xref",
              let trailerAt = find("trailer", in: d, from: xrefAt, to: sx) else { why = "no xref table"; return nil }
        let lines = text(d, xrefAt..<trailerAt).components(separatedBy: .newlines).map { $0.trimmingCharacters(in: .whitespaces) }.filter { !$0.isEmpty }
        guard lines.count >= 2, let head = Optional(lines[1].split(separator: " ")), head.count == 2, head[0] == "0", let count = Int(head[1]), lines.count == count + 2 else { why = "xref shape: \(lines.count) lines, second is \(lines.count > 1 ? lines[1] : "")"; return nil }
        var offsets = [Int](repeating: -1, count: count)     // -1 = free entry
        for i in 0..<count {
            let p = lines[i + 2].split(separator: " ")
            guard p.count == 3, let off = Int(p[0]) else { why = "xref entry \(i): \(lines[i + 2])"; return nil }
            if p[2] == "n" { offsets[i] = off }
        }
        let order = (0..<count).filter { offsets[$0] >= 0 }.sorted { offsets[$0] < offsets[$1] }
        guard let firstNum = order.first else { return nil }
        func body(_ num: Int) -> Range<Int>? {
            guard num >= 0, num < count, offsets[num] >= 0, let k = order.firstIndex(of: num) else { return nil }
            return offsets[num]..<(k + 1 < order.count ? offsets[order[k + 1]] : xrefAt)
        }
        func intObject(_ num: Int) -> Int? {
            guard let r = body(num), r.count < 200 else { return nil }
            return firstMatch("obj\\s+(\\d+)\\s+endobj", text(d, r)).flatMap { Int($0[1]) }
        }
        // Pictures used as transparency masks stay exactly as they are.
        var masks = Set<Int>()
        // --- rewrite ---
        // Only the two header lines are kept from the front: anything else before the first live object is dead data.
        var headEnd = 0, seen = 0
        while headEnd < min(d.count, 64), seen < 2 { if d[headEnd] == 0x0a { seen += 1 }; headEnd += 1 }
        var out = Data(d[0..<min(headEnd, offsets[firstNum])])
        var newOffsets = offsets
        var changed = 0
        var parts: [(Int, Range<Int>, String?)] = []   // object number, original bytes, header text when it is a picture
        for num in order {
            guard let r = body(num) else { return nil }
            var header: String?
            if let s = find("stream", in: d, from: r.lowerBound, to: min(r.upperBound, r.lowerBound + 4000)) {
                let h = text(d, r.lowerBound..<s)
                if h.range(of: "/Subtype\\s*/Image", options: .regularExpression) != nil {
                    header = h
                    if let m = firstMatch("/SMask\\s+(\\d+)\\s+\\d+\\s+R", h), let n = Int(m[1]) { masks.insert(n) }
                }
            }
            parts.append((num, r, header))
        }
        for (num, r, header) in parts {
            newOffsets[num] = out.count
            guard recompress, let h = header, !masks.contains(num), h.range(of: "/ImageMask\\s+true", options: .regularExpression) == nil,
                  let w = firstMatch("/Width\\s+(\\d+)", h).flatMap({ Int($0[1]) }), let ht = firstMatch("/Height\\s+(\\d+)", h).flatMap({ Int($0[1]) }),
                  w > 0, ht > 0, w * ht >= 64 * 64, firstMatch("/BitsPerComponent\\s+(\\d+)", h)?[1] == "8",
                  let lm = firstMatch("/Length\\s+(\\d+)(\\s+\\d+\\s+R)?", h), let lv = Int(lm[1]), let length = lm[2].isEmpty ? lv : intObject(lv),
                  let s = find("stream", in: d, from: r.lowerBound, to: r.upperBound) else { out.append(d[r]); continue }
            var start = s + 6
            if start < d.count, d[start] == 0x0d { start += 1 }
            if start < d.count, d[start] == 0x0a { start += 1 }
            guard length > 0, start + length <= r.upperBound else { out.append(d[r]); continue }
            let stream = d.subdata(in: start..<(start + length))
            let filter = firstMatch("/Filter\\s*(/\\w+|\\[[^\\]]*\\])", h)?[1] ?? ""
            var image: CGImage?
            if filter.contains("DCTDecode"), !filter.contains("Flate") {
                if let src = CGImageSourceCreateWithData(stream as CFData, nil) { image = CGImageSourceCreateImageAtIndex(src, 0, nil) }
                if let i = image, i.colorSpace?.model != .rgb { image = nil }   // CMYK and grey JPEGs are left alone
            } else if filter.contains("FlateDecode"), !filter.contains("DCT"), !h.contains("/Predictor"), stream.count > 6,
                      let raw = try? (stream.subdata(in: 2..<stream.count) as NSData).decompressed(using: .zlib) as Data, raw.count == w * ht * 3 {
                if let provider = CGDataProvider(data: raw as CFData) {
                    image = CGImage(width: w, height: ht, bitsPerComponent: 8, bitsPerPixel: 24, bytesPerRow: w * 3, space: CGColorSpaceCreateDeviceRGB(),
                                    bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.none.rawValue), provider: provider, decode: nil, shouldInterpolate: true, intent: .defaultIntent)
                }
            }
            guard let img = image, let (jpg, nw, nh) = jpeg(img, quality: quality, maxPixels: maxPixels), jpg.count < length else { out.append(d[r]); continue }
            // The dictionary with the changed keys replaced.
            guard let open = h.range(of: "<<"), let close = h.range(of: ">>", options: .backwards) else { out.append(d[r]); continue }
            var dict = String(h[open.upperBound..<close.lowerBound])
            for key in ["/Length\\s+\\d+(\\s+\\d+\\s+R)?", "/Filter\\s*(/\\w+|\\[[^\\]]*\\])", "/DecodeParms\\s*(<<[^>]*>>|\\[[^\\]]*\\]|\\d+\\s+\\d+\\s+R)",
                        "/ColorSpace\\s*(/\\w+|\\d+\\s+\\d+\\s+R|\\[[^\\]]*\\])", "/Width\\s+\\d+", "/Height\\s+\\d+", "/Decode\\s*\\[[^\\]]*\\]"] { dict = strip(key, dict) }
            dict += " /Width \(nw) /Height \(nh) /ColorSpace /DeviceRGB /Filter /DCTDecode /Length \(jpg.count) "
            out.append(Data("\(num) 0 obj\n<<\(dict)>>\nstream\n".utf8))
            out.append(jpg)
            out.append(Data("\nendstream\nendobj\n".utf8))
            changed += 1
        }
        why = "pictures \(parts.filter { $0.2 != nil }.count), changed \(changed)"
        // Even with no picture changed the result is useful: objects PDFKit left behind unreferenced are gone.
        let newXref = out.count
        var table = "xref\n0 \(count)\n"
        for i in 0..<count {
            table += offsets[i] >= 0 ? String(format: "%010d 00000 n \n", newOffsets[i]) : (i == 0 ? "0000000000 65535 f \n" : "0000000000 00001 f \n")
        }
        out.append(Data(table.utf8))
        out.append(d[trailerAt..<sx])
        out.append(Data("startxref\n\(newXref)\n%%EOF\n".utf8))
        return out
    }
}
