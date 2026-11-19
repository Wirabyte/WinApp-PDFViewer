// A small PDF structure engine: builds a new file out of pages of existing files, copying their objects byte for byte.
//
// Why it exists: on macOS, as soon as the set of pages of a PDFDocument changes (delete, reorder, insert, copy a page
// into another document, redraw a page into a PDF context), PDFKit re-creates every font, and for many files (for
// example everything exported by Word) the text can then no longer be searched or copied. Changing only annotations
// or page attributes is safe. So all page operations of the app go through this engine instead, like the Windows app
// uses its own post-processor next to PDFium.
//
// Input is always data written by PDFKit for a document whose page set it has not changed: such data is plain
// (classic xref table, no object streams, not encrypted).
import Foundation
import CryptoKit
import CommonCrypto

indirect enum PObj {
    case null, bool(Bool), num(String), name(String), str(Data), arr([PObj]), dict([(String, PObj)]), ref(Int)

    subscript(_ key: String) -> PObj? {
        if case .dict(let d) = self { return d.first { $0.0 == key }?.1 }
        return nil
    }
    var int: Int? {
        if case .num(let s) = self { return Int(s) ?? Double(s).map { Int($0) } }
        return nil
    }
    var nameValue: String? { if case .name(let s) = self { return s }; return nil }
    var items: [PObj]? { if case .arr(let a) = self { return a }; return nil }
    var isDict: Bool { if case .dict = self { return true }; return false }
    /// The dictionary with one key replaced, added, or (value nil) removed.
    func setting(_ key: String, _ value: PObj?) -> PObj {
        guard case .dict(var d) = self else { return self }
        d.removeAll { $0.0 == key }
        if let value { d.append((key, value)) }
        return .dict(d)
    }
    func write(to out: inout Data) {
        switch self {
        case .null: out.append(contentsOf: Array("null".utf8))
        case .bool(let b): out.append(contentsOf: Array((b ? "true" : "false").utf8))
        case .num(let s): out.append(contentsOf: Array(s.utf8))
        case .name(let s): out.append(0x2f); out.append(contentsOf: Array(s.utf8))
        case .str(let d): out.append(d)
        case .ref(let n): out.append(contentsOf: Array("\(n) 0 R".utf8))
        case .arr(let a):
            out.append(0x5b)
            for (i, v) in a.enumerated() { if i > 0 { out.append(0x20) }; v.write(to: &out) }
            out.append(0x5d)
        case .dict(let d):
            out.append(contentsOf: Array("<<".utf8))
            for (k, v) in d { out.append(contentsOf: Array(" /\(k) ".utf8)); v.write(to: &out) }
            out.append(contentsOf: Array(" >>".utf8))
        }
    }
}

struct PParser {
    let d: Data
    var i: Int
    static func isSpace(_ c: UInt8) -> Bool { c == 0 || c == 9 || c == 10 || c == 12 || c == 13 || c == 32 }
    static func isDelim(_ c: UInt8) -> Bool { c == 0x28 || c == 0x29 || c == 0x3c || c == 0x3e || c == 0x5b || c == 0x5d || c == 0x7b || c == 0x7d || c == 0x2f || c == 0x25 }
    mutating func skip() {
        while i < d.count {
            let c = d[i]
            if c == 0x25 { while i < d.count, d[i] != 10, d[i] != 13 { i += 1 } } else if Self.isSpace(c) { i += 1 } else { break }
        }
    }
    mutating func token() -> String {
        let s = i
        while i < d.count, !Self.isSpace(d[i]), !Self.isDelim(d[i]) { i += 1 }
        return String(decoding: d[s..<i], as: UTF8.self)
    }
    mutating func value() -> PObj? {
        skip()
        guard i < d.count else { return nil }
        let c = d[i]
        if c == 0x3c {
            if i + 1 < d.count, d[i + 1] == 0x3c {          // dictionary
                i += 2
                var items: [(String, PObj)] = []
                while true {
                    skip()
                    guard i < d.count else { return nil }
                    if d[i] == 0x3e { i += 2; break }
                    guard d[i] == 0x2f else { return nil }
                    i += 1
                    let k = token()
                    guard let v = value() else { return nil }
                    items.append((k, v))
                }
                return .dict(items)
            }
            let s = i                                        // hex string, kept as written
            while i < d.count, d[i] != 0x3e { i += 1 }
            i = min(i + 1, d.count)
            return .str(d.subdata(in: s..<i))
        }
        if c == 0x5b {
            i += 1
            var a: [PObj] = []
            while true {
                skip()
                guard i < d.count else { return nil }
                if d[i] == 0x5d { i += 1; break }
                guard let v = value() else { return nil }
                a.append(v)
            }
            return .arr(a)
        }
        if c == 0x2f { i += 1; return .name(token()) }
        if c == 0x28 {                                       // literal string, kept as written
            let s = i
            var depth = 0
            while i < d.count {
                let b = d[i]
                if b == 0x5c { i += 2; continue }
                if b == 0x28 { depth += 1 } else if b == 0x29 { depth -= 1; if depth == 0 { i += 1; break } }
                i += 1
            }
            i = min(i, d.count)
            return .str(d.subdata(in: s..<i))
        }
        let t = token()
        if t.isEmpty { return nil }
        if t == "true" { return .bool(true) }
        if t == "false" { return .bool(false) }
        if t == "null" { return .null }
        if let n = Int(t), n >= 0 {                          // "n g R" is a reference
            let save = i
            skip()
            let g = token()
            if !g.isEmpty, Int(g) != nil {
                skip()
                if i < d.count, d[i] == 0x52, i + 1 >= d.count || Self.isSpace(d[i + 1]) || Self.isDelim(d[i + 1]) { i += 1; return .ref(n) }
            }
            i = save
        }
        return .num(t)
    }
}

