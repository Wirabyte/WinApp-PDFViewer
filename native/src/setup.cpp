// W-PDFViewer Setup - ตัวติดตั้งแบบ Wizard (C++ / Win32 ล้วน). ติดตั้งต่อผู้ใช้ ไม่ต้องใช้สิทธิ์ผู้ดูแลระบบ
// ไฟล์โปรแกรมฝังอยู่ในตัวติดตั้งเป็น resource (ดู setup.rc). ตัวติดตั้งเป็น 32 บิตเพื่อให้รันได้ทุกเครื่อง
// แล้วเลือกวางไฟล์โปรแกรมรุ่น 64 หรือ 32 บิตตาม Windows
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shellapi.h>
#include <string>
#include <vector>

enum { R_EXE64 = 101, R_PDFIUM64, R_EXE32, R_PDFIUM32, R_ADDIN64, R_ADDIN32, R_UNINSTALL };
enum { ID_BACK = 10, ID_NEXT, ID_CANCEL, ID_DIR = 100, ID_BROWSE, ID_LANG, ID_DESKTOP, ID_START, ID_DEFAULT, ID_ADDIN, ID_CTX, ID_RUN, ID_PROGRESS, ID_TERMS, ID_ACCEPT, ID_DECLINE };
enum { P_WELCOME, P_LICENSE, P_FOLDER, P_OPTIONS, P_INSTALL, P_FINISH };
static const wchar_t* APP = L"W-PDFViewer";
static const wchar_t* VERSION = L"1.6.2";
static const wchar_t* UNINST_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\W-PDFViewer";

static HINSTANCE g_inst;
static HWND g_wnd, g_back, g_next, g_cancel;
static int g_dpi = 96, g_page = P_WELCOME;
static bool g_th = false, g_ok = false;
static bool g_accept = false;          // ผู้ใช้เลือกยอมรับเงื่อนไขการใช้งานแล้ว
static bool g_update = false;          // มี W-PDFViewer ติดตั้งอยู่แล้ว: ตัวช่วยทำงานเป็นการอัปเดต
static std::wstring g_oldVersion;      // รุ่นที่ติดตั้งอยู่
static std::wstring g_dir, g_error;
static bool g_desktop = true, g_start = true, g_default = true, g_addin = true, g_ctx = true, g_run = true;
static HFONT g_font, g_bold, g_title;
static std::vector<HWND> g_ctl;

static int S(int v) { return MulDiv(v, g_dpi, 96); }
static const wchar_t* TR(const wchar_t* en, const wchar_t* th) { return g_th ? th : en; }

// ---------- helpers ----------
static std::wstring KnownDir(int csidl) { wchar_t p[MAX_PATH] = L""; SHGetFolderPathW(nullptr, csidl, nullptr, 0, p); return p; }
static bool Win64() { BOOL w = FALSE; return IsWow64Process(GetCurrentProcess(), &w) && w; }
static int WinMajor(int* minor) {
  typedef LONG(WINAPI* Fn)(OSVERSIONINFOW*);
  Fn f = (Fn)(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
  OSVERSIONINFOW v{}; v.dwOSVersionInfoSize = sizeof v;
  if (!f || f(&v) != 0) { *minor = 0; return 10; }
  *minor = (int)v.dwMinorVersion;
  return (int)v.dwMajorVersion;
}
static bool WriteRes(int id, const std::wstring& path) {
  HRSRC r = FindResourceW(g_inst, MAKEINTRESOURCEW(id), RT_RCDATA);
  HGLOBAL g = r ? LoadResource(g_inst, r) : nullptr;
  const void* data = g ? LockResource(g) : nullptr;
  DWORD size = r ? SizeofResource(g_inst, r) : 0, done = 0;
  if (!data || !size) return false;
  HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  bool ok = WriteFile(f, data, size, &done, nullptr) && done == size;
  CloseHandle(f);
  return ok;
}
static bool Shortcut(const std::wstring& link, const std::wstring& target, const std::wstring& dir) {
  IShellLinkW* sl = nullptr; bool ok = false;
  if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&sl))) return false;
  sl->SetPath(target.c_str()); sl->SetWorkingDirectory(dir.c_str()); sl->SetDescription(L"W-PDFViewer");
  IPersistFile* pf = nullptr;
  if (SUCCEEDED(sl->QueryInterface(IID_IPersistFile, (void**)&pf))) { ok = SUCCEEDED(pf->Save(link.c_str(), TRUE)); pf->Release(); }
  sl->Release();
  return ok;
}
static void RegStr(const wchar_t* key, const wchar_t* name, const std::wstring& v) {
  HKEY k;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) == ERROR_SUCCESS) {
    RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
  }
}
static void RegNum(const wchar_t* key, const wchar_t* name, DWORD v) {
  HKEY k;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) == ERROR_SUCCESS) {
    RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE*)&v, sizeof v);
    RegCloseKey(k);
  }
}
static bool RunWait(const std::wstring& exe, const std::wstring& args) {
  std::wstring cmd = L"\"" + exe + L"\" " + args;
  STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{};
  if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return false;
  WaitForSingleObject(pi.hProcess, 60000);
  CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
  return true;
}
static void Pump() { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } }

// ---------- เงื่อนไขและข้อตกลงการใช้งาน ----------
static const wchar_t* TERMS_EN =
  L"W-PDFViewer LICENSE AGREEMENT\r\n\r\n"
  L"Please read this agreement carefully. By installing or using W-PDFViewer (the \"Software\") you agree to these terms. If you do not agree, do not install the Software.\r\n\r\n"
  L"1. LICENCE\r\nYou may install and use the Software on your computers for personal or business purposes. You may not sell, rent or sublicense the Software, or remove its copyright and licence notices.\r\n\r\n"
  L"2. YOUR DOCUMENTS AND PRIVACY\r\nThe Software works on files stored on your computer. It does not upload your documents, and it does not collect or send personal data. Settings, saved signatures and the recent files list are kept only in your Windows user account.\r\n\r\n"
  L"3. PASSWORDS AND REDACTION\r\nIf you protect a file with a password and forget it, the file cannot be recovered. Redaction permanently removes content from a document. Keep a copy of the original file before using these features.\r\n\r\n"
  L"4. THIRD-PARTY COMPONENTS\r\nThe Software includes PDFium (BSD 3-Clause and Apache 2.0 licences) and the Sarabun and Prompt fonts (SIL Open Font License 1.1). Those components remain under their own licences.\r\n\r\n"
  L"5. NO WARRANTY\r\nThe Software is provided \"as is\", without warranty of any kind, express or implied, including fitness for a particular purpose. You are responsible for checking that documents produced with the Software are correct.\r\n\r\n"
  L"6. LIMITATION OF LIABILITY\r\nTo the extent permitted by law, the authors are not liable for any loss of data, loss of profit or other damage arising from the use of, or inability to use, the Software.\r\n\r\n"
  L"7. TERMINATION\r\nThis agreement ends automatically if you breach it. You may end it at any time by uninstalling the Software.\r\n";
static const wchar_t* TERMS_TH =
  L"ข้อตกลงการใช้งาน W-PDFViewer\r\n\r\n"
  L"โปรดอ่านข้อตกลงนี้ให้ครบถ้วน การติดตั้งหรือใช้งาน W-PDFViewer (\"ซอฟต์แวร์\") ถือว่าคุณยอมรับเงื่อนไขเหล่านี้ หากไม่ยอมรับ โปรดอย่าติดตั้งซอฟต์แวร์\r\n\r\n"
  L"1. สิทธิ์การใช้งาน\r\nคุณติดตั้งและใช้งานซอฟต์แวร์บนคอมพิวเตอร์ของคุณได้ ทั้งเพื่อการใช้งานส่วนตัวและในองค์กร ห้ามจำหน่าย ให้เช่า หรือให้สิทธิ์ต่อ และห้ามลบข้อความแสดงลิขสิทธิ์และสัญญาอนุญาตออกจากซอฟต์แวร์\r\n\r\n"
  L"2. เอกสารและความเป็นส่วนตัวของคุณ\r\nซอฟต์แวร์ทำงานกับไฟล์ในเครื่องของคุณเท่านั้น ไม่มีการอัปโหลดเอกสาร และไม่มีการเก็บหรือส่งข้อมูลส่วนบุคคล ค่าที่ตั้งไว้ ลายเซ็นที่บันทึก และรายการไฟล์ล่าสุด เก็บอยู่ในบัญชีผู้ใช้ Windows ของคุณเท่านั้น\r\n\r\n"
  L"3. รหัสผ่านและการปกปิดข้อมูล\r\nหากคุณใส่รหัสผ่านให้ไฟล์แล้วลืมรหัสผ่าน จะกู้ไฟล์นั้นคืนไม่ได้ การปกปิดข้อมูล (Redact) เป็นการลบเนื้อหาออกจากเอกสารอย่างถาวร ควรเก็บสำเนาไฟล์ต้นฉบับไว้ก่อนใช้ความสามารถเหล่านี้\r\n\r\n"
  L"4. ส่วนประกอบจากผู้พัฒนาอื่น\r\nซอฟต์แวร์นี้ประกอบด้วย PDFium (สัญญาอนุญาต BSD 3-Clause และ Apache 2.0) และฟอนต์ Sarabun กับ Prompt (SIL Open Font License 1.1) ส่วนประกอบเหล่านี้อยู่ภายใต้สัญญาอนุญาตของตนเอง\r\n\r\n"
  L"5. ไม่มีการรับประกัน\r\nซอฟต์แวร์ให้ใช้งาน \"ตามสภาพ\" โดยไม่มีการรับประกันใด ๆ ทั้งโดยชัดแจ้งและโดยนัย รวมถึงความเหมาะสมกับวัตถุประสงค์เฉพาะ คุณเป็นผู้รับผิดชอบตรวจสอบความถูกต้องของเอกสารที่สร้างจากซอฟต์แวร์\r\n\r\n"
  L"6. ข้อจำกัดความรับผิด\r\nภายในขอบเขตที่กฎหมายอนุญาต ผู้พัฒนาไม่รับผิดต่อการสูญหายของข้อมูล การสูญเสียรายได้ หรือความเสียหายอื่นที่เกิดจากการใช้หรือการใช้ซอฟต์แวร์ไม่ได้\r\n\r\n"
  L"7. การสิ้นสุดข้อตกลง\r\nข้อตกลงนี้สิ้นสุดโดยอัตโนมัติเมื่อคุณฝ่าฝืนเงื่อนไข และคุณยุติได้ทุกเมื่อด้วยการถอนการติดตั้งซอฟต์แวร์\r\n";
static std::wstring RegRead(const wchar_t* key, const wchar_t* name) {
  HKEY k; wchar_t buf[MAX_PATH * 2] = L""; DWORD sz = sizeof buf - sizeof(wchar_t);
  if (RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_READ, &k) != ERROR_SUCCESS) return L"";
  if (RegQueryValueExW(k, name, nullptr, nullptr, (BYTE*)buf, &sz) != ERROR_SUCCESS) buf[0] = 0;
  RegCloseKey(k);
  return buf;
}

