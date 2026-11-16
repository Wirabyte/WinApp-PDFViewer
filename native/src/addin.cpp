// W-PDFViewer Office add-in (COM, C++ ล้วน ไม่ใช้ ATL). เพิ่มปุ่ม "Save as W-PDF" ใน Word, PowerPoint และ Excel
// ทั้งในหน้า File (backstage) และแท็บ Home. ลงทะเบียนใต้ HKCU โดยตัวโปรแกรมหลัก จึงไม่ต้องใช้สิทธิ์ผู้ดูแลระบบ
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <ole2.h>
#include <commdlg.h>
#include <shellapi.h>
#include <string>

// {7D3C1A52-9B1E-4C6F-A241-5E0F3B8C6D91}
static const GUID CLSID_Addin = {0x7d3c1a52, 0x9b1e, 0x4c6f, {0xa2, 0x41, 0x5e, 0x0f, 0x3b, 0x8c, 0x6d, 0x91}};
static const GUID IID_IDTExt2 = {0xB65AD801, 0xABAF, 0x11D0, {0xBB, 0x8B, 0x00, 0xA0, 0xC9, 0x0F, 0x27, 0x44}};
static const GUID IID_IRibbonExt = {0x000C0396, 0x0000, 0x0000, {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

struct IDTExt2 : IDispatch {
  virtual HRESULT STDMETHODCALLTYPE OnConnection(IDispatch* app, int mode, IDispatch* inst, SAFEARRAY** custom) = 0;
  virtual HRESULT STDMETHODCALLTYPE OnDisconnection(int mode, SAFEARRAY** custom) = 0;
  virtual HRESULT STDMETHODCALLTYPE OnAddInsUpdate(SAFEARRAY** custom) = 0;
  virtual HRESULT STDMETHODCALLTYPE OnStartupComplete(SAFEARRAY** custom) = 0;
  virtual HRESULT STDMETHODCALLTYPE OnBeginShutdown(SAFEARRAY** custom) = 0;
};
struct IRibbonExt : IDispatch {
  virtual HRESULT STDMETHODCALLTYPE GetCustomUI(BSTR id, BSTR* xml) = 0;
};

// ---------- late-bound automation helpers ----------
/** args เรียงกลับหลัง (ตัวสุดท้ายอยู่ index 0) ตามข้อกำหนดของ IDispatch::Invoke */
static HRESULT Call(IDispatch* d, WORD kind, const wchar_t* name, VARIANT* res, UINT n = 0, VARIANT* args = nullptr) {
  if (!d) return E_POINTER;
  DISPID id; LPOLESTR nm = (LPOLESTR)name;
  HRESULT hr = d->GetIDsOfNames(IID_NULL, &nm, 1, LOCALE_USER_DEFAULT, &id);
  if (FAILED(hr)) return hr;
  DISPPARAMS dp{args, nullptr, n, 0};
  return d->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, kind, &dp, res, nullptr, nullptr);
}
static IDispatch* GetObj(IDispatch* d, const wchar_t* name) {
  VARIANT v; VariantInit(&v);
  if (FAILED(Call(d, DISPATCH_PROPERTYGET, name, &v)) || v.vt != VT_DISPATCH) { VariantClear(&v); return nullptr; }
  return v.pdispVal;
}
static std::wstring GetStr(IDispatch* d, const wchar_t* name) {
  VARIANT v; VariantInit(&v);
  std::wstring s;
  if (SUCCEEDED(Call(d, DISPATCH_PROPERTYGET, name, &v)) && v.vt == VT_BSTR && v.bstrVal) s = v.bstrVal;
  VariantClear(&v);
  return s;
}
static DWORD RegDword(const wchar_t* key, const wchar_t* name, DWORD def) {
  HKEY k; DWORD v = def, sz = sizeof v;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_READ, &k) != ERROR_SUCCESS) return def;
  if (RegQueryValueExW(k, name, nullptr, nullptr, (BYTE*)&v, &sz) != ERROR_SUCCESS) v = def;
  RegCloseKey(k);
  return v;
}
static std::wstring RegStr(const wchar_t* key, const wchar_t* name) {
  HKEY k; wchar_t buf[1024]; DWORD sz = sizeof buf - sizeof(wchar_t);
  if (RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_READ, &k) != ERROR_SUCCESS) return L"";
  LONG r = RegQueryValueExW(k, name, nullptr, nullptr, (BYTE*)buf, &sz);
  RegCloseKey(k);
  if (r != ERROR_SUCCESS) return L"";
  buf[sz / sizeof(wchar_t)] = 0;
  return buf;
}
/** ภาษาเดียวกับที่ตั้งไว้ในโปรแกรมหลัก: 0 English, 1 ตามระบบ, 2 ไทย */
static bool English() {
  DWORD lang = RegDword(L"Software\\W-PDFViewer\\Settings", L"Lang", 0);
  return lang == 0 || (lang == 1 && PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_THAI);
}

