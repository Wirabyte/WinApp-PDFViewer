// W-PDFViewer - อ่านและตรวจลายเซ็นดิจิทัลในไฟล์ PDF (อ่านอย่างเดียว ไม่ได้เซ็น)
// PDFium ให้ข้อมูลดิบของลายเซ็น (PKCS#7, ByteRange) ส่วนการตรวจใช้ CryptoAPI ของ Windows
#pragma once
#include "pdf.h"
#include <wincrypt.h>
#include <cryptuiapi.h>
#include "fpdf_signature.h"

struct SigInfo {
  std::wstring signer, issuer, validFrom, validTo, time, reason;
  std::string subFilter;
  bool hasCert = false;     // อ่านใบรับรองของผู้เซ็นได้
  bool checked = false;     // ตรวจความถูกต้องของลายเซ็นได้ (ชนิดที่รองรับ)
  bool intact = false;      // ส่วนที่เซ็นไว้ไม่ถูกแก้ไข และลายเซ็นตรงกับใบรับรอง
  bool coversAll = false;   // ลายเซ็นครอบคลุมถึงท้ายไฟล์ (ไม่มีการเพิ่มข้อมูลหลังเซ็น)
  bool trusted = false;     // สายใบรับรองเชื่อถือได้ตาม Windows ในขณะนี้
  PCCERT_CONTEXT cert = nullptr;
};

inline void FreeSignatures(std::vector<SigInfo>& v) {
  for (auto& s : v) if (s.cert) CertFreeCertificateContext(s.cert);
  v.clear();
}

inline std::wstring SigDate(const FILETIME& ft) {
  FILETIME lf; SYSTEMTIME st;
  if (!FileTimeToLocalFileTime(&ft, &lf) || !FileTimeToSystemTime(&lf, &st)) return L"";
  wchar_t b[32]; swprintf(b, 32, L"%04d-%02d-%02d", st.wYear, st.wMonth, st.wDay);
  return b;
}
/** "D:20261112153000+07'00'" เป็น "2026-11-12 15:30:00 (+07:00)" */
inline std::wstring SigTime(const std::string& t) {
  size_t p = t.rfind("D:", 0) == 0 ? 2 : 0;
  if (t.size() < p + 14) return std::wstring(t.begin(), t.end());
  std::string s = t.substr(p, 4) + "-" + t.substr(p + 4, 2) + "-" + t.substr(p + 6, 2) + " " + t.substr(p + 8, 2) + ":" + t.substr(p + 10, 2) + ":" + t.substr(p + 12, 2);
  std::string tz = t.substr(p + 14);
  if (tz.size() >= 3 && (tz[0] == '+' || tz[0] == '-')) {
    std::string mm = tz.size() >= 6 ? tz.substr(4, 2) : "00";
    s += " (" + tz.substr(0, 3) + ":" + mm + ")";
  } else if (!tz.empty() && tz[0] == 'Z') s += " (UTC)";
  return std::wstring(s.begin(), s.end());
}