final class RawDoc {
    let data: Data
    private(set) var offsets: [Int: Int] = [:]
    private(set) var trailer: PObj = .dict([])
    private var cache: [Int: (PObj, Range<Int>?)] = [:]
    private var gens: [Int: Int] = [:]
    private var crypt: PDFCrypt?      // set when the file is encrypted: objects are decrypted as they are read
    private var encryptNum = -1
    private(set) lazy var pageList: [(num: Int, dict: PObj)] = buildPages()

    init?(_ data: Data, password: String? = nil) {
        self.data = data
        guard let sx = data.range(of: Data("startxref".utf8), options: .backwards)?.lowerBound else { return nil }
        var p = PParser(d: data, i: sx + 9)
        p.skip()
        guard var at = Int(p.token()) else { return nil }
        var first = true
        var seen = Set<Int>()
        while at > 0, at < data.count, !seen.contains(at) {
            seen.insert(at)
            var q = PParser(d: data, i: at)
            guard q.token() == "xref" else { return nil }    // an xref stream: not the plain structure
            while true {
                q.skip()
                let save = q.i
                let t = q.token()
                if t == "trailer" { break }
                guard let start = Int(t) else { q.i = save; return nil }
                q.skip()
                guard let count = Int(q.token()) else { return nil }
                for k in 0..<count {
                    q.skip(); guard let off = Int(q.token()) else { return nil }
                    q.skip(); _ = q.token()
                    q.skip(); let flag = q.token()
                    if flag == "n", offsets[start + k] == nil { offsets[start + k] = off }   // the newest section wins
                }
            }
            guard let tr = q.value(), tr.isDict else { return nil }
            if first { trailer = tr; first = false }
            at = tr["Prev"]?.int ?? 0
        }
        guard trailer["Root"] != nil else { return nil }
        if let e = trailer["Encrypt"] {
            if case .ref(let n) = e { encryptNum = n }
            let id = trailer["ID"]?.items?.first.flatMap { PDFCrypt.bytes($0) } ?? []
            guard let c = PDFCrypt(dict: resolve(e), id: id, password: password ?? "") else { return nil }
            cache.removeAll()
            crypt = c
        }
    }