static std::wstring ViewerExe() { return RegStr(L"Software\\W-PDFViewer", L"ExePath"); }
static void OpenViewer(const std::wstring& pdf) {
  std::wstring exe = ViewerExe(), arg = pdf.empty() ? L"" : L"\"" + pdf + L"\"";
  if (exe.empty() || (INT_PTR)ShellExecuteW(nullptr, L"open", exe.c_str(), arg.c_str(), nullptr, SW_SHOWNORMAL) <= 32) {
    if (!pdf.empty()) ShellExecuteW(nullptr, L"open", pdf.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  }
}
enum { EXPORT_OPEN, EXPORT_ONLY, EXPORT_TEMP };
/** ส่งออกเอกสารที่เปิดอยู่เป็น PDF. EXPORT_OPEN = ถามที่บันทึกแล้วเปิดใน W-PDFViewer, EXPORT_ONLY = ถามที่บันทึกอย่างเดียว,
    EXPORT_TEMP = บันทึกลงโฟลเดอร์ชั่วคราวโดยไม่ถาม (ใช้แนบอีเมล). คืน true และพาธใน out เมื่อสำเร็จ */
static bool ExportPdf(IDispatch* app, int mode, std::wstring& out) {
  bool en = English();
  const wchar_t* cap = L"W-PDFViewer";
  std::wstring appName = GetStr(app, L"Name");
  bool word = appName.find(L"Word") != std::wstring::npos, excel = appName.find(L"Excel") != std::wstring::npos;
  IDispatch* doc = GetObj(app, word ? L"ActiveDocument" : excel ? L"ActiveWorkbook" : L"ActivePresentation");
  HWND owner = GetActiveWindow();
  if (!doc) { MessageBoxW(owner, en ? L"Open a document first." : L"กรุณาเปิดเอกสารก่อน", cap, MB_OK | MB_ICONINFORMATION); return false; }
  std::wstring name = GetStr(doc, L"Name"), dir = GetStr(doc, L"Path");
  size_t dot = name.rfind(L'.');
  if (dot != std::wstring::npos) name.resize(dot);
  if (dir.rfind(L"http", 0) == 0) dir.clear();   // เอกสารบน OneDrive/SharePoint: ให้ผู้ใช้เลือกโฟลเดอร์ในเครื่อง
  wchar_t file[MAX_PATH * 2];
  lstrcpynW(file, (name + L".pdf").c_str(), MAX_PATH * 2);
  OPENFILENAMEW ofn{}; ofn.lStructSize = sizeof ofn; ofn.hwndOwner = owner;
  ofn.lpstrFilter = en ? L"PDF files (*.pdf)\0*.pdf\0" : L"ไฟล์ PDF (*.pdf)\0*.pdf\0";
  ofn.lpstrFile = file; ofn.nMaxFile = MAX_PATH * 2; ofn.lpstrDefExt = L"pdf";
  ofn.lpstrInitialDir = dir.empty() ? nullptr : dir.c_str();
  ofn.lpstrTitle = en ? L"Save as PDF (W-PDFViewer)" : L"บันทึกเป็น PDF (W-PDFViewer)";
  ofn.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
  if (mode == EXPORT_TEMP) {
    wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp);
    lstrcpynW(file, (std::wstring(tmp) + name + L".pdf").c_str(), MAX_PATH * 2);
  } else if (!GetSaveFileNameW(&ofn)) { doc->Release(); return false; }

  HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
  VARIANT a[2]; VariantInit(&a[0]); VariantInit(&a[1]);
  BSTR path = SysAllocString(file);
  HRESULT hr;
  if (word) {            // Document.ExportAsFixedFormat(OutputFileName, wdExportFormatPDF = 17)
    a[1].vt = VT_BSTR; a[1].bstrVal = path; a[0].vt = VT_I4; a[0].lVal = 17;
    hr = Call(doc, DISPATCH_METHOD, L"ExportAsFixedFormat", nullptr, 2, a);
  } else if (excel) {    // Workbook.ExportAsFixedFormat(xlTypePDF = 0, Filename)
    a[1].vt = VT_I4; a[1].lVal = 0; a[0].vt = VT_BSTR; a[0].bstrVal = path;
    hr = Call(doc, DISPATCH_METHOD, L"ExportAsFixedFormat", nullptr, 2, a);
  } else {               // Presentation.SaveAs(FileName, ppSaveAsPDF = 32)
    a[1].vt = VT_BSTR; a[1].bstrVal = path; a[0].vt = VT_I4; a[0].lVal = 32;
    hr = Call(doc, DISPATCH_METHOD, L"SaveAs", nullptr, 2, a);
  }
  SysFreeString(path);
  doc->Release();
  SetCursor(old);
  if (FAILED(hr) || GetFileAttributesW(file) == INVALID_FILE_ATTRIBUTES) {
    MessageBoxW(owner, en ? L"Could not save the PDF." : L"บันทึกเป็น PDF ไม่สำเร็จ", cap, MB_OK | MB_ICONWARNING);
    return false;
  }
  out = file;
  if (mode == EXPORT_OPEN) OpenViewer(out);   // ตำแหน่ง exe ถูกบันทึกไว้ตอนติดตั้ง add-in
  return true;
}

