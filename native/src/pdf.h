// W-PDFViewer - PDFium document wrapper
#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include "fpdfview.h"
#include "fpdf_edit.h"
#include "fpdf_save.h"
#include "fpdf_ppo.h"
#include "fpdf_text.h"
#include "fpdf_formfill.h"

typedef std::vector<unsigned char> Bytes;

inline bool ReadFileBytes(const std::wstring& path, Bytes& out) {
  HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  LARGE_INTEGER sz;
  bool ok = GetFileSizeEx(h, &sz) && sz.QuadPart < 0x7fffffff;
  if (ok) {
    out.resize((size_t)sz.QuadPart);
    DWORD got = 0;
    ok = out.empty() || (ReadFile(h, out.data(), (DWORD)out.size(), &got, nullptr) && got == out.size());
  }
  CloseHandle(h);
  return ok;
}

inline bool WriteFileBytes(const std::wstring& path, const Bytes& data) {
  HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  DWORD put = 0;
  bool ok = data.empty() || (WriteFile(h, data.data(), (DWORD)data.size(), &put, nullptr) && put == data.size());
  CloseHandle(h);
  return ok;
}

struct MemWriter : FPDF_FILEWRITE {
  Bytes data;
  MemWriter() { version = 1; WriteBlock = &Write; }
  static int Write(FPDF_FILEWRITE* self, const void* p, unsigned long n) {
    MemWriter* w = static_cast<MemWriter*>(self);
    const unsigned char* b = static_cast<const unsigned char*>(p);
    w->data.insert(w->data.end(), b, b + n);
    return 1;
  }
};

class PdfDoc;
struct FormInfo : FPDF_FORMFILLINFO { PdfDoc* owner; };
/** ตัวเชื่อมฟอร์มของ PDFium กับหน้าต่างโปรแกรม: วาดใหม่เมื่อช่องกรอกเปลี่ยน และแจ้งว่าเอกสารถูกแก้ */
struct FormHooks { void (*invalidate)(PdfDoc*, FPDF_PAGE) = nullptr; void (*change)(PdfDoc*) = nullptr; };
inline FormHooks g_formHooks;
/** ตัวจับเวลาที่ PDFium ขอ (เช่น เคอร์เซอร์กะพริบในช่องกรอก) ใช้ timer ของ thread ไม่ผูกกับหน้าต่าง */
struct FormTimer { UINT_PTR id; TimerCallback fn; };
inline std::vector<FormTimer> g_formTimers;
inline void CALLBACK FormTimerProc(HWND, UINT, UINT_PTR id, DWORD) {
  for (size_t i = 0; i < g_formTimers.size(); i++) if (g_formTimers[i].id == id) { TimerCallback fn = g_formTimers[i].fn; if (fn) fn((int)id); return; }
}

class PdfDoc {
 public:
  FPDF_DOCUMENT doc = nullptr;
  FPDF_FORMHANDLE form = nullptr;
  FPDF_FONT font = nullptr;   // ฟอนต์สำหรับเครื่องมือ "เพิ่มข้อความ"
  Bytes src;                  // buffer ต้องอยู่ตลอดอายุของเอกสารที่โหลดจากหน่วยความจำ
  Bytes fontData;
  FormInfo info;
  std::vector<FPDF_PAGE> pages;
  std::vector<FPDF_TEXTPAGE> texts;

  ~PdfDoc() { Close(); }
  bool IsOpen() const { return doc != nullptr; }
  int Count() const { return doc ? FPDF_GetPageCount(doc) : 0; }

  /** โหลดจาก bytes; คืน false แล้วดู FPDF_GetLastError() (FPDF_ERR_PASSWORD = ต้องใช้รหัสผ่าน) */
  bool Load(Bytes&& bytes, const char* password) {
    Bytes keep = std::move(bytes);
    FPDF_DOCUMENT d = FPDF_LoadMemDocument(keep.data(), (int)keep.size(), password);
    if (!d) { bytes = std::move(keep); return false; }
    Close();
    src = std::move(keep);
    Attach(d);
    return true;
  }

  /** ใช้เอกสารที่สร้างขึ้นใหม่ (เช่น ผลจากการรวมไฟล์) แทนเอกสารปัจจุบัน */
  void Adopt(FPDF_DOCUMENT d) {
    Close();
    Attach(d);
  }

  void Close() {
    ClosePages();
    if (form) { FPDFDOC_ExitFormFillEnvironment(form); form = nullptr; }
    if (font) { FPDFFont_Close(font); font = nullptr; }
    if (doc) { FPDF_CloseDocument(doc); doc = nullptr; }
    src.clear();
  }

  void ClosePages() {
    for (auto& t : texts) if (t) { FPDFText_ClosePage(t); t = nullptr; }
    for (auto& p : pages) if (p) {
      if (form) FORM_OnBeforeClosePage(p, form);
      FPDF_ClosePage(p);
      p = nullptr;
    }
    pages.assign(Count(), nullptr);
    texts.assign(Count(), nullptr);
  }

  FPDF_PAGE Page(int i) {
    if (i < 0 || i >= (int)pages.size()) return nullptr;
    if (!pages[i]) {
      pages[i] = FPDF_LoadPage(doc, i);
      if (pages[i] && form) FORM_OnAfterLoadPage(pages[i], form);
    }
    return pages[i];
  }

  FPDF_TEXTPAGE Text(int i) {
    if (i < 0 || i >= (int)texts.size()) return nullptr;
    if (!texts[i]) { FPDF_PAGE p = Page(i); if (p) texts[i] = FPDFText_LoadPage(p); }
    return texts[i];
  }