// ---------- install ----------
static bool Install() {
  HWND bar = GetDlgItem(g_wnd, ID_PROGRESS);
  auto step = [&](int pct) { SendMessageW(bar, PBM_SETPOS, pct, 0); Pump(); };
  // โปรแกรมที่เปิดอยู่ล็อกไฟล์ไว้: ขอให้ปิดตัวเองก่อน (ถ้ามีงานยังไม่บันทึก โปรแกรมจะถามผู้ใช้เอง) แล้วรอสักครู่
  for (int i = 0; i < 50; i++) {
    HWND app = FindWindowW(L"WPdfViewerMain", nullptr);
    if (!app) break;
    if (i == 0) PostMessageW(app, WM_CLOSE, 0, 0);
    Sleep(100); Pump();
  }
  int e = SHCreateDirectoryExW(nullptr, g_dir.c_str(), nullptr);
  if (e != ERROR_SUCCESS && e != ERROR_ALREADY_EXISTS && e != ERROR_FILE_EXISTS) {
    g_error = std::wstring(TR(L"Could not create the folder:\n", L"สร้างโฟลเดอร์ไม่ได้:\n")) + g_dir;
    return false;
  }
  bool x64 = Win64();
  struct { int id; const wchar_t* name; } files[] = {
    {x64 ? R_EXE64 : R_EXE32, L"W-PDFViewer.exe"}, {x64 ? R_PDFIUM64 : R_PDFIUM32, L"pdfium.dll"},
    {R_ADDIN64, L"WPDFOffice64.dll"}, {R_ADDIN32, L"WPDFOffice32.dll"}, {R_UNINSTALL, L"Uninstall.exe"}};
  int n = 0;
  for (auto& f : files) {
    if (!WriteRes(f.id, g_dir + L"\\" + f.name)) {
      g_error = std::wstring(TR(L"Could not write this file:\n", L"เขียนไฟล์นี้ไม่ได้:\n")) + g_dir + L"\\" + f.name +
                TR(L"\n\nClose W-PDFViewer, Word, PowerPoint and Excel, then run Setup again.", L"\n\nกรุณาปิด W-PDFViewer, Word, PowerPoint และ Excel แล้วรันตัวติดตั้งอีกครั้ง");
      return false;
    }
    step(10 + 12 * ++n);
  }
  std::wstring exe = g_dir + L"\\W-PDFViewer.exe";
  if (g_desktop) Shortcut(KnownDir(CSIDL_DESKTOPDIRECTORY) + L"\\W-PDFViewer.lnk", exe, g_dir);
  if (g_start) Shortcut(KnownDir(CSIDL_PROGRAMS) + L"\\W-PDFViewer.lnk", exe, g_dir);
  step(75);
  RegStr(UNINST_KEY, L"DisplayName", APP);
  RegStr(UNINST_KEY, L"DisplayVersion", VERSION);
  RegStr(UNINST_KEY, L"Publisher", APP);
  RegStr(UNINST_KEY, L"DisplayIcon", exe);
  RegStr(UNINST_KEY, L"InstallLocation", g_dir);
  RegStr(UNINST_KEY, L"UninstallString", L"\"" + g_dir + L"\\Uninstall.exe\"");
  RegNum(UNINST_KEY, L"NoModify", 1); RegNum(UNINST_KEY, L"NoRepair", 1); RegNum(UNINST_KEY, L"EstimatedSize", 8000);
  RegNum(L"Software\\W-PDFViewer\\Settings", L"Lang", g_th ? 2 : 0);   // ภาษาของโปรแกรมตามที่เลือกในตัวติดตั้ง
  step(85);
  std::wstring args = std::wstring(g_default ? L"--reg-default " : L"") + (g_addin ? L"--reg-addin " : L"") + (g_ctx ? L"--reg-ctx" : L"");
  if (g_default || g_addin || g_ctx) RunWait(exe, args);
  // บอก Windows ว่าไฟล์และทางลัดเปลี่ยนแล้ว ไม่งั้น Explorer กับแถบงานจะยังแสดงไอคอนของรุ่นเก่าจากแคช
  SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, exe.c_str(), nullptr);
  SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, (g_dir + L"\\Uninstall.exe").c_str(), nullptr);
  SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, (KnownDir(CSIDL_DESKTOPDIRECTORY) + L"\\W-PDFViewer.lnk").c_str(), nullptr);
  SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, (KnownDir(CSIDL_PROGRAMS) + L"\\W-PDFViewer.lnk").c_str(), nullptr);
  SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST | SHCNF_FLUSH, nullptr, nullptr);
  step(100);
  return true;
}
static void Finish() {
  if (!g_ok) return;
  int minor = 0, major = WinMajor(&minor);
  if (g_default) {  // Windows 8 ขึ้นไปผู้ใช้ต้องยืนยันโปรแกรมเริ่มต้นเอง จึงเปิดหน้าตั้งค่าให้ (Windows 7 ตั้งให้แล้วตอนติดตั้ง)
    if (major >= 10) ShellExecuteW(nullptr, L"open", L"ms-settings:defaultapps?registeredAppUser=W-PDFViewer", nullptr, nullptr, SW_SHOWNORMAL);
    else if (major == 6 && minor >= 2) ShellExecuteW(nullptr, L"open", L"control.exe", L"/name Microsoft.DefaultPrograms", nullptr, SW_SHOWNORMAL);
  }
  if (g_run) ShellExecuteW(nullptr, L"open", (g_dir + L"\\W-PDFViewer.exe").c_str(), nullptr, g_dir.c_str(), SW_SHOWNORMAL);
}

