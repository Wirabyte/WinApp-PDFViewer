// W-PDFViewer - ตัวเขียนไฟล์ PDF ระดับล่าง สำหรับงานที่ PDFium ไม่มี API ให้:
// ใส่รหัสผ่าน (AES 128 บิต), เขียน bookmark ใหม่ทั้งชุด, ลิงก์ไปหน้าในเอกสาร, แทนที่รูปที่บีบอัดใหม่ และทิ้งข้อมูลที่ไม่ได้ใช้แล้ว
// ทำงานกับไฟล์ที่ PDFium เพิ่งบันทึก (ตาราง xref แบบธรรมดา ไม่มี object stream) แล้วเขียนไฟล์ใหม่ทั้งไฟล์
#pragma once
#include "pdf.h"
#include <wincrypt.h>
#include <string>
#include <vector>
#include <map>
#include <algorithm>

namespace post {

inline bool IsWs(int c) { return c == 0 || c == 9 || c == 10 || c == 12 || c == 13 || c == 32; }
inline bool IsDelim(int c) { return c == '(' || c == ')' || c == '<' || c == '>' || c == '[' || c == ']' || c == '{' || c == '}' || c == '/' || c == '%'; }
enum { TK_END, TK_WORD, TK_NAME, TK_STR, TK_HEX, TK_DOPEN, TK_DCLOSE, TK_AOPEN, TK_ACLOSE };
struct Tok { int kind; size_t a, b; };
/** อ่าน token ถัดไปของไวยากรณ์ PDF จากตำแหน่ง i */
inline Tok Next(const Bytes& d, size_t& i, size_t end) {
  for (;;) {
    while (i < end && IsWs(d[i])) i++;
    if (i < end && d[i] == '%') { while (i < end && d[i] != '\n' && d[i] != '\r') i++; continue; }
    break;
  }
  if (i >= end) return {TK_END, i, i};
  size_t a = i; int c = d[i];
  if (c == '(') {
    int depth = 0;
    for (; i < end; i++) {
      if (d[i] == '\\') { i++; continue; }
      if (d[i] == '(') depth++;
      else if (d[i] == ')' && --depth == 0) { i++; break; }
    }
    return {TK_STR, a, i};
  }
  if (c == '<') {
    if (i + 1 < end && d[i + 1] == '<') { i += 2; return {TK_DOPEN, a, i}; }
    while (i < end && d[i] != '>') i++;
    if (i < end) i++;
    return {TK_HEX, a, i};
  }
  if (c == '>') { i += (i + 1 < end && d[i + 1] == '>') ? 2 : 1; return {TK_DCLOSE, a, i}; }
  if (c == '[') { i++; return {TK_AOPEN, a, i}; }
  if (c == ']') { i++; return {TK_ACLOSE, a, i}; }
  if (c == '{' || c == '}' || c == ')') { i++; return {TK_WORD, a, i}; }
  if (c == '/') { i++; while (i < end && !IsWs(d[i]) && !IsDelim(d[i])) i++; return {TK_NAME, a, i}; }
  while (i < end && !IsWs(d[i]) && !IsDelim(d[i])) i++;
  return {TK_WORD, a, i};
}
inline bool Is(const Bytes& d, const Tok& t, const char* s) { size_t n = strlen(s); return t.b - t.a == n && memcmp(&d[t.a], s, n) == 0; }
inline bool IsInt(const Bytes& d, const Tok& t) {
  if (t.kind != TK_WORD || t.b == t.a) return false;
  for (size_t k = t.a; k < t.b; k++) if (!(d[k] >= '0' && d[k] <= '9') && !(k == t.a && (d[k] == '-' || d[k] == '+'))) return false;
  return true;
}
inline long long Int(const Bytes& d, const Tok& t) { return _atoi64(std::string((const char*)&d[t.a], t.b - t.a).c_str()); }
/** ข้ามค่าหนึ่งค่า (ตัวเลข ชื่อ สตริง อาร์เรย์ ดิกชันนารี หรือการอ้างอิง "n g R") คืนช่วงของค่านั้น */
inline bool SkipValue(const Bytes& d, size_t& i, size_t end, size_t& a, size_t& b) {
  Tok t = Next(d, i, end);
  if (t.kind == TK_END) return false;
  a = t.a;
  if (t.kind == TK_DOPEN || t.kind == TK_AOPEN) {
    int depth = 1;
    while (depth > 0) {
      Tok u = Next(d, i, end);
      if (u.kind == TK_END) return false;
      if (u.kind == TK_DOPEN || u.kind == TK_AOPEN) depth++;
      else if (u.kind == TK_DCLOSE || u.kind == TK_ACLOSE) depth--;
    }
  } else if (IsInt(d, t)) {
    size_t save = i;
    Tok u = Next(d, i, end), v = Next(d, i, end);
    if (!(IsInt(d, u) && v.kind == TK_WORD && Is(d, v, "R"))) i = save;
  }
  b = i;
  return true;
}
/** หาค่าของ key ในดิกชันนารีชั้นนอกสุด */
inline bool FindKey(const Bytes& d, const char* key, size_t& a, size_t& b) {
  size_t i = 0, end = d.size();
  if (Next(d, i, end).kind != TK_DOPEN) return false;
  for (;;) {
    Tok k = Next(d, i, end);
    if (k.kind != TK_NAME) return false;
    size_t va, vb;
    if (!SkipValue(d, i, end, va, vb)) return false;
    if (Is(d, k, key)) { a = va; b = vb; return true; }
  }
}
inline std::string GetKey(const Bytes& d, const char* key) { size_t a, b; return FindKey(d, key, a, b) ? std::string((const char*)&d[a], b - a) : std::string(); }
/** ตั้งค่า key ในดิกชันนารีชั้นนอกสุด (value ว่าง = ลบ key) */
inline void SetKey(Bytes& d, const char* key, const std::string& value) {
  size_t i = 0, end = d.size();
  if (Next(d, i, end).kind != TK_DOPEN) return;
  for (;;) {
    Tok k = Next(d, i, end);
    if (k.kind != TK_NAME) {  // ถึง >> แล้ว: เพิ่ม key ใหม่ก่อนปิด
      if (k.kind == TK_DCLOSE && !value.empty()) { std::string ins = std::string(key) + " " + value; d.insert(d.begin() + k.a, ins.begin(), ins.end()); }
      return;
    }
    size_t va, vb;
    if (!SkipValue(d, i, end, va, vb)) return;
    if (Is(d, k, key)) {
      if (value.empty()) d.erase(d.begin() + k.a, d.begin() + vb);
      else { std::string v = " " + value + " "; d.erase(d.begin() + k.b, d.begin() + vb); d.insert(d.begin() + k.b, v.begin(), v.end()); }
      return;
    }
  }
}
/** เลขออบเจ็กต์ทั้งหมดที่ถูกอ้างถึง ("n g R") ในข้อความช่วงนี้ */
inline void Refs(const Bytes& d, size_t i, size_t end, std::vector<int>& out) {
  Tok p2{TK_END, 0, 0}, p1{TK_END, 0, 0};
  for (;;) {
    Tok t = Next(d, i, end);
    if (t.kind == TK_END) break;
    if (t.kind == TK_WORD && Is(d, t, "R") && IsInt(d, p2) && IsInt(d, p1)) out.push_back((int)Int(d, p2));
    p2 = p1; p1 = t;
  }
}
inline int FirstRef(const std::string& s) { Bytes b(s.begin(), s.end()); std::vector<int> r; Refs(b, 0, b.size(), r); return r.empty() ? 0 : r[0]; }

// ---------- การเข้ารหัส ----------
struct Crypto {
  HCRYPTPROV prov = 0;
  Crypto() { CryptAcquireContextW(&prov, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT); }
  ~Crypto() { if (prov) CryptReleaseContext(prov, 0); }
  bool Ok() const { return prov != 0; }
  Bytes Md5(const Bytes& in) const {
    Bytes out(16); HCRYPTHASH h = 0; DWORD n = 16;
    if (CryptCreateHash(prov, CALG_MD5, 0, 0, &h)) { CryptHashData(h, in.empty() ? (const BYTE*)"" : in.data(), (DWORD)in.size(), 0); CryptGetHashParam(h, HP_HASHVAL, out.data(), &n, 0); CryptDestroyHash(h); }
    return out;
  }
  void Random(BYTE* p, DWORD n) const { CryptGenRandom(prov, n, p); }
  /** AES-128 CBC พร้อม padding แบบ PKCS; ผลลัพธ์ขึ้นต้นด้วย IV 16 ไบต์ตามข้อกำหนดของ PDF */
  bool Aes(const Bytes& key, const BYTE* data, size_t n, Bytes& out) const {
    struct { BLOBHEADER h; DWORD len; BYTE key[16]; } blob{};
    blob.h.bType = PLAINTEXTKEYBLOB; blob.h.bVersion = CUR_BLOB_VERSION; blob.h.aiKeyAlg = CALG_AES_128; blob.len = 16;
    memcpy(blob.key, key.data(), 16);
    HCRYPTKEY k = 0;
    if (!CryptImportKey(prov, (const BYTE*)&blob, sizeof blob, 0, 0, &k)) return false;
    BYTE iv[16]; Random(iv, 16);
    DWORD mode = CRYPT_MODE_CBC;
    CryptSetKeyParam(k, KP_MODE, (const BYTE*)&mode, 0);
    CryptSetKeyParam(k, KP_IV, iv, 0);
    out.assign(16 + n + 16, 0);
    memcpy(out.data(), iv, 16);
    if (n) memcpy(out.data() + 16, data, n);
    DWORD len = (DWORD)n;
    bool ok = CryptEncrypt(k, 0, TRUE, 0, out.data() + 16, &len, (DWORD)(n + 16)) != 0;
    CryptDestroyKey(k);
    if (ok) out.resize(16 + len);
    return ok;
  }
};
inline Bytes Rc4(const Bytes& key, const Bytes& in) {
  BYTE s[256]; for (int i = 0; i < 256; i++) s[i] = (BYTE)i;
  for (int i = 0, j = 0; i < 256; i++) { j = (j + s[i] + key[i % key.size()]) & 255; std::swap(s[i], s[j]); }
  Bytes out(in.size());
  for (size_t n = 0, i = 0, j = 0; n < in.size(); n++) { i = (i + 1) & 255; j = (j + s[i]) & 255; std::swap(s[i], s[j]); out[n] = in[n] ^ s[(s[i] + s[j]) & 255]; }
  return out;
}
inline std::string Hex(const Bytes& b) {
  static const char* hx = "0123456789ABCDEF";
  std::string s = "<";
  for (BYTE c : b) { s += hx[c >> 4]; s += hx[c & 15]; }
  return s + ">";
}
/** ถอดสตริงของ PDF (แบบวงเล็บหรือแบบเลขฐานสิบหก) เป็นไบต์ */
inline Bytes DecodeString(const Bytes& d, const Tok& t) {
  Bytes out;
  if (t.kind == TK_HEX) {
    int hi = -1;
    for (size_t i = t.a + 1; i + 1 < t.b; i++) {
      int c = d[i], v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
      if (v < 0) continue;
      if (hi < 0) hi = v; else { out.push_back((BYTE)(hi * 16 + v)); hi = -1; }
    }
    if (hi >= 0) out.push_back((BYTE)(hi * 16));
    return out;
  }
  for (size_t i = t.a + 1; i + 1 < t.b; i++) {
    int c = d[i];
    if (c != '\\') { out.push_back((BYTE)c); continue; }
    if (++i >= t.b - 1) break;
    c = d[i];
    switch (c) {
      case 'n': out.push_back('\n'); break; case 'r': out.push_back('\r'); break; case 't': out.push_back('\t'); break;
      case 'b': out.push_back('\b'); break; case 'f': out.push_back('\f'); break;
      case '\r': if (i + 2 < t.b && d[i + 1] == '\n') i++; break;
      case '\n': break;
      default:
        if (c >= '0' && c <= '7') {
          int v = c - '0';
          for (int k = 0; k < 2 && i + 2 < t.b && d[i + 1] >= '0' && d[i + 1] <= '7'; k++) v = v * 8 + (d[++i] - '0');
          out.push_back((BYTE)v);
        } else out.push_back((BYTE)c);
    }
  }
  return out;
}
/** สตริงข้อความ Unicode ของ PDF (UTF-16BE มี BOM) เขียนเป็นเลขฐานสิบหก */
inline std::string TextString(const std::wstring& s) {
  Bytes b{0xFE, 0xFF};
  for (wchar_t c : s) { b.push_back((BYTE)(c >> 8)); b.push_back((BYTE)(c & 255)); }
  return Hex(b);
}

// ---------- ไฟล์ PDF แบบแยกออบเจ็กต์ ----------
struct Obj { Bytes body, stream; bool hasStream = false, present = false; int gen = 0; };
struct Outline { int level = 0, page = 0; bool hasY = false; double y = 0; std::wstring title; };
struct RawPdf {
  std::vector<Obj> objs;   // ดัชนี = เลขออบเจ็กต์
  int root = 0, info = 0;
  Bytes id;