    /// Object n: its value and, for a stream, where the stream bytes are.
    func obj(_ n: Int) -> (PObj, Range<Int>?)? {
        if let c = cache[n] { return c }
        guard let off = offsets[n], off >= 0, off < data.count else { return nil }
        var p = PParser(d: data, i: off)
        p.skip(); guard Int(p.token()) == n else { return nil }
        p.skip(); let gen = Int(p.token()) ?? 0
        p.skip(); guard p.token() == "obj", var v = p.value() else { return nil }
        p.skip()
        var range: Range<Int>?
        if p.i + 6 <= data.count, data.subdata(in: p.i..<(p.i + 6)) == Data("stream".utf8) {
            var s = p.i + 6
            if s < data.count, data[s] == 13 { s += 1 }
            if s < data.count, data[s] == 10 { s += 1 }
            var len = -1
            if let l = v["Length"] { len = resolve(l).int ?? -1 }
            if len < 0 || s + len > data.count {             // a wrong length: look for the end marker instead
                guard let e = data.range(of: Data("endstream".utf8), options: [], in: s..<data.count)?.lowerBound else { return nil }
                len = e - s
            }
            range = s..<(s + len)
        }
        if let crypt, n != encryptNum { v = crypt.strings(v, n, gen) }   // strings of an encrypted file are stored decrypted
        gens[n] = gen
        cache[n] = (v, range)
        return (v, range)
    }
    /// The bytes of a stream, decrypted when the file is encrypted.
    func streamBytes(_ n: Int, _ range: Range<Int>) -> Data {
        let raw = data.subdata(in: range)
        guard let crypt, n != encryptNum else { return raw }
        return Data(crypt.decrypt([UInt8](raw), n, gens[n] ?? 0))
    }
    func resolve(_ o: PObj) -> PObj {
        var cur = o
        for _ in 0..<32 {
            guard case .ref(let n) = cur else { return cur }
            cur = obj(n)?.0 ?? .null
        }
        return .null
    }
    func isPageNode(_ o: PObj) -> Bool {
        if let t = o["Type"]?.nameValue { return t == "Page" || t == "Pages" }
        return o["Kids"] != nil && o["Count"] != nil
    }
    /// Pages in order, each with the attributes it inherits from the page tree written into its own dictionary.
    private func buildPages() -> [(num: Int, dict: PObj)] {
        var out: [(Int, PObj)] = []
        let inheritable = ["Resources", "MediaBox", "CropBox", "Rotate"]
        var visited = Set<Int>()
        func walk(_ node: PObj, _ inherited: [(String, PObj)], _ depth: Int) {
            guard depth < 64, let kids = resolve(node["Kids"] ?? .null).items else { return }
            var inh = inherited
            for k in inheritable { if let v = node[k] { inh.removeAll { $0.0 == k }; inh.append((k, v)) } }
            for kid in kids {
                guard case .ref(let n) = kid, !visited.contains(n), let (o, _) = obj(n) else { continue }
                visited.insert(n)
                if o["Kids"] != nil { walk(o, inh, depth + 1); continue }
                var page = o
                for (k, v) in inh where page[k] == nil { page = page.setting(k, v) }
                out.append((n, page))
            }
        }
        let root = resolve(trailer["Root"] ?? .null)
        walk(resolve(root["Pages"] ?? .null), [], 0)
        return out
    }
}