// ---------- wizard pages ----------
static HWND Ctl(const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id, DWORD ex = 0) {
  HWND c = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h), g_wnd, (HMENU)(INT_PTR)id, g_inst, nullptr);
  SendMessageW(c, WM_SETFONT, (WPARAM)g_font, TRUE);
  g_ctl.push_back(c);
  return c;
}
static HWND Check(const wchar_t* text, int y, int id, bool on) {
  HWND c = Ctl(L"BUTTON", text, WS_TABSTOP | BS_AUTOCHECKBOX, 216, y, 390, 22, id);
  SendMessageW(c, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
  return c;
}
static bool Checked(int id) { return SendMessageW(GetDlgItem(g_wnd, id), BM_GETCHECK, 0, 0) == BST_CHECKED; }
static void SavePage() {
  if (g_page == P_FOLDER) { wchar_t b[MAX_PATH]; GetDlgItemTextW(g_wnd, ID_DIR, b, MAX_PATH); g_dir = b; while (!g_dir.empty() && (g_dir.back() == L'\\' || g_dir.back() == L' ')) g_dir.pop_back(); }
  if (g_page == P_OPTIONS) { g_desktop = Checked(ID_DESKTOP); g_start = Checked(ID_START); g_default = Checked(ID_DEFAULT); g_addin = Checked(ID_ADDIN); g_ctx = Checked(ID_CTX); }
  if (g_page == P_FINISH && g_ok) g_run = Checked(ID_RUN);
}
static void ShowPage(int page) {
  for (HWND c : g_ctl) DestroyWindow(c);
  g_ctl.clear();
  g_page = page;
  switch (page) {
    case P_WELCOME: {
      HWND cb = Ctl(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, 216, 250, 180, 200, ID_LANG);
      SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"English");
      SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"ไทย");
      SendMessageW(cb, CB_SETCURSEL, g_th ? 1 : 0, 0);
      break;
    }
    case P_LICENSE: {
      HWND ed = Ctl(L"EDIT", g_th ? TERMS_TH : TERMS_EN, WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, 216, 98, 392, 192, ID_TERMS, WS_EX_CLIENTEDGE);
      SendMessageW(ed, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(8), S(8)));
      HWND a = Ctl(L"BUTTON", TR(L"I accept the terms of the agreement", L"ฉันยอมรับเงื่อนไขและข้อตกลงการใช้งาน"), WS_TABSTOP | WS_GROUP | BS_AUTORADIOBUTTON, 216, 300, 390, 22, ID_ACCEPT);
      HWND d = Ctl(L"BUTTON", TR(L"I do not accept the terms", L"ฉันไม่ยอมรับเงื่อนไข"), BS_AUTORADIOBUTTON, 216, 326, 390, 22, ID_DECLINE);
      SendMessageW(g_accept ? a : d, BM_SETCHECK, BST_CHECKED, 0);
      break;
    }
    case P_FOLDER:
      Ctl(L"EDIT", g_dir.c_str(), WS_TABSTOP | ES_AUTOHSCROLL, 216, 150, 300, 24, ID_DIR, WS_EX_CLIENTEDGE);
      Ctl(L"BUTTON", TR(L"Browse…", L"เลือก…"), WS_TABSTOP, 524, 149, 82, 26, ID_BROWSE);
      break;
    case P_OPTIONS:
      Check(TR(L"Make W-PDFViewer the default program for PDF files", L"ตั้ง W-PDFViewer เป็นโปรแกรมเริ่มต้นสำหรับไฟล์ PDF"), 118, ID_DEFAULT, g_default);
      Check(TR(L"Add the W-PDF tab to Word, PowerPoint and Excel", L"เพิ่มแท็บ W-PDF ใน Word, PowerPoint และ Excel"), 148, ID_ADDIN, g_addin);
      Check(TR(L"Add \"Convert to PDF\" to the right-click menu", L"เพิ่ม \"แปลงเป็น PDF\" ในเมนูคลิกขวา"), 178, ID_CTX, g_ctx);
      Check(TR(L"Create a desktop shortcut", L"สร้างทางลัดบนเดสก์ท็อป"), 222, ID_DESKTOP, g_desktop);
      Check(TR(L"Create a Start menu shortcut", L"สร้างทางลัดในเมนู Start"), 252, ID_START, g_start);
      break;
    case P_INSTALL: {
      HWND bar = Ctl(PROGRESS_CLASSW, L"", 0, 216, 160, 390, 18, ID_PROGRESS);
      SendMessageW(bar, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
      break;
    }
    case P_FINISH:
      if (g_ok) Check(TR(L"Open W-PDFViewer now", L"เปิด W-PDFViewer ทันที"), 250, ID_RUN, g_run);
      break;
  }
  ShowWindow(g_back, page == P_LICENSE || page == P_FOLDER || page == P_OPTIONS ? SW_SHOW : SW_HIDE);
  ShowWindow(g_cancel, page == P_FINISH || page == P_INSTALL ? SW_HIDE : SW_SHOW);
  EnableWindow(g_next, page != P_INSTALL && (page != P_LICENSE || g_accept));   // ต้องยอมรับเงื่อนไขก่อนจึงไปต่อได้
  SetWindowTextW(g_back, TR(L"Back", L"ย้อนกลับ"));
  SetWindowTextW(g_cancel, TR(L"Cancel", L"ยกเลิก"));
  SetWindowTextW(g_next, page == P_OPTIONS ? (g_update ? TR(L"Update", L"อัปเดต") : TR(L"Install", L"ติดตั้ง")) : page == P_FINISH ? TR(L"Finish", L"เสร็จสิ้น") : TR(L"Next", L"ถัดไป"));
  SetWindowTextW(g_wnd, g_update ? TR(L"W-PDFViewer Update", L"อัปเดต W-PDFViewer") : TR(L"W-PDFViewer Setup", L"ติดตั้ง W-PDFViewer"));
  InvalidateRect(g_wnd, nullptr, TRUE);
  if (page == P_INSTALL) PostMessageW(g_wnd, WM_APP, 0, 0);
  else SetFocus(g_next);
}