  void DropText(int i) {
    if (i >= 0 && i < (int)texts.size() && texts[i]) { FPDFText_ClosePage(texts[i]); texts[i] = nullptr; }
  }

  /** ขนาดหน้า (point) ตามการหมุนปัจจุบัน */
  void PageSize(int i, double& w, double& h) {
    w = 595; h = 842;
    if (i < (int)pages.size() && pages[i]) { w = FPDF_GetPageWidth(pages[i]); h = FPDF_GetPageHeight(pages[i]); }
    else FPDF_GetPageSizeByIndex(doc, i, &w, &h);
    if (w < 1) w = 1;
    if (h < 1) h = 1;
  }

  /** อัปเดต content stream ของหน้าหลังแก้ไข object */
  void Commit(int i) {
    FPDF_PAGE p = Page(i);
    if (p) FPDFPage_GenerateContent(p);
    DropText(i);
  }

  bool Save(Bytes& out) {
    if (!doc) return false;
    MemWriter w;
    if (!FPDF_SaveAsCopy(doc, &w, 0)) return false;
    out.swap(w.data);
    return true;
  }

  FPDF_FONT Font() {
    if (font || !doc) return font;
    wchar_t win[MAX_PATH];
    GetWindowsDirectoryW(win, MAX_PATH);
    const wchar_t* names[] = { L"\\Fonts\\tahoma.ttf", L"\\Fonts\\LeelawUI.ttf", L"\\Fonts\\arial.ttf" };
    for (const wchar_t* n : names) {
      if (ReadFileBytes(std::wstring(win) + n, fontData) && !fontData.empty()) {
        font = FPDFText_LoadFont(doc, fontData.data(), (uint32_t)fontData.size(), FPDF_FONT_TRUETYPE, 1);
        if (font) break;
      }
    }
    return font;
  }

 private:
  void Attach(FPDF_DOCUMENT d) {
    doc = d;
    ZeroMemory(static_cast<FPDF_FORMFILLINFO*>(&info), sizeof(FPDF_FORMFILLINFO));
    info.version = 1;
    info.owner = this;
    info.FFI_Invalidate = [](FPDF_FORMFILLINFO* p, FPDF_PAGE page, double, double, double, double) {
      if (g_formHooks.invalidate) g_formHooks.invalidate(static_cast<FormInfo*>(p)->owner, page);
    };
    info.FFI_OutputSelectedRect = [](FPDF_FORMFILLINFO* p, FPDF_PAGE page, double, double, double, double) {
      if (g_formHooks.invalidate) g_formHooks.invalidate(static_cast<FormInfo*>(p)->owner, page);
    };
    info.FFI_SetCursor = [](FPDF_FORMFILLINFO*, int) {};
    info.FFI_SetTimer = [](FPDF_FORMFILLINFO*, int ms, TimerCallback fn) -> int {
      UINT_PTR id = SetTimer(nullptr, 0, (UINT)max(ms, 50), FormTimerProc);
      if (id) g_formTimers.push_back(FormTimer{id, fn});
      return (int)id;
    };
    info.FFI_KillTimer = [](FPDF_FORMFILLINFO*, int id) {
      KillTimer(nullptr, (UINT_PTR)id);
      for (size_t i = 0; i < g_formTimers.size(); i++) if (g_formTimers[i].id == (UINT_PTR)id) { g_formTimers.erase(g_formTimers.begin() + i); break; }
    };
    info.FFI_GetLocalTime = [](FPDF_FORMFILLINFO*) -> FPDF_SYSTEMTIME {
      SYSTEMTIME s; GetLocalTime(&s);
      FPDF_SYSTEMTIME t = { s.wYear, s.wMonth, s.wDayOfWeek, s.wDay, s.wHour, s.wMinute, s.wSecond, s.wMilliseconds };
      return t;
    };
    info.FFI_OnChange = [](FPDF_FORMFILLINFO* p) { if (g_formHooks.change) g_formHooks.change(static_cast<FormInfo*>(p)->owner); };
    info.FFI_GetPage = [](FPDF_FORMFILLINFO* p, FPDF_DOCUMENT, int index) -> FPDF_PAGE {
      return static_cast<FormInfo*>(p)->owner->Page(index);
    };
    info.FFI_GetCurrentPage = [](FPDF_FORMFILLINFO* p, FPDF_DOCUMENT) -> FPDF_PAGE {
      return static_cast<FormInfo*>(p)->owner->Page(0);
    };
    info.FFI_GetRotation = [](FPDF_FORMFILLINFO*, FPDF_PAGE) -> int { return 0; };
    info.FFI_ExecuteNamedAction = [](FPDF_FORMFILLINFO*, FPDF_BYTESTRING) {};
    info.FFI_SetTextFieldFocus = [](FPDF_FORMFILLINFO*, FPDF_WIDESTRING, FPDF_DWORD, FPDF_BOOL) {};
    info.FFI_DoURIAction = [](FPDF_FORMFILLINFO*, FPDF_BYTESTRING) {};
    info.FFI_DoGoToAction = [](FPDF_FORMFILLINFO*, int, int, float*, int) {};
    form = FPDFDOC_InitFormFillEnvironment(doc, &info);
    if (form) {  // ระบายสีฟ้าอ่อนบนช่องที่กรอกได้ ให้เห็นว่าคลิกแล้วพิมพ์ได้
      FPDF_SetFormFieldHighlightColor(form, FPDF_FORMFIELD_UNKNOWN, 0xFFD7BF);
      FPDF_SetFormFieldHighlightAlpha(form, 80);
    }
    pages.assign(Count(), nullptr);
    texts.assign(Count(), nullptr);
  }
};