enum RawPDF {
    /// Builds a document from pages: picks are (index of the source, index of the page in it), in the new order.
    /// The catalog (bookmarks, form, document information) comes from the first source when keepCatalog is true.
    /// overlays maps a position in picks to a one-page PDF whose content is drawn on top of that page.
    static func assemble(_ sources: [RawDoc], picks: [(Int, Int)], overlays: [Int: RawDoc] = [:], keepCatalog: Bool = true) -> Data? {
        guard !sources.isEmpty, !picks.isEmpty else { return nil }
        let all = sources + overlays.keys.sorted().compactMap { overlays[$0] }
        var overlaySource: [Int: Int] = [:]
        for (j, k) in overlays.keys.sorted().enumerated() { overlaySource[k] = sources.count + j }

        var objs: [(PObj, Data?)?] = [nil]                    // index is the new object number
        func reserve() -> Int { objs.append(nil); return objs.count - 1 }
        func add(_ o: PObj, _ s: Data? = nil) -> Int { objs.append((o, s)); return objs.count - 1 }
        var maps = [[Int: Int]](repeating: [:], count: all.count)
        var work: [(Int, Int, Int)] = []                      // source, old number, new number

        func mapRef(_ s: Int, _ n: Int) -> PObj {
            if let m = maps[s][n] { return .ref(m) }
            guard let (o, _) = all[s].obj(n) else { return .null }
            if all[s].isPageNode(o) { return .null }          // a page that is not part of the result, or the old page tree
            let new = reserve()
            maps[s][n] = new
            work.append((s, n, new))
            return .ref(new)
        }
        func conv(_ s: Int, _ o: PObj) -> PObj {
            switch o {
            case .ref(let n): return mapRef(s, n)
            case .arr(let a): return .arr(a.map { conv(s, $0) })
            case .dict(let d): return .dict(d.map { ($0.0, conv(s, $0.1)) })
            default: return o
            }
        }
        func drain() {
            while let (s, old, new) = work.popLast() {
                guard let (o, range) = all[s].obj(old) else { objs[new] = (.null, nil); continue }
                var v = conv(s, o)
                let stream = range.map { all[s].streamBytes(old, $0) }
                if let stream { v = v.setting("Length", .num("\(stream.count)")) }
                objs[new] = (v, stream)
            }
        }

        let identity = keepCatalog && picks.count == sources[0].pageList.count && picks.enumerated().allSatisfy { $0.element.0 == 0 && $0.element.1 == $0.offset }
        let pagesNum = reserve()
        var jobs: [(src: Int, dict: PObj, new: Int)] = []
        for (s, p) in picks {
            guard s >= 0, s < sources.count, p >= 0, p < sources[s].pageList.count else { return nil }
            let (num, dict) = sources[s].pageList[p]
            let new = reserve()
            if maps[s][num] == nil { maps[s][num] = new }     // links and bookmarks lead to the first copy of a page
            jobs.append((s, dict, new))
        }
        for (k, job) in jobs.enumerated() {
            let s = job.src
            var dict = job.dict.setting("Parent", nil)
            if !identity { dict = dict.setting("StructParents", nil) }
            var extra: [(String, PObj)] = []
            if let os = overlaySource[k], let ovPage = all[os].pageList.first?.dict {
                // The overlay page becomes a form XObject that is painted after the page's own content.
                var content = ovPage["Contents"] ?? .null
                if let list = all[os].resolve(content).items { guard list.count == 1 else { return nil }; content = list[0] }
                guard case .ref(let cn) = content, let (co, crange) = all[os].obj(cn), let crange else { return nil }
                var form: PObj = .dict([("Type", .name("XObject")), ("Subtype", .name("Form")), ("BBox", conv(os, ovPage["MediaBox"] ?? .arr([]))),
                                        ("Resources", conv(os, all[os].resolve(ovPage["Resources"] ?? .dict([]))))])
                for key in ["Filter", "DecodeParms"] { if let v = co[key] { form = form.setting(key, conv(os, v)) } }
                let bytes = all[os].streamBytes(cn, crange)
                let formNum = add(form.setting("Length", .num("\(bytes.count)")), bytes)
                let resOrig = all[s].resolve(dict["Resources"] ?? .dict([]))
                var res = conv(s, resOrig.isDict ? resOrig : .dict([]))
                let xoOrig = all[s].resolve(resOrig["XObject"] ?? .dict([]))
                let xo = conv(s, xoOrig.isDict ? xoOrig : .dict([]))
                // A name the page does not use yet: an earlier overlay (a header, then a watermark) keeps its own.
                var name = "WOv\(k)", tries = 0
                while xo[name] != nil { tries += 1; name = "WOv\(k)x\(tries)" }
                res = res.setting("XObject", xo.setting(name, .ref(formNum)))
                var list: [PObj] = []
                if let c = dict["Contents"] {
                    if let a = all[s].resolve(c).items { list = a.map { conv(s, $0) } } else { list = [conv(s, c)] }
                }
                // The page's own content is wrapped in q ... Q so whatever state it leaves cannot move the overlay.
                let pre = add(.dict([("Length", .num("2"))]), Data("q\n".utf8))
                let tail = Data("\nQ\nq /\(name) Do Q\n".utf8)
                let post = add(.dict([("Length", .num("\(tail.count)"))]), tail)
                dict = dict.setting("Resources", nil).setting("Contents", nil)
                extra = [("Resources", res), ("Contents", .arr([.ref(pre)] + list + [.ref(post)]))]
            }
            var page = conv(s, dict).setting("Parent", .ref(pagesNum))
            for (key, v) in extra { page = page.setting(key, v) }
            objs[job.new] = (page, nil)
        }
        // Catalog and document information.
        var catalog: PObj = .dict([("Type", .name("Catalog"))])
        var info: PObj?
        if keepCatalog {
            let root = sources[0].resolve(sources[0].trailer["Root"] ?? .null)
            if root.isDict {
                var r = root
                // Tags for screen readers and custom page labels describe the pages in their old order: they are
                // kept only when every page stays where it was.
                for key in identity ? ["Pages"] : ["Pages", "StructTreeRoot", "MarkInfo", "PageLabels"] { r = r.setting(key, nil) }
                catalog = conv(0, r)
            }
        }
        if let i = sources[0].trailer["Info"] { info = conv(0, i) }
        drain()
        objs[pagesNum] = (.dict([("Type", .name("Pages")), ("Kids", .arr(jobs.map { .ref($0.new) })), ("Count", .num("\(jobs.count)"))]), nil)
        let rootNum = add(catalog.setting("Pages", .ref(pagesNum)))
        drain()

        // --- write ---
        var out = Data("%PDF-1.7\n%".utf8)
        out.append(contentsOf: [0xe2, 0xe3, 0xcf, 0xd3, 0x0a])
        var offs = [Int](repeating: 0, count: objs.count)
        for n in 1..<objs.count {
            offs[n] = out.count
            out.append(contentsOf: Array("\(n) 0 obj\n".utf8))
            let (o, stream) = objs[n] ?? (.null, nil)
            o.write(to: &out)
            if let stream {
                out.append(contentsOf: Array("\nstream\n".utf8))
                out.append(stream)
                out.append(contentsOf: Array("\nendstream".utf8))
            }
            out.append(contentsOf: Array("\nendobj\n".utf8))
        }
        let xref = out.count
        var table = "xref\n0 \(objs.count)\n0000000000 65535 f \n"
        for n in 1..<objs.count { table += String(format: "%010d 00000 n \n", offs[n]) }
        out.append(contentsOf: Array(table.utf8))
        var tr: PObj = .dict([("Size", .num("\(objs.count)")), ("Root", .ref(rootNum))])
        if let info { tr = tr.setting("Info", info) }
        if let id = sources[0].trailer["ID"] { tr = tr.setting("ID", id) }
        out.append(contentsOf: Array("trailer\n".utf8))
        tr.write(to: &out)
        out.append(contentsOf: Array("\nstartxref\n\(xref)\n%%EOF\n".utf8))
        return out
    }
}