static void Txt(HDC dc, const wchar_t* s, int x, int y, int w, int h, HFONT f, COLORREF c, UINT fmt = DT_LEFT | DT_WORDBREAK) {
  RECT r{S(x), S(y), S(x + w), S(y + h)};
  HGDIOBJ old = SelectObject(dc, f);
  SetBkMode(dc, TRANSPARENT); SetTextColor(dc, c);
  DrawTextW(dc, s, -1, &r, fmt | DT_NOPREFIX);
  SelectObject(dc, old);
}
static void Paint(HDC dc) {
  RECT cr; GetClientRect(g_wnd, &cr);
  int bw = S(190), bh = cr.bottom - S(58);
  // แถบซ้าย: โลโก้และขั้นตอน
  RECT banner{0, 0, bw, bh};
  HBRUSH dark = CreateSolidBrush(RGB(33, 37, 48)); FillRect(dc, &banner, dark); DeleteObject(dark);
  // โลโก้: ใช้ไอคอนของโปรแกรม (แผ่นสีแดงเงา ตัว P สีขาว) จะได้เหมือนกันทุกที่
  static HICON logo = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, S(56), S(56), LR_DEFAULTCOLOR);
  if (logo) DrawIconEx(dc, S(24), S(28), logo, S(56), S(56), 0, nullptr, DI_NORMAL);
  Txt(dc, L"W-PDFViewer", 24, 96, 160, 24, g_bold, RGB(255, 255, 255));
  Txt(dc, (std::wstring(TR(L"Version ", L"รุ่น ")) + VERSION).c_str(), 24, 118, 160, 20, g_font, RGB(160, 166, 180));
  // ขั้นตอนของตัวช่วย (การอัปเดตไม่มีขั้นเลือกโฟลเดอร์ เพราะใช้โฟลเดอร์เดิม)
  struct Step { int page; const wchar_t* name; };
  std::vector<Step> steps = {{P_WELCOME, g_update ? TR(L"Update", L"อัปเดต") : TR(L"Welcome", L"ยินดีต้อนรับ")}, {P_LICENSE, TR(L"Licence terms", L"ข้อตกลงการใช้งาน")}};
  if (!g_update) steps.push_back({P_FOLDER, TR(L"Folder", L"โฟลเดอร์")});
  steps.push_back({P_OPTIONS, TR(L"Options", L"ตัวเลือก")});
  steps.push_back({P_INSTALL, g_update ? TR(L"Updating", L"กำลังอัปเดต") : TR(L"Installing", L"กำลังติดตั้ง")});
  steps.push_back({P_FINISH, TR(L"Finish", L"เสร็จสิ้น")});
  for (int i = 0; i < (int)steps.size(); i++) {
    bool cur = steps[i].page == g_page;
    if (cur) { RECT m{S(14), S(176 + i * 28), S(18), S(176 + i * 28 + 20)}; HBRUSH y2 = CreateSolidBrush(RGB(226, 24, 28)); FillRect(dc, &m, y2); DeleteObject(y2); }
    Txt(dc, steps[i].name, 28, 176 + i * 28, 150, 22, cur ? g_bold : g_font, cur ? RGB(255, 255, 255) : steps[i].page < g_page ? RGB(190, 195, 205) : RGB(120, 126, 140), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
  }
  // เส้นคั่นเหนือปุ่ม
  RECT line{0, bh, cr.right, bh + 1}; HBRUSH lb = CreateSolidBrush(RGB(218, 221, 228)); FillRect(dc, &line, lb); DeleteObject(lb);
  // เนื้อหาของแต่ละหน้า
  const COLORREF ink = RGB(31, 36, 48), muted = RGB(95, 102, 116);
  const wchar_t* title = L""; std::wstring body;
  switch (g_page) {
    case P_LICENSE:
      title = TR(L"Licence terms", L"เงื่อนไขและข้อตกลงการใช้งาน");
      body = TR(L"Please read the terms below. You must accept them to continue.", L"โปรดอ่านเงื่อนไขด้านล่าง ต้องยอมรับเงื่อนไขก่อนจึงดำเนินการต่อได้");
      break;
    case P_WELCOME:
      if (g_update) {  // หน้าอัปเดต: บอกรุ่นที่มีอยู่ รุ่นใหม่ และโฟลเดอร์ ในกรอบข้อมูลของตัวช่วยเอง
        bool same = g_oldVersion == VERSION;
        title = same ? TR(L"Reinstall W-PDFViewer", L"ติดตั้ง W-PDFViewer ซ้ำ") : TR(L"Update W-PDFViewer", L"อัปเดต W-PDFViewer");
        body = same ? TR(L"This version of W-PDFViewer is already installed. The wizard will install it again and repair the program files.", L"เครื่องนี้มี W-PDFViewer รุ่นนี้อยู่แล้ว ตัวช่วยจะติดตั้งซ้ำเพื่อซ่อมแซมไฟล์โปรแกรม")
                    : TR(L"W-PDFViewer is already installed on this computer. The wizard will update it to the new version.", L"เครื่องนี้มี W-PDFViewer ติดตั้งอยู่แล้ว ตัวช่วยจะอัปเดตเป็นรุ่นใหม่ให้");
        body += TR(L"\nYour settings, saved signatures and recent files are kept.", L"\nค่าที่ตั้งไว้ ลายเซ็นที่บันทึก และรายการไฟล์ล่าสุดจะยังอยู่เหมือนเดิม");
        RECT box{S(216), S(138), S(606), S(216)};
        HBRUSH bb = CreateSolidBrush(RGB(245, 246, 249)), bl = CreateSolidBrush(RGB(218, 221, 228));
        FillRect(dc, &box, bb); FrameRect(dc, &box, bl); DeleteObject(bb); DeleteObject(bl);
        RECT bar{S(216), S(138), S(220), S(216)}; HBRUSH rb = CreateSolidBrush(RGB(226, 24, 28)); FillRect(dc, &bar, rb); DeleteObject(rb);
        std::wstring oldv = g_oldVersion.empty() ? std::wstring(TR(L"(unknown)", L"(ไม่ทราบ)")) : g_oldVersion;
        Txt(dc, TR(L"Installed version", L"รุ่นที่ติดตั้งอยู่"), 232, 146, 130, 20, g_font, muted, DT_LEFT | DT_SINGLELINE);
        Txt(dc, oldv.c_str(), 366, 146, 232, 20, g_bold, ink, DT_LEFT | DT_SINGLELINE);
        Txt(dc, TR(L"New version", L"รุ่นใหม่"), 232, 168, 130, 20, g_font, muted, DT_LEFT | DT_SINGLELINE);
        Txt(dc, VERSION, 366, 168, 232, 20, g_bold, RGB(185, 20, 24), DT_LEFT | DT_SINGLELINE);
        Txt(dc, TR(L"Folder", L"โฟลเดอร์"), 232, 190, 130, 20, g_font, muted, DT_LEFT | DT_SINGLELINE);
        Txt(dc, g_dir.c_str(), 366, 190, 232, 20, g_font, ink, DT_LEFT | DT_SINGLELINE | DT_PATH_ELLIPSIS);
        Txt(dc, TR(L"Language", L"ภาษา"), 216, 228, 380, 20, g_bold, ink);
        break;
      }
      title = TR(L"Welcome to W-PDFViewer Setup", L"ยินดีต้อนรับสู่การติดตั้ง W-PDFViewer");
      body = TR(L"This wizard installs W-PDFViewer on your computer. You can read, edit, sign, combine and convert PDF files, and create PDFs straight from Word, PowerPoint and Excel.\n\nIt installs for your user account only, so no administrator rights are needed.",
                L"ตัวช่วยนี้จะติดตั้ง W-PDFViewer ลงในเครื่องของคุณ ใช้เปิดอ่าน แก้ไข เซ็น รวม และแปลงไฟล์ PDF รวมถึงสร้าง PDF จาก Word, PowerPoint และ Excel ได้โดยตรง\n\nโปรแกรมติดตั้งเฉพาะบัญชีผู้ใช้ของคุณ จึงไม่ต้องใช้สิทธิ์ผู้ดูแลระบบ");
      Txt(dc, TR(L"Language", L"ภาษา"), 216, 228, 380, 20, g_bold, ink);
      break;
    case P_FOLDER:
      title = TR(L"Choose the install folder", L"เลือกโฟลเดอร์ที่จะติดตั้ง");
      body = TR(L"Setup will install W-PDFViewer in the folder below. To use a different folder, type it or choose Browse.", L"ตัวติดตั้งจะวาง W-PDFViewer ไว้ในโฟลเดอร์ด้านล่าง ถ้าต้องการโฟลเดอร์อื่นให้พิมพ์หรือกดเลือก");
      Txt(dc, TR(L"About 8 MB of disk space is required.", L"ต้องใช้พื้นที่ดิสก์ประมาณ 8 MB"), 216, 186, 390, 20, g_font, muted);
      break;
    case P_OPTIONS:
      title = TR(L"Choose options", L"เลือกตัวเลือก");
      body = TR(L"Select what Setup should do in addition to copying the program.", L"เลือกสิ่งที่ต้องการให้ตัวติดตั้งทำเพิ่มเติมจากการวางไฟล์โปรแกรม");
      break;
    case P_INSTALL:
      title = g_update ? TR(L"Updating", L"กำลังอัปเดต") : TR(L"Installing", L"กำลังติดตั้ง");
      body = g_update ? TR(L"Please wait while W-PDFViewer is being updated.", L"กรุณารอสักครู่ กำลังอัปเดต W-PDFViewer") : TR(L"Please wait while W-PDFViewer is being installed.", L"กรุณารอสักครู่ กำลังติดตั้ง W-PDFViewer");
      break;
    case P_FINISH:
      if (g_ok) {
        int minor = 0, major = WinMajor(&minor);
        title = g_update ? TR(L"W-PDFViewer is up to date", L"อัปเดต W-PDFViewer เรียบร้อยแล้ว") : TR(L"W-PDFViewer is installed", L"ติดตั้ง W-PDFViewer เรียบร้อยแล้ว");
        body = TR(L"Setup has finished. You can start W-PDFViewer from the Start menu or the desktop.", L"การติดตั้งเสร็จสมบูรณ์ เปิด W-PDFViewer ได้จากเมนู Start หรือเดสก์ท็อป");
        if (g_default && (major > 6 || minor >= 2))
          body += TR(L"\n\nDefault program: Windows asks you to confirm this yourself. When you choose Finish, the Default apps settings page opens. Pick W-PDFViewer for .pdf there.",
                     L"\n\nโปรแกรมเริ่มต้น: Windows ให้ผู้ใช้ยืนยันเอง เมื่อกดเสร็จสิ้น หน้าตั้งค่าแอปเริ่มต้นจะเปิดขึ้น ให้เลือก W-PDFViewer สำหรับ .pdf ในหน้านั้น");
        if (g_addin) body += TR(L"\n\nOffice: restart Word, PowerPoint and Excel to see the W-PDF tab.", L"\n\nOffice: ปิดแล้วเปิด Word, PowerPoint และ Excel ใหม่เพื่อให้แท็บ W-PDF ปรากฏ");
      } else {
        title = g_update ? TR(L"The update could not finish", L"อัปเดตไม่สำเร็จ") : TR(L"Setup could not finish", L"ติดตั้งไม่สำเร็จ");
        body = g_error;
      }
      break;
  }
  Txt(dc, title, 216, 26, 400, 34, g_title, ink, DT_LEFT | DT_SINGLELINE);
  Txt(dc, body.c_str(), 216, 70, 390, g_page == P_LICENSE ? 24 : g_page == P_WELCOME && g_update ? 62 : 180, g_font, g_page == P_FINISH && !g_ok ? RGB(185, 28, 28) : muted);
}