  static bool ParseIntAt(const Bytes& d, size_t& i, long long& v) { Tok t = Next(d, i, d.size()); if (!IsInt(d, t)) return false; v = Int(d, t); return true; }
  /** อ่านไฟล์ที่ PDFium บันทึก. คืน false ถ้าโครงสร้างไม่ใช่แบบที่รองรับ (เช่น เข้ารหัสอยู่ หรือใช้ xref stream) */
  bool Load(const Bytes& d) {
    size_t sx = std::string::npos;
    for (size_t i = d.size() >= 9 ? d.size() - 9 : 0; i > 0; i--) if (memcmp(&d[i], "startxref", 9) == 0) { sx = i; break; }
    if (sx == std::string::npos) return false;
    size_t i = sx + 9; long long xoff = 0;
    if (!ParseIntAt(d, i, xoff)) return false;
    std::vector<long long> offs; std::vector<int> gens;
    int guard = 0;
    while (xoff > 0 && guard++ < 64) {
      i = (size_t)xoff;
      if (i + 4 > d.size() || memcmp(&d[i], "xref", 4) != 0) return false;
      i += 4;
      for (;;) {
        size_t save = i;
        Tok t = Next(d, i, d.size());
        if (t.kind == TK_WORD && Is(d, t, "trailer")) break;
        if (!IsInt(d, t)) return false;
        i = save;
        long long start = 0, count = 0;
        if (!ParseIntAt(d, i, start) || !ParseIntAt(d, i, count) || start < 0 || count < 0 || start + count > 20000000) return false;
        if ((size_t)(start + count) > offs.size()) { offs.resize((size_t)(start + count), -1); gens.resize((size_t)(start + count), 0); }
        for (long long n = 0; n < count; n++) {
          long long off = 0, gen = 0;
          if (!ParseIntAt(d, i, off) || !ParseIntAt(d, i, gen)) return false;
          Tok f = Next(d, i, d.size());
          size_t idx = (size_t)(start + n);
          if (offs[idx] == -1) { offs[idx] = Is(d, f, "n") ? off : 0; gens[idx] = (int)gen; }   // ตารางที่ใหม่กว่ามาก่อนและมีสิทธิ์เหนือกว่า
        }
      }
      size_t ta = i;
      size_t va, vb;
      if (!SkipValue(d, i, d.size(), va, vb)) return false;
      Bytes tr(d.begin() + ta, d.begin() + vb);
      while (!tr.empty() && IsWs(tr[0])) tr.erase(tr.begin());
      if (!GetKey(tr, "/Encrypt").empty()) return false;
      if (!root) { root = FirstRef(GetKey(tr, "/Root")); info = FirstRef(GetKey(tr, "/Info")); }
      if (id.empty()) {
        std::string ids = GetKey(tr, "/ID");
        Bytes ib(ids.begin(), ids.end()); size_t k = 0;
        Next(ib, k, ib.size());
        Tok first = Next(ib, k, ib.size());
        if (first.kind == TK_HEX || first.kind == TK_STR) id = DecodeString(ib, first);
      }
      std::string prev = GetKey(tr, "/Prev");
      xoff = prev.empty() ? 0 : _atoi64(prev.c_str());
    }
    if (!root) return false;
    objs.assign(offs.size(), Obj());
    for (size_t n = 1; n < offs.size(); n++) {
      if (offs[n] <= 0 || (size_t)offs[n] >= d.size()) continue;
      i = (size_t)offs[n];
      long long num = 0, gen = 0;
      if (!ParseIntAt(d, i, num) || !ParseIntAt(d, i, gen) || num != (long long)n) continue;
      Tok o = Next(d, i, d.size());
      if (!Is(d, o, "obj")) continue;
      size_t va, vb;
      if (!SkipValue(d, i, d.size(), va, vb)) continue;
      Obj& ob = objs[n];
      ob.present = true; ob.gen = (int)gen; ob.body.assign(d.begin() + va, d.begin() + vb);
      size_t save = i;
      Tok s = Next(d, i, d.size());
      if (s.kind == TK_WORD && Is(d, s, "stream")) {
        size_t ds = s.b;
        if (ds < d.size() && d[ds] == '\r') ds++;
        if (ds < d.size() && d[ds] == '\n') ds++;
        long long len = -1;
        std::string ls = GetKey(ob.body, "/Length");
        int ref = FirstRef(ls);
        if (ref > 0 && (size_t)ref < offs.size() && offs[ref] > 0) {  // ความยาวเก็บไว้ในออบเจ็กต์อื่น
          size_t k = (size_t)offs[ref]; long long a = 0, b = 0;
          if (ParseIntAt(d, k, a) && ParseIntAt(d, k, b)) { Next(d, k, d.size()); ParseIntAt(d, k, len); }
        } else if (!ls.empty()) len = _atoi64(ls.c_str());
        bool good = len >= 0 && ds + (size_t)len <= d.size();
        if (good) { size_t k = ds + (size_t)len; Tok e = Next(d, k, d.size()); good = Is(d, e, "endstream"); }
        if (!good) {  // ความยาวไม่ตรง: หาคำว่า endstream เอง
          size_t e = ds; bool found = false;
          for (; e + 9 <= d.size(); e++) if (d[e] == 'e' && memcmp(&d[e], "endstream", 9) == 0) { found = true; break; }
          if (!found) return false;
          len = (long long)(e - ds);
          while (len > 0 && (d[ds + len - 1] == '\n' || d[ds + len - 1] == '\r')) len--;
        }
        ob.hasStream = true; ob.stream.assign(d.begin() + ds, d.begin() + ds + (size_t)len);
      } else i = save;
    }
    return root > 0 && (size_t)root < objs.size() && objs[root].present;
  }
  int Add(const std::string& body) {
    Obj o; o.present = true; o.body.assign(body.begin(), body.end());
    objs.push_back(std::move(o));
    return (int)objs.size() - 1;
  }
  std::string Ref(int n) const { return std::to_string(n) + " " + std::to_string(objs[n].gen) + " R"; }
  /** เลขออบเจ็กต์ของทุกหน้า ตามลำดับหน้า */
  std::vector<int> Pages() const {
    std::vector<int> out;
    int pagesRoot = FirstRef(GetKey(objs[root].body, "/Pages"));
    std::vector<int> stack{pagesRoot};
    int guard = 0;
    while (!stack.empty() && guard++ < 2000000) {
      int n = stack.back(); stack.pop_back();
      if (n <= 0 || (size_t)n >= objs.size() || !objs[n].present) continue;
      std::string kids = GetKey(objs[n].body, "/Kids");
      if (kids.empty()) { out.push_back(n); continue; }
      Bytes kb(kids.begin(), kids.end()); std::vector<int> r; Refs(kb, 0, kb.size(), r);
      for (size_t k = r.size(); k-- > 0;) stack.push_back(r[k]);
    }
    return out;
  }
  /** แทน bookmark ทั้งชุดด้วยรายการนี้ (รายการว่าง = เอา bookmark ออกทั้งหมด) */
  void SetOutlines(const std::vector<Outline>& items) {
    if (items.empty()) { SetKey(objs[root].body, "/Outlines", ""); return; }
    std::vector<int> pages = Pages();
    int rootNum = Add("<< >>");
    std::vector<int> num(items.size()), parent(items.size(), -1);
    for (size_t i = 0; i < items.size(); i++) num[i] = Add("<< >>");
    std::vector<int> last;   // รายการล่าสุดของแต่ละระดับ
    for (size_t i = 0; i < items.size(); i++) {
      int lv = max(0, min(items[i].level, (int)last.size()));
      last.resize(lv + 1); last[lv] = (int)i;
      parent[i] = lv > 0 ? last[lv - 1] : -1;
    }
    auto children = [&](int p) { std::vector<int> c; for (size_t i = 0; i < items.size(); i++) if (parent[i] == p) c.push_back((int)i); return c; };
    for (size_t i = 0; i < items.size(); i++) {
      std::vector<int> sib = children(parent[i]), kids = children((int)i);
      size_t pos = 0; while (pos < sib.size() && sib[pos] != (int)i) pos++;
      std::string s = "<< /Title " + TextString(items[i].title) + " /Parent " + Ref(parent[i] < 0 ? rootNum : num[parent[i]]);
      if (pos > 0) s += " /Prev " + Ref(num[sib[pos - 1]]);
      if (pos + 1 < sib.size()) s += " /Next " + Ref(num[sib[pos + 1]]);
      if (!kids.empty()) s += " /First " + Ref(num[kids.front()]) + " /Last " + Ref(num[kids.back()]) + " /Count -" + std::to_string(kids.size());
      int pg = items[i].page;
      if (pg >= 0 && pg < (int)pages.size()) {
        char dest[96];
        if (items[i].hasY) snprintf(dest, sizeof dest, " /Dest [%s /XYZ null %.1f null]", Ref(pages[pg]).c_str(), items[i].y);
        else snprintf(dest, sizeof dest, " /Dest [%s /Fit]", Ref(pages[pg]).c_str());
        s += dest;
      }
      s += " >>";
      objs[num[i]].body.assign(s.begin(), s.end());
    }
    std::vector<int> top = children(-1);
    std::string r = "<< /Type /Outlines /First " + Ref(num[top.front()]) + " /Last " + Ref(num[top.back()]) + " /Count " + std::to_string(top.size()) + " >>";
    objs[rootNum].body.assign(r.begin(), r.end());
    SetKey(objs[root].body, "/Outlines", Ref(rootNum));
  }
  /** ลิงก์ที่โปรแกรมสร้างไว้เป็น URI ชั่วคราว "wpdfgoto:N" เปลี่ยนเป็นลิงก์ไปหน้า N ของเอกสารจริง */
  int FixGotoLinks() {
    std::vector<int> pages = Pages();
    int fixed = 0;
    for (auto& o : objs) {
      if (!o.present) continue;
      static const char mark[] = "wpdfgoto:";
      bool has = false;
      for (size_t k = 0; k + 9 <= o.body.size() && !has; k++) if (o.body[k] == 'w' && memcmp(&o.body[k], mark, 9) == 0) has = true;
      if (!has) continue;
      std::vector<Tok> tk; size_t i = 0;
      for (;;) { Tok t = Next(o.body, i, o.body.size()); if (t.kind == TK_END) break; tk.push_back(t); }
      struct Edit { size_t a, b; std::string text; };
      std::vector<Edit> edits;
      for (size_t k = 0; k + 1 < tk.size(); k++) {
        if (tk[k].kind != TK_NAME || !Is(o.body, tk[k], "/URI") || (tk[k + 1].kind != TK_STR && tk[k + 1].kind != TK_HEX)) continue;
        Bytes v = DecodeString(o.body, tk[k + 1]);
        std::string sv(v.begin(), v.end());
        if (sv.rfind(mark, 0) != 0) continue;
        int pg = atoi(sv.c_str() + 9);
        if (pg < 0 || pg >= (int)pages.size()) continue;
        edits.push_back({tk[k].a, tk[k + 1].b, "/D [" + Ref(pages[pg]) + " /Fit]"});
        size_t lo = k > 12 ? k - 12 : 0, hi = min(tk.size() - 1, k + 12);   // ชนิดของ action ในดิกชันนารีเดียวกัน: /S /URI เป็น /S /GoTo
        for (size_t q = lo; q < hi; q++) if (tk[q].kind == TK_NAME && Is(o.body, tk[q], "/S") && tk[q + 1].kind == TK_NAME && Is(o.body, tk[q + 1], "/URI")) { edits.push_back({tk[q + 1].a, tk[q + 1].b, "/GoTo"}); break; }
        fixed++;
      }
      std::sort(edits.begin(), edits.end(), [](const Edit& x, const Edit& y) { return x.a > y.a; });
      for (auto& e : edits) { o.body.erase(o.body.begin() + e.a, o.body.begin() + e.b); o.body.insert(o.body.begin() + e.a, e.text.begin(), e.text.end()); }
    }
    return fixed;
  }
  /** เขียนไฟล์ใหม่: ทิ้งออบเจ็กต์ที่ไม่มีใครอ้างถึง และเข้ารหัสด้วยรหัสผ่านถ้ากำหนด (AES 128 บิต, PDF 1.6) */
  bool Write(Bytes& out, const std::string* password) {
    // 1) หาออบเจ็กต์ที่ยังถูกใช้ โดยไล่จาก Root และ Info
    std::vector<char> used(objs.size(), 0);
    std::vector<int> stack{root};
    if (info > 0) stack.push_back(info);
    while (!stack.empty()) {
      int n = stack.back(); stack.pop_back();
      if (n <= 0 || (size_t)n >= objs.size() || used[n] || !objs[n].present) continue;
      used[n] = 1;
      std::vector<int> r; Refs(objs[n].body, 0, objs[n].body.size(), r);
      for (int k : r) stack.push_back(k);
    }
    Crypto cr;
    Bytes key, O, U;
    int encNum = 0;
    if (id.size() < 16) { id.assign(16, 0); if (cr.Ok()) cr.Random(id.data(), 16); }
    if (password) {
      if (!cr.Ok()) return false;
      static const BYTE PAD[32] = {0x28, 0xBF, 0x4E, 0x5E, 0x4E, 0x75, 0x8A, 0x41, 0x64, 0x00, 0x4E, 0x56, 0xFF, 0xFA, 0x01, 0x08,
                                   0x2E, 0x2E, 0x00, 0xB6, 0xD0, 0x68, 0x3E, 0x80, 0x2F, 0x0C, 0xA9, 0xFE, 0x64, 0x53, 0x69, 0x7A};
      Bytes pw(password->begin(), password->end());
      pw.insert(pw.end(), PAD, PAD + 32); pw.resize(32);
      const BYTE P[4] = {0xFC, 0xFF, 0xFF, 0xFF};   // -4: อนุญาตทุกอย่างเมื่อเปิดด้วยรหัสผ่านแล้ว
      Bytes h = cr.Md5(pw);
      for (int k = 0; k < 50; k++) h = cr.Md5(h);
      O = pw;
      for (int k = 0; k < 20; k++) { Bytes kk = h; for (auto& c : kk) c ^= (BYTE)k; O = Rc4(kk, O); }
      Bytes m = pw; m.insert(m.end(), O.begin(), O.end()); m.insert(m.end(), P, P + 4); m.insert(m.end(), id.begin(), id.end());
      key = cr.Md5(m);
      for (int k = 0; k < 50; k++) key = cr.Md5(key);
      Bytes um(PAD, PAD + 32); um.insert(um.end(), id.begin(), id.end());
      U = cr.Md5(um);
      for (int k = 0; k < 20; k++) { Bytes kk = key; for (auto& c : kk) c ^= (BYTE)k; U = Rc4(kk, U); }
      U.resize(32, 0);
      encNum = Add("<< /Filter /Standard /V 4 /R 4 /Length 128 /CF << /StdCF << /CFM /AESV2 /AuthEvent /DocOpen /Length 16 >> >> /StmF /StdCF /StrF /StdCF /O " +
                   Hex(O) + " /U " + Hex(U) + " /P -4 >>");
      used.push_back(1);
    }
    auto put = [&](const std::string& s) { out.insert(out.end(), s.begin(), s.end()); };
    out.clear();
    put("%PDF-1.7\n%\xE2\xE3\xCF\xD3\n");
    std::vector<size_t> offs(objs.size(), 0);
    for (size_t n = 1; n < objs.size(); n++) {
      if (!used[n]) continue;
      Obj& o = objs[n];
      Bytes body = o.body, data = o.stream;
      if (password && (int)n != encNum) {
        Bytes ok = key;
        ok.push_back((BYTE)(n & 255)); ok.push_back((BYTE)((n >> 8) & 255)); ok.push_back((BYTE)((n >> 16) & 255));
        ok.push_back((BYTE)(o.gen & 255)); ok.push_back((BYTE)((o.gen >> 8) & 255));
        ok.push_back('s'); ok.push_back('A'); ok.push_back('l'); ok.push_back('T');
        ok = cr.Md5(ok);
        Bytes nb; size_t i = 0, last = 0;
        for (;;) {  // สตริงทุกตัวในออบเจ็กต์ต้องถูกเข้ารหัส
          Tok t = Next(body, i, body.size());
          if (t.kind == TK_END) break;
          if (t.kind != TK_STR && t.kind != TK_HEX) continue;
          Bytes plain = DecodeString(body, t), enc;
          if (!cr.Aes(ok, plain.data(), plain.size(), enc)) return false;
          std::string hx = Hex(enc);
          nb.insert(nb.end(), body.begin() + last, body.begin() + t.a);
          nb.insert(nb.end(), hx.begin(), hx.end());
          last = t.b;
        }
        nb.insert(nb.end(), body.begin() + last, body.end());
        body.swap(nb);
        if (o.hasStream) { Bytes enc; if (!cr.Aes(ok, data.data(), data.size(), enc)) return false; data.swap(enc); }
      }
      if (o.hasStream) SetKey(body, "/Length", std::to_string(data.size()));
      offs[n] = out.size();
      put(std::to_string(n) + " " + std::to_string(o.gen) + " obj\n");
      out.insert(out.end(), body.begin(), body.end());
      if (o.hasStream) { put("\nstream\n"); out.insert(out.end(), data.begin(), data.end()); put("\nendstream"); }
      put("\nendobj\n");
    }
    size_t xr = out.size();
    put("xref\n0 " + std::to_string(objs.size()) + "\n0000000000 65535 f \n");
    for (size_t n = 1; n < objs.size(); n++) {
      char line[32];
      if (used[n]) snprintf(line, sizeof line, "%010u %05d n \n", (unsigned)offs[n], objs[n].gen);
      else snprintf(line, sizeof line, "0000000000 65535 f \n");
      put(line);
    }
    std::string tr = "trailer\n<< /Size " + std::to_string(objs.size()) + " /Root " + Ref(root);
    if (info > 0 && used[info]) tr += " /Info " + Ref(info);
    tr += " /ID [" + Hex(id) + Hex(id) + "]";
    if (encNum) tr += " /Encrypt " + Ref(encNum);
    tr += " >>\nstartxref\n" + std::to_string(xr) + "\n%%EOF\n";
    put(tr);
    return true;
  }
};

}  // namespace post