/// The standard password protection of PDF, revisions 2 to 4 (RC4 and AES 128 bit): enough to read files protected by
/// this app on Windows (AES 128) and by PDFKit (RC4 128). Used only to read; saving with a password is left to PDFKit.
struct PDFCrypt {
    let key: [UInt8]
    let aes: Bool
    let direct: Bool          // AES 256: no key per object
    /// AES in CBC mode without padding, with a 16 or 32 byte key.
    static func aesCBC(_ key: [UInt8], _ iv: [UInt8], _ input: [UInt8], decrypt: Bool) -> [UInt8] {
        guard key.count == 16 || key.count == 32, iv.count == 16, input.count % 16 == 0 else { return [] }
        var out = [UInt8](repeating: 0, count: input.count + 16), moved = 0
        let status = CCCrypt(CCOperation(decrypt ? kCCDecrypt : kCCEncrypt), CCAlgorithm(kCCAlgorithmAES), 0, key, key.count, iv, input, input.count, &out, out.count, &moved)
        return status == kCCSuccess ? Array(out.prefix(moved)) : []
    }
    static let pad: [UInt8] = [0x28, 0xBF, 0x4E, 0x5E, 0x4E, 0x75, 0x8A, 0x41, 0x64, 0x00, 0x4E, 0x56, 0xFF, 0xFA, 0x01, 0x08,
                               0x2E, 0x2E, 0x00, 0xB6, 0xD0, 0x68, 0x3E, 0x80, 0x2F, 0x0C, 0xA9, 0xFE, 0x64, 0x53, 0x69, 0x7A]
    static func md5(_ b: [UInt8]) -> [UInt8] { Array(Insecure.MD5.hash(data: b)) }
    static func rc4(_ key: [UInt8], _ input: [UInt8]) -> [UInt8] {
        guard !key.isEmpty else { return input }
        var s = [UInt8](0...255), j = 0
        for i in 0..<256 { j = (j + Int(s[i]) + Int(key[i % key.count])) & 255; s.swapAt(i, j) }
        var out = input, a = 0, b = 0
        for k in 0..<out.count {
            a = (a + 1) & 255; b = (b + Int(s[a])) & 255; s.swapAt(a, b)
            out[k] ^= s[(Int(s[a]) + Int(s[b])) & 255]
        }
        return out
    }
    /// The bytes a string object stands for, from its written form ("(...)" with escapes, or "<hex>").
    static func bytes(_ o: PObj) -> [UInt8]? {
        guard case .str(let raw) = o, let first = raw.first else { return nil }
        let r = [UInt8](raw)
        var out: [UInt8] = []
        if first == 0x3c {
            var hi: UInt8?
            for c in r.dropFirst() {
                var v: UInt8
                switch c {
                case 0x30...0x39: v = c - 0x30
                case 0x41...0x46: v = c - 0x41 + 10
                case 0x61...0x66: v = c - 0x61 + 10
                default: continue
                }
                if let h = hi { out.append(h << 4 | v); hi = nil } else { v &= 15; hi = v }
            }
            if let h = hi { out.append(h << 4) }
            return out
        }
        var i = 1
        let end = r.count - 1
        while i < end {
            let c = r[i]
            if c != 0x5c { out.append(c); i += 1; continue }
            i += 1
            guard i < end else { break }
            let e = r[i]
            switch e {
            case 0x6e: out.append(10); i += 1
            case 0x72: out.append(13); i += 1
            case 0x74: out.append(9); i += 1
            case 0x62: out.append(8); i += 1
            case 0x66: out.append(12); i += 1
            case 0x0d: i += 1; if i < end, r[i] == 0x0a { i += 1 }       // a backslash at the end of a line joins lines
            case 0x0a: i += 1
            case 0x30...0x37:
                var v = 0, n = 0
                while n < 3, i < end, r[i] >= 0x30, r[i] <= 0x37 { v = v * 8 + Int(r[i] - 0x30); i += 1; n += 1 }
                out.append(UInt8(v & 255))
            default: out.append(e); i += 1
            }
        }
        return out
    }