/** สร้าง PDF แล้วเปิดอีเมลใหม่ใน Outlook พร้อมแนบไฟล์ */
static void EmailPdf(IDispatch* app) {
  std::wstring pdf;
  if (!ExportPdf(app, EXPORT_TEMP, pdf)) return;
  bool en = English(), ok = false;
  CLSID clsid; IDispatch* outlook = nullptr;
  if (SUCCEEDED(CLSIDFromProgID(L"Outlook.Application", &clsid)) &&
      SUCCEEDED(CoCreateInstance(clsid, nullptr, CLSCTX_LOCAL_SERVER, IID_IDispatch, (void**)&outlook)) && outlook) {
    VARIANT kind; VariantInit(&kind); kind.vt = VT_I4; kind.lVal = 0;   // olMailItem
    VARIANT item; VariantInit(&item);
    if (SUCCEEDED(Call(outlook, DISPATCH_METHOD, L"CreateItem", &item, 1, &kind)) && item.vt == VT_DISPATCH && item.pdispVal) {
      if (IDispatch* att = GetObj(item.pdispVal, L"Attachments")) {
        VARIANT p; VariantInit(&p); p.vt = VT_BSTR; p.bstrVal = SysAllocString(pdf.c_str());
        ok = SUCCEEDED(Call(att, DISPATCH_METHOD, L"Add", nullptr, 1, &p));
        VariantClear(&p);
        att->Release();
      }
      if (ok) ok = SUCCEEDED(Call(item.pdispVal, DISPATCH_METHOD, L"Display", nullptr));
    }
    VariantClear(&item);
    outlook->Release();
  }
  if (!ok) {
    std::wstring msg = (en ? L"Could not open a new Outlook message. The PDF was saved here:\n" : L"เปิดอีเมลใหม่ใน Outlook ไม่ได้ ไฟล์ PDF ถูกบันทึกไว้ที่:\n") + pdf;
    MessageBoxW(GetActiveWindow(), msg.c_str(), L"W-PDFViewer", MB_OK | MB_ICONINFORMATION);
  }
}

// ---------- the add-in object ----------
enum { DISPID_GETCUSTOMUI = 1, DISPID_ONSAVEPDF = 100, DISPID_ONSAVEONLY, DISPID_ONEMAILPDF, DISPID_ONOPENVIEWER };
static LONG g_objects = 0;