static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_COMMAND: {
      int id = LOWORD(w);
      if (id == ID_LANG && HIWORD(w) == CBN_SELCHANGE) { g_th = SendMessageW((HWND)l, CB_GETCURSEL, 0, 0) == 1; ShowPage(P_WELCOME); return 0; }
      if (id == ID_BROWSE) {
        BROWSEINFOW bi{}; bi.hwndOwner = h; bi.lpszTitle = TR(L"Choose the install folder", L"เลือกโฟลเดอร์ที่จะติดตั้ง"); bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
        if (LPITEMIDLIST pid = SHBrowseForFolderW(&bi)) {
          wchar_t p[MAX_PATH];
          if (SHGetPathFromIDListW(pid, p)) { std::wstring d = p; if (!d.empty() && d.back() == L'\\') d.pop_back(); SetDlgItemTextW(h, ID_DIR, (d + L"\\W-PDFViewer").c_str()); }
          CoTaskMemFree(pid);
        }
        return 0;
      }
      if ((id == ID_ACCEPT || id == ID_DECLINE) && HIWORD(w) == BN_CLICKED) { g_accept = id == ID_ACCEPT; EnableWindow(g_next, g_accept); return 0; }
      if (id == ID_BACK && g_page > P_WELCOME && g_page < P_INSTALL) { SavePage(); ShowPage(g_update && g_page == P_OPTIONS ? P_LICENSE : g_page - 1); return 0; }
      if (id == ID_NEXT || id == IDOK) {
        SavePage();
        if (g_page == P_FOLDER && g_dir.size() < 4) { MessageBoxW(h, TR(L"Please enter a folder.", L"กรุณาระบุโฟลเดอร์"), APP, MB_OK | MB_ICONWARNING); return 0; }
        if (g_page == P_FINISH) { Finish(); DestroyWindow(h); return 0; }
        if (g_page == P_LICENSE && !g_accept) return 0;
        if (g_page < P_INSTALL) ShowPage(g_update && g_page == P_LICENSE ? P_OPTIONS : g_page + 1);   // การอัปเดตใช้โฟลเดอร์เดิม จึงข้ามหน้าเลือกโฟลเดอร์
        return 0;
      }
      if (id == ID_CANCEL || id == IDCANCEL) { SendMessageW(h, WM_CLOSE, 0, 0); return 0; }
      break;
    }
    case WM_APP: g_ok = Install(); ShowPage(P_FINISH); return 0;
    case WM_CLOSE:
      if (g_page == P_INSTALL) return 0;
      if (g_page == P_FINISH || MessageBoxW(h, TR(L"Cancel the installation?", L"ยกเลิกการติดตั้งใช่หรือไม่?"), APP, MB_YESNO | MB_ICONQUESTION) == IDYES) DestroyWindow(h);
      return 0;
    case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN:
      SetBkMode((HDC)w, TRANSPARENT);
      return (LRESULT)GetStockObject(WHITE_BRUSH);
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); Paint(dc); EndPaint(h, &ps); return 0; }
    case WM_DESTROY: PostQuitMessage(0); return 0;
  }
  return DefWindowProcW(h, m, w, l);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR cmd, int) {
  g_inst = inst;
  SetProcessDPIAware();
  HDC sdc = GetDC(nullptr); g_dpi = GetDeviceCaps(sdc, LOGPIXELSX); ReleaseDC(nullptr, sdc);
  CoInitialize(nullptr);
  INITCOMMONCONTROLSEX icc{sizeof icc, ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES}; InitCommonControlsEx(&icc);
  g_th = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_THAI;
  g_dir = KnownDir(CSIDL_LOCAL_APPDATA) + L"\\Programs\\W-PDFViewer";
  // มีการติดตั้งอยู่แล้ว (มีรายการถอนการติดตั้งและไฟล์โปรแกรมอยู่จริง): ทำงานเป็นตัวช่วยอัปเดต ใช้โฟลเดอร์เดิม
  std::wstring oldDir = RegRead(UNINST_KEY, L"InstallLocation");
  if (!oldDir.empty() && GetFileAttributesW((oldDir + L"\\W-PDFViewer.exe").c_str()) != INVALID_FILE_ATTRIBUTES) { g_update = true; g_dir = oldDir; g_oldVersion = RegRead(UNINST_KEY, L"DisplayVersion"); }
  auto font = [](int pt, int weight, const wchar_t* face) { return CreateFontW(-MulDiv(pt, g_dpi, 72), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face); };
  g_font = font(9, FW_NORMAL, L"Segoe UI"); g_bold = font(9, FW_SEMIBOLD, L"Segoe UI"); g_title = font(15, FW_SEMIBOLD, L"Segoe UI");

  WNDCLASSEXW wc{}; wc.cbSize = sizeof wc; wc.lpfnWndProc = Proc; wc.hInstance = inst; wc.lpszClassName = L"WPdfSetup";
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
  wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1)); wc.hIconSm = wc.hIcon;
  RegisterClassExW(&wc);
  DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
  RECT r{0, 0, S(630), S(420)}; AdjustWindowRect(&r, style, FALSE);
  int ww = r.right - r.left, wh = r.bottom - r.top;
  g_wnd = CreateWindowExW(0, wc.lpszClassName, L"W-PDFViewer Setup", style, (GetSystemMetrics(SM_CXSCREEN) - ww) / 2, (GetSystemMetrics(SM_CYSCREEN) - wh) / 2, ww, wh, nullptr, nullptr, inst, nullptr);
  auto button = [](const wchar_t* t, int x, int id, DWORD st) {
    HWND b = CreateWindowExW(0, L"BUTTON", t, WS_CHILD | WS_VISIBLE | WS_TABSTOP | st, S(x), S(376), S(92), S(30), g_wnd, (HMENU)(INT_PTR)id, g_inst, nullptr);
    SendMessageW(b, WM_SETFONT, (WPARAM)g_font, TRUE);
    return b;
  };
  g_back = button(L"Back", 320, ID_BACK, 0); g_next = button(L"Next", 418, ID_NEXT, BS_DEFPUSHBUTTON); g_cancel = button(L"Cancel", 520, ID_CANCEL, 0);
  ShowPage(P_WELCOME);

  // โหมดทดสอบ: /shot <หน้า> <ไฟล์.bmp> บันทึกภาพหน้าต่างของหน้าที่ระบุแล้วออก (ไม่ติดตั้งอะไร)
  int argc = 0; LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (argc >= 4 && lstrcmpiW(argv[1], L"/shot") == 0) {
    int page = _wtoi(argv[2]);
    if (argc >= 5 && lstrcmpiW(argv[4], L"th") == 0) g_th = true; else g_th = false;
    g_update = argc >= 6 && lstrcmpiW(argv[5], L"update") == 0;
    if (g_update) g_oldVersion = L"1.4";
    if (argc >= 6 && lstrcmpiW(argv[5], L"accept") == 0) g_accept = true;
    if (page == P_FINISH) g_ok = true;
    g_page = page;
    for (HWND c : g_ctl) DestroyWindow(c);
    g_ctl.clear();
    ShowPage(page == P_INSTALL ? P_OPTIONS : page);
    ShowWindow(g_wnd, SW_SHOWNOACTIVATE); UpdateWindow(g_wnd); Pump();
    RECT cr; GetClientRect(g_wnd, &cr);
    HDC dc = GetDC(g_wnd), mem = CreateCompatibleDC(dc);
    BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = cr.right; bi.bmiHeader.biHeight = -cr.bottom; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    void* bits = nullptr; HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = SelectObject(mem, bmp);
    FillRect(mem, &cr, (HBRUSH)GetStockObject(WHITE_BRUSH));
    Paint(mem);
    for (HWND c = GetWindow(g_wnd, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
      if (!IsWindowVisible(c)) continue;
      RECT wr; GetWindowRect(c, &wr); MapWindowPoints(nullptr, g_wnd, (POINT*)&wr, 2);
      POINT org; SetViewportOrgEx(mem, wr.left, wr.top, &org);
      SendMessageW(c, WM_PRINT, (WPARAM)mem, PRF_CLIENT | PRF_NONCLIENT | PRF_ERASEBKGND);
      SetViewportOrgEx(mem, org.x, org.y, nullptr);
    }
    GdiFlush(); SelectObject(mem, old);
    BITMAPFILEHEADER fh{}; fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof(BITMAPINFOHEADER); DWORD sz = cr.right * cr.bottom * 4, wr2 = 0;
    fh.bfSize = fh.bfOffBits + sz;
    HANDLE f = CreateFileW(argv[3], GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    WriteFile(f, &fh, sizeof fh, &wr2, nullptr); WriteFile(f, &bi.bmiHeader, sizeof(BITMAPINFOHEADER), &wr2, nullptr); WriteFile(f, bits, sz, &wr2, nullptr);
    CloseHandle(f);
    return 0;
  }
  LocalFree(argv);
  ShowWindow(g_wnd, SW_SHOW);
  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    if (!IsDialogMessageW(g_wnd, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
  }
  return 0;
}