    init?(dict: PObj, id: [UInt8], password: String) {
        if let r = dict["R"]?.int, r == 5 || r == 6 {
            // AES 256 bit (PDF 2.0): the file key is stored encrypted under a hash of the password.
            guard dict["Filter"]?.nameValue == "Standard", let o = dict["O"].flatMap({ Self.bytes($0) }), let u = dict["U"].flatMap({ Self.bytes($0) }), o.count >= 48, u.count >= 48,
                  let oe = dict["OE"].flatMap({ Self.bytes($0) }), let ue = dict["UE"].flatMap({ Self.bytes($0) }), oe.count >= 32, ue.count >= 32 else { return nil }
            let pw = Array(Array(password.utf8).prefix(127)), u48 = Array(u.prefix(48))
            func hash(_ salt: ArraySlice<UInt8>, _ extra: [UInt8]) -> [UInt8] {
                var k = Array(SHA256.hash(data: pw + salt + extra))
                guard r == 6 else { return k }
                var round = 0
                while true {
                    let unit = pw + k + extra
                    var k1: [UInt8] = []
                    k1.reserveCapacity(unit.count * 64)
                    for _ in 0..<64 { k1 += unit }
                    let e = Self.aesCBC(Array(k.prefix(16)), Array(k[16..<32]), k1, decrypt: false)
                    guard !e.isEmpty else { return [] }
                    let mod = e.prefix(16).reduce(0) { ($0 + Int($1)) % 3 }
                    k = mod == 0 ? Array(SHA256.hash(data: e)) : (mod == 1 ? Array(SHA384.hash(data: e)) : Array(SHA512.hash(data: e)))
                    round += 1
                    if round >= 64, Int(e.last ?? 0) <= round - 32 { break }
                }
                return Array(k.prefix(32))
            }
            let zero = [UInt8](repeating: 0, count: 16)
            var fileKey: [UInt8] = []
            if hash(u[32..<40], []) == Array(u.prefix(32)) { fileKey = Self.aesCBC(hash(u[40..<48], []), zero, Array(ue.prefix(32)), decrypt: true) }
            else if hash(o[32..<40], u48) == Array(o.prefix(32)) { fileKey = Self.aesCBC(hash(o[40..<48], u48), zero, Array(oe.prefix(32)), decrypt: true) }
            guard fileKey.count == 32 else { return nil }
            key = fileKey
            aes = true
            direct = true
            return
        }
        guard dict["Filter"]?.nameValue == "Standard", let r = dict["R"]?.int, r >= 2, r <= 4,
              let o = dict["O"].flatMap({ Self.bytes($0) }), let u = dict["U"].flatMap({ Self.bytes($0) }), o.count >= 32, u.count >= 16,
              let p = dict["P"]?.int else { return nil }
        var n = r == 2 ? 5 : max(5, min(16, (dict["Length"]?.int ?? 40) / 8))
        var useAES = false
        if dict["V"]?.int == 4 {
            let filter = dict["CF"]?[dict["StmF"]?.nameValue ?? "StdCF"]
            useAES = filter?["CFM"]?.nameValue == "AESV2"
            n = 16
        }
        var encryptMeta = true
        if case .bool(false)? = dict["EncryptMetadata"] { encryptMeta = false }
        let pv = UInt32(truncatingIfNeeded: p)
        let pBytes = [UInt8(pv & 255), UInt8(pv >> 8 & 255), UInt8(pv >> 16 & 255), UInt8(pv >> 24 & 255)]
        let o32 = Array(o.prefix(32))
        func fileKey(_ userPad: [UInt8]) -> [UInt8] {
            var m = userPad + o32 + pBytes + id
            if r >= 4, !encryptMeta { m += [0xff, 0xff, 0xff, 0xff] }
            var h = Self.md5(m)
            if r >= 3 { for _ in 0..<50 { h = Self.md5(Array(h.prefix(n))) } }
            return Array(h.prefix(n))
        }
        func opensWith(_ k: [UInt8]) -> Bool {
            if r == 2 { return Self.rc4(k, Self.pad) == Array(u.prefix(32)) }
            var x = Self.rc4(k, Self.md5(Self.pad + id))
            for i in 1...19 { x = Self.rc4(k.map { $0 ^ UInt8(i) }, x) }
            return Array(x.prefix(16)) == Array(u.prefix(16))
        }
        let padded = Array((Array(password.utf8) + Self.pad).prefix(32))
        var k = fileKey(padded)
        if !opensWith(k) {
            // Perhaps it is the owner password: the user password is stored encrypted with it.
            var h = Self.md5(padded)
            if r >= 3 { for _ in 0..<50 { h = Self.md5(h) } }
            let ownerKey = Array(h.prefix(n))
            var x = o32
            if r == 2 { x = Self.rc4(ownerKey, x) } else { for i in stride(from: 19, through: 0, by: -1) { x = Self.rc4(ownerKey.map { $0 ^ UInt8(i) }, x) } }
            k = fileKey(x)
            if !opensWith(k) { return nil }
        }
        key = k
        aes = useAES
        direct = false
    }

