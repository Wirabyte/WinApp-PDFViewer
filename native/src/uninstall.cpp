// W-PDFViewer Uninstall - ถอนการติดตั้ง: เอาการลงทะเบียนกับ Windows และ Office ออก ลบทางลัด ลบไฟล์ และลบรายการใน Programs and Features
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <string>

static bool g_th = false;
static const wchar_t* TR(const wchar_t* en, const wchar_t* th) { return g_th ? th : en; }
static std::wstring KnownDir(int csidl) { wchar_t p[MAX_PATH] = L""; SHGetFolderPathW(nullptr, csidl, nullptr, 0, p); return p; }

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
  const wchar_t* APP = L"W-PDFViewer";
  // ใช้ภาษาเดียวกับที่ตั้งไว้ในโปรแกรม: 0 English, 1 ตามระบบ, 2 ไทย
  HKEY k; DWORD lang = 0, sz = sizeof lang;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\W-PDFViewer\\Settings", 0, KEY_READ, &k) == ERROR_SUCCESS) { RegQueryValueExW(k, L"Lang", nullptr, nullptr, (BYTE*)&lang, &sz); RegCloseKey(k); }
  g_th = lang == 2 || (lang == 1 && PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_THAI);

  wchar_t self[MAX_PATH * 2]; GetModuleFileNameW(nullptr, self, MAX_PATH * 2);
  std::wstring dir = self; dir.resize(dir.find_last_of(L"\\/"));
  std::wstring exe = dir + L"\\W-PDFViewer.exe";
  if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) {  // กันการรันผิดที่ จะได้ไม่ลบโฟลเดอร์อื่น
    MessageBoxW(nullptr, TR(L"W-PDFViewer was not found next to this uninstaller.", L"ไม่พบ W-PDFViewer ในโฟลเดอร์เดียวกับตัวถอนการติดตั้ง"), APP, MB_OK | MB_ICONWARNING);
    return 1;
  }
  if (MessageBoxW(nullptr, TR(L"Remove W-PDFViewer from this computer?", L"ถอนการติดตั้ง W-PDFViewer ออกจากเครื่องนี้ใช่หรือไม่?"), APP, MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;

  // 1) ให้ตัวโปรแกรมเอาการลงทะเบียนทั้งหมดออก (โปรแกรมเริ่มต้น, add-in ของ Office, เมนูคลิกขวา, ค่าตั้งค่า)
  std::wstring cmd = L"\"" + exe + L"\" --unreg-all";
  STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{};
  if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { WaitForSingleObject(pi.hProcess, 60000); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }

  // 2) ลบไฟล์โปรแกรม ถ้ามีไฟล์ถูกใช้อยู่ให้หยุดและแจ้งผู้ใช้
  const wchar_t* files[] = {L"W-PDFViewer.exe", L"pdfium.dll", L"WPDFOffice64.dll", L"WPDFOffice32.dll"};
  for (auto f : files) {
    std::wstring p = dir + L"\\" + f;
    if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES && !DeleteFileW(p.c_str())) {
      MessageBoxW(nullptr, (std::wstring(TR(L"This file is in use:\n", L"ไฟล์นี้กำลังถูกใช้งาน:\n")) + p +
                            TR(L"\n\nClose W-PDFViewer, Word, PowerPoint and Excel, then uninstall again.", L"\n\nกรุณาปิด W-PDFViewer, Word, PowerPoint และ Excel แล้วถอนการติดตั้งอีกครั้ง")).c_str(), APP, MB_OK | MB_ICONWARNING);
      return 1;
    }
  }
  // 3) ทางลัดและรายการถอนการติดตั้ง
  DeleteFileW((KnownDir(CSIDL_DESKTOPDIRECTORY) + L"\\W-PDFViewer.lnk").c_str());
  DeleteFileW((KnownDir(CSIDL_PROGRAMS) + L"\\W-PDFViewer.lnk").c_str());
  RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\W-PDFViewer");

  MessageBoxW(nullptr, TR(L"W-PDFViewer has been removed.", L"ถอนการติดตั้ง W-PDFViewer เรียบร้อยแล้ว"), APP, MB_OK | MB_ICONINFORMATION);
  // 4) ลบตัวเองและโฟลเดอร์ (ถ้าว่าง) หลังโปรแกรมนี้ปิด
  std::wstring del = L"cmd.exe /c ping -n 3 127.0.0.1 >nul & del /q \"" + std::wstring(self) + L"\" & rmdir \"" + dir + L"\"";
  STARTUPINFOW s2{}; s2.cb = sizeof s2; s2.dwFlags = STARTF_USESHOWWINDOW; s2.wShowWindow = SW_HIDE; PROCESS_INFORMATION p2{};
  wchar_t sys[MAX_PATH]; GetSystemDirectoryW(sys, MAX_PATH);
  if (CreateProcessW(nullptr, &del[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, sys, &s2, &p2)) { CloseHandle(p2.hThread); CloseHandle(p2.hProcess); }
  return 0;
}