struct Addin : IDTExt2, IRibbonExt {
  LONG ref = 1;
  IDispatch* app = nullptr;
  Addin() { InterlockedIncrement(&g_objects); }
  virtual ~Addin() { if (app) app->Release(); InterlockedDecrement(&g_objects); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
    if (!out) return E_POINTER;
    if (IsEqualIID(iid, IID_IUnknown) || IsEqualIID(iid, IID_IDispatch) || IsEqualIID(iid, IID_IRibbonExt)) *out = static_cast<IRibbonExt*>(this);
    else if (IsEqualIID(iid, IID_IDTExt2)) *out = static_cast<IDTExt2*>(this);
    else { *out = nullptr; return E_NOINTERFACE; }
    AddRef();
    return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&ref); }
  ULONG STDMETHODCALLTYPE Release() override { LONG r = InterlockedDecrement(&ref); if (!r) delete this; return r; }

  HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT* n) override { if (n) *n = 0; return S_OK; }
  HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT, LCID, ITypeInfo** ti) override { if (ti) *ti = nullptr; return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID, LPOLESTR* names, UINT n, LCID, DISPID* ids) override {
    if (!names || !ids || n < 1) return E_INVALIDARG;
    if (lstrcmpiW(names[0], L"GetCustomUI") == 0) ids[0] = DISPID_GETCUSTOMUI;
    else if (lstrcmpiW(names[0], L"OnSavePdf") == 0) ids[0] = DISPID_ONSAVEPDF;
    else if (lstrcmpiW(names[0], L"OnSaveOnly") == 0) ids[0] = DISPID_ONSAVEONLY;
    else if (lstrcmpiW(names[0], L"OnEmailPdf") == 0) ids[0] = DISPID_ONEMAILPDF;
    else if (lstrcmpiW(names[0], L"OnOpenViewer") == 0) ids[0] = DISPID_ONOPENVIEWER;
    else { ids[0] = DISPID_UNKNOWN; return DISP_E_UNKNOWNNAME; }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Invoke(DISPID id, REFIID, LCID, WORD, DISPPARAMS* dp, VARIANT* res, EXCEPINFO*, UINT*) override {
    if (id == DISPID_GETCUSTOMUI) {
      BSTR xml = nullptr;
      HRESULT hr = GetCustomUI(dp && dp->cArgs && dp->rgvarg[0].vt == VT_BSTR ? dp->rgvarg[0].bstrVal : nullptr, &xml);
      if (res) { VariantInit(res); res->vt = VT_BSTR; res->bstrVal = xml; } else SysFreeString(xml);
      return hr;
    }
    std::wstring out;
    if (id == DISPID_ONSAVEPDF) { ExportPdf(app, EXPORT_OPEN, out); return S_OK; }
    if (id == DISPID_ONSAVEONLY) { ExportPdf(app, EXPORT_ONLY, out); return S_OK; }
    if (id == DISPID_ONEMAILPDF) { EmailPdf(app); return S_OK; }
    if (id == DISPID_ONOPENVIEWER) { OpenViewer(L""); return S_OK; }
    return DISP_E_MEMBERNOTFOUND;
  }

  HRESULT STDMETHODCALLTYPE OnConnection(IDispatch* a, int, IDispatch*, SAFEARRAY**) override {
    if (app) app->Release();
    app = a;
    if (app) app->AddRef();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE OnDisconnection(int, SAFEARRAY**) override { if (app) { app->Release(); app = nullptr; } return S_OK; }
  HRESULT STDMETHODCALLTYPE OnAddInsUpdate(SAFEARRAY**) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE OnStartupComplete(SAFEARRAY**) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE OnBeginShutdown(SAFEARRAY**) override { return S_OK; }

  HRESULT STDMETHODCALLTYPE GetCustomUI(BSTR, BSTR* xml) override {
    if (!xml) return E_POINTER;
    bool en = English();
    std::wstring label = en ? L"Save as W-PDF" : L"บันทึกเป็น W-PDF";
    std::wstring tip = en ? L"Save this document as a PDF and open it in W-PDFViewer" : L"บันทึกเอกสารนี้เป็น PDF แล้วเปิดใน W-PDFViewer";
    auto btn = [](const wchar_t* id, const std::wstring& text, const std::wstring& hint, const wchar_t* image, const wchar_t* action) {
      return std::wstring(L"<button id=\"") + id + L"\" size=\"large\" label=\"" + text + L"\" screentip=\"" + text + L"\" supertip=\"" + hint +
             L"\" imageMso=\"" + image + L"\" onAction=\"" + action + L"\"/>";
    };
    // แท็บ W-PDF ของตัวเองบน ribbon (ต่อท้ายแท็บสุดท้าย) แบ่งเป็น 3 กลุ่ม
    std::wstring s =
      L"<customUI xmlns=\"http://schemas.microsoft.com/office/2009/07/customui\">"
      L"<ribbon><tabs><tab id=\"wpdfTab\" label=\"W-PDF\">"
      L"<group id=\"wpdfCreate\" label=\"" + std::wstring(en ? L"Create W-PDF" : L"สร้าง W-PDF") + L"\">" +
      btn(L"wpdfCreateOpen", en ? L"Create PDF" : L"สร้าง PDF", tip, L"FileSaveAsPdfOrXps", L"OnSavePdf") +
      btn(L"wpdfCreateOnly", en ? L"Save as PDF only" : L"บันทึกเป็น PDF อย่างเดียว",
          en ? L"Save this document as a PDF without opening it" : L"บันทึกเอกสารนี้เป็น PDF โดยไม่เปิดไฟล์", L"FileSave", L"OnSaveOnly") +
      L"</group><group id=\"wpdfEmail\" label=\"" + std::wstring(en ? L"Create and Email" : L"สร้างและส่งอีเมล") + L"\">" +
      btn(L"wpdfAttach", en ? L"Create and Attach to Email" : L"สร้างและแนบอีเมล",
          en ? L"Create a PDF and attach it to a new Outlook message" : L"สร้าง PDF แล้วแนบในอีเมลใหม่ของ Outlook", L"FileSendAsAttachment", L"OnEmailPdf") +
      L"</group><group id=\"wpdfApp\" label=\"W-PDFViewer\">" +
      btn(L"wpdfOpenApp", en ? L"Open W-PDFViewer" : L"เปิด W-PDFViewer",
          en ? L"Open W-PDFViewer to edit, sign, combine or convert PDF files" : L"เปิด W-PDFViewer เพื่อแก้ไข เซ็น รวม หรือแปลงไฟล์ PDF", L"FileOpen", L"OnOpenViewer") +
      L"</group></tab></tabs></ribbon>"
      L"<backstage><button id=\"wpdfFileSave\" label=\"" + label + L"\" insertBeforeMso=\"TabPrint\" isDefinitive=\"true\" onAction=\"OnSavePdf\"/></backstage>"   // วางก่อน Print = อยู่ใต้ Save As พอดี (TabPrint มีใน Office 2010 ขึ้นไปทุกรุ่น)
      L"</customUI>";
    *xml = SysAllocString(s.c_str());
    return S_OK;
  }
};

struct Factory : IClassFactory {
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
    if (IsEqualIID(iid, IID_IUnknown) || IsEqualIID(iid, IID_IClassFactory)) { *out = this; return S_OK; }
    *out = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
  ULONG STDMETHODCALLTYPE Release() override { return 1; }
  HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID iid, void** out) override {
    if (outer) return CLASS_E_NOAGGREGATION;
    Addin* a = new Addin();
    HRESULT hr = a->QueryInterface(iid, out);
    a->Release();
    return hr;
  }
  HRESULT STDMETHODCALLTYPE LockServer(BOOL) override { return S_OK; }
};
static Factory g_factory;

// export ผ่าน addin.def (ชื่อไม่ถูกตกแต่งแบบ stdcall บน 32 บิต)
extern "C" HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void** out) {
  if (!IsEqualCLSID(clsid, CLSID_Addin)) return CLASS_E_CLASSNOTAVAILABLE;
  return g_factory.QueryInterface(iid, out);
}
extern "C" HRESULT WINAPI DllCanUnloadNow() { return g_objects ? S_FALSE : S_OK; }
extern "C" BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(h);
  return TRUE;
}