    func decrypt(_ bytes: [UInt8], _ num: Int, _ gen: Int) -> [UInt8] {
        var m = key + [UInt8(num & 255), UInt8(num >> 8 & 255), UInt8(num >> 16 & 255), UInt8(gen & 255), UInt8(gen >> 8 & 255)]
        if aes { m += [0x73, 0x41, 0x6c, 0x54] }
        let k = direct ? key : Array(Self.md5(m).prefix(min(key.count + 5, 16)))   // AES 256 uses the file key for every object
        guard aes else { return Self.rc4(k, bytes) }
        guard bytes.count >= 32, bytes.count % 16 == 0 else { return [] }
        let iv = Array(bytes.prefix(16)), body = Array(bytes.dropFirst(16))
        var out = [UInt8](repeating: 0, count: body.count + 16), moved = 0
        let status = CCCrypt(CCOperation(kCCDecrypt), CCAlgorithm(kCCAlgorithmAES), CCOptions(kCCOptionPKCS7Padding), k, k.count, iv, body, body.count, &out, out.count, &moved)
        return status == kCCSuccess ? Array(out.prefix(moved)) : []
    }
    /// The object with every string decrypted and written as a hex string.
    func strings(_ o: PObj, _ num: Int, _ gen: Int) -> PObj {
        switch o {
        case .str:
            guard let b = Self.bytes(o) else { return o }
            let plain = decrypt(b, num, gen)
            return .str(Data(("<" + plain.map { String(format: "%02x", $0) }.joined() + ">").utf8))
        case .arr(let a): return .arr(a.map { strings($0, num, gen) })
        case .dict(let d): return .dict(d.map { ($0.0, strings($0.1, num, gen)) })
        default: return o
        }
    }
}