inline std::vector<SigInfo> ReadSignatures(FPDF_DOCUMENT doc, const Bytes& file) {
  std::vector<SigInfo> out;
  const DWORD ENC = X509_ASN_ENCODING | PKCS_7_ASN_ENCODING;
  int n = doc ? FPDF_GetSignatureCount(doc) : 0;
  for (int i = 0; i < n; i++) {
    FPDF_SIGNATURE sg = FPDF_GetSignatureObject(doc, i);
    if (!sg) continue;
    SigInfo info;
    // --- ข้อมูลจากพจนานุกรมลายเซ็นของ PDF ---
    unsigned long len = FPDFSignatureObj_GetContents(sg, nullptr, 0);
    std::vector<BYTE> p7(len);
    if (len) FPDFSignatureObj_GetContents(sg, p7.data(), len);
    if (len >= 2 && p7[0] == 0x30) {  // ตัดศูนย์ที่เติมท้ายออก ให้เหลือเฉพาะก้อน DER
      size_t hdr = 2, body = p7[1];
      if (p7[1] & 0x80) { int k = p7[1] & 0x7f; body = 0; hdr = 2 + k; for (int j = 0; j < k && 2 + j < (int)len; j++) body = (body << 8) | p7[2 + j]; }
      if (hdr + body <= len) len = (unsigned long)(hdr + body);
    }
    unsigned long cnt = FPDFSignatureObj_GetByteRange(sg, nullptr, 0);
    std::vector<int> br(cnt);
    if (cnt) FPDFSignatureObj_GetByteRange(sg, br.data(), cnt);
    char buf[128] = "";
    if (FPDFSignatureObj_GetSubFilter(sg, buf, sizeof buf)) info.subFilter = buf;
    buf[0] = 0;
    if (FPDFSignatureObj_GetTime(sg, buf, sizeof buf)) info.time = SigTime(buf);
    unsigned long rl = FPDFSignatureObj_GetReason(sg, nullptr, 0);
    if (rl > 2) { std::vector<wchar_t> r(rl / 2 + 1, 0); FPDFSignatureObj_GetReason(sg, r.data(), rl); info.reason = r.data(); }

    bool rangesOk = br.size() == 4;
    for (size_t k = 0; rangesOk && k + 1 < br.size(); k += 2)
      if (br[k] < 0 || br[k + 1] < 0 || (size_t)br[k] + (size_t)br[k + 1] > file.size()) rangesOk = false;
    info.coversAll = rangesOk && (size_t)br[2] + (size_t)br[3] == file.size();

    // --- ใบรับรองและการตรวจลายเซ็น ---
    bool detached = info.subFilter == "adbe.pkcs7.detached" || info.subFilter == "ETSI.CAdES.detached";
    HCRYPTMSG msg = len ? CryptMsgOpenToDecode(ENC, detached ? CMSG_DETACHED_FLAG : 0, 0, 0, nullptr, nullptr) : nullptr;
    if (msg && CryptMsgUpdate(msg, p7.data(), len, TRUE)) {
      bool fed = detached && rangesOk;
      for (size_t k = 0; fed && k + 1 < br.size(); k += 2)
        if (!CryptMsgUpdate(msg, file.data() + br[k], (DWORD)br[k + 1], k + 2 >= br.size())) fed = false;
      HCERTSTORE store = CertOpenStore(CERT_STORE_PROV_MSG, ENC, 0, 0, msg);
      DWORD sz = 0;
      if (store && CryptMsgGetParam(msg, CMSG_SIGNER_CERT_INFO_PARAM, 0, nullptr, &sz) && sz) {
        std::vector<BYTE> ci(sz);
        if (CryptMsgGetParam(msg, CMSG_SIGNER_CERT_INFO_PARAM, 0, ci.data(), &sz)) {
          if (PCCERT_CONTEXT cert = CertGetSubjectCertificateFromStore(store, ENC, (PCERT_INFO)ci.data())) {
            wchar_t name[512];
            if (CertGetNameStringW(cert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, name, 512) > 1) info.signer = name;
            if (CertGetNameStringW(cert, CERT_NAME_SIMPLE_DISPLAY_TYPE, CERT_NAME_ISSUER_FLAG, nullptr, name, 512) > 1) info.issuer = name;
            info.validFrom = SigDate(cert->pCertInfo->NotBefore); info.validTo = SigDate(cert->pCertInfo->NotAfter);
            info.hasCert = true;
            if (fed) { info.checked = true; info.intact = CryptMsgControl(msg, 0, CMSG_CTRL_VERIFY_SIGNATURE, cert->pCertInfo) != FALSE; }
            CERT_CHAIN_PARA para{}; para.cbSize = sizeof para;
            PCCERT_CHAIN_CONTEXT chain = nullptr;
            if (CertGetCertificateChain(nullptr, cert, nullptr, store, &para, 0, nullptr, &chain)) {
              CERT_CHAIN_POLICY_PARA pp{}; pp.cbSize = sizeof pp;
              CERT_CHAIN_POLICY_STATUS ps{}; ps.cbSize = sizeof ps;
              if (CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_BASE, chain, &pp, &ps)) info.trusted = ps.dwError == 0;
              CertFreeCertificateChain(chain);
            }
            info.cert = cert;  // เก็บไว้ให้หน้าต่างดูใบรับรองของ Windows
          }
        }
      }
      if (store) CertCloseStore(store, 0);
    }
    if (msg) CryptMsgClose(msg);
    out.push_back(info);
  }
  return out;
}

/** เปิดหน้าต่างดูใบรับรองมาตรฐานของ Windows (เห็นสายใบรับรองและรายละเอียดทั้งหมด) */
inline void ViewCertificate(HWND owner, PCCERT_CONTEXT cert) {
  if (!cert) return;
  CRYPTUI_VIEWCERTIFICATE_STRUCTW vs{};
  vs.dwSize = sizeof vs; vs.hwndParent = owner; vs.pCertContext = cert;
  BOOL changed = FALSE;
  // โหลด cryptui.dll ตอนใช้งาน (toolchain รุ่น 32 บิตไม่มี import library ของไฟล์นี้)
  typedef BOOL(WINAPI* Fn)(const CRYPTUI_VIEWCERTIFICATE_STRUCTW*, BOOL*);
  HMODULE m = LoadLibraryW(L"cryptui.dll");
  Fn f = m ? (Fn)(void*)GetProcAddress(m, "CryptUIDlgViewCertificateW") : nullptr;
  if (f) f(&vs, &changed);
}
