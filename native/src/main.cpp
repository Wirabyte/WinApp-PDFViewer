// W-PDFViewer (native) - C++ / Win32 / PDFium. รองรับ Windows 7 ขึ้นไป
#include "ui.h"
#include "pdf.h"
#include "sig.h"
#include "pdfpost.h"
#include "fpdf_annot.h"
#include "fpdf_doc.h"
#include "fpdf_transformpage.h"
#include "fpdf_ppo.h"
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <functional>
#include <set>
#include <array>
#include <usp10.h>
#include <winhttp.h>

using namespace ui;
#define MessageBoxW ui::MessageBoxThemed   // กล่องข้อความทุกจุดใช้แบบที่โปรแกรมวาดเอง (สีตามธีม)

// ---------- commands ----------
enum Cmd {
  C_NONE = 0, C_OPEN = 1000, C_SAVE, C_SAVEAS, C_PRINT, C_NEWWIN, C_EXIT, C_CREATE_MENU,
  C_PREV, C_NEXT, C_ZOOMIN, C_ZOOMOUT, C_ZOOM_MENU, C_FITW, C_FITP, C_Z50, C_Z75, C_Z100, C_Z125, C_Z150, C_Z200, C_Z300, C_Z400,
  C_FIND, C_FIND_NEXT, C_FIND_PREV, C_COPY, C_UNDO, C_SELECTALL,
  C_THUMBS, C_TAB_TOOLS, C_TAB_SIGN, C_TAB_COMMENT,
  C_T_SELECT, C_T_TEXT, C_T_INK, C_T_HIGHLIGHT, C_T_IMAGE, C_T_SIGN, C_DONE,
  C_COLOR0, C_COLOR1, C_COLOR2, C_COLOR3, C_COLOR4, C_COLOR5, C_THIN, C_THICK,
  C_ROTATE, C_ROTATE_ALL, C_DELETE, C_EXTRACT, C_INSERT, C_MOVEUP, C_MOVEDOWN,
  C_MERGE, C_SPLIT, C_IMG2PDF, C_OFFICE2PDF, C_PDF2JPG, C_PDF2TXT, C_PDF2WORD, C_PAGENUM, C_WATERMARK, C_UNLOCK,
  C_DEFAULT_APP, C_PRINTER, C_CTXMENU, C_ABOUT,
  C_MENU, C_VIEW_MENU, C_PANE_CLOSE, C_TAB_CONVERT, C_V_SINGLE, C_V_TWO, C_V_BOOK, C_V_SCROLL,
  C_LANG_EN, C_LANG_SYS, C_LANG_TH, C_THEME_SYS, C_THEME_LIGHT, C_THEME_DARK, C_THEME_TOGGLE, C_OFFICE_ADDIN, C_SIGINFO, C_FONT,
  C_T_EDIT, C_T_NOTE, C_TAB_NOTES, C_BOLD, C_ITALIC, C_ALIGN0, C_ALIGN1, C_ALIGN2, C_ALIGN3, C_ORGANIZE, C_ROTATE_L, C_BOOKMARKS, C_FULLSCREEN, C_PROPS, C_CTX_NOTE, C_CTX_TEXT, C_HL_SEL, C_DEL_SEL, C_T_HAND, C_STAMP, C_CROP, C_HEADFOOT, C_PREFS, C_T_REDACT, C_REDACT_APPLY, C_COMPARE, C_COMPRESS, C_PROTECT, C_BM_ADD, C_BM_RENAME, C_BM_DELETE, C_T_LINK, C_REDACT_CLEAR, C_LINK_DEL, C_UPDATE,   // จัดข้อความ: ซ้าย กลาง ขวา เต็มแนว
};
enum { C_TABSEL = 3000, C_TABCLOSE = 4000, C_CLOSETAB = 5000, C_NEXTTAB, C_NOTEGO = 6000, C_RECENT = 7000, C_STAMPSEL = 7100 };   // 7000+i = เปิดไฟล์ล่าสุดลำดับ i, 7100+i = ตราประทับ (บวก 100 = พร้อมชื่อและวันที่)   // 6000+i = ไปที่ comment ลำดับ i ในรายการ   // 3000+i = สลับไปแท็บ i, 4000+i = ปิดแท็บ i
enum Style { ST_NOTE, ST_TB, ST_ROW, ST_TAB, ST_DOCTAB, ST_SWATCH, ST_PRIMARY, ST_LABEL, ST_HEADER, ST_TITLE, ST_SEP };
enum Tool { T_SELECT, T_TEXT, T_INK, T_HIGHLIGHT, T_EDIT, T_NOTE, T_HAND, T_REDACT, T_LINK };   // T_EDIT = แก้ไขวัตถุเดิมในหน้า, T_NOTE = โน้ตแปะ (comment)
enum Zoom { ZM_WIDTH, ZM_PAGE, ZM_CUSTOM };
enum Drag { D_NONE, D_SBV, D_SBH, D_SBS, D_SBP, D_SELECT, D_INK, D_MOVE, D_RESIZE, D_ZOOM, D_BOXMOVE, D_ORGDRAG, D_ORGSB, D_PAN, D_FORM, D_RECT };

struct Btn {
  RECT rc; int cmd; std::string icon; std::wstring text; Style style; COLORREF color; bool disabled, active; int zone;
};
/** วัตถุบนหน้าที่ผู้ใช้กำลังจัดการ: ทั้งที่เพิ่มเอง และวัตถุเดิมของ PDF ที่ถูกเลือกด้วยเครื่องมือแก้ไข (existing) */
struct Added {
  int page; FPDF_PAGEOBJECT obj; int group;
  bool existing = false;              // วัตถุเดิมของเอกสาร: การเลิกทำจะไม่ลบมันทิ้ง
  bool isText = false;                // ข้อความที่พิมพ์ด้วยโปรแกรมนี้: ดับเบิลคลิกเพื่อแก้ได้
  bool fixed = false;                 // แผ่นปิดทับเนื้อหาเดิม: เลือกหรือย้ายไม่ได้
  std::wstring text; LOGFONTW font{}; double size = 0, wrap = 0; COLORREF color = 0;
  int align = 0; double ox = 0, oy = 0;   // การจัดแนว และระยะจากจุดกำเนิดของข้อความถึงขอบซ้ายบนของตัวอักษร
  double pitch = 0;                   // ระยะระหว่างบรรทัดที่กำหนดเอง (0 = ตามฟอนต์)
};
struct ObjBox { FPDF_PAGEOBJECT obj; int type; float l, b, r, t; std::vector<FPDF_PAGEOBJECT> parts; };   // กรอบของข้อความหนึ่งบรรทัด (หลายท่อน) หรือรูปเดิมในหน้า
struct NoteBox { int index, subtype, page; float l, b, r, t; std::wstring text, author, date; };   // comment ของ PDF (annotation) พร้อมผู้เขียนและวันที่
struct TextEdit {
  bool on = false; int page = 0; double x = 0, y = 0, wrap = 0;
  int replace = -1;                   // กลุ่มของข้อความที่พิมพ์ด้วยโปรแกรมนี้ซึ่งจะถูกแทนที่ (-1 = ไม่มี)
  bool note = false; COLORREF color = 0;
  bool cover = false; ObjBox box{};   // กำลังแก้ข้อความเดิมของ PDF: ตอนยืนยันจะปิดทับกล่องนี้แล้ววางข้อความใหม่
  double pitch = 0;                   // ระยะระหว่างบรรทัดของย่อหน้าเดิม (0 = ตามฟอนต์)
};
/** รายการเลิกทำ. type 0 = เพิ่มกลุ่มวัตถุ (เลิกทำ = ลบ), 1 = ย้ายหรือย่อขยาย (m = เมทริกซ์ย้อนกลับ), 2 = ลบ (objs = ของที่ลบ เก็บไว้ใส่คืน)
    รายการที่ seq เท่ากันคือการกระทำเดียวของผู้ใช้ และถูกเลิกทำพร้อมกัน */
/** สำเนาทั้งเอกสารก่อนการจัดการหน้า (เรียง หมุน ลบ แทรก) สำหรับ Ctrl+Z */
struct DocSnap { Bytes bytes; int curPage = 0; std::set<int> sel; std::string pw; };
struct RedactMark { int page; double l, b, r, t; };   // ส่วนที่ทำเครื่องหมายไว้ว่าจะปกปิด (พิกัดของหน้า PDF)
struct BmItem { int level = 0, parent = -1, page = -1; std::wstring title; bool hasY = false; double y = 0; bool kids = false, open = false; };   // หัวข้อใน bookmark ของ PDF
struct UndoOp { int type = 0, seq = 0, group = 0, page = 0; double m[6] = {1, 0, 0, 1, 0, 0}; std::vector<Added> objs; std::vector<FPDF_PAGEOBJECT> unhide; };
struct Match { int page; std::vector<RECT> dummy; std::vector<FS_RECTF> rects; };
struct PageBmp { int page, w, h; HBITMAP bmp; DWORD tick; };

static const COLORREF PALETTE[6] = { RGB(26, 26, 26), RGB(29, 78, 216), RGB(220, 38, 38), RGB(22, 163, 74), RGB(234, 179, 8), RGB(219, 39, 119) };
static const wchar_t* APP = L"W-PDFViewer";
static const wchar_t* PROGID = L"WPDFViewer.Document";

/** เวลาแก้ไขและขนาดของไฟล์บนดิสก์ ใช้ตรวจว่าโปรแกรมอื่นเขียนทับไฟล์ที่เปิดอยู่หรือไม่ */
struct DiskStamp {
  ULONGLONG time = 0, size = 0; bool ok = false;
  bool operator==(const DiskStamp& o) const { return ok == o.ok && time == o.time && size == o.size; }
};
static DiskStamp StampOf(const std::wstring& path) {
  DiskStamp s; WIN32_FILE_ATTRIBUTE_DATA d;
  if (path.empty() || !GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &d)) return s;
  s.ok = true;
  s.time = ((ULONGLONG)d.ftLastWriteTime.dwHighDateTime << 32) | d.ftLastWriteTime.dwLowDateTime;
  s.size = ((ULONGLONG)d.nFileSizeHigh << 32) | d.nFileSizeLow;
  return s;
}

struct App {
  static inline HWND hwnd = nullptr, hPage = nullptr, hFind = nullptr;
  PdfDoc pdf;
  std::wstring path, title;
  bool untitled = false, dirty = false, removeSecurity = false;
  DiskStamp disk, diskSeen;           // ไฟล์บนดิสก์ตอนที่โหลดหรือบันทึกล่าสุด / ที่เห็นในการตรวจรอบก่อน

  static inline RECT rcTop{}, rcOpt{}, rcSide{}, rcPane{}, rcPaneBody{}, rcView{}, rcRail{}, rcFloat{}, rcFind{}, rcPageBox{}, rcZoom{}, rcZTrack{}, rcFontBox{}, rcStatus{};
  static inline bool showSide = false, showPane = true;
  static inline int paneTab = 0, paneScroll = 0, paneH = 0;
  static inline int langSet = 0, themeSet = 0;      // ภาษา: 0 English, 1 ตามระบบ, 2 ไทย / ธีม: 0 ตามระบบ, 1 สว่าง, 2 มืด
  static inline int cols = 1;                       // 1 = หน้าเดียว, 2 = สองหน้าคู่กัน
  static inline bool cover = false, continuous = true;
  std::vector<int> left; std::vector<char> vis;
  std::vector<double> wpt, hpt; bool sizesDirty = true;   // ขนาดหน้า (point) ที่จำไว้
  static inline int shownPage = -1;
  std::vector<SigInfo> sigs;          // ลายเซ็นดิจิทัลในเอกสาร
  bool locked = false;                // เอกสารที่ถูกเซ็นแล้ว: เปิดแบบอ่านอย่างเดียว
  bool formFocus = false; int formPage = -1;   // กำลังกรอกช่องฟอร์มของ PDF อยู่บนหน้านี้
  std::vector<RedactMark> redacts;    // เครื่องหมายปกปิดข้อมูลที่ยังไม่ได้ใช้จริง
  std::string password, protectPw;    // รหัสผ่านที่ใช้เปิดเอกสารนี้ / รหัสผ่านที่จะใส่ให้ไฟล์เมื่อบันทึก
  static inline int bmSel = -1, rectPage = -1;   // bookmark ที่คลิกขวา / หน้าที่กำลังลากกรอบ (ปกปิดข้อมูล, ลิงก์)
  static inline bool tipOn = false;                // กำลังแสดง tooltip ของปุ่มที่เมาส์ชี้อยู่
  static inline std::vector<Btn> btns;
  static inline int hot = -1, down = -1;

  int zoomMode = ZM_WIDTH;
  double scale = 1.0;                 // พิกเซลต่อ point
  int scrollX = 0, scrollY = 0, docW = 0, docH = 0, curPage = 0;
  std::vector<int> top, pw, ph;
  static inline ScrollBar sbV, sbH, sbS, sbP;
  int sideScroll = 0, sideH = 0;
  std::vector<int> thTop, thH;
  std::vector<PageBmp> cache;
  std::map<int, HBITMAP> thumbs;

  static inline Tool tool = T_SELECT;
  static inline int panX = 0, panY = 0;           // ตำแหน่งเลื่อนตอนเริ่มลากด้วยเครื่องมือมือ
  static inline int welcomeCy = 0;                // จุดกึ่งกลางแนวตั้งของหน้าต้อนรับ (เลื่อนขึ้นเมื่อมีรายการไฟล์ล่าสุด)
  static inline bool fullscreen = false;          // โหมดเต็มจอ
  static inline POINT ctxPt{}; static inline int ctxPage = -1;   // ตำแหน่งที่คลิกขวาล่าสุดบนหน้า (สำหรับคำสั่ง เพิ่มตรงนี้)
  static inline bool pageEditing = false;         // ผู้ใช้กำลังพิมพ์เลขหน้าในช่อง
  static inline int textAlign = 0;               // การจัดข้อความ: 0 ซ้าย, 1 กลาง, 2 ขวา, 3 เต็มแนว
  static inline int liftSeq = 0;                  // เลขการกระทำของการยกวัตถุเดิมขึ้นมาในการลากครั้งนี้ (ให้การย้ายเป็นการกระทำเดียวกัน)
  static inline LOGFONTW textFont = [] { LOGFONTW f{}; f.lfWeight = FW_NORMAL; f.lfCharSet = DEFAULT_CHARSET; lstrcpyW(f.lfFaceName, L"Tahoma"); return f; }();   // ฟอนต์ของเครื่องมือเพิ่มข้อความ
  static inline int colorIdx = 0;
  static inline double thick = 2.0, fontSize = 14;
  std::vector<Added> added;
  std::map<int, std::vector<ObjBox>> objCache;    // กรอบวัตถุเดิมต่อหน้า (สร้างเมื่อใช้เครื่องมือแก้ไข)
  std::map<int, std::vector<NoteBox>> noteCache;  // โน้ตแปะต่อหน้า
  std::vector<NoteBox> noteList;                  // รายการ comment ที่แสดงในแท็บ Comment
  bool bmAuto = false;                // รายการในแผง Bookmarks สร้างจากหน้าสารบัญ (ไฟล์ไม่มี bookmark ฝังมา)
  std::vector<BmItem> bms; bool bmLoaded = false;   // bookmarks ของเอกสาร (โหลดเมื่อเปิดแผงครั้งแรก)
  static inline int sideMode = 0;                 // แผงด้านขวา: 0 = ภาพย่อหน้า, 1 = bookmarks
  std::vector<std::pair<int, int>> navBack;       // ตำแหน่งก่อนคลิกลิงก์ (หน้า, ตำแหน่งเลื่อน) สำหรับ Alt+ลูกศรซ้าย
  std::vector<DocSnap> docUndo;                   // เลิกทำระดับเอกสาร (การจัดการหน้า)
  std::vector<UndoOp> undo; int undoSeq = 0, holdSeq = 0;   // holdSeq != 0 = กำลังรวมหลายรายการเป็นการกระทำเดียว
  std::set<FPDF_PAGEOBJECT> hidden;               // วัตถุเดิมของ PDF ที่ถูกปิดทับแล้ว (ไม่ตีกรอบและเลือกไม่ได้อีก)
  bool organize = false;                          // มุมมอง Organize Pages (กริดจัดการหน้า)
  std::set<int> orgSel; int orgAnchor = -1, orgScroll = 0, orgDrop = -1, orgPending = -1; bool orgDragging = false;
  std::map<int, HBITMAP> orgThumbs; int orgThumbW = 0;
  static inline int orgW = 0;                     // ความกว้างของภาพหน้าในกริด (พิกเซล)
  bool hasBox = false; ObjBox selBox{}; int selBoxPage = 0;   // วัตถุเดิมของ PDF ที่เลือกอยู่ (ยังไม่ถูกแตะต้อง)
  static inline std::wstring noteTip;             // ข้อความ comment ใต้เมาส์
  static inline POINT noteTipAt{};
  static inline TextEdit te;                      // กล่องพิมพ์ข้อความบนหน้าเอกสาร
  static inline HWND hText = nullptr, hFontBox = nullptr;
  static inline HFONT teFont = nullptr;
  int nextGroup = 1;
  int selIdx = -1;                    // index ใน added ของ object ที่เลือก
  static inline Drag drag = D_NONE;
  static inline POINT dragStart{}, dragNow{};
  static inline RECT dragRect{};
  std::vector<POINT> ink;
  int inkPage = -1;
  int selPage = -1, selA = -1, selB = -1;   // text selection (char index)
  std::vector<Match> matches;
  int matchCur = -1;
  std::wstring lastQuery;
  static inline std::wstring toast;
  static inline std::vector<std::vector<PointF>> signature;
};
// แต่ละแท็บคือ App หนึ่งตัว (สถานะของเอกสาร). ส่วน UI ที่ใช้ร่วมกันทุกแท็บเป็นสมาชิกแบบ static
// A คือแท็บที่กำลังแสดงอยู่ โค้ดทั้งไฟล์จึงเขียน A.xxx ได้เหมือนเดิม
static std::vector<App*> g_tabs{new App};
static App* g_tab = g_tabs[0];
#define A (*g_tab)

static int g_zoomMode = ZM_WIDTH, g_zoomPct = 100;   // ระดับซูมล่าสุดที่ผู้ใช้เลือก (จำข้ามการเปิดโปรแกรม)
// ค่าจากหน้าตั้งค่า (Preferences)
static int g_zoomOpen = 0;       // เปิดเอกสารด้วย: 0 ระดับซูมที่ใช้ล่าสุด, 1 พอดีความกว้าง, 2 พอดีทั้งหน้า, 3 ขนาดจริง 100%
static int g_defTool = 0;        // เครื่องมือเริ่มต้น: 0 เลือกข้อความ, 1 มือ
static int g_formHL = 1;         // ระบายสีช่องฟอร์มที่กรอกได้
static std::wstring g_author;    // ชื่อผู้เขียน comment และตราประทับ (ว่าง = ชื่อผู้ใช้ Windows)
static int g_remWin = 1, g_startPane = 1, g_recentMax = 10, g_askLinks = 1, g_lcdText = 1, g_authorPc = 1, g_formColor = 0;
static int g_autoUpdate = 1;     // ตรวจหารุ่นใหม่เองวันละครั้งตอนเปิดโปรแกรม
static int g_fsBg = 0, g_fsClick = 1, g_fsPageNo = 1;                 // โหมดเต็มจอ: สีพื้น (0 ดำ, 1 เทาเข้ม, 2 ขาว) คลิกเพื่อไปหน้าถัดไป แสดงเลขหน้า
static int g_prScale = 0, g_prAnnots = 1, g_prGray = 0, g_prLast = 1;  // ค่าเริ่มต้นของหน้าต่างพิมพ์
static std::wstring g_lastPrinter;                                    // เครื่องพิมพ์ที่ใช้ครั้งล่าสุด
static void PutSettingStr(const wchar_t* name, const std::wstring& v);
static void ApplyFormLook(PdfDoc& d);
static std::wstring AuthorName() {
  if (!g_author.empty()) return g_author;
  wchar_t user[128] = L""; DWORD ul = 128; GetUserNameW(user, &ul);
  return user;
}
static std::wstring g_testPw, g_testCompare;   // โหมดทดสอบ: --password และ --compare
static std::wstring g_pickTest;                // โหมดทดสอบ: --pick คำค้น เปิดรายการฟอนต์ในหน้าตั้งค่าแล้วพิมพ์คำนี้
static bool ValidPdf(const Bytes& b, const char* pw, int pages);
static void RememberZoom();
static void Layout();
static std::vector<int> BmRows();
static void BookmarksFromToc();
static int EncoderClsid(const wchar_t* mime, CLSID* clsid);
static void PaintOrganize(HDC dc);
static bool IsStyleCmd(int cmd);
static std::vector<NoteBox> AllNotes();
static const wchar_t* NoteKind(int subtype);
static std::vector<ObjBox>& PageObjects(int page);
static std::vector<NoteBox>& PageNotes(int page);
static void EndTextEdit(bool commit);
static void PlaceTextEdit();
static void StyleTextEdit();
static void UpdatePages(bool keepPos = true);
static void Command(int cmd, int arg = -1);
static void Redraw() { InvalidateRect(A.hwnd, nullptr, FALSE); }

// ---------- small helpers ----------
static std::string Utf8(const std::wstring& w) {
  int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s(n, 0);
  if (n) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
  return s;
}
static std::wstring BaseName(const std::wstring& p) { size_t i = p.find_last_of(L"\\/"); return i == std::wstring::npos ? p : p.substr(i + 1); }
static std::wstring Stem(const std::wstring& p) { std::wstring b = BaseName(p); size_t i = b.rfind(L'.'); return i == std::wstring::npos ? b : b.substr(0, i); }
static std::wstring Ext(const std::wstring& p) {
  std::wstring b = BaseName(p); size_t i = b.rfind(L'.');
  std::wstring e = i == std::wstring::npos ? L"" : b.substr(i + 1);
  CharLowerBuffW(&e[0], (DWORD)e.size());
  return e;
}
static bool IsImageExt(const std::wstring& e) { return e == L"png" || e == L"jpg" || e == L"jpeg" || e == L"bmp" || e == L"gif" || e == L"tif" || e == L"tiff"; }
static bool IsOfficeExt(const std::wstring& e) {
  static const wchar_t* k[] = { L"doc", L"docx", L"rtf", L"odt", L"xls", L"xlsx", L"xlsm", L"csv", L"ppt", L"pptx", L"pps", L"ppsx" };
  for (auto x : k) if (e == x) return true;
  return false;
}
static std::wstring ExePath() { wchar_t b[MAX_PATH * 2]; GetModuleFileNameW(nullptr, b, MAX_PATH * 2); return b; }
static std::wstring TempFile(const wchar_t* ext) {
  wchar_t dir[MAX_PATH]; GetTempPathW(MAX_PATH, dir);
  wchar_t name[MAX_PATH]; swprintf(name, MAX_PATH, L"%sW-PDFViewer-%lu-%lu%s", dir, GetCurrentProcessId(), GetTickCount(), ext);
  return name;
}
static void Toast(const std::wstring& s) { A.toast = s; SetTimer(A.hwnd, 1, 3500, nullptr); Redraw(); }
static bool g_quiet = false;  // โหมดทดสอบ: ไม่แสดงกล่องโต้ตอบ
// ---------- ไฟล์ที่เปิดล่าสุด (เก็บใน registry ของผู้ใช้ สูงสุด 10 รายการ) ----------
static std::vector<std::wstring> g_recent;
static void SaveRecent() {
  if (g_quiet) return;
  std::wstring j;
  for (auto& p : g_recent) j += p + L"|";
  HKEY k;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\W-PDFViewer\\Settings", 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) == ERROR_SUCCESS) {
    RegSetValueExW(k, L"Recent", 0, REG_SZ, (const BYTE*)j.c_str(), (DWORD)((j.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
  }
}
static void LoadRecent() {
  g_recent.clear();
  HKEY k; std::vector<wchar_t> buf(16384, 0); DWORD sz = (DWORD)(buf.size() - 1) * sizeof(wchar_t);
  if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\W-PDFViewer\\Settings", 0, KEY_READ, &k) != ERROR_SUCCESS) return;
  if (RegQueryValueExW(k, L"Recent", nullptr, nullptr, (BYTE*)buf.data(), &sz) != ERROR_SUCCESS) buf[0] = 0;
  RegCloseKey(k);
  std::wstring s = buf.data(); size_t pos = 0;
  while (pos < s.size() && g_recent.size() < 10) {
    size_t e = s.find(L'|', pos); if (e == std::wstring::npos) e = s.size();
    std::wstring p = s.substr(pos, e - pos);
    if (!p.empty() && GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) g_recent.push_back(p);   // ข้ามไฟล์ที่ถูกลบหรือย้ายไปแล้ว
    pos = e + 1;
  }
}
static void AddRecent(const std::wstring& path) {
  if (path.empty() || g_quiet) return;
  for (size_t i = 0; i < g_recent.size();) { if (lstrcmpiW(g_recent[i].c_str(), path.c_str()) == 0) g_recent.erase(g_recent.begin() + i); else i++; }
  g_recent.insert(g_recent.begin(), path);
  if ((int)g_recent.size() > g_recentMax) g_recent.resize(g_recentMax);
  SaveRecent();
}static void Error(const std::wstring& s) { if (g_quiet) { A.toast = L"ERROR: " + s; return; } MessageBoxW(A.hwnd, s.c_str(), APP, MB_OK | MB_ICONWARNING); }
/** แจ้งผลของคำสั่งที่ไม่มีอะไรเปลี่ยนบนจอให้เห็น (เช่น การลงทะเบียนกับ Windows) ด้วยกล่องข้อความ */
static void Notify(const std::wstring& s) { if (g_quiet || !A.hwnd) { A.toast = s; return; } MessageBoxW(A.hwnd, s.c_str(), APP, MB_OK | MB_ICONINFORMATION); }
static bool Ask(const std::wstring& s) { return g_quiet || MessageBoxW(A.hwnd, s.c_str(), APP, MB_YESNO | MB_ICONQUESTION) == IDYES; }

struct WaitCursor { HCURSOR old; WaitCursor() { old = SetCursor(LoadCursor(nullptr, IDC_WAIT)); } ~WaitCursor() { SetCursor(old); } };

static std::vector<std::wstring> OpenDialog(const wchar_t* title, const wchar_t* filter, bool multi, HWND owner = nullptr) {
  std::vector<std::wstring> out;
  std::vector<wchar_t> buf(32768, 0);
  OPENFILENAMEW ofn{}; ofn.lStructSize = sizeof ofn; ofn.hwndOwner = owner ? owner : A.hwnd; ofn.lpstrFilter = filter; ofn.lpstrTitle = title;
  ofn.lpstrFile = buf.data(); ofn.nMaxFile = (DWORD)buf.size();
  ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | (multi ? OFN_ALLOWMULTISELECT : 0);
  if (!GetOpenFileNameW(&ofn)) return out;
  std::wstring first = buf.data();
  const wchar_t* p = buf.data() + first.size() + 1;
  if (!*p) { out.push_back(first); return out; }
  for (; *p; p += wcslen(p) + 1) out.push_back(first + L"\\" + p);
  return out;
}
static std::wstring SaveDialog(const std::wstring& name, const wchar_t* filter, const wchar_t* defExt) {
  wchar_t buf[MAX_PATH * 2]; wcsncpy(buf, name.c_str(), MAX_PATH * 2 - 1); buf[MAX_PATH * 2 - 1] = 0;
  OPENFILENAMEW ofn{}; ofn.lStructSize = sizeof ofn; ofn.hwndOwner = A.hwnd; ofn.lpstrFilter = filter; ofn.lpstrDefExt = defExt;
  ofn.lpstrFile = buf; ofn.nMaxFile = MAX_PATH * 2; ofn.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY;
  return GetSaveFileNameW(&ofn) ? buf : L"";
}
static std::wstring PickFolder(const wchar_t* title) {
  BROWSEINFOW bi{}; bi.hwndOwner = A.hwnd; bi.lpszTitle = title; bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
  LPITEMIDLIST id = SHBrowseForFolderW(&bi);
  if (!id) return L"";
  wchar_t p[MAX_PATH]; bool ok = SHGetPathFromIDListW(id, p); CoTaskMemFree(id);
  return ok ? p : L"";
}
// ตัวกรองไฟล์มี \0 คั่นอยู่ข้างใน จึงเลือกภาษาทั้งก้อนแทนการแปลผ่าน T()
#define F_PDF (g_en ? L"PDF files (*.pdf)\0*.pdf\0" : L"ไฟล์ PDF (*.pdf)\0*.pdf\0")
#define F_IMG (g_en ? L"Images\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff\0" : L"รูปภาพ\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff\0")
#define F_OFFICE (g_en ? L"Office files\0*.doc;*.docx;*.rtf;*.odt;*.xls;*.xlsx;*.xlsm;*.csv;*.ppt;*.pptx;*.pps;*.ppsx\0" : L"ไฟล์ Office\0*.doc;*.docx;*.rtf;*.odt;*.xls;*.xlsx;*.xlsm;*.csv;*.ppt;*.pptx;*.pps;*.ppsx\0")
#define F_ANY (g_en ? L"Supported files (PDF, images, Office)\0*.pdf;*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff;*.doc;*.docx;*.rtf;*.xls;*.xlsx;*.ppt;*.pptx\0All files\0*.*\0" : L"ไฟล์ที่รองรับ (PDF, รูปภาพ, Office)\0*.pdf;*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff;*.doc;*.docx;*.rtf;*.xls;*.xlsx;*.ppt;*.pptx\0ทุกไฟล์\0*.*\0")
#define F_TXT (g_en ? L"Text files (*.txt)\0*.txt\0" : L"ไฟล์ข้อความ (*.txt)\0*.txt\0")
#define F_DOCX (g_en ? L"Word documents (*.docx)\0*.docx\0" : L"เอกสาร Word (*.docx)\0*.docx\0")

static bool RunWait(std::wstring cmd, bool hidden = true) {
  STARTUPINFOW si{}; si.cb = sizeof si; si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = hidden ? SW_HIDE : SW_SHOW;
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, hidden ? CREATE_NO_WINDOW : 0, nullptr, nullptr, &si, &pi)) return false;
  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
  return code == 0;
}
static void Spawn(const std::wstring& args) {
  std::wstring cmd = L"\"" + ExePath() + L"\" " + args;
  STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{};
  if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
}

// ---------- Office automation (PowerShell 2.0 compatible) ----------
static const char* PS_OFFICE = R"PS(
param([string]$Mode, [string]$In, [string]$Out)
$ErrorActionPreference = 'Stop'
try {
  $ext = [IO.Path]::GetExtension($In).ToLower()
  if ($Mode -eq 'pdf2word') {
    $app = New-Object -ComObject Word.Application; $app.Visible = $false; $app.DisplayAlerts = 0
    try { $doc = $app.Documents.Open($In, $false, $true, $false); $doc.SaveAs([ref]$Out, [ref]16); $doc.Close($false) } finally { $app.Quit() }
  } elseif ('.doc','.docx','.rtf','.odt' -contains $ext) {
    $app = New-Object -ComObject Word.Application; $app.Visible = $false; $app.DisplayAlerts = 0
    try { $doc = $app.Documents.Open($In, $false, $true, $false); $doc.ExportAsFixedFormat($Out, 17); $doc.Close($false) } finally { $app.Quit() }
  } elseif ('.xls','.xlsx','.xlsm','.csv' -contains $ext) {
    $app = New-Object -ComObject Excel.Application; $app.Visible = $false; $app.DisplayAlerts = $false
    try { $wb = $app.Workbooks.Open($In, 0, $true); $wb.ExportAsFixedFormat(0, $Out); $wb.Close($false) } finally { $app.Quit() }
  } elseif ('.ppt','.pptx','.pps','.ppsx' -contains $ext) {
    $was = [bool](Get-Process -Name POWERPNT -ErrorAction SilentlyContinue)
    $app = New-Object -ComObject PowerPoint.Application
    try { $p = $app.Presentations.Open($In, -1, 0, 0); $p.SaveAs($Out, 32); $p.Close() } finally { if (-not $was) { $app.Quit() } }
  } else { throw "unsupported" }
  exit 0
} catch { exit 1 }
)PS";

static const char* PS_PRINTER = R"PS(
param([string]$Action)
$ErrorActionPreference = 'Stop'
$name = 'W-PDFViewer'; $dir = Join-Path $env:ProgramData 'W-PDFViewer\spool'; $port = Join-Path $dir 'printout.pdf'
try {
  if ($Action -eq 'install') {
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    & icacls.exe $dir /grant '*S-1-5-32-545:(OI)(CI)M' | Out-Null
    if (-not (Get-PrinterPort -Name $port -ErrorAction SilentlyContinue)) { Add-PrinterPort -Name $port }
    if (-not (Get-Printer -Name $name -ErrorAction SilentlyContinue)) { Add-Printer -Name $name -DriverName 'Microsoft Print To PDF' -PortName $port }
  } else {
    if (Get-Printer -Name $name -ErrorAction SilentlyContinue) { Remove-Printer -Name $name }
    if (Get-PrinterPort -Name $port -ErrorAction SilentlyContinue) { Remove-PrinterPort -Name $port }
    Remove-Item -LiteralPath $dir -Recurse -Force -ErrorAction SilentlyContinue
  }
  exit 0
} catch { exit 1 }
)PS";

static std::wstring WriteScript(const char* text) {
  std::wstring p = TempFile(L".ps1");
  Bytes b(text, text + strlen(text));
  WriteFileBytes(p, b);
  return p;
}
static bool OfficeRun(const wchar_t* mode, const std::wstring& in, const std::wstring& out) {
  std::wstring ps = WriteScript(PS_OFFICE);
  bool ok = RunWait(L"powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"" + ps + L"\" " + mode + L" \"" + in + L"\" \"" + out + L"\"");
  DeleteFileW(ps.c_str());
  return ok && GetFileAttributesW(out.c_str()) != INVALID_FILE_ATTRIBUTES;
}

// ---------- geometry ----------
static RECT PageRect(int i) {
  if (!A.vis[i]) return RECT{-32000, -32000, -32000, -32000};  // หน้าที่ไม่ได้แสดง (โหมดไม่เลื่อน)
  int vw = A.rcView.right - A.rcView.left;
  int x = A.rcView.left + (max(vw, A.docW) - A.docW) / 2 + A.left[i] - A.scrollX;
  int y = A.rcView.top + A.top[i] - A.scrollY;
  return RECT{x, y, x + A.pw[i], y + A.ph[i]};
}
static int PageAt(POINT pt) {
  for (int i = 0; i < (int)A.top.size(); i++) { RECT r = PageRect(i); if (PtInRect(&r, pt)) return i; }
  return -1;
}
static void DevToPage(int i, POINT pt, double& x, double& y) {
  RECT r = PageRect(i);
  FPDF_DeviceToPage(A.pdf.Page(i), r.left, r.top, A.pw[i], A.ph[i], 0, pt.x, pt.y, &x, &y);
}
static POINT PageToDev(int i, double x, double y) {
  RECT r = PageRect(i); int dx = 0, dy = 0;
  FPDF_PageToDevice(A.pdf.Page(i), r.left, r.top, A.pw[i], A.ph[i], 0, x, y, &dx, &dy);
  return POINT{dx, dy};
}
static RECT DevRect(int i, double l, double b, double r, double t) {
  POINT p1 = PageToDev(i, l, b), p2 = PageToDev(i, r, t);
  return RECT{min(p1.x, p2.x), min(p1.y, p2.y), max(p1.x, p2.x), max(p1.y, p2.y)};
}
/** ชิ้นเนื้อหาที่ถูกยกขึ้นมาแบบเวกเตอร์ (VectorCopy): กรอบของชิ้นในพิกัดของตัวมันเอง
 *  PDFium รายงานกรอบของวัตถุแบบ form เป็นกรอบของเนื้อหาทั้งหน้าที่อยู่ข้างใน จึงต้องคำนวณเองจากกรอบตัดนี้ */
static std::map<FPDF_PAGEOBJECT, FS_RECTF> g_liftBox;
static bool ObjBounds(FPDF_PAGEOBJECT o, float* l, float* b, float* r, float* t) {
  auto it = g_liftBox.find(o);
  if (it == g_liftBox.end()) return FPDFPageObj_GetBounds(o, l, b, r, t);
  FS_MATRIX m{1, 0, 0, 1, 0, 0};
  FPDFPageObj_GetMatrix(o, &m);
  const FS_RECTF& s = it->second;
  const float xs[4] = {s.left, s.right, s.left, s.right}, ys[4] = {s.bottom, s.bottom, s.top, s.top};
  for (int i = 0; i < 4; i++) {
    float x = m.a * xs[i] + m.c * ys[i] + m.e, y = m.b * xs[i] + m.d * ys[i] + m.f;
    if (!i) { *l = *r = x; *b = *t = y; } else { *l = min(*l, x); *r = max(*r, x); *b = min(*b, y); *t = max(*t, y); }
  }
  return true;
}
static RECT ObjRect(const Added& a) {
  float l = 0, b = 0, r = 0, t = 0;
  ObjBounds(a.obj, &l, &b, &r, &t);
  return DevRect(a.page, l, b, r, t);
}

/** กรอบของสิ่งที่เลือกอยู่: รวมทุกชิ้นในกลุ่มเดียวกันบนหน้าเดียวกัน (ข้อความหนึ่งบรรทัดอาจประกอบด้วยหลายท่อน) */
static RECT SelRect() {
  const Added& s = A.added[A.selIdx];
  RECT u = ObjRect(s);
  for (auto& a : A.added) if (a.group == s.group && a.page == s.page) { RECT r = ObjRect(a); UnionRect(&u, &u, &r); }
  return u;
}

// ---------- render cache ----------
static void ClearCache(int page = -1) {
  if (page < 0) { for (auto& t : A.orgThumbs) DeleteObject(t.second); A.orgThumbs.clear(); }
  else { auto it = A.orgThumbs.find(page); if (it != A.orgThumbs.end()) { DeleteObject(it->second); A.orgThumbs.erase(it); } }
  for (size_t i = 0; i < A.cache.size();) {
    if (page < 0 || A.cache[i].page == page) { DeleteObject(A.cache[i].bmp); A.cache.erase(A.cache.begin() + i); } else i++;
  }
  if (page < 0) { for (auto& t : A.thumbs) DeleteObject(t.second); A.thumbs.clear(); }
  else { auto it = A.thumbs.find(page); if (it != A.thumbs.end()) { DeleteObject(it->second); A.thumbs.erase(it); } }
}
static HBITMAP RenderPage(int page, int w, int h) {
  BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
  bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (!bmp) return nullptr;
  FPDF_PAGE p = A.pdf.Page(page);
  FPDF_BITMAP fb = FPDFBitmap_CreateEx(w, h, FPDFBitmap_BGRx, bits, w * 4);
  FPDFBitmap_FillRect(fb, 0, 0, w, h, 0xFFFFFFFF);
  if (p) {
    FPDF_RenderPageBitmap(fb, p, 0, 0, w, h, 0, FPDF_ANNOT | (g_lcdText ? FPDF_LCD_TEXT : 0));
    if (A.pdf.form) FPDF_FFLDraw(A.pdf.form, fb, p, 0, 0, w, h, 0, FPDF_ANNOT);
  }
  FPDFBitmap_Destroy(fb);
  return bmp;
}
static HBITMAP PageBitmap(int page, int w, int h) {
  for (auto& c : A.cache) if (c.page == page && c.w == w && c.h == h) { c.tick = GetTickCount(); return c.bmp; }
  ClearCache(page);
  HBITMAP b = RenderPage(page, w, h);
  if (!b) return nullptr;
  A.cache.push_back({page, w, h, b, GetTickCount()});
  long long px = 0;
  for (auto& c : A.cache) px += (long long)c.w * c.h;
  while (px > 60000000LL && A.cache.size() > 2) {
    size_t old = 0;
    for (size_t i = 1; i < A.cache.size(); i++) if (A.cache[i].tick < A.cache[old].tick) old = i;
    if (A.cache[old].page == page) break;
    px -= (long long)A.cache[old].w * A.cache[old].h;
    DeleteObject(A.cache[old].bmp);
    A.cache.erase(A.cache.begin() + old);
  }
  return b;
}

// ---------- กรอกฟอร์ม PDF ----------
static void SetDirty(bool d);
static void FormBlur() { if (A.formFocus && A.pdf.form) FORM_ForceToKillFocus(A.pdf.form); A.formFocus = false; }
static FPDF_PAGE FormPage() { return A.formFocus ? A.pdf.Page(A.formPage) : nullptr; }
/** ชนิดของช่องฟอร์มใต้เมาส์ (-1 = ไม่มี) */
static int FormFieldAt(int page, POINT pt) {
  if (page < 0 || !A.pdf.form || A.locked || (A.tool != T_SELECT && A.tool != T_HAND)) return -1;
  double x, y; DevToPage(page, pt, x, y);
  return FPDFPage_HasFormFieldAtPoint(A.pdf.form, A.pdf.Page(page), x, y);
}
/** คลิกบนหน้า: ถ้าโดนช่องฟอร์มให้ PDFium รับไป (พิมพ์ ติ๊ก เลือกรายการ) */
static bool FormDown(int page, POINT pt) {
  if (FormFieldAt(page, pt) < 0) { FormBlur(); return false; }
  double x, y; DevToPage(page, pt, x, y);
  FPDF_PAGE p = A.pdf.Page(page);
  A.formFocus = true; A.formPage = page; A.drag = D_FORM;
  FORM_OnMouseMove(A.pdf.form, p, 0, x, y);
  FORM_OnLButtonDown(A.pdf.form, p, 0, x, y);
  return true;
}
static void FormMouse(POINT pt, bool up) {
  FPDF_PAGE p = FormPage(); if (!p) return;
  double x, y; DevToPage(A.formPage, pt, x, y);
  if (up) FORM_OnLButtonUp(A.pdf.form, p, 0, x, y); else FORM_OnMouseMove(A.pdf.form, p, 0, x, y);
}
/** แป้นพิมพ์ขณะกรอกฟอร์ม. คืน true เมื่อฟอร์มรับแป้นนี้ไปแล้ว */
static bool FormKey(WPARAM k) {
  FPDF_PAGE p = FormPage(); if (!p) return false;
  bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
  if (k == VK_ESCAPE) { FormBlur(); return true; }
  if (ctrl) {
    if (k == 'A') { FORM_SelectAllText(A.pdf.form, p); return true; }
    if (k == 'Z') { FORM_Undo(A.pdf.form, p); return true; }
    if (k == 'V') {  // วางข้อความจากคลิปบอร์ดลงช่องที่กำลังกรอก
      if (OpenClipboard(A.hwnd)) {
        if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) { if (const wchar_t* s = (const wchar_t*)GlobalLock(h)) { FORM_ReplaceSelection(A.pdf.form, p, (FPDF_WIDESTRING)s); GlobalUnlock(h); } }
        CloseClipboard();
      }
      return true;
    }
    return false;   // ปุ่มลัดอื่น เช่น Ctrl+S ทำงานตามปกติ
  }
  if (k >= VK_F1 && k <= VK_F24) return false;
  FORM_OnKeyDown(A.pdf.form, p, (int)k, shift ? 1 : 0);
  return true;
}
static void FormChar(WPARAM ch) { if (FPDF_PAGE p = FormPage()) FORM_OnChar(A.pdf.form, p, (int)ch, 0); }

// ---------- document state ----------
static void SetDirty(bool d) {
  A.dirty = d;
  std::wstring t = A.pdf.IsOpen() ? (std::wstring(d ? L"*" : L"") + A.title + L" - " + APP) : APP;
  SetWindowTextW(A.hwnd, t.c_str());
  Layout();   // แท็บเอกสารแสดงชื่อและเครื่องหมาย * ด้วย
  Redraw();
}
static void ResetEditState() {
  for (auto& op : A.undo) for (auto& a : op.objs) FPDFPageObj_Destroy(a.obj);   // ของที่ถูกลบและไม่ได้ใส่คืน
  A.undo.clear(); A.hidden.clear(); A.hasBox = false;
  A.bms.clear(); A.bmLoaded = false;
  A.added.clear(); A.objCache.clear(); A.noteCache.clear(); A.selIdx = -1; A.selPage = A.selA = A.selB = -1; A.matches.clear(); A.matchCur = -1; A.lastQuery.clear();
  A.ink.clear(); A.drag = D_NONE; A.redacts.clear();
}
/** เรียกหลังโครงสร้างเอกสารเปลี่ยน (จำนวนหน้า/ขนาด/หมุน) */
static void DocChanged(bool keepPos) {
  A.pdf.ClosePages();
  A.sizesDirty = true;
  ClearCache();
  ResetEditState();
  Layout();
  UpdatePages(keepPos);
  Layout();
  Redraw();
}
static void SetDoc(const std::wstring& path, const std::wstring& title, bool untitled, bool dirty) {
  A.path = path; A.title = title; A.untitled = untitled; A.removeSecurity = false; A.password.clear(); A.protectPw.clear();
  A.scrollX = A.scrollY = 0; A.curPage = 0;
  A.organize = false; A.orgSel.clear(); A.orgScroll = 0; A.docUndo.clear(); A.navBack.clear();
  A.zoomMode = g_zoomMode;                                   // เอกสารใหม่เปิดด้วยระดับซูมที่ใช้ล่าสุด
  if (A.zoomMode == ZM_CUSTOM) A.scale = g_zoomPct / 100.0 * g_dpi / 72.0;
  if (g_zoomOpen == 1) A.zoomMode = ZM_WIDTH; else if (g_zoomOpen == 2) A.zoomMode = ZM_PAGE; else if (g_zoomOpen == 3) { A.zoomMode = ZM_CUSTOM; A.scale = g_dpi / 72.0; }
  A.tool = g_defTool == 1 ? T_HAND : T_SELECT;
  ApplyFormLook(A.pdf);
  FreeSignatures(A.sigs);
  A.sigs = ReadSignatures(A.pdf.doc, A.pdf.src);
  A.locked = !A.sigs.empty();   // ไฟล์ที่ถูกเซ็นแบบดิจิทัลห้ามแก้ไข เพราะการแก้จะทำให้ลายเซ็นใช้ไม่ได้
  if (A.locked) A.tool = T_SELECT;
  DocChanged(false);
  SetDirty(dirty);
}
static bool LoadFile(const std::wstring& path, bool untitled, const std::wstring& title = L"") {
  WaitCursor wc;
  Bytes b;
  DiskStamp stamp = StampOf(path);   // อ่านก่อนโหลด: ถ้าไฟล์ถูกเขียนระหว่างที่กำลังอ่าน รอบตรวจถัดไปจะเห็นว่าเปลี่ยน
  if (!ReadFileBytes(path, b)) { Error(T(L"เปิดไฟล์ไม่ได้:\n") + path); return false; }
  std::string pw = Utf8(g_testPw);
  while (!A.pdf.Load(std::move(b), pw.empty() ? nullptr : pw.c_str())) {
    if (FPDF_GetLastError() != FPDF_ERR_PASSWORD) { Error(T(L"ไฟล์นี้ไม่ใช่ PDF ที่ถูกต้อง หรือไฟล์เสียหาย:\n") + path); return false; }
    if (g_quiet) { A.toast = L"PASSWORD REQUIRED"; return false; }
    std::wstring in;
    if (!InputBox(A.hwnd, T(L"ไฟล์นี้มีรหัสผ่าน"), T(L"กรอกรหัสผ่านเพื่อเปิดเอกสาร"), in, false, true)) return false;
    pw = Utf8(in);
  }
  if (!untitled) AddRecent(path);
  SetDoc(untitled ? L"" : path, title.empty() ? BaseName(path) : title, untitled, untitled);
  if (FPDF_GetSecurityHandlerRevision(A.pdf.doc) >= 0) A.password = pw;   // จำไว้สำหรับ Ctrl+Z และการเขียนไฟล์ใหม่
  A.disk = A.diskSeen = untitled ? DiskStamp() : stamp;
  return true;
}
static bool SaveTo(const std::wstring& path) {
  WaitCursor wc;
  FormBlur();   // ค่าที่กำลังพิมพ์ค้างในช่องฟอร์มต้องถูกเก็บลงเอกสารก่อน
  MemWriter w;
  // เอกสารที่ถูกเซ็น: คัดลอกไฟล์ต้นฉบับทุกไบต์ เพราะการเขียนไฟล์ใหม่ผ่าน PDFium จะทำให้ลายเซ็นใช้ไม่ได้
  bool ok, protect = !A.protectPw.empty() && !A.locked;
  if (A.locked && !A.pdf.src.empty()) ok = WriteFileBytes(path, A.pdf.src);
  else {
    ok = FPDF_SaveAsCopy(A.pdf.doc, &w, A.removeSecurity || protect ? FPDF_REMOVE_SECURITY : 0);
    if (ok && protect) {  // ใส่รหัสผ่าน: เข้ารหัสไฟล์ที่ PDFium เขียนแล้วตรวจว่าเปิดด้วยรหัสนั้นได้จริงก่อนบันทึก
      post::RawPdf raw; Bytes enc;
      ok = raw.Load(w.data) && raw.Write(enc, &A.protectPw) && ValidPdf(enc, A.protectPw.c_str(), A.pdf.Count());
      if (!ok) { Error(T(L"ใส่รหัสผ่านให้ไฟล์นี้ไม่สำเร็จ จึงยังไม่ได้บันทึก")); return false; }
      w.data.swap(enc);
    }
    ok = ok && WriteFileBytes(path, w.data);
  }
  if (!ok) {
    Error(T(L"บันทึกไฟล์ไม่สำเร็จ:\n") + path);
    return false;
  }
  A.path = path; A.title = BaseName(path); A.untitled = false;
  A.disk = A.diskSeen = StampOf(path);
  AddRecent(path);
  SetDirty(false);
  Toast(T(L"บันทึกแล้ว: ") + A.title);
  return true;
}
static bool SaveAs() {
  if (!A.pdf.IsOpen()) return false;
  std::wstring p = SaveDialog(A.untitled || A.path.empty() ? Stem(A.title) + L".pdf" : A.path, F_PDF, L"pdf");
  return !p.empty() && SaveTo(p);
}
static bool Save() {
  if (!A.pdf.IsOpen()) return false;
  return (A.untitled || A.path.empty()) ? SaveAs() : SaveTo(A.path);
}
static bool ConfirmClose() {
  if (!A.dirty || g_quiet) return true;
  std::wstring q = A.title + L"\n\n" + T(L"ต้องการบันทึกการเปลี่ยนแปลงก่อนปิดหรือไม่?");
  int r = MessageBoxW(A.hwnd, q.c_str(), APP, MB_YESNOCANCEL | MB_ICONQUESTION);
  return r == IDNO || (r == IDYES && Save());
}

// ---------- tabs: เปิดหลายเอกสารในหน้าต่างเดียว ----------
static int TabIndex() {
  for (int i = 0; i < (int)g_tabs.size(); i++) if (g_tabs[i] == g_tab) return i;
  return 0;
}
static void SwitchTab(int i) {
  if (i < 0 || i >= (int)g_tabs.size()) return;
  EndTextEdit(true);   // วางข้อความที่พิมพ์ค้างไว้ก่อนออกจากแท็บ
  FormBlur();
  if (g_tabs[i] != g_tab) ClearCache();   // คืนหน่วยความจำภาพหน้าของแท็บที่กำลังออกจาก (จะวาดใหม่เมื่อกลับมา)
  g_tab = g_tabs[i];
  A.tool = T_SELECT; A.drag = D_NONE; A.selIdx = -1; A.shownPage = -1; A.hot = A.down = -1; A.tipOn = false;
  Layout(); UpdatePages(true); Layout();
  SetDirty(A.dirty);   // อัปเดตชื่อหน้าต่างและวาดใหม่
}
/** เตรียมแท็บสำหรับเอกสารใหม่: ถ้าแท็บปัจจุบันว่างก็ใช้เลย ไม่งั้นเพิ่มแท็บ. คืนแท็บเดิมไว้เผื่อต้องย้อนกลับ */
static App* BeginNewTab() {
  App* prev = g_tab;
  if (A.pdf.IsOpen()) { ClearCache(); g_tabs.push_back(new App); g_tab = g_tabs.back(); }
  return prev;
}
/** เปิดไฟล์ PDF ในแท็บ (ถ้าไฟล์เดียวกันเปิดอยู่แล้วจะสลับไปแท็บนั้น) */
static bool OpenPath(const std::wstring& path, bool untitled = false, const std::wstring& title = L"") {
  if (!untitled) {
    for (int i = 0; i < (int)g_tabs.size(); i++)
      if (g_tabs[i]->pdf.IsOpen() && lstrcmpiW(g_tabs[i]->path.c_str(), path.c_str()) == 0) { SwitchTab(i); return true; }
  }
  App* prev = BeginNewTab();
  if (LoadFile(path, untitled, title)) { A.tool = T_SELECT; Layout(); Redraw(); return true; }
  if (g_tab != prev) { delete g_tab; g_tabs.pop_back(); g_tab = prev; }
  Layout(); UpdatePages(true); Layout(); Redraw();
  return false;
}
/** ปิดแท็บ (ถามบันทึกก่อนถ้ามีการแก้ไข). คืน false เมื่อผู้ใช้ยกเลิก */
static bool CloseTab(int i) {
  if (i < 0 || i >= (int)g_tabs.size()) return false;
  SwitchTab(i);
  if (!ConfirmClose()) return false;
  ClearCache(); FreeSignatures(A.sigs); ResetEditState();
  App* dead = g_tab;
  g_tabs.erase(g_tabs.begin() + i);
  if (g_tabs.empty()) g_tabs.push_back(new App);
  g_tab = g_tabs[min(i, (int)g_tabs.size() - 1)];
  delete dead;
  SwitchTab(TabIndex());
  return true;
}
/** เปิดเอกสารที่สร้างใหม่ (รวมไฟล์, แปลงไฟล์) ในแท็บใหม่ */
static void OpenNewDoc(FPDF_DOCUMENT d, const std::wstring& title) {
  BeginNewTab();
  A.pdf.Adopt(d);
  SetDoc(L"", title, true, true);
}
/** ตรวจว่าโปรแกรมอื่นเขียนทับไฟล์ของแท็บนี้หรือไม่ แล้วโหลดใหม่ให้เอง โดยคงหน้าและระดับซูมเดิมไว้ (เรียกจากตัวจับเวลา)
    ถ้าเอกสารมีการแก้ไขที่ยังไม่ได้บันทึก จะไม่โหลดทับ แค่แจ้งให้ทราบ */
static void PollDisk() {
  if (!A.pdf.IsOpen() || A.untitled || A.path.empty()) return;
  DiskStamp s = StampOf(A.path);
  if (!s.ok || s == A.disk) { A.diskSeen = s; return; }   // ไฟล์ถูกลบหรือย้าย: แสดงเอกสารเดิมต่อไป
  if (!(s == A.diskSeen)) { A.diskSeen = s; return; }      // เพิ่งเปลี่ยน: รออีกรอบให้โปรแกรมที่เขียนอยู่เขียนจนเสร็จ
  // ไม่โหลดใหม่กลางการลาก การพิมพ์ เมนู หรือขณะมีกล่องโต้ตอบเปิดอยู่ (รอรอบถัดไป)
  GUITHREADINFO gi{}; gi.cbSize = sizeof gi; GetGUIThreadInfo(GetCurrentThreadId(), &gi);
  if (!IsWindowEnabled(A.hwnd) || GetCapture() || A.drag != D_NONE || A.te.on || A.formFocus || (gi.flags & (GUI_INMENUMODE | GUI_POPUPMENUMODE | GUI_INMOVESIZE))) return;
  if (A.dirty) { A.disk = s; Toast(T(L"ไฟล์นี้ถูกแก้ไขจากโปรแกรมอื่น แต่ยังไม่โหลดใหม่เพราะมีการแก้ไขที่ยังไม่ได้บันทึก")); return; }
  Bytes b;
  if (!ReadFileBytes(A.path, b)) return;   // อีกโปรแกรมยังเปิดไฟล์ค้างอยู่: ลองใหม่รอบถัดไป
  A.disk = s;
  // ไฟล์ที่ยังเขียนไม่ครบหรือเปิดไม่ได้: แสดงเอกสารเดิมต่อไป เมื่อไฟล์เปลี่ยนอีกครั้งจะลองใหม่เอง
  if (!A.pdf.Load(std::move(b), A.password.empty() ? nullptr : A.password.c_str())) return;
  if (FPDF_GetSecurityHandlerRevision(A.pdf.doc) < 0) A.password.clear();
  ApplyFormLook(A.pdf);
  FreeSignatures(A.sigs);
  A.sigs = ReadSignatures(A.pdf.doc, A.pdf.src);
  A.locked = !A.sigs.empty();
  if (A.locked) A.tool = T_SELECT;
  A.docUndo.clear(); A.navBack.clear(); A.orgSel.clear(); A.orgAnchor = -1;
  DocChanged(true);
  SetDirty(false);
  Toast(T(L"ไฟล์ถูกแก้ไขจากโปรแกรมอื่น โหลดใหม่แล้ว"));
}

// ---------- layout ----------
static int RowOf(int i) { return A.cols == 1 ? i : A.cover ? (i + 1) / 2 : i / 2; }
static int RowFirst(int row) { return A.cols == 1 ? row : A.cover ? (row == 0 ? 0 : 2 * row - 1) : 2 * row; }

static void UpdatePages(bool keepPos) {
  int n = A.pdf.Count();
  int anchor = A.curPage; double frac = 0;
  if (keepPos && anchor < (int)A.top.size() && A.ph[anchor] > 0) frac = (double)(A.scrollY - A.top[anchor]) / A.ph[anchor];
  int vw = A.rcView.right - A.rcView.left, vh = A.rcView.bottom - A.rcView.top, gap = A.fullscreen ? 0 : S(12), margin = A.fullscreen ? 0 : S(16), spine = S(4);   // เต็มจอ: หน้าเอกสารชิดขอบจอ ไม่มีระยะขอบ
  // ขนาดหน้าถามจาก PDFium ครั้งเดียวต่อเอกสาร (เอกสารหลายพันหน้าจะได้ไม่หน่วงทุกครั้งที่ซูมหรือย่อขยายหน้าต่าง)
  std::vector<double>& wpt = A.wpt; std::vector<double>& hpt = A.hpt;
  if (A.sizesDirty || (int)wpt.size() != n) {
    wpt.assign(n, 0); hpt.assign(n, 0);
    for (int i = 0; i < n; i++) A.pdf.PageSize(i, wpt[i], hpt[i]);
    A.sizesDirty = false;
  }
  double maxW = 1;
  for (int i = 0; i < n; i++) maxW = max(maxW, wpt[i]);
  int cur = n ? min(max(A.curPage, 0), n - 1) : 0, curRow = RowOf(cur);
  A.curPage = cur;
  if (n) {
    double avail = vw - (A.fullscreen ? 0 : 2 * S(60)), colW = A.cols == 2 ? (avail - spine) / 2 : avail;
    if (A.zoomMode == ZM_WIDTH) A.scale = colW / maxW;
    else if (A.zoomMode == ZM_PAGE) {
      double rw = 1, rh = 1;
      for (int i = 0; i < n; i++) if (RowOf(i) == curRow) { rw = max(rw, wpt[i]); rh = max(rh, hpt[i]); }
      A.scale = min(colW / rw, (double)(vh - (A.fullscreen ? 0 : 2 * gap)) / rh);
    }
    A.scale = min(max(A.scale, 0.1), 12.0);
  }
  A.top.assign(n, 0); A.left.assign(n, 0); A.pw.assign(n, 0); A.ph.assign(n, 0); A.vis.assign(n, 1);
  int half = 1;
  for (int i = 0; i < n; i++) {
    A.pw[i] = max(1, (int)(wpt[i] * A.scale + 0.5)); A.ph[i] = max(1, (int)(hpt[i] * A.scale + 0.5));
    if (!A.continuous) A.vis[i] = RowOf(i) == curRow;
    if (A.vis[i]) half = max(half, A.pw[i]);
  }
  A.docW = (A.cols == 2 ? 2 * half + spine : half) + 2 * margin;
  int y = gap;
  for (int i = 0; i < n;) {
    int row = RowOf(i), j = i, rh = 0;
    while (j < n && RowOf(j) == row) { rh = max(rh, A.ph[j]); j++; }
    if (A.vis[i]) {
      int ry = A.continuous ? y : max(gap, (vh - rh) / 2);
      for (int k = i; k < j; k++) {
        A.top[k] = ry + (rh - A.ph[k]) / 2;
        if (A.cols == 1) A.left[k] = margin + (half - A.pw[k]) / 2;
        else {
          bool right = A.cover ? (k % 2 == 0) : (k % 2 == 1);   // โหมดหนังสือ: หน้าปกอยู่ฝั่งขวา
          A.left[k] = right ? margin + half + spine : margin + half - A.pw[k];
        }
      }
      y = ry + rh + gap;
    }
    i = j;
  }
  A.docH = y;
  if (keepPos && anchor < n && A.continuous) A.scrollY = A.top[anchor] + (int)(frac * A.ph[anchor]);
  A.scrollY = min(max(0, A.docH - vh), max(0, A.scrollY));
  A.scrollX = min(max(0, A.docW - vw), max(0, A.scrollX));
  // thumbnails
  int tw = S(120), ty = S(10);
  A.thTop.assign(n, 0); A.thH.assign(n, 0);
  for (int i = 0; i < n; i++) { A.thH[i] = max(8, (int)(tw * hpt[i] / wpt[i])); A.thTop[i] = ty; ty += A.thH[i] + S(26); }
  A.sideH = ty;
  StyleTextEdit();   // ขนาดตัวอักษรในกล่องพิมพ์ตามระดับซูม
}
static void SyncScroll() {
  int vw = A.rcView.right - A.rcView.left, vh = A.rcView.bottom - A.rcView.top, sb = S(12);
  A.scrollY = min(max(0, A.docH - vh), max(0, A.scrollY));
  A.scrollX = min(max(0, A.docW - vw), max(0, A.scrollX));
  A.sbV.vert = true; A.sbV.rc = RECT{A.rcView.right - sb, A.rcView.top, A.rcView.right, A.rcView.bottom - sb};
  A.sbV.total = A.docH; A.sbV.page = vh; A.sbV.pos = A.scrollY;
  A.sbH.vert = false; A.sbH.rc = RECT{A.rcView.left, A.rcView.bottom - sb, A.rcView.right - sb, A.rcView.bottom};
  A.sbH.total = A.docW; A.sbH.page = vw; A.sbH.pos = A.scrollX;
  int sh = A.rcSide.bottom - A.rcSide.top;
  A.sideScroll = min(max(0, A.sideH - sh), max(0, A.sideScroll));
  A.sbS.vert = true; A.sbS.rc = RECT{A.rcSide.right - sb, A.rcSide.top, A.rcSide.right, A.rcSide.bottom};
  A.sbS.total = A.sideH; A.sbS.page = sh; A.sbS.pos = A.sideScroll;
  int phh = A.rcPaneBody.bottom - A.rcPaneBody.top;
  A.paneScroll = min(max(0, A.paneH - phh), max(0, A.paneScroll));
  A.sbP.vert = true; A.sbP.rc = RECT{A.rcPaneBody.right - sb, A.rcPaneBody.top, A.rcPaneBody.right, A.rcPaneBody.bottom};
  A.sbP.total = A.paneH; A.sbP.page = phh; A.sbP.pos = A.paneScroll;
  if (A.continuous) {  // หน้าปัจจุบัน = หน้าที่กินพื้นที่ช่วงบนของจอ
    int probe = A.scrollY + vh / 3, cur = 0;
    for (int i = 1; i < (int)A.top.size(); i++) if (A.top[i] <= probe && A.top[i] > A.top[cur]) cur = i;
    A.curPage = cur;
  }
  PlaceTextEdit();   // กล่องพิมพ์ตามตำแหน่งบนหน้าเมื่อเลื่อน
  int show = A.pdf.IsOpen() ? A.curPage + 1 : 0;
  if (show != A.shownPage && GetFocus() != A.hPage) {
    A.shownPage = show;
    SetWindowTextW(A.hPage, show ? std::to_wstring(show).c_str() : L"");
  }
}
static void ScrollTo(int x, int y) { A.scrollX = x; A.scrollY = y; SyncScroll(); Redraw(); }
static void GoPage(int i) {
  if (!A.pdf.IsOpen()) return;
  i = min(max(i, 0), A.pdf.Count() - 1);
  A.curPage = i;
  if (A.continuous) ScrollTo(A.scrollX, A.top[i] - S(8));
  else { A.scrollY = 0; UpdatePages(false); Layout(); Redraw(); }
  int sh = A.rcSide.bottom - A.rcSide.top;
  if (A.sideMode == 0 && (A.thTop[i] < A.sideScroll || A.thTop[i] + A.thH[i] > A.sideScroll + sh)) { A.sideScroll = A.thTop[i] - S(10); SyncScroll(); }
}
/** ไปแถวถัดไป/ก่อนหน้า (1 หน้า หรือ 1 คู่หน้า) */
static bool StepRow(int d) {
  if (!A.pdf.IsOpen()) return false;
  int row = RowOf(A.curPage) + d;
  if (row < 0 || RowFirst(row) >= A.pdf.Count()) return false;
  GoPage(RowFirst(row));
  return true;
}
static void Relayout() { Layout(); UpdatePages(true); Layout(); Redraw(); }
static void SetZoom(int mode, double scale = 0) {
  A.zoomMode = mode;
  if (mode == ZM_CUSTOM) A.scale = scale;
  UpdatePages(true);
  Layout();
  Redraw();
  RememberZoom();
}
static double PctScale(double pct) { return pct / 100.0 * g_dpi / 72.0; }
static int ZoomPct() { return (int)(A.scale * 72.0 / g_dpi * 100 + 0.5); }
/** จำระดับซูมที่ผู้ใช้เลือกล่าสุด: ใช้กับเอกสารที่เปิดถัดไป และบันทึกลงค่าตั้งค่าตอนปิดโปรแกรม */
static void RememberZoom() { g_zoomMode = A.zoomMode; g_zoomPct = max(10, min(800, ZoomPct())); }
// แถบซูม: ครึ่งซ้าย 10% ถึง 100%, ครึ่งขวา 100% ถึง 500% (100% อยู่กึ่งกลางเหมือน Word)
static double SliderPct(double t) { t = min(1.0, max(0.0, t)); return t < 0.5 ? 10 + t / 0.5 * 90 : 100 + (t - 0.5) / 0.5 * 400; }
static double SliderPos(double pct) { pct = min(500.0, max(10.0, pct)); return pct < 100 ? (pct - 10) / 90 * 0.5 : 0.5 + (pct - 100) / 400 * 0.5; }
static void ZoomFromSlider(POINT pt) {
  double t = (double)(pt.x - A.rcZTrack.left) / max(1L, A.rcZTrack.right - A.rcZTrack.left);
  if (A.organize) { A.orgW = S(90) + (int)(min(1.0, max(0.0, t)) * S(290)); Layout(); Redraw(); return; }   // มุมมองกริด: แถบซูมปรับขนาดภาพหน้า
  double pct = SliderPct(t);
  if (fabs(pct - 100) < 6) pct = 100;   // ดูดเข้าหา 100% เมื่อเลื่อนใกล้กึ่งกลาง
  A.zoomMode = ZM_CUSTOM; A.scale = pct / 100.0 * g_dpi / 72.0;
  UpdatePages(true); Layout(); Redraw();
  RememberZoom();
}

static int g_zone = 0;  // 0 = แถบและปุ่มทั่วไป, 1 = รายการในแผงเครื่องมือ (ถูก clip และเลื่อนได้)
/** คำสั่งที่เปลี่ยนเนื้อหาเอกสาร (ถูกปิดเมื่อเอกสารมีลายเซ็นดิจิทัล) */
static bool IsEditCmd(int cmd) {
  static const int k[] = { C_CROP, C_HEADFOOT, C_T_REDACT, C_REDACT_APPLY, C_COMPRESS, C_PROTECT, C_BM_ADD, C_BM_RENAME, C_BM_DELETE, C_T_LINK, C_STAMP, C_CTX_NOTE, C_CTX_TEXT, C_HL_SEL, C_DEL_SEL, C_ROTATE_L, C_T_EDIT, C_T_NOTE, C_T_TEXT, C_T_INK, C_T_HIGHLIGHT, C_T_IMAGE, C_T_SIGN, C_UNDO, C_ROTATE, C_ROTATE_ALL, C_DELETE, C_INSERT,
                           C_MOVEUP, C_MOVEDOWN, C_PAGENUM, C_WATERMARK, C_UNLOCK, C_SAVE };
  for (int c : k) if (c == cmd) return true;
  return false;
}
/** สรุปสถานะลายเซ็นทั้งเอกสารเป็นข้อความบรรทัดเดียว */
static const wchar_t* SigStatus() {
  bool bad = false, allGood = true;
  for (auto& s : A.sigs) { if (s.checked && !s.intact) bad = true; if (!(s.checked && s.intact)) allGood = false; }
  bool tail = !A.sigs.empty() && A.sigs.back().coversAll;
  if (bad) return T(L"ลายเซ็นดิจิทัลไม่ถูกต้อง หรือเอกสารถูกแก้ไขหลังเซ็น");
  if (allGood && tail) return T(L"เซ็นแบบดิจิทัลแล้ว และเอกสารไม่ถูกแก้ไขหลังเซ็น เปิดแบบอ่านอย่างเดียว");
  if (allGood) return T(L"เซ็นแบบดิจิทัลแล้ว แต่มีข้อมูลถูกเพิ่มต่อท้ายหลังเซ็น เปิดแบบอ่านอย่างเดียว");
  return T(L"เอกสารนี้มีลายเซ็นดิจิทัล เปิดแบบอ่านอย่างเดียว");
}
static void AddBtn(RECT rc, int cmd, const char* icon, const wchar_t* text, Style st, COLORREF color = 0, bool disabled = false, bool active = false) {
  if (A.locked && IsEditCmd(cmd)) disabled = true;
  A.btns.push_back(Btn{rc, cmd, icon ? icon : "", text ? text : L"", st, color, disabled, active, g_zone});
}
static RECT BtnRect(int cmd) {
  for (auto& b : A.btns) if (b.cmd == cmd) return b.rc;
  return RECT{0, 0, 0, 0};
}
struct TabDef { int cmd; const wchar_t* name; };
static TabDef PaneTab(int i) {
  switch (i) {
    case 1: return {C_TAB_COMMENT, T(L"แก้ไข")};
    case 2: return {C_TAB_CONVERT, T(L"แปลงไฟล์")};
    case 3: return {C_TAB_SIGN, T(L"เซ็นเอกสาร")};
    case 4: return {C_TAB_NOTES, T(L"หมายเหตุ")};
    default: return {C_TAB_TOOLS, T(L"เครื่องมือทั้งหมด")};
  }
}

static void Layout() {
  RECT cr; GetClientRect(A.hwnd, &cr);
  if (A.fullscreen && A.pdf.IsOpen()) {
    A.rcTop = A.rcOpt = A.rcPane = A.rcPaneBody = A.rcRail = A.rcSide = A.rcStatus = A.rcFloat = A.rcZoom = A.rcZTrack = A.rcFind = A.rcPageBox = RECT{0, 0, 0, 0};
    A.rcView = cr;
    A.btns.clear();
    ShowWindow(A.hFind, SW_HIDE); ShowWindow(A.hPage, SW_HIDE); ShowWindow(A.hFontBox, SW_HIDE);
    SyncScroll();
    return;
  }
  ShowWindow(A.hFind, SW_SHOW);
  bool has = A.pdf.IsOpen(), locked = has && A.locked, org = has && !locked && A.organize, editing = has && !locked && !org && A.tool != T_SELECT && A.tool != T_HAND;
  int r1 = S(38), r2 = S(42);
  A.rcTop = RECT{0, 0, cr.right, r1 + r2};
  A.rcOpt = RECT{0, A.rcTop.bottom, cr.right, A.rcTop.bottom + (editing || locked || org ? S(38) : 0)};
  int bodyTop = A.rcOpt.bottom, paneW = S(260);
  int bodyBottom = cr.bottom - (has ? S(30) : 0);   // แถบสถานะด้านล่าง (เลขหน้าและแถบซูม) มีเมื่อเปิดเอกสาร
  A.rcStatus = RECT{0, bodyBottom, cr.right, cr.bottom};
  A.rcPane = RECT{0, bodyTop, A.showPane ? paneW : 0, bodyBottom};
  A.rcPaneBody = A.rcPane; A.rcPaneBody.top = min((LONG)bodyBottom, A.rcPane.top + S(46));
  A.rcRail = RECT{cr.right - S(44), bodyTop, cr.right, bodyBottom};
  A.rcSide = RECT{A.rcRail.left - (A.showSide && has ? (A.sideMode == 1 ? S(280) : S(160)) : 0), bodyTop, A.rcRail.left, bodyBottom};
  A.rcView = RECT{A.rcPane.right, bodyTop, A.rcSide.left, bodyBottom};

  A.btns.clear();
  g_zone = 0;
  HDC dc = GetDC(A.hwnd);
  int x = 0, y = 0, h = 0, b = 0;
  auto tb = [&](int cmd, const char* icon, const wchar_t* text, bool dis = false, bool act = false) {
    int w = text ? (icon ? b : S(12)) + TextW(dc, text) + S(10) : b;
    AddBtn(RECT{x, y, x + w, y + h}, cmd, icon, text, ST_TB, 0, dis, act);
    x += w + S(2);
  };

  // --- แถวที่ 1: โลโก้, เมนู, แท็บเอกสาร, สร้าง ---
  x = S(8); y = S(4); h = S(30); b = S(32);
  tb(C_MENU, "menu", T(L"เมนู"));
  x += S(6);
  int nt = (int)g_tabs.size();
  if (has || nt > 1) {  // แท็บเอกสาร: คลิกเพื่อสลับ, กากบาทเพื่อปิด
    int avail = cr.right - x - S(170), tw = min(S(220), max(S(70), avail / nt));
    for (int i = 0; i < nt; i++) {
      App* d = g_tabs[i];
      std::wstring t = d->pdf.IsOpen() ? (d->dirty ? L"*" : L"") + d->title : std::wstring(T(L"แท็บใหม่"));
      AddBtn(RECT{x, S(5), x + tw, r1}, C_TABSEL + i, nullptr, t.c_str(), ST_DOCTAB, 0, false, d == g_tab);
      AddBtn(RECT{x + tw - S(26), y + (h - S(20)) / 2, x + tw - S(6), y + (h + S(20)) / 2}, C_TABCLOSE + i, "close", nullptr, ST_TB, 5);   // กึ่งกลางแนวเดียวกับปุ่ม Menu และ Create
      x += tw + S(2);
    }
    x += S(4);
  }
  tb(C_CREATE_MENU, "add", T(L"สร้าง"));
  AddBtn(RECT{cr.right - S(42), y, cr.right - S(8), y + h}, C_THEME_TOGGLE, g_dark ? "sun" : "moon", nullptr, ST_TB);

  // --- แถวที่ 2: แท็บโหมด (ซ้าย), ค้นหา เปิด บันทึก พิมพ์ (ขวา) ---
  x = S(8);
  for (int i = 0; i < 5; i++) {
    TabDef t = PaneTab(i);
    int w = TextW(dc, t.name, g_fontBold) + S(24);
    AddBtn(RECT{x, r1, x + w, r1 + r2 - 1}, t.cmd, nullptr, t.name, ST_TAB, 0, false, A.showPane && A.paneTab == i);
    x += w + S(2);
  }
  y = r1 + S(5); h = S(32); b = S(34);
  int rx = cr.right - S(8);
  auto rtb = [&](int cmd, const char* icon, bool dis) { AddBtn(RECT{rx - b, y, rx, y + h}, cmd, icon, nullptr, ST_TB, 0, dis); rx -= b + S(2); };
  rtb(C_PRINT, "print", !has); rtb(C_SAVE, "save", !has); rtb(C_OPEN, "open", false);
  rx -= S(6);
  if (!A.matches.empty()) {
    rtb(C_FIND_NEXT, "down", false); rtb(C_FIND_PREV, "up", false);
    std::wstring t = std::to_wstring(A.matchCur + 1) + L" / " + std::to_wstring(A.matches.size());
    AddBtn(RECT{rx - S(64), y, rx, y + h}, 0, nullptr, t.c_str(), ST_LABEL, 2);
    rx -= S(66);
  }
  {  // ช่องค้นหา: ความสูงของกล่องพิมพ์คิดจากความสูงจริงของฟอนต์ และวางกึ่งกลางกรอบ (เคอร์เซอร์จะไม่ทะลุกรอบเมื่อ scale ของจอสูง)
    HGDIOBJ of = SelectObject(dc, g_font); TEXTMETRICW tm{}; GetTextMetricsW(dc, &tm); SelectObject(dc, of);
    int bh = min(r2 - S(6), max(S(28), (int)tm.tmHeight + S(8))), top = r1 + (r2 - bh) / 2, eh = min((int)tm.tmHeight, bh - S(4));
    A.rcFind = RECT{rx - S(210), top, rx, top + bh};
    MoveWindow(A.hFind, A.rcFind.left + S(30), top + (bh - eh) / 2, S(210) - S(38), eh, TRUE);
  }

  // --- แถบตัวเลือก (เมื่อกำลังใช้เครื่องมือแก้ไข) ---
  // --- แถบคำสั่งของมุมมอง Organize Pages ---
  if (org) {
    x = S(12); y = A.rcOpt.top + S(4); h = S(30); b = S(32);
    std::wstring name = std::wstring(T(L"จัดการหน้า")) + L"   " + std::to_wstring(A.orgSel.size()) + L" / " + std::to_wstring(A.pdf.Count());
    int w = TextW(dc, name, g_fontBold) + S(20);
    AddBtn(RECT{x, y, x + w, y + h}, 0, nullptr, name.c_str(), ST_HEADER, 1); x += w;
    bool none = A.orgSel.empty();
    tb(C_ROTATE_L, "rotl", nullptr, none); tb(C_ROTATE, "rotate", T(L"หมุน"), none); tb(C_DELETE, "trash", T(L"ลบ"), none); tb(C_EXTRACT, "pages", T(L"แยกเป็นไฟล์"), none); tb(C_INSERT, "create", T(L"แทรกไฟล์"));
    tb(C_MOVEUP, "up", nullptr, none); tb(C_MOVEDOWN, "down", nullptr, none);
    x += S(8); tb(C_UNDO, "undo", nullptr, A.undo.empty() && A.docUndo.empty());
    const wchar_t* done = T(L"ปิด");
    int dw = TextW(dc, done, g_fontBold) + S(32);
    AddBtn(RECT{cr.right - S(12) - dw, y + S(1), cr.right - S(12), y + h - S(1)}, C_ORGANIZE, nullptr, done, ST_PRIMARY);
  }
  if (editing) {
    x = S(12); y = A.rcOpt.top + S(4); h = S(30); b = S(32);
    const wchar_t* name = A.tool == T_TEXT ? T(L"เพิ่มข้อความ: คลิกบนหน้าแล้วพิมพ์ได้เลย") : A.tool == T_INK ? T(L"วาดหรือเขียน: ลากเมาส์บนหน้า") :
                          A.tool == T_EDIT ? T(L"แก้ไข: คลิกเพื่อเลือก ลากเพื่อย้าย ดับเบิลคลิกข้อความเพื่อแก้") :
                          A.tool == T_NOTE ? T(L"โน้ต: คลิกตำแหน่งที่ต้องการแล้วพิมพ์") : T(L"ไฮไลต์: ลากเลือกข้อความ");
    int w = TextW(dc, name, g_fontBold) + S(16);
    AddBtn(RECT{x, y, x + w, y + h}, 0, nullptr, name, ST_HEADER, 1); x += w;
    bool textStyle = A.tool == T_TEXT || (A.tool == T_EDIT && A.te.on);   // กำลังพิมพ์หรือแก้ข้อความ: แสดงสี ฟอนต์ ขนาด
    if (textStyle || A.tool == T_INK) {
      for (int i = 0; i < 6; i++) { AddBtn(RECT{x, y + S(4), x + S(22), y + S(26)}, C_COLOR0 + i, nullptr, nullptr, ST_SWATCH, PALETTE[i], false, A.colorIdx == i); x += S(28); }
      x += S(8);
      if (textStyle) {  // dropdown ฟอนต์ (พิมพ์ค้นหาได้) ตามด้วยปุ่มตัวหนาและตัวเอียง
        A.rcFontBox = RECT{x, y + S(3), x + S(190), y + S(3) + S(24)};
        x += S(196);
        AddBtn(RECT{x, y, x + S(30), y + h}, C_BOLD, nullptr, L"B", ST_TB, 0, false, A.textFont.lfWeight >= FW_BOLD); x += S(32);
        AddBtn(RECT{x, y, x + S(30), y + h}, C_ITALIC, nullptr, L"I", ST_TB, 0, false, A.textFont.lfItalic != 0); x += S(38);
        static const char* alignIcon[4] = {"al", "ac", "ar", "aj"};
        for (int k = 0; k < 4; k++) { AddBtn(RECT{x, y, x + S(30), y + h}, C_ALIGN0 + k, alignIcon[k], nullptr, ST_TB, 0, false, A.textAlign == k); x += S(32); }
        x += S(6);
      }
      tb(C_THIN, "minus", nullptr);
      wchar_t v[32]; swprintf(v, 32, textStyle ? L"%.4g pt" : L"%.1f pt", textStyle ? A.fontSize : A.thick);
      AddBtn(RECT{x, y, x + S(54), y + h}, 0, nullptr, v, ST_LABEL, 2); x += S(56);
      tb(C_THICK, "plus", nullptr);
    }
    const wchar_t* done = T(L"เสร็จสิ้น");
    int dw = TextW(dc, done, g_fontBold) + S(32);
    AddBtn(RECT{cr.right - S(12) - dw, y + S(1), cr.right - S(12), y + h - S(1)}, C_DONE, nullptr, done, ST_PRIMARY);
    AddBtn(RECT{cr.right - S(52) - dw, y, cr.right - S(18) - dw, y + h}, C_UNDO, "undo", nullptr, ST_TB, 0, A.undo.empty() && A.docUndo.empty());
  }

  // dropdown ฟอนต์: แสดงเฉพาะตอนพิมพ์ข้อความ และไม่ไปรบกวนขณะผู้ใช้กำลังพิมพ์ค้นหาอยู่ในนั้น
  {
    bool show = editing && (A.tool == T_TEXT || (A.tool == T_EDIT && A.te.on));
    if (show) {
      MoveWindow(A.hFontBox, A.rcFontBox.left, A.rcFontBox.top, A.rcFontBox.right - A.rcFontBox.left, S(360), TRUE);
      if (GetFocus() != A.hFontBox && GetParent(GetFocus()) != A.hFontBox) SetWindowTextW(A.hFontBox, A.textFont.lfFaceName);
    }
    ShowWindow(A.hFontBox, show ? SW_SHOW : SW_HIDE);
  }

  // --- แถบแจ้งลายเซ็นดิจิทัล (เอกสารที่ถูกเซ็นเปิดแบบอ่านอย่างเดียว) ---
  if (locked) {
    y = A.rcOpt.top + S(4); h = S(30);
    const wchar_t* view = T(L"ดูลายเซ็นและใบรับรอง");
    int vw2 = TextW(dc, view, g_fontBold) + S(32);
    AddBtn(RECT{S(12), y, S(44), y + h}, 0, "seal", nullptr, ST_TB, 4);
    bool bad = false;
    for (auto& s : A.sigs) if (s.checked && !s.intact) bad = true;
    AddBtn(RECT{S(48), y, cr.right - S(24) - vw2, y + h}, 0, nullptr, SigStatus(), ST_HEADER, bad ? 3 : 4);   // 3 = สีแดงเตือน, 4 = สีทอง
    AddBtn(RECT{cr.right - S(12) - vw2, y + S(1), cr.right - S(12), y + h - S(1)}, C_SIGINFO, nullptr, view, ST_PRIMARY, 4);
  }

  // --- แผงเครื่องมือด้านซ้าย ---
  if (A.showPane) {
    int px = A.rcPane.left + S(10), pw = paneW - S(20) - S(8);
    AddBtn(RECT{px + S(6), A.rcPane.top + S(8), A.rcPane.right - S(46), A.rcPane.top + S(40)}, 0, nullptr, PaneTab(A.paneTab).name, ST_TITLE);
    AddBtn(RECT{A.rcPane.right - S(42), A.rcPane.top + S(9), A.rcPane.right - S(12), A.rcPane.top + S(39)}, C_PANE_CLOSE, "close", nullptr, ST_TB);
    g_zone = 1;
    int py = A.rcPaneBody.top - A.paneScroll, rh = S(36);
    auto head = [&](const wchar_t* t) { AddBtn(RECT{px + S(6), py + S(8), px + pw, py + S(28)}, 0, nullptr, t, ST_HEADER); py += S(30); };
    auto row = [&](int cmd, const char* icon, const wchar_t* t, COLORREF c, bool needDoc = true, bool act = false) {
      AddBtn(RECT{px, py, px + pw, py + rh}, cmd, icon, t, ST_ROW, c, needDoc && !has, act); py += rh + S(1);
    };
    auto tip = [&](const wchar_t* t) { AddBtn(RECT{px + S(6), py, px + pw, py + S(20)}, 0, nullptr, t, ST_LABEL); py += S(20); };
    const COLORREF RED = RGB(220, 68, 55), ORANGE = RGB(234, 120, 20), GREEN = RGB(5, 150, 105), BLUE = RGB(59, 130, 246),
                   VIOLET = RGB(139, 92, 246), TEAL = RGB(8, 145, 178), GRAY = 0, PINK = RGB(219, 39, 119), AMBER = RGB(217, 150, 10);
    auto create = [&]() {
      row(C_MERGE, "merge", T(L"รวมไฟล์เป็น PDF เดียว"), RED, false);
      row(C_IMG2PDF, "image", T(L"สร้าง PDF จากรูปภาพ"), GREEN, false);
      row(C_OFFICE2PDF, "word", T(L"สร้าง PDF จากไฟล์ Office"), BLUE, false);
    };
    auto exportRows = [&]() {
      row(C_PDF2JPG, "image", T(L"ส่งออกเป็นรูป JPG"), AMBER);
      row(C_PDF2WORD, "word", T(L"ส่งออกเป็น Word"), BLUE);
      row(C_PDF2TXT, "text", T(L"ส่งออกเป็นข้อความ (.txt)"), GRAY);
    };
    auto addRows = [&]() {
      row(C_T_TEXT, "text", T(L"เพิ่มข้อความ"), BLUE, true, A.tool == T_TEXT);
      row(C_T_INK, "pen", T(L"วาดหรือเขียน"), PINK, true, A.tool == T_INK);
      row(C_T_HIGHLIGHT, "highlight", T(L"ไฮไลต์ข้อความ"), AMBER, true, A.tool == T_HIGHLIGHT);
      row(C_T_IMAGE, "image", T(L"แทรกรูปภาพหรือตราประทับ"), GREEN);
    };
    auto decorate = [&]() {
      row(C_PAGENUM, "number", T(L"ใส่เลขหน้า"), VIOLET);
      row(C_HEADFOOT, "headfoot", T(L"หัวกระดาษและท้ายกระดาษ"), VIOLET);
      row(C_WATERMARK, "water", T(L"ใส่ลายน้ำ"), VIOLET);
    };
    if (A.paneTab == 0) {
      head(T(L"สร้างและรวม")); create();
      head(T(L"แก้ไขและเซ็น")); addRows(); row(C_T_SIGN, "sign", T(L"เซ็นเอกสาร"), VIOLET);
      head(T(L"จัดการหน้า"));
      row(C_ORGANIZE, "grid", T(L"จัดการหน้าแบบกริด"), VIOLET, true, org);
      row(C_SPLIT, "split", T(L"แยกไฟล์ PDF"), RED);
      row(C_EXTRACT, "pages", T(L"แยกหน้านี้เป็นไฟล์ใหม่"), RED);
      row(C_INSERT, "create", T(L"แทรกไฟล์ต่อจากหน้านี้"), RED);
      row(C_ROTATE, "rotate", T(L"หมุนหน้านี้"), TEAL);
      row(C_ROTATE_ALL, "rotate", T(L"หมุนทุกหน้า"), TEAL);
      row(C_CROP, "crop", T(L"ครอบตัดหน้า"), TEAL);
      row(C_DELETE, "trash", T(L"ลบหน้านี้"), GRAY);
      head(T(L"ส่งออก")); exportRows();
      head(T(L"ตกแต่งและความปลอดภัย")); decorate();
      row(C_UNLOCK, "lock", T(L"ปลดล็อกรหัสผ่าน"), ORANGE);
      row(C_PROTECT, "lock", T(L"ใส่รหัสผ่าน"), ORANGE);
      row(C_T_REDACT, "redact", T(L"ปกปิดข้อมูล (Redact)"), GRAY, true, A.tool == T_REDACT);
      if (!A.redacts.empty()) row(C_REDACT_APPLY, "check", T(L"ปกปิดถาวรตามที่ทำเครื่องหมาย"), RED);
      head(T(L"เครื่องมือเอกสาร"));
      row(C_COMPRESS, "compress", T(L"ลดขนาดไฟล์"), GREEN);
      row(C_COMPARE, "compare", T(L"เปรียบเทียบกับไฟล์อื่น"), BLUE);
      row(C_T_LINK, "link", T(L"สร้างลิงก์"), BLUE, true, A.tool == T_LINK);
      row(C_BM_ADD, "bookmark", T(L"เพิ่ม bookmark ของหน้านี้"), AMBER);
    } else if (A.paneTab == 4) {
      head(T(L"เพิ่ม comment"));
      row(C_T_NOTE, "note", T(L"โน้ตแปะ"), AMBER, true, A.tool == T_NOTE);
      row(C_STAMP, "stamp", T(L"ตราประทับ"), RED);
      row(C_T_HIGHLIGHT, "highlight", T(L"ไฮไลต์ข้อความ"), AMBER, true, A.tool == T_HIGHLIGHT);
      row(C_T_INK, "pen", T(L"วาดหรือเขียน"), PINK, true, A.tool == T_INK);
      row(C_T_TEXT, "text", T(L"เพิ่มข้อความ"), BLUE, true, A.tool == T_TEXT);
      if (has) {  // รายการ comment ทั้งเอกสาร พร้อมชื่อผู้เขียน หน้า และวันที่ คลิกเพื่อไปยังตำแหน่งนั้น
        A.noteList = AllNotes();
        std::wstring hd = std::wstring(T(L"comment ในเอกสาร")) + L" (" + std::to_wstring(A.noteList.size()) + L")";
        head(hd.c_str());
        if (A.noteList.empty()) tip(T(L"ยังไม่มี comment ในเอกสารนี้"));
        for (int i = 0; i < (int)A.noteList.size() && i < 500; i++) {
          const NoteBox& n = A.noteList[i];
          std::wstring line1 = (n.author.empty() ? std::wstring(T(L"(ไม่ระบุชื่อ)")) : n.author) + L"   " + T(L"หน้า ") + std::to_wstring(n.page + 1);
          std::wstring line2 = n.text.empty() ? std::wstring(NoteKind(n.subtype)) : n.text;
          for (auto& c : line2) if (c == L'\n' || c == L'\r' || c == L'\t') c = L' ';
          std::wstring both = line1 + L"\n" + line2 + L"\n" + NoteKind(n.subtype) + (n.date.empty() ? L"" : L"   " + n.date);
          AddBtn(RECT{px, py, px + pw, py + S(64)}, C_NOTEGO + i, nullptr, both.c_str(), ST_NOTE);
          py += S(68);
        }
      }
    } else if (A.paneTab == 1) {
      head(T(L"แก้ไขเนื้อหาในหน้า"));
      row(C_T_EDIT, "cursor", T(L"แก้ไขข้อความและรูปภาพ"), VIOLET, true, A.tool == T_EDIT);
      head(T(L"เพิ่มลงบนหน้า")); addRows();
      row(C_UNDO, "undo", T(L"เลิกทำรายการล่าสุด"), GRAY, true);
      head(T(L"จัดการหน้า"));
      row(C_ORGANIZE, "grid", T(L"จัดการหน้าแบบกริด"), VIOLET, true, org);
      row(C_ROTATE, "rotate", T(L"หมุนหน้านี้"), TEAL);
      row(C_ROTATE_ALL, "rotate", T(L"หมุนทุกหน้า"), TEAL);
      row(C_MOVEUP, "up", T(L"ย้ายหน้านี้ขึ้น"), GRAY);
      row(C_MOVEDOWN, "down", T(L"ย้ายหน้านี้ลง"), GRAY);
      row(C_INSERT, "create", T(L"แทรกไฟล์ต่อจากหน้านี้"), RED);
      row(C_EXTRACT, "pages", T(L"แยกหน้านี้เป็นไฟล์ใหม่"), RED);
      row(C_DELETE, "trash", T(L"ลบหน้านี้"), GRAY);
      head(T(L"ตกแต่ง")); decorate();
    } else if (A.paneTab == 2) {
      head(T(L"สร้าง PDF")); create();
      head(T(L"ส่งออกจาก PDF")); exportRows();
      row(C_SPLIT, "split", T(L"แยกไฟล์ PDF"), RED);
    } else {
      head(T(L"กรอกและเซ็น"));
      row(C_T_SIGN, "sign", T(L"เซ็นเอกสาร"), VIOLET);
      row(C_T_TEXT, "text", T(L"เพิ่มข้อความ"), BLUE, true, A.tool == T_TEXT);
      row(C_T_IMAGE, "image", T(L"แทรกรูปภาพหรือตราประทับ"), GREEN);
      head(T(L"ลายเซ็นดิจิทัล"));
      row(C_SIGINFO, "lock", T(L"ดูลายเซ็นและใบรับรอง"), ORANGE);
      head(T(L"คำแนะนำ"));
      tip(T(L"คลิกวัตถุที่เพิ่มเพื่อเลือก ลากเพื่อย้าย"));
      tip(T(L"ลากมุมขวาล่างเพื่อปรับขนาด"));
      tip(T(L"กด Delete เพื่อลบวัตถุที่เลือก"));
    }
    A.paneH = py + A.paneScroll - A.rcPaneBody.top + S(10);
    g_zone = 0;
  }

  // --- แถบเครื่องมือด่วนลอยบนพื้นที่เอกสาร ---
  A.rcFloat = RECT{0, 0, 0, 0};
  if (has && !org) {
    struct { int cmd; const char* icon; bool act; } q[10] = {
      {C_T_SELECT, "cursor", A.tool == T_SELECT}, {C_T_HAND, "hand", A.tool == T_HAND}, {C_T_EDIT, "editobj", A.tool == T_EDIT}, {C_T_TEXT, "text", A.tool == T_TEXT}, {C_T_INK, "pen", A.tool == T_INK},
      {C_T_HIGHLIGHT, "highlight", A.tool == T_HIGHLIGHT}, {C_T_NOTE, "note", A.tool == T_NOTE}, {C_STAMP, "stamp", false}, {C_T_SIGN, "sign", false}, {C_T_IMAGE, "image", false}};
    int fx = A.rcView.left + S(10), fy = A.rcView.top + S(12), fb = S(34);
    A.rcFloat = RECT{fx, fy, fx + fb + S(8), fy + 10 * (fb + S(2)) + S(6)};
    for (int k = 0; k < 10; k++) {
      int yy = fy + S(4) + k * (fb + S(2));
      AddBtn(RECT{fx + S(4), yy, fx + S(4) + fb, yy + fb}, q[k].cmd, q[k].icon, nullptr, ST_TB, 0, false, q[k].act);
    }
  } else if (!has) {
    int nrec = min((int)g_recent.size(), 8);
    int cx = (A.rcView.left + A.rcView.right) / 2, cy = (A.rcView.top + A.rcView.bottom) / 2 - (nrec ? S(24) + nrec * S(17) : 0);
    cy = max(cy, (int)A.rcView.top + S(110));
    A.welcomeCy = cy;
    const wchar_t* t = T(L"เปิดไฟล์ PDF");
    int w = TextW(dc, t, g_fontBold) + S(48);
    AddBtn(RECT{cx - w / 2, cy + S(62), cx + w / 2, cy + S(96)}, C_OPEN, nullptr, t, ST_PRIMARY);
    if (nrec) {  // ไฟล์ที่เปิดล่าสุด: คลิกเพื่อเปิด
      int rw = S(480), ry = cy + S(122);
      AddBtn(RECT{cx - rw / 2 + S(8), ry, cx + rw / 2, ry + S(22)}, 0, nullptr, T(L"ไฟล์ที่เปิดล่าสุด"), ST_HEADER);
      ry += S(26);
      for (int i = 0; i < nrec; i++) {
        std::wstring name = BaseName(g_recent[i]);
        AddBtn(RECT{cx - rw / 2, ry, cx + rw / 2, ry + S(32)}, C_RECENT + i, "pages", name.c_str(), ST_ROW, RGB(220, 68, 55));
        ry += S(34);
      }
    }
  }

  // --- รางไอคอนด้านขวา ---
  int rl = A.rcRail.left + S(5), rb = S(34);
  auto rail = [&](int yy, int cmd, const char* icon, bool dis, bool act = false) { AddBtn(RECT{rl, yy, rl + rb, yy + rb}, cmd, icon, nullptr, ST_TB, 0, dis, act); };
  rail(bodyTop + S(8), C_THUMBS, "thumbs", !has, A.showSide && has && A.sideMode == 0);
  rail(bodyTop + S(8) + rb + S(2), C_BOOKMARKS, "bookmark", !has, A.showSide && has && A.sideMode == 1);
  rail(bodyTop + S(8) + 2 * (rb + S(2)), C_VIEW_MENU, "book", !has);
  rail(bodyTop + S(8) + 3 * (rb + S(2)), C_ORGANIZE, "grid", !has || locked, org);
  if (has && A.sideMode == 1 && A.showSide) A.sideH = (int)BmRows().size() * S(30) + S(60);   // ความสูงของรายการ bookmark สำหรับแถบเลื่อน
  // --- แถบซูมลอยมุมล่างขวาของพื้นที่เอกสาร: ลบ, แถบเลื่อน, บวก, เปอร์เซ็นต์ ---
  A.rcZoom = A.rcZTrack = RECT{0, 0, 0, 0};
  if (has) {
    // แถบซูมอยู่ในแถบสถานะมุมขวาล่างของหน้าต่าง (ไม่ลอยบังเอกสาร) ส่วนด้านซ้ายบอกหน้าปัจจุบัน
    int zw = S(256), zr = cr.right - S(10);
    A.rcZoom = RECT{zr - zw, A.rcStatus.top + 1, zr, A.rcStatus.bottom};
    int zs = S(26), zx = A.rcZoom.left + S(4), zy = A.rcStatus.top + (S(30) - zs) / 2;
    AddBtn(RECT{zx, zy, zx + zs, zy + zs}, C_ZOOMOUT, "sub", nullptr, ST_TB);
    A.rcZTrack = RECT{zx + zs + S(8), A.rcZoom.top, zx + zs + S(8) + S(120), A.rcZoom.bottom};
    int px2 = A.rcZTrack.right + S(8);
    AddBtn(RECT{px2, zy, px2 + zs, zy + zs}, C_ZOOMIN, "add", nullptr, ST_TB);
    std::wstring z = org ? L"" : std::to_wstring(ZoomPct()) + L"%";
    AddBtn(RECT{px2 + zs + S(2), zy, A.rcZoom.right - S(4), zy + zs}, C_ZOOM_MENU, nullptr, z.c_str(), ST_TB);
  }
  int by = bodyBottom - S(6);
  by -= rb + S(2); rail(by, C_FITP, "fitp", !has, has && A.zoomMode == ZM_PAGE);
  by -= rb + S(2); rail(by, C_FITW, "fitw", !has, has && A.zoomMode == ZM_WIDTH);
  by -= S(7); AddBtn(RECT{A.rcRail.left + S(10), by, A.rcRail.right - S(10), by + 1}, 0, nullptr, nullptr, ST_SEP);
  by -= S(6);
  by -= rb; rail(by, C_ROTATE, "rotate", !has);
  by -= rb + S(2); rail(by, C_NEXT, "down", !has);
  by -= rb + S(2); rail(by, C_PREV, "up", !has);
  by -= S(22);
  std::wstring cnt = has ? std::to_wstring(A.pdf.Count()) : L"";
  AddBtn(RECT{A.rcRail.left, by, A.rcRail.right, by + S(20)}, 0, nullptr, cnt.c_str(), ST_LABEL, 2);
  by -= S(30);
  A.rcPageBox = RECT{A.rcRail.left + S(3), by, A.rcRail.right - S(3), by + S(28)};
  // กล่องพิมพ์เลขหน้าของ Windows แสดงเฉพาะตอนผู้ใช้คลิกเพื่อพิมพ์ ปกติโปรแกรมวาดเลขเอง (ไม่ถูกบีบเมื่อ scale ของจอสูง)
  {
    HGDIOBJ of = SelectObject(dc, g_font); TEXTMETRICW tm{}; GetTextMetricsW(dc, &tm); SelectObject(dc, of);
    int eh = min((int)(A.rcPageBox.bottom - A.rcPageBox.top) - 2, (int)tm.tmHeight);
    MoveWindow(A.hPage, A.rcPageBox.left + S(2), (A.rcPageBox.top + A.rcPageBox.bottom - eh) / 2, A.rcPageBox.right - A.rcPageBox.left - S(4), eh, TRUE);
    ShowWindow(A.hPage, A.pageEditing ? SW_SHOW : SW_HIDE);
  }

  ReleaseDC(A.hwnd, dc);
  SyncScroll();
}

/** โทนสีทองของแถบลายเซ็นดิจิทัล (อารมณ์ใบรับรอง). k: 0 ตัวอักษร, 1 พื้นแถบ, 2 เส้นขอบ, 3 ปุ่ม, 4 ปุ่มตอนชี้, 5 ตัวอักษรบนปุ่ม */
static COLORREF Gold(int k) {
  static const COLORREF light[6] = { RGB(133, 92, 8), RGB(253, 246, 224), RGB(230, 203, 128), RGB(190, 140, 24), RGB(168, 122, 16), RGB(255, 255, 255) };
  static const COLORREF dark[6] = { RGB(240, 203, 110), RGB(52, 43, 20), RGB(112, 88, 32), RGB(214, 168, 60), RGB(232, 190, 86), RGB(40, 30, 6) };
  return (g_dark ? dark : light)[k];
}

/** คำอธิบายสั้น ๆ ของปุ่มที่มีแต่ไอคอน (แสดงเมื่อเอาเมาส์ชี้ค้างไว้) */
static const wchar_t* TipFor(int cmd) {
  switch (cmd) {
    case C_OPEN: return T(L"เปิดไฟล์");
    case C_SAVE: return T(L"บันทึก");
    case C_PRINT: return T(L"พิมพ์");
    case C_THEME_TOGGLE: return T(L"สลับธีมมืดและสว่าง");
    case C_FIND_NEXT: return T(L"ผลการค้นหาถัดไป");
    case C_FIND_PREV: return T(L"ผลการค้นหาก่อนหน้า");
    case C_PANE_CLOSE: return T(L"ปิดแผงเครื่องมือ");
    case C_T_SELECT: return T(L"เลือกข้อความและวัตถุ");
    case C_T_TEXT: return T(L"เพิ่มข้อความ");
    case C_T_EDIT: return T(L"แก้ไขข้อความและรูปภาพ");
    case C_T_HAND: return T(L"เครื่องมือมือ: ลากเพื่อเลื่อนหน้า");
    case C_STAMP: return T(L"ตราประทับ");
    case C_ORGANIZE: return T(L"จัดการหน้าแบบกริด");
    case C_ROTATE_L: return T(L"หมุนซ้าย 90°");
    case C_MOVEUP: return T(L"ย้ายหน้าที่เลือกไปข้างหน้า");
    case C_MOVEDOWN: return T(L"ย้ายหน้าที่เลือกไปข้างหลัง");
    case C_T_NOTE: return T(L"โน้ตแปะ");
    case C_ALIGN0: return T(L"จัดชิดซ้าย");
    case C_ALIGN1: return T(L"จัดกึ่งกลาง");
    case C_ALIGN2: return T(L"จัดชิดขวา");
    case C_ALIGN3: return T(L"จัดเต็มแนว");
    case C_BOLD: return T(L"ตัวหนา");
    case C_ITALIC: return T(L"ตัวเอียง");
    case C_T_INK: return T(L"วาดหรือเขียน");
    case C_T_HIGHLIGHT: return T(L"ไฮไลต์ข้อความ");
    case C_T_SIGN: return T(L"เซ็นเอกสาร");
    case C_T_IMAGE: return T(L"แทรกรูปภาพหรือตราประทับ");
    case C_THUMBS: return T(L"แผงภาพย่อหน้า");
    case C_BOOKMARKS: return L"Bookmarks";
    case C_VIEW_MENU: return T(L"โหมดดูหน้า");
    case C_PREV: return T(L"หน้าก่อนหน้า");
    case C_NEXT: return T(L"หน้าถัดไป");
    case C_ROTATE: return T(L"หมุนหน้านี้");
    case C_FITW: return T(L"พอดีความกว้าง");
    case C_FITP: return T(L"พอดีทั้งหน้า");
    case C_ZOOMIN: return T(L"ขยาย");
    case C_ZOOMOUT: return T(L"ย่อ");
    case C_ZOOM_MENU: return T(L"ระดับการซูม");
    case C_UNDO: return T(L"เลิกทำ");
    case C_THIN: return T(L"ลดขนาด");
    case C_THICK: return T(L"เพิ่มขนาด");
  }
  return nullptr;
}

// ---------- painting ----------
static void DrawLogo(HDC dc, RECT r) {
  // โลโก้ในโปรแกรม: ใช้ภาพจากไอคอนของโปรแกรมเอง (วาดโดย build.ps1) จะได้เหมือนกันทุกที่
  int s = r.right - r.left;
  static HICON ic = nullptr; static int icSize = 0;
  if (!ic || icSize != s) {
    if (ic) DestroyIcon(ic);
    ic = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, s, s, LR_DEFAULTCOLOR); icSize = s;
  }
  if (ic) DrawIconEx(dc, r.left, r.top, ic, s, s, 0, nullptr, DI_NORMAL);
}
static void DrawBtn(HDC dc, const Btn& b, bool hot, bool down) {
  RECT r = b.rc;
  COLORREF fg = b.disabled ? DISABLED : TEXT;
  switch (b.style) {
    case ST_SEP: FillRc(dc, r, LINE); return;
    case ST_NOTE: {  // การ์ด comment: ผู้เขียนและหน้า, ข้อความ, ชนิดและวันที่
      Color bd = C(LINE);
      FillRound(dc, r, S(6), C(hot ? HOVER : PANEL), &bd);
      RECT bar{r.left + S(1), r.top + S(8), r.left + S(4), r.bottom - S(8)}; FillRc(dc, bar, RGB(250, 190, 30));
      size_t a = b.text.find(L'\n'), c2 = a == std::wstring::npos ? a : b.text.find(L'\n', a + 1);
      std::wstring l1 = b.text.substr(0, a), l2 = a == std::wstring::npos ? L"" : b.text.substr(a + 1, c2 - a - 1), l3 = c2 == std::wstring::npos ? L"" : b.text.substr(c2 + 1);
      Text(dc, l1, RECT{r.left + S(12), r.top + S(4), r.right - S(8), r.top + S(24)}, TEXT, DT_LEFT, g_fontBold);
      Text(dc, l2, RECT{r.left + S(12), r.top + S(23), r.right - S(8), r.top + S(43)}, TEXT);
      Text(dc, l3, RECT{r.left + S(12), r.top + S(42), r.right - S(8), r.top + S(60)}, MUTED, DT_LEFT, g_fontSmall);
      return;
    }
    case ST_LABEL: Text(dc, b.text, r, MUTED, b.color == 2 ? DT_CENTER : DT_LEFT, b.color == 2 ? g_fontSmall : nullptr); return;
    case ST_HEADER: Text(dc, b.text, r, b.color == 3 ? (g_dark ? RGB(248, 113, 113) : BRAND_RED) : b.color == 4 ? Gold(0) : b.color == 1 ? ACCENT : MUTED, DT_LEFT, g_fontBold); return;
    case ST_TITLE: Text(dc, b.text, r, TEXT, DT_LEFT, g_fontTitle); return;
    case ST_SWATCH: {
      Color ring = C(b.active ? ACCENT : LINE);
      FillRound(dc, r, S(11), C(b.color), &ring);
      if (b.active) {
        RECT o{r.left - S(3), r.top - S(3), r.right + S(3), r.bottom + S(3)};
        Graphics g(dc); g.SetSmoothingMode(SmoothingModeAntiAlias);
        Pen p(C(ACCENT), 1.5f);
        g.DrawEllipse(&p, (REAL)o.left, (REAL)o.top, (REAL)(o.right - o.left - 1), (REAL)(o.bottom - o.top - 1));
      }
      return;
    }
    case ST_PRIMARY:
      if (b.color == 4) { FillRound(dc, r, S(6), C(Gold(hot ? 4 : 3))); Text(dc, b.text, r, Gold(5), DT_CENTER, g_fontBold); return; }
      FillRound(dc, r, S(6), C(hot ? ACCENT_HOT : ACCENT)); Text(dc, b.text, r, ON_ACCENT, DT_CENTER, g_fontBold); return;
    case ST_TAB: {
      if (hot && !b.active) { RECT hr{r.left, r.top + S(6), r.right, r.bottom - S(6)}; FillRound(dc, hr, S(5), C(HOVER)); }
      Text(dc, b.text, r, b.active ? TEXT : MUTED, DT_CENTER, g_fontBold);
      if (b.active) { RECT u{r.left + S(8), r.bottom - S(3), r.right - S(8), r.bottom}; FillRc(dc, u, ACCENT); }
      return;
    }
    case ST_DOCTAB: {
      RECT f{r.left, r.top, r.right, r.bottom + S(8)};
      if (b.active) FillRound(dc, f, S(7), C(BAR));                                   // แท็บที่เปิดอยู่: กลืนกับแถบด้านล่าง
      else if (hot) { RECT hr{r.left, r.top + S(2), r.right, r.bottom - S(3)}; FillRound(dc, hr, S(6), C(g_dark ? RGB(44, 46, 51) : RGB(238, 240, 244))); }
      RECT t{r.left + S(12), S(4), r.right - S(30), S(34)};   // ชื่อเอกสารอยู่กึ่งกลางแนวเดียวกับปุ่ม Menu และ Create (ตัวแท็บยังยาวลงไปติดแถบล่าง)
      Text(dc, b.text, t, b.active ? TEXT : MUTED, DT_LEFT, g_fontBold);
      return;
    }
    case ST_ROW: {
      if (b.active) { Color bd = C(ACCENT_LINE); FillRound(dc, r, S(6), C(ACCENT_SOFT), &bd); }
      else if (hot && !b.disabled) FillRound(dc, r, S(6), C(HOVER));
      int sz = S(18);
      COLORREF ic = b.color ? b.color : ICON;
      DrawIcon(dc, b.icon, r.left + S(9), r.top + (r.bottom - r.top - sz) / 2, sz, C(ic, b.disabled ? 100 : 255), 1.8f);
      RECT t{r.left + S(38), r.top, r.right - S(4), r.bottom};
      Text(dc, b.text, t, fg);
      return;
    }
    case ST_TB: default: {
      if (b.active) FillRound(dc, r, S(5), C(ACCENT_SOFT));
      else if (b.color == 1) { Color bd = C(LINE); FillRound(dc, r, S(5), C(hot ? HOVER : SURFACE), &bd); }   // ปุ่มแบบมีกรอบ (เช่น ปุ่มเลือกฟอนต์)
      else if (hot && !b.disabled) FillRound(dc, r, S(5), C(down ? PRESS : HOVER));
      int sz = b.color == 5 ? S(12) : S(20), xx = r.left + S(7);   // 5 = ปุ่มเล็ก (กากบาทปิดแท็บ)
      if (!b.icon.empty()) {
        if (b.text.empty()) xx = r.left + (r.right - r.left - sz) / 2;
        DrawIcon(dc, b.icon, xx, r.top + (r.bottom - r.top - sz) / 2, sz, C(b.disabled ? DISABLED : b.color == 4 ? Gold(0) : b.active ? ACCENT : ICON));
        xx += sz + S(6);
      }
      if (!b.text.empty()) {
        RECT t{b.icon.empty() ? r.left : xx, r.top, r.right, r.bottom};
        Text(dc, b.text, t, b.color == 2 && !b.disabled ? MUTED : fg, b.icon.empty() ? DT_CENTER : DT_LEFT, b.color == 2 ? g_fontSmall : nullptr);
      }
      return;
    }
  }
}

static void FillAlpha(HDC dc, const RECT& r, Color c) {
  Graphics g(dc);
  SolidBrush b(c);
  g.FillRectangle(&b, (INT)r.left, (INT)r.top, (INT)(r.right - r.left), (INT)(r.bottom - r.top));
}

static std::vector<RECT> SelectionRects(int page, int a, int b) {
  std::vector<RECT> out;
  FPDF_TEXTPAGE tp = A.pdf.Text(page);
  if (!tp || a < 0 || b < 0) return out;
  int s = min(a, b), n = abs(a - b) + 1, cnt = FPDFText_CountRects(tp, s, n);
  for (int k = 0; k < cnt; k++) {
    double l, t, r, bt;
    if (FPDFText_GetRect(tp, k, &l, &t, &r, &bt)) out.push_back(DevRect(page, l, bt, r, t));
  }
  return out;
}

static void PaintView(HDC dc) {
  if (A.pdf.IsOpen() && A.organize) { PaintOrganize(dc); return; }
  FillRc(dc, A.rcView, A.fullscreen ? (g_fsBg == 2 ? RGB(255, 255, 255) : g_fsBg == 1 ? RGB(48, 50, 56) : RGB(0, 0, 0)) : BG);
  if (!A.pdf.IsOpen()) {
    RECT r = A.rcView; int cy = A.welcomeCy ? A.welcomeCy : (r.top + r.bottom) / 2, cx = (r.left + r.right) / 2;
    DrawLogo(dc, RECT{cx - S(34), cy - S(100), cx + S(34), cy - S(32)});
    RECT t1{r.left, cy - S(20), r.right, cy + S(12)};
    HFONT mid = CreateFontW(-S(20), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    Text(dc, L"W-PDFViewer", t1, TEXT, DT_CENTER, mid);
    DeleteObject(mid);
    RECT t2{r.left, cy + S(16), r.right, cy + S(40)};
    Text(dc, T(L"ลากไฟล์ PDF มาวางที่นี่ หรือกดปุ่มด้านล่างเพื่อเปิดไฟล์"), t2, MUTED, DT_CENTER);
    return;
  }
  HRGN clip = CreateRectRgnIndirect(&A.rcView);
  SelectClipRgn(dc, clip);
  HDC mem = CreateCompatibleDC(dc);
  for (int i = 0; i < (int)A.top.size(); i++) {
    RECT r = PageRect(i);
    if (r.bottom < A.rcView.top || r.top > A.rcView.bottom) continue;
    RECT sh{r.left - 1, r.top - 1, r.right + 1, r.bottom + 1};
    FillRc(dc, sh, g_dark ? RGB(12, 12, 14) : RGB(196, 200, 208));
    HBITMAP bmp = PageBitmap(i, A.pw[i], A.ph[i]);
    if (bmp) { HGDIOBJ old = SelectObject(mem, bmp); BitBlt(dc, r.left, r.top, A.pw[i], A.ph[i], mem, 0, 0, SRCCOPY); SelectObject(mem, old); }
    else FillRc(dc, r, RGB(255, 255, 255));
  }
  DeleteDC(mem);
  // เครื่องมือแก้ไข: ตีกรอบบาง ๆ รอบข้อความและรูปเดิมของหน้า ให้รู้ว่าคลิกเลือกอะไรได้ (แบบ Outline Text & Images)
  // และไอคอนของโน้ตแปะ (comment) บนทุกหน้าที่มองเห็น
  {
    Graphics g(dc);
    Pen outline(g_dark ? Color(150, 140, 160, 255) : Color(130, 90, 110, 200), 1.0f);
    for (int i = 0; i < (int)A.top.size(); i++) {
      RECT pr = PageRect(i);
      if (pr.bottom < A.rcView.top || pr.top > A.rcView.bottom) continue;
      if (A.tool == T_EDIT && !A.locked) {
        for (auto& b : PageObjects(i)) {
          RECT r = DevRect(i, b.l, b.b, b.r, b.t);
          if (r.bottom < A.rcView.top || r.top > A.rcView.bottom) continue;
          g.DrawRectangle(&outline, (INT)r.left - 1, (INT)r.top - 1, (INT)(r.right - r.left + 2), (INT)(r.bottom - r.top + 2));
        }
      }
      for (auto& n : PageNotes(i)) {
        if (n.subtype != FPDF_ANNOT_TEXT) continue;   // ชนิดอื่นมีรูปของตัวเองที่ PDFium วาดให้แล้ว
        POINT p = PageToDev(i, n.l, n.t);
        int sz = max(S(18), (int)(20 * A.scale));
        RECT ic{p.x, p.y, p.x + sz, p.y + sz};
        Color bd(255, 176, 124, 10);
        FillRound(dc, ic, sz / 5, Color(255, 250, 200, 50), &bd);
        DrawIcon(dc, "note", ic.left + sz / 6, ic.top + sz / 6, sz * 2 / 3, Color(255, 90, 60, 0), 1.9f);
      }
    }
  }
  // เครื่องหมายปกปิดข้อมูลที่ยังไม่ได้ใช้จริง กรอบของลิงก์ (เมื่อใช้เครื่องมือลิงก์) และกรอบที่กำลังลาก
  {
    Graphics g(dc);
    Pen red(Color(255, 220, 38, 38), 1.5f), blue(Color(255, 37, 99, 235), 1.5f);
    for (auto& m : A.redacts) {
      RECT pr = PageRect(m.page);
      if (pr.bottom < A.rcView.top || pr.top > A.rcView.bottom) continue;
      RECT r = DevRect(m.page, m.l, m.b, m.r, m.t);
      FillAlpha(dc, r, Color(150, 0, 0, 0));
      g.DrawRectangle(&red, (INT)r.left, (INT)r.top, (INT)(r.right - r.left), (INT)(r.bottom - r.top));
    }
    if (A.tool == T_LINK) for (int i = 0; i < (int)A.top.size(); i++) {
      RECT pr = PageRect(i);
      if (pr.bottom < A.rcView.top || pr.top > A.rcView.bottom) continue;
      FPDF_PAGE p = A.pdf.Page(i);
      int start = 0; FPDF_LINK lk = nullptr;
      while (p && FPDFLink_Enumerate(p, &start, &lk)) {
        FS_RECTF q;
        if (!FPDFLink_GetAnnotRect(lk, &q)) continue;
        RECT r = DevRect(i, q.left, q.bottom, q.right, q.top);
        FillAlpha(dc, r, Color(40, 37, 99, 235));
        g.DrawRectangle(&blue, (INT)r.left, (INT)r.top, (INT)(r.right - r.left), (INT)(r.bottom - r.top));
      }
    }
    if (A.drag == D_RECT) {
      RECT r{min(A.dragStart.x, A.dragNow.x), min(A.dragStart.y, A.dragNow.y), max(A.dragStart.x, A.dragNow.x), max(A.dragStart.y, A.dragNow.y)};
      if (A.tool == T_REDACT) FillAlpha(dc, r, Color(110, 0, 0, 0));
      g.DrawRectangle(A.tool == T_REDACT ? &red : &blue, (INT)r.left, (INT)r.top, (INT)(r.right - r.left), (INT)(r.bottom - r.top));
    }
  }
  // search matches
  for (size_t m = 0; m < A.matches.size(); m++) {
    const Match& mt = A.matches[m];
    RECT pr = PageRect(mt.page);
    if (pr.bottom < A.rcView.top || pr.top > A.rcView.bottom) continue;
    for (auto& q : mt.rects) FillAlpha(dc, DevRect(mt.page, q.left, q.bottom, q.right, q.top), (int)m == A.matchCur ? Color(120, 255, 140, 0) : Color(90, 255, 225, 0));
  }
  // text selection
  if (A.selPage >= 0 && A.selA >= 0 && A.selB >= 0 && A.vis[A.selPage]) {
    for (auto& r : SelectionRects(A.selPage, A.selA, A.selB)) FillAlpha(dc, r, A.tool == T_HIGHLIGHT ? Color(110, 255, 225, 0) : Color(90, 60, 120, 240));
  }
  // ink in progress
  if (A.drag == D_INK && A.ink.size() > 1) {
    Graphics g(dc); g.SetSmoothingMode(SmoothingModeAntiAlias);
    Pen pen(C(PALETTE[A.colorIdx]), (REAL)max(1.0, A.thick * A.scale));
    pen.SetLineJoin(LineJoinRound); pen.SetStartCap(LineCapRound); pen.SetEndCap(LineCapRound);
    std::vector<Point> pts; for (auto& p : A.ink) pts.push_back(Point(p.x, p.y));
    g.DrawLines(&pen, pts.data(), (INT)pts.size());
  }
  // selected object frame
  bool selAdded = A.selIdx >= 0 && A.selIdx < (int)A.added.size() && A.vis[A.added[A.selIdx].page];
  bool selBox = !selAdded && A.hasBox && A.tool == T_EDIT && A.selBoxPage < (int)A.vis.size() && A.vis[A.selBoxPage];   // วัตถุเดิมของ PDF ที่เลือกอยู่
  if (selAdded || selBox) {
    RECT r = selBox ? DevRect(A.selBoxPage, A.selBox.l, A.selBox.b, A.selBox.r, A.selBox.t) : (A.drag == D_MOVE || A.drag == D_RESIZE) ? A.dragRect : SelRect();
    Graphics g(dc);
    Color blue(255, 37, 99, 235);
    Pen pen(blue, 1.0f);
    RECT o{r.left - 3, r.top - 3, r.right + 3, r.bottom + 3};
    g.DrawRectangle(&pen, (INT)o.left, (INT)o.top, (INT)(o.right - o.left), (INT)(o.bottom - o.top));
    // จุดจับ 8 จุดรอบวัตถุ (ลากจุดมุมขวาล่างเพื่อย่อขยาย)
    SolidBrush hb(blue), wb(Color(255, 255, 255, 255));
    int hs = S(3), xs[3] = {(int)o.left, (int)(o.left + o.right) / 2, (int)o.right}, ys[3] = {(int)o.top, (int)(o.top + o.bottom) / 2, (int)o.bottom};
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) {
      if (i == 1 && j == 1) continue;
      bool corner = i == 2 && j == 2;
      int k = corner ? hs + S(2) : hs;
      g.FillRectangle(&wb, xs[i] - k - 1, ys[j] - k - 1, 2 * k + 2, 2 * k + 2);
      g.FillRectangle(&hb, xs[i] - k, ys[j] - k, 2 * k, 2 * k);
    }
  }
  // กรอบของกล่องพิมพ์ข้อความที่กำลังใช้งาน
  if (A.te.on) {
    RECT er; GetWindowRect(A.hText, &er); MapWindowPoints(nullptr, A.hwnd, (POINT*)&er, 2);
    Graphics g(dc);
    Pen pen(Color(255, 37, 99, 235), 1.0f);
    g.DrawRectangle(&pen, (INT)er.left - 3, (INT)er.top - 3, (INT)(er.right - er.left + 5), (INT)(er.bottom - er.top + 5));
  }
  SelectClipRgn(dc, nullptr);
  DeleteObject(clip);
  A.sbV.Draw(dc); A.sbH.Draw(dc);
  if (!A.toast.empty()) {
    int w = TextW(dc, A.toast) + S(32), cx = (A.rcView.left + A.rcView.right) / 2;
    RECT t{cx - w / 2, A.rcView.bottom - S(60), cx + w / 2, A.rcView.bottom - S(28)};
    FillRound(dc, t, S(8), g_dark ? Color(240, 70, 74, 84) : Color(235, 35, 42, 54));
    Text(dc, A.toast, t, RGB(255, 255, 255), DT_CENTER);
  }
}

// ---------- แผง Bookmarks (สารบัญที่ฝังมาในไฟล์ PDF) ----------
/** ตัดจุดไข่ปลานำสายตาและเลขหน้าท้ายบรรทัดออกจากหัวข้อสารบัญ; printed = เลขหน้าที่พิมพ์ไว้ท้ายบรรทัด (-1 = ไม่มี) */
static std::wstring TocTitle(std::wstring s, int* printed = nullptr) {
  for (auto& c : s) if (c == L'\r' || c == L'\n' || c == L'\t' || c == 0xFFFE || c == 0xFFFF) c = L' ';
  if (printed) {
    *printed = -1;
    size_t e = s.size(); while (e > 0 && s[e - 1] == L' ') e--;
    size_t b = e; while (b > 0 && iswdigit(s[b - 1])) b--;
    if (b < e && e - b <= 4) *printed = _wtoi(s.substr(b, e - b).c_str());
  }
  size_t cut = std::wstring::npos;
  for (size_t i = 0; i + 2 < s.size() && cut == std::wstring::npos; i++) {
    if ((s[i] == L'.' && s[i + 1] == L'.' && s[i + 2] == L'.') || (s[i] == L'.' && s[i + 1] == L' ' && s[i + 2] == L'.') || s[i] == 0x2026) cut = i;
  }
  if (cut == std::wstring::npos && !s.empty() && s.back() == 0x2026) cut = s.size() - 1;
  if (cut != std::wstring::npos) s = s.substr(0, cut);
  while (!s.empty() && (s.back() == L' ' || s.back() == L'.')) s.pop_back();
  size_t st = 0; while (st < s.size() && s[st] == L' ') st++;
  return s.substr(st);
}
/** ระดับของหัวข้อจากเลขนำหน้า: "1.2" = ระดับ 1, "1.2.3" = ระดับ 2, ไม่มีเลขนำ (เช่น บทที่ 1) = ระดับ 0 */
static int TocLevel(const std::wstring& t) {
  int dots = 0; bool digit = false;
  for (size_t j = 0; j < t.size() && (iswdigit(t[j]) || t[j] == L'.'); j++) {
    if (t[j] == L'.' && j + 1 < t.size() && iswdigit(t[j + 1])) dots++;
    if (iswdigit(t[j])) digit = true;
  }
  return digit ? min(dots, 4) : 0;
}
/** เอกสารที่ไม่มี bookmark ฝังมา: อ่านหน้าสารบัญในช่วงต้นของเอกสารแล้วสร้างรายการให้
    วิธีที่ 1 ใช้ลิงก์ของสารบัญ (รู้หน้าปลายทางแน่นอน) วิธีที่ 2 อ่านบรรทัดที่มีจุดไข่ปลาและเลขหน้า แล้วหาว่าเลขหน้าที่พิมพ์ตรงกับหน้าที่เท่าไรของไฟล์ */
static void BookmarksFromToc() {
  struct Ent { std::wstring title; int page; bool hasY; double y; int printed; };
  std::vector<Ent> ents;
  int n = A.pdf.Count(), scan = min(n, 30), lastToc = -1;
  WaitCursor wc;
  for (int i = 0; i < scan; i++) {  // วิธีที่ 1: ลิงก์
    FPDF_PAGE p = A.pdf.Page(i); FPDF_TEXTPAGE tp = A.pdf.Text(i);
    if (!p || !tp) continue;
    struct Row { float top; Ent e; };
    std::vector<Row> rows;
    int start = 0; FPDF_LINK lk = nullptr;
    while (FPDFLink_Enumerate(p, &start, &lk) && rows.size() < 400) {
      FPDF_DEST d = FPDFLink_GetDest(A.pdf.doc, lk);
      if (!d) { FPDF_ACTION a = FPDFLink_GetAction(lk); if (a && FPDFAction_GetType(a) == PDFACTION_GOTO) d = FPDFAction_GetDest(A.pdf.doc, a); }
      FS_RECTF r;
      if (!d || !FPDFLink_GetAnnotRect(lk, &r)) continue;
      int target = FPDFDest_GetDestPageIndex(A.pdf.doc, d);
      if (target < 0 || target >= n) continue;
      wchar_t buf[400] = L"";
      int got = FPDFText_GetBoundedText(tp, r.left - 1, max(r.top, r.bottom) + 1, r.right + 1, min(r.top, r.bottom) - 1, (unsigned short*)buf, 399);
      buf[max(0, min(got, 399))] = 0;
      Ent e{TocTitle(buf), target, false, 0, -1};
      if (e.title.size() < 2) continue;
      bool digits = true; for (wchar_t c : e.title) if (!iswdigit(c)) digits = false;
      if (digits) continue;   // ลิงก์ที่ครอบเฉพาะเลขหน้า
      FPDF_BOOL hx = 0, hy = 0, hz = 0; FS_FLOAT fx = 0, fy = 0, fz = 0;
      if (FPDFDest_GetLocationInPage(d, &hx, &hy, &hz, &fx, &fy, &fz) && hy) { e.hasY = true; e.y = fy; }
      float top = max(r.top, r.bottom); bool dup = false;
      for (auto& q : rows) if (fabs(q.top - top) < 3) dup = true;   // หนึ่งบรรทัดอาจมีหลายลิงก์
      if (!dup) rows.push_back({top, e});
    }
    if (rows.size() < 4) continue;   // ไม่ใช่หน้าสารบัญ
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.top > b.top; });
    for (auto& q : rows) ents.push_back(q.e);
    lastToc = i;
  }
  if (ents.empty()) {  // วิธีที่ 2: ข้อความของหน้าสารบัญ
    for (int i = 0; i < scan; i++) {
      FPDF_TEXTPAGE tp = A.pdf.Text(i);
      int cnt = tp ? FPDFText_CountChars(tp) : 0;
      if (cnt < 40) continue;
      std::vector<unsigned short> buf(cnt + 1, 0);
      FPDFText_GetText(tp, 0, cnt, buf.data());
      std::wstring all((const wchar_t*)buf.data());
      std::vector<Ent> pe;
      for (size_t pos = 0; pos < all.size();) {
        size_t e = all.find_first_of(L"\r\n", pos);
        std::wstring line = all.substr(pos, e == std::wstring::npos ? std::wstring::npos : e - pos);
        pos = e == std::wstring::npos ? all.size() : e + 1;
        if (line.find(L"....") == std::wstring::npos && line.find(L". . .") == std::wstring::npos && line.find(L'\x2026') == std::wstring::npos) continue;
        int printed = -1; std::wstring title = TocTitle(line, &printed);
        if (printed >= 1 && title.size() >= 2) pe.push_back(Ent{title, -1, false, 0, printed});
      }
      if (pe.size() < 4) continue;
      ents.insert(ents.end(), pe.begin(), pe.end());
      lastToc = i;
    }
    if (ents.empty()) return;
    // เลขหน้าที่พิมพ์ในสารบัญมักไม่ตรงกับลำดับหน้าของไฟล์ (มีปกและสารบัญนำหน้า): หาส่วนต่างจากหัวข้อแรก ๆ ที่พบในเนื้อหา
    std::map<int, int> votes;
    for (size_t k = 0; k < ents.size() && k < 8; k++) {
      for (int pg = lastToc + 1; pg < min(n, lastToc + 1 + ents[k].printed + 40); pg++) {
        bool had = A.pdf.texts[pg] != nullptr;
        FPDF_TEXTPAGE tp = A.pdf.Text(pg);
        bool found = false;
        if (tp) { if (FPDF_SCHHANDLE h = FPDFText_FindStart(tp, (FPDF_WIDESTRING)ents[k].title.c_str(), 0, 0)) { found = FPDFText_FindNext(h); FPDFText_FindClose(h); } }
        if (!had) A.pdf.DropText(pg);
        if (found) { votes[pg - ents[k].printed]++; break; }
      }
    }
    int offset = lastToc + 1 - ents[0].printed, best = 0;
    for (auto& v : votes) if (v.second > best) { best = v.second; offset = v.first; }
    for (auto& e : ents) e.page = min(n - 1, max(0, e.printed + offset));
  }
  for (int i = 0; i < scan; i++) if (i != A.curPage) A.pdf.DropText(i);
  int minLevel = 9;
  for (auto& e : ents) minLevel = min(minLevel, TocLevel(e.title));
  std::vector<int> last;   // รายการล่าสุดของแต่ละระดับ ใช้หาหัวข้อแม่
  for (auto& e : ents) {
    BmItem it; it.title = e.title; it.page = e.page; it.hasY = e.hasY; it.y = e.y;
    it.level = min(TocLevel(e.title) - minLevel, (int)last.size());
    last.resize(it.level + 1); last[it.level] = (int)A.bms.size();
    it.parent = it.level > 0 ? last[it.level - 1] : -1;
    if (it.parent >= 0) A.bms[it.parent].kids = true;
    A.bms.push_back(it);
  }
  A.bmAuto = true;
}
static void LoadBookmarks() {
  A.bms.clear(); A.bmLoaded = true; A.bmAuto = false;
  if (!A.pdf.IsOpen()) return;
  std::function<void(FPDF_BOOKMARK, int, int)> walk = [&](FPDF_BOOKMARK parent, int level, int parentIdx) {
    for (FPDF_BOOKMARK b = FPDFBookmark_GetFirstChild(A.pdf.doc, parent); b && A.bms.size() < 5000; b = FPDFBookmark_GetNextSibling(A.pdf.doc, b)) {
      BmItem it; it.level = level; it.parent = parentIdx;
      unsigned long n = FPDFBookmark_GetTitle(b, nullptr, 0);
      if (n > 2) { std::vector<wchar_t> buf(n / 2 + 1, 0); FPDFBookmark_GetTitle(b, buf.data(), n); it.title = buf.data(); }
      FPDF_DEST d = FPDFBookmark_GetDest(A.pdf.doc, b);
      if (!d) { FPDF_ACTION a = FPDFBookmark_GetAction(b); if (a && FPDFAction_GetType(a) == PDFACTION_GOTO) d = FPDFAction_GetDest(A.pdf.doc, a); }
      if (d) {
        it.page = FPDFDest_GetDestPageIndex(A.pdf.doc, d);
        FPDF_BOOL hx = 0, hy = 0, hz = 0; FS_FLOAT fx = 0, fy = 0, fz = 0;
        if (FPDFDest_GetLocationInPage(d, &hx, &hy, &hz, &fx, &fy, &fz) && hy) { it.hasY = true; it.y = fy; }
      }
      int idx = (int)A.bms.size();
      A.bms.push_back(it);
      if (level < 12) walk(b, level + 1, idx);
      A.bms[idx].kids = (int)A.bms.size() > idx + 1 && A.bms[idx + 1].parent == idx;
    }
  };
  walk(nullptr, 0, -1);
  if (A.bms.empty()) BookmarksFromToc();   // ไฟล์ไม่มี bookmark ฝังมา: สร้างจากหน้าสารบัญของเอกสารแทน
}
/** รายการที่มองเห็น (หัวข้อแม่ทุกระดับถูกกางอยู่) เป็นดัชนีใน A.bms */
static std::vector<int> BmRows() {
  if (!A.bmLoaded) LoadBookmarks();
  std::vector<int> v;
  for (int i = 0; i < (int)A.bms.size(); i++) {
    bool vis = true;
    for (int p = A.bms[i].parent; p >= 0 && vis; p = A.bms[p].parent) if (!A.bms[p].open) vis = false;
    if (vis) v.push_back(i);
  }
  return v;
}
static void PaintBookmarks(HDC dc) {
  FillRc(dc, A.rcSide, PANEL);
  std::vector<int> rows = BmRows();
  int rh = S(30), top = A.rcSide.top + S(46);
  RECT body{A.rcSide.left, top, A.rcSide.right, A.rcSide.bottom};
  HRGN clip = CreateRectRgnIndirect(&body);
  SelectClipRgn(dc, clip);
  int cur = -1;   // หัวข้อที่กำลังอ่านอยู่ = หัวข้อสุดท้ายที่ชี้ไปหน้าปัจจุบันหรือก่อนหน้า
  int probe = A.scrollY + S(40);   // ตำแหน่งใกล้ขอบบนของจอ: หัวข้อที่อยู่เหนือจุดนี้ถือว่าอ่านถึงแล้ว
  for (int i = 0; i < (int)rows.size(); i++) {
    const BmItem& b = A.bms[rows[i]];
    if (b.page < 0 || b.page >= (int)A.top.size()) continue;
    int docY = A.top[b.page] + (b.hasY && b.page < (int)A.hpt.size() ? (int)((A.hpt[b.page] - b.y) * A.scale) : 0);
    if (A.continuous ? docY <= probe : b.page <= A.curPage) cur = i;
  }
  if (rows.empty()) { RECT e{A.rcSide.left + S(14), top + S(6), A.rcSide.right - S(14), top + S(30)}; Text(dc, T(L"เอกสารนี้ไม่มี bookmark"), e, MUTED); }
  for (int i = 0; i < (int)rows.size(); i++) {
    int y = top + i * rh - A.sideScroll;
    if (y + rh < top || y > A.rcSide.bottom) continue;
    const BmItem& it = A.bms[rows[i]];
    int x = A.rcSide.left + S(10) + it.level * S(14);
    if (i == cur) { RECT hr{A.rcSide.left + S(6), y + 1, A.rcSide.right - S(14), y + rh - 1}; FillRound(dc, hr, S(5), C(ACCENT_SOFT)); }
    if (it.kids) DrawIcon(dc, it.open ? "down" : "chev", x, y + (rh - S(12)) / 2, S(12), C(MUTED), 2.2f);
    RECT tr{x + S(18), y, A.rcSide.right - S(16), y + rh};
    Text(dc, it.title, tr, i == cur ? ACCENT : TEXT, DT_LEFT, it.level == 0 ? g_fontBold : nullptr);
  }
  SelectClipRgn(dc, nullptr);
  DeleteObject(clip);
  RECT head{A.rcSide.left + S(14), A.rcSide.top + S(8), A.rcSide.right - S(10), A.rcSide.top + S(40)};
  Text(dc, T(L"Bookmarks"), head, TEXT, DT_LEFT, g_fontTitle);
  if (A.bmAuto) { RECT nr{A.rcSide.left + S(128), A.rcSide.top + S(12), A.rcSide.right - S(46), A.rcSide.top + S(38)}; Text(dc, T(L"จากหน้าสารบัญ"), nr, MUTED, DT_LEFT, g_fontSmall); }
  DrawIcon(dc, "add", A.rcSide.right - S(40), A.rcSide.top + S(15), S(18), C(A.locked ? MUTED : ACCENT), 2.0f);   // เพิ่ม bookmark ของหน้าที่กำลังดู
  RECT ln{A.rcSide.left, A.rcSide.top, A.rcSide.left + 1, A.rcSide.bottom};
  FillRc(dc, ln, LINE);
  A.sbS.Draw(dc);
}
/** คลิกในแผง Bookmarks: ลูกศรหน้าหัวข้อ = กางหรือพับ, ตัวหัวข้อ = ไปยังหน้าปลายทาง */
static void BookmarkClick(POINT pt) {
  std::vector<int> rows = BmRows();
  int top = A.rcSide.top + S(46), i = (pt.y - top + A.sideScroll) / S(30);
  if (pt.y < top && pt.x >= A.rcSide.right - S(48)) { A.bmSel = -1; Command(C_BM_ADD); return; }   // ปุ่มบวกที่หัวแผง
  if (pt.y < top || i < 0 || i >= (int)rows.size()) return;
  BmItem& it = A.bms[rows[i]];
  int x = A.rcSide.left + S(10) + it.level * S(14);
  if (it.kids && (pt.x < x + S(18) || it.page < 0)) { it.open = !it.open; Layout(); Redraw(); return; }
  if (it.page < 0 || it.page >= A.pdf.Count()) return;
  A.navBack.push_back({A.curPage, A.scrollY});
  if (A.organize) A.organize = false;
  GoPage(it.page);
  if (A.continuous && it.hasY) { double wpt, hpt; A.pdf.PageSize(it.page, wpt, hpt); ScrollTo(A.scrollX, A.top[it.page] + (int)((hpt - it.y) * A.scale) - S(16)); }
  Layout(); Redraw();
}

static void PaintSide(HDC dc) {
  if (A.rcSide.right <= A.rcSide.left) return;
  if (A.sideMode == 1) { PaintBookmarks(dc); return; }
  FillRc(dc, A.rcSide, PANEL);
  HRGN clip = CreateRectRgnIndirect(&A.rcSide);
  SelectClipRgn(dc, clip);
  HDC mem = CreateCompatibleDC(dc);
  int tw = S(120), x = A.rcSide.left + (A.rcSide.right - A.rcSide.left - S(12) - tw) / 2;
  if (A.thumbs.size() > 400) { for (auto& t : A.thumbs) DeleteObject(t.second); A.thumbs.clear(); }
  for (int i = 0; i < (int)A.thTop.size(); i++) {
    int y = A.rcSide.top + A.thTop[i] - A.sideScroll;
    if (y + A.thH[i] + S(20) < A.rcSide.top || y > A.rcSide.bottom) continue;
    RECT r{x, y, x + tw, y + A.thH[i]};
    bool cur = i == A.curPage;
    RECT o{r.left - (cur ? 3 : 1), r.top - (cur ? 3 : 1), r.right + (cur ? 3 : 1), r.bottom + (cur ? 3 : 1)};
    FillRc(dc, o, cur ? ACCENT : LINE);
    HBITMAP& bmp = A.thumbs[i];
    if (!bmp) bmp = RenderPage(i, tw, A.thH[i]);
    if (bmp) { HGDIOBJ old = SelectObject(mem, bmp); BitBlt(dc, r.left, r.top, tw, A.thH[i], mem, 0, 0, SRCCOPY); SelectObject(mem, old); }
    RECT lb{r.left, r.bottom + S(2), r.right, r.bottom + S(20)};
    Text(dc, std::to_wstring(i + 1), lb, cur ? ACCENT : MUTED, DT_CENTER, cur ? g_fontBold : g_fontSmall);
  }
  DeleteDC(mem);
  SelectClipRgn(dc, nullptr);
  DeleteObject(clip);
  RECT ln{A.rcSide.left, A.rcSide.top, A.rcSide.left + 1, A.rcSide.bottom};
  FillRc(dc, ln, LINE);
  A.sbS.Draw(dc);
}

static void Paint(HDC dc) {
  RECT cr; GetClientRect(A.hwnd, &cr);
  if (A.fullscreen && A.pdf.IsOpen()) {  // เต็มจอ: มีแต่หน้าเอกสาร กับเลขหน้าจาง ๆ ที่มุมขวาล่าง
    PaintView(dc);
    std::wstring pg = std::to_wstring(A.curPage + 1) + L" / " + std::to_wstring(A.pdf.Count());
    RECT pr{cr.right - S(140), cr.bottom - S(34), cr.right - S(14), cr.bottom - S(8)};
    if (g_fsPageNo) Text(dc, pg, pr, RGB(120, 124, 132), DT_RIGHT);
    return;
  }
  int r1 = S(38);
  Color bd = C(LINE);
  PaintView(dc);
  if (A.rcFloat.right > A.rcFloat.left) FillRound(dc, A.rcFloat, S(8), C(BAR), &bd);
  if (A.rcZoom.right > A.rcZoom.left) {
    FillRc(dc, A.rcStatus, BAR);   // แถบสถานะ
    RECT sl{0, A.rcStatus.top, cr.right, A.rcStatus.top + 1}; FillRc(dc, sl, LINE);
    std::wstring pg = std::wstring(T(L"หน้า ")) + std::to_wstring(A.curPage + 1) + L" / " + std::to_wstring(A.pdf.Count());   // วาดตรงนี้เพื่อให้เปลี่ยนตามการเลื่อนทันที
    RECT pr{S(14), A.rcStatus.top, S(260), A.rcStatus.bottom};
    Text(dc, pg, pr, MUTED);
    int cy = (A.rcZTrack.top + A.rcZTrack.bottom) / 2, mid = (A.rcZTrack.left + A.rcZTrack.right) / 2;
    RECT line{A.rcZTrack.left, cy - 1, A.rcZTrack.right, cy + 1}; FillRc(dc, line, g_dark ? RGB(110, 114, 124) : RGB(170, 175, 186));
    RECT tick{mid - 1, cy - S(5), mid + 1, cy + S(5)}; FillRc(dc, tick, g_dark ? RGB(110, 114, 124) : RGB(170, 175, 186));
    int tx = A.rcZTrack.left + (int)((A.organize ? (double)(A.orgW - S(90)) / S(290) : SliderPos(A.scale * 72.0 / g_dpi * 100)) * (A.rcZTrack.right - A.rcZTrack.left));
    RECT thumb{tx - S(4), cy - S(9), tx + S(5), cy + S(9)};
    FillRound(dc, thumb, S(3), C(A.drag == D_ZOOM ? ACCENT_HOT : ACCENT));
  }
  PaintSide(dc);
  FillRc(dc, A.rcRail, BAR);
  RECT rlLine{A.rcRail.left, A.rcRail.top, A.rcRail.left + 1, A.rcRail.bottom}; FillRc(dc, rlLine, LINE);
  if (A.showPane) {
    FillRc(dc, A.rcPane, BAR);
    RECT ln{A.rcPane.right - 1, A.rcPane.top, A.rcPane.right, A.rcPane.bottom}; FillRc(dc, ln, LINE);
    HRGN clip = CreateRectRgnIndirect(&A.rcPaneBody);
    SelectClipRgn(dc, clip);
    for (int i = 0; i < (int)A.btns.size(); i++) if (A.btns[i].zone == 1) DrawBtn(dc, A.btns[i], i == A.hot, i == A.down);
    SelectClipRgn(dc, nullptr);
    DeleteObject(clip);
    A.sbP.Draw(dc);
  }
  // แถบบน 2 แถว
  {  // แถบแท็บ: ไล่สีอ่อน ๆ จากสีพื้นไปหาสีเน้นของโปรแกรมทางขวา
    Graphics g(dc);
    COLORREF tint = g_dark ? RGB(46, 42, 78) : RGB(206, 212, 246);
    LinearGradientBrush br(Point(0, 0), Point(max(1L, cr.right), 0), C(TABBAR), C(tint));
    g.FillRectangle(&br, 0, 0, (INT)cr.right, r1);
  }
  RECT t2{0, r1, cr.right, A.rcTop.bottom}; FillRc(dc, t2, BAR);
  RECT l2{0, A.rcTop.bottom - 1, cr.right, A.rcTop.bottom}; FillRc(dc, l2, LINE);
  if (A.rcOpt.bottom > A.rcOpt.top) {  // แถบตัวเลือกเครื่องมือ (สีม่วงอ่อน) หรือแถบลายเซ็นดิจิทัล (สีทอง)
    bool gold = A.pdf.IsOpen() && A.locked;
    FillRc(dc, A.rcOpt, gold ? Gold(1) : ACCENT_SOFT);
    RECT l3{0, A.rcOpt.bottom - 1, cr.right, A.rcOpt.bottom}; FillRc(dc, l3, gold ? Gold(2) : ACCENT_LINE);
  }
  // กรอบช่องเลขหน้า / ค้นหา
  FillRound(dc, A.rcPageBox, S(4), C(SURFACE), &bd);
  if (!A.pageEditing && A.pdf.IsOpen()) Text(dc, std::to_wstring(A.curPage + 1), A.rcPageBox, TEXT, DT_CENTER);
  FillRound(dc, A.rcFind, S(6), C(SURFACE), &bd);
  DrawIcon(dc, "search", A.rcFind.left + S(8), A.rcFind.top + (A.rcFind.bottom - A.rcFind.top - S(16)) / 2, S(16), C(MUTED));
  for (int i = 0; i < (int)A.btns.size(); i++) if (A.btns[i].zone == 0) DrawBtn(dc, A.btns[i], i == A.hot, i == A.down);
  // เอาเมาส์ชี้ comment บนหน้า: แสดงผู้เขียน วันที่ และข้อความ
  if (!A.noteTip.empty() && A.hot < 0) {
    HGDIOBJ of = SelectObject(dc, g_font);
    RECT m{0, 0, S(300), 0};
    DrawTextW(dc, A.noteTip.c_str(), -1, &m, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    RECT t{A.noteTipAt.x + S(14), A.noteTipAt.y + S(18), A.noteTipAt.x + S(14) + m.right + S(20), A.noteTipAt.y + S(18) + m.bottom + S(14)};
    if (t.right > cr.right - S(8)) OffsetRect(&t, cr.right - S(8) - t.right, 0);
    if (t.bottom > cr.bottom - S(8)) OffsetRect(&t, 0, A.noteTipAt.y - S(10) - t.bottom);
    Color nb(255, 200, 150, 30);
    FillRound(dc, t, S(6), Color(255, 255, 247, 205), &nb);
    RECT tx{t.left + S(10), t.top + S(7), t.right - S(10), t.bottom - S(7)};
    SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(50, 40, 10));
    DrawTextW(dc, A.noteTip.c_str(), -1, &tx, DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, of);
  }
  // tooltip ของปุ่มที่มีแต่ไอคอน
  if (A.tipOn && A.hot >= 0 && A.hot < (int)A.btns.size()) {
    const Btn& b = A.btns[A.hot];
    const wchar_t* tip = TipFor(b.cmd);
    if (tip) {
      int w = TextW(dc, tip) + S(18), h = S(26);
      RECT t;
      if (b.rc.left >= A.rcRail.left) t = RECT{b.rc.left - S(8) - w, (b.rc.top + b.rc.bottom - h) / 2, b.rc.left - S(8), 0};          // รางขวา: แสดงทางซ้าย
      else if (PtInRect(&A.rcFloat, POINT{b.rc.left, b.rc.top})) t = RECT{b.rc.right + S(10), (b.rc.top + b.rc.bottom - h) / 2, b.rc.right + S(10) + w, 0};  // แถบลอย: ทางขวา
      else { int cx = (b.rc.left + b.rc.right) / 2; t = RECT{cx - w / 2, b.rc.bottom + S(6), cx + w / 2, 0}; }                       // อื่น ๆ: ด้านล่าง
      if (t.right > cr.right - S(4)) OffsetRect(&t, cr.right - S(4) - t.right, 0);
      if (t.left < S(4)) OffsetRect(&t, S(4) - t.left, 0);
      t.bottom = t.top + h;
      Color tb = C(g_dark ? RGB(90, 94, 104) : RGB(60, 66, 80));
      FillRound(dc, t, S(5), g_dark ? Color(255, 58, 61, 68) : Color(255, 40, 45, 56), &tb);
      Text(dc, tip, t, RGB(255, 255, 255), DT_CENTER);
    }
  }
}

// ---------- editing ----------
static void PageChanged(int page) {
  A.pdf.Commit(page);
  ClearCache(page);
  A.objCache.erase(page); A.noteCache.erase(page);
  SetDirty(true);
  Redraw();
}
// ---------- undo ----------
/** เลขลำดับของการกระทำปัจจุบัน: ระหว่าง BeginAction/EndAction ทุกรายการใช้เลขเดียวกัน จึงเลิกทำได้ในครั้งเดียว */
static int ActionSeq() { return A.holdSeq ? A.holdSeq : ++A.undoSeq; }
static void BeginAction() { A.holdSeq = ++A.undoSeq; }
static void EndAction() { A.holdSeq = 0; }
static void NoteAdd(int group, int page) {
  if (!A.undo.empty() && A.undo.back().type == 0 && A.undo.back().group == group) return;   // กลุ่มเดียวกันที่เพิ่มต่อเนื่อง = รายการเดียว
  UndoOp op; op.type = 0; op.seq = ActionSeq(); op.group = group; op.page = page;
  A.undo.push_back(op);
}
static void AddObj(int page, FPDF_PAGEOBJECT obj, int group) {
  FPDFPage_InsertObject(A.pdf.Page(page), obj);
  A.added.push_back({page, obj, group});
  NoteAdd(group, page);
}
/** เก็บสำเนาเอกสารไว้ก่อนการจัดการหน้า เพื่อให้ Ctrl+Z ย้อนกลับได้. จำกัดจำนวนและหน่วยความจำรวม (30 ขั้น หรือ 400 MB) */
static void PushDocUndo() {
  if (!A.pdf.IsOpen()) return;
  MemWriter w;
  if (!FPDF_SaveAsCopy(A.pdf.doc, &w, 0)) return;
  DocSnap s; s.bytes = std::move(w.data); s.curPage = A.curPage; s.sel = A.orgSel; s.pw = A.password;
  A.docUndo.push_back(std::move(s));
  size_t total = 0;
  for (auto& d : A.docUndo) total += d.bytes.size();
  while (A.docUndo.size() > 1 && (A.docUndo.size() > 30 || total > 400u * 1024 * 1024)) { total -= A.docUndo.front().bytes.size(); A.docUndo.erase(A.docUndo.begin()); }
}
/** ย้อนการจัดการหน้าล่าสุด: โหลดเอกสารกลับจากสำเนาที่เก็บไว้ */
static void UndoDoc() {
  DocSnap s = std::move(A.docUndo.back());
  A.docUndo.pop_back();
  WaitCursor wc;
  if (!A.pdf.Load(std::move(s.bytes), s.pw.empty() ? nullptr : s.pw.c_str())) { Error(T(L"เลิกทำไม่สำเร็จ")); return; }
  A.password = s.pw;
  bool org = A.organize;
  DocChanged(true);
  A.organize = org; A.orgSel = s.sel;
  A.curPage = min(max(0, s.curPage), A.pdf.Count() - 1);
  SetDirty(true);
  if (!org) GoPage(A.curPage);
  Layout(); Redraw();
}
/** เลิกทำการกระทำล่าสุด: การเพิ่ม การย้าย การย่อขยาย การลบ และการแก้ข้อความ; ถ้าไม่มีแล้วจึงย้อนการจัดการหน้า */
static void Undo() {
  if (A.undo.empty()) { if (!A.docUndo.empty()) UndoDoc(); return; }
  int seq = A.undo.back().seq;
  std::set<int> touched;
  while (!A.undo.empty() && A.undo.back().seq == seq) {
    UndoOp op = A.undo.back(); A.undo.pop_back();
    if (op.type == 0) {         // เพิ่ม: เอาออก และเปิดให้เห็นเนื้อหาเดิมที่ถูกปิดทับไว้
      for (size_t i = A.added.size(); i-- > 0;) {
        if (A.added[i].group != op.group) continue;
        if (FPDFPage_RemoveObject(A.pdf.Page(A.added[i].page), A.added[i].obj)) FPDFPageObj_Destroy(A.added[i].obj);
        touched.insert(A.added[i].page);
        A.added.erase(A.added.begin() + i);
      }
      for (FPDF_PAGEOBJECT o : op.unhide) A.hidden.erase(o);
      touched.insert(op.page);
    } else if (op.type == 1) {  // ย้ายหรือย่อขยาย: ใช้เมทริกซ์ย้อนกลับ
      for (auto& a : A.added) if (a.group == op.group && a.page == op.page) FPDFPageObj_Transform(a.obj, op.m[0], op.m[1], op.m[2], op.m[3], op.m[4], op.m[5]);
      touched.insert(op.page);
    } else {                    // ลบ: ใส่ของที่ลบกลับคืน
      for (auto& a : op.objs) { FPDFPage_InsertObject(A.pdf.Page(a.page), a.obj); A.added.push_back(a); touched.insert(a.page); }
    }
  }
  A.selIdx = -1; A.hasBox = false;
  for (int p : touched) PageChanged(p);
  Layout();
}
/** เอาทุกชิ้นของกลุ่มออกจากหน้า โดยเก็บไว้ในรายการเลิกทำเพื่อใส่คืนได้ */
static void RemoveGroup(int group, int page) {
  UndoOp op; op.type = 2; op.seq = ActionSeq(); op.group = group; op.page = page;
  for (size_t i = 0; i < A.added.size();) {
    if (A.added[i].group != group || A.added[i].page != page) { i++; continue; }
    FPDFPage_RemoveObject(A.pdf.Page(page), A.added[i].obj);
    op.objs.push_back(A.added[i]);
    A.added.erase(A.added.begin() + i);
  }
  if (!op.objs.empty()) A.undo.push_back(op);
}
static void CoverBox(int page, const ObjBox& box);
static void DeleteSelected() {
  if (A.hasBox && A.tool == T_EDIT) {  // ลบวัตถุเดิมของ PDF = ปิดทับด้วยสีพื้นหลัง
    A.hasBox = false;
    CoverBox(A.selBoxPage, A.selBox);
    return;
  }
  if (A.selIdx < 0 || A.selIdx >= (int)A.added.size()) return;
  Added a = A.added[A.selIdx];
  A.selIdx = -1;
  RemoveGroup(a.group, a.page);
  PageChanged(a.page);
}
// ---------- จัดบรรทัดข้อความ: ตัดคำไทยและอังกฤษ, จัดซ้าย กลาง ขวา เต็มแนว ----------
/** จุดที่ตัดขึ้นบรรทัดใหม่ได้ของแต่ละย่อหน้า ถามจาก Uniscribe (รู้จักขอบคำภาษาไทยจากพจนานุกรมของ Windows)
    โหลด usp10.dll ตอนใช้งาน เพราะ toolchain บางรุ่นไม่มี import library. คืน false ถ้าใช้ไม่ได้ (จะตัดที่ช่องว่างแทน) */
static bool SoftBreaks(const std::wstring& s, std::vector<char>& brk) {
  typedef HRESULT(WINAPI* ItemizeFn)(const WCHAR*, int, int, const SCRIPT_CONTROL*, const SCRIPT_STATE*, SCRIPT_ITEM*, int*);
  typedef HRESULT(WINAPI* BreakFn)(const WCHAR*, int, const SCRIPT_ANALYSIS*, SCRIPT_LOGATTR*);
  static HMODULE mod = LoadLibraryW(L"usp10.dll");
  static ItemizeFn itemize = mod ? (ItemizeFn)(void*)GetProcAddress(mod, "ScriptItemize") : nullptr;
  static BreakFn brkfn = mod ? (BreakFn)(void*)GetProcAddress(mod, "ScriptBreak") : nullptr;
  brk.assign(s.size(), 0);
  if (!itemize || !brkfn || s.empty()) return false;
  std::vector<SCRIPT_ITEM> items(s.size() + 2);
  int n = 0;
  if (FAILED(itemize(s.c_str(), (int)s.size(), (int)items.size() - 1, nullptr, nullptr, items.data(), &n))) return false;
  std::vector<SCRIPT_LOGATTR> la(s.size());
  for (int i = 0; i < n; i++) {
    int a = items[i].iCharPos, b = items[i + 1].iCharPos;
    if (b > a && FAILED(brkfn(s.c_str() + a, b - a, &items[i].a, la.data() + a))) return false;
  }
  for (size_t i = 1; i < s.size(); i++) brk[i] = la[i].fSoftBreak ? 1 : 0;   // brk[i] = ตัดก่อนตัวอักษรที่ i ได้
  return true;
}
struct TextLine { std::vector<std::wstring> segs; int width = 0; bool paraEnd = true; };
static int TextPx(HDC dc, const std::wstring& s) {
  SIZE sz{};
  if (!s.empty()) GetTextExtentPoint32W(dc, s.c_str(), (int)s.size(), &sz);
  return sz.cx;
}
static std::wstring TrimRight(std::wstring s) { while (!s.empty() && (s.back() == L' ' || s.back() == L'\t')) s.pop_back(); return s; }
/** แบ่งข้อความเป็นบรรทัดตามความกว้าง maxW (หน่วยของ dc; <= 0 = ไม่ตัด). แต่ละบรรทัดเก็บเป็นท่อนคำ เพื่อกระจายช่องว่างตอนจัดเต็มแนว */
static std::vector<TextLine> BreakLines(HDC dc, const std::wstring& text, int maxW) {
  std::vector<TextLine> lines;
  size_t pos = 0;
  while (pos <= text.size()) {
    size_t e = text.find(L'\n', pos);
    std::wstring para = text.substr(pos, e == std::wstring::npos ? std::wstring::npos : e - pos);
    while (!para.empty() && para.back() == L'\r') para.pop_back();
    std::vector<char> brk;
    if (!SoftBreaks(para, brk)) for (size_t i = 1; i < para.size(); i++) brk[i] = para[i - 1] == L' ' && para[i] != L' ';
    std::vector<std::wstring> words;
    size_t st = 0;
    for (size_t i = 1; i <= para.size(); i++) if (i == para.size() || brk[i]) { words.push_back(para.substr(st, i - st)); st = i; }
    TextLine cur;
    std::wstring joined;
    for (auto& w : words) {
      if (maxW > 0 && !cur.segs.empty() && TextPx(dc, TrimRight(joined + w)) > maxW) {
        cur.width = TextPx(dc, TrimRight(joined)); cur.paraEnd = false;
        lines.push_back(cur);
        cur = TextLine(); joined.clear();
      }
      cur.segs.push_back(w); joined += w;
    }
    cur.width = TextPx(dc, TrimRight(joined)); cur.paraEnd = true;
    lines.push_back(cur);
    if (e == std::wstring::npos) break;
    pos = e + 1;
  }
  return lines;
}

// ---------- แก้ไขเนื้อหาเดิมของ PDF โดยไม่แตะเนื้อหาเดิม ----------
// PDFium เขียนเนื้อหาทั้งหน้าใหม่เมื่อวัตถุเดิมถูกแก้ และทำระยะห่างตัวอักษรของข้อความอื่นในหน้าหาย (ข้อความเพี้ยน)
// จึงใช้วิธี: ปิดทับของเดิมด้วยสีพื้นหลัง แล้ววางสำเนาที่หน้าตาเหมือนเดิมเป็นวัตถุใหม่ ซึ่งย้าย ย่อขยาย ลบ และเลิกทำได้ตามปกติ
/** ถ่ายสำเนาบริเวณกล่องจากหน้าจริงที่ความละเอียด 4 เท่า (288 dpi) เป็นวัตถุรูปภาพวางตรงตำแหน่งเดิม. bg = สีพื้นหลังที่มุมกล่อง */
static FPDF_PAGEOBJECT RasterCopy(int page, const ObjBox& box, COLORREF* bg) {
  // ข้อความ: 600 dpi เพื่อให้ยังคมเมื่อซูมบนจอความละเอียดสูง (เดิม 288 dpi เห็นเป็นเม็ดเมื่อซูมเกินราว 200%); รูปภาพ: 288 dpi พอ
  // ชิ้นใหญ่มากจะลดความละเอียดลงให้ไม่เกินประมาณ 24 ล้านพิกเซล
  const double pad = 0.8;
  double K = box.type == FPDF_PAGEOBJ_TEXT ? 600.0 / 72.0 : 4.0;
  double area = ((double)(box.r - box.l) + 2 * pad) * ((double)(box.t - box.b) + 2 * pad);
  if (area > 1) K = min(K, sqrt(24000000.0 / area));
  double pwpt, phpt; A.pdf.PageSize(page, pwpt, phpt);
  FPDF_PAGE p = A.pdf.Page(page);
  int W = (int)(pwpt * K), H = (int)(phpt * K), x0, y0, x1, y1;
  if (!p || !FPDF_PageToDevice(p, 0, 0, W, H, 0, box.l - pad, box.t + pad, &x0, &y0) || !FPDF_PageToDevice(p, 0, 0, W, H, 0, box.r + pad, box.b - pad, &x1, &y1)) return nullptr;
  int dl = min(x0, x1), dt = min(y0, y1), w = abs(x1 - x0), h = abs(y1 - y0);
  if (w < 1 || h < 1 || (long long)w * h > 60000000LL) return nullptr;
  FPDF_BITMAP bm = FPDFBitmap_CreateEx(w, h, FPDFBitmap_BGRx, nullptr, 0);
  if (!bm) return nullptr;
  FPDFBitmap_FillRect(bm, 0, 0, w, h, 0xFFFFFFFF);
  FPDF_RenderPageBitmap(bm, p, -dl, -dt, W, H, 0, 0);
  const BYTE* px = (const BYTE*)FPDFBitmap_GetBuffer(bm);
  if (bg && px) *bg = RGB(px[2], px[1], px[0]);
  FPDF_PAGEOBJECT img = FPDFPageObj_NewImageObj(A.pdf.doc);
  FPDFImageObj_SetBitmap(nullptr, 0, img, bm);
  FPDFBitmap_Destroy(bm);
  // เมทริกซ์ของรูป: คำนวณจากมุมของบิตแมปย้อนกลับเป็นพิกัดหน้า จึงถูกต้องแม้หน้าถูกหมุน
  double ax, ay, bx, by, cx, cy;
  FPDF_DeviceToPage(p, 0, 0, W, H, 0, dl, dt + h, &ax, &ay);
  FPDF_DeviceToPage(p, 0, 0, W, H, 0, dl + w, dt + h, &bx, &by);
  FPDF_DeviceToPage(p, 0, 0, W, H, 0, dl, dt, &cx, &cy);
  FPDFImageObj_SetMatrix(img, bx - ax, by - ay, cx - ax, cy - ay, ax, ay);
  if (box.type == FPDF_PAGEOBJ_TEXT) FPDFPageObj_SetBlendMode(img, "Multiply");   // พื้นขาวของสำเนาข้อความจะไม่บังสิ่งที่อยู่ข้างใต้
  return img;
}
/** สำเนาแบบเวกเตอร์ของบริเวณหนึ่งบนหน้า: เนื้อหาของหน้านั้นเองในรูป form XObject ที่ตัดกรอบเหลือเฉพาะบริเวณนี้
 *  ตัวอักษรยังเป็นตัวอักษร เส้นยังเป็นเส้น จึงคมเท่าต้นฉบับทุกระดับการซูมและตอนพิมพ์ (ต่างจาก RasterCopy ที่เป็นภาพ)
 *  ทำผ่านเอกสารชั่วคราว: นำหน้าเข้าไป ตั้งกรอบหน้าเป็นบริเวณที่ต้องการ แล้วให้ PDFium สร้าง XObject จากหน้านั้น
 *  ของเดิมบนหน้าไม่ถูกแตะต้องเลย คืน nullptr เมื่อทำไม่ได้ (ผู้เรียกจะใช้สำเนาแบบภาพแทน) */
static FPDF_PAGEOBJECT VectorCopy(int page, const ObjBox& box) {
  FPDF_PAGE src = A.pdf.Page(page);
  if (!src || FPDFPage_GetRotation(src) != 0) return nullptr;
  const float pad = 0.8f;
  FPDF_DOCUMENT tmp = FPDF_CreateNewDocument();
  if (!tmp) return nullptr;
  FPDF_PAGEOBJECT obj = nullptr;
  int idx = page;
  if (FPDF_ImportPagesByIndex(tmp, A.pdf.doc, &idx, 1, 0)) {
    if (FPDF_PAGE tp = FPDF_LoadPage(tmp, 0)) {
      float l = box.l - pad, b = box.b - pad, r = box.r + pad, t = box.t + pad;
      FPDFPage_SetMediaBox(tp, l, b, r, t);
      FPDFPage_SetCropBox(tp, l, b, r, t);
      FPDF_ClosePage(tp);
      if (FPDF_XOBJECT xo = FPDF_NewXObjectFromPage(A.pdf.doc, tmp, 0)) {
        obj = FPDF_NewFormObjectFromXObject(xo);
        FPDF_CloseXObject(xo);
        // PDFium เลื่อนเนื้อหาของ XObject ให้มุมซ้ายล่างของกรอบไปอยู่ที่จุดกำเนิด (ใส่ /Matrix ให้) ชิ้นนี้จึงกินพื้นที่ 0,0 ถึง กว้าง,สูง
        // ในพิกัดของตัวเอง แล้วเลื่อนกลับไปวางทับตำแหน่งเดิมบนหน้า
        if (obj) {
          g_liftBox[obj] = FS_RECTF{0, t - b, r - l, 0};
          FPDFPageObj_Transform(obj, 1, 0, 0, 1, l, b);
          // XObject นี้มีเนื้อหาของทั้งหน้าอยู่ข้างใน (มองเห็นเฉพาะในกรอบ) การค้นหาจึงจะเจอข้อความของส่วนที่มองไม่เห็นซ้ำอีกชุด
          // ครอบด้วย ActualText ว่าง เพื่อบอกโปรแกรมอ่านว่าชิ้นนี้ไม่มีข้อความให้ค้น (ข้อความจริงยังอยู่ที่ตำแหน่งเดิมใต้แผ่นปิด)
          if (FPDF_PAGEOBJECTMARK mk = FPDFPageObj_AddMark(obj, "Span")) FPDFPageObjMark_SetStringParam(A.pdf.doc, obj, mk, "ActualText", "");
        }
      }
    }
  }
  FPDF_CloseDocument(tmp);
  return obj;
}
static FPDF_PAGEOBJECT CoverRect(const ObjBox& box, COLORREF bg) {
  FPDF_PAGEOBJECT r = FPDFPageObj_CreateNewRect(box.l - 0.4f, box.b - 0.4f, box.r - box.l + 0.8f, box.t - box.b + 0.8f);
  FPDFPageObj_SetFillColor(r, GetRValue(bg), GetGValue(bg), GetBValue(bg), 255);
  FPDFPath_SetDrawMode(r, FPDF_FILLMODE_WINDING, 0);
  return r;
}
static void PageChanged(int page);
/** ยกวัตถุเดิมของ PDF ขึ้นมาเป็นวัตถุที่ย้ายได้: ปิดทับของเดิม + วางสำเนาตรงที่เดิม. คืนดัชนีของสำเนาใน A.added (-1 = ไม่สำเร็จ) */
static int LiftBox(int page, const ObjBox& box) {
  COLORREF bg = RGB(255, 255, 255);
  FPDF_PAGEOBJECT img = RasterCopy(page, box, &bg);   // ให้สีพื้นหลังสำหรับแผ่นปิด และเป็นทางสำรอง
  if (!img) return -1;
  if (FPDF_PAGEOBJECT vec = VectorCopy(page, box)) { FPDFPageObj_Destroy(img); img = vec; }   // ปกติใช้สำเนาแบบเวกเตอร์
  BeginAction();
  A.liftSeq = A.holdSeq;
  AddObj(page, CoverRect(box, bg), A.nextGroup++);
  A.added.back().fixed = true;
  A.undo.back().unhide = box.parts;
  for (FPDF_PAGEOBJECT o : box.parts) A.hidden.insert(o);
  AddObj(page, img, A.nextGroup++);
  EndAction();
  int idx = (int)A.added.size() - 1;
  PageChanged(page);
  return idx;
}
/** ลบวัตถุเดิมของ PDF = ปิดทับด้วยสีพื้นหลัง (เนื้อหาเดิมยังอยู่ในไฟล์ใต้แผ่นปิด) */
static void CoverBox(int page, const ObjBox& box) {
  COLORREF bg = RGB(255, 255, 255);
  if (FPDF_PAGEOBJECT probe = RasterCopy(page, box, &bg)) FPDFPageObj_Destroy(probe);
  AddObj(page, CoverRect(box, bg), A.nextGroup++);
  A.added.back().fixed = true;
  A.undo.back().unhide = box.parts;
  for (FPDF_PAGEOBJECT o : box.parts) A.hidden.insert(o);
  PageChanged(page);
}

/** สร้างข้อความเป็นเส้นโครงร่าง (vector path) โดยให้ Windows จัดวางตัวอักษรเอง
    ข้อดี: ใช้ฟอนต์ใดก็ได้ที่ติดตั้งในเครื่อง, สระและวรรณยุกต์ไทยซ้อนถูกตำแหน่ง, ตัดคำไทยเมื่อขึ้นบรรทัดใหม่, ไม่ต้องฝังไฟล์ฟอนต์ลงใน PDF
    ข้อแลก: ข้อความที่เพิ่มจะค้นหาหรือคัดลอกเป็นตัวอักษรไม่ได้ (เป็นรูปทรง ไม่ใช่ตัวอักษร)
    wrapPt > 0 = ความกว้างของกล่องข้อความ (point). align: 0 ซ้าย, 1 กลาง, 2 ขวา, 3 เต็มแนว. จุดกำเนิดของผลลัพธ์อยู่ที่มุมซ้ายบนของกล่อง */
/** ตำแหน่งของข้อความแต่ละบรรทัดในเส้นโครงร่าง (หน่วย point, แกน y ชี้ขึ้น) ใช้วางชั้นข้อความที่มองไม่เห็นเพื่อให้ค้นหาและคัดลอกได้ */
struct LineInfo { std::wstring text; double x, base, width; };
/** pitchPt > 0 = ระยะระหว่างบรรทัดที่กำหนดเอง (ใช้ตอนแก้ทั้งย่อหน้าให้ระยะบรรทัดเท่าของเดิม) */
static FPDF_PAGEOBJECT MakeTextPath(const std::wstring& s, double size, COLORREF c, double wrapPt, int alpha = 255, int align = 0, double pitchPt = 0, std::vector<LineInfo>* info = nullptr) {
  const double K = 20;   // หน่วยของ GDI ต่อ 1 point เพื่อความละเอียดของเส้นโค้ง
  HDC dc = CreateCompatibleDC(nullptr);
  LOGFONTW lf = A.textFont;
  lf.lfHeight = -(LONG)(size * K + 0.5); lf.lfWidth = 0; lf.lfQuality = ANTIALIASED_QUALITY;
  HFONT f = CreateFontIndirectW(&lf);
  HGDIOBJ old = SelectObject(dc, f);
  SetBkMode(dc, TRANSPARENT);   // ถ้าไม่ตั้ง พื้นหลังของข้อความจะถูกรวมเข้าไปในเส้นโครงร่างด้วย
  SetTextAlign(dc, TA_LEFT | TA_TOP);
  TEXTMETRICW tm{}; GetTextMetricsW(dc, &tm);
  int maxW = wrapPt > 0 ? (int)(wrapPt * K) : 0, lineH = pitchPt > 0 ? (int)(pitchPt * K + 0.5) : tm.tmHeight + tm.tmExternalLeading;
  std::vector<TextLine> lines = BreakLines(dc, s, maxW);
  int boxW = maxW;
  if (boxW <= 0) for (auto& ln : lines) boxW = max(boxW, ln.width);
  BeginPath(dc);
  for (size_t li = 0; li < lines.size(); li++) {
    const TextLine& ln = lines[li];
    int y = (int)li * lineH, x = align == 1 ? (boxW - ln.width) / 2 : align == 2 ? boxW - ln.width : 0;
    bool justify = align == 3 && !ln.paraEnd && ln.segs.size() > 1 && maxW > ln.width;
    if (info) {
      std::wstring whole;
      for (auto& sg : ln.segs) whole += sg;
      whole = TrimRight(whole);
      if (!whole.empty()) info->push_back(LineInfo{whole, (justify ? 0 : x) / K, -(y + tm.tmAscent) / K, (justify ? maxW : ln.width) / K});
    }
    if (!justify) {  // วาดทั้งบรรทัดในครั้งเดียว ให้ Windows จัดระยะระหว่างตัวอักษรเองทั้งบรรทัด
      std::wstring all;
      for (auto& sg : ln.segs) all += sg;
      all = TrimRight(all);
      if (!all.empty()) ExtTextOutW(dc, x, y, 0, nullptr, all.c_str(), (UINT)all.size(), nullptr);
      continue;
    }
    // เต็มแนว: กระจายช่องว่างส่วนเกิน. ถ้าบรรทัดมีช่องว่างระหว่างคำ ให้ขยายเฉพาะช่องว่าง (แบบอังกฤษ)
    // ถ้าไม่มี (ไทยล้วน) ให้กระจายตามขอบคำ (แบบกระจายอักษรไทย)
    size_t n = ln.segs.size(); int spaces = 0;
    for (size_t k = 0; k + 1 < n; k++) if (!ln.segs[k].empty() && ln.segs[k].back() == L' ') spaces++;
    // ถ้าช่องว่างมีน้อยจนแต่ละช่องต้องถ่างเกินราวครึ่งความสูงตัวอักษร (พบบ่อยในภาษาไทยที่เว้นวรรคน้อย) ให้กระจายตามขอบคำทุกคำแทน
    bool all = spaces == 0 || (double)(maxW - ln.width) / spaces > tm.tmHeight * 0.55;
    int slots = all ? (int)n - 1 : spaces;
    double extra = (double)(maxW - ln.width) / slots, cx = 0;
    for (size_t k = 0; k < n; k++) {
      std::wstring sg = k + 1 == n ? TrimRight(ln.segs[k]) : ln.segs[k];
      if (!sg.empty()) ExtTextOutW(dc, (int)(cx + 0.5), y, 0, nullptr, sg.c_str(), (UINT)sg.size(), nullptr);
      cx += TextPx(dc, sg);
      if (k + 1 < n && (all || (!ln.segs[k].empty() && ln.segs[k].back() == L' '))) cx += extra;
    }
  }
  EndPath(dc);
  int n = GetPath(dc, nullptr, nullptr, 0);
  std::vector<POINT> pts(max(n, 1)); std::vector<BYTE> ty(max(n, 1));
  if (n > 0) GetPath(dc, pts.data(), ty.data(), n);
  SelectObject(dc, old); DeleteObject(f); DeleteDC(dc);
  FPDF_PAGEOBJECT p = nullptr;
  auto X = [&](int i) { return (float)(pts[i].x / K); };
  auto Y = [&](int i) { return (float)(-pts[i].y / K); };
  for (int i = 0; i < n; i++) {
    int kind = ty[i] & ~PT_CLOSEFIGURE, last = i;
    if (kind == PT_MOVETO) { if (!p) p = FPDFPageObj_CreateNewPath(X(i), Y(i)); else FPDFPath_MoveTo(p, X(i), Y(i)); }
    else if (!p) continue;
    else if (kind == PT_LINETO) FPDFPath_LineTo(p, X(i), Y(i));
    else if (kind == PT_BEZIERTO && i + 2 < n) { FPDFPath_BezierTo(p, X(i), Y(i), X(i + 1), Y(i + 1), X(i + 2), Y(i + 2)); last = i + 2; i += 2; }
    if (ty[last] & PT_CLOSEFIGURE) FPDFPath_Close(p);
  }
  if (!p) return nullptr;
  FPDFPageObj_SetFillColor(p, GetRValue(c), GetGValue(c), GetBValue(c), alpha);
  FPDFPath_SetDrawMode(p, FPDF_FILLMODE_WINDING, 0);
  FPDFPageObj_Transform(p, 1, 0, 0, 1, 0, 0);   // บังคับให้ PDFium คำนวณกรอบของเส้นโครงร่างใหม่ ไม่งั้น GetBounds จะคืนค่าเก่าจนกว่าจะใส่ลงหน้า
  return p;
}
/** ฟอนต์ของชั้นข้อความที่มองไม่เห็น: Sarabun ที่ฝังมากับโปรแกรม (มีทั้งอักษรไทยและละติน สัญญาอนุญาตแบบเปิด) */
static FPDF_FONT SearchFont() {
  if (A.pdf.font) return A.pdf.font;
  HMODULE mod = GetModuleHandleW(nullptr);
  if (HRSRC h = FindResourceW(mod, MAKEINTRESOURCEW(201), RT_RCDATA)) {
    HGLOBAL g = LoadResource(mod, h); DWORD n = SizeofResource(mod, h);
    const BYTE* p = g ? (const BYTE*)LockResource(g) : nullptr;
    if (p && n) { A.pdf.fontData.assign(p, p + n); A.pdf.font = FPDFText_LoadFont(A.pdf.doc, A.pdf.fontData.data(), n, FPDF_FONT_TRUETYPE, 1); }
  }
  return A.pdf.font ? A.pdf.font : A.pdf.Font();
}
/** วางข้อความจริงแบบมองไม่เห็นทับตัวอักษรที่วาดเป็นเส้นโครงร่าง บรรทัดต่อบรรทัด ข้อความที่เพิ่มหรือแก้จึงค้นหา เลือก และคัดลอกได้
    (ox, oy) = จุดกำเนิดของเส้นโครงร่างบนหน้า; อยู่ในกลุ่มเดียวกับเส้นโครงร่าง จึงย้าย ย่อขยาย และลบไปด้วยกัน */
static void AddSearchText(int page, int group, const std::vector<LineInfo>& lines, double ox, double oy, double size) {
  FPDF_FONT font = SearchFont();
  if (!font) return;
  for (auto& ln : lines) {
    FPDF_PAGEOBJECT t = FPDFPageObj_CreateTextObj(A.pdf.doc, font, (float)size);
    if (!t) continue;
    float l = 0, b = 0, r = 0, tp = 0;
    if (!FPDFText_SetText(t, (FPDF_WIDESTRING)ln.text.c_str()) || !FPDFPageObj_GetBounds(t, &l, &b, &r, &tp) || r - l < 0.01f) { FPDFPageObj_Destroy(t); continue; }
    FPDFTextObj_SetTextRenderMode(t, FPDF_TEXTRENDERMODE_INVISIBLE);
    double sx = ln.width > 0 ? ln.width / (r - l) : 1;   // ยืดหรือบีบตามแนวนอนให้กว้างเท่าบรรทัดที่มองเห็น
    FPDFPageObj_Transform(t, sx, 0, 0, 1, ox + ln.x - l * sx, oy + ln.base);
    AddObj(page, t, group);
  }
}
static FPDF_PAGEOBJECT MakeText(const std::wstring& s, double size, COLORREF c, int alpha = 255) {
  return MakeTextPath(s, size, c, 0, alpha);
}
static void AddTextAt(int page, POINT pt) {
  std::wstring s;
  if (!InputBox(A.hwnd, T(L"เพิ่มข้อความ"), T(L"พิมพ์ข้อความที่จะวางบนหน้าเอกสาร"), s, true) || s.empty()) return;
  double x, y; DevToPage(page, pt, x, y);
  // ตัดขึ้นบรรทัดใหม่อัตโนมัติเมื่อถึงขอบขวาของหน้า (เว้นขอบ 36 point) โดย Windows ตัดคำไทยให้
  double pwpt, phpt; A.pdf.PageSize(page, pwpt, phpt);
  double wrap = max(120.0, pwpt - 36 - x);
  FPDF_PAGEOBJECT t = MakeTextPath(s, A.fontSize, PALETTE[A.colorIdx], wrap);
  if (!t) { Error(T(L"โหลดฟอนต์สำหรับเพิ่มข้อความไม่ได้")); return; }
  float l = 0, b = 0, r = 0, tp = 0; FPDFPageObj_GetBounds(t, &l, &b, &r, &tp);
  FPDFPageObj_Transform(t, 1, 0, 0, 1, x - l, y - tp);   // มุมซ้ายบนของข้อความอยู่ตรงจุดที่คลิก
  AddObj(page, t, A.nextGroup++);
  A.selIdx = (int)A.added.size() - 1;
  PageChanged(page);
  Layout();
}
// ---------- กล่องพิมพ์ข้อความบนหน้าเอกสาร (พิมพ์ตรงตำแหน่งจริง ไม่ผ่านกล่องโต้ตอบ) ----------
static void PlaceTextEdit() {
  if (!A.te.on || !A.pdf.IsOpen()) return;
  POINT p = PageToDev(A.te.page, A.te.x, A.te.y);
  int w = max(S(60), (int)(A.te.wrap * A.scale));
  int len = GetWindowTextLengthW(A.hText);
  std::wstring s(len, 0);
  if (len) GetWindowTextW(A.hText, &s[0], len + 1);
  if (s.empty() || s.back() == L'\n') s += L"A";   // ให้บรรทัดว่างสุดท้ายมีความสูง
  HDC dc = GetDC(A.hText);
  HGDIOBJ old = SelectObject(dc, A.teFont);
  RECT rc{0, 0, w, 0};
  DrawTextW(dc, s.c_str(), (int)s.size(), &rc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
  SelectObject(dc, old); ReleaseDC(A.hText, dc);
  MoveWindow(A.hText, p.x, p.y, w, rc.bottom + S(4), TRUE);
}
static void StyleTextEdit() {
  if (!A.te.on) return;
  if (A.teFont) DeleteObject(A.teFont);
  LOGFONTW lf = A.textFont;
  lf.lfHeight = -(LONG)((A.te.note ? 11.0 : A.fontSize) * A.scale + 0.5); lf.lfWidth = 0;
  A.teFont = CreateFontIndirectW(&lf);
  SendMessageW(A.hText, WM_SETFONT, (WPARAM)A.teFont, TRUE);
  SendMessageW(A.hText, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
  // การจัดแนวในกล่องพิมพ์: กลางและขวาแสดงตามจริง ส่วนเต็มแนวจะเห็นผลเมื่อวางข้อความลงหน้า (กล่องพิมพ์ของ Windows ไม่รองรับ)
  LONG st = GetWindowLongW(A.hText, GWL_STYLE) & ~(ES_CENTER | ES_RIGHT);
  if (!A.te.note) st |= A.textAlign == 1 ? ES_CENTER : A.textAlign == 2 ? ES_RIGHT : 0;
  SetWindowLongW(A.hText, GWL_STYLE, st);
  PlaceTextEdit();
  InvalidateRect(A.hText, nullptr, TRUE);
}
static void StartTextEdit(int page, double x, double y, const std::wstring& text, int replace, bool note = false, double wrap = 0) {
  double pwpt, phpt; A.pdf.PageSize(page, pwpt, phpt);
  A.te = TextEdit{true, page, x, y, note ? 220.0 : wrap > 0 ? wrap : max(120.0, pwpt - 36 - x), replace, note, note ? RGB(40, 40, 40) : PALETTE[A.colorIdx]};
  SetWindowTextW(A.hText, text.c_str());
  StyleTextEdit();
  ShowWindow(A.hText, SW_SHOW);
  SetFocus(A.hText);
  SendMessageW(A.hText, EM_SETSEL, text.size(), text.size());
  Layout(); Redraw();
}
static void AddNote(int page, double x, double y, const std::wstring& text);
/** จบการพิมพ์: commit = วางข้อความลงหน้า (หรือแทนที่ข้อความเดิม), ไม่ commit = ยกเลิก */
static void EndTextEdit(bool commit) {
  if (!A.te.on) return;
  TextEdit e = A.te;
  A.te.on = false;
  int len = GetWindowTextLengthW(A.hText);
  std::wstring s(len, 0);
  if (len) GetWindowTextW(A.hText, &s[0], len + 1);
  while (!s.empty() && (s.back() == L'\n' || s.back() == L'\r' || s.back() == L' ')) s.pop_back();
  ShowWindow(A.hText, SW_HIDE);
  if (GetFocus() == A.hText) SetFocus(A.hwnd);
  if (commit && A.pdf.IsOpen()) {
    if (e.note) { if (!s.empty()) AddNote(e.page, e.x, e.y, s); }
    else if (!s.empty() || e.replace >= 0 || e.cover) {
      // ทุกอย่างในนี้คือการกระทำเดียว: Ctrl+Z ครั้งเดียวย้อนกลับได้ทั้งหมด
      BeginAction();
      if (e.replace >= 0) RemoveGroup(e.replace, e.page);          // แก้ข้อความที่พิมพ์ด้วยโปรแกรมนี้: เอาของเดิมออก (เก็บไว้ให้เลิกทำได้)
      if (e.cover) {                                                 // แก้ข้อความเดิมของ PDF: ปิดทับของเดิมด้วยสีพื้นหลัง ไม่แตะเนื้อหาเดิม
        COLORREF bg = RGB(255, 255, 255);
        if (FPDF_PAGEOBJECT probe = RasterCopy(e.page, e.box, &bg)) FPDFPageObj_Destroy(probe);
        AddObj(e.page, CoverRect(e.box, bg), A.nextGroup++);
        A.added.back().fixed = true;
        A.undo.back().unhide = e.box.parts;
        for (FPDF_PAGEOBJECT o : e.box.parts) A.hidden.insert(o);
      }
      A.selIdx = -1;
      if (!s.empty()) {
        std::vector<LineInfo> info;
        if (FPDF_PAGEOBJECT t = MakeTextPath(s, A.fontSize, e.color, e.wrap, 255, A.textAlign, e.pitch, &info)) {
          FPDFPageObj_Transform(t, 1, 0, 0, 1, e.x, e.y);            // จุดกำเนิดของข้อความ = มุมซ้ายบนของกล่องพิมพ์
          int g = A.nextGroup++;
          AddObj(e.page, t, g);
          {
            Added& a = A.added.back();
            a.isText = true; a.text = s; a.font = A.textFont; a.size = A.fontSize; a.wrap = e.wrap; a.color = e.color; a.align = A.textAlign; a.pitch = e.pitch;
            float bl = 0, bb = 0, br = 0, bt = 0; FPDFPageObj_GetBounds(t, &bl, &bb, &br, &bt);
            a.ox = bl - e.x; a.oy = bt - e.y;                        // ระยะจากจุดกำเนิดถึงขอบจริงของตัวอักษร ใช้หาตำแหน่งกล่องพิมพ์เมื่อกลับมาแก้
          }
          A.selIdx = (int)A.added.size() - 1;
          AddSearchText(e.page, g, info, e.x, e.y, A.fontSize);      // ชั้นข้อความที่มองไม่เห็น: ทำให้ค้นหาและคัดลอกข้อความนี้ได้
        }
      }
      EndAction();
      PageChanged(e.page);
    }
  }
  Layout(); Redraw();
}

// ---------- เครื่องมือแก้ไขวัตถุเดิมของ PDF (ข้อความ, รูป) ----------
static int AddedIndex(FPDF_PAGEOBJECT o) {
  for (int i = 0; i < (int)A.added.size(); i++) if (A.added[i].obj == o) return i;
  return -1;
}
static std::vector<ObjBox>& PageObjects(int page) {
  auto it = A.objCache.find(page);
  if (it != A.objCache.end()) return it->second;
  std::vector<ObjBox>& v = A.objCache[page];
  FPDF_PAGE p = A.pdf.Page(page);
  int n = p ? FPDFPage_CountObjects(p) : 0;
  for (int i = 0; i < n && i < 20000; i++) {
    FPDF_PAGEOBJECT o = FPDFPage_GetObject(p, i);
    int type = o ? FPDFPageObj_GetType(o) : 0;
    if (type != FPDF_PAGEOBJ_TEXT && type != FPDF_PAGEOBJ_IMAGE) continue;
    if (A.hidden.count(o) || AddedIndex(o) >= 0) continue;   // ถูกปิดทับไปแล้ว หรือเป็นของที่โปรแกรมนี้เพิ่มเอง
    ObjBox b{o, type, 0, 0, 0, 0, {o}};
    if (!FPDFPageObj_GetBounds(o, &b.l, &b.b, &b.r, &b.t) || b.r <= b.l || b.t <= b.b) continue;
    // PDF มักเก็บข้อความหนึ่งบรรทัดเป็นหลายท่อน: รวมท่อนที่อยู่ระดับเดียวกันและอยู่ติดกันให้เป็นกล่องเดียว
    bool merged = false;
    if (type == FPDF_PAGEOBJ_TEXT) {
      for (auto& line : v) {
        if (line.type != FPDF_PAGEOBJ_TEXT) continue;
        float h = min(line.t - line.b, b.t - b.b), overlap = min(line.t, b.t) - max(line.b, b.b);
        float gap = b.l >= line.l ? b.l - line.r : line.l - b.r;
        if (overlap > 0.5f * h && gap < 1.2f * max(line.t - line.b, b.t - b.b) && gap > -0.5f * (b.r - b.l)) {
          line.l = min(line.l, b.l); line.r = max(line.r, b.r); line.b = min(line.b, b.b); line.t = max(line.t, b.t);
          line.parts.push_back(o);
          merged = true;
          break;
        }
      }
    }
    if (!merged) v.push_back(b);
  }
  // รอบที่สอง: PDF ภาษาไทยมักเก็บสระบน สระล่าง และวรรณยุกต์เป็นชิ้นเล็กแยกจากบรรทัด
  // ชิ้นเล็กที่อยู่ในช่วงแนวนอนของบรรทัดและแตะหรือเกือบแตะบรรทัดนั้น ให้รวมเข้ากับบรรทัด จะได้ย้ายและปิดทับไปด้วยกัน
  for (bool again = true; again;) {
    again = false;
    for (size_t i = 0; i < v.size() && !again; i++) {
      if (v[i].type != FPDF_PAGEOBJ_TEXT) continue;
      for (size_t j = 0; j < v.size(); j++) {
        if (i == j || v[j].type != FPDF_PAGEOBJ_TEXT) continue;
        ObjBox& small = v[i]; ObjBox& line = v[j];
        float hs = small.t - small.b, hl = line.t - line.b;
        if (hs > 0.75f * hl) continue;                                          // ไม่ใช่ชิ้นเล็กเมื่อเทียบกับบรรทัดนี้
        if (small.l < line.l - 0.3f * hl || small.r > line.r + 0.3f * hl) continue;   // ต้องอยู่ในช่วงแนวนอนของบรรทัด
        float vgap = max(small.b - line.t, line.b - small.t);                   // ระยะห่างแนวตั้ง (ติดลบ = ซ้อนกัน)
        if (vgap > 0.25f * hl) continue;
        line.l = min(line.l, small.l); line.r = max(line.r, small.r); line.b = min(line.b, small.b); line.t = max(line.t, small.t);
        line.parts.insert(line.parts.end(), small.parts.begin(), small.parts.end());
        v.erase(v.begin() + i);
        again = true;
        break;
      }
    }
  }
  return v;
}
/** นำวัตถุเดิมของหน้า (ทุกท่อนของกล่อง) เข้ามาเป็นของที่เลือกได้ คืนดัชนีของชิ้นแรก */
static int AdoptBox(int page, const ObjBox& box) {
  for (int i = 0; i < (int)A.added.size(); i++) if (A.added[i].obj == box.parts[0]) return i;
  int g = A.nextGroup++, first = (int)A.added.size();
  for (FPDF_PAGEOBJECT o : box.parts) { Added a{page, o, g}; a.existing = true; A.added.push_back(a); }
  return first;
}
/** วัตถุเดิมที่อยู่ใต้เมาส์ (เลือกชิ้นเล็กสุดก่อน จะได้ไม่ไปโดนรูปพื้นหลัง). คืน nullptr ถ้าไม่มี */
static const ObjBox* ObjectAt(int page, POINT pt, int onlyType = 0) {
  double x, y; DevToPage(page, pt, x, y);
  const ObjBox* best = nullptr; double bestArea = 0;
  for (auto& b : PageObjects(page)) {
    if (onlyType && b.type != onlyType) continue;
    if (x < b.l - 1 || x > b.r + 1 || y < b.b - 1 || y > b.t + 1) continue;
    double area = (double)(b.r - b.l) * (b.t - b.b);
    if (!best || area < bestArea) { best = &b; bestArea = area; }
  }
  return best;
}
// callback ของ EnumFontFamiliesEx ต้องเป็นฟังก์ชันแบบ CALLBACK (stdcall) จึงใช้ lambda ไม่ได้บน 32 บิต
static int CALLBACK FontFoundProc(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM p) { *(bool*)p = true; return 0; }
static int CALLBACK FontListProc(const LOGFONTW* f, const TEXTMETRICW*, DWORD type, LPARAM p) {
  if (f->lfFaceName[0] != L'@' && (type & TRUETYPE_FONTTYPE)) ((std::vector<std::wstring>*)p)->push_back(f->lfFaceName);   // ข้ามฟอนต์แนวตั้งและฟอนต์บิตแมป
  return 1;
}
/** มีฟอนต์ชื่อนี้ติดตั้งในเครื่องหรือไม่ */
static std::vector<std::wstring>& InstalledFonts();
static bool FontInstalled(const std::wstring& face) {
  if (face.empty() || face.size() >= LF_FACESIZE) return false;
  LOGFONTW lf{}; lf.lfCharSet = DEFAULT_CHARSET; lstrcpyW(lf.lfFaceName, face.c_str());
  bool found = false;
  HDC dc = GetDC(nullptr);
  EnumFontFamiliesExW(dc, &lf, FontFoundProc, (LPARAM)&found, 0);
  ReleaseDC(nullptr, dc);
  return found;
}
/** หาฟอนต์ที่ติดตั้งในเครื่องซึ่งตรงกับชื่อฟอนต์ใน PDF. ชื่อใน PDF มักเขียนติดกันและพ่วงลักษณะ เช่น THSarabunNew-Bold,
    TimesNewRomanPS-BoldMT จึงเทียบแบบตัดช่องว่างและเครื่องหมายออก แล้วเลือกชื่อที่ยาวที่สุดที่เป็นส่วนต้นของชื่อใน PDF. คืนค่าว่างถ้าไม่พบ */
static std::wstring MatchInstalledFont(const std::string& pdfName) {
  auto norm = [](const std::wstring& s) { std::wstring o; for (wchar_t c : s) if (iswalnum(c) || c > 127) o += (wchar_t)towlower(c); return o; };
  std::wstring cand = norm(std::wstring(pdfName.begin(), pdfName.end()));
  if (cand.size() < 3) return L"";
  std::wstring best; size_t bestLen = 0;
  for (auto& f : InstalledFonts()) {
    std::wstring nf = norm(f);
    if (nf.size() < 4 && nf != cand) continue;
    if (nf == cand) return f;
    if (cand.compare(0, nf.size(), nf) == 0 && nf.size() > bestLen) { best = f; bestLen = nf.size(); }   // ชื่อในเครื่องเป็นส่วนต้นของชื่อใน PDF
  }
  return best;
}
/** ดับเบิลคลิกข้อความเดิมของ PDF: เปิดกล่องพิมพ์พร้อมข้อความเดิม ขนาดและสีเดิม (ฟอนต์เดิมถ้ามีในเครื่อง) */
/** ข้อความของบรรทัดหนึ่ง: ต่อทุกท่อนเรียงจากซ้ายไปขวา */
static std::wstring BoxText(int page, const ObjBox& box) {
  FPDF_TEXTPAGE tp = A.pdf.Text(page);
  std::vector<std::pair<float, std::wstring>> pieces;
  for (FPDF_PAGEOBJECT o : box.parts) {
    unsigned long n = tp ? FPDFTextObj_GetText(o, tp, nullptr, 0) : 0;
    std::vector<wchar_t> buf(n / 2 + 2, 0);
    if (n) FPDFTextObj_GetText(o, tp, (FPDF_WCHAR*)buf.data(), n);
    float l = 0, b2 = 0, r2 = 0, t2 = 0; FPDFPageObj_GetBounds(o, &l, &b2, &r2, &t2);
    pieces.push_back({l, buf.data()});
  }
  std::sort(pieces.begin(), pieces.end(), [](const std::pair<float, std::wstring>& a, const std::pair<float, std::wstring>& b) { return a.first < b.first; });
  std::wstring text;
  for (auto& p : pieces) text += p.second;
  for (auto& c : text) if (c == L'\r' || c == L'\n') c = L' ';
  return text;
}
/** บรรทัดทั้งหมดของย่อหน้าที่บรรทัดนี้อยู่ เรียงจากบนลงล่าง: บรรทัดที่สูงใกล้กัน ซ้อนกันในแนวนอน และห่างกันไม่เกินหนึ่งช่วงบรรทัด
    บรรทัดที่สั้นกว่าขอบขวาชัดเจนถือเป็นบรรทัดสุดท้ายของย่อหน้า */
static std::vector<const ObjBox*> ParagraphOf(int page, const ObjBox& box) {
  std::vector<const ObjBox*> lines{&box};
  float h = box.t - box.b, L = box.l, R = box.r;
  for (bool grew = true; grew && lines.size() < 80;) {
    grew = false;
    for (auto& c : PageObjects(page)) {
      if (c.type != FPDF_PAGEOBJ_TEXT) continue;
      float ch = c.t - c.b;
      if (ch < 0.8f * h || ch > 1.25f * h) continue;
      if (min(c.r, R) - max(c.l, L) < 0.5f * min(c.r - c.l, R - L) || fabs(c.l - L) > 3 * h) continue;
      const ObjBox* top = lines.front(); const ObjBox* bot = lines.back();
      float above = c.b - top->t, below = bot->b - c.t, right = max(R, c.r);
      if (above > -0.3f * h && above < 0.9f * h && c.r > right - 3 * h) { lines.insert(lines.begin(), &c); grew = true; }           // c จบที่ขอบขวา จึงต่อเนื่องลงมาถึงบรรทัดบนสุด
      else if (below > -0.3f * h && below < 0.9f * h && bot->r > right - 3 * h) { lines.push_back(&c); grew = true; }             // บรรทัดล่างสุดจบที่ขอบขวา จึงต่อเนื่องไปยัง c
      else continue;
      L = min(L, c.l); R = max(R, c.r);
      break;
    }
  }
  return lines;
}
/** ดับเบิลคลิกข้อความเดิมของ PDF: แก้ทั้งย่อหน้าแบบข้อความไหลต่อกัน (กด Alt ค้างเพื่อแก้เฉพาะบรรทัดที่คลิก) */
/** ชื่อตระกูลฟอนต์ (name ID 1) ที่เขียนอยู่ในไฟล์ฟอนต์ TrueType/OpenType */
static std::wstring FontFamilyFromData(const std::vector<uint8_t>& d) {
  auto u16 = [&](size_t o) { return o + 2 <= d.size() ? (unsigned)(d[o] << 8 | d[o + 1]) : 0u; };
  auto u32 = [&](size_t o) { return o + 4 <= d.size() ? ((unsigned)d[o] << 24 | (unsigned)d[o + 1] << 16 | (unsigned)d[o + 2] << 8 | d[o + 3]) : 0u; };
  if (d.size() < 12) return L"";
  unsigned tag = u32(0);
  if (tag != 0x00010000 && tag != 0x4F54544F && tag != 0x74727565) return L"";   // TrueType, 'OTTO', 'true'
  unsigned n = u16(4);
  for (unsigned i = 0; i < n; i++) {
    size_t rec = 12 + (size_t)i * 16;
    if (u32(rec) != 0x6E616D65) continue;   // ตาราง 'name'
    size_t off = u32(rec + 8), len = u32(rec + 12);
    if (off + len > d.size() || len < 6) return L"";
    unsigned cnt = u16(off + 2), strs = u16(off + 4);
    std::wstring mac;
    for (unsigned k = 0; k < cnt; k++) {
      size_t r = off + 6 + (size_t)k * 12;
      unsigned plat = u16(r), id = u16(r + 6), l = u16(r + 8), o = u16(r + 10);
      if (id != 1) continue;
      size_t st = off + strs + o;
      if (st + l > d.size()) continue;
      if (plat == 3 || plat == 0) {   // ชื่อแบบ UTF-16BE
        std::wstring w;
        for (unsigned j = 0; j + 1 < l; j += 2) w += (wchar_t)(d[st + j] << 8 | d[st + j + 1]);
        if (!w.empty()) return w;
      } else if (plat == 1 && mac.empty()) {
        for (unsigned j = 0; j < l; j++) mac += (wchar_t)d[st + j];
      }
    }
    return mac;
  }
  return L"";
}
/** ฟอนต์ที่ฝังมาในไฟล์ PDF: โหลดเข้าโปรแกรมนี้ (ไม่ได้ติดตั้งลงเครื่อง) แล้วคืนชื่อฟอนต์ให้ใช้ได้เหมือนฟอนต์ทั่วไป
 *  คืนค่าว่างเมื่อฟอนต์ไม่ได้ฝังมา อ่านชื่อไม่ได้ หรือแสดงตัวอักษรของข้อความนี้ได้ไม่ครบ
 *  (ฟอนต์ใน PDF มักถูกตัดเหลือเฉพาะตัวอักษรที่เอกสารใช้ และบางไฟล์ไม่มีตารางตัวอักษรเลย) */
static std::wstring LoadEmbeddedFont(FPDF_FONT pf, const std::string& key, const std::wstring& text) {
  static std::map<std::string, std::wstring> loaded;
  auto it = loaded.find(key);
  if (it == loaded.end()) {
    std::wstring face;
    size_t n = 0;
    if (FPDFFont_GetIsEmbedded(pf) == 1 && FPDFFont_GetFontData(pf, nullptr, 0, &n) && n > 512 && n < 64u * 1024 * 1024) {
      std::vector<uint8_t> d(n);
      size_t got = 0;
      if (FPDFFont_GetFontData(pf, d.data(), n, &got) && got == n) {
        face = FontFamilyFromData(d);
        DWORD cnt = 0;
        if (!face.empty() && (!AddFontMemResourceEx(d.data(), (DWORD)n, nullptr, &cnt) || !cnt)) face.clear();
      }
    }
    it = loaded.emplace(key, face).first;
  }
  const std::wstring& face = it->second;
  if (face.empty()) return L"";
  bool ok = false;
  HDC dc = GetDC(nullptr);
  LOGFONTW lf{}; lf.lfHeight = -20; lf.lfCharSet = DEFAULT_CHARSET; lstrcpynW(lf.lfFaceName, face.c_str(), LF_FACESIZE);
  if (HFONT f = CreateFontIndirectW(&lf)) {
    HGDIOBJ old = SelectObject(dc, f);
    wchar_t actual[LF_FACESIZE] = L"";
    GetTextFaceW(dc, LF_FACESIZE, actual);
    if (lstrcmpiW(actual, lf.lfFaceName) == 0 && !text.empty()) {   // ระบบไม่ได้แอบใช้ฟอนต์อื่นแทน
      std::vector<WORD> gi(text.size(), 0);
      int total = 0, shown = 0;
      if (GetGlyphIndicesW(dc, text.c_str(), (int)text.size(), gi.data(), GGI_MARK_NONEXISTING_GLYPHS) != GDI_ERROR)
        for (size_t i = 0; i < text.size(); i++) if (text[i] > 32) { total++; if (gi[i] != 0xFFFF) shown++; }
      ok = total > 0 && shown * 100 >= total * 97;
    }
    SelectObject(dc, old);
    DeleteObject(f);
  }
  ReleaseDC(nullptr, dc);
  return ok ? face : L"";
}
static void EditExistingText(int page, const ObjBox& hit) {
  std::vector<const ObjBox*> para = GetKeyState(VK_MENU) < 0 ? std::vector<const ObjBox*>{&hit} : ParagraphOf(page, hit);
  ObjBox box = *para[0], whole = *para[0];   // box = บรรทัดแรก ใช้เป็นหลักของฟอนต์ ขนาด และสี; whole = กรอบของทั้งย่อหน้า
  std::wstring firstText = BoxText(page, box), text = firstText;
  auto thai = [](wchar_t c) { return c >= 0x0E00 && c <= 0x0E7F; };
  for (size_t i = 1; i < para.size(); i++) {
    const ObjBox& ln = *para[i];
    std::wstring t = BoxText(page, ln);
    while (!text.empty() && text.back() == L' ') text.pop_back();
    size_t st = 0; while (st < t.size() && t[st] == L' ') st++;
    t = t.substr(st);
    // ภาษาไทยเขียนติดกันข้ามบรรทัด ส่วนภาษาอื่นคั่นคำด้วยช่องว่าง
    if (!text.empty() && !t.empty() && !(thai(text.back()) && thai(t[0]))) text += L' ';
    text += t;
    whole.l = min(whole.l, ln.l); whole.r = max(whole.r, ln.r); whole.b = min(whole.b, ln.b); whole.t = max(whole.t, ln.t);
    whole.parts.insert(whole.parts.end(), ln.parts.begin(), ln.parts.end());
  }
  bool multi = para.size() > 1, justified = para.size() > 2;
  for (size_t i = 0; i + 1 < para.size(); i++) if (whole.r - para[i]->r > 0.02f * (whole.r - whole.l) + 2) justified = false;
  double pitch = multi ? (double)(para.front()->t - para.back()->t) / (para.size() - 1) : 0;
  float fs = 12; FS_MATRIX m{1, 0, 0, 1, 0, 0};
  FPDFTextObj_GetFontSize(box.obj, &fs); FPDFPageObj_GetMatrix(box.obj, &m);
  double size = fs * sqrt((double)m.c * m.c + (double)m.d * m.d);
  if (size < 4 || size > 200) size = max(6.0, (double)(box.t - box.b) * 0.8);
  A.fontSize = floor(size * 2 + 0.5) / 2;
  unsigned int r = 0, g = 0, b = 0, al = 255;
  COLORREF col = FPDFPageObj_GetFillColor(box.obj, &r, &g, &b, &al) ? RGB(r, g, b) : RGB(0, 0, 0);
  // --- ฟอนต์เดิม: จับคู่ชื่อฟอนต์ใน PDF กับฟอนต์ที่ติดตั้งในเครื่อง และคงตัวหนา ตัวเอียงไว้เสมอ ---
  char fn[160] = ""; int weight = 0, angle = 0;
  FPDF_FONT pf = FPDFTextObj_GetFont(box.obj);
  if (pf) { FPDFFont_GetFontName(pf, fn, sizeof fn); weight = FPDFFont_GetWeight(pf); FPDFFont_GetItalicAngle(pf, &angle); }
  std::string name = fn;
  size_t plus = name.find('+'); if (plus != std::string::npos) name = name.substr(plus + 1);   // ตัดคำนำหน้าของฟอนต์ที่ฝังบางส่วน เช่น ABCDEF+
  std::string low = name; for (auto& ch : low) ch = (char)tolower((unsigned char)ch);
  auto has = [&](const char* k) { return low.find(k) != std::string::npos; };
  bool bold = weight >= 600 || has("bold") || has("black") || has("heavy") || has("demi");
  bool italic = angle != 0 || has("italic") || has("oblique");
  std::wstring face = _wgetenv(L"WPDF_NO_FONT_MATCH") ? L"" : MatchInstalledFont(name);   // ตัวแปรนี้ใช้ทดสอบทางฟอนต์ฝังบนเครื่องที่มีฟอนต์นั้นติดตั้งอยู่
  if (face.empty() && pf) face = LoadEmbeddedFont(pf, fn, text);   // ไม่ได้ติดตั้งในเครื่อง: ใช้ฟอนต์ที่ฝังมาในไฟล์เอง เพื่อให้หน้าตาเหมือนเดิม
  if (!face.empty()) lstrcpynW(A.textFont.lfFaceName, face.c_str(), LF_FACESIZE);   // ไม่มีในเครื่อง: ใช้ฟอนต์ที่เลือกอยู่แทน
  A.textFont.lfWeight = bold ? FW_BOLD : FW_NORMAL; A.textFont.lfItalic = italic;
  // --- ขนาดและตำแหน่ง: วัดจากรูปร่างจริงของข้อความ เพื่อให้ข้อความใหม่สูงเท่าของเดิมแม้ต้องใช้ฟอนต์อื่นแทน
  //     (ฟอนต์ไทยบางตัว เช่น TH Sarabun ตัวเล็กกว่าฟอนต์ทั่วไปมากที่ขนาดพอยต์เท่ากัน) ---
  double ox = 0, oy = size * 0.18;
  if (!firstText.empty()) {
    if (FPDF_PAGEOBJECT probe = MakeTextPath(firstText, 20, 0, 0)) {
      float pl = 0, pb = 0, pr = 0, pt2 = 0;
      if (FPDFPageObj_GetBounds(probe, &pl, &pb, &pr, &pt2) && pt2 - pb > 1) {
        size = min(200.0, max(4.0, 20.0 * (box.t - box.b) / (pt2 - pb)));
        A.fontSize = floor(size * 4 + 0.5) / 4;
        ox = -pl * A.fontSize / 20; oy = -pt2 * A.fontSize / 20;   // ระยะจากมุมกล่องพิมพ์ถึงขอบจริงของตัวอักษร
      }
      FPDFPageObj_Destroy(probe);
    }
  }
  double pwpt, phpt; A.pdf.PageSize(page, pwpt, phpt);
  A.textAlign = multi && justified ? 3 : 0;
  // ย่อหน้า: ข้อความไหลภายในความกว้างเดิมของย่อหน้า; บรรทัดเดียว: เผื่อที่ให้พิมพ์เพิ่มได้
  double wrap = multi ? (double)(whole.r - whole.l) + A.fontSize * 0.3 : max((double)(box.r - box.l) * 1.15 + 24, min(pwpt - 36 - box.l, 400.0));
  StartTextEdit(page, whole.l + ox, whole.t + oy, text, -1, false, wrap);
  A.te.cover = true; A.te.box = whole;   // ยังไม่แตะของเดิม: จะปิดทับเมื่อผู้ใช้ยืนยัน และไม่ทำอะไรถ้ากด Esc
  A.te.pitch = pitch;
  A.te.color = col;
  InvalidateRect(A.hText, nullptr, TRUE);
}
/** ดับเบิลคลิกข้อความที่พิมพ์ด้วยโปรแกรมนี้: แก้ต่อด้วยฟอนต์ ขนาด และสีเดิม */
static void EditAddedText(int idx) {
  Added a = A.added[idx];
  float l = 0, b = 0, r = 0, tp = 0; ObjBounds(a.obj, &l, &b, &r, &tp);
  A.textFont = a.font; A.fontSize = a.size; A.textAlign = a.align;
  StartTextEdit(a.page, l - a.ox, tp - a.oy, a.text, a.group, false, a.wrap);
  A.te.color = a.color; A.te.pitch = a.pitch;
  InvalidateRect(A.hText, nullptr, TRUE);
}
static void SetOrganize(bool on);
static int OrgHit(POINT pt);
static bool OnDblClick(POINT pt) {
  if (A.pdf.IsOpen() && A.organize) {  // ดับเบิลคลิกหน้าในกริด: ออกจากมุมมองกริดแล้วไปที่หน้านั้น
    int i = PtInRect(&A.rcView, pt) ? OrgHit(pt) : -1;
    if (i < 0) return false;
    A.drag = D_NONE; ReleaseCapture();
    SetOrganize(false); GoPage(i);
    return true;
  }
  if (!A.pdf.IsOpen() || A.locked || A.te.on || !PtInRect(&A.rcView, pt) || PtInRect(&A.rcFloat, pt) || PtInRect(&A.rcZoom, pt)) return false;
  if (A.tool != T_SELECT && A.tool != T_EDIT) return false;
  int page = PageAt(pt);
  if (page < 0) return false;
  for (int i = (int)A.added.size() - 1; i >= 0; i--) {
    RECT r = ObjRect(A.added[i]); InflateRect(&r, 3, 3);
    if (A.added[i].page == page && A.added[i].isText && PtInRect(&r, pt)) { A.drag = D_NONE; ReleaseCapture(); EditAddedText(i); return true; }
  }
  if (A.tool == T_EDIT) {
    if (const ObjBox* b = ObjectAt(page, pt, FPDF_PAGEOBJ_TEXT)) { ObjBox box = *b; A.drag = D_NONE; ReleaseCapture(); EditExistingText(page, box); return true; }
  }
  return false;
}

// ---------- โน้ตแปะ (comment ของ PDF: annotation ชนิด Text) ----------
static std::vector<NoteBox>& PageNotes(int page) {
  auto it = A.noteCache.find(page);
  if (it != A.noteCache.end()) return it->second;
  std::vector<NoteBox>& v = A.noteCache[page];
  // หน้าที่ยังไม่ได้เปิดดู: โหลดชั่วคราวเพื่ออ่าน comment แล้วปิด จะได้ไม่กินหน่วยความจำเมื่อสแกนทั้งเอกสาร
  bool temp = page >= (int)A.pdf.pages.size() || !A.pdf.pages[page];
  FPDF_PAGE p = temp ? FPDF_LoadPage(A.pdf.doc, page) : A.pdf.pages[page];
  int n = p ? FPDFPage_GetAnnotCount(p) : 0;
  auto str = [](FPDF_ANNOTATION an, const char* key) {
    unsigned long len = FPDFAnnot_GetStringValue(an, key, nullptr, 0);
    if (len <= 2) return std::wstring();
    std::vector<wchar_t> buf(len / 2 + 1, 0);
    FPDFAnnot_GetStringValue(an, key, (FPDF_WCHAR*)buf.data(), len);
    return std::wstring(buf.data());
  };
  for (int i = 0; i < n; i++) {
    FPDF_ANNOTATION an = FPDFPage_GetAnnot(p, i);
    if (!an) continue;
    int st = FPDFAnnot_GetSubtype(an);
    // เฉพาะ comment ที่ผู้อ่านเขียน: ไม่นับลิงก์ ช่องฟอร์ม และหน้าต่าง popup
    bool markup = st == FPDF_ANNOT_TEXT || st == FPDF_ANNOT_FREETEXT || st == FPDF_ANNOT_HIGHLIGHT || st == FPDF_ANNOT_UNDERLINE || st == FPDF_ANNOT_SQUIGGLY ||
                  st == FPDF_ANNOT_STRIKEOUT || st == FPDF_ANNOT_STAMP || st == FPDF_ANNOT_INK || st == FPDF_ANNOT_SQUARE || st == FPDF_ANNOT_CIRCLE ||
                  st == FPDF_ANNOT_LINE || st == FPDF_ANNOT_POLYGON || st == FPDF_ANNOT_POLYLINE || st == FPDF_ANNOT_CARET;
    FS_RECTF rc{};
    if (markup && FPDFAnnot_GetRect(an, &rc)) {
      NoteBox nb{i, st, page, min(rc.left, rc.right), min(rc.top, rc.bottom), max(rc.left, rc.right), max(rc.top, rc.bottom), str(an, "Contents"), str(an, "T"), L""};
      std::wstring m = str(an, "M");
      if (!m.empty()) nb.date = SigTime(std::string(m.begin(), m.end()));
      if (st == FPDF_ANNOT_TEXT || !nb.text.empty() || !nb.author.empty()) v.push_back(nb);
    }
    FPDFPage_CloseAnnot(an);
  }
  if (temp && p) FPDF_ClosePage(p);
  return v;
}
/** comment ทั้งเอกสาร เรียงตามหน้า (สแกนครั้งแรกที่เปิดแท็บ Comment; จำกัด 3000 หน้าแรก) */
static std::vector<NoteBox> AllNotes() {
  std::vector<NoteBox> all;
  int n = min(A.pdf.Count(), 3000);
  for (int i = 0; i < n; i++) for (auto& nb : PageNotes(i)) all.push_back(nb);
  return all;
}
static const wchar_t* NoteKind(int subtype) {
  switch (subtype) {
    case FPDF_ANNOT_TEXT: return T(L"โน้ต");
    case FPDF_ANNOT_FREETEXT: return T(L"กล่องข้อความ");
    case FPDF_ANNOT_HIGHLIGHT: return T(L"ไฮไลต์");
    case FPDF_ANNOT_UNDERLINE: case FPDF_ANNOT_SQUIGGLY: return T(L"ขีดเส้นใต้");
    case FPDF_ANNOT_STRIKEOUT: return T(L"ขีดฆ่า");
    case FPDF_ANNOT_STAMP: return T(L"ตราประทับ");
    case FPDF_ANNOT_INK: return T(L"ลายเส้น");
    default: return T(L"รูปทรง");
  }
}
static void AddNote(int page, double x, double y, const std::wstring& text) {
  FPDF_ANNOTATION an = FPDFPage_CreateAnnot(A.pdf.Page(page), FPDF_ANNOT_TEXT);
  if (!an) return;
  FS_RECTF rc{(float)x, (float)y, (float)x + 20, (float)y - 20};   // left, top, right, bottom
  FPDFAnnot_SetRect(an, &rc);
  FPDFAnnot_SetColor(an, FPDFANNOT_COLORTYPE_Color, 250, 190, 30, 255);
  FPDFAnnot_SetStringValue(an, "Contents", (FPDF_WIDESTRING)text.c_str());
  // ผู้เขียน = ชื่อผู้ใช้ Windows และชื่อเครื่อง, วันที่ = เวลาปัจจุบันพร้อมเขตเวลา (รูปแบบวันที่ของ PDF)
  wchar_t pc[128] = L""; DWORD pl = 128; GetComputerNameW(pc, &pl);
  std::wstring author = AuthorName() + (pc[0] && g_authorPc ? std::wstring(L" (") + pc + L")" : L"");
  FPDFAnnot_SetStringValue(an, "T", (FPDF_WIDESTRING)author.c_str());
  SYSTEMTIME st; GetLocalTime(&st);
  TIME_ZONE_INFORMATION tz; DWORD tzid = GetTimeZoneInformation(&tz);
  int bias = -(tz.Bias + (tzid == TIME_ZONE_ID_DAYLIGHT ? tz.DaylightBias : tz.StandardBias));
  wchar_t when[64]; swprintf(when, 64, L"D:%04d%02d%02d%02d%02d%02d%c%02d'%02d'", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, bias < 0 ? L'-' : L'+', abs(bias) / 60, abs(bias) % 60);
  FPDFAnnot_SetStringValue(an, "M", (FPDF_WIDESTRING)when);
  FPDFAnnot_SetFlags(an, FPDF_ANNOT_FLAG_PRINT | FPDF_ANNOT_FLAG_NOZOOM | FPDF_ANNOT_FLAG_NOROTATE);
  FPDFPage_CloseAnnot(an);
  PageChanged(page);
  Toast(T(L"เพิ่มโน้ตแล้ว เอาเมาส์ชี้ที่ไอคอนเพื่ออ่าน คลิกเพื่อลบ"));
}
static const NoteBox* NoteAt(int page, POINT pt) {
  if (page < 0) return nullptr;
  double x, y; DevToPage(page, pt, x, y);
  const NoteBox* best = nullptr;
  for (auto& n : PageNotes(page)) {
    if (x < n.l - 2 || x > n.r + 2 || y < n.b - 2 || y > n.t + 2) continue;
    if (!best || (n.r - n.l) * (n.t - n.b) < (best->r - best->l) * (best->t - best->b)) best = &n;
  }
  return best;
}
static void DeleteNote(int page, int annotIndex) {
  if (FPDFPage_RemoveAnnot(A.pdf.Page(page), annotIndex)) PageChanged(page);
}

static void FinishInk() {
  if (A.inkPage < 0 || A.ink.empty()) return;
  double x, y; DevToPage(A.inkPage, A.ink[0], x, y);
  FPDF_PAGEOBJECT p = FPDFPageObj_CreateNewPath((float)x, (float)y);
  if (A.ink.size() == 1) FPDFPath_LineTo(p, (float)x + 0.1f, (float)y);
  for (size_t i = 1; i < A.ink.size(); i++) { DevToPage(A.inkPage, A.ink[i], x, y); FPDFPath_LineTo(p, (float)x, (float)y); }
  COLORREF c = PALETTE[A.colorIdx];
  FPDFPageObj_SetStrokeColor(p, GetRValue(c), GetGValue(c), GetBValue(c), 255);
  FPDFPageObj_SetStrokeWidth(p, (float)A.thick);
  FPDFPageObj_SetLineJoin(p, FPDF_LINEJOIN_ROUND);
  FPDFPageObj_SetLineCap(p, FPDF_LINECAP_ROUND);
  FPDFPath_SetDrawMode(p, FPDF_FILLMODE_NONE, 1);
  AddObj(A.inkPage, p, A.nextGroup++);
  int page = A.inkPage;
  A.ink.clear(); A.inkPage = -1;
  PageChanged(page);
  Layout();
}
static void FinishHighlight() {
  if (A.selPage < 0 || A.selA < 0 || A.selB < 0) return;
  FPDF_TEXTPAGE tp = A.pdf.Text(A.selPage);
  int s = min(A.selA, A.selB), n = abs(A.selA - A.selB) + 1, cnt = FPDFText_CountRects(tp, s, n), g = A.nextGroup++, page = A.selPage;
  for (int k = 0; k < cnt; k++) {
    double l, t, r, b;
    if (!FPDFText_GetRect(tp, k, &l, &t, &r, &b)) continue;
    FPDF_PAGEOBJECT q = FPDFPageObj_CreateNewRect((float)l, (float)b, (float)(r - l), (float)(t - b));
    FPDFPageObj_SetFillColor(q, 255, 235, 60, 255);
    FPDFPageObj_SetBlendMode(q, "Multiply");
    FPDFPath_SetDrawMode(q, FPDF_FILLMODE_WINDING, 0);
    AddObj(page, q, g);
  }
  A.selPage = A.selA = A.selB = -1;
  if (cnt > 0) PageChanged(page);
  Layout();
}
/** จุดกึ่งกลางของส่วนที่มองเห็นของหน้าปัจจุบัน (พิกัดหน้า) */
static void ViewCenter(int page, double& x, double& y) {
  RECT r = PageRect(page), v; IntersectRect(&v, &r, &A.rcView);
  POINT c{(v.left + v.right) / 2, (v.top + v.bottom) / 2};
  DevToPage(page, c, x, y);
}
static FPDF_BITMAP LoadImageBitmap(const std::wstring& path, int& w, int& h) {
  Bitmap src(path.c_str());
  if (src.GetLastStatus() != Ok) return nullptr;
  UINT sz = src.GetPropertyItemSize(PropertyTagOrientation);
  if (sz) {
    std::vector<BYTE> buf(sz); PropertyItem* it = (PropertyItem*)buf.data();
    if (src.GetPropertyItem(PropertyTagOrientation, sz, it) == Ok && it->type == PropertyTagTypeShort) {
      static const RotateFlipType map[9] = { RotateNoneFlipNone, RotateNoneFlipNone, RotateNoneFlipX, Rotate180FlipNone, Rotate180FlipX, Rotate90FlipX, Rotate90FlipNone, Rotate270FlipX, Rotate270FlipNone };
      USHORT o = *(USHORT*)it->value;
      if (o >= 2 && o <= 8) src.RotateFlip(map[o]);
    }
  }
  w = src.GetWidth(); h = src.GetHeight();
  FPDF_BITMAP fb = FPDFBitmap_Create(w, h, 1);
  if (!fb) return nullptr;
  BitmapData bd{}; Rect rc(0, 0, w, h);
  bd.Width = w; bd.Height = h; bd.Stride = FPDFBitmap_GetStride(fb); bd.PixelFormat = PixelFormat32bppARGB; bd.Scan0 = FPDFBitmap_GetBuffer(fb);
  if (src.LockBits(&rc, ImageLockModeRead | ImageLockModeUserInputBuf, PixelFormat32bppARGB, &bd) != Ok) { FPDFBitmap_Destroy(fb); return nullptr; }
  src.UnlockBits(&bd);
  return fb;
}
/** วางรูปจากไฟล์ลงกลางส่วนที่มองเห็นของหน้าปัจจุบัน กว้าง frac ของหน้า (รูปที่มีพื้นโปร่งใสจะคงความโปร่งใส) */
static bool InsertImagePath(const std::wstring& path, double frac) {
  WaitCursor wc;
  int w = 0, h = 0, page = A.curPage;
  FPDF_BITMAP fb = LoadImageBitmap(path, w, h);
  if (!fb) { Error(T(L"เปิดรูปภาพไม่ได้")); return false; }
  FPDF_PAGEOBJECT img = FPDFPageObj_NewImageObj(A.pdf.doc);
  FPDFImageObj_SetBitmap(nullptr, 0, img, fb);
  FPDFBitmap_Destroy(fb);
  double pwpt, phpt; A.pdf.PageSize(page, pwpt, phpt);
  double iw = min(pwpt * frac, w * 0.75), ih = iw * h / w, cx, cy; ViewCenter(page, cx, cy);
  FPDFImageObj_SetMatrix(img, iw, 0, 0, ih, cx - iw / 2, cy - ih / 2);
  AddObj(page, img, A.nextGroup++);
  A.tool = T_SELECT; A.selIdx = (int)A.added.size() - 1;
  PageChanged(page); Layout();
  return true;
}
static void InsertImage() {
  auto f = OpenDialog(T(L"เลือกรูปภาพ"), F_IMG, false);
  if (!f.empty()) InsertImagePath(f[0], 0.4);
}

// ---------- จัดการลายเซ็น: เก็บได้หลายอัน ทั้งแบบวาดและแบบนำเข้าจากรูปภาพ (แยกจากการแทรกรูปลงเอกสาร) ----------
// เก็บที่ %AppData%\W-PDFViewer\signatures : ไฟล์ .sig = ลายเส้นที่วาด, .png = รูปลายเซ็นที่ตัดพื้นหลังสีขาวออกแล้ว
struct SavedSig { std::wstring path; bool image = false; std::vector<std::vector<PointF>> strokes; };
static std::wstring SigDir() {
  wchar_t p[MAX_PATH] = L""; SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, p);
  std::wstring d = std::wstring(p) + L"\\W-PDFViewer\\signatures";
  SHCreateDirectoryExW(nullptr, d.c_str(), nullptr);
  return d;
}
static std::wstring NewSigPath(const wchar_t* ext) {
  SYSTEMTIME st; GetLocalTime(&st);
  wchar_t n[80]; swprintf(n, 80, L"\\sig-%04d%02d%02d-%02d%02d%02d-%03d", (int)st.wYear, (int)st.wMonth, (int)st.wDay, (int)st.wHour, (int)st.wMinute, (int)st.wSecond, (int)st.wMilliseconds);
  return SigDir() + n + ext;
}
static bool SaveSigStrokes(const std::wstring& path, const std::vector<std::vector<PointF>>& strokes) {
  std::string s;
  for (auto& st : strokes) { for (auto& p : st) { char b[48]; snprintf(b, 48, "%.1f,%.1f;", p.X, p.Y); s += b; } s += "\n"; }
  return WriteFileBytes(path, Bytes(s.begin(), s.end()));
}
static std::vector<SavedSig> LoadSigs() {
  std::vector<SavedSig> out;
  std::wstring dir = SigDir();
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((dir + L"\\sig-*.*").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return out;
  do {
    SavedSig s; s.path = dir + L"\\" + fd.cFileName;
    std::wstring e = Ext(s.path);
    if (e == L"png") s.image = true;
    else if (e == L"sig") {
      Bytes b;
      if (!ReadFileBytes(s.path, b)) continue;
      std::string t(b.begin(), b.end());
      size_t pos = 0;
      while (pos < t.size()) {
        size_t e2 = t.find('\n', pos); if (e2 == std::string::npos) e2 = t.size();
        std::vector<PointF> st;
        size_t q = pos;
        while (q < e2) { float x = 0, y = 0; if (sscanf(t.c_str() + q, "%f,%f", &x, &y) == 2) st.push_back(PointF(x, y)); size_t semi = t.find(';', q); if (semi == std::string::npos || semi >= e2) break; q = semi + 1; }
        if (!st.empty()) s.strokes.push_back(st);
        pos = e2 + 1;
      }
      if (s.strokes.empty()) continue;
    } else continue;
    out.push_back(s);
  } while (FindNextFileW(h, &fd));
  FindClose(h);
  std::sort(out.begin(), out.end(), [](const SavedSig& a, const SavedSig& b) { return a.path < b.path; });
  return out;
}
/** นำเข้ารูปลายเซ็น: ทำพื้นหลังสีขาวหรือสีอ่อนให้โปร่งใส (รูปถ่ายลายเซ็นบนกระดาษ) ตัดขอบว่างรอบลายเซ็น แล้วบันทึกเป็น PNG
    รูปที่มีพื้นโปร่งใสอยู่แล้วจะไม่ถูกแตะสี */
static bool ImportSigImage(const std::wstring& src, const std::wstring& dst) {
  Bitmap in(src.c_str());
  if (in.GetLastStatus() != Ok || in.GetWidth() < 2 || in.GetHeight() < 2) return false;
  int w = in.GetWidth(), h = in.GetHeight();
  if (w > 1600) { h = (int)((double)h * 1600 / w); w = 1600; }
  Bitmap work(w, h, PixelFormat32bppARGB);
  { Graphics g(&work); g.SetInterpolationMode(InterpolationModeHighQualityBicubic); g.Clear(Color(0, 255, 255, 255)); g.DrawImage(&in, 0, 0, w, h); }
  BitmapData bd{}; Rect rc(0, 0, w, h);
  if (work.LockBits(&rc, ImageLockModeRead | ImageLockModeWrite, PixelFormat32bppARGB, &bd) != Ok) return false;
  bool hadAlpha = false;
  for (int y = 0; y < h && !hadAlpha; y++) { BYTE* p = (BYTE*)bd.Scan0 + y * bd.Stride; for (int x = 0; x < w; x++) if (p[x * 4 + 3] < 250) { hadAlpha = true; break; } }
  int x0 = w, y0 = h, x1 = -1, y1 = -1;
  for (int y = 0; y < h; y++) {
    BYTE* p = (BYTE*)bd.Scan0 + y * bd.Stride;
    for (int x = 0; x < w; x++) {
      BYTE* px = p + x * 4;
      if (!hadAlpha) {
        int lum = (px[2] * 30 + px[1] * 59 + px[0] * 11) / 100;
        px[3] = (BYTE)(lum >= 232 ? 0 : lum <= 160 ? 255 : (232 - lum) * 255 / 72);   // ยิ่งสว่างยิ่งโปร่งใส ขอบลายเส้นจึงเนียน
      }
      if (px[3] > 24) { x0 = min(x0, x); x1 = max(x1, x); y0 = min(y0, y); y1 = max(y1, y); }
    }
  }
  work.UnlockBits(&bd);
  if (x1 < x0 || y1 < y0) return false;   // ไม่มีอะไรเหลือ (รูปขาวทั้งรูป)
  x0 = max(0, x0 - 6); y0 = max(0, y0 - 6); x1 = min(w - 1, x1 + 6); y1 = min(h - 1, y1 + 6);
  Bitmap* crop = work.Clone(x0, y0, x1 - x0 + 1, y1 - y0 + 1, PixelFormat32bppARGB);
  CLSID png; bool ok = crop && EncoderClsid(L"image/png", &png) >= 0 && crop->Save(dst.c_str(), &png, nullptr) == Ok;
  delete crop;
  return ok;
}
struct SigDlg {
  std::vector<SavedSig> sigs; std::vector<Bitmap*> thumbs;
  int sel = -1, hotBtn = -1, scroll = 0, action = 0;
  bool done = false;
  RECT area{}; std::vector<std::pair<int, RECT>> btns;
};
static void SigDlgReload(SigDlg& d) {
  for (Bitmap* b : d.thumbs) delete b;
  d.thumbs.clear();
  d.sigs = LoadSigs();
  for (auto& s : d.sigs) {
    Bitmap* t = nullptr;
    if (s.image) {  // ย่อเก็บไว้ในหน่วยความจำ แล้วปล่อยไฟล์ทันที จะได้ลบไฟล์ได้
      Bitmap src(s.path.c_str());
      if (src.GetLastStatus() == Ok && src.GetWidth() > 0) {
        int w = src.GetWidth(), h = src.GetHeight(); double k = min(1.0, 420.0 / max(w, h));
        t = new Bitmap(max(1, (int)(w * k)), max(1, (int)(h * k)), PixelFormat32bppARGB);
        Graphics g(t); g.SetInterpolationMode(InterpolationModeHighQualityBicubic); g.DrawImage(&src, 0, 0, (INT)t->GetWidth(), (INT)t->GetHeight());
      }
    }
    d.thumbs.push_back(t);
  }
  if (d.sel >= (int)d.sigs.size()) d.sel = (int)d.sigs.size() - 1;
}
static RECT SigCard(const SigDlg& d, int i) {
  int cw = S(190), chh = S(112), gap = S(12);
  int x = d.area.left + (i % 3) * (cw + gap), y = d.area.top + (i / 3) * (chh + gap) - d.scroll;
  return RECT{x, y, x + cw, y + chh};
}
static LRESULT CALLBACK SigProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  SigDlg* d = (SigDlg*)GetWindowLongPtrW(h, GWLP_USERDATA);
  if (!d) return DefWindowProcW(h, m, w, l);
  auto btnAt = [&](POINT p) { for (auto& b : d->btns) if (PtInRect(&b.second, p)) return b.first; return 0; };
  auto act = [&](int id) {
    if (id == 1) {  // วาดใหม่
      std::vector<std::vector<PointF>> st;
      if (SignaturePad(h, st)) { SaveSigStrokes(NewSigPath(L".sig"), st); SigDlgReload(*d); d->sel = (int)d->sigs.size() - 1; }
    } else if (id == 2) {  // นำเข้าจากรูปภาพ
      wchar_t buf[MAX_PATH * 2] = L"";
      OPENFILENAMEW ofn{}; ofn.lStructSize = sizeof ofn; ofn.hwndOwner = h; ofn.lpstrFilter = F_IMG; ofn.lpstrFile = buf; ofn.nMaxFile = MAX_PATH * 2;
      ofn.lpstrTitle = T(L"เลือกรูปลายเซ็น"); ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
      if (GetOpenFileNameW(&ofn)) {
        WaitCursor wc;
        if (ImportSigImage(buf, NewSigPath(L".png"))) { SigDlgReload(*d); d->sel = (int)d->sigs.size() - 1; }
        else MessageBoxW(h, T(L"นำเข้ารูปนี้เป็นลายเซ็นไม่ได้"), APP, MB_OK | MB_ICONWARNING);
      }
    } else if (id == 3 && d->sel >= 0) {  // ลบ
      if (MessageBoxW(h, T(L"ลบลายเซ็นนี้ออกจากรายการ?"), APP, MB_YESNO | MB_ICONQUESTION) == IDYES) { DeleteFileW(d->sigs[d->sel].path.c_str()); SigDlgReload(*d); }
    } else if (id == 4 && d->sel >= 0) { d->action = 1; d->done = true; }
    else if (id == 5) d->done = true;
    InvalidateRect(h, nullptr, FALSE);
  };
  switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps; HDC pdc = BeginPaint(h, &ps);
      RECT cr; GetClientRect(h, &cr);
      HDC dc = CreateCompatibleDC(pdc); HBITMAP bmp = CreateCompatibleBitmap(pdc, cr.right, cr.bottom); HGDIOBJ old = SelectObject(dc, bmp);
      COLORREF bg = g_dark ? RGB(43, 45, 49) : RGB(255, 255, 255), foot = g_dark ? RGB(36, 38, 42) : RGB(245, 246, 249);
      FillRc(dc, cr, bg);
      Text(dc, T(L"ลายเซ็นของฉัน"), RECT{S(22), S(14), cr.right - S(22), S(46)}, TEXT, DT_LEFT, g_fontTitle);
      HRGN clip = CreateRectRgnIndirect(&d->area); SelectClipRgn(dc, clip);
      if (d->sigs.empty()) Text(dc, T(L"ยังไม่มีลายเซ็น กดวาดใหม่ หรือนำเข้าจากรูปภาพ"), d->area, MUTED, DT_CENTER);
      for (int i = 0; i < (int)d->sigs.size(); i++) {
        RECT c = SigCard(*d, i);
        if (c.bottom < d->area.top || c.top > d->area.bottom) continue;
        bool sel = i == d->sel;
        Color bd = C(sel ? ACCENT : LINE);
        FillRound(dc, c, S(8), Color(255, 255, 255, 255), &bd);   // พื้นขาวเสมอ ให้เห็นลายเซ็นเหมือนบนกระดาษ
        if (sel) { RECT in{c.left + 1, c.top + 1, c.right - 1, c.bottom - 1}; Graphics g(dc); g.SetSmoothingMode(SmoothingModeAntiAlias); Pen p(C(ACCENT), 2.0f); GraphicsPath gp; RoundPath(gp, RectF((REAL)in.left, (REAL)in.top, (REAL)(in.right - in.left - 1), (REAL)(in.bottom - in.top - 1)), (REAL)S(7)); g.DrawPath(&p, &gp); }
        Graphics g(dc); g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        REAL ax = (REAL)c.left + S(12), ay = (REAL)c.top + S(10), aw = (REAL)(c.right - c.left - S(24)), ah = (REAL)(c.bottom - c.top - S(20));
        if (d->sigs[i].image && d->thumbs[i]) {
          REAL bw = (REAL)d->thumbs[i]->GetWidth(), bh = (REAL)d->thumbs[i]->GetHeight(), k = min(aw / bw, ah / bh);
          g.DrawImage(d->thumbs[i], ax + (aw - bw * k) / 2, ay + (ah - bh * k) / 2, bw * k, bh * k);
        } else {
          float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
          for (auto& st : d->sigs[i].strokes) for (auto& p : st) { x0 = min(x0, p.X); y0 = min(y0, p.Y); x1 = max(x1, p.X); y1 = max(y1, p.Y); }
          REAL k = min(aw / max(1.0f, x1 - x0), ah / max(1.0f, y1 - y0)), ox = ax + (aw - (x1 - x0) * k) / 2, oy = ay + (ah - (y1 - y0) * k) / 2;
          Pen pen(Color(255, 20, 30, 110), max(1.2f, 2.2f * k)); pen.SetLineJoin(LineJoinRound); pen.SetStartCap(LineCapRound); pen.SetEndCap(LineCapRound);
          for (auto& st : d->sigs[i].strokes) { std::vector<PointF> pts; for (auto& p : st) pts.push_back(PointF(ox + (p.X - x0) * k, oy + (p.Y - y0) * k)); if (pts.size() > 1) g.DrawLines(&pen, pts.data(), (INT)pts.size()); }
        }
      }
      SelectClipRgn(dc, nullptr); DeleteObject(clip);
      RECT fr{0, cr.bottom - S(60), cr.right, cr.bottom}; FillRc(dc, fr, foot);
      RECT fl{0, fr.top, cr.right, fr.top + 1}; FillRc(dc, fl, LINE);
      for (auto& b : d->btns) {
        const wchar_t* t = b.first == 1 ? T(L"วาดใหม่") : b.first == 2 ? T(L"นำเข้าจากรูปภาพ") : b.first == 3 ? T(L"ลบ") : b.first == 4 ? T(L"วางลายเซ็น") : T(L"ยกเลิก");
        bool dis = (b.first == 3 || b.first == 4) && d->sel < 0, hot = b.first == d->hotBtn && !dis;
        if (b.first == 4) FillRound(dc, b.second, S(6), C(dis ? DISABLED : hot ? ACCENT_HOT : ACCENT));
        else { Color bd = C(LINE); FillRound(dc, b.second, S(6), C(hot ? HOVER : bg), &bd); }
        Text(dc, t, b.second, b.first == 4 ? ON_ACCENT : dis ? DISABLED : TEXT, DT_CENTER, g_fontBold);
      }
      BitBlt(pdc, 0, 0, cr.right, cr.bottom, dc, 0, 0, SRCCOPY);
      SelectObject(dc, old); DeleteObject(bmp); DeleteDC(dc);
      EndPaint(h, &ps);
      return 0;
    }
    case WM_MOUSEMOVE: { int b = btnAt(POINT{GET_X_LPARAM(l), GET_Y_LPARAM(l)}); if (b != d->hotBtn) { d->hotBtn = b; InvalidateRect(h, nullptr, FALSE); } return 0; }
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
      POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
      SetFocus(h);
      if (int b = btnAt(p)) { act(b); return 0; }
      if (PtInRect(&d->area, p)) {
        for (int i = 0; i < (int)d->sigs.size(); i++) { RECT c = SigCard(*d, i); if (PtInRect(&c, p)) { d->sel = i; if (m == WM_LBUTTONDBLCLK) act(4); break; } }
        InvalidateRect(h, nullptr, FALSE);
      }
      return 0;
    }
    case WM_MOUSEWHEEL: {
      int rows = ((int)d->sigs.size() + 2) / 3, total = rows * (S(112) + S(12));
      d->scroll = min(max(0, total - (int)(d->area.bottom - d->area.top)), max(0, d->scroll - GET_WHEEL_DELTA_WPARAM(w) * S(60) / WHEEL_DELTA));
      InvalidateRect(h, nullptr, FALSE);
      return 0;
    }
    case WM_KEYDOWN:
      if (w == VK_RETURN) act(4); else if (w == VK_ESCAPE) act(5); else if (w == VK_DELETE) act(3);
      else if ((w == VK_RIGHT || w == VK_DOWN) && d->sel + 1 < (int)d->sigs.size()) { d->sel++; InvalidateRect(h, nullptr, FALSE); }
      else if ((w == VK_LEFT || w == VK_UP) && d->sel > 0) { d->sel--; InvalidateRect(h, nullptr, FALSE); }
      return 0;
    case WM_CLOSE: d->done = true; return 0;
  }
  return DefWindowProcW(h, m, w, l);
}
static void PlaceSignatureStrokes();
/** เปิดหน้าจัดการลายเซ็น แล้ววางลายเซ็นที่เลือกลงบนหน้าปัจจุบัน */
static void SignatureManager() {
  static bool reg = false;
  HINSTANCE inst = GetModuleHandleW(nullptr);
  if (!reg) { WNDCLASSW wc{}; wc.style = CS_DBLCLKS; wc.lpfnWndProc = SigProc; wc.hInstance = inst; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = L"WPdfSigs"; RegisterClassW(&wc); reg = true; }
  SigDlg d;
  SigDlgReload(d);
  d.sel = d.sigs.empty() ? -1 : (int)d.sigs.size() - 1;   // เลือกอันล่าสุดไว้ให้
  int cw = S(22) * 2 + 3 * S(190) + 2 * S(12), chh = S(56) + 2 * (S(112) + S(12)) + S(8) + S(60);
  d.area = RECT{S(22), S(56), cw - S(22), chh - S(60) - S(8)};
  int by = chh - S(60) + S(14), bh = S(32), x = S(22);
  HDC sdc = GetDC(nullptr);
  auto left = [&](int id, const wchar_t* t) { int w = TextW(sdc, t, g_fontBold) + S(28); d.btns.push_back({id, RECT{x, by, x + w, by + bh}}); x += w + S(8); };
  left(1, T(L"วาดใหม่")); left(2, T(L"นำเข้าจากรูปภาพ")); left(3, T(L"ลบ"));
  int rx = cw - S(22);
  for (int id : {5, 4}) { const wchar_t* t = id == 4 ? T(L"วางลายเซ็น") : T(L"ยกเลิก"); int w = TextW(sdc, t, g_fontBold) + S(32); d.btns.push_back({id, RECT{rx - w, by, rx, by + bh}}); rx -= w + S(8); }
  ReleaseDC(nullptr, sdc);
  RECT o; GetWindowRect(A.hwnd, &o);
  RECT r{0, 0, cw, chh}; AdjustWindowRect(&r, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE);
  int ww = r.right - r.left, wh = r.bottom - r.top;
  HWND h = CreateWindowExW(WS_EX_DLGMODALFRAME, L"WPdfSigs", T(L"เซ็นเอกสาร"), WS_POPUP | WS_CAPTION | WS_SYSMENU, o.left + (o.right - o.left - ww) / 2, o.top + (o.bottom - o.top - wh) / 2, ww, wh, A.hwnd, nullptr, inst, nullptr);
  SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)&d);
  DarkTitle(h);
  EnableWindow(A.hwnd, FALSE);
  ShowWindow(h, SW_SHOW); SetFocus(h);
  MSG msg;
  while (!d.done) {
    BOOL got = GetMessageW(&msg, nullptr, 0, 0);
    if (got <= 0) { if (got == 0) PostQuitMessage((int)msg.wParam); break; }
    TranslateMessage(&msg); DispatchMessageW(&msg);
  }
  EnableWindow(A.hwnd, TRUE);
  SetForegroundWindow(A.hwnd);
  DestroyWindow(h);
  SavedSig pick; bool place = d.action == 1 && d.sel >= 0 && d.sel < (int)d.sigs.size();
  if (place) pick = d.sigs[d.sel];
  for (Bitmap* b : d.thumbs) delete b;
  if (!place) return;
  if (pick.image) { if (InsertImagePath(pick.path, 0.3)) Toast(T(L"ลากลายเซ็นไปวางตำแหน่งที่ต้องการ ลากมุมขวาล่างเพื่อปรับขนาด")); }
  else { A.signature = pick.strokes; PlaceSignatureStrokes(); }
}
static void InsertSignature() {
  if (!g_quiet) { SignatureManager(); return; }   // โหมดทดสอบ: วางลายเส้นที่เตรียมไว้โดยตรง
  PlaceSignatureStrokes();
}
static void PlaceSignatureStrokes() {
  float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
  for (auto& s : A.signature) for (auto& p : s) { x0 = min(x0, p.X); y0 = min(y0, p.Y); x1 = max(x1, p.X); y1 = max(y1, p.Y); }
  if (x1 - x0 < 2) return;
  int page = A.curPage; double pwpt, phpt, cx, cy; A.pdf.PageSize(page, pwpt, phpt); ViewCenter(page, cx, cy);
  double k = pwpt * 0.3 / (x1 - x0), ox = cx - (x1 - x0) * k / 2, oy = cy + (y1 - y0) * k / 2;
  FPDF_PAGEOBJECT p = nullptr;
  for (auto& s : A.signature) {
    if (s.empty()) continue;
    float px = (float)(ox + (s[0].X - x0) * k), py = (float)(oy - (s[0].Y - y0) * k);
    if (!p) p = FPDFPageObj_CreateNewPath(px, py); else FPDFPath_MoveTo(p, px, py);
    if (s.size() == 1) FPDFPath_LineTo(p, px + 0.1f, py);
    for (size_t i = 1; i < s.size(); i++) FPDFPath_LineTo(p, (float)(ox + (s[i].X - x0) * k), (float)(oy - (s[i].Y - y0) * k));
  }
  if (!p) return;
  FPDFPageObj_SetStrokeColor(p, 20, 30, 110, 255);
  FPDFPageObj_SetStrokeWidth(p, (float)max(0.8, 2.2 * k));
  FPDFPageObj_SetLineJoin(p, FPDF_LINEJOIN_ROUND);
  FPDFPageObj_SetLineCap(p, FPDF_LINECAP_ROUND);
  FPDFPath_SetDrawMode(p, FPDF_FILLMODE_NONE, 1);
  AddObj(page, p, A.nextGroup++);
  A.tool = T_SELECT; A.selIdx = (int)A.added.size() - 1;
  PageChanged(page); Layout();
  Toast(T(L"ลากลายเซ็นไปวางตำแหน่งที่ต้องการ ลากมุมขวาล่างเพื่อปรับขนาด"));
}

// ---------- building PDFs from other files ----------
static bool AppendImage(FPDF_DOCUMENT d, const std::wstring& path) {
  int w = 0, h = 0;
  FPDF_BITMAP fb = LoadImageBitmap(path, w, h);
  if (!fb) return false;
  double pw = w * 0.75, ph = h * 0.75, mw = pw > ph ? 842 : 595, mh = pw > ph ? 595 : 842, s = min(1.0, min(mw / pw, mh / ph));
  pw *= s; ph *= s;
  FPDF_PAGE page = FPDFPage_New(d, FPDF_GetPageCount(d), pw, ph);
  FPDF_PAGEOBJECT img = FPDFPageObj_NewImageObj(d);
  FPDFImageObj_SetBitmap(&page, 1, img, fb);
  FPDFBitmap_Destroy(fb);
  FPDFImageObj_SetMatrix(img, pw, 0, 0, ph, 0, 0);
  FPDFPage_InsertObject(page, img);
  FPDFPage_GenerateContent(page);
  FPDF_ClosePage(page);
  return true;
}
/** ต่อไฟล์ (PDF / รูป / Office) เข้าท้ายเอกสาร d; index < 0 = ต่อท้าย */
static bool AppendFile(FPDF_DOCUMENT d, const std::wstring& path, int index = -1) {
  std::wstring e = Ext(path), pdfPath = path, tmp;
  if (IsImageExt(e) && index < 0) return AppendImage(d, path);
  if (IsImageExt(e)) {
    FPDF_DOCUMENT t = FPDF_CreateNewDocument();
    bool ok = AppendImage(t, path) && FPDF_ImportPages(d, t, nullptr, index);
    FPDF_CloseDocument(t);
    return ok;
  }
  if (IsOfficeExt(e)) { tmp = TempFile(L".pdf"); if (!OfficeRun(L"topdf", path, tmp)) return false; pdfPath = tmp; }
  else if (e != L"pdf") return false;
  Bytes b; bool ok = false;
  if (ReadFileBytes(pdfPath, b)) {
    FPDF_DOCUMENT s = FPDF_LoadMemDocument(b.data(), (int)b.size(), nullptr);
    if (s) { ok = FPDF_ImportPages(d, s, nullptr, index < 0 ? FPDF_GetPageCount(d) : index); FPDF_CloseDocument(s); }
  }
  if (!tmp.empty()) DeleteFileW(tmp.c_str());
  return ok;
}
/** สร้างเอกสารใหม่จากไฟล์ตามลำดับ (เรียงตามชื่อไฟล์ก่อน เว้นแต่ keepOrder). ชื่อว่าง "" = เอกสารที่เปิดอยู่ ใช้จากหน่วยความจำ ไม่อ่านไฟล์บนดิสก์ */
static void BuildFromFiles(std::vector<std::wstring> files, bool keepOrder, const std::wstring& title) {
  if (files.empty()) return;
  WaitCursor wc;
  if (!keepOrder) std::sort(files.begin(), files.end());
  FPDF_DOCUMENT d = FPDF_CreateNewDocument();
  std::wstring failed;
  for (auto& f : files) {
    bool ok = f.empty() ? A.pdf.IsOpen() && FPDF_ImportPages(d, A.pdf.doc, nullptr, FPDF_GetPageCount(d)) : AppendFile(d, f);
    if (!ok) failed += L"\n" + (f.empty() ? A.title : BaseName(f));
  }
  if (FPDF_GetPageCount(d) == 0) { FPDF_CloseDocument(d); Error(T(L"สร้าง PDF ไม่สำเร็จ") + (failed.empty() ? L"" : T(L" ไฟล์ที่แปลงไม่ได้:") + failed)); return; }
  OpenNewDoc(d, title);
  if (!failed.empty()) Error(T(L"ข้ามไฟล์ที่แปลงไม่ได้:") + failed + T(L"\n(ไฟล์ Office ต้องมี Microsoft Office ในเครื่อง)"));
}
/** รายการไฟล์ที่จะรวม: เพิ่ม เอาออก ย้ายขึ้นลง ก่อนกดรวม. "" = เอกสารที่เปิดอยู่; คืน true เมื่อกดรวมและยังมีไฟล์เหลือ */
static bool MergeDialog(std::vector<std::wstring>& files) {
  if (g_quiet) return true;
  const int W = 560, H = 380;
  ModalState st;
  HWND dlg = CreateModal(A.hwnd, T(L"รวมไฟล์เป็น PDF เดียว"), W, H, &st);
  Child(dlg, L"STATIC", T(L"เรียงลำดับไฟล์ตามที่ต้องการ ไฟล์บนสุดจะเป็นส่วนแรกของเอกสาร"), 0, 16, 14, W - 32, 20, -1);
  HWND list = Child(dlg, L"LISTBOX", L"", WS_TABSTOP | WS_BORDER | WS_VSCROLL | LBS_NOINTEGRALHEIGHT, 16, 42, W - 48 - 120, H - 42 - 58, -1);
  const wchar_t* btn[] = {T(L"เพิ่มไฟล์…"), T(L"เอาออก"), T(L"ย้ายขึ้น"), T(L"ย้ายลง")};
  for (int i = 0; i < 4; i++) Child(dlg, L"BUTTON", btn[i], WS_TABSTOP, W - 16 - 120, 42 + i * 36, 120, 28, 201 + i);
  Child(dlg, L"BUTTON", T(L"รวมไฟล์"), WS_TABSTOP | BS_DEFPUSHBUTTON, W - 16 - 96 - 8 - 96, H - 42, 96, 28, IDOK);
  Child(dlg, L"BUTTON", T(L"ยกเลิก"), WS_TABSTOP, W - 16 - 96, H - 42, 96, 28, IDCANCEL);
  auto fill = [&](int sel) {
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    for (auto& f : files) SendMessageW(list, LB_ADDSTRING, 0, (LPARAM)(f.empty() ? T(L"(เอกสารที่เปิดอยู่) ") + A.title : BaseName(f)).c_str());
    SendMessageW(list, LB_SETCURSEL, sel, 0);
  };
  st.onCmd = [&](int id) {
    int i = (int)SendMessageW(list, LB_GETCURSEL, 0, 0), n = (int)files.size();
    if (id == 201) {
      auto more = OpenDialog(T(L"เลือกไฟล์ที่จะรวม (เลือกได้หลายไฟล์)"), F_ANY, true, dlg);
      std::sort(more.begin(), more.end());
      files.insert(files.end(), more.begin(), more.end());
      if (!more.empty()) fill(n);
    }
    else if (i < 0 || i >= n) return;
    else if (id == 202) { files.erase(files.begin() + i); fill(min(i, n - 2)); }
    else if (id == 203 && i > 0) { std::swap(files[i], files[i - 1]); fill(i - 1); }
    else if (id == 204 && i + 1 < n) { std::swap(files[i], files[i + 1]); fill(i + 1); }
  };
  fill(0);
  SetFocus(list);
  bool ok = RunModal(A.hwnd, dlg, &st) == IDOK;
  DestroyWindow(dlg);
  return ok && !files.empty();
}

// ---------- page / document tools ----------
static void Reorder(const std::vector<int>& order) {
  PushDocUndo();
  FPDF_DOCUMENT d = FPDF_CreateNewDocument();
  if (!FPDF_ImportPagesByIndex(d, A.pdf.doc, order.data(), (unsigned long)order.size(), 0)) { FPDF_CloseDocument(d); Error(T(L"ย้ายหน้าไม่สำเร็จ")); return; }
  A.pdf.Adopt(d);
  DocChanged(true);
  SetDirty(true);
}
static void MovePage(int n, int delta) {
  int cnt = A.pdf.Count(), to = n + delta;
  if (to < 0 || to >= cnt) return;
  std::vector<int> order(cnt);
  for (int i = 0; i < cnt; i++) order[i] = i;
  std::swap(order[n], order[to]);
  Reorder(order);
  GoPage(to);
}
static void RotatePages(int from, int to) {
  PushDocUndo();
  for (int i = from; i <= to; i++) {
    FPDF_PAGE p = A.pdf.Page(i);
    if (p) { FPDFPage_SetRotation(p, (FPDFPage_GetRotation(p) + 1) % 4); FPDFPage_GenerateContent(p); }
  }
  DocChanged(true);
  SetDirty(true);
}
static void DeletePage(int n) {
  if (A.pdf.Count() < 2) { Error(T(L"เอกสารต้องมีอย่างน้อย 1 หน้า")); return; }
  if (!Ask(T(L"ลบหน้า ") + std::to_wstring(n + 1) + T(L" ออกจากเอกสาร?"))) return;
  PushDocUndo();
  A.pdf.ClosePages();
  FPDFPage_Delete(A.pdf.doc, n);
  DocChanged(true);
  SetDirty(true);
}
static bool SavePagesAs(const std::vector<int>& idx, const std::wstring& path) {
  FPDF_DOCUMENT d = FPDF_CreateNewDocument();
  MemWriter w;
  bool ok = FPDF_ImportPagesByIndex(d, A.pdf.doc, idx.data(), (unsigned long)idx.size(), 0) && FPDF_SaveAsCopy(d, &w, 0) && WriteFileBytes(path, w.data);
  FPDF_CloseDocument(d);
  return ok;
}
static void ExtractPage(int n) {
  std::wstring p = SaveDialog(Stem(A.title) + T(L"-หน้า-") + std::to_wstring(n + 1) + L".pdf", F_PDF, L"pdf");
  if (p.empty()) return;
  if (SavePagesAs({n}, p)) Toast(T(L"บันทึกแล้ว: ") + BaseName(p)); else Error(T(L"แยกหน้าไม่สำเร็จ"));
}
// ---------- แยกไฟล์ ----------
struct SplitPart { std::wstring name; std::vector<int> pages; };
static std::vector<int> ParsePages(const std::wstring& s, int count);
static std::wstring Trimmed(std::wstring s);
/** แบ่งเอกสารที่เปิดอยู่เป็นส่วน ๆ: 0 = ทุก N หน้า, 1 = ช่วงหน้า (คั่นด้วย , ช่วงละ 1 ไฟล์), 2 = bookmark ระดับบนสุด,
    3 = หน้าที่เลือกรวมเป็นไฟล์เดียว. แบ่งไม่ได้: คืนรายการว่างพร้อมเหตุผลใน err */
static std::vector<SplitPart> SplitPlan(int mode, const std::wstring& arg, std::wstring& err) {
  std::vector<SplitPart> parts;
  int n = A.pdf.Count();
  std::wstring stem = Stem(A.title);
  auto span = [](int from, int to) { std::vector<int> p; for (int j = from; j < to; j++) p.push_back(j); return p; };
  auto rangeName = [&](const std::vector<int>& p) { return stem + L"-" + std::to_wstring(p.front() + 1) + (p.size() > 1 ? L"-" + std::to_wstring(p.back() + 1) : L""); };
  if (mode == 0) {
    int k = _wtoi(arg.c_str());
    if (k < 1) { err = T(L"จำนวนหน้าต่อไฟล์ต้องเป็นตัวเลขตั้งแต่ 1 ขึ้นไป"); return {}; }
    for (int i = 0; i < n; i += k) { auto p = span(i, min(n, i + k)); parts.push_back({rangeName(p), p}); }
  } else if (mode == 1 || mode == 3) {
    std::vector<int> all;
    for (size_t pos = 0; pos <= arg.size();) {
      size_t e = arg.find_first_of(L",;", pos); if (e == std::wstring::npos) e = arg.size();
      std::wstring g = Trimmed(arg.substr(pos, e - pos));
      pos = e + 1;
      if (g.empty()) continue;
      auto p = ParsePages(g, n);
      if (p.empty()) { err = T(L"ช่วงหน้าไม่ถูกต้อง: ") + g; return {}; }
      if (mode == 1) parts.push_back({rangeName(p), p}); else all.insert(all.end(), p.begin(), p.end());
    }
    if (!all.empty()) parts.push_back({stem + T(L"-หน้าที่เลือก"), all});
  } else {
    if (!A.bmLoaded) LoadBookmarks();
    std::vector<std::pair<int, std::wstring>> starts;   // หน้าแรกของแต่ละ bookmark ระดับบนสุด
    for (auto& b : A.bms) if (b.level == 0 && b.page >= 0 && b.page < n) starts.push_back({b.page, b.title});
    std::stable_sort(starts.begin(), starts.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    starts.erase(std::unique(starts.begin(), starts.end(), [](const auto& a, const auto& b) { return a.first == b.first; }), starts.end());
    if (starts.empty()) { err = T(L"เอกสารนี้ไม่มี bookmark"); return {}; }
    starts[0].first = 0;   // หน้าก่อน bookmark แรก (เช่น หน้าปก) รวมไว้ในไฟล์แรก
    for (size_t k = 0; k < starts.size(); k++)
      parts.push_back({stem + L"-" + std::to_wstring(k + 1) + L" " + starts[k].second, span(starts[k].first, k + 1 < starts.size() ? starts[k + 1].first : n)});
  }
  if (parts.empty()) err = T(L"ไม่มีหน้าที่จะแยก");
  return parts;
}
/** ชื่อไฟล์ที่ Windows ยอมรับ: แทนอักขระต้องห้ามด้วย _ ตัดจุดและช่องว่างท้ายชื่อ ยาวไม่เกิน 100 ตัว */
static std::wstring SafeName(std::wstring s) {
  for (auto& c : s) if (c < 32 || wcschr(L"\\/:*?\"<>|", c)) c = L'_';
  if (s.size() > 100) s.resize(100);
  while (!s.empty() && (s.back() == L'.' || s.back() == L' ')) s.pop_back();
  return s.empty() ? L"_" : s;
}
/** เขียนแต่ละส่วนเป็นไฟล์ PDF ในโฟลเดอร์ dir (ชื่อซ้ำกันในรอบเดียวกันจะเติม (2), (3) …); คืนจำนวนไฟล์ที่เขียนได้ */
static int WriteParts(const std::vector<SplitPart>& parts, const std::wstring& dir) {
  WaitCursor wc;
  std::set<std::wstring> used;
  int ok = 0;
  for (auto& p : parts) {
    std::wstring base = SafeName(p.name), name = base, key;
    for (int k = 2;; k++) {
      key = name; CharLowerBuffW(&key[0], (DWORD)key.size());
      if (used.insert(key).second) break;
      name = base + L" (" + std::to_wstring(k) + L")";
    }
    if (SavePagesAs(p.pages, dir + L"\\" + name + L".pdf")) ok++;
  }
  return ok;
}
static void InsertFiles(int after) {
  auto files = OpenDialog(T(L"เลือกไฟล์ที่จะแทรก"), F_ANY, true);
  if (files.empty()) return;
  WaitCursor wc;
  std::sort(files.begin(), files.end());
  PushDocUndo();
  A.pdf.ClosePages();
  int at = after + 1; std::wstring failed;
  for (auto& f : files) {
    int before = A.pdf.Count();
    if (!AppendFile(A.pdf.doc, f, at)) failed += L"\n" + BaseName(f);
    at += A.pdf.Count() - before;
  }
  DocChanged(true);
  SetDirty(true);
  if (!failed.empty()) Error(T(L"แทรกไฟล์ต่อไปนี้ไม่ได้:") + failed);
}
static int EncoderClsid(const wchar_t* mime, CLSID* clsid) {
  UINT n = 0, size = 0;
  GetImageEncodersSize(&n, &size);
  if (!size) return -1;
  std::vector<BYTE> buf(size);
  ImageCodecInfo* info = (ImageCodecInfo*)buf.data();
  GetImageEncoders(n, size, info);
  for (UINT i = 0; i < n; i++) if (wcscmp(info[i].MimeType, mime) == 0) { *clsid = info[i].Clsid; return (int)i; }
  return -1;
}
static void PdfToJpg() {
  std::wstring dir = PickFolder(T(L"เลือกโฟลเดอร์สำหรับเก็บรูป JPG (1 หน้าต่อ 1 รูป, 150 dpi)"));
  if (dir.empty()) return;
  WaitCursor wc;
  CLSID jpg; if (EncoderClsid(L"image/jpeg", &jpg) < 0) return;
  EncoderParameters ep; ULONG q = 90;
  ep.Count = 1; ep.Parameter[0].Guid = EncoderQuality; ep.Parameter[0].Type = EncoderParameterValueTypeLong; ep.Parameter[0].NumberOfValues = 1; ep.Parameter[0].Value = &q;
  int ok = 0, n = A.pdf.Count();
  for (int i = 0; i < n; i++) {
    double w, h; A.pdf.PageSize(i, w, h);
    int pw = (int)(w * 150 / 72), ph = (int)(h * 150 / 72);
    HBITMAP bmp = RenderPage(i, pw, ph);
    if (!bmp) continue;
    Bitmap* b = Bitmap::FromHBITMAP(bmp, nullptr);
    std::wstring out = dir + L"\\" + Stem(A.title) + L"-" + std::to_wstring(i + 1) + L".jpg";
    if (b && b->Save(out.c_str(), &jpg, &ep) == Ok) ok++;
    delete b;
    DeleteObject(bmp);
  }
  Toast(T(L"บันทึกรูปแล้ว ") + std::to_wstring(ok) + T(L" ไฟล์"));
}
static void PdfToText() {
  std::wstring p = SaveDialog(Stem(A.title) + L".txt", F_TXT, L"txt");
  if (p.empty()) return;
  WaitCursor wc;
  std::wstring all;
  for (int i = 0; i < A.pdf.Count(); i++) {
    FPDF_TEXTPAGE tp = A.pdf.Text(i);
    int n = tp ? FPDFText_CountChars(tp) : 0;
    if (n > 0) { std::vector<unsigned short> buf(n + 1); FPDFText_GetText(tp, 0, n, buf.data()); all.append((const wchar_t*)buf.data()); }
    all += L"\r\n\r\n";
    if (i != A.curPage) A.pdf.DropText(i);
  }
  std::string u = "\xEF\xBB\xBF" + Utf8(all);
  if (WriteFileBytes(p, Bytes(u.begin(), u.end()))) Toast(T(L"บันทึกแล้ว: ") + BaseName(p)); else Error(T(L"บันทึกไฟล์ไม่สำเร็จ"));
}
static void PdfToWord() {
  std::wstring p = SaveDialog(Stem(A.title) + L".docx", F_DOCX, L"docx");
  if (p.empty()) return;
  WaitCursor wc;
  std::wstring tmp = TempFile(L".pdf"); MemWriter w;
  bool ok = FPDF_SaveAsCopy(A.pdf.doc, &w, 0) && WriteFileBytes(tmp, w.data);
  DeleteFileW(p.c_str());
  ok = ok && OfficeRun(L"pdf2word", tmp, p);
  DeleteFileW(tmp.c_str());
  if (ok) Toast(T(L"บันทึกแล้ว: ") + BaseName(p)); else Error(T(L"แปลงเป็น Word ไม่สำเร็จ (ต้องมี Microsoft Word 2013 ขึ้นไปในเครื่อง)"));
}
static void AddPageNumbers() {
  if (!Ask(T(L"ใส่เลขหน้าที่กึ่งกลางด้านล่างของทุกหน้า?"))) return;
  WaitCursor wc;
  int n = A.pdf.Count(), g = A.nextGroup++;
  for (int i = 0; i < n; i++) {
    double w, h; A.pdf.PageSize(i, w, h);
    FPDF_PAGEOBJECT t = MakeText(std::to_wstring(i + 1) + L" / " + std::to_wstring(n), 10, RGB(70, 70, 70));
    if (!t) { Error(T(L"โหลดฟอนต์ไม่ได้")); return; }
    float l, b, r, tp; FPDFPageObj_GetBounds(t, &l, &b, &r, &tp);
    FPDFPageObj_Transform(t, 1, 0, 0, 1, (w - (r - l)) / 2 - l, 22 - b);
    AddObj(i, t, g);
    A.pdf.Commit(i);
  }
  ClearCache(); SetDirty(true); Layout(); Redraw();
  Toast(T(L"ใส่เลขหน้าแล้ว (Ctrl+Z เพื่อยกเลิก)"));
}
static void AddWatermark() {
  std::wstring s = L"CONFIDENTIAL";
  if (!InputBox(A.hwnd, T(L"ใส่ลายน้ำ"), T(L"ข้อความลายน้ำ (วางเฉียงกลางทุกหน้า)"), s) || s.empty()) return;
  WaitCursor wc;
  int n = A.pdf.Count(), g = A.nextGroup++;
  for (int i = 0; i < n; i++) {
    double w, h; A.pdf.PageSize(i, w, h);
    FPDF_PAGEOBJECT t = MakeText(s, 60, RGB(150, 150, 150), 90);
    if (!t) { Error(T(L"โหลดฟอนต์ไม่ได้")); return; }
    float l, b, r, tp; FPDFPageObj_GetBounds(t, &l, &b, &r, &tp);
    FPDFPageObj_Transform(t, 1, 0, 0, 1, -l, -b);   // ย้ายมุมซ้ายล่างของข้อความมาที่จุดกำเนิดก่อนหมุน
    double tw = r - l, th = tp - b, k = min(1.0, w * 0.8 / max(1.0, tw)), c = 0.7071 * k, sn = 0.7071 * k;
    FPDFPageObj_Transform(t, c, sn, -sn, c, w / 2 - (c * tw / 2 - sn * th / 2), h / 2 - (sn * tw / 2 + c * th / 2));
    AddObj(i, t, g);
    A.pdf.Commit(i);
  }
  ClearCache(); SetDirty(true); Layout(); Redraw();
  Toast(T(L"ใส่ลายน้ำแล้ว (Ctrl+Z เพื่อยกเลิก)"));
}

// ---------- กล่องตั้งค่าแบบรายการช่องกรอก (ใช้กับครอบตัดหน้า หัวท้ายกระดาษ การตั้งค่า รหัสผ่าน ฯลฯ) ----------
enum { DF_HEAD, DF_TEXT, DF_CHECK, DF_COMBO, DF_NOTE, DF_PASS };
struct DlgField { int kind; std::wstring label; std::wstring* text = nullptr; int* value = nullptr; std::vector<std::wstring> items; HWND h = nullptr; };
/** แสดงกล่องตั้งค่า; คืน true เมื่อกดตกลง และเขียนค่ากลับลงตัวแปรของแต่ละช่อง. โหมดทดสอบใช้ค่าเริ่มต้นโดยไม่แสดงกล่อง */
static bool FieldsDialog(const wchar_t* title, std::vector<DlgField>& f, const wchar_t* okText = nullptr, int width = 480);   // ตัวจริงอยู่ถัดจากหน้าตั้งค่า: วาดเองตามธีม
static void SplitDoc() {
  static int mode = 0;
  static std::wstring arg = L"1";
  std::vector<DlgField> f = {
    {DF_COMBO, T(L"แยกตาม"), nullptr, &mode, {T(L"ทุก N หน้า (ไฟล์ละ N หน้า)"), T(L"ช่วงหน้า (ช่วงละ 1 ไฟล์)"), T(L"bookmark ระดับบนสุด (หัวข้อละ 1 ไฟล์)"), T(L"หน้าที่เลือก รวมเป็นไฟล์เดียว")}},
    {DF_TEXT, T(L"จำนวนหน้า หรือช่วงหน้า"), &arg},
    {DF_NOTE, T(L"ทุก N หน้า: ใส่ตัวเลข เช่น 1 หรือ 2")},
    {DF_NOTE, T(L"ช่วงหน้า หรือหน้าที่เลือก: เช่น 1-3, 4-7, 8-")}};
  if (!FieldsDialog(T(L"แยกไฟล์ PDF"), f, T(L"แยกไฟล์"), 540)) return;
  std::wstring err;
  auto parts = SplitPlan(mode, arg, err);
  if (parts.empty()) { Error(err); return; }
  if (mode == 3) {
    std::wstring p = SaveDialog(SafeName(parts[0].name) + L".pdf", F_PDF, L"pdf");
    if (p.empty()) return;
    if (SavePagesAs(parts[0].pages, p)) Toast(T(L"บันทึกแล้ว: ") + BaseName(p)); else Error(T(L"แยกหน้าไม่สำเร็จ"));
    return;
  }
  std::wstring dir = PickFolder(T(L"เลือกโฟลเดอร์สำหรับเก็บไฟล์ที่แยก"));
  if (dir.empty()) return;
  Toast(T(L"แยกแล้ว ") + std::to_wstring(WriteParts(parts, dir)) + T(L" ไฟล์"));
}
/** กรอบที่มองเห็นของหน้าในพิกัดของ PDF (CropBox ถ้ามี ไม่งั้น MediaBox) */
static void VisibleBox(FPDF_PAGE p, float& l, float& b, float& r, float& t) {
  if (!FPDFPage_GetCropBox(p, &l, &b, &r, &t) && !FPDFPage_GetMediaBox(p, &l, &b, &r, &t)) { l = 0; b = 0; r = 595; t = 842; }
  if (r < l) std::swap(l, r);
  if (t < b) std::swap(b, t);
}
/** ย้ายวัตถุให้มุมซ้ายล่างอยู่ที่ (X, Y) นับจากมุมซ้ายล่างของหน้าตามที่ตามองเห็น และตั้งตรงเสมอแม้หน้าถูกหมุน */
static void PlaceVisual(FPDF_PAGE p, FPDF_PAGEOBJECT o, double X, double Y) {
  float l, b, r, t; VisibleBox(p, l, b, r, t);
  float ol, ob, orr, ot; FPDFPageObj_GetBounds(o, &ol, &ob, &orr, &ot);
  FPDFPageObj_Transform(o, 1, 0, 0, 1, -ol, -ob);
  switch (FPDFPage_GetRotation(p)) {
    case 1: FPDFPageObj_Transform(o, 0, 1, -1, 0, r - Y, b + X); break;
    case 2: FPDFPageObj_Transform(o, -1, 0, 0, -1, r - X, t - Y); break;
    case 3: FPDFPageObj_Transform(o, 0, -1, 1, 0, l + Y, t - X); break;
    default: FPDFPageObj_Transform(o, 1, 0, 0, 1, l + X, b + Y);
  }
}
// ---------- ครอบตัดหน้า ----------
static void CropPages() {
  static std::wstring mt = L"0", mb = L"0", ml = L"0", mr = L"0";
  static int scope = 0, reset = 0;
  if (g_quiet) mt = mb = ml = mr = L"20";   // โหมดทดสอบ
  std::vector<DlgField> f = {
    {DF_NOTE, T(L"ระยะที่จะตัดออกจากขอบแต่ละด้าน หน่วยเป็นมิลลิเมตร")},
    {DF_TEXT, T(L"ด้านบน"), &mt}, {DF_TEXT, T(L"ด้านล่าง"), &mb}, {DF_TEXT, T(L"ด้านซ้าย"), &ml}, {DF_TEXT, T(L"ด้านขวา"), &mr},
    {DF_COMBO, T(L"ใช้กับ"), nullptr, &scope, {T(L"หน้าปัจจุบัน"), T(L"ทุกหน้า")}},
    {DF_CHECK, T(L"คืนขนาดหน้าเดิม (ยกเลิกการครอบตัด)"), nullptr, &reset}};
  if (!FieldsDialog(T(L"ครอบตัดหน้า"), f)) return;
  const double k = 72.0 / 25.4;
  double vt = max(0.0, _wtof(mt.c_str())) * k, vb = max(0.0, _wtof(mb.c_str())) * k, vl = max(0.0, _wtof(ml.c_str())) * k, vr = max(0.0, _wtof(mr.c_str())) * k;
  if (!reset && vt + vb + vl + vr <= 0) return;
  WaitCursor wc;
  PushDocUndo();
  int from = scope ? 0 : A.curPage, to = scope ? A.pdf.Count() - 1 : A.curPage, skipped = 0;
  for (int i = from; i <= to; i++) {
    FPDF_PAGE p = A.pdf.Page(i);
    if (!p) continue;
    float l, b, r, t;
    if (reset) { if (FPDFPage_GetMediaBox(p, &l, &b, &r, &t)) FPDFPage_SetCropBox(p, l, b, r, t); continue; }
    VisibleBox(p, l, b, r, t);
    double dl = vl, db = vb, dr = vr, dt = vt;   // ระยะตามที่ตามองเห็น แปลงเป็นด้านของหน้าก่อนหมุน
    switch (FPDFPage_GetRotation(p)) {
      case 1: dl = vt; dt = vr; dr = vb; db = vl; break;
      case 2: dl = vr; dt = vb; dr = vl; db = vt; break;
      case 3: dl = vb; dt = vl; dr = vt; db = vr; break;
    }
    if (r - l - dl - dr < 36 || t - b - dt - db < 36) { skipped++; continue; }   // เหลือน้อยกว่าครึ่งนิ้ว: ไม่ตัด
    FPDFPage_SetCropBox(p, (float)(l + dl), (float)(b + db), (float)(r - dr), (float)(t - dt));
  }
  DocChanged(true);
  SetDirty(true);
  Toast(skipped ? T(L"ครอบตัดแล้ว บางหน้าถูกข้ามเพราะระยะตัดมากกว่าขนาดหน้า") : reset ? T(L"คืนขนาดหน้าเดิมแล้ว") : T(L"ครอบตัดหน้าแล้ว (Ctrl+Z เพื่อยกเลิก)"));
}
// ---------- หัวกระดาษและท้ายกระดาษ ----------
static std::wstring ReplaceAll(std::wstring s, const std::wstring& a, const std::wstring& b) {
  for (size_t i = s.find(a); i != std::wstring::npos; i = s.find(a, i + b.size())) s.replace(i, a.size(), b);
  return s;
}
static void AddHeaderFooter() {
  static std::wstring hl, hc, hr, fl, fc = L"<page> / <pages>", fr, size = L"10", margin = L"10";
  static int scope = 0;
  if (g_quiet) { hl = L"<file>"; hr = L"<date>"; }   // โหมดทดสอบ
  std::vector<DlgField> f = {
    {DF_HEAD, T(L"หัวกระดาษ")}, {DF_TEXT, T(L"ชิดซ้าย"), &hl}, {DF_TEXT, T(L"กึ่งกลาง"), &hc}, {DF_TEXT, T(L"ชิดขวา"), &hr},
    {DF_HEAD, T(L"ท้ายกระดาษ")}, {DF_TEXT, T(L"ชิดซ้าย"), &fl}, {DF_TEXT, T(L"กึ่งกลาง"), &fc}, {DF_TEXT, T(L"ชิดขวา"), &fr},
    {DF_NOTE, T(L"ใส่ <page> เลขหน้า  <pages> จำนวนหน้า  <date> วันที่  <file> ชื่อไฟล์")},
    {DF_TEXT, T(L"ขนาดตัวอักษร (pt)"), &size}, {DF_TEXT, T(L"ระยะจากขอบกระดาษ (มม.)"), &margin},
    {DF_COMBO, T(L"ใช้กับ"), nullptr, &scope, {T(L"ทุกหน้า"), T(L"ทุกหน้ายกเว้นหน้าแรก"), T(L"หน้าปัจจุบัน")}}};
  if (!FieldsDialog(T(L"หัวกระดาษและท้ายกระดาษ"), f)) return;
  if (hl.empty() && hc.empty() && hr.empty() && fl.empty() && fc.empty() && fr.empty()) return;
  WaitCursor wc;
  double fs = min(72.0, max(5.0, _wtof(size.c_str()))), mg = max(0.0, _wtof(margin.c_str())) * 72.0 / 25.4;
  SYSTEMTIME st; GetLocalTime(&st);
  wchar_t date[40]; swprintf(date, 40, L"%04d-%02d-%02d", (int)st.wYear, (int)st.wMonth, (int)st.wDay);
  int n = A.pdf.Count(), g = A.nextGroup++;
  int from = scope == 2 ? A.curPage : scope == 1 ? 1 : 0, to = scope == 2 ? A.curPage : n - 1;
  const std::wstring* cells[6] = {&hl, &hc, &hr, &fl, &fc, &fr};
  BeginAction();
  for (int i = from; i <= to; i++) {
    FPDF_PAGE p = A.pdf.Page(i);
    if (!p) continue;
    double w, h; A.pdf.PageSize(i, w, h);
    bool any = false;
    for (int c = 0; c < 6; c++) {
      if (cells[c]->empty()) continue;
      std::wstring s = ReplaceAll(ReplaceAll(ReplaceAll(ReplaceAll(*cells[c], L"<page>", std::to_wstring(i + 1)), L"<pages>", std::to_wstring(n)), L"<date>", date), L"<file>", A.title);
      FPDF_PAGEOBJECT t = MakeText(s, fs, RGB(60, 60, 60));
      if (!t) continue;
      float l, b, r, tp; FPDFPageObj_GetBounds(t, &l, &b, &r, &tp);
      double tw = r - l, th = tp - b, x = c % 3 == 0 ? mg : c % 3 == 1 ? (w - tw) / 2 : w - mg - tw, y = c < 3 ? h - mg - th : mg;
      PlaceVisual(p, t, x, y);
      AddObj(i, t, g); any = true;
    }
    if (any) A.pdf.Commit(i);
  }
  EndAction();
  ClearCache(); SetDirty(true); Layout(); Redraw();
  Toast(T(L"ใส่หัวกระดาษและท้ายกระดาษแล้ว (Ctrl+Z เพื่อยกเลิก)"));
}

// ---------- Organize Pages: มุมมองกริดสำหรับจัดการหน้า ----------
// เลือกหลายหน้า (คลิก, Ctrl+คลิก, Shift+คลิก), ลากเพื่อเรียงลำดับ, หมุน ลบ แยก และแทรกไฟล์ กับหน้าที่เลือก
struct OrgGrid { int cols = 1, cellW = 1, cellH = 1, tw = 1, th = 1, x0 = 0, total = 0; };
static OrgGrid OrgLayout() {
  OrgGrid g;
  int n = A.pdf.Count(), vw = A.rcView.right - A.rcView.left - S(14);
  double maxAsp = 0.5;
  for (int i = 0; i < n && i < (int)A.wpt.size(); i++) if (A.wpt[i] > 0) maxAsp = max(maxAsp, A.hpt[i] / A.wpt[i]);
  maxAsp = min(maxAsp, 1.8);
  g.tw = A.orgW; g.th = (int)(g.tw * maxAsp);
  g.cellW = g.tw + S(30); g.cellH = g.th + S(46);
  g.cols = max(1, (vw - S(16)) / g.cellW);
  g.x0 = A.rcView.left + max(S(8), (vw - g.cols * g.cellW) / 2);
  g.total = ((n + g.cols - 1) / g.cols) * g.cellH + S(20);
  return g;
}
static RECT OrgCell(const OrgGrid& g, int i) {
  int x = g.x0 + (i % g.cols) * g.cellW, y = A.rcView.top + S(10) + (i / g.cols) * g.cellH - A.orgScroll;
  return RECT{x, y, x + g.cellW, y + g.cellH};
}
/** กรอบของภาพหน้า i ภายในช่อง (คงสัดส่วนของหน้า) */
static RECT OrgThumb(const OrgGrid& g, int i) {
  RECT c = OrgCell(g, i);
  double asp = i < (int)A.wpt.size() && A.wpt[i] > 0 ? A.hpt[i] / A.wpt[i] : 1.414;
  int w = g.tw, h = (int)(g.tw * asp);
  if (h > g.th) { h = g.th; w = max(1, (int)(g.th / asp)); }
  int x = c.left + (g.cellW - w) / 2, y = c.top + S(10) + (g.th - h) / 2;
  return RECT{x, y, x + w, y + h};
}
static int OrgHit(POINT pt) {
  OrgGrid g = OrgLayout();
  int n = A.pdf.Count(), col = (pt.x - g.x0) / g.cellW, row = (pt.y - A.rcView.top - S(10) + A.orgScroll) / g.cellH;
  if (pt.x < g.x0 || col < 0 || col >= g.cols || row < 0) return -1;
  int i = row * g.cols + col;
  return i < n ? i : -1;
}
/** ตำแหน่งที่จะแทรกเมื่อปล่อยเมาส์ (0 ถึงจำนวนหน้า): ช่องว่างระหว่างหน้าที่ใกล้เมาส์ที่สุด */
static int OrgDropIndex(POINT pt) {
  OrgGrid g = OrgLayout();
  int n = A.pdf.Count(), rows = (n + g.cols - 1) / g.cols;
  int row = min(max(0, (int)((pt.y - A.rcView.top - S(10) + A.orgScroll) / g.cellH)), max(0, rows - 1));
  int col = min(max(0, (int)((pt.x - g.x0 + g.cellW / 2) / g.cellW)), g.cols);
  return min(n, row * g.cols + col);
}
static void OrgClampScroll() {
  OrgGrid g = OrgLayout();
  int vh = A.rcView.bottom - A.rcView.top;
  A.orgScroll = min(max(0, g.total - vh), max(0, A.orgScroll));
  A.sbV.vert = true; A.sbV.total = g.total; A.sbV.page = vh; A.sbV.pos = A.orgScroll;   // ใช้แถบเลื่อนแนวตั้งตัวเดิมของพื้นที่เอกสาร
  A.sbH.total = 0;
}
static void PaintOrganize(HDC dc) {
  FillRc(dc, A.rcView, BG);
  OrgClampScroll();
  OrgGrid g = OrgLayout();
  HRGN clip = CreateRectRgnIndirect(&A.rcView);
  SelectClipRgn(dc, clip);
  HDC mem = CreateCompatibleDC(dc);
  if (A.orgThumbW != g.tw || A.orgThumbs.size() > 600) { for (auto& t : A.orgThumbs) DeleteObject(t.second); A.orgThumbs.clear(); A.orgThumbW = g.tw; }
  int n = A.pdf.Count();
  for (int i = 0; i < n; i++) {
    RECT c = OrgCell(g, i);
    if (c.bottom < A.rcView.top || c.top > A.rcView.bottom) continue;
    bool sel = A.orgSel.count(i) != 0;
    if (sel) { Color bd = C(ACCENT); RECT hr{c.left + S(3), c.top + S(3), c.right - S(3), c.bottom - S(3)}; FillRound(dc, hr, S(6), C(ACCENT_SOFT), &bd); }
    RECT r = OrgThumb(g, i);
    RECT sh{r.left - 1, r.top - 1, r.right + 1, r.bottom + 1};
    FillRc(dc, sh, sel ? ACCENT : (g_dark ? RGB(12, 12, 14) : RGB(190, 195, 204)));
    HBITMAP& bmp = A.orgThumbs[i];
    if (!bmp) bmp = RenderPage(i, r.right - r.left, r.bottom - r.top);
    if (bmp) { HGDIOBJ old = SelectObject(mem, bmp); BitBlt(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, mem, 0, 0, SRCCOPY); SelectObject(mem, old); }
    RECT lb{c.left, c.bottom - S(28), c.right, c.bottom - S(6)};
    Text(dc, std::to_wstring(i + 1), lb, sel ? ACCENT : MUTED, DT_CENTER, sel ? g_fontBold : nullptr);
  }
  DeleteDC(mem);
  if (A.drag == D_ORGDRAG && A.orgDragging && A.orgDrop >= 0) {  // เส้นบอกตำแหน่งที่จะวาง และจำนวนหน้าที่กำลังย้าย
    int i = A.orgDrop, at = min(i, max(0, n - 1));
    RECT c = OrgCell(g, at);
    int x = i >= n || (i % g.cols == 0 && i > 0 && A.dragNow.x > g.x0 + g.cellW / 2 && false) ? c.right : c.left;
    if (i >= n) x = c.right;
    RECT bar{x - S(2), c.top + S(6), x + S(2), c.bottom - S(30)};
    FillRound(dc, bar, S(2), C(ACCENT));
    std::wstring cnt = std::to_wstring(A.orgSel.size());
    RECT badge{A.dragNow.x + S(14), A.dragNow.y + S(10), A.dragNow.x + S(14) + S(30), A.dragNow.y + S(10) + S(24)};
    FillRound(dc, badge, S(12), C(ACCENT));
    Text(dc, cnt, badge, ON_ACCENT, DT_CENTER, g_fontBold);
  }
  SelectClipRgn(dc, nullptr);
  DeleteObject(clip);
  A.sbV.rc = RECT{A.rcView.right - S(12), A.rcView.top, A.rcView.right, A.rcView.bottom};
  A.sbV.Draw(dc);
  if (!A.toast.empty()) {
    int w = TextW(dc, A.toast) + S(32), cx = (A.rcView.left + A.rcView.right) / 2;
    RECT t{cx - w / 2, A.rcView.bottom - S(60), cx + w / 2, A.rcView.bottom - S(28)};
    FillRound(dc, t, S(8), g_dark ? Color(240, 70, 74, 84) : Color(235, 35, 42, 54));
    Text(dc, A.toast, t, RGB(255, 255, 255), DT_CENTER);
  }
}
static void SetOrganize(bool on) {
  if (on && (!A.pdf.IsOpen() || A.locked)) { if (A.locked) Toast(T(L"เอกสารนี้ถูกเซ็นแบบดิจิทัล จึงแก้ไขไม่ได้")); return; }
  if (A.orgW <= 0) A.orgW = S(150);
  EndTextEdit(true);
  A.organize = on;
  A.tool = T_SELECT; A.hasBox = false; A.selIdx = -1; A.selPage = -1; A.drag = D_NONE;
  if (on) {
    A.orgSel.clear(); A.orgSel.insert(A.curPage); A.orgAnchor = A.curPage;
    OrgGrid g = OrgLayout();
    A.orgScroll = (A.curPage / g.cols) * g.cellH - (A.rcView.bottom - A.rcView.top) / 3;   // เลื่อนให้เห็นหน้าที่กำลังอ่านอยู่
  } else for (auto& t : A.orgThumbs) { DeleteObject(t.second); }
  if (!on) A.orgThumbs.clear();
  Layout(); UpdatePages(true); Layout(); Redraw();
}
/** หน้าที่เลือก เรียงจากน้อยไปมาก (ตัดเลขที่เกินจำนวนหน้าออก) */
static std::vector<int> OrgSelected() {
  std::vector<int> v;
  for (int p : A.orgSel) if (p >= 0 && p < A.pdf.Count()) v.push_back(p);
  return v;
}
/** ย้ายหน้าที่เลือกทั้งหมดไปแทรกที่ตำแหน่ง drop โดยคงลำดับเดิมของกันและกัน */
static void OrgMoveTo(int drop) {
  std::vector<int> sel = OrgSelected(), rest, order;
  int n = A.pdf.Count(), k = 0;
  for (int i = 0; i < n; i++) if (!A.orgSel.count(i)) { rest.push_back(i); if (i < drop) k++; }
  order.insert(order.end(), rest.begin(), rest.begin() + k);
  order.insert(order.end(), sel.begin(), sel.end());
  order.insert(order.end(), rest.begin() + k, rest.end());
  bool same = true;
  for (int i = 0; i < n; i++) if (order[i] != i) same = false;
  if (same || sel.empty()) return;
  WaitCursor wc;
  Reorder(order);
  A.orgSel.clear();
  for (int i = 0; i < (int)sel.size(); i++) A.orgSel.insert(k + i);
  A.orgAnchor = k; A.curPage = k;
}
/** คำสั่งที่ทำกับหน้าที่เลือกในมุมมองกริด. คืน true ถ้าจัดการแล้ว */
static bool OrgCommand(int cmd) {
  if (!A.organize || !A.pdf.IsOpen()) return false;
  std::vector<int> sel = OrgSelected();
  int n = A.pdf.Count();
  switch (cmd) {
    case C_ROTATE: case C_ROTATE_ALL: case C_ROTATE_L: {
      if (cmd == C_ROTATE_ALL) { sel.clear(); for (int i = 0; i < n; i++) sel.push_back(i); }
      if (sel.empty()) return true;
      PushDocUndo();
      for (int i : sel) if (FPDF_PAGE p = A.pdf.Page(i)) { FPDFPage_SetRotation(p, (FPDFPage_GetRotation(p) + (cmd == C_ROTATE_L ? 3 : 1)) % 4); FPDFPage_GenerateContent(p); }
      std::set<int> keep = A.orgSel;
      DocChanged(true); SetDirty(true);
      A.orgSel = keep;
      return true;
    }
    case C_DELETE: {
      if (sel.empty()) return true;
      if ((int)sel.size() >= n) { Error(T(L"เอกสารต้องมีอย่างน้อย 1 หน้า")); return true; }
      if (!Ask(std::wstring(T(L"ลบหน้าที่เลือก ")) + std::to_wstring(sel.size()) + T(L" หน้า ออกจากเอกสาร?"))) return true;
      PushDocUndo();
      A.pdf.ClosePages();
      for (size_t i = sel.size(); i-- > 0;) FPDFPage_Delete(A.pdf.doc, sel[i]);
      DocChanged(true); SetDirty(true);
      int next = min(sel[0], A.pdf.Count() - 1);
      A.orgSel.clear(); A.orgSel.insert(next); A.orgAnchor = next; A.curPage = next;
      return true;
    }
    case C_EXTRACT: {
      if (sel.empty()) return true;
      std::wstring p = SaveDialog(Stem(A.title) + T(L"-หน้า-") + std::to_wstring(sel[0] + 1) + (sel.size() > 1 ? L"-" + std::to_wstring(sel.back() + 1) : L"") + L".pdf", F_PDF, L"pdf");
      if (p.empty()) return true;
      if (SavePagesAs(sel, p)) Toast(T(L"บันทึกแล้ว: ") + BaseName(p)); else Error(T(L"แยกหน้าไม่สำเร็จ"));
      return true;
    }
    case C_INSERT: InsertFiles(sel.empty() ? n - 1 : sel.back()); return true;
    case C_MOVEUP: if (!sel.empty() && sel[0] > 0) OrgMoveTo(sel[0] - 1); Layout(); Redraw(); return true;
    case C_MOVEDOWN: if (!sel.empty() && sel.back() < n - 1) OrgMoveTo(sel.back() + 2); Layout(); Redraw(); return true;
    case C_SELECTALL: A.orgSel.clear(); for (int i = 0; i < n; i++) A.orgSel.insert(i); Redraw(); return true;
    case C_ZOOMIN: A.orgW = min(S(380), A.orgW + S(30)); Layout(); Redraw(); return true;
    case C_ZOOMOUT: A.orgW = max(S(90), A.orgW - S(30)); Layout(); Redraw(); return true;
    case C_PREV: case C_NEXT: A.orgScroll += (cmd == C_NEXT ? 1 : -1) * (A.rcView.bottom - A.rcView.top - S(60)); Redraw(); return true;
  }
  return false;
}
static void OrgDown(POINT pt) {
  int i = OrgHit(pt);
  bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
  A.dragStart = A.dragNow = pt; A.orgDragging = false; A.orgDrop = -1; A.orgPending = -1;
  if (i < 0) { if (!ctrl && !shift) A.orgSel.clear(); Redraw(); return; }
  if (shift && A.orgAnchor >= 0) { A.orgSel.clear(); for (int k = min(A.orgAnchor, i); k <= max(A.orgAnchor, i); k++) A.orgSel.insert(k); }
  else if (ctrl) { if (A.orgSel.count(i)) A.orgSel.erase(i); else A.orgSel.insert(i); A.orgAnchor = i; }
  else if (!A.orgSel.count(i)) { A.orgSel.clear(); A.orgSel.insert(i); A.orgAnchor = i; }
  else A.orgPending = i;   // กดบนหน้าที่เลือกอยู่: ถ้าไม่ได้ลาก ตอนปล่อยจะเหลือเลือกหน้านี้หน้าเดียว
  A.curPage = i;
  if (A.orgSel.count(i)) A.drag = D_ORGDRAG;
  Layout(); Redraw();
}
static void OrgMove(POINT pt) {
  A.dragNow = pt;
  if (!A.orgDragging && abs(pt.x - A.dragStart.x) + abs(pt.y - A.dragStart.y) < S(6)) return;
  A.orgDragging = true;
  A.orgDrop = OrgDropIndex(pt);
  if (pt.y < A.rcView.top + S(30)) A.orgScroll -= S(24);            // ลากไปชิดขอบบนหรือล่าง: เลื่อนกริดตาม
  if (pt.y > A.rcView.bottom - S(30)) A.orgScroll += S(24);
  Redraw();
}
static void OrgUp(POINT pt) {
  if (A.orgDragging && A.orgDrop >= 0) OrgMoveTo(A.orgDrop);
  else if (A.orgPending >= 0) { A.orgSel.clear(); A.orgSel.insert(A.orgPending); A.orgAnchor = A.orgPending; }
  A.orgDragging = false; A.orgDrop = -1; A.orgPending = -1;
  Layout(); Redraw();
}

// ---------- search / selection / print ----------
static void RunSearch(bool forward) {
  if (!A.pdf.IsOpen()) return;
  wchar_t q[256]; GetWindowTextW(A.hFind, q, 256);
  std::wstring query = q;
  if (query.empty()) { A.matches.clear(); A.matchCur = -1; Layout(); Redraw(); return; }
  if (query != A.lastQuery) {
    WaitCursor wc;
    A.matches.clear(); A.lastQuery = query; A.matchCur = -1;
    for (int i = 0; i < A.pdf.Count(); i++) {
      bool had = A.pdf.texts[i] != nullptr;
      FPDF_TEXTPAGE tp = A.pdf.Text(i);
      if (!tp) continue;
      FPDF_SCHHANDLE h = FPDFText_FindStart(tp, (FPDF_WIDESTRING)query.c_str(), 0, 0);
      while (h && FPDFText_FindNext(h)) {
        Match m; m.page = i;
        int idx = FPDFText_GetSchResultIndex(h), cnt = FPDFText_GetSchCount(h), rc = FPDFText_CountRects(tp, idx, cnt);
        for (int k = 0; k < rc; k++) { double l, t, r, b; if (FPDFText_GetRect(tp, k, &l, &t, &r, &b)) m.rects.push_back(FS_RECTF{(float)l, (float)t, (float)r, (float)b}); }
        if (!m.rects.empty()) A.matches.push_back(m);
      }
      if (h) FPDFText_FindClose(h);
      if (!had) A.pdf.DropText(i);
    }
    for (size_t m = 0; m < A.matches.size(); m++) if (A.matches[m].page >= A.curPage) { A.matchCur = (int)m - (forward ? 1 : -1); break; }
    if (A.matches.empty()) Toast(T(L"ไม่พบ “") + query + L"”");
  }
  if (!A.matches.empty()) {
    int n = (int)A.matches.size();
    A.matchCur = ((A.matchCur + (forward ? 1 : -1)) % n + n) % n;
    const Match& m = A.matches[A.matchCur];
    int vh = A.rcView.bottom - A.rcView.top;
    double hpt, wpt; A.pdf.PageSize(m.page, wpt, hpt);
    A.curPage = m.page;
    if (!A.continuous && !A.vis[m.page]) { A.scrollY = 0; UpdatePages(false); }
    int y = A.top[m.page] + (int)((hpt - m.rects[0].top) * A.scale);
    ScrollTo(A.scrollX, y - vh / 3);
  }
  Layout(); Redraw();
}
static void CopySelection() {
  if (A.selPage < 0 || A.selA < 0 || A.selB < 0) return;
  FPDF_TEXTPAGE tp = A.pdf.Text(A.selPage);
  int s = min(A.selA, A.selB), n = abs(A.selA - A.selB) + 1;
  std::vector<unsigned short> buf(n + 1);
  int got = FPDFText_GetText(tp, s, n, buf.data());
  if (got <= 0 || !OpenClipboard(A.hwnd)) return;
  EmptyClipboard();
  HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, got * sizeof(wchar_t));
  if (g) { memcpy(GlobalLock(g), buf.data(), got * sizeof(wchar_t)); GlobalUnlock(g); SetClipboardData(CF_UNICODETEXT, g); }
  CloseClipboard();
  Toast(T(L"คัดลอกข้อความแล้ว"));
}
static void PrintLegacy() {   // กล่องพิมพ์ของ Windows แบบเดิม (ไม่ได้ใช้แล้ว เก็บไว้อ้างอิง)
  PRINTDLGW pd{}; pd.lStructSize = sizeof pd; pd.hwndOwner = A.hwnd;
  pd.Flags = PD_RETURNDC | PD_NOSELECTION | PD_USEDEVMODECOPIESANDCOLLATE;
  pd.nMinPage = 1; pd.nMaxPage = (WORD)min(A.pdf.Count(), 65535); pd.nFromPage = 1; pd.nToPage = pd.nMaxPage;
  if (!PrintDlgW(&pd) || !pd.hDC) return;
  WaitCursor wc;
  DOCINFOW di{}; di.cbSize = sizeof di; di.lpszDocName = A.title.c_str();
  int from = (pd.Flags & PD_PAGENUMS) ? pd.nFromPage - 1 : 0, to = (pd.Flags & PD_PAGENUMS) ? pd.nToPage - 1 : A.pdf.Count() - 1;
  if (StartDocW(pd.hDC, &di) > 0) {
    int pw = GetDeviceCaps(pd.hDC, HORZRES), ph = GetDeviceCaps(pd.hDC, VERTRES);
    for (int i = from; i <= to && i < A.pdf.Count(); i++) {
      double w, h; A.pdf.PageSize(i, w, h);
      bool rot = (w > h) != (pw > ph);
      double sw = rot ? h : w, sh = rot ? w : h, k = min(pw / sw, ph / sh);
      int dw = (int)(sw * k), dh = (int)(sh * k);
      StartPage(pd.hDC);
      FPDF_RenderPage(pd.hDC, A.pdf.Page(i), (pw - dw) / 2, (ph - dh) / 2, dw, dh, rot ? 1 : 0, FPDF_ANNOT | FPDF_PRINTING);
      EndPage(pd.hDC);
    }
    EndDoc(pd.hDC);
  }
  DeleteDC(pd.hDC);
  if (pd.hDevMode) GlobalFree(pd.hDevMode);
  if (pd.hDevNames) GlobalFree(pd.hDevNames);
}

// ---------- หน้าต่างพิมพ์ของโปรแกรม พร้อมภาพตัวอย่าง ----------
/** ขนาดกระดาษและพื้นที่ที่พิมพ์ได้ของเครื่องพิมพ์ (หน่วยนิ้ว) สำหรับแนวตั้งหรือแนวนอน */
struct PaperInfo { double w = 8.27, h = 11.69, left = 0, top = 0, pw = 8.27, ph = 11.69; };
struct PrintCell { int page; double x, y, w, h; };   // ตำแหน่งของหน้าเอกสารบนกระดาษ (นิ้ว นับจากมุมซ้ายบนของกระดาษ); page -1 = ช่องว่าง
struct PrintJob {
  HWND wnd = nullptr, cbPrinter = nullptr, edCopies = nullptr, ckCollate = nullptr, ckGray = nullptr, cbPaper = nullptr, cbDuplex = nullptr,
       rbAll = nullptr, rbCur = nullptr, rbRange = nullptr, edRange = nullptr, cbSubset = nullptr, ckReverse = nullptr,
       cbMode = nullptr, cbScale = nullptr, edPct = nullptr, cbNup = nullptr, ckBorder = nullptr, cbOrient = nullptr, cbContent = nullptr, lblInfo = nullptr, lblPage = nullptr;
  std::vector<std::wstring> printers;
  std::wstring printer;
  std::vector<BYTE> dm;                      // DEVMODE ของเครื่องพิมพ์ที่เลือก (รวมค่าที่ผู้ใช้ตั้งในหน้าคุณสมบัติ)
  PaperInfo paper[2];                        // 0 = แนวตั้ง, 1 = แนวนอน
  std::vector<WORD> paperIds; std::vector<std::wstring> paperNames; int paperSel = -1;
  std::vector<int> pages;                    // ช่วงหน้าที่เลือก (ก่อนกรองหน้าคู่หน้าคี่และกลับลำดับ)
  std::vector<std::vector<int>> sheets;      // หน้าที่อยู่บนกระดาษแต่ละด้าน
  int preview = 0, copies = 1, orient = 0;   // orient: 0 อัตโนมัติ, 1 ตั้ง, 2 นอน
  int scale = 0, pct = 100;                  // scale: 0 พอดีกระดาษ, 1 ขนาดจริง, 2 ย่อเฉพาะหน้าที่ใหญ่เกิน, 3 กำหนดเปอร์เซ็นต์เอง
  int subset = 0;                            // 0 ทุกหน้าในช่วง, 1 หน้าคี่, 2 หน้าคู่
  int mode = 0, nup = 4;                     // mode: 0 หนึ่งหน้าต่อแผ่น, 1 หลายหน้าต่อแผ่น, 2 เล่มพับกลาง (booklet)
  int duplex = 0;                            // 0 ด้านเดียว, 1 สองด้านพลิกด้านยาว, 2 สองด้านพลิกด้านสั้น
  bool collate = true, gray = false, annots = true, border = false, reverse = false, done = false, ok = false;
  RECT rcPrev{};
  HBITMAP bmp = nullptr; int bmpW = 0, bmpH = 0; bool bmpValid = false;
};
static DEVMODEW* JobDm(PrintJob& j) { return j.dm.empty() ? nullptr : (DEVMODEW*)j.dm.data(); }
static void ReadPaper(PrintJob& j) {
  for (int o = 0; o < 2; o++) {
    PaperInfo p;
    if (o) { std::swap(p.w, p.h); std::swap(p.pw, p.ph); }
    if (JobDm(j)) {
      std::vector<BYTE> copy = j.dm;
      DEVMODEW* d = (DEVMODEW*)copy.data();
      d->dmOrientation = o ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT; d->dmFields |= DM_ORIENTATION;
      if (HDC ic = CreateICW(L"WINSPOOL", j.printer.c_str(), nullptr, d)) {
        double dx = GetDeviceCaps(ic, LOGPIXELSX), dy = GetDeviceCaps(ic, LOGPIXELSY);
        if (dx > 0 && dy > 0 && GetDeviceCaps(ic, PHYSICALWIDTH) > 0) {
          p.w = GetDeviceCaps(ic, PHYSICALWIDTH) / dx; p.h = GetDeviceCaps(ic, PHYSICALHEIGHT) / dy;
          p.left = GetDeviceCaps(ic, PHYSICALOFFSETX) / dx; p.top = GetDeviceCaps(ic, PHYSICALOFFSETY) / dy;
          p.pw = GetDeviceCaps(ic, HORZRES) / dx; p.ph = GetDeviceCaps(ic, VERTRES) / dy;
        }
        DeleteDC(ic);
      }
    }
    j.paper[o] = p;
  }
}
static void LoadPrinter(PrintJob& j) {
  j.dm.clear(); j.paperIds.clear(); j.paperNames.clear(); j.paperSel = -1;
  HANDLE hp = nullptr;
  if (OpenPrinterW((LPWSTR)j.printer.c_str(), &hp, nullptr)) {
    LONG n = DocumentPropertiesW(nullptr, hp, (LPWSTR)j.printer.c_str(), nullptr, nullptr, 0);
    if (n > 0) { j.dm.assign(n, 0); if (DocumentPropertiesW(nullptr, hp, (LPWSTR)j.printer.c_str(), JobDm(j), nullptr, DM_OUT_BUFFER) != IDOK) j.dm.clear(); }
    ClosePrinter(hp);
  }
  // รายการขนาดกระดาษที่เครื่องพิมพ์นี้รองรับ
  int cnt = (int)DeviceCapabilitiesW(j.printer.c_str(), nullptr, DC_PAPERS, nullptr, JobDm(j));
  if (cnt > 0 && cnt < 2000) {
    std::vector<WORD> ids(cnt); std::vector<wchar_t> names((size_t)cnt * 64 + 1, 0);
    if ((int)DeviceCapabilitiesW(j.printer.c_str(), nullptr, DC_PAPERS, (LPWSTR)ids.data(), JobDm(j)) == cnt &&
        (int)DeviceCapabilitiesW(j.printer.c_str(), nullptr, DC_PAPERNAMES, names.data(), JobDm(j)) == cnt) {
      for (int i = 0; i < cnt; i++) {
        wchar_t nm[65]; memcpy(nm, &names[(size_t)i * 64], 64 * sizeof(wchar_t)); nm[64] = 0;
        j.paperIds.push_back(ids[i]); j.paperNames.push_back(nm);
        if (JobDm(j) && (JobDm(j)->dmFields & DM_PAPERSIZE) && JobDm(j)->dmPaperSize == (short)ids[i]) j.paperSel = i;
      }
    }
  }
  ReadPaper(j);
}
static int PageOrient(const PrintJob& j, int page) {
  if (j.orient) return j.orient - 1;
  double w = 0, h = 0;
  if (page >= 0) A.pdf.PageSize(page, w, h);
  return w > h ? 1 : 0;   // อัตโนมัติ: หน้าที่กว้างกว่าสูงพิมพ์แนวนอน
}
/** "1-5, 8, 11-13, 20-" เป็นรายการหน้า (เริ่มจาก 0; "20-" = ถึงหน้าสุดท้าย). ข้อความที่อ่านไม่ได้จะถูกข้าม */
static std::vector<int> ParsePages(const std::wstring& s, int count) {
  std::vector<int> out;
  size_t i = 0;
  while (i < s.size()) {
    while (i < s.size() && !iswdigit(s[i])) i++;
    if (i >= s.size()) break;
    int a = 0; while (i < s.size() && iswdigit(s[i])) a = a * 10 + (s[i++] - L'0');
    int b = a;
    size_t k = i; while (k < s.size() && s[k] == L' ') k++;
    if (k < s.size() && s[k] == L'-') { k++; while (k < s.size() && s[k] == L' ') k++; if (k < s.size() && iswdigit(s[k])) { b = 0; while (k < s.size() && iswdigit(s[k])) b = b * 10 + (s[k++] - L'0'); } else b = max(a, count); i = k; }
    if (a > b) std::swap(a, b);
    for (int p = max(a, 1); p <= min(b, count) && out.size() < 100000; p++) out.push_back(p - 1);
  }
  return out;
}
/** จัดหน้าที่เลือกลงกระดาษ: กรองหน้าคู่หน้าคี่ กลับลำดับ แล้วแบ่งเป็นแผ่นตามโหมด */
static void BuildSheets(PrintJob& j) {
  std::vector<int> v;
  for (int p : j.pages) {
    if (j.subset == 1 && p % 2 != 0) continue;   // หน้าคี่ = ลำดับ 1, 3, 5 (ดัชนีคู่)
    if (j.subset == 2 && p % 2 == 0) continue;
    v.push_back(p);
  }
  if (j.reverse) std::reverse(v.begin(), v.end());
  j.sheets.clear();
  if (j.mode == 0) for (int p : v) j.sheets.push_back({p});
  else if (j.mode == 1) { for (size_t i = 0; i < v.size(); i += j.nup) j.sheets.push_back(std::vector<int>(v.begin() + i, v.begin() + min(v.size(), i + (size_t)j.nup))); }
  else {  // booklet: พิมพ์สองด้าน พับครึ่งแล้วเย็บกลาง ได้เล่มที่หน้าเรียงถูกต้อง
    while (!v.empty() && v.size() % 4) v.push_back(-1);
    int n = (int)v.size();
    for (int i = 0; i < n / 2; i++) j.sheets.push_back(i % 2 == 0 ? std::vector<int>{v[n - 1 - i], v[i]} : std::vector<int>{v[i], v[n - 1 - i]});
  }
}
static int SheetFirstPage(const std::vector<int>& sheet) { for (int p : sheet) if (p >= 0) return p; return -1; }
static int SheetOrient(const PrintJob& j, const std::vector<int>& sheet) {
  if (j.orient) return j.orient - 1;
  int first = SheetFirstPage(sheet);
  if (j.mode == 0) return PageOrient(j, first);
  double w = 1, h = 1.4;
  if (first >= 0) A.pdf.PageSize(first, w, h);
  int n = j.mode == 2 ? 2 : j.nup;
  bool portraitPages = w <= h;
  return (n == 2 || n == 6) ? (portraitPages ? 1 : 0) : (portraitPages ? 0 : 1);   // เลือกแนวกระดาษที่ทำให้ช่องมีสัดส่วนใกล้หน้าเอกสาร
}
/** ตำแหน่งของทุกหน้าบนกระดาษแผ่นที่ si */
static std::vector<PrintCell> SheetCells(const PrintJob& j, int si) {
  std::vector<PrintCell> out;
  if (si < 0 || si >= (int)j.sheets.size()) return out;
  const std::vector<int>& sheet = j.sheets[si];
  int o = SheetOrient(j, sheet);
  const PaperInfo& p = j.paper[o];
  auto fitIn = [&](int page, double ax, double ay, double aw, double ah, bool sizing) {
    if (page < 0) return;
    double wpt, hpt; A.pdf.PageSize(page, wpt, hpt);
    double fit = min(aw * 72 / wpt, ah * 72 / hpt), k = fit;
    if (sizing) k = j.scale == 0 ? fit : j.scale == 1 ? 1.0 : j.scale == 2 ? min(1.0, fit) : max(0.05, j.pct / 100.0);
    double w = wpt * k / 72, h = hpt * k / 72;
    out.push_back(PrintCell{page, ax + (aw - w) / 2, ay + (ah - h) / 2, w, h});
  };
  if (j.mode == 0) { fitIn(sheet[0], p.left, p.top, p.pw, p.ph, true); return out; }
  int n = j.mode == 2 ? 2 : j.nup, a = n == 2 ? 2 : n == 4 ? 2 : n == 6 ? 3 : n == 9 ? 3 : 4, b = n == 2 ? 1 : n == 4 ? 2 : n == 6 ? 2 : n == 9 ? 3 : 4;
  int cols = o == 1 ? a : b, rows = o == 1 ? b : a;   // กระดาษแนวนอน: คอลัมน์มากกว่าแถว
  double gap = j.mode == 2 ? 0.0 : 0.12, cw = (p.pw - gap * (cols - 1)) / cols, ch = (p.ph - gap * (rows - 1)) / rows;
  for (int i = 0; i < (int)sheet.size() && i < cols * rows; i++) fitIn(sheet[i], p.left + (i % cols) * (cw + gap), p.top + (i / cols) * (ch + gap), cw, ch, false);
  return out;
}
/** วาดหน้าเอกสารเป็นภาพ BGRx ขนาด w x h พิกเซล; gray = แปลงเป็นระดับสีเทา, annots = รวม comment และฟอร์ม */
static std::vector<BYTE> RenderForPrint(int page, int w, int h, bool annots, bool gray, bool printing) {
  std::vector<BYTE> bits((size_t)w * h * 4);
  FPDF_BITMAP fb = FPDFBitmap_CreateEx(w, h, FPDFBitmap_BGRx, bits.data(), w * 4);
  FPDFBitmap_FillRect(fb, 0, 0, w, h, 0xFFFFFFFF);
  int flags = (annots ? FPDF_ANNOT : 0) | (printing ? FPDF_PRINTING : 0);
  if (FPDF_PAGE p = A.pdf.Page(page)) {
    FPDF_RenderPageBitmap(fb, p, 0, 0, w, h, 0, flags);
    if (annots && A.pdf.form) FPDF_FFLDraw(A.pdf.form, fb, p, 0, 0, w, h, 0, flags);
  }
  FPDFBitmap_Destroy(fb);
  if (gray) for (size_t i = 0; i + 3 < bits.size(); i += 4) { BYTE v = (BYTE)((bits[i] * 11 + bits[i + 1] * 59 + bits[i + 2] * 30) / 100); bits[i] = bits[i + 1] = bits[i + 2] = v; }
  return bits;
}
/** ใส่ค่าที่เลือกในหน้าต่าง (ขนาดกระดาษ สองด้าน สี) ลงใน DEVMODE ของเครื่องพิมพ์ */
static void ApplyDevmode(PrintJob& j) {
  DEVMODEW* d = JobDm(j);
  if (!d) return;
  if (j.paperSel >= 0 && j.paperSel < (int)j.paperIds.size()) { d->dmPaperSize = (short)j.paperIds[j.paperSel]; d->dmFields |= DM_PAPERSIZE; d->dmFields &= ~(DM_PAPERLENGTH | DM_PAPERWIDTH); }
  int dup = j.mode == 2 ? 2 : j.duplex;   // booklet ต้องพิมพ์สองด้านพลิกด้านสั้น
  d->dmDuplex = dup == 1 ? DMDUP_VERTICAL : dup == 2 ? DMDUP_HORIZONTAL : DMDUP_SIMPLEX; d->dmFields |= DM_DUPLEX;
  d->dmColor = j.gray ? DMCOLOR_MONOCHROME : DMCOLOR_COLOR; d->dmFields |= DM_COLOR;
  d->dmCopies = 1; d->dmFields |= DM_COPIES;   // โปรแกรมวนพิมพ์จำนวนชุดเอง เพื่อให้การเรียงชุดได้ผลเหมือนกันทุกเครื่องพิมพ์
}
static std::wstring g_printErr;   // ขั้นตอนที่พิมพ์ไม่ผ่านและรหัสข้อผิดพลาดของ Windows (ใช้แสดงให้ผู้ใช้และใช้ทดสอบ)
static bool PrintFail(const wchar_t* step) { g_printErr = std::wstring(step) + L" (" + std::to_wstring(GetLastError()) + L")"; return false; }
/** ส่งงานพิมพ์: วาดแต่ละหน้าเป็นภาพที่ความละเอียดของเครื่องพิมพ์ (สูงสุด 300 dpi) แล้วส่งให้เครื่องพิมพ์
    วิธีนี้ทำงานได้กับไดรเวอร์ทุกชนิด ต่างจากการให้ PDFium วาดลงเครื่องพิมพ์โดยตรงซึ่งไดรเวอร์บางตัวรับไม่ได้
    outFile != nullptr = พิมพ์ลงไฟล์โดยไม่ถามชื่อ (ใช้ทดสอบกับ Microsoft Print to PDF) */
static bool RunPrint(PrintJob& j, const wchar_t* outFile) {
  g_printErr.clear();
  BuildSheets(j);
  if (j.sheets.empty() || j.printer.empty()) return PrintFail(L"no pages or printer");
  WaitCursor wc;
  ApplyDevmode(j);
  HDC dc = CreateDCW(L"WINSPOOL", j.printer.c_str(), nullptr, JobDm(j));
  if (!dc) return PrintFail(L"CreateDC");
  DOCINFOW di{}; di.cbSize = sizeof di; di.lpszDocName = A.title.c_str(); di.lpszOutput = outFile;
  bool ok = StartDocW(dc, &di) > 0;
  if (!ok) PrintFail(L"StartDoc");
  // ลำดับการพิมพ์: เรียงชุด = พิมพ์ทั้งเอกสารทีละชุด, ไม่เรียงชุด = พิมพ์แต่ละแผ่นซ้ำตามจำนวนชุด
  std::vector<int> order;
  if (j.collate) { for (int c = 0; c < j.copies; c++) for (int s = 0; s < (int)j.sheets.size(); s++) order.push_back(s); }
  else { for (int s = 0; s < (int)j.sheets.size(); s++) for (int c = 0; c < j.copies; c++) order.push_back(s); }
  for (size_t n = 0; ok && n < order.size(); n++) {
    int si = order[n];
    if (DEVMODEW* d = JobDm(j)) {  // แนวกระดาษตั้งทีละแผ่นได้ (โหมดอัตโนมัติ)
      d->dmOrientation = SheetOrient(j, j.sheets[si]) ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT; d->dmFields |= DM_ORIENTATION;
      ResetDCW(dc, d);
    }
    if (StartPage(dc) <= 0) { ok = PrintFail(L"StartPage"); break; }
    double dpiX = GetDeviceCaps(dc, LOGPIXELSX), dpiY = GetDeviceCaps(dc, LOGPIXELSY);
    int offX = GetDeviceCaps(dc, PHYSICALOFFSETX), offY = GetDeviceCaps(dc, PHYSICALOFFSETY);   // พิกัดของ DC เริ่มที่มุมของพื้นที่ที่พิมพ์ได้
    SetStretchBltMode(dc, HALFTONE);
    for (const PrintCell& c : SheetCells(j, si)) {
      int dx = (int)(c.x * dpiX) - offX, dy = (int)(c.y * dpiY) - offY, dw = (int)(c.w * dpiX), dh = (int)(c.h * dpiY);
      double rdpi = min(dpiX, 300.0);
      int rw = max(1, (int)(c.w * rdpi)), rh = max(1, (int)(c.h * rdpi));
      while ((long long)rw * rh > 40000000LL) { rw /= 2; rh /= 2; }
      std::vector<BYTE> bits = RenderForPrint(c.page, rw, rh, j.annots, j.gray, true);
      BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = rw; bi.bmiHeader.biHeight = -rh;
      bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
      if (StretchDIBits(dc, dx, dy, dw, dh, 0, 0, rw, rh, bits.data(), &bi, DIB_RGB_COLORS, SRCCOPY) <= 0) PrintFail(L"StretchDIBits");
      if (j.border) { RECT fr{dx, dy, dx + dw, dy + dh}; FrameRect(dc, &fr, (HBRUSH)GetStockObject(BLACK_BRUSH)); }
    }
    if (EndPage(dc) <= 0) ok = PrintFail(L"EndPage");
  }
  if (ok) { ok = EndDoc(dc) > 0; if (!ok) PrintFail(L"EndDoc"); } else AbortDoc(dc);
  DeleteDC(dc);
  return ok;
}
static int ComboSel(HWND cb) { int i = (int)SendMessageW(cb, CB_GETCURSEL, 0, 0); return i < 0 ? 0 : i; }
static bool Checked(HWND c) { return SendMessageW(c, BM_GETCHECK, 0, 0) == BST_CHECKED; }
static void PrintCollect(PrintJob& j) {
  int count = A.pdf.Count();
  j.pages.clear();
  if (Checked(j.rbCur)) j.pages.push_back(A.curPage);
  else if (Checked(j.rbRange)) { wchar_t t[512] = L""; GetWindowTextW(j.edRange, t, 512); j.pages = ParsePages(t, count); }
  else for (int i = 0; i < count; i++) j.pages.push_back(i);
  wchar_t c[16] = L""; GetWindowTextW(j.edCopies, c, 16); j.copies = min(999, max(1, _wtoi(c)));
  wchar_t pc[16] = L""; GetWindowTextW(j.edPct, pc, 16); j.pct = min(800, max(5, _wtoi(pc)));
  j.collate = Checked(j.ckCollate); j.gray = Checked(j.ckGray); j.reverse = Checked(j.ckReverse); j.border = Checked(j.ckBorder);
  j.duplex = ComboSel(j.cbDuplex); j.subset = ComboSel(j.cbSubset); j.mode = ComboSel(j.cbMode); j.scale = ComboSel(j.cbScale);
  static const int NUP[5] = {2, 4, 6, 9, 16};
  j.nup = NUP[min(4, ComboSel(j.cbNup))];
  j.orient = ComboSel(j.cbOrient); j.annots = ComboSel(j.cbContent) == 0;
  // เปิดปิดช่องตามโหมดที่เลือก
  EnableWindow(j.cbScale, j.mode == 0); EnableWindow(j.edPct, j.mode == 0 && j.scale == 3);
  EnableWindow(j.cbNup, j.mode == 1); EnableWindow(j.ckBorder, j.mode != 0);
  EnableWindow(j.cbDuplex, j.mode != 2); EnableWindow(j.ckCollate, j.copies > 1);
  BuildSheets(j);
  int n = (int)j.sheets.size();
  j.preview = n ? min(max(j.preview, 0), n - 1) : 0;
  bool twoSided = j.mode == 2 || j.duplex != 0;
  int paperCount = twoSided ? (n + 1) / 2 : n;
  std::wstring info = std::wstring(T(L"ใช้กระดาษ ")) + std::to_wstring(paperCount * j.copies) + T(L" แผ่น") + (twoSided ? std::wstring(L"  ") + T(L"(พิมพ์สองด้าน)") : L"");
  SetWindowTextW(j.lblInfo, info.c_str());
  std::wstring pg = n ? std::wstring(T(L"ด้านที่ ")) + std::to_wstring(j.preview + 1) + L" / " + std::to_wstring(n) : std::wstring(T(L"ไม่มีหน้าที่จะพิมพ์"));
  if (n) {
    const PaperInfo& p = j.paper[SheetOrient(j, j.sheets[j.preview])];
    wchar_t sz[64]; swprintf(sz, 64, L"   %.0f x %.0f mm", p.w * 25.4, p.h * 25.4);
    pg += sz;
  }
  SetWindowTextW(j.lblPage, pg.c_str());
  EnableWindow(GetDlgItem(j.wnd, IDOK), n > 0 && !j.printer.empty());
  j.bmpValid = false;
  InvalidateRect(j.wnd, &j.rcPrev, FALSE);
}
static void PrintPaintPreview(PrintJob& j, HDC dc) {
  RECT r = j.rcPrev;
  FillRc(dc, r, g_dark ? RGB(28, 29, 32) : RGB(232, 234, 238));
  if (j.sheets.empty()) return;
  const PaperInfo& p = j.paper[SheetOrient(j, j.sheets[j.preview])];
  int aw = r.right - r.left - S(32), ah = r.bottom - r.top - S(32);
  double k = min(aw / p.w, ah / p.h);   // พิกเซลต่อนิ้วของภาพตัวอย่าง
  int pw = max(1, (int)(p.w * k)), ph = max(1, (int)(p.h * k)), px = r.left + (r.right - r.left - pw) / 2, py = r.top + (r.bottom - r.top - ph) / 2;
  RECT shadow{px + S(3), py + S(3), px + pw + S(3), py + ph + S(3)}; FillRc(dc, shadow, g_dark ? RGB(14, 14, 16) : RGB(200, 204, 212));
  if (!j.bmpValid || j.bmpW != pw || j.bmpH != ph) {  // วาดกระดาษทั้งแผ่นเก็บไว้ จะได้ไม่ต้องวาดใหม่ทุกครั้งที่หน้าต่างถูกบัง
    if (j.bmp) DeleteObject(j.bmp);
    HDC mem = CreateCompatibleDC(dc);
    j.bmp = CreateCompatibleBitmap(dc, pw, ph); j.bmpW = pw; j.bmpH = ph; j.bmpValid = true;
    HGDIOBJ old = SelectObject(mem, j.bmp);
    RECT all{0, 0, pw, ph}; FillRc(mem, all, RGB(255, 255, 255));
    for (const PrintCell& c : SheetCells(j, j.preview)) {
      int w = max(1, (int)(c.w * k)), h = max(1, (int)(c.h * k)), x = (int)(c.x * k), y = (int)(c.y * k);
      std::vector<BYTE> bits = RenderForPrint(c.page, w, h, j.annots, j.gray, false);
      BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
      bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
      SetDIBitsToDevice(mem, x, y, w, h, 0, 0, 0, h, bits.data(), &bi, DIB_RGB_COLORS);
      if (j.border) { RECT fr{x, y, x + w, y + h}; FrameRect(mem, &fr, (HBRUSH)GetStockObject(BLACK_BRUSH)); }
    }
    SelectObject(mem, old); DeleteDC(mem);
  }
  HDC mem = CreateCompatibleDC(dc); HGDIOBJ old = SelectObject(mem, j.bmp);
  BitBlt(dc, px, py, pw, ph, mem, 0, 0, SRCCOPY);
  SelectObject(mem, old); DeleteDC(mem);
  RECT paper{px, py, px + pw, py + ph};
  HBRUSH fr = CreateSolidBrush(RGB(170, 175, 186)); FrameRect(dc, &paper, fr); DeleteObject(fr);
}
static void PrintFillPapers(PrintJob& j) {
  SendMessageW(j.cbPaper, CB_RESETCONTENT, 0, 0);
  for (auto& n : j.paperNames) SendMessageW(j.cbPaper, CB_ADDSTRING, 0, (LPARAM)n.c_str());
  if (j.paperSel >= 0) SendMessageW(j.cbPaper, CB_SETCURSEL, j.paperSel, 0);
  EnableWindow(j.cbPaper, !j.paperNames.empty());
}
static LRESULT CALLBACK PrintProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  PrintJob* j = (PrintJob*)GetWindowLongPtrW(h, GWLP_USERDATA);
  if (!j) return DefWindowProcW(h, m, w, l);
  switch (m) {
    case WM_COMMAND: {
      int id = LOWORD(w), code = HIWORD(w);
      if (id == IDOK) { PrintCollect(*j); if (!j->sheets.empty()) { j->ok = true; j->done = true; } return 0; }
      if (id == IDCANCEL) { j->done = true; return 0; }
      if (id == 201 || id == 202) { j->preview += id == 201 ? -1 : 1; PrintCollect(*j); return 0; }
      if (id == 203) {  // คุณสมบัติของเครื่องพิมพ์ (ถาดกระดาษ คุณภาพ ฯลฯ) จากไดรเวอร์เอง
        HANDLE hp = nullptr;
        if (JobDm(*j) && OpenPrinterW((LPWSTR)j->printer.c_str(), &hp, nullptr)) {
          DocumentPropertiesW(h, hp, (LPWSTR)j->printer.c_str(), JobDm(*j), JobDm(*j), DM_IN_PROMPT | DM_IN_BUFFER | DM_OUT_BUFFER);
          ClosePrinter(hp);
          for (int i = 0; i < (int)j->paperIds.size(); i++) if (JobDm(*j)->dmPaperSize == (short)j->paperIds[i]) { j->paperSel = i; SendMessageW(j->cbPaper, CB_SETCURSEL, i, 0); }
          ReadPaper(*j); PrintCollect(*j);
        }
        return 0;
      }
      if ((HWND)l == j->cbPrinter && code == CBN_SELCHANGE) {
        int i = (int)SendMessageW(j->cbPrinter, CB_GETCURSEL, 0, 0);
        if (i >= 0 && i < (int)j->printers.size()) { j->printer = j->printers[i]; WaitCursor wc; LoadPrinter(*j); PrintFillPapers(*j); }
        PrintCollect(*j);
        return 0;
      }
      if ((HWND)l == j->cbPaper && code == CBN_SELCHANGE) {  // เปลี่ยนขนาดกระดาษ: ถามพื้นที่ที่พิมพ์ได้ของกระดาษใหม่จากไดรเวอร์
        j->paperSel = (int)SendMessageW(j->cbPaper, CB_GETCURSEL, 0, 0);
        WaitCursor wc; ApplyDevmode(*j); ReadPaper(*j); PrintCollect(*j);
        return 0;
      }
      if ((HWND)l == j->edRange && code == EN_CHANGE) {  // พิมพ์ช่วงหน้า: เลือกตัวเลือก "ระบุหน้า" ให้เอง
        SendMessageW(j->rbAll, BM_SETCHECK, BST_UNCHECKED, 0); SendMessageW(j->rbCur, BM_SETCHECK, BST_UNCHECKED, 0); SendMessageW(j->rbRange, BM_SETCHECK, BST_CHECKED, 0);
        PrintCollect(*j);
        return 0;
      }
      if (code == CBN_SELCHANGE || code == BN_CLICKED || (code == EN_CHANGE && ((HWND)l == j->edCopies || (HWND)l == j->edPct))) { PrintCollect(*j); return 0; }
      break;
    }
    case WM_CLOSE: j->done = true; return 0;
    // สีตามธีม: ข้อความ ช่องพิมพ์ รายการ ปุ่ม ช่องติ๊ก และปุ่มตัวเลือก วาดด้วยตัวช่วยชุดเดียวกับกล่องโต้ตอบอื่น
    case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: SetBkMode((HDC)w, TRANSPARENT); SetTextColor((HDC)w, TEXT); return (LRESULT)ModalBrush(false);
    case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: SetBkColor((HDC)w, ModalField()); SetTextColor((HDC)w, TEXT); return (LRESULT)ModalBrush(true);
    case WM_ERASEBKGND: { RECT cr; GetClientRect(h, &cr); FillRc((HDC)w, cr, ModalBg()); return 1; }
    case WM_DRAWITEM: if (((DRAWITEMSTRUCT*)l)->CtlType == ODT_BUTTON) { DrawModalButton((DRAWITEMSTRUCT*)l); return TRUE; } break;
    case WM_NOTIFY: {
      NMHDR* nh = (NMHDR*)l;
      if (nh->code == NM_CUSTOMDRAW) {
        NMCUSTOMDRAW* cd = (NMCUSTOMDRAW*)l;
        DWORD type = GetWindowLongW(nh->hwndFrom, GWL_STYLE) & 0xF;
        if (type == BS_AUTOCHECKBOX || type == BS_AUTORADIOBUTTON) {
          if (cd->dwDrawStage == CDDS_PREPAINT) { DrawModalCheck(nh->hwndFrom, cd->hdc, cd->rc); return CDRF_SKIPDEFAULT; }
        }
      }
      break;
    }
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); PrintPaintPreview(*j, dc); EndPaint(h, &ps); return 0; }
  }
  return DefWindowProcW(h, m, w, l);
}
/** แสดงหน้าต่างพิมพ์. คืน true เมื่อผู้ใช้กดพิมพ์ (ค่าที่เลือกอยู่ใน j) */
static bool PrintDialog(PrintJob& j) {
  DWORD need = 0, n = 0;
  EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, nullptr, 4, nullptr, 0, &need, &n);
  std::vector<BYTE> buf(need + 16);
  if (need && EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, nullptr, 4, buf.data(), need, &need, &n)) {
    PRINTER_INFO_4W* pi = (PRINTER_INFO_4W*)buf.data();
    for (DWORD i = 0; i < n; i++) j.printers.push_back(pi[i].pPrinterName);
  }
  if (j.printers.empty()) { Error(T(L"ไม่พบเครื่องพิมพ์ในเครื่องนี้")); return false; }
  wchar_t def[512] = L""; DWORD dl = 512; GetDefaultPrinterW(def, &dl);
  j.printer = j.printers[0];
  for (auto& p : j.printers) if (p == def) j.printer = p;
  if (g_prLast) for (auto& p : j.printers) if (p == g_lastPrinter) j.printer = p;   // เครื่องพิมพ์ที่ใช้ครั้งล่าสุดมาก่อนเครื่องพิมพ์เริ่มต้นของ Windows
  { WaitCursor wc; LoadPrinter(j); }

  static bool reg = false;
  HINSTANCE inst = GetModuleHandleW(nullptr);
  if (!reg) { WNDCLASSW wc{}; wc.lpfnWndProc = PrintProc; wc.hInstance = inst; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = L"WPdfPrint"; RegisterClassW(&wc); reg = true; }
  RECT o; GetWindowRect(A.hwnd, &o);
  RECT r{0, 0, S(980), S(700)}; AdjustWindowRect(&r, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE);
  int ww = r.right - r.left, wh = r.bottom - r.top;
  j.wnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"WPdfPrint", T(L"พิมพ์"), WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
                          o.left + (o.right - o.left - ww) / 2, max(0L, o.top + (o.bottom - o.top - wh) / 2), ww, wh, A.hwnd, nullptr, inst, nullptr);
  SetWindowLongPtrW(j.wnd, GWLP_USERDATA, (LONG_PTR)&j);
  DarkTitle(j.wnd);
  HFONT uiFont = g_font, uiBold = g_fontBold;   // ฟอนต์เดียวกับส่วนอื่นของโปรแกรม
  auto ctl = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id, HFONT f = nullptr) {
    // ปุ่มกดวาดเองตามธีม (WM_DRAWITEM); ช่องพิมพ์ใช้ขอบเรียบ; รายการเลือกวาดช่องปิดเอง (ThemeCombo)
    bool button = lstrcmpW(cls, L"BUTTON") == 0, edit = lstrcmpW(cls, L"EDIT") == 0, combo = lstrcmpW(cls, L"COMBOBOX") == 0;
    DWORD type = style & 0xF;
    bool push = button && (type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON);
    if (push) style = (style & ~0xFul) | BS_OWNERDRAW;
    if (edit) style |= WS_BORDER;
    if (lstrcmpW(cls, L"STATIC") == 0 && h <= 18) { y -= 1; h = 22; }   // ฟอนต์ของโปรแกรมสูงกว่า Segoe UI: ป้ายข้อความต้องสูงพอไม่ให้ถูกตัด
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h), j.wnd, (HMENU)(INT_PTR)id, inst, nullptr);
    SendMessageW(c, WM_SETFONT, (WPARAM)(f ? f : uiFont), TRUE);
    if (push && type == BS_DEFPUSHBUTTON) SetPropW(c, L"WPdfPrimary", (HANDLE)1);
    if (combo) ThemeCombo(c);
    return c;
  };
  auto combo = [&](int x, int y, int w, int id, std::initializer_list<const wchar_t*> items, int sel = 0) {
    HWND c = ctl(L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, x, y, w, 320, id);
    for (const wchar_t* s : items) SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)s);
    SendMessageW(c, CB_SETCURSEL, sel, 0);
    return c;
  };
  int x = 22, y = 14, W = 340;
  // --- เครื่องพิมพ์ ---
  ctl(L"STATIC", T(L"เครื่องพิมพ์"), 0, x, y, W, 18, -1, uiBold); y += 21;
  j.cbPrinter = ctl(L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, x, y, 222, 300, 101);
  ctl(L"BUTTON", T(L"คุณสมบัติ…"), WS_TABSTOP, x + 230, y - 1, 110, 26, 203); y += 35;
  for (size_t i = 0; i < j.printers.size(); i++) { SendMessageW(j.cbPrinter, CB_ADDSTRING, 0, (LPARAM)j.printers[i].c_str()); if (j.printers[i] == j.printer) SendMessageW(j.cbPrinter, CB_SETCURSEL, i, 0); }
  ctl(L"STATIC", T(L"จำนวนชุด"), 0, x, y + 4, 64, 18, -1);
  j.edCopies = ctl(L"EDIT", L"1", WS_TABSTOP | ES_NUMBER | ES_CENTER, x + 66, y, 44, 24, 102);
  j.ckCollate = ctl(L"BUTTON", T(L"เรียงชุด"), WS_TABSTOP | BS_AUTOCHECKBOX, x + 122, y + 2, 90, 22, 110);
  SendMessageW(j.ckCollate, BM_SETCHECK, BST_CHECKED, 0);
  j.ckGray = ctl(L"BUTTON", T(L"ขาวดำ (ระดับสีเทา)"), WS_TABSTOP | BS_AUTOCHECKBOX, x + 212, y + 2, 130, 22, 111); y += 35;
  ctl(L"STATIC", T(L"กระดาษ"), 0, x, y + 4, 64, 18, -1);
  j.cbPaper = ctl(L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, x + 66, y, 274, 320, 112); y += 34;
  PrintFillPapers(j);
  ctl(L"STATIC", T(L"สองด้าน"), 0, x, y + 4, 64, 18, -1);
  j.cbDuplex = combo(x + 66, y, 274, 113, {T(L"พิมพ์ด้านเดียว"), T(L"สองด้าน พลิกตามด้านยาว"), T(L"สองด้าน พลิกตามด้านสั้น")}); y += 38;
  // --- หน้าที่จะพิมพ์ ---
  ctl(L"STATIC", T(L"หน้าที่จะพิมพ์"), 0, x, y, W, 18, -1, uiBold); y += 22;
  j.rbAll = ctl(L"BUTTON", T(L"ทุกหน้า"), WS_TABSTOP | BS_AUTORADIOBUTTON | WS_GROUP, x, y, 100, 22, 104);
  std::wstring cur = std::wstring(T(L"หน้าปัจจุบัน")) + L" (" + std::to_wstring(A.curPage + 1) + L")";
  j.rbCur = ctl(L"BUTTON", cur.c_str(), BS_AUTORADIOBUTTON, x + 104, y, 236, 22, 105); y += 26;
  j.rbRange = ctl(L"BUTTON", T(L"ระบุหน้า"), BS_AUTORADIOBUTTON, x, y, 100, 22, 106);
  j.edRange = ctl(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, x + 104, y - 1, 236, 24, 107); y += 26;
  ctl(L"STATIC", T(L"ตัวอย่าง: 1-5, 8, 11-13"), 0, x + 104, y, 236, 18, -1); y += 22;
  SendMessageW(j.rbAll, BM_SETCHECK, BST_CHECKED, 0);
  j.cbSubset = combo(x, y, 196, 114, {T(L"ทุกหน้าในช่วง"), T(L"เฉพาะหน้าคี่"), T(L"เฉพาะหน้าคู่")});
  j.ckReverse = ctl(L"BUTTON", T(L"กลับลำดับหน้า"), WS_TABSTOP | BS_AUTOCHECKBOX, x + 208, y + 2, 132, 22, 115); y += 38;
  // --- ขนาดและการจัดหน้า ---
  ctl(L"STATIC", T(L"ขนาดและการจัดหน้า"), 0, x, y, W, 18, -1, uiBold); y += 22;
  j.cbMode = combo(x, y, W, 116, {T(L"หนึ่งหน้าต่อแผ่น"), T(L"หลายหน้าต่อแผ่น"), T(L"เล่มพับกลาง (Booklet)")}); y += 34;
  j.cbScale = combo(x, y, 236, 108, {T(L"พอดีกับกระดาษ"), T(L"ขนาดจริง"), T(L"ย่อเฉพาะหน้าที่ใหญ่เกินกระดาษ"), T(L"กำหนดเปอร์เซ็นต์เอง")});
  j.edPct = ctl(L"EDIT", L"100", WS_TABSTOP | ES_NUMBER | ES_CENTER, x + 244, y, 60, 24, 117);
  ctl(L"STATIC", L"%", 0, x + 310, y + 4, 20, 18, -1); y += 34;
  ctl(L"STATIC", T(L"หน้าต่อแผ่น"), 0, x, y + 4, 104, 18, -1);
  j.cbNup = combo(x + 108, y, 62, 118, {L"2", L"4", L"6", L"9", L"16"}, 1);
  j.ckBorder = ctl(L"BUTTON", T(L"ตีกรอบรอบหน้า"), WS_TABSTOP | BS_AUTOCHECKBOX, x + 184, y + 2, 156, 22, 119); y += 34;
  ctl(L"STATIC", T(L"แนวกระดาษ"), 0, x, y + 4, 80, 18, -1);
  j.cbOrient = combo(x + 84, y, 256, 109, {T(L"อัตโนมัติตามหน้าเอกสาร"), T(L"แนวตั้ง"), T(L"แนวนอน")}); y += 34;
  ctl(L"STATIC", T(L"เนื้อหา"), 0, x, y + 4, 80, 18, -1);
  j.cbContent = combo(x + 84, y, 256, 120, {T(L"เอกสารและ comment"), T(L"เอกสารอย่างเดียว")}); y += 36;
  j.lblInfo = ctl(L"STATIC", L"", 0, x, y, W, 18, -1);
  // --- ภาพตัวอย่างทางขวา พร้อมปุ่มเลื่อน ---
  j.rcPrev = RECT{S(386), S(14), S(958), S(632)};
  ctl(L"BUTTON", L"<", WS_TABSTOP, 386, 644, 40, 30, 201);
  j.lblPage = ctl(L"STATIC", L"", SS_CENTER | SS_CENTERIMAGE, 432, 644, 288, 30, -1);
  ctl(L"BUTTON", L">", WS_TABSTOP, 726, 644, 40, 30, 202);
  ctl(L"BUTTON", T(L"พิมพ์"), WS_TABSTOP | BS_DEFPUSHBUTTON, 780, 644, 86, 30, IDOK);
  ctl(L"BUTTON", T(L"ยกเลิก"), WS_TABSTOP, 872, 644, 86, 30, IDCANCEL);
  // ค่าเริ่มต้นจากหน้าตั้งค่า
  SendMessageW(j.cbScale, CB_SETCURSEL, min(2, max(0, g_prScale)), 0);
  SendMessageW(j.cbContent, CB_SETCURSEL, g_prAnnots ? 0 : 1, 0);
  SendMessageW(j.ckGray, BM_SETCHECK, g_prGray ? BST_CHECKED : BST_UNCHECKED, 0);
  PrintCollect(j);

  EnableWindow(A.hwnd, FALSE);
  ShowWindow(j.wnd, SW_SHOW);
  MSG msg;
  while (!j.done) {
    BOOL got = GetMessageW(&msg, nullptr, 0, 0);
    if (got <= 0) { if (got == 0) PostQuitMessage((int)msg.wParam); break; }
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) break;
    if (!IsDialogMessageW(j.wnd, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
  }
  EnableWindow(A.hwnd, TRUE);
  SetForegroundWindow(A.hwnd);
  DestroyWindow(j.wnd);
  if (j.bmp) { DeleteObject(j.bmp); j.bmp = nullptr; }
  return j.ok;
}
static void Print() {
  PrintJob j;
  if (!PrintDialog(j)) return;
  g_lastPrinter = j.printer; PutSettingStr(L"LastPrinter", g_lastPrinter);
  if (RunPrint(j, nullptr)) Toast(T(L"ส่งงานพิมพ์แล้ว")); else Error(std::wstring(T(L"พิมพ์ไม่สำเร็จ ตรวจสอบเครื่องพิมพ์แล้วลองอีกครั้ง")) + L"\n\n" + g_printErr);
}

// ---------- Windows integration ----------
static void RegSet(HKEY root, const std::wstring& key, const wchar_t* name, const std::wstring& value) {
  HKEY k;
  if (RegCreateKeyExW(root, key.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) == ERROR_SUCCESS) {
    RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)value.c_str(), (DWORD)((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
  }
}
static bool RegExists(HKEY root, const std::wstring& key) { HKEY k; if (RegOpenKeyExW(root, key.c_str(), 0, KEY_READ, &k) != ERROR_SUCCESS) return false; RegCloseKey(k); return true; }
static bool IsWin8Plus() {
  typedef LONG(WINAPI* Fn)(OSVERSIONINFOW*);
  Fn f = (Fn)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
  OSVERSIONINFOW v{}; v.dwOSVersionInfoSize = sizeof v;
  if (!f || f(&v) != 0) return true;
  return v.dwMajorVersion > 6 || (v.dwMajorVersion == 6 && v.dwMinorVersion >= 2);
}
/** silent = เรียกจากตัวติดตั้ง: ลงทะเบียนเงียบ ๆ ไม่แสดงกล่องข้อความและไม่เปิดหน้าตั้งค่า */
static void RegisterDefaultApp(bool silent = false) {
  std::wstring exe = ExePath(), cls = L"Software\\Classes\\", cap = L"Software\\W-PDFViewer\\Capabilities";
  RegSet(HKEY_CURRENT_USER, cls + PROGID, nullptr, L"PDF Document");
  RegSet(HKEY_CURRENT_USER, cls + PROGID + L"\\DefaultIcon", nullptr, L"\"" + exe + L"\",0");
  RegSet(HKEY_CURRENT_USER, cls + PROGID + L"\\shell\\open\\command", nullptr, L"\"" + exe + L"\" \"%1\"");
  RegSet(HKEY_CURRENT_USER, cls + L".pdf\\OpenWithProgids", PROGID, L"");
  RegSet(HKEY_CURRENT_USER, cls + L"Applications\\W-PDFViewer.exe\\shell\\open\\command", nullptr, L"\"" + exe + L"\" \"%1\"");
  RegSet(HKEY_CURRENT_USER, cap, L"ApplicationName", APP);
  RegSet(HKEY_CURRENT_USER, cap, L"ApplicationDescription", T(L"โปรแกรมเปิดอ่านและแก้ไขไฟล์ PDF"));
  RegSet(HKEY_CURRENT_USER, cap + L"\\FileAssociations", L".pdf", PROGID);
  RegSet(HKEY_CURRENT_USER, L"Software\\RegisteredApplications", APP, cap);
  if (silent) {
    if (!IsWin8Plus()) {  // Windows 7 ตั้งให้ได้เลย; รุ่นใหม่กว่าผู้ใช้ต้องยืนยันเองในหน้าตั้งค่า (ตัวติดตั้งจะเปิดให้)
      RegSet(HKEY_CURRENT_USER, cls + L".pdf", nullptr, PROGID);
      RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\.pdf\\UserChoice");
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return;
  }
  if (IsWin8Plus()) {
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    MessageBoxW(A.hwnd, T(L"ลงทะเบียน W-PDFViewer กับ Windows แล้ว\n\nWindows 8/10/11 ให้ผู้ใช้เป็นคนยืนยันเอง: ในหน้าตั้งค่าที่จะเปิดขึ้น ค้นหา .pdf แล้วเลือก W-PDFViewer\n(หรือคลิกขวาที่ไฟล์ PDF เลือก เปิดด้วย, เลือกแอปอื่น, W-PDFViewer แล้วกด เสมอ)"), APP, MB_OK | MB_ICONINFORMATION);
    ShellExecuteW(A.hwnd, L"open", L"ms-settings:defaultapps", nullptr, nullptr, SW_SHOWNORMAL);
  } else {
    RegSet(HKEY_CURRENT_USER, cls + L".pdf", nullptr, PROGID);
    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\.pdf\\UserChoice");
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    MessageBoxW(A.hwnd, T(L"ตั้ง W-PDFViewer เป็นโปรแกรมเริ่มต้นสำหรับไฟล์ PDF แล้ว"), APP, MB_OK | MB_ICONINFORMATION);
  }
}
static const wchar_t* CTX_EXT[] = { L".doc", L".docx", L".xls", L".xlsx", L".ppt", L".pptx", L".rtf", L".png", L".jpg", L".jpeg", L".bmp", L".gif", L".tif" };
static std::wstring CtxKey(const wchar_t* ext) { return std::wstring(L"Software\\Classes\\SystemFileAssociations\\") + ext + L"\\shell\\WPDFViewer.Convert"; }
/** want: -1 = สลับ, 0 = เอาออก, 1 = เพิ่ม */
static void ToggleContextMenu(int want = -1) {
  bool on = want < 0 ? RegExists(HKEY_CURRENT_USER, CtxKey(L".docx")) : want == 0;
  for (auto e : CTX_EXT) {
    if (on) { RegDeleteKeyW(HKEY_CURRENT_USER, (CtxKey(e) + L"\\command").c_str()); RegDeleteKeyW(HKEY_CURRENT_USER, CtxKey(e).c_str()); }
    else {
      RegSet(HKEY_CURRENT_USER, CtxKey(e), nullptr, T(L"แปลงเป็น PDF ด้วย W-PDFViewer"));
      RegSet(HKEY_CURRENT_USER, CtxKey(e), L"Icon", ExePath());
      RegSet(HKEY_CURRENT_USER, CtxKey(e) + L"\\command", nullptr, L"\"" + ExePath() + L"\" --convert \"%1\"");
    }
  }
  if (want < 0) Notify(on ? T(L"เอาเมนูคลิกขวาออกแล้ว") : T(L"เพิ่มเมนูคลิกขวา “แปลงเป็น PDF ด้วย W-PDFViewer” แล้ว"));   // กดจากเมนู: ยืนยันผลด้วยกล่องข้อความ
}
// ---------- Office add-in (ปุ่ม Save as W-PDF ใน Word, PowerPoint, Excel) ----------
static const wchar_t* ADDIN_PROGID = L"WPDFViewer.OfficeAddin";
static const wchar_t* ADDIN_CLSID = L"{7D3C1A52-9B1E-4C6F-A241-5E0F3B8C6D91}";
static const wchar_t* OFFICE_APPS[] = { L"Word", L"PowerPoint", L"Excel" };
static void RegSetView(const std::wstring& key, const wchar_t* name, const std::wstring& value, REGSAM view) {
  HKEY k;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, key.c_str(), 0, nullptr, 0, KEY_WRITE | view, nullptr, &k, nullptr) == ERROR_SUCCESS) {
    RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)value.c_str(), (DWORD)((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
  }
}
static void RegDeleteTreeView(const std::wstring& parent, const wchar_t* sub, REGSAM view) {
  HKEY k;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, parent.c_str(), 0, KEY_ALL_ACCESS | view, &k) == ERROR_SUCCESS) { RegDeleteTreeW(k, sub); RegCloseKey(k); }
}
static std::wstring AddinKey(const wchar_t* app) { return std::wstring(L"Software\\Microsoft\\Office\\") + app + L"\\Addins\\" + ADDIN_PROGID; }
static bool OfficeAddinInstalled() { return RegExists(HKEY_CURRENT_USER, AddinKey(L"Word")); }
/** want: -1 = สลับ, 0 = เอาออก, 1 = ติดตั้ง */
static void ToggleOfficeAddin(int want = -1) {
  std::wstring exe = ExePath(), dir = exe.substr(0, exe.find_last_of(L"\\/") + 1);
  bool on = want < 0 ? OfficeAddinInstalled() : want == 0;
  // Office 64 บิตโหลด DLL 64 บิต, Office 32 บิตโหลด DLL 32 บิต จึงลงทะเบียนทั้งสองมุมมองของ registry
  struct { REGSAM view; const wchar_t* dll; } v[2] = { {KEY_WOW64_64KEY, L"WPDFOffice64.dll"}, {KEY_WOW64_32KEY, L"WPDFOffice32.dll"} };
  if (!on) {
    for (auto& x : v) if (GetFileAttributesW((dir + x.dll).c_str()) == INVALID_FILE_ATTRIBUTES) { Error(T(L"ไม่พบไฟล์ add-in ข้างตัวโปรแกรม:\n") + dir + x.dll); return; }
  }
  for (auto& x : v) {
    if (on) {
      RegDeleteTreeView(L"Software\\Classes\\CLSID", ADDIN_CLSID, x.view);
      RegDeleteTreeView(L"Software\\Classes", ADDIN_PROGID, x.view);
    } else {
      std::wstring c = std::wstring(L"Software\\Classes\\CLSID\\") + ADDIN_CLSID;
      RegSetView(c, nullptr, L"W-PDFViewer Office Add-in", x.view);
      RegSetView(c + L"\\InprocServer32", nullptr, dir + x.dll, x.view);
      RegSetView(c + L"\\InprocServer32", L"ThreadingModel", L"Apartment", x.view);
      RegSetView(c + L"\\ProgID", nullptr, ADDIN_PROGID, x.view);
      RegSetView(std::wstring(L"Software\\Classes\\") + ADDIN_PROGID + L"\\CLSID", nullptr, ADDIN_CLSID, x.view);
    }
  }
  for (auto app : OFFICE_APPS) {
    if (on) { RegDeleteTreeView(std::wstring(L"Software\\Microsoft\\Office\\") + app + L"\\Addins", ADDIN_PROGID, 0); continue; }
    RegSet(HKEY_CURRENT_USER, AddinKey(app), L"FriendlyName", L"W-PDFViewer");
    RegSet(HKEY_CURRENT_USER, AddinKey(app), L"Description", L"Save as W-PDF");
    HKEY k; DWORD load = 3;  // โหลดตอนเปิดโปรแกรม Office
    if (RegOpenKeyExW(HKEY_CURRENT_USER, AddinKey(app).c_str(), 0, KEY_WRITE, &k) == ERROR_SUCCESS) { RegSetValueExW(k, L"LoadBehavior", 0, REG_DWORD, (const BYTE*)&load, sizeof load); RegCloseKey(k); }
  }
  if (!on) RegSet(HKEY_CURRENT_USER, L"Software\\W-PDFViewer", L"ExePath", exe);
  if (want < 0) Notify(on ? T(L"เอาปุ่ม Save as W-PDF ออกจาก Office แล้ว") : T(L"เพิ่มปุ่ม Save as W-PDF ใน Word, PowerPoint และ Excel แล้ว (ปิดแล้วเปิดโปรแกรม Office ใหม่)"));
}

/** ใช้ตอนถอนการติดตั้ง: เอาทุกอย่างที่โปรแกรมเคยลงทะเบียนไว้กับ Windows และ Office ออก */
static void UnregisterAll() {
  ToggleOfficeAddin(0);
  ToggleContextMenu(0);
  RegDeleteTreeView(L"Software\\Classes", PROGID, 0);
  RegDeleteTreeView(L"Software\\Classes\\Applications", L"W-PDFViewer.exe", 0);
  HKEY k;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\.pdf\\OpenWithProgids", 0, KEY_WRITE, &k) == ERROR_SUCCESS) { RegDeleteValueW(k, PROGID); RegCloseKey(k); }
  if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\RegisteredApplications", 0, KEY_WRITE, &k) == ERROR_SUCCESS) { RegDeleteValueW(k, APP); RegCloseKey(k); }
  RegDeleteTreeView(L"Software", L"W-PDFViewer", 0);
  SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

static std::wstring SpoolDir() { wchar_t b[MAX_PATH]; ExpandEnvironmentStringsW(L"%ProgramData%\\W-PDFViewer\\spool", b, MAX_PATH); return b; }
static void TogglePrinter() {
  if (!IsWin8Plus()) { Error(T(L"เครื่องพิมพ์เสมือนต้องใช้ Windows 10 ขึ้นไป (ใช้ไดรเวอร์ Microsoft Print To PDF)")); return; }
  bool on = GetFileAttributesW(SpoolDir().c_str()) != INVALID_FILE_ATTRIBUTES;
  if (!Ask(on ? T(L"ถอนการติดตั้งเครื่องพิมพ์ “W-PDFViewer”?") : T(L"ติดตั้งเครื่องพิมพ์ “W-PDFViewer”?\n\nสั่งพิมพ์จาก Word, PowerPoint หรือโปรแกรมใดก็ได้มาที่เครื่องพิมพ์นี้ แล้วผลลัพธ์จะเปิดเป็น PDF ใน W-PDFViewer (ต้องเปิดโปรแกรมนี้ค้างไว้)\nต้องใช้สิทธิ์ผู้ดูแลระบบ"))) return;
  std::wstring ps = WriteScript(PS_PRINTER);
  std::wstring args = L"-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File \"" + ps + L"\" " + (on ? L"remove" : L"install");
  SHELLEXECUTEINFOW se{}; se.cbSize = sizeof se; se.fMask = SEE_MASK_NOCLOSEPROCESS; se.hwnd = A.hwnd; se.lpVerb = L"runas";
  se.lpFile = L"powershell.exe"; se.lpParameters = args.c_str(); se.nShow = SW_HIDE;
  if (ShellExecuteExW(&se) && se.hProcess) {
    WaitCursor wc;
    WaitForSingleObject(se.hProcess, 120000);
    DWORD code = 1; GetExitCodeProcess(se.hProcess, &code); CloseHandle(se.hProcess);
    if (code == 0) Notify(on ? T(L"ถอนเครื่องพิมพ์แล้ว") : T(L"ติดตั้งเครื่องพิมพ์ W-PDFViewer แล้ว")); else Error(T(L"ตั้งค่าเครื่องพิมพ์ไม่สำเร็จ"));
  }
  DeleteFileW(ps.c_str());
}
/** ตรวจงานพิมพ์ที่เครื่องพิมพ์เสมือนเขียนเสร็จแล้ว แล้วเปิดเป็นเอกสารใหม่ */
static void PollSpool() {
  static LONGLONG lastSize = -1;
  std::wstring f = SpoolDir() + L"\\printout.pdf";
  WIN32_FILE_ATTRIBUTE_DATA d;
  if (!GetFileAttributesExW(f.c_str(), GetFileExInfoStandard, &d)) { lastSize = -1; return; }
  LONGLONG size = ((LONGLONG)d.nFileSizeHigh << 32) | d.nFileSizeLow;
  if (size == 0 || size != lastSize) { lastSize = size; return; }
  Bytes b;
  if (!ReadFileBytes(f, b) || b.size() < 16 || memcmp(b.data(), "%PDF-", 5) != 0) return;
  std::string tail((const char*)b.data() + (b.size() > 2048 ? b.size() - 2048 : 0), min((size_t)2048, b.size()));
  if (tail.find("%%EOF") == std::string::npos) return;
  std::wstring tmp = TempFile(L".pdf");
  if (!WriteFileBytes(tmp, b) || !DeleteFileW(f.c_str())) return;
  lastSize = -1;
  OpenPath(tmp, true, T(L"เอกสารจากเครื่องพิมพ์"));   // งานพิมพ์ที่รับมาเปิดเป็นแท็บใหม่
  DeleteFileW(tmp.c_str());
}

// ---------- settings: language / theme / view mode ----------
static const wchar_t* SET_KEY = L"Software\\W-PDFViewer\\Settings";
static int GetSetting(const wchar_t* name, int def) {
  HKEY k; DWORD v = (DWORD)def, sz = sizeof v;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, SET_KEY, 0, KEY_READ, &k) != ERROR_SUCCESS) return def;
  if (RegQueryValueExW(k, name, nullptr, nullptr, (BYTE*)&v, &sz) != ERROR_SUCCESS) v = (DWORD)def;
  RegCloseKey(k);
  return (int)v;
}
static void PutSetting(const wchar_t* name, int value) {
  if (g_quiet) return;  // โหมดทดสอบไม่แตะค่าที่ผู้ใช้ตั้งไว้
  HKEY k; DWORD v = (DWORD)value;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, SET_KEY, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) == ERROR_SUCCESS) {
    RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE*)&v, sizeof v);
    RegCloseKey(k);
  }
}
static bool SystemDark() {
  HKEY k; DWORD v = 1, sz = sizeof v;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0, KEY_READ, &k) != ERROR_SUCCESS) return false;
  if (RegQueryValueExW(k, L"AppsUseLightTheme", nullptr, nullptr, (BYTE*)&v, &sz) != ERROR_SUCCESS) v = 1;
  RegCloseKey(k);
  return v == 0;
}
static HBRUSH g_editBrush = nullptr;
/** themeSet: 0 = ตามระบบ, 1 = สว่าง, 2 = มืด */
static void ApplyTheme() {
  SetTheme(A.themeSet == 2 || (A.themeSet == 0 && SystemDark()));
  if (g_editBrush) DeleteObject(g_editBrush);
  g_editBrush = CreateSolidBrush(SURFACE);
  if (!A.hwnd) return;
  if (HMODULE dwm = LoadLibraryW(L"dwmapi.dll")) {  // แถบชื่อหน้าต่างสีมืด (Windows 10 ขึ้นไป; รุ่นเก่าจะเมินคำสั่งนี้)
    typedef HRESULT(WINAPI* Fn)(HWND, DWORD, LPCVOID, DWORD);
    Fn f = (Fn)(void*)GetProcAddress(dwm, "DwmSetWindowAttribute");
    BOOL on = g_dark;
    if (f && f(A.hwnd, 20, &on, sizeof on) != 0) f(A.hwnd, 19, &on, sizeof on);
  }
  SetWindowPos(A.hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
  Layout();
  RedrawWindow(A.hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
}
/** langSet: 0 = English (ค่าเริ่มต้น), 1 = ตามระบบ, 2 = ไทย */
static void ApplyLang() {
  g_en = A.langSet == 0 || (A.langSet == 1 && PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_THAI);
  if (!A.hwnd) return;
  SendMessageW(A.hFind, 0x1501 /* EM_SETCUEBANNER */, TRUE, (LPARAM)T(L"ค้นหาข้อความ"));
  SetDirty(A.dirty);
}
static void SetViewMode(int cols, bool cover) {
  A.cols = cols; A.cover = cover;
  PutSetting(L"Cols", cols); PutSetting(L"Cover", cover);
  Relayout();
}
static std::wstring GetSettingStr(const wchar_t* name) {
  HKEY k; wchar_t buf[512] = L""; DWORD sz = sizeof buf - sizeof(wchar_t);
  if (RegOpenKeyExW(HKEY_CURRENT_USER, SET_KEY, 0, KEY_READ, &k) != ERROR_SUCCESS) return L"";
  if (RegQueryValueExW(k, name, nullptr, nullptr, (BYTE*)buf, &sz) != ERROR_SUCCESS) buf[0] = 0;
  RegCloseKey(k);
  return buf;
}
static void PutSettingStr(const wchar_t* name, const std::wstring& v) {
  if (g_quiet) return;
  HKEY k;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, SET_KEY, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) == ERROR_SUCCESS) {
    RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
  }
}
// ---------- หน้าตั้งค่า (Preferences): โปรแกรมวาดเองทั้งหน้าต่าง สีตามธีม หมวดหมู่ทางซ้าย ค่าของหมวดที่เลือกทางขวาจัดเป็นกลุ่ม ----------
static void MAdd(HMENU m, int id, const wchar_t* s, bool checked);
static void MenuMeasure(MEASUREITEMSTRUCT* mi);
static void MenuDraw(DRAWITEMSTRUCT* di);
static void MenuApplyTheme(HMENU m);
static void MenuFree();
enum { PK_GROUP, PK_COMBO, PK_CHECK, PK_TEXT, PK_NOTE, PK_BUTTON };
struct PrefItem { int cat, kind; std::wstring label; int* iv = nullptr; std::wstring* sv = nullptr; std::vector<std::wstring> items; RECT rc{}, box{}; bool off = false, pass = false; HWND edit = nullptr; };
struct PrefState {
  std::vector<PrefItem>* items = nullptr; std::vector<std::wstring> cats;
  HWND wnd = nullptr; HBRUSH editBrush = nullptr;
  int cat = 0, hotCat = -1, hotItem = -1, hotBtn = -1; bool done = false, ok = false, tracking = false;
  bool single = false; std::wstring okText; int contentBottom = 0;   // single = กล่องตั้งค่าแบบหน้าเดียว ไม่มีรายการหมวดหมู่
  RECT rcList{}, rcOk{}, rcCancel{};
};
static COLORREF PrefBg() { return g_dark ? RGB(43, 45, 49) : RGB(255, 255, 255); }
static COLORREF PrefCard() { return g_dark ? RGB(36, 38, 42) : RGB(247, 248, 250); }
static COLORREF PrefField() { return g_dark ? RGB(30, 31, 34) : RGB(255, 255, 255); }
static RECT PrefCatRect(const PrefState& st, int i) { return RECT{st.rcList.left + S(6), st.rcList.top + S(8) + i * S(34), st.rcList.right - S(6), st.rcList.top + S(8) + i * S(34) + S(32)}; }
/** คำนวณตำแหน่งของทุกรายการในหมวดที่เลือก และย้ายกล่องพิมพ์ชื่อผู้เขียนไปยังตำแหน่งของมัน */
static void PrefLayout(PrefState& st) {
  RECT cr; GetClientRect(st.wnd, &cr);
  int foot = cr.bottom - S(60);
  st.rcList = RECT{S(16), S(16), S(222), foot - S(16)};
  st.rcOk = RECT{cr.right - S(16) - S(104) - S(10) - S(104), foot + S(13), cr.right - S(16) - S(104) - S(10), foot + S(47)};
  st.rcCancel = RECT{cr.right - S(16) - S(104), foot + S(13), cr.right - S(16), foot + S(47)};
  int gx = st.single ? S(20) : S(242), gr = cr.right - S(20), y = st.single ? S(18) : S(64);
  PrefItem* group = nullptr;
  auto closeGroup = [&]() { if (group) { group->box.bottom = y + S(6); y += S(22); } group = nullptr; };
  for (auto& it : *st.items) {
    it.rc = RECT{}; it.box = RECT{};
    if (it.cat != st.cat) continue;
    int h = 0;
    switch (it.kind) {
      case PK_GROUP:
        closeGroup();
        if (!it.label.empty()) { it.rc = RECT{gx, y, gr, y + S(24)}; y += S(28); }
        it.box = RECT{gx, y, gr, y}; y += S(6);
        group = &it;
        continue;
      case PK_COMBO: case PK_TEXT: h = S(40); break;
      case PK_CHECK: h = S(36); break;
      case PK_NOTE: h = S(26); break;
      case PK_BUTTON: h = S(46); break;
    }
    it.rc = RECT{gx + S(6), y, gr - S(6), y + h};
    if (it.kind == PK_COMBO || it.kind == PK_TEXT) it.box = RECT{gr - S(14) - S(270), y + S(5), gr - S(14), y + h - S(5)};
    if (it.kind == PK_BUTTON) it.box = RECT{gx + S(14), y + S(7), gx + S(14) + S(280), y + h - S(7)};
    if (it.kind == PK_TEXT && it.edit) {
      int eh = S(20);
      MoveWindow(it.edit, it.box.left + S(10), (it.box.top + it.box.bottom - eh) / 2, it.box.right - it.box.left - S(20), eh, TRUE);
    }
    y += h;
  }
  closeGroup();
  st.contentBottom = y;
  for (auto& it : *st.items) if (it.edit) ShowWindow(it.edit, it.cat == st.cat ? SW_SHOW : SW_HIDE);
}
static void PrefPaint(PrefState& st, HDC dc) {
  RECT cr; GetClientRect(st.wnd, &cr);
  FillRc(dc, cr, PrefBg());
  RECT foot{0, cr.bottom - S(60), cr.right, cr.bottom};
  FillRc(dc, foot, g_dark ? RGB(36, 38, 42) : RGB(245, 246, 249));
  RECT fl{0, foot.top, cr.right, foot.top + 1}; FillRc(dc, fl, LINE);
  Color bd = C(LINE);
  // --- รายการหมวดหมู่ ---
  if (!st.single) FillRound(dc, st.rcList, S(8), C(PrefCard()), &bd);
  for (int i = 0; i < (int)st.cats.size() && !st.single; i++) {
    RECT r = PrefCatRect(st, i);
    bool sel = i == st.cat;
    if (sel) FillRound(dc, r, S(6), C(ACCENT_SOFT)); else if (i == st.hotCat) FillRound(dc, r, S(6), C(HOVER));
    if (sel) { RECT bar{r.left, r.top + S(7), r.left + S(3), r.bottom - S(7)}; FillRc(dc, bar, ACCENT); }
    RECT tr{r.left + S(14), r.top, r.right - S(6), r.bottom};
    Text(dc, st.cats[i], tr, sel ? ACCENT : TEXT, DT_LEFT, sel ? g_fontBold : nullptr);   // Text จัดกึ่งกลางแนวตั้งให้เอง
  }
  // --- ชื่อหมวด และกลุ่มของค่า ---
  RECT title{S(242), S(16), cr.right - S(20), S(52)};
  if (!st.single) Text(dc, st.cats[st.cat], title, TEXT, DT_LEFT, g_fontTitle);
  int idx = -1;
  for (auto& it : *st.items) {
    idx++;
    if (it.cat != st.cat) continue;
    bool hot = idx == st.hotItem && !it.off;
    switch (it.kind) {
      case PK_GROUP: {
        if (!it.label.empty()) Text(dc, it.label, it.rc, MUTED, DT_LEFT, g_fontBold);
        FillRound(dc, it.box, S(8), C(PrefCard()), &bd);
        break;
      }
      case PK_COMBO: {
        RECT lr{it.rc.left + S(10), it.rc.top, it.box.left - S(10), it.rc.bottom};
        Text(dc, it.label, lr, TEXT);
        Color fb = C(hot ? ACCENT : LINE);
        FillRound(dc, it.box, S(6), C(PrefField()), &fb);
        int v = it.iv ? *it.iv : 0;
        RECT vr{it.box.left + S(10), it.box.top, it.box.right - S(28), it.box.bottom};
        if (v >= 0 && v < (int)it.items.size()) Text(dc, it.items[v], vr, TEXT);
        DrawIcon(dc, "down", it.box.right - S(24), (it.box.top + it.box.bottom - S(14)) / 2, S(14), C(MUTED), 2.0f);
        break;
      }
      case PK_TEXT: {
        RECT lr{it.rc.left + S(10), it.rc.top, it.box.left - S(10), it.rc.bottom};
        Text(dc, it.label, lr, TEXT);
        Color fb = C(it.edit && GetFocus() == it.edit ? ACCENT : LINE);
        FillRound(dc, it.box, S(6), C(PrefField()), &fb);
        break;
      }
      case PK_CHECK: {
        bool on = it.iv && *it.iv;
        int sz = S(18), bx = it.rc.left + S(10), by = (it.rc.top + it.rc.bottom - sz) / 2;
        RECT b{bx, by, bx + sz, by + sz};
        Color cb = C(hot ? ACCENT : g_dark ? RGB(110, 114, 124) : RGB(150, 156, 168));
        if (on) FillRound(dc, b, S(4), C(ACCENT)); else FillRound(dc, b, S(4), C(PrefField()), &cb);
        if (on) DrawIcon(dc, "check", bx + S(2), by + S(2), sz - S(4), C(ON_ACCENT), 2.6f);
        RECT lr{bx + sz + S(10), it.rc.top, it.rc.right - S(8), it.rc.bottom};
        Text(dc, it.label, lr, TEXT);
        break;
      }
      case PK_NOTE: {
        RECT lr{it.rc.left + S(10), it.rc.top, it.rc.right - S(8), it.rc.bottom};
        Text(dc, it.label, lr, MUTED, DT_LEFT, g_fontSmall);
        break;
      }
      case PK_BUTTON: {
        Color fb = C(it.off ? LINE : hot ? ACCENT : LINE);
        FillRound(dc, it.box, S(6), C(hot ? HOVER : PrefField()), &fb);
        Text(dc, it.label, it.box, it.off ? DISABLED : TEXT, DT_CENTER);
        break;
      }
    }
  }
  // --- ปุ่มด้านล่าง ---
  FillRound(dc, st.rcOk, S(6), C(st.hotBtn == 0 ? ACCENT_HOT : ACCENT));
  Text(dc, st.okText.empty() ? std::wstring(T(L"ตกลง")) : st.okText, st.rcOk, ON_ACCENT, DT_CENTER, g_fontBold);
  FillRound(dc, st.rcCancel, S(6), C(st.hotBtn == 1 ? HOVER : PrefBg()), &bd);
  Text(dc, T(L"ยกเลิก"), st.rcCancel, TEXT, DT_CENTER, g_fontBold);
}
/** รายการที่อยู่ใต้เมาส์: คืนดัชนีของค่าที่กดได้ (-1 = ไม่มี) และบอกหมวดหรือปุ่มที่ชี้อยู่ */
static int PrefHit(PrefState& st, POINT p, int* cat, int* btn) {
  *cat = -1; *btn = PtInRect(&st.rcOk, p) ? 0 : PtInRect(&st.rcCancel, p) ? 1 : -1;
  for (int i = 0; i < (int)st.cats.size() && !st.single; i++) { RECT r = PrefCatRect(st, i); if (PtInRect(&r, p)) *cat = i; }
  int idx = -1;
  for (auto& it : *st.items) {
    idx++;
    if (it.cat != st.cat) continue;
    if (it.kind == PK_CHECK && PtInRect(&it.rc, p)) return idx;
    if ((it.kind == PK_COMBO || it.kind == PK_BUTTON) && PtInRect(&it.box, p)) return idx;
  }
  return -1;
}
// ---------- รายการเลือกแบบพิมพ์ค้นหาได้ (ใช้กับรายการยาว เช่น ฟอนต์): ช่องพิมพ์ด้านบน รายการที่ตรงกับคำค้นด้านล่าง ----------
struct PickState {
  const std::vector<std::wstring>* items = nullptr; std::vector<int> shown;
  HWND wnd = nullptr, edit = nullptr; HBRUSH brush = nullptr;
  int current = -1, sel = 0, top = 0, rows = 10, result = -1; bool done = false;
};
static int PickRowH() { return S(30); }
static int PickListTop() { return S(48); }
static void PickFilter(PickState& st) {
  wchar_t q[128] = L""; GetWindowTextW(st.edit, q, 128);
  std::wstring ql = q; if (!ql.empty()) CharLowerBuffW(&ql[0], (DWORD)ql.size());
  st.shown.clear();
  for (int i = 0; i < (int)st.items->size(); i++) {
    std::wstring s = (*st.items)[i]; if (!s.empty()) CharLowerBuffW(&s[0], (DWORD)s.size());
    if (ql.empty() || s.find(ql) != std::wstring::npos) st.shown.push_back(i);
  }
  st.sel = 0; st.top = 0;
  if (ql.empty()) for (int k = 0; k < (int)st.shown.size(); k++) if (st.shown[k] == st.current) { st.sel = k; st.top = max(0, k - st.rows / 2); }
  st.top = max(0, min(st.top, (int)st.shown.size() - st.rows));
  InvalidateRect(st.wnd, nullptr, FALSE);
}
static void PickMove(PickState& st, int delta) {
  if (st.shown.empty()) return;
  st.sel = min((int)st.shown.size() - 1, max(0, st.sel + delta));
  if (st.sel < st.top) st.top = st.sel;
  if (st.sel >= st.top + st.rows) st.top = st.sel - st.rows + 1;
  InvalidateRect(st.wnd, nullptr, FALSE);
}
static LRESULT CALLBACK PickProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  PickState* st = (PickState*)GetWindowLongPtrW(h, GWLP_USERDATA);
  if (!st) return DefWindowProcW(h, m, w, l);
  switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps; HDC pdc = BeginPaint(h, &ps);
      RECT cr; GetClientRect(h, &cr);
      HDC dc = CreateCompatibleDC(pdc); HBITMAP bmp = CreateCompatibleBitmap(pdc, cr.right, cr.bottom); HGDIOBJ old = SelectObject(dc, bmp);
      FillRc(dc, cr, PrefBg());
      HBRUSH lb = CreateSolidBrush(LINE); FrameRect(dc, &cr, lb); DeleteObject(lb);
      Color bd = C(ACCENT);
      RECT box{S(8), S(8), cr.right - S(8), S(40)};
      FillRound(dc, box, S(6), C(PrefField()), &bd);
      DrawIcon(dc, "search", box.left + S(8), box.top + S(8), S(16), C(MUTED), 1.8f);
      int rh = PickRowH(), top = PickListTop();
      if (st->shown.empty()) { RECT e{S(16), top, cr.right - S(16), top + rh}; Text(dc, T(L"ไม่พบรายการที่ตรงกับคำค้น"), e, MUTED); }
      for (int k = st->top; k < (int)st->shown.size() && k < st->top + st->rows; k++) {
        RECT r{S(6), top + (k - st->top) * rh, cr.right - S(12), top + (k - st->top + 1) * rh};
        if (k == st->sel) FillRound(dc, r, S(5), C(g_dark ? RGB(62, 65, 74) : RGB(236, 238, 246)));
        int idx = st->shown[k];
        if (idx == st->current) DrawIcon(dc, "check", r.left + S(8), r.top + (rh - S(16)) / 2, S(16), C(ACCENT), 2.2f);
        RECT tr{r.left + S(32), r.top, r.right - S(6), r.bottom};
        Text(dc, (*st->items)[idx], tr, TEXT);
      }
      if ((int)st->shown.size() > st->rows) {  // แถบบอกตำแหน่งในรายการ
        int trackH = st->rows * rh, th = max(S(24), trackH * st->rows / (int)st->shown.size());
        int ty = top + (trackH - th) * st->top / max(1, (int)st->shown.size() - st->rows);
        RECT thumb{cr.right - S(8), ty, cr.right - S(4), ty + th};
        FillRound(dc, thumb, S(2), C(g_dark ? RGB(96, 100, 110) : RGB(190, 195, 205)));
      }
      BitBlt(pdc, 0, 0, cr.right, cr.bottom, dc, 0, 0, SRCCOPY);
      SelectObject(dc, old); DeleteObject(bmp); DeleteDC(dc);
      EndPaint(h, &ps);
      return 0;
    }
    case WM_MOUSEMOVE: {
      int k = st->top + (GET_Y_LPARAM(l) - PickListTop()) / PickRowH();
      if (GET_Y_LPARAM(l) >= PickListTop() && k >= 0 && k < (int)st->shown.size() && k < st->top + st->rows && k != st->sel) { st->sel = k; InvalidateRect(h, nullptr, FALSE); }
      return 0;
    }
    case WM_LBUTTONDOWN: {
      int k = st->top + (GET_Y_LPARAM(l) - PickListTop()) / PickRowH();
      if (GET_Y_LPARAM(l) >= PickListTop() && k >= 0 && k < (int)st->shown.size() && k < st->top + st->rows) { st->result = st->shown[k]; st->done = true; }
      return 0;
    }
    case WM_COMMAND: if ((HWND)l == st->edit && HIWORD(w) == EN_CHANGE) PickFilter(*st); break;
    case WM_CTLCOLOREDIT: SetBkColor((HDC)w, PrefField()); SetTextColor((HDC)w, TEXT); return (LRESULT)st->brush;
    case WM_ACTIVATE: if (LOWORD(w) == WA_INACTIVE) st->done = true; break;   // คลิกที่อื่น: ปิดรายการ
    case WM_CLOSE: st->done = true; return 0;
  }
  return DefWindowProcW(h, m, w, l);
}
/** แสดงรายการใต้กรอบ anchor (พิกัดจอ); คืนดัชนีที่เลือก หรือ -1 ถ้ายกเลิก */
static int PickFromList(HWND owner, RECT anchor, const std::vector<std::wstring>& items, int current) {
  static bool reg = false;
  HINSTANCE inst = GetModuleHandleW(nullptr);
  if (!reg) { WNDCLASSW wc{}; wc.lpfnWndProc = PickProc; wc.hInstance = inst; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = L"WPdfPick"; wc.style = CS_DROPSHADOW; RegisterClassW(&wc); reg = true; }
  PickState st; st.items = &items; st.current = current;
  int w = max((int)(anchor.right - anchor.left), S(300)), hgt = PickListTop() + st.rows * PickRowH() + S(8);
  int x = anchor.right - w, y = anchor.bottom + S(2);
  MONITORINFO mi{}; mi.cbSize = sizeof mi;
  if (GetMonitorInfoW(MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST), &mi) && y + hgt > mi.rcWork.bottom) y = anchor.top - S(2) - hgt;   // ที่ด้านล่างไม่พอ: เปิดขึ้นด้านบน
  st.wnd = CreateWindowExW(WS_EX_TOOLWINDOW, L"WPdfPick", L"", WS_POPUP | WS_CLIPCHILDREN, x, y, w, hgt, owner, nullptr, inst, nullptr);
  st.brush = CreateSolidBrush(PrefField());
  st.edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, S(38), S(14), w - S(38) - S(18), S(20), st.wnd, nullptr, inst, nullptr);
  SendMessageW(st.edit, WM_SETFONT, (WPARAM)g_font, TRUE);
  SendMessageW(st.edit, 0x1501 /* EM_SETCUEBANNER */, TRUE, (LPARAM)T(L"พิมพ์เพื่อค้นหา"));
  if (!g_pickTest.empty()) SetWindowTextW(st.edit, g_pickTest == L"-" ? L"" : g_pickTest.c_str());
  SetWindowLongPtrW(st.wnd, GWLP_USERDATA, (LONG_PTR)&st);
  PickFilter(st);
  ShowWindow(st.wnd, SW_SHOW);
  SetFocus(st.edit);
  MSG msg;
  while (!st.done) {
    BOOL got = GetMessageW(&msg, nullptr, 0, 0);
    if (got <= 0) { if (got == 0) PostQuitMessage((int)msg.wParam); break; }
    if (msg.message == WM_KEYDOWN) {
      if (msg.wParam == VK_ESCAPE) break;
      if (msg.wParam == VK_RETURN) { if (st.sel >= 0 && st.sel < (int)st.shown.size()) st.result = st.shown[st.sel]; break; }
      if (msg.wParam == VK_DOWN) { PickMove(st, 1); continue; }
      if (msg.wParam == VK_UP) { PickMove(st, -1); continue; }
      if (msg.wParam == VK_NEXT) { PickMove(st, st.rows); continue; }
      if (msg.wParam == VK_PRIOR) { PickMove(st, -st.rows); continue; }
    }
    if (msg.message == WM_MOUSEWHEEL) {  // ล้อเมาส์: เลื่อนรายการ
      st.top = max(0, min(st.top - GET_WHEEL_DELTA_WPARAM(msg.wParam) / WHEEL_DELTA * 3, (int)st.shown.size() - st.rows));
      InvalidateRect(st.wnd, nullptr, FALSE);
      continue;
    }
    TranslateMessage(&msg); DispatchMessageW(&msg);
  }
  st.done = true;
  DestroyWindow(st.wnd);
  DeleteObject(st.brush);
  SetFocus(owner);
  return st.result;
}
static LRESULT CALLBACK PrefProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  PrefState* st = (PrefState*)GetWindowLongPtrW(h, GWLP_USERDATA);
  if (!st) return DefWindowProcW(h, m, w, l);
  switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps; HDC pdc = BeginPaint(h, &ps);
      RECT cr; GetClientRect(h, &cr);
      HDC dc = CreateCompatibleDC(pdc); HBITMAP bmp = CreateCompatibleBitmap(pdc, cr.right, cr.bottom); HGDIOBJ old = SelectObject(dc, bmp);
      PrefPaint(*st, dc);
      BitBlt(pdc, 0, 0, cr.right, cr.bottom, dc, 0, 0, SRCCOPY);
      SelectObject(dc, old); DeleteObject(bmp); DeleteDC(dc);
      EndPaint(h, &ps);
      return 0;
    }
    case WM_MOUSEMOVE: {
      POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
      int cat, btn, item = PrefHit(*st, p, &cat, &btn);
      if (cat != st->hotCat || btn != st->hotBtn || item != st->hotItem) { st->hotCat = cat; st->hotBtn = btn; st->hotItem = item; InvalidateRect(h, nullptr, FALSE); }
      if (!st->tracking) { TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0}; TrackMouseEvent(&t); st->tracking = true; }
      return 0;
    }
    case WM_MOUSELEAVE: st->tracking = false; st->hotCat = st->hotBtn = st->hotItem = -1; InvalidateRect(h, nullptr, FALSE); return 0;
    case WM_LBUTTONDOWN: {
      POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
      int cat, btn, item = PrefHit(*st, p, &cat, &btn);
      SetFocus(h);
      if (btn == 0) { st->ok = true; st->done = true; return 0; }
      if (btn == 1) { st->done = true; return 0; }
      if (cat >= 0 && cat != st->cat) { st->cat = cat; PrefLayout(*st); InvalidateRect(h, nullptr, FALSE); return 0; }
      if (item < 0) return 0;
      PrefItem& it = (*st->items)[item];
      if (it.kind == PK_CHECK && it.iv) *it.iv = !*it.iv;
      else if (it.kind == PK_BUTTON && !it.off) {  // ล้างรายการไฟล์ล่าสุดทันที
        g_recent.clear(); SaveRecent();
        it.label = T(L"ล้างรายการแล้ว"); it.off = true;
        Layout(); Redraw();
      } else if (it.kind == PK_COMBO && it.iv && it.items.size() > 20) {  // รายการยาว (ฟอนต์): รายการที่พิมพ์ค้นหาได้
        RECT a = it.box; MapWindowPoints(h, nullptr, (POINT*)&a, 2);
        int pick = PickFromList(h, a, it.items, *it.iv);
        if (pick >= 0) *it.iv = pick;
      } else if (it.kind == PK_COMBO && it.iv) {  // รายการตัวเลือก: ใช้เมนูที่โปรแกรมวาดเอง สีตามธีม
        HMENU menu = CreatePopupMenu();
        for (int k = 0; k < (int)it.items.size(); k++) MAdd(menu, k + 1, it.items[k].c_str(), k == *it.iv);
        MenuApplyTheme(menu);
        POINT sp{it.box.left, it.box.bottom + S(2)}; ClientToScreen(h, &sp);
        int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, sp.x, sp.y, 0, h, nullptr);
        DestroyMenu(menu); MenuFree();
        if (cmd > 0) *it.iv = cmd - 1;
      }
      InvalidateRect(h, nullptr, FALSE);
      return 0;
    }
    case WM_MEASUREITEM: if (((MEASUREITEMSTRUCT*)l)->CtlType == ODT_MENU) { MenuMeasure((MEASUREITEMSTRUCT*)l); return TRUE; } break;
    case WM_DRAWITEM: if (((DRAWITEMSTRUCT*)l)->CtlType == ODT_MENU) { MenuDraw((DRAWITEMSTRUCT*)l); return TRUE; } break;
    case WM_COMMAND: if (l && (HIWORD(w) == EN_SETFOCUS || HIWORD(w) == EN_KILLFOCUS)) InvalidateRect(h, nullptr, FALSE); break;
    case WM_CTLCOLOREDIT: SetBkColor((HDC)w, PrefField()); SetTextColor((HDC)w, TEXT); return (LRESULT)st->editBrush;
    case WM_CLOSE: st->done = true; return 0;
  }
  return DefWindowProcW(h, m, w, l);
}
/** เปิดหน้าต่างค่าที่โปรแกรมวาดเองตามธีม. single = หน้าเดียวไม่มีรายการหมวดหมู่ (ความสูงปรับตามเนื้อหา)
    ช่องติ๊กและรายการเลือกเขียนค่าผ่านตัวชี้ทันที ส่วนช่องพิมพ์เขียนกลับเมื่อกดตกลง. คืน true เมื่อกดตกลง */
static bool RunPrefWindow(const wchar_t* title, std::vector<PrefItem>& items, const std::vector<std::wstring>& cats, int& cat, bool single, const wchar_t* okText, int width) {
  static bool reg = false;
  HINSTANCE inst = GetModuleHandleW(nullptr);
  if (!reg) { WNDCLASSW wc{}; wc.lpfnWndProc = PrefProc; wc.hInstance = inst; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = L"WPdfPrefs"; RegisterClassW(&wc); reg = true; }
  PrefState st; st.items = &items; st.cats = cats; st.cat = cat; st.single = single;
  if (okText) st.okText = okText;
  const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
  RECT o; GetWindowRect(A.hwnd, &o);
  auto place = [&](HWND d, int clientH) {
    RECT r{0, 0, S(width), clientH}; AdjustWindowRect(&r, style, FALSE);
    int ww = r.right - r.left, wh = r.bottom - r.top;
    SetWindowPos(d, nullptr, o.left + (o.right - o.left - ww) / 2, max(0L, o.top + (o.bottom - o.top - wh) / 2), ww, wh, SWP_NOZORDER | SWP_NOACTIVATE);
  };
  HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, L"WPdfPrefs", title, style, 0, 0, 100, 100, A.hwnd, nullptr, inst, nullptr);
  st.wnd = dlg;
  st.editBrush = CreateSolidBrush(PrefField());
  for (auto& it : items) {
    if (it.kind != PK_TEXT) continue;
    it.edit = CreateWindowExW(0, L"EDIT", it.sv ? it.sv->c_str() : L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL | (it.pass ? ES_PASSWORD : 0), 0, 0, 10, 10, dlg, nullptr, inst, nullptr);
    SendMessageW(it.edit, WM_SETFONT, (WPARAM)g_font, TRUE);
  }
  SetWindowLongPtrW(dlg, GWLP_USERDATA, (LONG_PTR)&st);
  DarkTitle(dlg);
  place(dlg, S(540));
  PrefLayout(st);
  if (single) { place(dlg, st.contentBottom + S(60)); PrefLayout(st); }   // สูงพอดีกับเนื้อหา

  EnableWindow(A.hwnd, FALSE);
  ShowWindow(dlg, SW_SHOW);
  std::vector<HWND> edits;
  for (auto& it : items) if (it.edit) edits.push_back(it.edit);
  if (single && !edits.empty()) { SetFocus(edits[0]); SendMessageW(edits[0], EM_SETSEL, 0, -1); } else SetFocus(dlg);
  if (!g_pickTest.empty()) for (auto& it : items) if (it.cat == st.cat && it.kind == PK_COMBO && it.items.size() > 20) { PostMessageW(dlg, WM_LBUTTONDOWN, 0, MAKELPARAM(it.box.left + 20, it.box.top + 8)); break; }
  MSG msg;
  while (!st.done) {
    BOOL got = GetMessageW(&msg, nullptr, 0, 0);
    if (got <= 0) { if (got == 0) PostQuitMessage((int)msg.wParam); break; }
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) break;
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) { st.ok = true; break; }
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_TAB) {  // Tab: ไปช่องพิมพ์ถัดไปของหมวดที่แสดงอยู่ (Shift+Tab ย้อนกลับ)
      std::vector<HWND> vis;
      for (HWND e : edits) if (IsWindowVisible(e)) vis.push_back(e);
      if (!vis.empty()) {
        int cur = -1; for (int i = 0; i < (int)vis.size(); i++) if (vis[i] == GetFocus()) cur = i;
        int n = (int)vis.size(), next = cur < 0 ? 0 : (cur + (GetKeyState(VK_SHIFT) < 0 ? n - 1 : 1)) % n;
        SetFocus(vis[next]); SendMessageW(vis[next], EM_SETSEL, 0, -1);
      }
      continue;
    }
    if (!single && msg.message == WM_KEYDOWN && msg.hwnd == dlg && (msg.wParam == VK_DOWN || msg.wParam == VK_UP)) {  // ลูกศรขึ้นลง: เปลี่ยนหมวด
      st.cat = min((int)cats.size() - 1, max(0, st.cat + (msg.wParam == VK_DOWN ? 1 : -1)));
      PrefLayout(st); InvalidateRect(dlg, nullptr, FALSE);
      continue;
    }
    TranslateMessage(&msg); DispatchMessageW(&msg);
  }
  if (st.ok) for (auto& it : items) if (it.edit && it.sv) { int n = GetWindowTextLengthW(it.edit); it.sv->assign(n, L'\0'); if (n) GetWindowTextW(it.edit, &(*it.sv)[0], n + 1); }
  cat = st.cat;
  EnableWindow(A.hwnd, TRUE);
  SetForegroundWindow(A.hwnd);
  DestroyWindow(dlg);
  DeleteObject(st.editBrush);
  for (auto& it : items) it.edit = nullptr;
  return st.ok;
}
/** กล่องตั้งค่าแบบรายการช่อง (ครอบตัดหน้า หัวท้ายกระดาษ รหัสผ่าน ลดขนาดไฟล์ ลิงก์ ฯลฯ): หน้าตาเดียวกับหน้าตั้งค่า สีตามธีม
    คืน true เมื่อกดตกลง และเขียนค่ากลับลงตัวแปรของแต่ละช่อง (กดยกเลิก = ไม่เปลี่ยนค่าใด). โหมดทดสอบใช้ค่าเริ่มต้นโดยไม่แสดงกล่อง */
static bool FieldsDialog(const wchar_t* title, std::vector<DlgField>& f, const wchar_t* okText, int width) {
  if (g_quiet) return true;
  std::vector<int> iv(f.size(), 0); std::vector<std::wstring> sv(f.size());
  std::vector<PrefItem> items;
  if (f.empty() || f[0].kind != DF_HEAD) items.push_back(PrefItem{0, PK_GROUP, L""});
  for (size_t i = 0; i < f.size(); i++) {
    DlgField& d = f[i];
    PrefItem it{0, d.kind == DF_HEAD ? PK_GROUP : d.kind == DF_CHECK ? PK_CHECK : d.kind == DF_COMBO ? PK_COMBO : d.kind == DF_NOTE ? PK_NOTE : PK_TEXT, d.label};
    if (d.value) { iv[i] = *d.value; it.iv = &iv[i]; }
    if (d.text) { sv[i] = *d.text; it.sv = &sv[i]; }
    it.items = d.items; it.pass = d.kind == DF_PASS;
    items.push_back(it);
  }
  int cat = 0;
  if (!RunPrefWindow(title, items, {}, cat, true, okText, max(580, width + 90))) return false;
  for (size_t i = 0; i < f.size(); i++) { if (f[i].value) *f[i].value = iv[i]; if (f[i].text) *f[i].text = sv[i]; }
  return true;
}
/** สีระบายช่องฟอร์มตามค่าที่ตั้ง (ใช้ตอนเปิดเอกสารและตอนเปลี่ยนค่า) */static void ApplyFormLook(PdfDoc& d) {
  if (!d.form) return;
  static const COLORREF COL[3] = {RGB(191, 215, 255), RGB(255, 238, 160), RGB(190, 235, 200)};
  FPDF_SetFormFieldHighlightColor(d.form, FPDF_FORMFIELD_UNKNOWN, COL[min(2, max(0, g_formColor))]);
  FPDF_SetFormFieldHighlightAlpha(d.form, g_formHL ? 80 : 0);
}
static int g_prefsTestCat = -1;   // โหมดทดสอบ: --prefs N เปิดหน้าตั้งค่าที่หมวด N
static void ShowPreferences() {
  if (g_quiet) return;
  // --- ค่าปัจจุบัน คัดลอกมาแก้ในหน้าต่าง จะมีผลเมื่อกดตกลงเท่านั้น ---
  int lang = A.langSet, theme = A.themeSet, remWin = g_remWin, startPane = g_startPane, askLinks = g_askLinks, autoUpdate = g_autoUpdate;
  int layout = A.cols == 1 ? 0 : A.cover ? 2 : 1, cont = A.continuous, zoom = g_zoomOpen, lcd = g_lcdText;
  int tool = g_defTool, authorPc = g_authorPc, hl = g_formHL, formColor = g_formColor;
  int fsBg = g_fsBg, fsClick = g_fsClick, fsPageNo = g_fsPageNo, prScale = g_prScale, prAnnots = g_prAnnots, prGray = g_prGray, prLast = g_prLast;
  std::wstring author = g_author;
  static const int RECENT[4] = {5, 10, 15, 20}, SIZES[12] = {8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 36};
  int recentIdx = 1, sizeIdx = 5, fontIdx = 0;
  for (int i = 0; i < 4; i++) if (RECENT[i] == g_recentMax) recentIdx = i;
  for (int i = 0; i < 12; i++) if (SIZES[i] <= (int)(A.fontSize + 0.5)) sizeIdx = i;
  std::vector<std::wstring> fonts = InstalledFonts();
  std::sort(fonts.begin(), fonts.end(), [](const std::wstring& a, const std::wstring& b) { return lstrcmpiW(a.c_str(), b.c_str()) < 0; });
  fonts.erase(std::unique(fonts.begin(), fonts.end()), fonts.end());
  bool haveFont = false;
  for (int i = 0; i < (int)fonts.size(); i++) if (lstrcmpiW(fonts[i].c_str(), A.textFont.lfFaceName) == 0) { fontIdx = i; haveFont = true; }
  if (!haveFont) { fonts.insert(fonts.begin(), A.textFont.lfFaceName); fontIdx = 0; }
  wchar_t user[128] = L""; DWORD ul = 128; GetUserNameW(user, &ul);

  enum { CAT_GENERAL, CAT_DISPLAY, CAT_EDIT, CAT_COMMENT, CAT_FORMS, CAT_FULL, CAT_PRINT, CAT_PRIVACY, CAT_COUNT };
  const wchar_t* cats[CAT_COUNT] = {T(L"ทั่วไป"), T(L"การแสดงหน้า"), T(L"การแก้ไข"), T(L"comment และตราประทับ"), T(L"ฟอร์ม"), T(L"โหมดเต็มจอ"), T(L"การพิมพ์"), T(L"ความเป็นส่วนตัว")};
  std::vector<PrefItem> items = {
    {CAT_GENERAL, PK_GROUP, T(L"ภาษาและธีม")},
    {CAT_GENERAL, PK_COMBO, T(L"ภาษา"), &lang, nullptr, {L"English", T(L"ตามภาษาของระบบ"), L"ไทย"}},
    {CAT_GENERAL, PK_COMBO, T(L"ธีม"), &theme, nullptr, {T(L"ตามธีมของระบบ"), T(L"สว่าง"), T(L"มืด")}},
    {CAT_GENERAL, PK_GROUP, T(L"เมื่อเปิดโปรแกรม")},
    {CAT_GENERAL, PK_CHECK, T(L"จำขนาดและตำแหน่งของหน้าต่างจากครั้งก่อน"), &remWin},
    {CAT_GENERAL, PK_CHECK, T(L"แสดงแผงเครื่องมือด้านซ้าย"), &startPane},
    {CAT_GENERAL, PK_GROUP, T(L"ไฟล์ที่เปิดล่าสุด")},
    {CAT_GENERAL, PK_COMBO, T(L"จำนวนไฟล์ที่จำไว้"), &recentIdx, nullptr, {L"5", L"10", L"15", L"20"}},

    {CAT_DISPLAY, PK_GROUP, T(L"การจัดหน้าและการซูมเริ่มต้น")},
    {CAT_DISPLAY, PK_COMBO, T(L"การจัดหน้า"), &layout, nullptr, {T(L"หน้าเดียว"), T(L"สองหน้า"), T(L"แบบหนังสือ (หน้าปกเดี่ยว)")}},
    {CAT_DISPLAY, PK_CHECK, T(L"เลื่อนหน้าต่อเนื่อง"), &cont},
    {CAT_DISPLAY, PK_COMBO, T(L"ระดับซูมเมื่อเปิดเอกสาร"), &zoom, nullptr, {T(L"ระดับซูมที่ใช้ล่าสุด"), T(L"พอดีความกว้าง"), T(L"พอดีทั้งหน้า"), T(L"ขนาดจริง 100%")}},
    {CAT_DISPLAY, PK_GROUP, T(L"การวาดหน้า")},
    {CAT_DISPLAY, PK_CHECK, T(L"ทำตัวอักษรให้คมสำหรับจอ LCD"), &lcd},
    {CAT_DISPLAY, PK_NOTE, T(L"ปิดตัวเลือกนี้ถ้าเห็นขอบตัวอักษรเป็นสีบนจอบางรุ่น")},

    {CAT_EDIT, PK_GROUP, T(L"เครื่องมือ")},
    {CAT_EDIT, PK_COMBO, T(L"เครื่องมือเริ่มต้นเมื่อเปิดเอกสาร"), &tool, nullptr, {T(L"เลือกข้อความ"), T(L"มือ (ลากเพื่อเลื่อนหน้า)")}},
    {CAT_EDIT, PK_GROUP, T(L"ข้อความที่เพิ่มใหม่")},
    {CAT_EDIT, PK_COMBO, T(L"ฟอนต์"), &fontIdx, nullptr, fonts},
    {CAT_EDIT, PK_COMBO, T(L"ขนาดตัวอักษร (pt)"), &sizeIdx, nullptr, {L"8", L"9", L"10", L"11", L"12", L"14", L"16", L"18", L"20", L"24", L"28", L"36"}},
    {CAT_EDIT, PK_NOTE, T(L"การแก้ข้อความเดิมของเอกสารจะใช้ฟอนต์และขนาดของข้อความนั้นเอง")},

    {CAT_COMMENT, PK_GROUP, T(L"ผู้เขียน")},
    {CAT_COMMENT, PK_TEXT, T(L"ชื่อผู้เขียน"), nullptr, &author},
    {CAT_COMMENT, PK_NOTE, std::wstring(T(L"เว้นว่างเพื่อใช้ชื่อผู้ใช้ Windows: ")) + user},
    {CAT_COMMENT, PK_CHECK, T(L"ต่อท้ายชื่อเครื่องคอมพิวเตอร์ใน comment"), &authorPc},
    {CAT_COMMENT, PK_NOTE, T(L"ชื่อนี้ใช้กับโน้ตแปะ และตราประทับแบบมีชื่อและวันที่")},

    {CAT_FORMS, PK_GROUP, T(L"ช่องที่กรอกได้")},
    {CAT_FORMS, PK_CHECK, T(L"ระบายสีช่องฟอร์มที่กรอกได้"), &hl},
    {CAT_FORMS, PK_COMBO, T(L"สีที่ใช้ระบาย"), &formColor, nullptr, {T(L"ฟ้า"), T(L"เหลือง"), T(L"เขียว")}},

    {CAT_FULL, PK_GROUP, T(L"ลักษณะ")},
    {CAT_FULL, PK_COMBO, T(L"สีพื้นหลัง"), &fsBg, nullptr, {T(L"ดำ"), T(L"เทาเข้ม"), T(L"ขาว")}},
    {CAT_FULL, PK_CHECK, T(L"แสดงเลขหน้าที่มุมจอ"), &fsPageNo},
    {CAT_FULL, PK_GROUP, T(L"การเปลี่ยนหน้า")},
    {CAT_FULL, PK_CHECK, T(L"คลิกเมาส์เพื่อไปหน้าถัดไป"), &fsClick},
    {CAT_FULL, PK_NOTE, T(L"ปุ่มลูกศร Page Up และ Page Down ใช้เปลี่ยนหน้าได้เสมอ กด Esc เพื่อออก")},

    {CAT_PRINT, PK_GROUP, T(L"ค่าเริ่มต้นของหน้าต่างพิมพ์")},
    {CAT_PRINT, PK_COMBO, T(L"ขนาดหน้า"), &prScale, nullptr, {T(L"พอดีกับกระดาษ"), T(L"ขนาดจริง"), T(L"ย่อเฉพาะหน้าที่ใหญ่เกินกระดาษ")}},
    {CAT_PRINT, PK_CHECK, T(L"พิมพ์ comment ไปด้วย"), &prAnnots},
    {CAT_PRINT, PK_CHECK, T(L"พิมพ์ขาวดำ (ระดับสีเทา)"), &prGray},
    {CAT_PRINT, PK_GROUP, T(L"เครื่องพิมพ์")},
    {CAT_PRINT, PK_CHECK, T(L"เลือกเครื่องพิมพ์ที่ใช้ครั้งล่าสุดให้ก่อน"), &prLast},
    {CAT_PRINT, PK_NOTE, T(L"ถ้าไม่เลือก จะใช้เครื่องพิมพ์เริ่มต้นของ Windows")},

    {CAT_PRIVACY, PK_GROUP, T(L"ลิงก์")},
    {CAT_PRIVACY, PK_CHECK, T(L"ถามก่อนเปิดลิงก์เว็บในเอกสาร"), &askLinks},
    {CAT_PRIVACY, PK_GROUP, T(L"การอัปเดต")},
    {CAT_PRIVACY, PK_CHECK, T(L"ตรวจหารุ่นใหม่อัตโนมัติเมื่อเปิดโปรแกรม"), &autoUpdate},
    {CAT_PRIVACY, PK_NOTE, T(L"ตรวจวันละครั้งกับ github.com โดยไม่ส่งข้อมูลของคุณหรือของเอกสาร")},
    {CAT_PRIVACY, PK_GROUP, T(L"ประวัติการใช้งาน")},
    {CAT_PRIVACY, PK_BUTTON, T(L"ล้างรายการไฟล์ที่เปิดล่าสุด")},
    {CAT_PRIVACY, PK_NOTE, T(L"โปรแกรมไม่ส่งข้อมูลใดออกนอกเครื่อง ค่าทั้งหมดเก็บในบัญชีผู้ใช้ Windows ของคุณ")}};
  for (auto& it : items) if (it.kind == PK_BUTTON) it.off = g_recent.empty();

  std::vector<std::wstring> catNames;
  for (int i = 0; i < CAT_COUNT; i++) catNames.push_back(cats[i]);
  static int lastCat = 0;
  int cat = g_prefsTestCat >= 0 && g_prefsTestCat < CAT_COUNT ? g_prefsTestCat : lastCat;
  bool ok = RunPrefWindow(T(L"การตั้งค่า"), items, catNames, cat, false, nullptr, 820);
  lastCat = cat;
  if (!ok) return;
  // --- นำค่าไปใช้และบันทึก ---
  g_remWin = remWin; g_startPane = startPane; g_askLinks = askLinks; g_autoUpdate = autoUpdate; g_zoomOpen = zoom; g_lcdText = lcd; g_defTool = tool;
  g_author = author; g_authorPc = authorPc; g_formHL = hl; g_formColor = formColor;
  g_fsBg = fsBg; g_fsClick = fsClick; g_fsPageNo = fsPageNo; g_prScale = prScale; g_prAnnots = prAnnots; g_prGray = prGray; g_prLast = prLast;
  g_recentMax = RECENT[min(3, recentIdx)];
  if ((int)g_recent.size() > g_recentMax) { g_recent.resize(g_recentMax); SaveRecent(); }
  if (fontIdx >= 0 && fontIdx < (int)fonts.size()) lstrcpynW(A.textFont.lfFaceName, fonts[fontIdx].c_str(), LF_FACESIZE);
  A.fontSize = SIZES[min(11, sizeIdx)];
  struct { const wchar_t* name; int v; } nums[] = {
    {L"WinRemember", remWin}, {L"StartPane", startPane}, {L"AskLinks", askLinks}, {L"AutoUpdate", autoUpdate}, {L"ZoomOpen", zoom}, {L"LcdText", lcd}, {L"DefTool", tool},
    {L"AuthorPc", authorPc}, {L"FormHL", hl}, {L"FormColor", formColor}, {L"FsBg", fsBg}, {L"FsClick", fsClick}, {L"FsPageNo", fsPageNo},
    {L"PrScale", prScale}, {L"PrAnnots", prAnnots}, {L"PrGray", prGray}, {L"PrLast", prLast}, {L"RecentMax", g_recentMax}, {L"TextSize", (int)A.fontSize}};
  for (auto& s : nums) PutSetting(s.name, s.v);
  PutSettingStr(L"Author", author); PutSettingStr(L"TextFont", A.textFont.lfFaceName);
  for (App* t : g_tabs) ApplyFormLook(t->pdf);
  ClearCache();
  if (cont != (int)A.continuous) { A.continuous = cont != 0; PutSetting(L"Continuous", A.continuous); }
  SetViewMode(layout == 0 ? 1 : 2, layout == 2);
  if (lang != A.langSet) { A.langSet = lang; PutSetting(L"Lang", lang); ApplyLang(); }
  if (theme != A.themeSet) { A.themeSet = theme; PutSetting(L"Theme", theme); ApplyTheme(); }
  Layout(); Redraw();
  Toast(T(L"บันทึกการตั้งค่าแล้ว"));
}

// ---------- menus ----------
// ---------- เมนูที่โปรแกรมวาดเอง (สีตามธีม ฟอนต์เดียวกับโปรแกรม มีไอคอน) ----------
struct MItem { std::wstring text, key; std::string icon; bool check = false, sub = false, sep = false; };
static std::vector<MItem*> g_mitems;   // ข้อมูลของรายการในเมนูที่กำลังแสดง (คืนหน่วยความจำเมื่อเมนูปิด)
static const char* CmdIcon(int id) {
  switch (id) {
    case C_OPEN: return "open"; case C_SAVE: case C_SAVEAS: return "save"; case C_PRINT: return "print"; case C_NEWWIN: return "create";
    case C_CLOSETAB: case C_EXIT: return "close"; case C_UNDO: return "undo"; case C_FIND: return "search";
    case C_T_TEXT: case C_PDF2TXT: return "text"; case C_T_INK: return "pen"; case C_T_HIGHLIGHT: return "highlight";
    case C_T_IMAGE: case C_IMG2PDF: case C_PDF2JPG: return "image"; case C_T_SIGN: return "sign";
    case C_OFFICE2PDF: case C_PDF2WORD: return "word"; case C_MERGE: return "merge"; case C_SPLIT: return "split";
    case C_EXTRACT: return "pages"; case C_INSERT: return "create"; case C_ROTATE: case C_ROTATE_ALL: return "rotate"; case C_ROTATE_L: return "rotl"; case C_SELECTALL: return "grid";
    case C_MOVEUP: return "up"; case C_MOVEDOWN: return "down"; case C_DELETE: return "trash";
    case C_ZOOMIN: return "add"; case C_ZOOMOUT: return "sub"; case C_PAGENUM: return "number"; case C_WATERMARK: return "water"; case C_CROP: return "crop"; case C_HEADFOOT: return "headfoot"; case C_PREFS: return "gear"; case C_PROTECT: return "lock"; case C_COMPRESS: return "compress"; case C_COMPARE: return "compare";
    case C_T_REDACT: case C_REDACT_APPLY: case C_REDACT_CLEAR: return "redact"; case C_T_LINK: case C_LINK_DEL: return "link"; case C_BM_ADD: case C_BM_RENAME: case C_BM_DELETE: return "bookmark";
    case C_UNLOCK: return "lock"; case C_FULLSCREEN: return "fitp"; case C_PROPS: return "number"; case C_CTX_NOTE: return "note"; case C_CTX_TEXT: return "text"; case C_HL_SEL: return "highlight"; case C_DEL_SEL: return "trash"; case C_T_EDIT: return "editobj"; case C_ORGANIZE: return "grid"; case C_FITW: return "fitw"; case C_FITP: return "fitp"; case C_COPY: return "pages"; case C_PREV: return "up"; case C_NEXT: return "down"; case C_DEFAULT_APP: return "pages"; case C_PRINTER: return "print"; case C_OFFICE_ADDIN: return "word";
    case C_CTXMENU: return "plug"; case C_ABOUT: return "seal";
  }
  return "";
}
static void MAdd(HMENU m, int id, const wchar_t* s, bool checked = false) {
  MItem* it = new MItem; g_mitems.push_back(it);
  if (!id) { it->sep = true; AppendMenuW(m, MF_OWNERDRAW | MF_GRAYED, 0, (LPCWSTR)it); return; }
  std::wstring t = s ? s : L"";
  size_t tab = t.find(L'\t');
  if (tab != std::wstring::npos) { it->key = t.substr(tab + 1); t.resize(tab); }
  it->text = t; it->check = checked; it->icon = CmdIcon(id);
  AppendMenuW(m, MF_OWNERDRAW, id, (LPCWSTR)it);
}
static void MSub(HMENU m, HMENU sub, const wchar_t* s, const char* icon = "") {
  MItem* it = new MItem; g_mitems.push_back(it);
  it->text = s; it->sub = true; it->icon = icon;
  AppendMenuW(m, MF_OWNERDRAW | MF_POPUP, (UINT_PTR)sub, (LPCWSTR)it);
}
static COLORREF MenuBg() { return g_dark ? RGB(43, 45, 49) : RGB(255, 255, 255); }
static void MenuMeasure(MEASUREITEMSTRUCT* mi) {
  MItem* it = (MItem*)mi->itemData;
  if (!it) return;
  if (it->sep) { mi->itemHeight = S(9); mi->itemWidth = S(40); return; }
  HDC dc = GetDC(A.hwnd);
  mi->itemHeight = S(32);
  mi->itemWidth = S(44) + TextW(dc, it->text) + (it->key.empty() ? 0 : S(34) + TextW(dc, it->key, g_fontSmall)) + S(30);
  ReleaseDC(A.hwnd, dc);
}
static void MenuDraw(DRAWITEMSTRUCT* di) {
  MItem* it = (MItem*)di->itemData;
  if (!it) return;
  HDC dc = di->hDC; RECT r = di->rcItem;
  FillRc(dc, r, MenuBg());
  if (it->sep) { RECT ln{r.left + S(10), (r.top + r.bottom) / 2, r.right - S(10), (r.top + r.bottom) / 2 + 1}; FillRc(dc, ln, LINE); return; }
  bool sel = (di->itemState & ODS_SELECTED) != 0, gray = (di->itemState & (ODS_GRAYED | ODS_DISABLED)) != 0;
  if (sel && !gray) { RECT hr{r.left + S(4), r.top + S(1), r.right - S(4), r.bottom - S(1)}; FillRound(dc, hr, S(5), C(g_dark ? RGB(62, 65, 74) : RGB(236, 238, 246))); }
  int isz = S(17), ix = r.left + S(13), iy = r.top + (r.bottom - r.top - isz) / 2;
  if (it->check) DrawIcon(dc, "check", ix, iy, isz, C(ACCENT), 2.2f);                       // รายการที่เลือกอยู่: เครื่องหมายถูกแทนไอคอน
  else if (!it->icon.empty()) DrawIcon(dc, it->icon, ix, iy, isz, C(gray ? DISABLED : sel ? ACCENT : ICON), 1.7f);
  RECT tr{r.left + S(42), r.top, r.right - S(26), r.bottom};
  Text(dc, it->text, tr, gray ? DISABLED : TEXT);
  if (!it->key.empty()) { RECT kr{r.left, r.top, r.right - S(16), r.bottom}; Text(dc, it->key, kr, MUTED, DT_RIGHT, g_fontSmall); }
  if (it->sub) {
    DrawIcon(dc, "chev", r.right - S(22), r.top + (r.bottom - r.top - S(14)) / 2, S(14), C(MUTED), 2.0f);
    ExcludeClipRect(dc, r.left, r.top, r.right, r.bottom);   // ไม่ให้ Windows วาดลูกศรเมนูย่อยสีดำทับ
  }
}
static void MenuApplyTheme(HMENU m) {
  static HBRUSH br = nullptr; static COLORREF brColor = 0xFFFFFFFF;
  if (!br || brColor != MenuBg()) { if (br) DeleteObject(br); brColor = MenuBg(); br = CreateSolidBrush(brColor); }
  MENUINFO info{}; info.cbSize = sizeof info; info.fMask = MIM_BACKGROUND | MIM_APPLYTOSUBMENUS; info.hbrBack = br;
  SetMenuInfo(m, &info);
}
static void MenuFree() { for (MItem* p : g_mitems) delete p; g_mitems.clear(); }

// ---------- หน้าต่าง About (หน้าตาชุดเดียวกับตัวติดตั้ง) ----------
static const wchar_t* APP_VERSION = L"1.6.2";
/** ชื่อและรุ่นของ Windows ที่กำลังรันอยู่ เช่น "Windows 11 Pro 24H2 (build 26100), 64-bit" */
static std::wstring WindowsName() {
  auto reg = [](const wchar_t* name) {
    HKEY k; wchar_t buf[256] = L""; DWORD sz = sizeof buf - sizeof(wchar_t);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", 0, KEY_READ | KEY_WOW64_64KEY, &k) != ERROR_SUCCESS) return std::wstring();
    if (RegQueryValueExW(k, name, nullptr, nullptr, (BYTE*)buf, &sz) != ERROR_SUCCESS) buf[0] = 0;
    RegCloseKey(k);
    return std::wstring(buf);
  };
  typedef LONG(WINAPI* Fn)(OSVERSIONINFOW*);
  Fn f = (Fn)(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
  OSVERSIONINFOW v{}; v.dwOSVersionInfoSize = sizeof v;
  if (f) f(&v);
  std::wstring name = reg(L"ProductName"), ver = reg(L"DisplayVersion");
  if (name.empty()) name = L"Windows " + std::to_wstring(v.dwMajorVersion) + L"." + std::to_wstring(v.dwMinorVersion);
  size_t p = name.find(L"Windows 10");
  if (v.dwBuildNumber >= 22000 && p != std::wstring::npos) name.replace(p, 10, L"Windows 11");   // Windows 11 ยังรายงานชื่อผลิตภัณฑ์เป็น Windows 10
  if (ver.empty()) ver = reg(L"CSDVersion");                                                       // Windows 7: Service Pack
  SYSTEM_INFO si{}; GetNativeSystemInfo(&si);
  bool os64 = si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64 || si.wProcessorArchitecture == 12 /* ARM64 */;
  return name + (ver.empty() ? L"" : L" " + ver) + (v.dwBuildNumber ? L" (build " + std::to_wstring(v.dwBuildNumber) + L")" : L"") + (os64 ? L", 64-bit" : L", 32-bit");
}
struct AboutState { bool done = false; RECT ok{}; bool hot = false; };
static LRESULT CALLBACK AboutProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  AboutState* st = (AboutState*)GetWindowLongPtrW(h, GWLP_USERDATA);
  if (!st) return DefWindowProcW(h, m, w, l);
  switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps; HDC pdc = BeginPaint(h, &ps);
      RECT cr; GetClientRect(h, &cr);
      HDC dc = CreateCompatibleDC(pdc); HBITMAP bmp = CreateCompatibleBitmap(pdc, cr.right, cr.bottom); HGDIOBJ old = SelectObject(dc, bmp);
      FillRc(dc, cr, g_dark ? RGB(43, 45, 49) : RGB(255, 255, 255));
      RECT banner{0, 0, S(200), cr.bottom};
      { Graphics g(dc); LinearGradientBrush br(Point(0, 0), Point(0, max(1L, cr.bottom)), Color(255, 33, 37, 48), Color(255, 52, 46, 86)); g.FillRectangle(&br, 0, 0, (INT)banner.right, (INT)cr.bottom); }
      DrawLogo(dc, RECT{S(28), S(34), S(28) + S(64), S(34) + S(64)});
      Text(dc, L"W-PDFViewer", RECT{S(28), S(110), S(196), S(136)}, RGB(255, 255, 255), DT_LEFT, g_fontTitle);
      Text(dc, std::wstring(T(L"รุ่น ")) + APP_VERSION, RECT{S(28), S(136), S(196), S(158)}, RGB(170, 176, 196));
      Text(dc, T(L"เกี่ยวกับ W-PDFViewer"), RECT{S(224), S(26), cr.right - S(20), S(58)}, TEXT, DT_LEFT, g_fontTitle);
      static const std::wstring os = WindowsName();   // Windows ที่กำลังรันอยู่ในเครื่องนี้
      struct { const wchar_t* head; const wchar_t* body; } rows[3] = {
        {T(L"ทำอะไรได้"), T(L"อ่าน แก้ไข เซ็น ใส่ comment รวม แยก และแปลงไฟล์ PDF")},
        {T(L"ฟอนต์"), T(L"Prompt และ Sarabun (สัญญาอนุญาต SIL Open Font)")},
        {T(L"กำลังรันบน"), os.c_str()}};
      int y = S(72);
      for (auto& r : rows) {
        Text(dc, r.head, RECT{S(224), y, cr.right - S(20), y + S(20)}, ACCENT, DT_LEFT, g_fontBold);
        Text(dc, r.body, RECT{S(224), y + S(19), cr.right - S(20), y + S(41)}, TEXT);
        y += S(50);
      }
      FillRound(dc, st->ok, S(6), C(st->hot ? ACCENT_HOT : ACCENT));
      Text(dc, T(L"ตกลง"), st->ok, ON_ACCENT, DT_CENTER, g_fontBold);
      BitBlt(pdc, 0, 0, cr.right, cr.bottom, dc, 0, 0, SRCCOPY);
      SelectObject(dc, old); DeleteObject(bmp); DeleteDC(dc);
      EndPaint(h, &ps);
      return 0;
    }
    case WM_MOUSEMOVE: { POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)}; bool hot = PtInRect(&st->ok, p) != 0; if (hot != st->hot) { st->hot = hot; InvalidateRect(h, &st->ok, FALSE); } return 0; }
    case WM_LBUTTONUP: { POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)}; if (PtInRect(&st->ok, p)) st->done = true; return 0; }
    case WM_KEYDOWN: if (w == VK_RETURN || w == VK_ESCAPE || w == VK_SPACE) st->done = true; return 0;
    case WM_CLOSE: st->done = true; return 0;
  }
  return DefWindowProcW(h, m, w, l);
}
static void ShowAbout() {
  if (g_quiet) return;
  static bool reg = false;
  HINSTANCE inst = GetModuleHandleW(nullptr);
  if (!reg) { WNDCLASSW wc{}; wc.lpfnWndProc = AboutProc; wc.hInstance = inst; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = L"WPdfAbout"; RegisterClassW(&wc); reg = true; }
  AboutState st;
  RECT o; GetWindowRect(A.hwnd, &o);
  RECT r{0, 0, S(620), S(300)}; AdjustWindowRect(&r, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE);
  int ww = r.right - r.left, wh = r.bottom - r.top;
  HWND d = CreateWindowExW(WS_EX_DLGMODALFRAME, L"WPdfAbout", APP, WS_POPUP | WS_CAPTION | WS_SYSMENU, o.left + (o.right - o.left - ww) / 2, o.top + (o.bottom - o.top - wh) / 2, ww, wh, A.hwnd, nullptr, inst, nullptr);
  st.ok = RECT{S(620) - S(20) - S(96), S(300) - S(20) - S(32), S(620) - S(20), S(300) - S(20)};
  DarkTitle(d);
  SetWindowLongPtrW(d, GWLP_USERDATA, (LONG_PTR)&st);
  EnableWindow(A.hwnd, FALSE);
  ShowWindow(d, SW_SHOW); SetFocus(d);
  MSG msg;
  while (!st.done) {
    BOOL got = GetMessageW(&msg, nullptr, 0, 0);
    if (got <= 0) { if (got == 0) PostQuitMessage((int)msg.wParam); break; }
    TranslateMessage(&msg); DispatchMessageW(&msg);
  }
  EnableWindow(A.hwnd, TRUE);
  SetForegroundWindow(A.hwnd);
  DestroyWindow(d);
}
// ---------- ตรวจหารุ่นใหม่จาก release บน GitHub ----------
// หน้า releases/latest ของ GitHub ตอบกลับเป็น redirect ไปที่ releases/tag/v<รุ่น> จึงอ่านเลขรุ่นจากส่วนหัว Location ได้
// โดยไม่ต้องใช้ API (ไม่มีโควตา) และไม่ต้องแยก JSON. ตัวติดตั้งของรุ่นล่าสุดอยู่ที่ releases/latest/download/<ชื่อไฟล์>
static const wchar_t* UPDATE_HOST = L"github.com";
static const wchar_t* UPDATE_PATH = L"/Wirabyte/WinApp-PDFViewer/releases/latest";
enum { WM_UPDATE_FOUND = WM_APP + 41, WM_UPDATE_FILE };
static bool g_updBusy = false;    // กำลังตรวจหรือดาวน์โหลดอยู่
static std::wstring g_updPath = UPDATE_PATH;   // โหมดทดสอบ: --updatecheck เปลี่ยนเป็น repo อื่นได้

/** GET https://host/path. ถ้าให้ location: ไม่ตาม redirect และคืนค่าส่วนหัว Location. ไม่งั้นตาม redirect แล้วเขียนเนื้อหาลง file */
static bool HttpGet(const wchar_t* host, const std::wstring& path, const std::wstring& file, std::wstring* location) {
  bool ok = false;
  HINTERNET s = WinHttpOpen(L"W-PDFViewer", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!s) return false;
  DWORD tls = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;   // Windows 7 ไม่เปิด TLS 1.2 ให้เอง และ GitHub ไม่รับรุ่นที่ต่ำกว่านี้
  WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls, sizeof tls);
  WinHttpSetTimeouts(s, 8000, 8000, 15000, 30000);
  HINTERNET c = WinHttpConnect(s, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
  HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr;
  if (r) {
    if (location) { DWORD off = WINHTTP_DISABLE_REDIRECTS; WinHttpSetOption(r, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off); }
    if (WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)) {
      DWORD code = 0, sz = sizeof code;
      WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz, WINHTTP_NO_HEADER_INDEX);
      if (location) {
        wchar_t buf[2048]; DWORD n = sizeof buf;
        if (code >= 300 && code < 400 && WinHttpQueryHeaders(r, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, buf, &n, WINHTTP_NO_HEADER_INDEX)) { *location = buf; ok = true; }
      } else if (code == 200) {
        HANDLE f = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f != INVALID_HANDLE_VALUE) {
          std::vector<BYTE> buf(65536);
          for (;;) {
            DWORD got = 0, put = 0;
            if (!WinHttpReadData(r, buf.data(), (DWORD)buf.size(), &got)) break;
            if (got == 0) { ok = true; break; }
            if (!WriteFile(f, buf.data(), got, &put, nullptr) || put != got) break;
          }
          CloseHandle(f);
          if (!ok) DeleteFileW(file.c_str());
        }
      }
    }
    WinHttpCloseHandle(r);
  }
  if (c) WinHttpCloseHandle(c);
  WinHttpCloseHandle(s);
  return ok;
}
/** เทียบเลขรุ่นแบบ 1.6.1 ทีละส่วน: คืนค่าบวกเมื่อ a ใหม่กว่า b */
static int VerCmp(const std::wstring& a, const std::wstring& b) {
  const wchar_t *p = a.c_str(), *q = b.c_str();
  while (*p || *q) {
    long x = wcstol(p, (wchar_t**)&p, 10), y = wcstol(q, (wchar_t**)&q, 10);
    if (x != y) return x > y ? 1 : -1;
    if (*p == L'.') p++; else if (*p) return 0;
    if (*q == L'.') q++; else if (*q) return 0;
  }
  return 0;
}
/** เลขรุ่นของ release ล่าสุด (ว่าง = ติดต่อไม่ได้ หรือยังไม่มี release) */
static std::wstring LatestVersion() {
  std::wstring loc, v;
  if (!HttpGet(UPDATE_HOST, g_updPath, L"", &loc)) return v;
  size_t p = loc.rfind(L"/tag/");
  if (p == std::wstring::npos) return v;
  v = loc.substr(p + 5);
  if (!v.empty() && (v[0] == L'v' || v[0] == L'V')) v.erase(0, 1);
  if (v.empty() || v.size() > 20 || v.find_first_not_of(L"0123456789.") != std::wstring::npos) v.clear();
  return v;
}
static int Today() { FILETIME ft; GetSystemTimeAsFileTime(&ft); return (int)((((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime) / 864000000000ULL); }
/** โปรแกรมนี้ถูกติดตั้งด้วยตัวติดตั้ง (ไม่ใช่ชุดแตกไฟล์แล้วใช้เลย): ตัวติดตั้งรุ่นใหม่จึงอัปเดตโฟลเดอร์นี้ได้ */
static bool IsInstalledCopy() {
  wchar_t dir[MAX_PATH * 2] = L""; DWORD sz = sizeof dir; HKEY k;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\W-PDFViewer", 0, KEY_READ, &k) != ERROR_SUCCESS) return false;
  bool ok = RegQueryValueExW(k, L"InstallLocation", nullptr, nullptr, (BYTE*)dir, &sz) == ERROR_SUCCESS;
  RegCloseKey(k);
  std::wstring exe = ExePath(); size_t p = exe.find_last_of(L'\\');
  return ok && p != std::wstring::npos && lstrcmpiW(exe.substr(0, p).c_str(), dir) == 0;
}
static DWORD WINAPI UpdateCheckThread(LPVOID manual) {
  std::wstring v = LatestVersion();
  if (!PostMessageW(A.hwnd, WM_UPDATE_FOUND, (WPARAM)manual, (LPARAM)(v.empty() ? nullptr : _wcsdup(v.c_str())))) g_updBusy = false;
  return 0;
}
/** ดาวน์โหลดตัวติดตั้งของ release ล่าสุดลง file แล้วตรวจว่าเป็นไฟล์โปรแกรมจริง */
static bool FetchSetup(const std::wstring& file) {
  bool ok = HttpGet(UPDATE_HOST, std::wstring(UPDATE_PATH) + L"/download/W-PDFViewer-Setup.exe", file, nullptr);
  if (ok) {  // ต้องเป็นไฟล์โปรแกรมจริง ไม่ใช่หน้าแจ้งข้อผิดพลาด
    WIN32_FILE_ATTRIBUTE_DATA d{}; Bytes head(2); DWORD got = 0;
    HANDLE f = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    ok = f != INVALID_HANDLE_VALUE && ReadFile(f, head.data(), 2, &got, nullptr) && got == 2 && head[0] == 'M' && head[1] == 'Z';
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    ok = ok && GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &d) && (d.nFileSizeHigh || d.nFileSizeLow > 200000);
    if (!ok) DeleteFileW(file.c_str());
  }
  return ok;
}
static DWORD WINAPI UpdateFetchThread(LPVOID ver) {
  std::wstring v = (wchar_t*)ver; free(ver);
  wchar_t tmp[MAX_PATH] = L""; GetTempPathW(MAX_PATH, tmp);
  std::wstring file = std::wstring(tmp) + L"W-PDFViewer-Setup-" + v + L".exe";
  bool ok = FetchSetup(file);
  if (!PostMessageW(A.hwnd, WM_UPDATE_FILE, 0, (LPARAM)(ok ? _wcsdup(file.c_str()) : nullptr))) g_updBusy = false;
  return 0;
}
/** เริ่มตรวจหารุ่นใหม่ในเธรดเบื้องหลัง. manual = ผู้ใช้สั่งเอง (แจ้งผลทุกกรณี) */
static void CheckForUpdates(bool manual) {
  if (g_updBusy) { if (manual) Toast(T(L"กำลังตรวจหารุ่นใหม่…")); return; }
  g_updBusy = true;
  if (manual) Toast(T(L"กำลังตรวจหารุ่นใหม่…"));
  HANDLE t = CreateThread(nullptr, 0, UpdateCheckThread, (LPVOID)(INT_PTR)(manual ? 1 : 0), 0, nullptr);
  if (t) CloseHandle(t); else g_updBusy = false;
}
static void OnUpdateFound(bool manual, wchar_t* found) {
  g_updBusy = false;
  std::wstring v = found ? found : L""; free(found);
  if (v.empty()) { if (manual) Error(T(L"ตรวจหารุ่นใหม่ไม่สำเร็จ กรุณาตรวจการเชื่อมต่ออินเทอร์เน็ตแล้วลองอีกครั้ง")); return; }
  PutSetting(L"UpdateDay", Today());
  if (VerCmp(v, APP_VERSION) <= 0) { if (manual) Notify(std::wstring(T(L"คุณใช้รุ่นล่าสุดอยู่แล้ว: ")) + APP_VERSION); return; }
  if (!manual && (GetSettingStr(L"UpdateSkip") == v || !IsWindowEnabled(A.hwnd))) return;   // เคยตอบว่าไม่ หรือมีกล่องโต้ตอบเปิดอยู่
  bool installed = IsInstalledCopy();
  std::wstring q = std::wstring(T(L"มี W-PDFViewer รุ่นใหม่: ")) + v + L"\n" + T(L"รุ่นที่ใช้อยู่: ") + APP_VERSION + L"\n\n"
    + (installed ? T(L"ต้องการดาวน์โหลดและติดตั้งตอนนี้หรือไม่?") : T(L"ต้องการเปิดหน้าดาวน์โหลดหรือไม่?"));
  if (MessageBoxW(A.hwnd, q.c_str(), APP, MB_YESNO | MB_ICONINFORMATION) != IDYES) { if (!manual) PutSettingStr(L"UpdateSkip", v); return; }
  if (!installed) { ShellExecuteW(A.hwnd, L"open", (std::wstring(L"https://") + UPDATE_HOST + UPDATE_PATH).c_str(), nullptr, nullptr, SW_SHOWNORMAL); return; }
  g_updBusy = true;
  Toast(T(L"กำลังดาวน์โหลดรุ่นใหม่ จะเปิดตัวติดตั้งให้เมื่อเสร็จ"));
  HANDLE t = CreateThread(nullptr, 0, UpdateFetchThread, _wcsdup(v.c_str()), 0, nullptr);
  if (t) CloseHandle(t); else g_updBusy = false;
}
static void OnUpdateFile(wchar_t* file) {
  g_updBusy = false;
  std::wstring f = file ? file : L""; free(file);
  // ตัวติดตั้งจะขอให้โปรแกรมนี้ปิดเอง (ถ้ามีงานยังไม่บันทึก โปรแกรมจะถามก่อน)
  if (f.empty() || (INT_PTR)ShellExecuteW(A.hwnd, L"open", f.c_str(), nullptr, nullptr, SW_SHOWNORMAL) <= 32) Error(T(L"ดาวน์โหลดรุ่นใหม่ไม่สำเร็จ กรุณาลองอีกครั้ง"));
}

/** mode: 0 = ใต้ปุ่ม ชิดซ้าย, 1 = ทางซ้ายของปุ่ม ชิดบน, 2 = ทางซ้ายของปุ่ม ชิดล่าง */
static void TrackMenu(HMENU m, const RECT& anchor, int mode = 0) {
  if (!g_quiet) {
    POINT p{mode == 2 ? anchor.right : anchor.left, mode ? anchor.top : anchor.bottom};   // mode 2 = เหนือปุ่ม ชิดขวา
    ClientToScreen(A.hwnd, &p);
    UINT fl = TPM_RETURNCMD | (mode ? TPM_RIGHTALIGN : TPM_LEFTALIGN) | (mode == 2 ? TPM_BOTTOMALIGN : TPM_TOPALIGN);
    MenuApplyTheme(m);
    int cmd = TrackPopupMenu(m, fl, p.x, p.y, 0, A.hwnd, nullptr);
    DestroyMenu(m);
    MenuFree();
    if (cmd) Command(cmd);
    return;
  }
  DestroyMenu(m);
  MenuFree();
}
static void Popup(const RECT& anchor, std::initializer_list<std::pair<int, const wchar_t*>> items, int mode = 0) {
  HMENU m = CreatePopupMenu();
  for (auto& it : items) MAdd(m, it.first, it.second);
  TrackMenu(m, anchor, mode);
}
static void FillViewMenu(HMENU v) {
  MAdd(v, C_V_SINGLE, T(L"หน้าเดียว"), A.cols == 1);
  MAdd(v, C_V_TWO, T(L"สองหน้าคู่กัน"), A.cols == 2 && !A.cover);
  MAdd(v, C_V_BOOK, T(L"โหมดหนังสือ (หน้าปกแยกเดี่ยว)"), A.cols == 2 && A.cover);
  MAdd(v, 0, 0);
  MAdd(v, C_V_SCROLL, T(L"เลื่อนต่อเนื่อง"), A.continuous);
  MAdd(v, 0, 0);
  MAdd(v, C_FITW, T(L"พอดีความกว้าง"), A.zoomMode == ZM_WIDTH);
  MAdd(v, C_FITP, T(L"พอดีทั้งหน้า"), A.zoomMode == ZM_PAGE);
  MAdd(v, C_Z100, T(L"ขนาดจริง 100%"));
}
static void ShowMainMenu() {
  HMENU root = CreatePopupMenu(), f = CreatePopupMenu(), e = CreatePopupMenu(), v = CreatePopupMenu(), t = CreatePopupMenu(),
        w = CreatePopupMenu(), lang = CreatePopupMenu(), th = CreatePopupMenu();
  MAdd(f, C_OPEN, T(L"เปิด…\tCtrl+O")); MAdd(f, C_NEWWIN, T(L"หน้าต่างใหม่\tCtrl+N")); MAdd(f, C_CLOSETAB, T(L"ปิดแท็บ\tCtrl+W")); MAdd(f, 0, 0);
  if (!g_recent.empty()) {
    HMENU rec = CreatePopupMenu();
    for (int i = 0; i < (int)g_recent.size(); i++) MAdd(rec, C_RECENT + i, BaseName(g_recent[i]).c_str());
    MSub(f, rec, T(L"ไฟล์ที่เปิดล่าสุด"), "open"); MAdd(f, 0, 0);
  }
  MAdd(f, C_SAVE, T(L"บันทึก\tCtrl+S")); MAdd(f, C_SAVEAS, T(L"บันทึกเป็น…\tCtrl+Shift+S")); MAdd(f, 0, 0);
  MAdd(f, C_IMG2PDF, T(L"สร้าง PDF จากรูปภาพ…")); MAdd(f, C_OFFICE2PDF, T(L"สร้าง PDF จากไฟล์ Office…")); MAdd(f, C_MERGE, T(L"รวมไฟล์เป็น PDF เดียว…")); MAdd(f, 0, 0);
  MAdd(f, C_PRINT, T(L"พิมพ์…\tCtrl+P")); MAdd(f, C_PROPS, T(L"คุณสมบัติเอกสาร…\tCtrl+D"));
  MAdd(e, C_UNDO, T(L"เลิกทำ\tCtrl+Z")); MAdd(e, C_COPY, T(L"คัดลอกข้อความ\tCtrl+C")); MAdd(e, 0, 0); MAdd(e, C_FIND, T(L"ค้นหา…\tCtrl+F")); MAdd(e, 0, 0);
  MAdd(e, C_T_TEXT, T(L"เพิ่มข้อความ")); MAdd(e, C_T_INK, T(L"วาดหรือเขียน")); MAdd(e, C_T_HIGHLIGHT, T(L"ไฮไลต์ข้อความ"));
  MAdd(e, C_T_IMAGE, T(L"แทรกรูปภาพ…")); MAdd(e, C_T_SIGN, T(L"เซ็นเอกสาร…"));
  MAdd(v, C_FULLSCREEN, T(L"โหมดเต็มจอ\tF11"), A.fullscreen); MAdd(v, C_ORGANIZE, T(L"จัดการหน้าแบบกริด"), A.organize); MAdd(v, C_THUMBS, T(L"แผงภาพย่อหน้า"), A.showSide && A.sideMode == 0); MAdd(v, C_BOOKMARKS, L"Bookmarks", A.showSide && A.sideMode == 1); MAdd(v, C_TAB_TOOLS, T(L"แผงเครื่องมือ"), A.showPane); MAdd(v, 0, 0);
  FillViewMenu(v);
  MAdd(v, 0, 0); MAdd(v, C_ZOOMIN, T(L"ขยาย\tCtrl++")); MAdd(v, C_ZOOMOUT, T(L"ย่อ\tCtrl+-"));
  MAdd(t, C_SPLIT, T(L"แยกไฟล์ PDF…")); MAdd(t, C_EXTRACT, T(L"แยกหน้านี้เป็นไฟล์ใหม่…")); MAdd(t, C_INSERT, T(L"แทรกไฟล์ต่อจากหน้านี้…")); MAdd(t, 0, 0);
  MAdd(t, C_ROTATE, T(L"หมุนหน้านี้")); MAdd(t, C_ROTATE_ALL, T(L"หมุนทุกหน้า")); MAdd(t, C_MOVEUP, T(L"ย้ายหน้านี้ขึ้น")); MAdd(t, C_MOVEDOWN, T(L"ย้ายหน้านี้ลง")); MAdd(t, C_DELETE, T(L"ลบหน้านี้")); MAdd(t, 0, 0);
  MAdd(t, C_PDF2JPG, T(L"ส่งออกเป็นรูป JPG…")); MAdd(t, C_PDF2WORD, T(L"ส่งออกเป็น Word…")); MAdd(t, C_PDF2TXT, T(L"ส่งออกเป็นข้อความ…")); MAdd(t, 0, 0);
  MAdd(t, C_CROP, T(L"ครอบตัดหน้า…")); MAdd(t, C_HEADFOOT, T(L"หัวกระดาษและท้ายกระดาษ…")); MAdd(t, C_PAGENUM, T(L"ใส่เลขหน้า")); MAdd(t, C_WATERMARK, T(L"ใส่ลายน้ำ…")); MAdd(t, C_UNLOCK, T(L"ปลดล็อกรหัสผ่าน")); MAdd(t, C_PROTECT, T(L"ใส่รหัสผ่าน…")); MAdd(t, 0, 0);
  MAdd(t, C_COMPRESS, T(L"ลดขนาดไฟล์…")); MAdd(t, C_COMPARE, T(L"เปรียบเทียบกับไฟล์อื่น…")); MAdd(t, C_T_REDACT, T(L"ปกปิดข้อมูล (Redact)"), A.tool == T_REDACT); MAdd(t, C_T_LINK, T(L"สร้างลิงก์"), A.tool == T_LINK); MAdd(t, C_BM_ADD, T(L"เพิ่ม bookmark ของหน้านี้"));
  MAdd(w, C_OFFICE_ADDIN, T(L"ปุ่ม Save as W-PDF ใน Word, PowerPoint, Excel"), OfficeAddinInstalled());
  MAdd(w, C_DEFAULT_APP,T(L"ตั้งเป็นโปรแกรมเริ่มต้นสำหรับไฟล์ PDF…")); MAdd(w, C_PRINTER, T(L"เครื่องพิมพ์ W-PDFViewer"), GetFileAttributesW(SpoolDir().c_str()) != INVALID_FILE_ATTRIBUTES);
  MAdd(w, C_CTXMENU, T(L"เมนูคลิกขวา แปลงเป็น PDF"), RegExists(HKEY_CURRENT_USER, CtxKey(L".docx")));
  MAdd(lang, C_LANG_EN, L"English", A.langSet == 0); MAdd(lang, C_LANG_SYS, T(L"ตามภาษาของระบบ"), A.langSet == 1); MAdd(lang, C_LANG_TH, L"ไทย", A.langSet == 2);
  MAdd(th, C_THEME_SYS, T(L"ตามธีมของระบบ"), A.themeSet == 0); MAdd(th, C_THEME_LIGHT, T(L"สว่าง"), A.themeSet == 1); MAdd(th, C_THEME_DARK, T(L"มืด"), A.themeSet == 2);
  MSub(root, f, T(L"ไฟล์"), "pages"); MSub(root, e, T(L"แก้ไข"), "pen"); MSub(root, v, T(L"มุมมอง"), "book"); MSub(root, t, T(L"เครื่องมือ"), "merge"); MSub(root, w, T(L"เชื่อมต่อ Windows"), "plug");
  MAdd(root, 0, 0);
  MSub(root, lang, T(L"ภาษา"), "text"); MSub(root, th, T(L"ธีม"), g_dark ? "moon" : "sun");
  MAdd(root, C_PREFS, T(L"การตั้งค่า…\tCtrl+K"));
  MAdd(root, 0, 0);
  MAdd(root, C_UPDATE, T(L"ตรวจหารุ่นใหม่…"));
  MAdd(root, C_ABOUT, T(L"เกี่ยวกับ W-PDFViewer")); MAdd(root, C_EXIT, T(L"ออก"));
  TrackMenu(root, BtnRect(C_MENU));
}

// ---------- digital signatures (ดูอย่างเดียว) ----------
static std::wstring SigText(const SigInfo& s, int index, int total) {
  auto val = [](const std::wstring& v) { return v.empty() ? std::wstring(T(L"(ไม่มีข้อมูล)")) : v; };
  std::wstring t = std::wstring(T(L"ลายเซ็นที่ ")) + std::to_wstring(index + 1) + L" / " + std::to_wstring(total) + L"\n\n";
  t += std::wstring(T(L"ผู้เซ็น: ")) + val(s.signer) + L"\n";
  t += std::wstring(T(L"ใบรับรองออกโดย: ")) + val(s.issuer) + L"\n";
  t += std::wstring(T(L"อายุใบรับรอง: ")) + (s.hasCert ? s.validFrom + T(L" ถึง ") + s.validTo : val(L"")) + L"\n";
  t += std::wstring(T(L"เวลาที่เซ็น (ตามที่ระบุในไฟล์): ")) + val(s.time) + L"\n";
  if (!s.reason.empty()) t += std::wstring(T(L"เหตุผล: ")) + s.reason + L"\n";
  t += L"\n";
  t += std::wstring(T(L"ความถูกต้องของลายเซ็น: ")) + (!s.checked ? T(L"ตรวจไม่ได้ (ชนิดลายเซ็นนี้ยังไม่รองรับ)") : s.intact ? T(L"ถูกต้อง ส่วนที่เซ็นไว้ไม่ถูกแก้ไข") : T(L"ไม่ถูกต้อง หรือเอกสารถูกแก้ไขหลังเซ็น")) + L"\n";
  t += std::wstring(T(L"ขอบเขตของลายเซ็น: ")) + (s.coversAll ? T(L"ครอบคลุมทั้งไฟล์") : T(L"ไม่ครอบคลุมทั้งไฟล์ (มีข้อมูลเพิ่มหลังเซ็น หรือมีลายเซ็นอื่นตามมา)")) + L"\n";
  t += std::wstring(T(L"ความน่าเชื่อถือของใบรับรอง: ")) + (!s.hasCert ? val(L"") : s.trusted ? T(L"Windows เชื่อถือผู้ออกใบรับรองนี้") : T(L"Windows ไม่รู้จักผู้ออกใบรับรองนี้ หรือใบรับรองหมดอายุ")) + L"\n";
  return t;
}
static void ShowSignatures() {
  if (A.sigs.empty()) { Toast(T(L"เอกสารนี้ไม่มีลายเซ็นดิจิทัล")); return; }
  if (g_quiet) { A.toast = SigText(A.sigs[0], 0, (int)A.sigs.size()); for (auto& c : A.toast) if (c == L'\n') c = L' '; return; }  // โหมดทดสอบ
  for (int i = 0; i < (int)A.sigs.size(); i++) {
    const SigInfo& s = A.sigs[i];
    bool last = i + 1 == (int)A.sigs.size();
    std::wstring t = SigText(s, i, (int)A.sigs.size());
    if (!s.cert) {
      if (MessageBoxW(A.hwnd, t.c_str(), APP, (last ? MB_OK : MB_OKCANCEL) | MB_ICONINFORMATION) == IDCANCEL) return;
      continue;
    }
    t += std::wstring(L"\n") + T(L"ต้องการเปิดดูใบรับรองฉบับเต็มหรือไม่?");
    int r = MessageBoxW(A.hwnd, t.c_str(), APP, (last ? MB_YESNO : MB_YESNOCANCEL) | MB_ICONINFORMATION);
    if (r == IDCANCEL) return;
    if (r == IDYES) ViewCertificate(A.hwnd, s.cert);
  }
}

// ---------- ตราประทับสำเร็จรูป ----------
struct StampDef { const wchar_t* th; const wchar_t* en; COLORREF color; };
static const StampDef STAMPS[] = {
  {L"อนุมัติ", L"APPROVED", RGB(22, 128, 61)}, {L"ไม่อนุมัติ", L"REJECTED", RGB(200, 30, 30)}, {L"ร่าง", L"DRAFT", RGB(37, 99, 235)},
  {L"ลับ", L"CONFIDENTIAL", RGB(200, 30, 30)}, {L"สำเนา", L"COPY", RGB(90, 98, 115)}, {L"ต้นฉบับ", L"ORIGINAL", RGB(37, 99, 235)},
  {L"ชำระแล้ว", L"PAID", RGB(22, 128, 61)}, {L"ตรวจแล้ว", L"REVIEWED", RGB(124, 58, 237)}, {L"ฉบับสมบูรณ์", L"FINAL", RGB(22, 128, 61)},
  {L"ยกเลิก", L"VOID", RGB(200, 30, 30)}};
static const int STAMP_COUNT = (int)(sizeof STAMPS / sizeof STAMPS[0]);
/** เมนูเลือกตราประทับ: แต่ละแบบมีทั้งแบบธรรมดา และแบบมีชื่อผู้ใช้กับวันที่ */
static void StampMenu() {
  HMENU m = CreatePopupMenu(), dated = CreatePopupMenu();
  for (int i = 0; i < STAMP_COUNT; i++) {
    std::wstring name = std::wstring(STAMPS[i].en) + L"   " + STAMPS[i].th;
    MAdd(m, C_STAMPSEL + i, name.c_str());
    MAdd(dated, C_STAMPSEL + 100 + i, name.c_str());
  }
  MAdd(m, 0, 0);
  MSub(m, dated, T(L"พร้อมชื่อและวันที่"), "stamp");
  RECT a = BtnRect(C_STAMP);
  if (a.right <= a.left) a = RECT{A.rcView.left + S(60), A.rcView.top + S(40), A.rcView.left + S(60), A.rcView.top + S(40)};
  TrackMenu(m, RECT{a.right + S(4), a.top, a.right + S(4), a.top});
}
/** วางตราประทับกลางส่วนที่มองเห็นของหน้าปัจจุบัน: กรอบสี่เหลี่ยมกับข้อความตัวหนา เป็นกลุ่มเดียวที่ย้ายและย่อขยายได้ */
static void PlaceStamp(int i, bool dated) {
  if (i < 0 || i >= STAMP_COUNT || !A.pdf.IsOpen()) return;
  const StampDef& s = STAMPS[i];
  int page = A.curPage;
  LOGFONTW keep = A.textFont;
  LOGFONTW f{}; f.lfWeight = FW_BOLD; f.lfCharSet = DEFAULT_CHARSET; lstrcpyW(f.lfFaceName, L"Tahoma");
  A.textFont = f;
  FPDF_PAGEOBJECT head = MakeTextPath(g_en ? s.en : s.th, 26, s.color, 0);
  FPDF_PAGEOBJECT sub = nullptr;
  if (dated) {
    std::wstring user = AuthorName();
    SYSTEMTIME st; GetLocalTime(&st);
    wchar_t line[200]; swprintf(line, 200, L"%ls   %04d-%02d-%02d %02d:%02d", user.c_str(), (int)st.wYear, (int)st.wMonth, (int)st.wDay, (int)st.wHour, (int)st.wMinute);
    A.textFont.lfWeight = FW_NORMAL;
    sub = MakeTextPath(line, 10, s.color, 0);
  }
  A.textFont = keep;
  if (!head) return;
  float l = 0, b = 0, r = 0, t = 0, sl = 0, sb = 0, sr = 0, st2 = 0;
  FPDFPageObj_GetBounds(head, &l, &b, &r, &t);
  if (sub) FPDFPageObj_GetBounds(sub, &sl, &sb, &sr, &st2);
  double w = max(r - l, sr - sl), hh = t - b, sh = sub ? (st2 - sb) + 6 : 0, cx, cy;
  ViewCenter(page, cx, cy);
  double boxW = w + 28, boxH = hh + sh + 22, left = cx - boxW / 2, bottom = cy - boxH / 2;
  FPDFPageObj_Transform(head, 1, 0, 0, 1, cx - (l + r) / 2, bottom + 11 + sh - b);
  if (sub) FPDFPageObj_Transform(sub, 1, 0, 0, 1, cx - (sl + sr) / 2, bottom + 9 - sb);
  auto frame = [&](double inset, float width) {
    FPDF_PAGEOBJECT q = FPDFPageObj_CreateNewRect((float)(left + inset), (float)(bottom + inset), (float)(boxW - 2 * inset), (float)(boxH - 2 * inset));
    FPDFPageObj_SetStrokeColor(q, GetRValue(s.color), GetGValue(s.color), GetBValue(s.color), 255);
    FPDFPageObj_SetStrokeWidth(q, width);
    FPDFPath_SetDrawMode(q, FPDF_FILLMODE_NONE, 1);
    return q;
  };
  BeginAction();
  int g = A.nextGroup++;
  AddObj(page, frame(0, 2.4f), g); AddObj(page, frame(4, 0.8f), g);   // กรอบสองชั้นแบบตรายาง
  AddObj(page, head, g);
  if (sub) AddObj(page, sub, g);
  EndAction();
  A.tool = T_SELECT; A.hasBox = false; A.selIdx = (int)A.added.size() - 1;
  PageChanged(page); Layout();
  Toast(T(L"ลากตราประทับไปวางตำแหน่งที่ต้องการ ลากมุมขวาล่างเพื่อปรับขนาด"));
}

// ---------- โหมดเต็มจอ ----------
/** สลับโหมดเต็มจอ: ซ่อนแถบและแผงทั้งหมด แสดงทีละหน้าพอดีจอบนพื้นดำ. ออกด้วย Esc, F11 หรือ Ctrl+L */
static void ToggleFullscreen() {
  static WINDOWPLACEMENT wp{}; static LONG style = 0; static int zm = ZM_WIDTH; static double sc = 1; static bool cont = true;
  if (!A.fullscreen) {
    if (!A.pdf.IsOpen()) return;
    EndTextEdit(true);
    if (A.organize) SetOrganize(false);
    wp.length = sizeof wp; GetWindowPlacement(A.hwnd, &wp);
    style = GetWindowLongW(A.hwnd, GWL_STYLE);
    zm = A.zoomMode; sc = A.scale; cont = A.continuous;
    MONITORINFO mi{}; mi.cbSize = sizeof mi;
    GetMonitorInfoW(MonitorFromWindow(A.hwnd, MONITOR_DEFAULTTONEAREST), &mi);
    A.fullscreen = true; A.tool = T_SELECT; A.hasBox = false; A.selIdx = -1; A.continuous = false; A.zoomMode = ZM_PAGE;
    SetWindowLongW(A.hwnd, GWL_STYLE, (style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
    SetWindowPos(A.hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
  } else {
    A.fullscreen = false; A.continuous = cont; A.zoomMode = zm; A.scale = sc;
    A.toast.clear();   // ข้อความแนะนำของโหมดเต็มจอไม่ต้องค้างหลังออก
    SetWindowLongW(A.hwnd, GWL_STYLE, style);
    SetWindowPlacement(A.hwnd, &wp);
    SetWindowPos(A.hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
  }
  Layout(); UpdatePages(true); Layout(); Redraw();
  if (A.fullscreen) Toast(T(L"กด Esc เพื่อออกจากโหมดเต็มจอ คลิกหรือกดลูกศรเพื่อเปลี่ยนหน้า"));
}

// ---------- คุณสมบัติเอกสาร ----------
static void ShowProperties() {
  if (!A.pdf.IsOpen()) return;
  auto meta = [](const char* tag) {
    unsigned long n = FPDF_GetMetaText(A.pdf.doc, tag, nullptr, 0);
    if (n <= 2) return std::wstring();
    std::vector<wchar_t> buf(n / 2 + 1, 0);
    FPDF_GetMetaText(A.pdf.doc, tag, buf.data(), n);
    return std::wstring(buf.data());
  };
  auto date = [&](const char* tag) { std::wstring d = meta(tag); return d.empty() ? d : SigTime(std::string(d.begin(), d.end())); };
  std::wstring t;
  auto line = [&](const wchar_t* label, const std::wstring& value) { if (!value.empty()) t += std::wstring(label) + L": " + value + L"\n"; };
  line(T(L"ไฟล์"), A.title);
  line(T(L"ที่อยู่"), A.path.empty() ? std::wstring(T(L"(ยังไม่ได้บันทึก)")) : A.path);
  WIN32_FILE_ATTRIBUTE_DATA fa{};
  if (!A.path.empty() && GetFileAttributesExW(A.path.c_str(), GetFileExInfoStandard, &fa)) {
    double bytes = (double)(((unsigned long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow);
    wchar_t sz[64]; if (bytes >= 1048576) swprintf(sz, 64, L"%.2f MB", bytes / 1048576); else swprintf(sz, 64, L"%.0f KB", bytes / 1024);
    line(T(L"ขนาดไฟล์"), sz);
  }
  line(T(L"จำนวนหน้า"), std::to_wstring(A.pdf.Count()));
  double w = 0, h = 0; A.pdf.PageSize(A.curPage, w, h);
  wchar_t ps[96]; swprintf(ps, 96, L"%.0f x %.0f mm  (%.2f x %.2f in)", w * 25.4 / 72, h * 25.4 / 72, w / 72, h / 72);
  line((std::wstring(T(L"ขนาดหน้า ")) + std::to_wstring(A.curPage + 1)).c_str(), ps);
  int ver = 0;
  if (FPDF_GetFileVersion(A.pdf.doc, &ver) && ver > 0) line(T(L"รุ่นของ PDF"), std::to_wstring(ver / 10) + L"." + std::to_wstring(ver % 10));
  t += L"\n";
  line(T(L"ชื่อเรื่อง"), meta("Title")); line(T(L"ผู้เขียน"), meta("Author")); line(T(L"หัวเรื่อง"), meta("Subject")); line(T(L"คำสำคัญ"), meta("Keywords"));
  line(T(L"โปรแกรมที่สร้าง"), meta("Creator")); line(T(L"ตัวสร้าง PDF"), meta("Producer"));
  line(T(L"วันที่สร้าง"), date("CreationDate")); line(T(L"วันที่แก้ไข"), date("ModDate"));
  if (!A.sigs.empty()) line(T(L"ลายเซ็นดิจิทัล"), std::to_wstring(A.sigs.size()));
  while (!t.empty() && t.back() == L'\n') t.pop_back();
  MessageBoxW(A.hwnd, t.c_str(), T(L"คุณสมบัติเอกสาร"), MB_OK | MB_ICONINFORMATION);
}

// ---------- งานที่ต้องเขียนไฟล์ PDF ใหม่ทั้งไฟล์ (pdfpost.h): รหัสผ่าน ลดขนาด bookmark ลิงก์ ปกปิดข้อมูล ----------
static std::wstring SizeText(size_t n) {
  wchar_t b[48];
  if (n >= 1024 * 1024) swprintf(b, 48, L"%.2f MB", n / 1048576.0); else swprintf(b, 48, L"%.0f KB", n / 1024.0);
  return b;
}
/** เข้ารหัสภาพเป็น JPEG. bits = ภาพต้นทาง (bpp 1 = สีเทา, 3 = BGR, 4 = BGRx) ย่อเป็น outW x outH ถ้าขนาดต่างกัน */
static Bytes JpegFromBits(const BYTE* bits, int w, int h, int stride, int bpp, int outW, int outH, int quality) {
  Bytes out;
  CLSID jpg; if (EncoderClsid(L"image/jpeg", &jpg) < 0 || w < 1 || h < 1) return out;
  Bitmap src(w, h, PixelFormat24bppRGB);
  BitmapData bd; Rect all(0, 0, w, h);
  if (src.LockBits(&all, ImageLockModeWrite, PixelFormat24bppRGB, &bd) != Ok) return out;
  for (int y = 0; y < h; y++) {
    const BYTE* s = bits + (size_t)y * stride; BYTE* d = (BYTE*)bd.Scan0 + (size_t)y * bd.Stride;
    if (bpp == 1) for (int x = 0; x < w; x++) { d[x * 3] = d[x * 3 + 1] = d[x * 3 + 2] = s[x]; }
    else for (int x = 0; x < w; x++) { d[x * 3] = s[x * bpp]; d[x * 3 + 1] = s[x * bpp + 1]; d[x * 3 + 2] = s[x * bpp + 2]; }
  }
  src.UnlockBits(&bd);
  Bitmap* enc = &src;
  Bitmap scaled(max(1, outW), max(1, outH), PixelFormat24bppRGB);
  if (outW != w || outH != h) {
    Graphics g(&scaled);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic); g.SetPixelOffsetMode(PixelOffsetModeHalf);
    ImageAttributes ia; ia.SetWrapMode(WrapModeTileFlipXY);
    g.DrawImage(&src, Rect(0, 0, outW, outH), 0, 0, w, h, UnitPixel, &ia);
    enc = &scaled;
  }
  IStream* st = nullptr;
  if (CreateStreamOnHGlobal(nullptr, TRUE, &st) != S_OK) return out;
  EncoderParameters ep; ULONG q = (ULONG)quality;
  ep.Count = 1; ep.Parameter[0].Guid = EncoderQuality; ep.Parameter[0].Type = EncoderParameterValueTypeLong; ep.Parameter[0].NumberOfValues = 1; ep.Parameter[0].Value = &q;
  if (enc->Save(st, &jpg, &ep) == Ok) {
    LARGE_INTEGER z{}; ULARGE_INTEGER pos{};
    st->Seek(z, STREAM_SEEK_CUR, &pos);
    HGLOBAL hg = nullptr;
    if (GetHGlobalFromStream(st, &hg) == S_OK) { if (const BYTE* p = (const BYTE*)GlobalLock(hg)) { out.assign(p, p + (size_t)pos.QuadPart); GlobalUnlock(hg); } }
  }
  st->Release();
  return out;
}
/** ตรวจว่าไฟล์ที่เขียนใหม่เปิดได้จริงและมีจำนวนหน้าเท่าเดิม ก่อนนำไปใช้แทนเอกสาร */
static bool ValidPdf(const Bytes& b, const char* pw, int pages) {
  FPDF_DOCUMENT d = FPDF_LoadMemDocument(b.data(), (int)b.size(), pw);
  if (!d) return false;
  bool ok = FPDF_GetPageCount(d) == pages;
  FPDF_CloseDocument(d);
  return ok;
}
/** โหลดเอกสารจากไบต์ที่เขียนใหม่ แทนเอกสารในแท็บนี้ (ผู้เรียกเก็บสำเนาสำหรับ Ctrl+Z ไว้ก่อนแล้ว) */
static bool ReloadDoc(Bytes&& b) {
  int cur = A.curPage; bool org = A.organize;
  if (!A.pdf.Load(std::move(b), nullptr)) return false;
  // ไบต์ที่เขียนใหม่ไม่มีการเข้ารหัส: ถ้าเอกสารเดิมมีรหัสผ่าน ให้ใส่รหัสเดิมกลับตอนบันทึก
  if (!A.password.empty() && A.protectPw.empty() && !A.removeSecurity) A.protectPw = A.password;
  A.password.clear();
  DocChanged(true);
  A.organize = org;
  A.curPage = min(max(0, cur), A.pdf.Count() - 1);
  SetDirty(true);
  Layout(); Redraw();
  return true;
}
/** บันทึกเอกสารลงหน่วยความจำ ให้ edit แก้โครงสร้างไฟล์ แล้วโหลดผลกลับเข้ามา. snapshot = เก็บสำเนาสำหรับ Ctrl+Z ให้ด้วย */
static bool RewriteDoc(const std::function<bool(post::RawPdf&)>& edit, bool snapshot = true) {
  WaitCursor wc;
  FormBlur();
  MemWriter w;
  post::RawPdf raw; Bytes out;
  if (!FPDF_SaveAsCopy(A.pdf.doc, &w, FPDF_REMOVE_SECURITY) || !raw.Load(w.data) || !edit(raw) || !raw.Write(out, nullptr) || !ValidPdf(out, nullptr, A.pdf.Count())) {
    Error(T(L"ไฟล์นี้มีโครงสร้างที่โปรแกรมยังเขียนใหม่ไม่ได้ เอกสารจึงไม่ถูกเปลี่ยนแปลง"));
    return false;
  }
  if (snapshot) PushDocUndo();
  return ReloadDoc(std::move(out));
}
// ---------- ใส่รหัสผ่าน ----------
static void ProtectDoc() {
  std::wstring p1 = g_testPw, p2 = g_testPw;
  std::vector<DlgField> f = {
    {DF_NOTE, T(L"ผู้ที่จะเปิดไฟล์นี้ต้องกรอกรหัสผ่าน (เข้ารหัสแบบ AES 128 บิต)")},
    {DF_PASS, T(L"รหัสผ่าน"), &p1}, {DF_PASS, T(L"ยืนยันรหัสผ่าน"), &p2},
    {DF_NOTE, T(L"เว้นว่างทั้งสองช่องเพื่อยกเลิกการใส่รหัสผ่าน")}};
  if (!FieldsDialog(T(L"ใส่รหัสผ่านให้ไฟล์"), f)) return;
  if (p1 != p2) { Error(T(L"รหัสผ่านทั้งสองช่องไม่ตรงกัน")); return; }
  if (p1.empty()) { if (!A.protectPw.empty()) { A.protectPw.clear(); Toast(T(L"ยกเลิกการใส่รหัสผ่านแล้ว")); } return; }
  A.protectPw = Utf8(p1); A.removeSecurity = false;
  SetDirty(true);
  Notify(T(L"ตั้งรหัสผ่านแล้ว ไฟล์จะถูกเข้ารหัสเมื่อกดบันทึก\n\nโปรดจำรหัสผ่านให้ดี หากลืมจะเปิดไฟล์นี้ไม่ได้อีก"));
}
// ---------- ลดขนาดไฟล์ ----------
struct ImgJob { post::RawPdf* raw; std::multimap<size_t, int>* bySize; std::set<int>* done; int dpi, quality, changed; };
static void CompressObjects(ImgJob& j, FPDF_PAGE page, FPDF_PAGEOBJECT parent, double pageWIn, double pageHIn) {
  int n = parent ? FPDFFormObj_CountObjects(parent) : FPDFPage_CountObjects(page);
  for (int i = 0; i < n; i++) {
    FPDF_PAGEOBJECT o = parent ? FPDFFormObj_GetObject(parent, i) : FPDFPage_GetObject(page, i);
    int type = o ? FPDFPageObj_GetType(o) : 0;
    if (type == FPDF_PAGEOBJ_FORM) { CompressObjects(j, page, o, pageWIn, pageHIn); continue; }
    if (type != FPDF_PAGEOBJ_IMAGE) continue;
    unsigned long len = FPDFImageObj_GetImageDataRaw(o, nullptr, 0);
    if (len < 16000) continue;   // รูปเล็ก: ไม่คุ้มที่จะแตะ
    Bytes rawData(len);
    FPDFImageObj_GetImageDataRaw(o, rawData.data(), len);
    int num = 0;
    auto range = j.bySize->equal_range(len);
    for (auto it = range.first; it != range.second; ++it) if (memcmp(j.raw->objs[it->second].stream.data(), rawData.data(), len) == 0) { num = it->second; break; }
    if (!num || j.done->count(num)) continue;
    j.done->insert(num);
    post::Obj& ob = j.raw->objs[num];
    std::string mask = post::GetKey(ob.body, "/Mask");
    if (post::GetKey(ob.body, "/ImageMask") == "true" || post::GetKey(ob.body, "/BitsPerComponent") == "1" || (!mask.empty() && mask[0] == '[')) continue;
    FPDF_BITMAP bm = FPDFImageObj_GetBitmap(o);
    if (!bm) continue;
    int w = FPDFBitmap_GetWidth(bm), h = FPDFBitmap_GetHeight(bm), stride = FPDFBitmap_GetStride(bm), fmt = FPDFBitmap_GetFormat(bm);
    int bpp = fmt == FPDFBitmap_Gray ? 1 : fmt == FPDFBitmap_BGR ? 3 : (fmt == FPDFBitmap_BGRx || fmt == FPDFBitmap_BGRA) ? 4 : 0;
    double wIn = pageWIn, hIn = pageHIn;
    float l, b, r, t;
    if (!parent && FPDFPageObj_GetBounds(o, &l, &b, &r, &t)) { wIn = min(pageWIn, max(0.2, (r - l) / 72.0)); hIn = min(pageHIn, max(0.2, (t - b) / 72.0)); }
    if (bpp && w > 0 && h > 0) {
      double s = min(1.0, max(wIn * j.dpi / w, hIn * j.dpi / h));
      int ow = max(1, (int)(w * s + 0.5)), oh = max(1, (int)(h * s + 0.5));
      Bytes jpg = JpegFromBits((const BYTE*)FPDFBitmap_GetBuffer(bm), w, h, stride, bpp, ow, oh, j.quality);
      if (!jpg.empty() && jpg.size() < ob.stream.size() * 85 / 100) {
        ob.stream.swap(jpg);
        post::SetKey(ob.body, "/Filter", "/DCTDecode"); post::SetKey(ob.body, "/DecodeParms", ""); post::SetKey(ob.body, "/Decode", "");
        post::SetKey(ob.body, "/ColorSpace", "/DeviceRGB"); post::SetKey(ob.body, "/BitsPerComponent", "8");
        post::SetKey(ob.body, "/Width", std::to_string(ow)); post::SetKey(ob.body, "/Height", std::to_string(oh));
        j.changed++;
      }
    }
    FPDFBitmap_Destroy(bm);
  }
}
static void CompressDoc() {
  static int level = 1;
  std::vector<DlgField> f = {
    {DF_NOTE, T(L"ลดความละเอียดและบีบอัดรูปภาพในเอกสารใหม่ และทิ้งข้อมูลที่ไม่ได้ใช้")},
    {DF_NOTE, T(L"ข้อความและเส้นเวกเตอร์ไม่ถูกแตะต้อง จึงยังคมชัดและค้นหาได้เหมือนเดิม")},
    {DF_COMBO, T(L"คุณภาพรูปภาพ"), nullptr, &level, {T(L"สูง (220 dpi)"), T(L"ปานกลาง (150 dpi)"), T(L"ไฟล์เล็กที่สุด (100 dpi)")}}};
  if (!FieldsDialog(T(L"ลดขนาดไฟล์"), f, T(L"ลดขนาด"))) return;
  WaitCursor wc;
  FormBlur();
  MemWriter w;
  post::RawPdf raw;
  if (!FPDF_SaveAsCopy(A.pdf.doc, &w, FPDF_REMOVE_SECURITY) || !raw.Load(w.data)) { Error(T(L"ไฟล์นี้มีโครงสร้างที่โปรแกรมยังเขียนใหม่ไม่ได้ เอกสารจึงไม่ถูกเปลี่ยนแปลง")); return; }
  size_t before = w.data.size();
  std::multimap<size_t, int> bySize;
  for (size_t n = 1; n < raw.objs.size(); n++) if (raw.objs[n].hasStream && raw.objs[n].stream.size() >= 16000) bySize.insert({raw.objs[n].stream.size(), (int)n});
  std::set<int> done;
  static const int DPI[3] = {220, 150, 100}, QUAL[3] = {85, 75, 62};
  ImgJob job{&raw, &bySize, &done, DPI[level], QUAL[level], 0};
  if (FPDF_DOCUMENT tmp = FPDF_LoadMemDocument(w.data.data(), (int)w.data.size(), nullptr)) {  // เปิดสำเนาเดียวกันเพื่อจับคู่รูปกับออบเจ็กต์ในไฟล์
    int n = FPDF_GetPageCount(tmp);
    for (int i = 0; i < n; i++) {
      if (FPDF_PAGE p = FPDF_LoadPage(tmp, i)) { CompressObjects(job, p, nullptr, FPDF_GetPageWidth(p) / 72.0, FPDF_GetPageHeight(p) / 72.0); FPDF_ClosePage(p); }
    }
    FPDF_CloseDocument(tmp);
  }
  Bytes out;
  if (!raw.Write(out, nullptr) || !ValidPdf(out, nullptr, A.pdf.Count())) { Error(T(L"ลดขนาดไฟล์ไม่สำเร็จ เอกสารไม่ถูกเปลี่ยนแปลง")); return; }
  if (out.size() >= before - before / 50) { Notify(std::wstring(T(L"ไฟล์นี้ลดขนาดเพิ่มได้ไม่มากแล้ว จึงไม่ได้เปลี่ยนแปลงเอกสาร")) + L"\n\n" + SizeText(before)); return; }
  size_t after = out.size();
  PushDocUndo();
  if (!ReloadDoc(std::move(out))) { Error(T(L"ลดขนาดไฟล์ไม่สำเร็จ เอกสารไม่ถูกเปลี่ยนแปลง")); return; }
  wchar_t pct[32]; swprintf(pct, 32, L"%d%%", (int)(100 - after * 100 / before));
  Notify(std::wstring(T(L"ลดขนาดไฟล์แล้ว")) + L"\n\n" + SizeText(before) + T(L"  เหลือ  ") + SizeText(after) + L"  (" + T(L"เล็กลง ") + pct + L")\n" +
         T(L"รูปที่บีบอัดใหม่: ") + std::to_wstring(job.changed) + L"\n\n" + T(L"กดบันทึกเพื่อเขียนลงไฟล์ หรือ Ctrl+Z เพื่อย้อนกลับ"));
}
// ---------- สร้างและแก้ bookmark ----------
static bool BmApply(const std::vector<BmItem>& v) {
  std::vector<post::Outline> items;
  for (auto& b : v) { post::Outline o; o.level = b.level; o.page = b.page; o.hasY = b.hasY; o.y = b.y; o.title = b.title; items.push_back(o); }
  if (!RewriteDoc([&](post::RawPdf& r) { r.SetOutlines(items); return true; })) return false;
  A.showSide = true; A.sideMode = 1; A.bmSel = -1;
  Layout(); Redraw();
  return true;
}
static std::wstring Trimmed(std::wstring s) {
  while (!s.empty() && iswspace(s.back())) s.pop_back();
  size_t i = 0; while (i < s.size() && iswspace(s[i])) i++;
  return s.substr(i);
}
static void BmAdd() {
  if (!A.bmLoaded) LoadBookmarks();
  std::wstring title = std::wstring(T(L"หน้า ")) + std::to_wstring(A.curPage + 1);
  if (!g_quiet && !InputBox(A.hwnd, T(L"เพิ่ม bookmark"), T(L"ชื่อหัวข้อ (ชี้ไปที่หน้าที่กำลังดูอยู่)"), title)) return;
  title = Trimmed(title);
  if (title.empty()) return;
  std::vector<BmItem> v = A.bms;
  BmItem it; it.title = title; it.page = A.curPage;
  size_t at = v.size();
  if (A.bmSel >= 0 && A.bmSel < (int)v.size()) {  // แทรกต่อจากหัวข้อที่คลิกขวา ในระดับเดียวกัน
    it.level = v[A.bmSel].level; at = A.bmSel + 1;
    while (at < v.size() && v[at].level > it.level) at++;
  }
  v.insert(v.begin() + at, it);
  if (BmApply(v)) Toast(T(L"เพิ่ม bookmark แล้ว (Ctrl+Z เพื่อยกเลิก)"));
}
static void BmRename() {
  if (A.bmSel < 0 || A.bmSel >= (int)A.bms.size()) return;
  std::wstring title = A.bms[A.bmSel].title;
  if (g_quiet) title += L" (renamed)";
  else if (!InputBox(A.hwnd, T(L"เปลี่ยนชื่อ bookmark"), T(L"ชื่อหัวข้อ"), title)) return;
  title = Trimmed(title);
  if (title.empty()) return;
  std::vector<BmItem> v = A.bms; v[A.bmSel].title = title;
  BmApply(v);
}
static void BmDelete() {
  if (A.bmSel < 0 || A.bmSel >= (int)A.bms.size()) return;
  std::vector<BmItem> v = A.bms;
  size_t end = A.bmSel + 1;
  while (end < v.size() && v[end].level > v[A.bmSel].level) end++;
  std::wstring q = std::wstring(T(L"ลบ bookmark นี้")) + (end - A.bmSel > 1 ? T(L" และหัวข้อย่อยทั้งหมด") : L"") + L"?\n\n" + v[A.bmSel].title;
  if (!Ask(q)) return;
  v.erase(v.begin() + A.bmSel, v.begin() + end);
  if (BmApply(v)) Toast(T(L"ลบ bookmark แล้ว (Ctrl+Z เพื่อยกเลิก)"));
}
// ---------- สร้างและลบลิงก์ ----------
static void CreateLinkAt(int page, double l, double b, double r, double t) {
  static int kind = 0;
  std::wstring pg = std::to_wstring(min(A.pdf.Count(), A.curPage + 2)), url = L"https://";
  std::vector<DlgField> f = {
    {DF_COMBO, T(L"ชนิดของลิงก์"), nullptr, &kind, {T(L"ไปที่หน้าในเอกสารนี้"), T(L"เปิดหน้าเว็บ")}},
    {DF_TEXT, T(L"ไปที่หน้า"), &pg}, {DF_TEXT, T(L"ที่อยู่เว็บ"), &url}};
  if (!FieldsDialog(T(L"สร้างลิงก์"), f)) return;
  std::string uri;
  if (kind == 0) {
    int n = _wtoi(pg.c_str());
    if (n < 1 || n > A.pdf.Count()) { Error(T(L"เลขหน้าไม่ถูกต้อง")); return; }
    uri = "wpdfgoto:" + std::to_string(n - 1);
  } else {
    url = Trimmed(url);
    if (url.empty() || url == L"https://") return;
    uri = Utf8(url);
  }
  PushDocUndo();
  FPDF_ANNOTATION an = FPDFPage_CreateAnnot(A.pdf.Page(page), FPDF_ANNOT_LINK);
  if (!an) { Error(T(L"สร้างลิงก์ไม่สำเร็จ")); return; }
  FS_RECTF rc{(float)l, (float)t, (float)r, (float)b};
  FPDFAnnot_SetRect(an, &rc);
  FPDFAnnot_SetBorder(an, 0, 0, 0);
  FPDFAnnot_SetURI(an, uri.c_str());
  FPDFPage_CloseAnnot(an);
  if (kind == 0) RewriteDoc([](post::RawPdf& raw) { raw.FixGotoLinks(); return true; }, false);   // เปลี่ยนเป็นลิงก์ไปหน้าในเอกสารจริง
  else { ClearCache(page); SetDirty(true); }
  Toast(T(L"สร้างลิงก์แล้ว (Ctrl+Z เพื่อยกเลิก)"));
}
static bool CtxLink(FS_RECTF* rect) {
  if (A.ctxPage < 0 || A.ctxPage >= A.pdf.Count()) return false;
  double x, y; DevToPage(A.ctxPage, A.ctxPt, x, y);
  FPDF_LINK link = FPDFLink_GetLinkAtPoint(A.pdf.Page(A.ctxPage), x, y);
  return link && FPDFLink_GetAnnotRect(link, rect);
}
static void RemoveCtxLink() {
  FS_RECTF lr;
  if (!CtxLink(&lr)) return;
  FPDF_PAGE p = A.pdf.Page(A.ctxPage);
  PushDocUndo();
  for (int i = FPDFPage_GetAnnotCount(p) - 1; i >= 0; i--) {
    bool hit = false;
    if (FPDF_ANNOTATION an = FPDFPage_GetAnnot(p, i)) {
      FS_RECTF r;
      hit = FPDFAnnot_GetSubtype(an) == FPDF_ANNOT_LINK && FPDFAnnot_GetRect(an, &r) && fabs(r.left - lr.left) < 0.5 && fabs(r.right - lr.right) < 0.5 && fabs(r.top - lr.top) < 0.5 && fabs(r.bottom - lr.bottom) < 0.5;
      FPDFPage_CloseAnnot(an);
    }
    if (hit) { FPDFPage_RemoveAnnot(p, i); break; }
  }
  ClearCache(A.ctxPage); SetDirty(true);
  Toast(T(L"ลบลิงก์แล้ว (Ctrl+Z เพื่อยกเลิก)"));
}
// ---------- ปกปิดข้อมูลถาวร (Redact) ----------
/** จบการลากกรอบของเครื่องมือปกปิดข้อมูลหรือเครื่องมือสร้างลิงก์ */
static void RectDone(POINT pt) {
  int page = A.rectPage;
  if (page < 0 || page >= A.pdf.Count()) return;
  RECT pr = PageRect(page);
  POINT a = A.dragStart, b = pt;
  a.x = min(max(a.x, pr.left), pr.right); a.y = min(max(a.y, pr.top), pr.bottom);
  b.x = min(max(b.x, pr.left), pr.right); b.y = min(max(b.y, pr.top), pr.bottom);
  if (abs(a.x - b.x) < S(4) || abs(a.y - b.y) < S(4)) { Redraw(); return; }
  double x0, y0, x1, y1; DevToPage(page, a, x0, y0); DevToPage(page, b, x1, y1);
  double l = min(x0, x1), r = max(x0, x1), bt = min(y0, y1), tp = max(y0, y1);
  if (A.tool == T_REDACT) { A.redacts.push_back(RedactMark{page, l, bt, r, tp}); Layout(); Redraw(); }
  else CreateLinkAt(page, l, bt, r, tp);
}
static void ApplyRedactions() {
  if (A.redacts.empty()) { Toast(T(L"ยังไม่มีส่วนที่ทำเครื่องหมายไว้ เลือกเครื่องมือปกปิดข้อมูลแล้วลากครอบส่วนที่ต้องการก่อน")); return; }
  std::set<int> pages;
  for (auto& m : A.redacts) pages.insert(m.page);
  std::wstring q = std::wstring(T(L"ปกปิดข้อมูลถาวรใน ")) + std::to_wstring(pages.size()) + T(L" หน้า?") + L"\n\n" +
                   T(L"หน้าที่มีการปกปิดจะถูกแปลงเป็นภาพ ข้อความ รูป comment และช่องฟอร์มเดิมของหน้านั้นจะถูกลบออกจากไฟล์จริง ไม่ใช่แค่ถูกบัง") + L"\n" +
                   T(L"ข้อความในหน้านั้นจะค้นหาหรือคัดลอกไม่ได้อีก");
  if (!g_quiet && MessageBoxW(A.hwnd, q.c_str(), APP, MB_YESNO | MB_ICONWARNING) != IDYES) return;
  WaitCursor wc;
  FormBlur();
  struct PageImg { int page; double w, h; int pw, ph; Bytes jpeg; };
  std::vector<PageImg> imgs;
  for (int pg : pages) {
    double w, h; A.pdf.PageSize(pg, w, h);
    int pw = max(1, (int)(w / 72 * 200)), ph = max(1, (int)(h / 72 * 200));
    while ((long long)pw * ph > 16000000LL) { pw = pw * 3 / 4; ph = ph * 3 / 4; }
    std::vector<BYTE> bits = RenderForPrint(pg, pw, ph, true, false, false);
    FPDF_PAGE p = A.pdf.Page(pg);
    for (auto& m : A.redacts) {
      if (m.page != pg) continue;
      int x0, y0, x1, y1;
      FPDF_PageToDevice(p, 0, 0, pw, ph, 0, m.l, m.t, &x0, &y0); FPDF_PageToDevice(p, 0, 0, pw, ph, 0, m.r, m.b, &x1, &y1);
      if (x0 > x1) std::swap(x0, x1);
      if (y0 > y1) std::swap(y0, y1);
      x0 = max(0, x0 - 1); y0 = max(0, y0 - 1); x1 = min(pw, x1 + 1); y1 = min(ph, y1 + 1);
      for (int y = y0; y < y1; y++) memset(&bits[((size_t)y * pw + x0) * 4], 0, (size_t)max(0, x1 - x0) * 4);
    }
    Bytes j = JpegFromBits(bits.data(), pw, ph, pw * 4, 4, pw, ph, 88);
    if (j.empty()) { Error(T(L"ปกปิดข้อมูลไม่สำเร็จ เอกสารไม่ถูกเปลี่ยนแปลง")); return; }
    imgs.push_back(PageImg{pg, w, h, pw, ph, std::move(j)});
  }
  std::vector<RedactMark> keep = A.redacts;
  bool ok = RewriteDoc([&](post::RawPdf& raw) {
    std::vector<int> pg = raw.Pages();
    for (auto& im : imgs) {
      if (im.page >= (int)pg.size()) return false;
      int pn = pg[im.page];
      // comment ลิงก์ และช่องฟอร์มของหน้านี้: ลบตัวออบเจ็กต์ทิ้ง เพื่อไม่ให้ข้อมูลเดิมค้างอยู่ในไฟล์
      std::string an = post::GetKey(raw.objs[pn].body, "/Annots");
      if (!an.empty() && an.find('[') == std::string::npos) { int ref = post::FirstRef(an); an = ref > 0 && ref < (int)raw.objs.size() ? std::string(raw.objs[ref].body.begin(), raw.objs[ref].body.end()) : std::string(); }
      Bytes ab(an.begin(), an.end()); size_t i = 0;
      if (post::Next(ab, i, ab.size()).kind == post::TK_AOPEN) {
        for (;;) {
          size_t va, vb;
          size_t save = i; post::Tok t = post::Next(ab, i, ab.size());
          if (t.kind == post::TK_END || t.kind == post::TK_ACLOSE) break;
          i = save;
          if (!post::SkipValue(ab, i, ab.size(), va, vb)) break;
          Bytes el(ab.begin() + va, ab.begin() + vb); size_t k = 0;
          post::Tok a1 = post::Next(el, k, el.size()), a2 = post::Next(el, k, el.size()), a3 = post::Next(el, k, el.size());
          if (post::IsInt(el, a1) && post::IsInt(el, a2) && post::Is(el, a3, "R")) {
            int n = (int)post::Int(el, a1);
            if (n > 0 && n < (int)raw.objs.size() && n != pn) { raw.objs[n].body = Bytes{'n', 'u', 'l', 'l'}; raw.objs[n].hasStream = false; raw.objs[n].stream.clear(); }
          }
        }
      }
      int img = raw.Add("<< /Type /XObject /Subtype /Image /Width " + std::to_string(im.pw) + " /Height " + std::to_string(im.ph) + " /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /DCTDecode >>");
      raw.objs[img].hasStream = true; raw.objs[img].stream = im.jpeg;
      char cs[120]; snprintf(cs, sizeof cs, "q %.3f 0 0 %.3f 0 0 cm /Im0 Do Q", im.w, im.h);
      int cont = raw.Add("<< >>");
      raw.objs[cont].hasStream = true; raw.objs[cont].stream.assign(cs, cs + strlen(cs));
      char box[80]; snprintf(box, sizeof box, "[0 0 %.3f %.3f]", im.w, im.h);
      Bytes& body = raw.objs[pn].body;
      post::SetKey(body, "/Contents", raw.Ref(cont));
      post::SetKey(body, "/Resources", "<< /XObject << /Im0 " + raw.Ref(img) + " >> >>");
      post::SetKey(body, "/MediaBox", box); post::SetKey(body, "/CropBox", box); post::SetKey(body, "/Rotate", "0");
      for (const char* k : {"/Annots", "/StructParents", "/Thumb", "/PieceInfo", "/Group", "/B", "/Metadata", "/AA", "/TrimBox", "/BleedBox", "/ArtBox"}) post::SetKey(body, k, "");
    }
    // โครงสร้างแท็กของเอกสารเก็บข้อความของหน้าไว้อีกชุดหนึ่ง จึงต้องเอาออกด้วย
    post::SetKey(raw.objs[raw.root].body, "/StructTreeRoot", ""); post::SetKey(raw.objs[raw.root].body, "/MarkInfo", "");
    return true;
  });
  if (!ok) { A.redacts = keep; Redraw(); return; }
  A.tool = T_SELECT; Layout(); Redraw();
  Notify(T(L"ปกปิดข้อมูลแล้ว ข้อมูลเดิมใต้แถบดำถูกลบออกจากเอกสาร\n\nกดบันทึกเพื่อเขียนลงไฟล์ (แนะนำให้ใช้ บันทึกเป็น เพื่อเก็บไฟล์ต้นฉบับไว้)"));
}
// ---------- เปรียบเทียบสองไฟล์ ----------
struct MemFile { const Bytes* data; };
static int MemFileRead(void* param, unsigned long pos, unsigned char* buf, unsigned long size) {
  const Bytes& d = *((MemFile*)param)->data;
  if (pos + size > d.size()) return 0;
  memcpy(buf, d.data() + pos, size);
  return 1;
}
/** เพิ่มหน้าใหม่ที่มีภาพ JPEG เต็มหน้าลงในเอกสาร d; คืนหน้าที่ยังเปิดอยู่ ผู้เรียกต้อง GenerateContent และปิดเอง */
static FPDF_PAGE AddJpegPage(FPDF_DOCUMENT d, int index, double wpt, double hpt, const Bytes& jpeg) {
  FPDF_PAGE page = FPDFPage_New(d, index, wpt, hpt);
  if (!page) return nullptr;
  FPDF_PAGEOBJECT img = FPDFPageObj_NewImageObj(d);
  MemFile mf{&jpeg};
  FPDF_FILEACCESS fa{}; fa.m_FileLen = (unsigned long)jpeg.size(); fa.m_GetBlock = MemFileRead; fa.m_Param = &mf;
  FPDFImageObj_LoadJpegFileInline(&page, 1, img, &fa);
  FPDFImageObj_SetMatrix(img, wpt, 0, 0, hpt, 0, 0);
  FPDFPage_InsertObject(page, img);
  return page;
}
static std::vector<BYTE> RenderGray(PdfDoc& d, int page, int w, int h) {
  std::vector<BYTE> bits((size_t)w * h * 4), gray((size_t)w * h, 255);
  FPDF_BITMAP fb = FPDFBitmap_CreateEx(w, h, FPDFBitmap_BGRx, bits.data(), w * 4);
  FPDFBitmap_FillRect(fb, 0, 0, w, h, 0xFFFFFFFF);
  if (FPDF_PAGE p = d.Page(page)) {
    FPDF_RenderPageBitmap(fb, p, 0, 0, w, h, 0, FPDF_ANNOT);
    if (d.form) FPDF_FFLDraw(d.form, fb, p, 0, 0, w, h, 0, FPDF_ANNOT);
  }
  FPDFBitmap_Destroy(fb);
  for (size_t i = 0; i < gray.size(); i++) gray[i] = (BYTE)((bits[i * 4] * 11 + bits[i * 4 + 1] * 59 + bits[i * 4 + 2] * 30) / 100);
  return gray;
}
static void CompareDocs() {
  std::wstring path = g_testCompare;
  if (path.empty()) { auto f = OpenDialog(T(L"เลือกไฟล์ PDF ที่จะเปรียบเทียบกับเอกสารนี้"), F_PDF, false); if (f.empty()) return; path = f[0]; }
  Bytes b;
  if (!ReadFileBytes(path, b)) { Error(T(L"เปิดไฟล์ไม่ได้:\n") + path); return; }
  PdfDoc other; std::string pw;
  while (!other.Load(std::move(b), pw.empty() ? nullptr : pw.c_str())) {
    if (FPDF_GetLastError() != FPDF_ERR_PASSWORD || g_quiet) { Error(T(L"ไฟล์นี้ไม่ใช่ PDF ที่ถูกต้อง หรือไฟล์เสียหาย:\n") + path); return; }
    std::wstring in;
    if (!InputBox(A.hwnd, T(L"ไฟล์นี้มีรหัสผ่าน"), T(L"กรอกรหัสผ่านเพื่อเปิดเอกสาร"), in, false, true)) return;
    pw = Utf8(in);
  }
  WaitCursor wc;
  const double dpi = 110, k = dpi / 72.0;
  const int gap = 26, head = 44, block = 6;
  int na = A.pdf.Count(), nb = other.Count(), n = max(na, nb), diffPages = 0;
  std::wstring nameA = A.title, nameB = BaseName(path);
  FPDF_DOCUMENT out = FPDF_CreateNewDocument();
  LOGFONTW keepFont = A.textFont;
  LOGFONTW lf{}; lf.lfWeight = FW_BOLD; lf.lfCharSet = DEFAULT_CHARSET; lstrcpyW(lf.lfFaceName, L"Tahoma");
  for (int i = 0; i < n; i++) {
    double wa = 0, ha = 0, wb = 0, hb = 0;
    if (i < na) A.pdf.PageSize(i, wa, ha);
    if (i < nb) other.PageSize(i, wb, hb);
    int pw1 = max(1, (int)(max(wa, wb) * k)), ph1 = max(1, (int)(max(ha, hb) * k));
    if ((long long)pw1 * ph1 > 12000000LL) { FPDF_CloseDocument(out); A.textFont = keepFont; Error(T(L"หน้าเอกสารใหญ่เกินกว่าจะเปรียบเทียบได้")); return; }
    std::vector<BYTE> ga((size_t)pw1 * ph1, 255), gb((size_t)pw1 * ph1, 255);
    auto place = [&](PdfDoc& d, double w, double h, std::vector<BYTE>& dst) {
      int rw = max(1, (int)(w * k)), rh = max(1, (int)(h * k));
      std::vector<BYTE> g = RenderGray(d, i, rw, rh);
      for (int y = 0; y < min(rh, ph1); y++) memcpy(&dst[(size_t)y * pw1], &g[(size_t)y * rw], min(rw, pw1));
    };
    if (i < na) place(A.pdf, wa, ha, ga);
    if (i < nb) place(other, wb, hb, gb);
    // เทียบทีละบล็อกเล็ก ๆ: บล็อกที่มีจุดต่างกันชัดเจนถือว่าต่าง
    int bw = (pw1 + block - 1) / block, bh = (ph1 + block - 1) / block, flagged = 0;
    std::vector<char> diff((size_t)bw * bh, 0);
    bool whole = i >= na || i >= nb;   // อีกไฟล์ไม่มีหน้านี้
    for (int y = 0; y < ph1 && !whole; y++) for (int x = 0; x < pw1; x++) if (abs((int)ga[(size_t)y * pw1 + x] - (int)gb[(size_t)y * pw1 + x]) > 56) diff[(size_t)(y / block) * bw + x / block] = 1;
    if (whole) std::fill(diff.begin(), diff.end(), 1);
    for (char c : diff) flagged += c;
    if (flagged) diffPages++;
    int W = pw1 * 2 + gap * 3, H = ph1 + head + gap;
    std::vector<BYTE> img((size_t)W * H * 3, 255);
    for (int side = 0; side < 2; side++) {
      const std::vector<BYTE>& g = side ? gb : ga;
      int ox = gap + side * (pw1 + gap), oy = head;
      bool missing = side ? i >= nb : i >= na;
      for (int y = 0; y < ph1; y++) for (int x = 0; x < pw1; x++) {
        BYTE v = g[(size_t)y * pw1 + x]; BYTE* px = &img[((size_t)(oy + y) * W + ox + x) * 3];
        bool edge = x == 0 || y == 0 || x == pw1 - 1 || y == ph1 - 1;
        if (edge) { px[0] = px[1] = px[2] = 150; }
        else if (missing) { px[0] = px[1] = px[2] = 232; }
        else if (diff[(size_t)(y / block) * bw + x / block]) { px[0] = px[1] = (BYTE)(v * 6 / 10); px[2] = (BYTE)(255 - (255 - v) / 2); }   // ระบายแดงส่วนที่ต่าง
        else { px[0] = px[1] = px[2] = v; }
      }
    }
    Bytes jpg = JpegFromBits(img.data(), W, H, W * 3, 3, W, H, 82);
    double Wpt = W / k, Hpt = H / k;
    FPDF_PAGE page = jpg.empty() ? nullptr : AddJpegPage(out, i, Wpt, Hpt, jpg);
    if (!page) { FPDF_CloseDocument(out); A.textFont = keepFont; Error(T(L"เปรียบเทียบไม่สำเร็จ")); return; }
    A.textFont = lf;
    for (int side = 0; side < 2; side++) {  // หัวของแต่ละฝั่ง: ชื่อไฟล์และเลขหน้า
      bool missing = side ? i >= nb : i >= na;
      std::wstring label = (side ? nameB : nameA) + L"   " + (missing ? std::wstring(T(L"(ไม่มีหน้านี้)")) : std::wstring(T(L"หน้า ")) + std::to_wstring(i + 1));
      if (FPDF_PAGEOBJECT t = MakeTextPath(label, 10, flagged ? RGB(190, 30, 30) : RGB(60, 60, 60), 0)) {
        float l, bt, r, tp; FPDFPageObj_GetBounds(t, &l, &bt, &r, &tp);
        FPDFPageObj_Transform(t, 1, 0, 0, 1, (gap + side * (pw1 + gap)) / k - l, Hpt - (head - 14) / k - bt);
        FPDFPage_InsertObject(page, t);
      }
    }
    A.textFont = keepFont;
    FPDFPage_GenerateContent(page);
    FPDF_ClosePage(page);
    if (i % 16 == 15) other.ClosePages();
  }
  other.Close();
  OpenNewDoc(out, std::wstring(T(L"เปรียบเทียบ ")) + Stem(nameA) + L" - " + Stem(nameB));
  std::wstring msg = diffPages ? std::wstring(T(L"พบความแตกต่าง ")) + std::to_wstring(diffPages) + T(L" หน้า จากทั้งหมด ") + std::to_wstring(n) + T(L" หน้า") + L"\n" + T(L"ส่วนที่ต่างกันถูกระบายสีแดง ซ้ายคือเอกสารที่เปิดอยู่ ขวาคือไฟล์ที่เลือก")
                              : std::wstring(T(L"ไม่พบความแตกต่าง ทั้งสองไฟล์แสดงผลเหมือนกันทุกหน้า"));
  if (na != nb) msg += std::wstring(L"\n") + T(L"จำนวนหน้าไม่เท่ากัน: ") + std::to_wstring(na) + L" / " + std::to_wstring(nb);
  Notify(msg);
}

// ---------- เมนูคลิกขวาบนหน้าเอกสาร ----------
static void PageContextMenu(POINT pt) {
  int page = PageAt(pt);
  A.ctxPt = pt; A.ctxPage = page;
  bool sel = A.selPage >= 0 && A.selA >= 0 && A.selB >= 0 && A.selA != A.selB, obj = (A.selIdx >= 0 && A.selIdx < (int)A.added.size()) || (A.hasBox && A.tool == T_EDIT);
  bool edit = !A.locked && !A.fullscreen;
  HMENU m = CreatePopupMenu();
  if (A.fullscreen) {
    MAdd(m, C_PREV, T(L"หน้าก่อนหน้า")); MAdd(m, C_NEXT, T(L"หน้าถัดไป")); MAdd(m, 0, 0);
    MAdd(m, C_FULLSCREEN, T(L"ออกจากโหมดเต็มจอ\tEsc"));
    TrackMenu(m, RECT{pt.x, pt.y, pt.x, pt.y});
    return;
  }
  if (sel) { MAdd(m, C_COPY, T(L"คัดลอกข้อความ\tCtrl+C")); if (edit) MAdd(m, C_HL_SEL, T(L"ไฮไลต์ข้อความที่เลือก")); MAdd(m, 0, 0); }
  if (obj && edit) { MAdd(m, C_DEL_SEL, T(L"ลบสิ่งที่เลือก\tDelete")); MAdd(m, 0, 0); }
  if (edit && page >= 0) {
    MAdd(m, C_CTX_NOTE, T(L"เพิ่มโน้ตตรงนี้")); MAdd(m, C_CTX_TEXT, T(L"เพิ่มข้อความตรงนี้")); MAdd(m, C_T_EDIT, T(L"แก้ไขข้อความและรูปภาพ"), A.tool == T_EDIT);
    MAdd(m, 0, 0);
  }
  if (edit && page >= 0) {
    FS_RECTF lr;
    if (CtxLink(&lr)) MAdd(m, C_LINK_DEL, T(L"ลบลิงก์นี้"));
    MAdd(m, C_T_LINK, T(L"สร้างลิงก์ (ลากครอบพื้นที่)"), A.tool == T_LINK); MAdd(m, C_T_REDACT, T(L"ทำเครื่องหมายปกปิดข้อมูล"), A.tool == T_REDACT);
    if (!A.redacts.empty()) { MAdd(m, C_REDACT_APPLY, T(L"ปกปิดถาวรตามที่ทำเครื่องหมาย")); MAdd(m, C_REDACT_CLEAR, T(L"ล้างเครื่องหมายปกปิด")); }
    MAdd(m, 0, 0);
  }
  MAdd(m, C_ZOOMIN, T(L"ขยาย\tCtrl++")); MAdd(m, C_ZOOMOUT, T(L"ย่อ\tCtrl+-"));
  MAdd(m, C_FITW, T(L"พอดีความกว้าง"), A.zoomMode == ZM_WIDTH); MAdd(m, C_FITP, T(L"พอดีทั้งหน้า"), A.zoomMode == ZM_PAGE);
  MAdd(m, 0, 0);
  if (edit) { MAdd(m, C_ROTATE, T(L"หมุนหน้านี้")); MAdd(m, C_ORGANIZE, T(L"จัดการหน้าแบบกริด")); MAdd(m, 0, 0); }
  MAdd(m, C_FIND, T(L"ค้นหา…\tCtrl+F")); MAdd(m, C_PRINT, T(L"พิมพ์…\tCtrl+P"));
  MAdd(m, 0, 0);
  MAdd(m, C_FULLSCREEN, T(L"โหมดเต็มจอ\tF11")); MAdd(m, C_PROPS, T(L"คุณสมบัติเอกสาร…\tCtrl+D"));
  TrackMenu(m, RECT{pt.x, pt.y, pt.x, pt.y});
}

// ---------- commands ----------
static void SetTool(Tool t) { FormBlur(); if (t != T_SELECT) A.organize = false; A.tool = t; A.hasBox = false; A.selIdx = -1; A.selPage = A.selA = A.selB = -1; Layout(); UpdatePages(true); Layout(); Redraw(); }

static void Command(int cmd, int arg) {
  bool has = A.pdf.IsOpen();
  int page = arg >= 0 ? arg : A.curPage;
  static const int needDoc[] = { C_SAVE, C_SAVEAS, C_PRINT, C_PREV, C_NEXT, C_ZOOMIN, C_ZOOMOUT, C_ZOOM_MENU, C_FITW, C_FITP, C_Z50, C_Z75, C_Z100, C_Z125, C_Z150, C_Z200, C_Z300, C_Z400,
    C_FIND, C_FIND_NEXT, C_FIND_PREV, C_COPY, C_UNDO, C_THUMBS, C_T_SELECT, C_T_TEXT, C_T_INK, C_T_HIGHLIGHT, C_T_IMAGE, C_T_SIGN, C_ROTATE, C_ROTATE_ALL, C_DELETE, C_EXTRACT, C_INSERT,
    C_MOVEUP, C_MOVEDOWN, C_SPLIT, C_PDF2JPG, C_PDF2TXT, C_PDF2WORD, C_PAGENUM, C_WATERMARK, C_UNLOCK, C_CROP, C_HEADFOOT, C_T_REDACT, C_REDACT_APPLY, C_COMPARE, C_COMPRESS, C_PROTECT, C_BM_ADD, C_BM_RENAME, C_BM_DELETE, C_T_LINK };
  if (!has) for (int c : needDoc) if (c == cmd) return;
  if (has && A.locked && IsEditCmd(cmd)) { Toast(T(L"เอกสารนี้ถูกเซ็นแบบดิจิทัล จึงแก้ไขไม่ได้")); return; }
  if (has && OrgCommand(cmd)) return;   // มุมมองกริด: คำสั่งหมุน ลบ แยก ย้าย ทำกับหน้าที่เลือก
  if (A.te.on) {  // กำลังพิมพ์ข้อความ: คำสั่งปรับรูปแบบมีผลกับกล่องพิมพ์ทันที คำสั่งอื่นจะวางข้อความลงหน้าก่อน
    if (IsStyleCmd(cmd)) {
      if (cmd >= C_COLOR0 && cmd <= C_COLOR5) { A.colorIdx = cmd - C_COLOR0; A.te.color = PALETTE[A.colorIdx]; }
      else if (cmd == C_THIN) A.fontSize = max(6.0, A.fontSize - 1);
      else if (cmd == C_THICK) A.fontSize = min(96.0, A.fontSize + 1);
      else if (cmd == C_BOLD) A.textFont.lfWeight = A.textFont.lfWeight >= FW_BOLD ? FW_NORMAL : FW_BOLD;
      else if (cmd == C_ITALIC) A.textFont.lfItalic = !A.textFont.lfItalic;
      else if (cmd >= C_ALIGN0 && cmd <= C_ALIGN3) A.textAlign = cmd - C_ALIGN0;
      StyleTextEdit(); SetFocus(A.hText); Layout(); Redraw();
      return;
    }
    EndTextEdit(true);
  }
  switch (cmd) {
    case C_OPEN: {
      auto f = OpenDialog(T(L"เปิดไฟล์ PDF"), F_PDF, false);
      if (f.empty()) break;
      OpenPath(f[0]);
      break;
    }
    case C_NEWWIN: Spawn(L"--new"); break;
    case C_CLOSETAB: CloseTab(TabIndex()); break;
    case C_NEXTTAB: SwitchTab((TabIndex() + 1) % (int)g_tabs.size()); break;
    case C_EXIT: SendMessageW(A.hwnd, WM_CLOSE, 0, 0); break;
    case C_SAVE: Save(); break;
    case C_SAVEAS: SaveAs(); break;
    case C_PRINT: Print(); break;
    case C_CREATE_MENU:
      Popup(BtnRect(C_CREATE_MENU), {{C_IMG2PDF, T(L"สร้าง PDF จากรูปภาพ…")}, {C_OFFICE2PDF, T(L"สร้าง PDF จากไฟล์ Office…")}, {0, nullptr}, {C_MERGE, T(L"รวมไฟล์เป็น PDF เดียว…")}});
      break;
    case C_PREV: StepRow(-1); break;
    case C_NEXT: StepRow(1); break;
    case C_ZOOMIN: SetZoom(ZM_CUSTOM, min(A.scale * 1.2, PctScale(800))); break;
    case C_ZOOMOUT: SetZoom(ZM_CUSTOM, max(A.scale / 1.2, PctScale(10))); break;
    case C_FITW: SetZoom(ZM_WIDTH); break;
    case C_FITP: SetZoom(ZM_PAGE); break;
    case C_Z50: SetZoom(ZM_CUSTOM, PctScale(50)); break;
    case C_Z75: SetZoom(ZM_CUSTOM, PctScale(75)); break;
    case C_Z100: SetZoom(ZM_CUSTOM, PctScale(100)); break;
    case C_Z125: SetZoom(ZM_CUSTOM, PctScale(125)); break;
    case C_Z150: SetZoom(ZM_CUSTOM, PctScale(150)); break;
    case C_Z200: SetZoom(ZM_CUSTOM, PctScale(200)); break;
    case C_Z300: SetZoom(ZM_CUSTOM, PctScale(300)); break;
    case C_Z400: SetZoom(ZM_CUSTOM, PctScale(400)); break;
    case C_ZOOM_MENU:
      Popup(BtnRect(C_ZOOM_MENU), {{C_FITW, T(L"พอดีความกว้าง")}, {C_FITP, T(L"พอดีทั้งหน้า")}, {0, nullptr}, {C_Z50, L"50%"}, {C_Z75, L"75%"}, {C_Z100, L"100%"}, {C_Z125, L"125%"}, {C_Z150, L"150%"}, {C_Z200, L"200%"}, {C_Z300, L"300%"}, {C_Z400, L"400%"}}, 2);
      break;
    case C_FIND: SetFocus(A.hFind); SendMessageW(A.hFind, EM_SETSEL, 0, -1); break;
    case C_MENU: ShowMainMenu(); break;
    case C_OFFICE_ADDIN: ToggleOfficeAddin(); break;
    case C_SIGINFO: ShowSignatures(); break;
    case C_ORGANIZE: if (A.fullscreen) ToggleFullscreen(); SetOrganize(!A.organize); break;
    case C_FULLSCREEN: ToggleFullscreen(); break;
    case C_PROPS: ShowProperties(); break;
    case C_HL_SEL: FinishHighlight(); break;
    case C_DEL_SEL: DeleteSelected(); break;
    case C_CTX_NOTE: case C_CTX_TEXT:  // เพิ่มโน้ตหรือข้อความ ณ จุดที่คลิกขวา
      if (A.ctxPage >= 0 && A.ctxPage < A.pdf.Count()) {
        A.organize = false; A.tool = cmd == C_CTX_NOTE ? T_NOTE : T_TEXT; A.hasBox = false; A.selIdx = -1;
        Layout(); UpdatePages(true); Layout();
        double x, y; DevToPage(A.ctxPage, A.ctxPt, x, y);
        StartTextEdit(A.ctxPage, x, y, L"", -1, cmd == C_CTX_NOTE);
      }
      break;
    case C_T_EDIT: SetTool(A.tool == T_EDIT ? T_SELECT : T_EDIT); break;
    case C_T_NOTE: SetTool(A.tool == T_NOTE ? T_SELECT : T_NOTE); break;
    case C_T_HAND: SetTool(A.tool == T_HAND ? T_SELECT : T_HAND); break;
    case C_STAMP: StampMenu(); break;
    case C_BOLD: A.textFont.lfWeight = A.textFont.lfWeight >= FW_BOLD ? FW_NORMAL : FW_BOLD; Layout(); Redraw(); break;
    case C_ITALIC: A.textFont.lfItalic = !A.textFont.lfItalic; Layout(); Redraw(); break;
    case C_ALIGN0: case C_ALIGN1: case C_ALIGN2: case C_ALIGN3: A.textAlign = cmd - C_ALIGN0; Layout(); Redraw(); break;
    case C_FONT: {  // กล่องเลือกฟอนต์มาตรฐานของ Windows: แสดงฟอนต์ทั้งหมดที่ติดตั้งในเครื่อง
      LOGFONTW lf = A.textFont; lf.lfHeight = -MulDiv((int)A.fontSize, g_dpi, 72);
      CHOOSEFONTW cf{}; cf.lStructSize = sizeof cf; cf.hwndOwner = A.hwnd; cf.lpLogFont = &lf;
      cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_SCALABLEONLY | CF_NOVERTFONTS | CF_NOSCRIPTSEL;
      if (!g_quiet && ChooseFontW(&cf)) {
        A.textFont = lf; A.textFont.lfCharSet = DEFAULT_CHARSET;
        if (cf.iPointSize >= 60) A.fontSize = min(96.0, cf.iPointSize / 10.0);
        Layout(); Redraw();
      }
      break;
    }
    case C_VIEW_MENU: { HMENU m = CreatePopupMenu(); FillViewMenu(m); TrackMenu(m, BtnRect(C_VIEW_MENU), 1); break; }
    case C_PANE_CLOSE: A.showPane = false; if (A.tool == T_EDIT) { A.tool = T_SELECT; A.hasBox = false; A.selIdx = -1; } Relayout(); break;
    case C_V_SINGLE: SetViewMode(1, false); break;
    case C_V_TWO: SetViewMode(2, false); break;
    case C_V_BOOK: SetViewMode(2, true); break;
    case C_V_SCROLL: A.continuous = !A.continuous; PutSetting(L"Continuous", A.continuous); Relayout(); break;
    case C_LANG_EN: case C_LANG_SYS: case C_LANG_TH: A.langSet = cmd - C_LANG_EN; PutSetting(L"Lang", A.langSet); ApplyLang(); break;
    case C_THEME_SYS: case C_THEME_LIGHT: case C_THEME_DARK: A.themeSet = cmd - C_THEME_SYS; PutSetting(L"Theme", A.themeSet); ApplyTheme(); break;
    case C_THEME_TOGGLE: A.themeSet = g_dark ? 1 : 2; PutSetting(L"Theme", A.themeSet); ApplyTheme(); break;
    case C_FIND_NEXT: RunSearch(true); break;
    case C_FIND_PREV: RunSearch(false); break;
    case C_COPY: CopySelection(); break;
    case C_UNDO: if (A.tool == T_REDACT && !A.redacts.empty()) { A.redacts.pop_back(); Layout(); Redraw(); break; } Undo(); break;
    case C_THUMBS: case C_BOOKMARKS: {  // แผงด้านขวา: กดปุ่มของแผงที่เปิดอยู่ = ปิด, กดอีกปุ่ม = สลับแผง
      int mode = cmd == C_BOOKMARKS ? 1 : 0;
      if (A.showSide && A.sideMode == mode) A.showSide = false; else { A.showSide = true; A.sideMode = mode; }
      A.sideScroll = 0;
      Layout(); UpdatePages(true); Layout(); Redraw();
      break;
    }
    case C_TAB_TOOLS: case C_TAB_SIGN: case C_TAB_COMMENT: case C_TAB_CONVERT: case C_TAB_NOTES: {
      int t = cmd == C_TAB_TOOLS ? 0 : cmd == C_TAB_COMMENT ? 1 : cmd == C_TAB_CONVERT ? 2 : cmd == C_TAB_SIGN ? 3 : 4;
      if (A.showPane && A.paneTab == t) A.showPane = false; else { A.showPane = true; A.paneTab = t; A.paneScroll = 0; }
      // แท็บ Edit = โหมดแก้ไข: เข้าแท็บแล้วกรอบขึ้นและลากได้ทันที, ออกจากแท็บ (หรือปิดแผง) = ออกจากโหมดแก้ไข
      {
        bool inEdit = A.showPane && A.paneTab == 1 && has && !A.locked;
        if (inEdit && A.tool != T_EDIT) { A.organize = false; A.tool = T_EDIT; A.hasBox = false; A.selIdx = -1; A.selPage = -1; }
        else if (!inEdit && A.tool == T_EDIT) { A.tool = T_SELECT; A.hasBox = false; A.selIdx = -1; }
      }
      Layout(); UpdatePages(true); Layout(); Redraw();
      break;
    }
    case C_T_SELECT: case C_DONE: SetTool(T_SELECT); break;
    case C_T_TEXT: SetTool(A.tool == T_TEXT ? T_SELECT : T_TEXT); break;
    case C_T_INK: SetTool(A.tool == T_INK ? T_SELECT : T_INK); break;
    case C_T_HIGHLIGHT: SetTool(A.tool == T_HIGHLIGHT ? T_SELECT : T_HIGHLIGHT); break;
    case C_T_IMAGE: SetTool(T_SELECT); InsertImage(); break;
    case C_T_SIGN: SetTool(T_SELECT); InsertSignature(); break;
    case C_THIN: if (A.tool == T_TEXT) A.fontSize = max(6.0, A.fontSize - 2); else A.thick = max(0.5, A.thick - 0.5); Layout(); Redraw(); break;
    case C_THICK: if (A.tool == T_TEXT) A.fontSize = min(96.0, A.fontSize + 2); else A.thick = min(20.0, A.thick + 0.5); Layout(); Redraw(); break;
    case C_ROTATE: RotatePages(page, page); break;
    case C_ROTATE_ALL: RotatePages(0, A.pdf.Count() - 1); break;
    case C_DELETE: DeletePage(page); break;
    case C_EXTRACT: ExtractPage(page); break;
    case C_INSERT: InsertFiles(page); break;
    case C_MOVEUP: MovePage(page, -1); break;
    case C_MOVEDOWN: MovePage(page, 1); break;
    case C_MERGE: {
      auto f = OpenDialog(T(L"เลือกไฟล์ที่จะรวม (เลือกได้หลายไฟล์)"), F_ANY, true);
      if (f.empty()) break;
      std::sort(f.begin(), f.end());
      if (has) f.insert(f.begin(), L"");   // เอกสารที่เปิดอยู่เป็นลำดับแรก (เอาออกได้ในรายการ)
      if (MergeDialog(f)) BuildFromFiles(f, true, T(L"ไฟล์ที่รวมแล้ว"));
      break;
    }
    case C_IMG2PDF: { auto f = OpenDialog(T(L"เลือกรูปภาพ (เลือกได้หลายรูป)"), F_IMG, true); if (!f.empty()) BuildFromFiles(f, false, Stem(f[0])); break; }
    case C_OFFICE2PDF: { auto f = OpenDialog(T(L"เลือกไฟล์ Office"), F_OFFICE, true); if (!f.empty()) BuildFromFiles(f, false, Stem(f[0])); break; }
    case C_SPLIT: SplitDoc(); break;
    case C_PDF2JPG: PdfToJpg(); break;
    case C_PDF2TXT: PdfToText(); break;
    case C_PDF2WORD: PdfToWord(); break;
    case C_PAGENUM: AddPageNumbers(); break;
    case C_CROP: CropPages(); break;
    case C_HEADFOOT: AddHeaderFooter(); break;
    case C_PREFS: ShowPreferences(); break;
    case C_PROTECT: ProtectDoc(); break;
    case C_COMPRESS: CompressDoc(); break;
    case C_COMPARE: CompareDocs(); break;
    case C_BM_ADD: BmAdd(); break;
    case C_BM_RENAME: BmRename(); break;
    case C_BM_DELETE: BmDelete(); break;
    case C_LINK_DEL: RemoveCtxLink(); break;
    case C_T_REDACT: SetTool(A.tool == T_REDACT ? T_SELECT : T_REDACT); if (A.tool == T_REDACT) Toast(T(L"ลากครอบส่วนที่ต้องการปกปิด แล้วกด ปกปิดถาวร ในแผงเครื่องมือ")); break;
    case C_T_LINK: SetTool(A.tool == T_LINK ? T_SELECT : T_LINK); if (A.tool == T_LINK) Toast(T(L"ลากครอบพื้นที่ที่จะให้เป็นลิงก์")); break;
    case C_REDACT_APPLY: ApplyRedactions(); break;
    case C_REDACT_CLEAR: A.redacts.clear(); Layout(); Redraw(); break;
    case C_WATERMARK: AddWatermark(); break;
    case C_UNLOCK: A.removeSecurity = true; A.protectPw.clear(); SetDirty(true); Toast(T(L"จะเอารหัสผ่านและข้อจำกัดออกเมื่อบันทึกไฟล์ (ใช้ “บันทึกเป็น…”)")); break;
    case C_DEFAULT_APP: RegisterDefaultApp(); break;
    case C_PRINTER: TogglePrinter(); break;
    case C_CTXMENU: ToggleContextMenu(); break;
    case C_ABOUT: ShowAbout(); break;
    case C_UPDATE: CheckForUpdates(true); break;
    default:
      if (cmd >= C_COLOR0 && cmd <= C_COLOR5) { A.colorIdx = cmd - C_COLOR0; Layout(); Redraw(); }
      else if (cmd >= C_RECENT && cmd < C_RECENT + 10) { int i = cmd - C_RECENT; if (i < (int)g_recent.size()) { std::wstring p = g_recent[i]; OpenPath(p); } }
      else if (cmd >= C_STAMPSEL && cmd < C_STAMPSEL + 200) { if (A.locked) Toast(T(L"เอกสารนี้ถูกเซ็นแบบดิจิทัล จึงแก้ไขไม่ได้")); else PlaceStamp((cmd - C_STAMPSEL) % 100, cmd - C_STAMPSEL >= 100); }
      else if (cmd >= C_NOTEGO && cmd < C_NOTEGO + 1000) {  // คลิก comment ในรายการ: ไปยังหน้านั้นและเลื่อนให้เห็นตำแหน่ง
        int i = cmd - C_NOTEGO;
        if (i < (int)A.noteList.size()) {
          NoteBox n = A.noteList[i];
          GoPage(n.page);
          if (A.continuous) { double wp, hp; A.pdf.PageSize(n.page, wp, hp); ScrollTo(A.scrollX, A.top[n.page] + (int)((hp - n.t) * A.scale) - (A.rcView.bottom - A.rcView.top) / 3); }
        }
      }
      else if (cmd >= C_TABSEL && cmd < C_TABCLOSE) SwitchTab(cmd - C_TABSEL);
      else if (cmd >= C_TABCLOSE && cmd < C_CLOSETAB) CloseTab(cmd - C_TABCLOSE);
  }
}

// ---------- input ----------
static int BtnAt(POINT pt) {
  for (int i = (int)A.btns.size() - 1; i >= 0; i--) {
    const Btn& b = A.btns[i];
    if (!b.cmd || b.disabled || !PtInRect(&b.rc, pt)) continue;
    if (b.zone == 1 && !PtInRect(&A.rcPaneBody, pt)) continue;
    return i;
  }
  return -1;
}
// ---------- ลิงก์ใน PDF (สารบัญ, การอ้างอิงข้ามหน้า, ลิงก์เว็บ) ----------
struct LinkHit { bool ok = false; int page = -1; bool hasY = false; double y = 0; std::wstring uri; };
/** ลิงก์ที่อยู่ใต้เมาส์: ปลายทางเป็นหน้าในเอกสาร (page) หรือที่อยู่เว็บ (uri) */
static LinkHit LinkAt(int page, POINT pt) {
  LinkHit h;
  if (page < 0 || !A.pdf.IsOpen()) return h;
  double x, y; DevToPage(page, pt, x, y);
  FPDF_LINK link = FPDFLink_GetLinkAtPoint(A.pdf.Page(page), x, y);
  if (!link) return h;
  FPDF_DEST dest = FPDFLink_GetDest(A.pdf.doc, link);
  if (!dest) {
    FPDF_ACTION act = FPDFLink_GetAction(link);
    unsigned long type = act ? FPDFAction_GetType(act) : 0;
    if (type == PDFACTION_GOTO) dest = FPDFAction_GetDest(A.pdf.doc, act);
    else if (type == PDFACTION_URI) {
      unsigned long n = FPDFAction_GetURIPath(A.pdf.doc, act, nullptr, 0);
      if (n > 1) {
        std::string u(n, 0);
        FPDFAction_GetURIPath(A.pdf.doc, act, &u[0], n);
        u.resize(strlen(u.c_str()));
        int wl = MultiByteToWideChar(CP_UTF8, 0, u.c_str(), (int)u.size(), nullptr, 0);
        h.uri.assign(wl, 0);
        if (wl) MultiByteToWideChar(CP_UTF8, 0, u.c_str(), (int)u.size(), &h.uri[0], wl);
        h.ok = !h.uri.empty();
        if (h.uri.rfind(L"wpdfgoto:", 0) == 0) { h.page = _wtoi(h.uri.c_str() + 9); h.uri.clear(); h.ok = h.page >= 0 && h.page < A.pdf.Count(); }   // ลิงก์ไปหน้าที่เพิ่งสร้างและยังไม่ได้เขียนไฟล์ใหม่
      }
      return h;
    }
  }
  if (!dest) return h;
  int p = FPDFDest_GetDestPageIndex(A.pdf.doc, dest);
  if (p < 0 || p >= A.pdf.Count()) return h;
  h.ok = true; h.page = p;
  FPDF_BOOL hx = 0, hy = 0, hz = 0; FS_FLOAT fx = 0, fy = 0, fz = 0;
  if (FPDFDest_GetLocationInPage(dest, &hx, &hy, &hz, &fx, &fy, &fz) && hy) { h.hasY = true; h.y = fy; }
  return h;
}
/** ไปยังปลายทางของลิงก์. ลิงก์เว็บจะถามก่อนเปิด และเปิดเฉพาะ http, https, mailto */
static void FollowLink(const LinkHit& h) {
  if (!h.ok) return;
  if (!h.uri.empty()) {
    std::wstring low = h.uri; CharLowerBuffW(&low[0], (DWORD)low.size());
    bool web = low.rfind(L"http://", 0) == 0 || low.rfind(L"https://", 0) == 0 || low.rfind(L"mailto:", 0) == 0;
    if (!web) { Toast(T(L"ลิงก์ชนิดนี้ไม่รองรับ")); return; }
    if (g_quiet) { A.toast = L"LINK " + h.uri; return; }
    if (!g_askLinks || MessageBoxW(A.hwnd, (std::wstring(T(L"เปิดลิงก์นี้ในเบราว์เซอร์หรือไม่?")) + L"\n\n" + h.uri).c_str(), APP, MB_YESNO | MB_ICONQUESTION) == IDYES)
      ShellExecuteW(A.hwnd, L"open", h.uri.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return;
  }
  A.navBack.push_back({A.curPage, A.scrollY});
  if (A.navBack.size() > 100) A.navBack.erase(A.navBack.begin());
  GoPage(h.page);
  if (A.continuous && h.hasY) {  // เลื่อนให้ตำแหน่งปลายทางอยู่ใกล้ขอบบนของจอ
    double wpt, hpt; A.pdf.PageSize(h.page, wpt, hpt);
    ScrollTo(A.scrollX, A.top[h.page] + (int)((hpt - h.y) * A.scale) - S(16));
  }
  Toast(T(L"กด Alt+ลูกศรซ้าย เพื่อกลับไปตำแหน่งเดิม"));
}
static bool NavBack() {
  if (!A.pdf.IsOpen() || A.navBack.empty()) return false;
  auto b = A.navBack.back(); A.navBack.pop_back();
  GoPage(b.first);
  if (A.continuous) ScrollTo(A.scrollX, b.second);
  return true;
}
static int CharAt(int page, POINT pt) {
  FPDF_TEXTPAGE tp = A.pdf.Text(page);
  if (!tp) return -1;
  double x, y; DevToPage(page, pt, x, y);
  return FPDFText_GetCharIndexAtPos(tp, x, y, 10, 10);
}
static RECT HandleRect(const RECT& r) { return RECT{r.right - 4, r.bottom - 4, r.right + S(12), r.bottom + S(12)}; }

static bool IsStyleCmd(int cmd) { return (cmd >= C_COLOR0 && cmd <= C_COLOR5) || cmd == C_THIN || cmd == C_THICK || cmd == C_BOLD || cmd == C_ITALIC || (cmd >= C_ALIGN0 && cmd <= C_ALIGN3); }
static void OnLDown(POINT pt) {
  if (A.te.on) {  // กำลังพิมพ์ข้อความอยู่: คลิกที่อื่นคือจบการพิมพ์ ยกเว้นปุ่มปรับสี ขนาด ตัวหนา ตัวเอียง
    int hit = BtnAt(pt);
    if (hit < 0 || !IsStyleCmd(A.btns[hit].cmd)) EndTextEdit(true);
  }
  SetFocus(A.hwnd);
  SetCapture(A.hwnd);
  KillTimer(A.hwnd, 3); A.tipOn = false;
  if (A.organize && A.pdf.IsOpen() && A.sbV.Hit(pt)) { A.drag = D_ORGSB; A.orgScroll = A.sbV.Begin(pt); Redraw(); return; }
  if (A.sbV.Hit(pt)) { A.drag = D_SBV; ScrollTo(A.scrollX, A.sbV.Begin(pt)); return; }
  if (A.sbH.Hit(pt)) { A.drag = D_SBH; ScrollTo(A.sbH.Begin(pt), A.scrollY); return; }
  if (A.rcSide.right > A.rcSide.left && A.sbS.Hit(pt)) { A.drag = D_SBS; A.sideScroll = A.sbS.Begin(pt); SyncScroll(); Redraw(); return; }
  if (A.showPane && A.sbP.Hit(pt)) { A.drag = D_SBP; A.paneScroll = A.sbP.Begin(pt); Layout(); Redraw(); return; }
  int b = BtnAt(pt);
  if (b >= 0) { A.down = b; Redraw(); return; }
  if (A.pdf.IsOpen() && PtInRect(&A.rcPageBox, pt)) {  // คลิกช่องเลขหน้า: เปิดกล่องพิมพ์พร้อมเลือกเลขเดิมทั้งหมด
    ReleaseCapture();
    A.pageEditing = true;
    SetWindowTextW(A.hPage, std::to_wstring(A.curPage + 1).c_str());
    Layout();
    SetFocus(A.hPage);
    SendMessageW(A.hPage, EM_SETSEL, 0, -1);
    Redraw();
    return;
  }
  if (PtInRect(&A.rcZoom, pt)) {
    RECT tr = A.rcZTrack; InflateRect(&tr, S(6), 0);
    if (PtInRect(&tr, pt)) { A.drag = D_ZOOM; ZoomFromSlider(pt); }
    return;
  }
  if (!A.pdf.IsOpen() || PtInRect(&A.rcFloat, pt)) return;
  if (PtInRect(&A.rcSide, pt)) {
    if (A.sideMode == 1) { ReleaseCapture(); BookmarkClick(pt); return; }
    for (int i = 0; i < (int)A.thTop.size(); i++) {
      int y = A.rcSide.top + A.thTop[i] - A.sideScroll;
      if (pt.y >= y && pt.y <= y + A.thH[i] + S(20)) { GoPage(i); break; }
    }
    return;
  }
  if (!PtInRect(&A.rcView, pt)) return;
  if (A.fullscreen) { ReleaseCapture(); if (g_fsClick) StepRow(1); return; }   // เต็มจอ: คลิกเพื่อไปหน้าถัดไป
  if (A.organize) { OrgDown(pt); return; }
  int page = PageAt(pt);
  A.dragStart = A.dragNow = pt;
  if (FormDown(page, pt)) return;   // คลิกช่องฟอร์ม: กรอกได้ทันที
  if (A.tool == T_REDACT || A.tool == T_LINK) { if (page >= 0) { A.drag = D_RECT; A.rectPage = page; } return; }   // ลากกรอบสี่เหลี่ยมบนหน้า
  if (A.tool == T_HAND) { A.drag = D_PAN; A.panX = A.scrollX; A.panY = A.scrollY; return; }   // เครื่องมือมือ: ลากเพื่อเลื่อนหน้า
  if (A.tool == T_SELECT || A.tool == T_NOTE) {  // คลิกที่ comment: เมนูอ่านและลบ
    if (const NoteBox* nb = NoteAt(page, pt)) {
      NoteBox n = *nb;
      ReleaseCapture();
      HMENU m = CreatePopupMenu();
      std::wstring head = (n.author.empty() ? std::wstring(T(L"(ไม่ระบุชื่อ)")) : n.author) + (n.date.empty() ? L"" : L"   " + n.date);
      AppendMenuW(m, MF_STRING | MF_GRAYED, 0, head.c_str());
      std::wstring body = n.text.size() > 90 ? n.text.substr(0, 90) + L"…" : n.text;
      for (auto& c : body) if (c == L'\n' || c == L'\r' || c == L'\t') c = L' ';
      if (!body.empty()) AppendMenuW(m, MF_STRING | MF_GRAYED, 0, body.c_str());
      AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
      AppendMenuW(m, MF_STRING, 1, T(L"อ่านข้อความเต็ม"));
      AppendMenuW(m, MF_STRING | (A.locked ? MF_GRAYED : 0), 2, T(L"ลบ comment นี้"));
      POINT sp = pt; ClientToScreen(A.hwnd, &sp);
      int cmd = g_quiet ? 0 : TrackPopupMenu(m, TPM_RETURNCMD, sp.x, sp.y, 0, A.hwnd, nullptr);
      DestroyMenu(m);
      if (cmd == 1) MessageBoxW(A.hwnd, (head + L"\n" + NoteKind(n.subtype) + L"\n\n" + n.text).c_str(), APP, MB_OK | MB_ICONINFORMATION);
      if (cmd == 2) DeleteNote(n.page, n.index);
      return;
    }
  }
  if (A.tool == T_SELECT || A.tool == T_EDIT) {
    if (A.selIdx >= 0 && A.selIdx < (int)A.added.size()) {
      RECT r = SelRect(), hr = HandleRect(r);
      if (PtInRect(&hr, pt)) { A.drag = D_RESIZE; A.dragRect = r; return; }
      InflateRect(&r, 4, 4);
      if (PtInRect(&r, pt)) { A.drag = D_MOVE; A.dragRect = SelRect(); return; }
    }
    for (int i = (int)A.added.size() - 1; i >= 0; i--) {
      if (A.added[i].fixed) continue;   // แผ่นปิดทับ: เลือกไม่ได้
      RECT r = ObjRect(A.added[i]); InflateRect(&r, 4, 4);
      if (PtInRect(&r, pt)) { A.hasBox = false; A.selIdx = i; A.drag = D_MOVE; A.dragRect = ObjRect(A.added[i]); A.selPage = -1; Redraw(); return; }
    }
    A.selIdx = -1;
    if (A.tool == T_EDIT) {  // เครื่องมือแก้ไข: กดที่ข้อความหรือรูปเดิมของ PDF แล้วลากได้ทันที ไม่ต้องคลิกเลือกก่อน
      if (A.hasBox) {  // ลากจุดจับมุมขวาล่างของสิ่งที่เลือกอยู่: ยกขึ้นมาแล้วย่อขยาย
        RECT r = DevRect(A.selBoxPage, A.selBox.l, A.selBox.b, A.selBox.r, A.selBox.t), hr = HandleRect(r);
        if (PtInRect(&hr, pt)) {
          int idx = LiftBox(A.selBoxPage, A.selBox);
          A.hasBox = false;
          if (idx >= 0) { A.selIdx = idx; A.drag = D_RESIZE; A.dragRect = SelRect(); }
          return;
        }
      }
      A.hasBox = false;
      if (page >= 0) {
        if (const ObjBox* b = ObjectAt(page, pt)) {  // ยังไม่แตะเนื้อหา: จะยกขึ้นมาเมื่อเริ่มลากจริง
          A.selBox = *b; A.selBoxPage = page; A.hasBox = true;
          A.drag = D_BOXMOVE; A.dragRect = DevRect(page, b->l, b->b, b->r, b->t);
        }
      }
      A.selPage = -1; Redraw();
      return;
    }
  }
  if (page < 0) { A.selPage = -1; Redraw(); return; }
  if (A.tool == T_TEXT || A.tool == T_NOTE) {  // เปิดกล่องพิมพ์ตรงจุดที่คลิก
    ReleaseCapture();
    double x, y; DevToPage(page, pt, x, y);
    StartTextEdit(page, x, y, L"", -1, A.tool == T_NOTE);
    return;
  }
  if (A.tool == T_INK) { A.drag = D_INK; A.inkPage = page; A.ink.assign(1, pt); return; }
  A.drag = D_SELECT; A.selPage = page; A.selA = A.selB = CharAt(page, pt);
  Redraw();
}
static void OnMove(POINT pt) {
  switch (A.drag) {
    case D_SBV: ScrollTo(A.scrollX, A.sbV.Track(pt)); return;
    case D_SBH: ScrollTo(A.sbH.Track(pt), A.scrollY); return;
    case D_SBS: A.sideScroll = A.sbS.Track(pt); SyncScroll(); Redraw(); return;
    case D_SBP: A.paneScroll = A.sbP.Track(pt); Layout(); Redraw(); return;
    case D_ZOOM: ZoomFromSlider(pt); return;
    case D_PAN: ScrollTo(A.panX - (pt.x - A.dragStart.x), A.panY - (pt.y - A.dragStart.y)); return;
    case D_ORGDRAG: OrgMove(pt); return;
    case D_FORM: FormMouse(pt, false); return;
    case D_RECT: A.dragNow = pt; Redraw(); return;
    case D_ORGSB: A.orgScroll = A.sbV.Track(pt); Redraw(); return;
    case D_BOXMOVE: {  // เริ่มลากวัตถุเดิมของ PDF: ยกขึ้นมาเป็นวัตถุที่ย้ายได้ แล้วลากต่อแบบปกติ
      if (abs(pt.x - A.dragStart.x) + abs(pt.y - A.dragStart.y) < S(4)) return;
      int idx = LiftBox(A.selBoxPage, A.selBox);
      A.hasBox = false;
      if (idx < 0) { A.drag = D_NONE; return; }
      A.selIdx = idx; A.drag = D_MOVE;
      RECT r = SelRect(); OffsetRect(&r, pt.x - A.dragStart.x, pt.y - A.dragStart.y);
      A.dragRect = r; A.dragNow = pt; Redraw();
      return;
    }
    case D_INK: {
      RECT r = PageRect(A.inkPage);
      pt.x = min(max(pt.x, r.left), r.right); pt.y = min(max(pt.y, r.top), r.bottom);
      POINT l = A.ink.back();
      if (abs(pt.x - l.x) + abs(pt.y - l.y) >= 2) { A.ink.push_back(pt); Redraw(); }
      return;
    }
    case D_SELECT: {
      int c = CharAt(A.selPage, pt);
      if (c >= 0) { if (A.selA < 0) A.selA = c; A.selB = c; Redraw(); }
      return;
    }
    case D_MOVE: case D_RESIZE: {
      RECT r = SelRect();
      if (A.drag == D_MOVE) OffsetRect(&r, pt.x - A.dragStart.x, pt.y - A.dragStart.y);
      else {
        double k = max(0.05, (double)(pt.x - r.left) / max(1L, r.right - r.left));
        r.right = r.left + (int)((r.right - r.left) * k); r.bottom = r.top + (int)((r.bottom - r.top) * k);
      }
      A.dragRect = r; A.dragNow = pt; Redraw();
      return;
    }
    default: break;
  }
  if (A.down >= 0 && A.down < (int)A.btns.size() && A.btns[A.down].cmd >= C_TABSEL && A.btns[A.down].cmd < C_TABCLOSE && g_tabs.size() > 1) {  // ลากแท็บเพื่อเรียงลำดับ
    int from = A.btns[A.down].cmd - C_TABSEL;
    for (auto& b : A.btns) {
      if (b.cmd < C_TABSEL || b.cmd >= C_TABCLOSE || b.cmd - C_TABSEL == from) continue;
      int mid = (b.rc.left + b.rc.right) / 2, to = b.cmd - C_TABSEL;
      if ((to > from && pt.x > mid) || (to < from && pt.x < mid)) {
        App* moved = g_tabs[from]; g_tabs.erase(g_tabs.begin() + from); g_tabs.insert(g_tabs.begin() + to, moved);
        Layout();
        for (int i = 0; i < (int)A.btns.size(); i++) if (A.btns[i].cmd == C_TABSEL + to) A.down = i;
        Redraw();
        break;
      }
    }
    return;
  }
  {  // comment ใต้เมาส์
    std::wstring tip;
    if (A.pdf.IsOpen() && !A.organize && PtInRect(&A.rcView, pt) && !PtInRect(&A.rcFloat, pt) && !PtInRect(&A.rcZoom, pt)) {
      if (const NoteBox* n = NoteAt(PageAt(pt), pt)) {
        tip = (n->author.empty() ? std::wstring(T(L"(ไม่ระบุชื่อ)")) : n->author) + (n->date.empty() ? L"" : L"   " + n->date);
        if (!n->text.empty()) tip += L"\n" + (n->text.size() > 600 ? n->text.substr(0, 600) + L"…" : n->text);
      }
    }
    if (tip != A.noteTip || (!tip.empty() && (abs(pt.x - A.noteTipAt.x) > S(24) || abs(pt.y - A.noteTipAt.y) > S(24)))) { A.noteTip = tip; A.noteTipAt = pt; Redraw(); }
  }
  int h = BtnAt(pt);
  bool sv = A.sbV.Hit(pt), sh = A.sbH.Hit(pt), ss = A.sbS.Hit(pt), sp = A.sbP.Hit(pt);
  if (h != A.hot || sv != A.sbV.hot || sh != A.sbH.hot || ss != A.sbS.hot || sp != A.sbP.hot) {
    if (h != A.hot) { A.tipOn = false; KillTimer(A.hwnd, 3); if (h >= 0) SetTimer(A.hwnd, 3, 450, nullptr); }
    A.hot = h; A.sbV.hot = sv; A.sbH.hot = sh; A.sbS.hot = ss; A.sbP.hot = sp; Redraw();
  }
  TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, A.hwnd, 0}; TrackMouseEvent(&t);
}
static void OnLUp(POINT pt) {
  ReleaseCapture();
  Drag d = A.drag; A.drag = D_NONE;
  struct LiftDone { ~LiftDone() { A.liftSeq = 0; } } liftDone;   // จบการลาก: การกระทำถัดไปเป็นรายการเลิกทำใหม่
  A.sbV.drag = A.sbH.drag = A.sbS.drag = A.sbP.drag = false;
  if (d == D_ORGDRAG) { OrgUp(pt); return; }
  if (d == D_ORGSB) return;
  if (d == D_FORM) { FormMouse(pt, true); return; }
  if (d == D_RECT) { RectDone(pt); return; }
  if (d == D_PAN) {  // คลิกโดยไม่ลากด้วยเครื่องมือมือ: ตามลิงก์ได้เหมือนเครื่องมือเลือก
    if (abs(pt.x - A.dragStart.x) + abs(pt.y - A.dragStart.y) < 4) { LinkHit lk = LinkAt(PageAt(pt), pt); if (lk.ok) FollowLink(lk); }
    return;
  }
  if (A.down >= 0) {
    int b = A.down; A.down = -1; Redraw();
    if (BtnAt(pt) == b) Command(A.btns[b].cmd);
    return;
  }
  if (d == D_INK) { FinishInk(); return; }
  if (d == D_SELECT) {
    if (A.selA == A.selB && abs(pt.x - A.dragStart.x) + abs(pt.y - A.dragStart.y) < 4) {
      A.selPage = A.selA = A.selB = -1;
      if (A.tool == T_SELECT) { LinkHit lk = LinkAt(PageAt(pt), pt); if (lk.ok) { FollowLink(lk); return; } }   // คลิกโดยไม่ลาก บนลิงก์: ไปยังปลายทาง
    }
    else if (A.tool == T_HIGHLIGHT) FinishHighlight();
    Redraw();
    return;
  }
  if ((d == D_MOVE || d == D_RESIZE) && A.selIdx >= 0) {
    Added a = A.added[A.selIdx];   // ย้ายหรือย่อขยายทุกชิ้นในกลุ่มเดียวกัน (เช่น ทุกท่อนของข้อความหนึ่งบรรทัด)
    RECT r0 = SelRect();
    if (d == D_MOVE) {
      double x0, y0, x1, y1; DevToPage(a.page, A.dragStart, x0, y0); DevToPage(a.page, pt, x1, y1);
      if (fabs(x1 - x0) + fabs(y1 - y0) > 0.5) {
        for (auto& m : A.added) if (m.group == a.group && m.page == a.page) FPDFPageObj_Transform(m.obj, 1, 0, 0, 1, x1 - x0, y1 - y0);
        UndoOp op; op.type = 1; op.seq = A.liftSeq ? A.liftSeq : ActionSeq(); op.group = a.group; op.page = a.page;   // ย้อนกลับ = เลื่อนกลับเท่าเดิม
        op.m[4] = -(x1 - x0); op.m[5] = -(y1 - y0);
        A.undo.push_back(op);
        PageChanged(a.page);
      }
    } else {
      double k = (double)(A.dragRect.right - A.dragRect.left) / max(1L, r0.right - r0.left), ax, ay;
      DevToPage(a.page, POINT{r0.left, r0.top}, ax, ay);
      if (fabs(k - 1) > 0.01) {
        for (auto& m : A.added) if (m.group == a.group && m.page == a.page) {
          FPDFPageObj_Transform(m.obj, k, 0, 0, k, ax * (1 - k), ay * (1 - k));
          if (m.isText) { m.size *= k; m.wrap *= k; m.ox *= k; m.oy *= k; }   // ข้อความที่ถูกย่อขยาย: จำขนาดใหม่ไว้ใช้ตอนกลับมาแก้
        }
        UndoOp op; op.type = 1; op.seq = A.liftSeq ? A.liftSeq : ActionSeq(); op.group = a.group; op.page = a.page;   // ย้อนกลับ = ย่อขยายกลับรอบจุดเดิม
        op.m[0] = op.m[3] = 1 / k; op.m[4] = ax * (1 - 1 / k); op.m[5] = ay * (1 - 1 / k);
        A.undo.push_back(op);
        PageChanged(a.page);
      }
    }
    Redraw();
  }
}
static void OnRUp(POINT pt) {
  if (A.pdf.IsOpen() && A.organize && PtInRect(&A.rcView, pt)) {  // คลิกขวาในกริด Organize Pages: เมนูคำสั่งของหน้าที่เลือก
    int i = OrgHit(pt);
    if (i >= 0 && !A.orgSel.count(i)) { A.orgSel.clear(); A.orgSel.insert(i); A.orgAnchor = i; A.curPage = i; }   // คลิกขวานอกสิ่งที่เลือก: เลือกหน้านั้นแทน
    Layout(); Redraw(); UpdateWindow(A.hwnd);
    bool none = A.orgSel.empty();
    HMENU m = CreatePopupMenu();
    if (!none) {
      MAdd(m, C_ROTATE, T(L"หมุนขวา 90°")); MAdd(m, C_ROTATE_L, T(L"หมุนซ้าย 90°")); MAdd(m, 0, 0);
      MAdd(m, C_DELETE, T(L"ลบหน้าที่เลือก")); MAdd(m, C_EXTRACT, T(L"แยกหน้าที่เลือกเป็นไฟล์ใหม่…")); MAdd(m, 0, 0);
      MAdd(m, C_MOVEUP, T(L"ย้ายหน้าที่เลือกไปข้างหน้า")); MAdd(m, C_MOVEDOWN, T(L"ย้ายหน้าที่เลือกไปข้างหลัง")); MAdd(m, 0, 0);
    }
    MAdd(m, C_INSERT, T(L"แทรกไฟล์ต่อจากตรงนี้…")); MAdd(m, C_SELECTALL, T(L"เลือกทุกหน้า\tCtrl+A"));
    TrackMenu(m, RECT{pt.x, pt.y, pt.x, pt.y});
    return;
  }
  if (A.pdf.IsOpen() && PtInRect(&A.rcView, pt) && !PtInRect(&A.rcFloat, pt) && !A.te.on) { PageContextMenu(pt); return; }   // คลิกขวาบนพื้นที่เอกสาร
  if (A.pdf.IsOpen() && PtInRect(&A.rcSide, pt) && A.sideMode == 1 && A.rcSide.right > A.rcSide.left) {  // คลิกขวาในแผง Bookmarks: เพิ่ม เปลี่ยนชื่อ ลบ
    std::vector<int> rows = BmRows();
    int top = A.rcSide.top + S(46), i = pt.y >= top ? (pt.y - top + A.sideScroll) / S(30) : -1;
    A.bmSel = i >= 0 && i < (int)rows.size() ? rows[i] : -1;
    HMENU m = CreatePopupMenu();
    MAdd(m, C_BM_ADD, T(L"เพิ่ม bookmark ของหน้าที่กำลังดู"));
    if (A.bmSel >= 0) { MAdd(m, C_BM_RENAME, T(L"เปลี่ยนชื่อ…")); MAdd(m, C_BM_DELETE, T(L"ลบ bookmark นี้")); }
    TrackMenu(m, RECT{pt.x, pt.y, pt.x, pt.y});
    return;
  }
  if (!A.pdf.IsOpen() || !PtInRect(&A.rcSide, pt) || A.sideMode != 0) return;
  for (int i = 0; i < (int)A.thTop.size(); i++) {
    int y = A.rcSide.top + A.thTop[i] - A.sideScroll;
    if (pt.y < y || pt.y > y + A.thH[i] + S(20)) continue;
    GoPage(i);
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, C_ROTATE, T(L"หมุนหน้า 90°"));
    AppendMenuW(m, MF_STRING | (i == 0 ? MF_GRAYED : 0), C_MOVEUP, T(L"ย้ายขึ้น"));
    AppendMenuW(m, MF_STRING | (i == A.pdf.Count() - 1 ? MF_GRAYED : 0), C_MOVEDOWN, T(L"ย้ายลง"));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, C_EXTRACT, T(L"แยกหน้านี้เป็นไฟล์ใหม่…"));
    AppendMenuW(m, MF_STRING, C_INSERT, T(L"แทรกไฟล์ต่อจากหน้านี้…"));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, C_DELETE, T(L"ลบหน้า"));
    POINT sp = pt; ClientToScreen(A.hwnd, &sp);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD, sp.x, sp.y, 0, A.hwnd, nullptr);
    DestroyMenu(m);
    if (cmd) Command(cmd, i);
    return;
  }
}
static void OnWheel(int delta, bool ctrl, POINT pt) {
  if (ctrl) { Command(delta > 0 ? C_ZOOMIN : C_ZOOMOUT); return; }
  if (A.organize && A.pdf.IsOpen() && PtInRect(&A.rcView, pt)) { A.orgScroll += -delta * S(140) / WHEEL_DELTA; Redraw(); return; }
  int step = -delta * S(120) / WHEEL_DELTA;
  if (PtInRect(&A.rcSide, pt)) { A.sideScroll += step; SyncScroll(); Redraw(); }
  else if (PtInRect(&A.rcPane, pt)) { A.paneScroll += step; SyncScroll(); Layout(); Redraw(); }
  else {
    int maxY = max(0, A.docH - (int)(A.rcView.bottom - A.rcView.top));
    if (!A.continuous && A.pdf.IsOpen()) {  // โหมดไม่เลื่อน: สุดขอบแล้วพลิกไปหน้าถัดไป/ก่อนหน้า
      if (step > 0 && A.scrollY >= maxY) { StepRow(1); return; }
      if (step < 0 && A.scrollY <= 0) { if (StepRow(-1)) ScrollTo(A.scrollX, A.docH); return; }
    }
    ScrollTo(A.scrollX, A.scrollY + step);
  }
}
static bool OnKey(WPARAM k) {
  bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
  int vh = A.rcView.bottom - A.rcView.top;
  if (k == VK_F11) { Command(C_FULLSCREEN); return true; }
  if (A.fullscreen && k == VK_ESCAPE) { Command(C_FULLSCREEN); return true; }
  if (A.organize && A.pdf.IsOpen()) {  // ปุ่มลัดของมุมมองกริด
    if (k == VK_ESCAPE) { SetOrganize(false); return true; }
    if (k == VK_DELETE) { Command(C_DELETE); return true; }
    if (ctrl && k == 'A') { Command(C_SELECTALL); return true; }
    if (k == VK_NEXT || k == VK_SPACE) { Command(C_NEXT); return true; }
    if (k == VK_PRIOR) { Command(C_PREV); return true; }
    if (k == VK_DOWN || k == VK_UP) { A.orgScroll += (k == VK_DOWN ? 1 : -1) * S(80); Redraw(); return true; }
  }
  if (ctrl) {
    switch (k) {
      case 'O': Command(C_OPEN); return true;
      case 'N': Command(C_NEWWIN); return true;
      case 'W': Command(C_CLOSETAB); return true;
      case VK_TAB: Command(C_NEXTTAB); return true;
      case 'S': Command(shift ? C_SAVEAS : C_SAVE); return true;
      case 'P': Command(C_PRINT); return true;
      case 'F': Command(C_FIND); return true;
      case 'L': Command(C_FULLSCREEN); return true;
      case 'D': Command(C_PROPS); return true;
      case 'K': Command(C_PREFS); return true;
      case 'C': Command(C_COPY); return true;
      case 'Z': Command(C_UNDO); return true;
      case VK_OEM_PLUS: case VK_ADD: Command(C_ZOOMIN); return true;
      case VK_OEM_MINUS: case VK_SUBTRACT: Command(C_ZOOMOUT); return true;
      case '0': Command(C_FITW); return true;
      case VK_HOME: GoPage(0); return true;
      case VK_END: GoPage(A.pdf.Count() - 1); return true;
    }
    return false;
  }
  if (!A.continuous && A.pdf.IsOpen()) {  // โหมดไม่เลื่อน: พลิกหน้าเมื่อสุดขอบ
    bool atEnd = A.scrollY >= max(0, A.docH - vh), atStart = A.scrollY <= 0, noH = A.docW <= A.rcView.right - A.rcView.left;
    if ((k == VK_NEXT || k == VK_SPACE || k == VK_DOWN) && atEnd) { StepRow(1); return true; }
    if ((k == VK_PRIOR || k == VK_UP) && atStart) { if (StepRow(-1)) ScrollTo(A.scrollX, A.docH); return true; }
    if (k == VK_RIGHT && noH) { StepRow(1); return true; }
    if (k == VK_LEFT && noH) { StepRow(-1); return true; }
  }
  switch (k) {
    case VK_NEXT: case VK_SPACE: ScrollTo(A.scrollX, A.scrollY + vh - S(40)); return true;
    case VK_PRIOR: ScrollTo(A.scrollX, A.scrollY - vh + S(40)); return true;
    case VK_DOWN: ScrollTo(A.scrollX, A.scrollY + S(60)); return true;
    case VK_UP: ScrollTo(A.scrollX, A.scrollY - S(60)); return true;
    case VK_RIGHT: ScrollTo(A.scrollX + S(60), A.scrollY); return true;
    case VK_LEFT: ScrollTo(A.scrollX - S(60), A.scrollY); return true;
    case VK_HOME: ScrollTo(A.scrollX, 0); return true;
    case VK_END: ScrollTo(A.scrollX, A.docH); return true;
    case VK_DELETE: DeleteSelected(); return true;
    case VK_ESCAPE: if (A.tool != T_SELECT) SetTool(T_SELECT); else { A.selIdx = -1; A.selPage = -1; Redraw(); } return true;
    case VK_F3: Command(shift ? C_FIND_PREV : C_FIND_NEXT); return true;
  }
  return false;
}

/** เปลี่ยน DPI ของ UI ทั้งหมด (ฟอนต์และทุกขนาดที่ผ่าน S()) */
static void SetDpi(int dpi) {
  if (dpi <= 0 || dpi == g_dpi) return;
  double k = (double)dpi / g_dpi;
  g_dpi = dpi;
  InitFonts();
  if (A.zoomMode == ZM_CUSTOM) A.scale *= k;  // คงเปอร์เซ็นต์ซูมเดิมไว้
  if (A.hPage) SendMessageW(A.hPage, WM_SETFONT, (WPARAM)g_font, TRUE);
  if (A.hFind) SendMessageW(A.hFind, WM_SETFONT, (WPARAM)g_font, TRUE);
}
static int WindowDpi(HWND h) {
  typedef UINT(WINAPI* Fn)(HWND);
  Fn f = (Fn)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");  // Windows 10 1607 ขึ้นไป
  return f ? (int)f(h) : g_dpi;
}

// ---------- กล่องพิมพ์ข้อความ: Esc ยกเลิก, Ctrl+Enter ยืนยัน, ล้อเมาส์เลื่อนหน้าเอกสาร ----------
static WNDPROC g_oldText = nullptr;
static LRESULT CALLBACK TextProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_KEYDOWN && w == VK_ESCAPE) { EndTextEdit(false); return 0; }
  if (m == WM_KEYDOWN && w == VK_RETURN && GetKeyState(VK_CONTROL) < 0) { EndTextEdit(true); return 0; }
  if (m == WM_CHAR && (w == VK_ESCAPE || w == 10)) return 0;
  if (m == WM_MOUSEWHEEL) return SendMessageW(A.hwnd, m, w, l);
  return CallWindowProcW(g_oldText, h, m, w, l);
}

// ---------- dropdown เลือกฟอนต์แบบ Word: รายการฟอนต์ที่ติดตั้งในเครื่อง พิมพ์เพื่อกรองได้ ----------
static std::vector<std::wstring>& InstalledFonts() {
  static std::vector<std::wstring> fonts;
  if (!fonts.empty()) return fonts;
  LOGFONTW lf{}; lf.lfCharSet = DEFAULT_CHARSET;
  HDC dc = GetDC(nullptr);
  EnumFontFamiliesExW(dc, &lf, FontListProc, (LPARAM)&fonts, 0);
  ReleaseDC(nullptr, dc);
  std::sort(fonts.begin(), fonts.end(), [](const std::wstring& a, const std::wstring& b) { return lstrcmpiW(a.c_str(), b.c_str()) < 0; });
  fonts.erase(std::unique(fonts.begin(), fonts.end()), fonts.end());
  return fonts;
}
/** เติมรายการเฉพาะฟอนต์ที่ชื่อมีคำที่พิมพ์ (ไม่สนตัวพิมพ์เล็กใหญ่); filter ว่าง = ทั้งหมด */
static void FillFontBox(const std::wstring& filter) {
  std::wstring f = filter; CharLowerBuffW(&f[0], (DWORD)f.size());
  SendMessageW(A.hFontBox, WM_SETREDRAW, FALSE, 0);
  SendMessageW(A.hFontBox, CB_RESETCONTENT, 0, 0);
  for (auto& name : InstalledFonts()) {
    std::wstring low = name; CharLowerBuffW(&low[0], (DWORD)low.size());
    if (f.empty() || low.find(f) != std::wstring::npos) SendMessageW(A.hFontBox, CB_ADDSTRING, 0, (LPARAM)name.c_str());
  }
  SendMessageW(A.hFontBox, WM_SETREDRAW, TRUE, 0);
}
static void ApplyFontName(const std::wstring& name) {
  if (name.empty() || name.size() >= LF_FACESIZE) return;
  lstrcpyW(A.textFont.lfFaceName, name.c_str());
  if (A.te.on) { StyleTextEdit(); SetFocus(A.hText); } else SetFocus(A.hwnd);
  Layout(); Redraw();
}
static void OnFontBox(int code) {
  static bool busy = false;
  if (busy) return;
  if (code == CBN_EDITCHANGE) {  // พิมพ์ค้นหา: กรองรายการแล้วกางออก โดยคงข้อความที่พิมพ์ไว้
    wchar_t t[LF_FACESIZE * 2] = L""; GetWindowTextW(A.hFontBox, t, LF_FACESIZE * 2);
    busy = true;
    FillFontBox(t);
    SendMessageW(A.hFontBox, CB_SHOWDROPDOWN, TRUE, 0);
    SetWindowTextW(A.hFontBox, t);
    SendMessageW(A.hFontBox, CB_SETEDITSEL, 0, MAKELPARAM(lstrlenW(t), lstrlenW(t)));
    SetCursor(LoadCursor(nullptr, IDC_ARROW));
    busy = false;
  } else if (code == CBN_SELENDOK) {  // เลือกจากรายการ (คลิก หรือ Enter)
    int i = (int)SendMessageW(A.hFontBox, CB_GETCURSEL, 0, 0);
    if (i < 0 && SendMessageW(A.hFontBox, CB_GETCOUNT, 0, 0) > 0) i = 0;   // กด Enter ขณะพิมพ์: ใช้รายการแรกที่ตรง
    if (i >= 0) { wchar_t t[LF_FACESIZE * 2] = L""; SendMessageW(A.hFontBox, CB_GETLBTEXT, i, (LPARAM)t); busy = true; ApplyFontName(t); busy = false; }
  } else if (code == CBN_DROPDOWN) {
    busy = true; FillFontBox(L""); SendMessageW(A.hFontBox, CB_SELECTSTRING, (WPARAM)-1, (LPARAM)A.textFont.lfFaceName); busy = false;
  }
}

static WNDPROC g_oldEdit = nullptr;
static LRESULT CALLBACK EditProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_KEYDOWN && w == VK_RETURN) {
    if (h == A.hPage) { wchar_t b[16]; GetWindowTextW(h, b, 16); int n = _wtoi(b); A.pageEditing = false; SetFocus(A.hwnd); if (n >= 1) GoPage(n - 1); SetWindowTextW(h, std::to_wstring(A.curPage + 1).c_str()); Layout(); Redraw(); }
    else RunSearch(GetKeyState(VK_SHIFT) >= 0);
    return 0;
  }
  if (m == WM_KEYDOWN && w == VK_ESCAPE) {
    if (h == A.hFind) { SetWindowTextW(h, L""); A.matches.clear(); A.matchCur = -1; A.lastQuery.clear(); Layout(); Redraw(); }
    SetFocus(A.hwnd);
    return 0;
  }
  if (m == WM_KILLFOCUS && h == A.hPage && A.pageEditing) { A.pageEditing = false; ShowWindow(h, SW_HIDE); Redraw(); }   // คลิกที่อื่น: กลับไปแสดงเลขหน้าแบบวาดเอง
  if (m == WM_CHAR && (w == VK_RETURN || w == VK_ESCAPE)) return 0;
  return CallWindowProcW(g_oldEdit, h, m, w, l);
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_CREATE: {
      A.hwnd = h;
      HINSTANCE inst = GetModuleHandleW(nullptr);
      A.hPage = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_CENTER | ES_NUMBER | ES_AUTOHSCROLL, 0, 0, 10, 10, h, nullptr, inst, nullptr);
      A.hFind = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, h, nullptr, inst, nullptr);
      // กล่องพิมพ์ข้อความบนหน้าเอกสาร และ dropdown เลือกฟอนต์ (พิมพ์เพื่อค้นหาได้)
      A.hText = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN, 0, 0, 10, 10, h, (HMENU)(INT_PTR)501, inst, nullptr);
      g_oldText = (WNDPROC)SetWindowLongPtrW(A.hText, GWLP_WNDPROC, (LONG_PTR)TextProc);
      A.hFontBox = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VSCROLL | CBS_DROPDOWN | CBS_AUTOHSCROLL | CBS_NOINTEGRALHEIGHT, 0, 0, 10, S(360), h, (HMENU)(INT_PTR)502, inst, nullptr);
      SendMessageW(A.hFontBox, WM_SETFONT, (WPARAM)g_font, TRUE);
      FillFontBox(L"");
      SendMessageW(A.hPage, WM_SETFONT, (WPARAM)g_font, TRUE);
      SendMessageW(A.hFind, WM_SETFONT, (WPARAM)g_font, TRUE);
      g_oldEdit = (WNDPROC)SetWindowLongPtrW(A.hPage, GWLP_WNDPROC, (LONG_PTR)EditProc);
      SetWindowLongPtrW(A.hFind, GWLP_WNDPROC, (LONG_PTR)EditProc);
      DragAcceptFiles(h, TRUE);
      SetTimer(h, 2, 1500, nullptr);
      return 0;
    }
    case WM_SIZE: if (w != SIZE_MINIMIZED) { Layout(); UpdatePages(true); Layout(); Redraw(); } return 0;
    case WM_GETMINMAXINFO: ((MINMAXINFO*)l)->ptMinTrackSize = POINT{S(900), S(560)}; return 0;
    case 0x02E0: {  // WM_DPICHANGED: ย้ายไปจอที่ scale ต่างกัน หรือผู้ใช้เปลี่ยน scale ของ Windows
      SetDpi(HIWORD(w));
      RECT* r = (RECT*)l;
      SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
      Relayout();
      return 0;
    }
    case WM_SETTINGCHANGE:  // ผู้ใช้สลับธีมมืด/สว่างของ Windows ขณะตั้งค่าเป็น "ตามระบบ"
      if (A.themeSet == 0 && l && lstrcmpW((LPCWSTR)l, L"ImmersiveColorSet") == 0 && SystemDark() != g_dark) ApplyTheme();
      break;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
      RECT cr; GetClientRect(h, &cr);
      HDC mem = CreateCompatibleDC(dc);
      HBITMAP bmp = CreateCompatibleBitmap(dc, max(1L, cr.right), max(1L, cr.bottom));
      HGDIOBJ old = SelectObject(mem, bmp);
      Paint(mem);
      BitBlt(dc, 0, 0, cr.right, cr.bottom, mem, 0, 0, SRCCOPY);
      SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
      EndPaint(h, &ps);
      return 0;
    }
    case WM_LBUTTONDOWN: OnLDown(POINT{GET_X_LPARAM(l), GET_Y_LPARAM(l)}); return 0;
    case WM_LBUTTONDBLCLK: { POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)}; if (!OnDblClick(p)) OnLDown(p); return 0; }
    case WM_MOUSEMOVE: OnMove(POINT{GET_X_LPARAM(l), GET_Y_LPARAM(l)}); return 0;
    case WM_LBUTTONUP: OnLUp(POINT{GET_X_LPARAM(l), GET_Y_LPARAM(l)}); return 0;
    case WM_RBUTTONUP: OnRUp(POINT{GET_X_LPARAM(l), GET_Y_LPARAM(l)}); return 0;
    case WM_MOUSELEAVE: KillTimer(h, 3); A.tipOn = false; if (A.hot >= 0 ||A.sbV.hot || A.sbS.hot || A.sbH.hot || A.sbP.hot) { A.hot = -1; A.sbV.hot = A.sbH.hot = A.sbS.hot = A.sbP.hot = false; Redraw(); } return 0;
    case WM_MOUSEWHEEL: { POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)}; ScreenToClient(h, &pt); OnWheel(GET_WHEEL_DELTA_WPARAM(w), (GET_KEYSTATE_WPARAM(w) & MK_CONTROL) != 0, pt); return 0; }
    case WM_SETCURSOR:
      if (LOWORD(l) == HTCLIENT && (HWND)w == h) {
        POINT pt; GetCursorPos(&pt); ScreenToClient(h, &pt);
        bool overPage = A.pdf.IsOpen() && !A.organize && PtInRect(&A.rcView, pt) && !PtInRect(&A.rcFloat, pt) && !PtInRect(&A.rcZoom, pt) &&!A.sbV.Hit(pt) && !A.sbH.Hit(pt) && PageAt(pt) >= 0;
        if (overPage) { int ft = FormFieldAt(PageAt(pt), pt); if (ft >= 0) { SetCursor(LoadCursor(nullptr, ft == FPDF_FORMFIELD_TEXTFIELD ? IDC_IBEAM : IDC_HAND)); return TRUE; } }
        if (overPage && A.tool == T_SELECT && LinkAt(PageAt(pt), pt).ok) { SetCursor(LoadCursor(nullptr, IDC_HAND)); return TRUE; }   // ชี้ลิงก์: เมาส์รูปมือ
        SetCursor(LoadCursor(nullptr, !overPage || A.tool == T_EDIT ? IDC_ARROW : A.tool == T_HAND ? IDC_SIZEALL : (A.tool == T_INK || A.tool == T_NOTE || A.tool == T_REDACT || A.tool == T_LINK) ? IDC_CROSS : IDC_IBEAM));
        return TRUE;
      }
      break;
    case WM_MEASUREITEM: if (((MEASUREITEMSTRUCT*)l)->CtlType == ODT_MENU) { MenuMeasure((MEASUREITEMSTRUCT*)l); return TRUE; } break;
    case WM_DRAWITEM: if (((DRAWITEMSTRUCT*)l)->CtlType == ODT_MENU) { MenuDraw((DRAWITEMSTRUCT*)l); return TRUE; } break;
    case WM_KEYDOWN: if (A.formFocus && FormKey(w)) return 0; if (OnKey(w)) return 0; break;
    case WM_CHAR: if (A.formFocus && GetKeyState(VK_CONTROL) >= 0 && w != VK_ESCAPE) { FormChar(w); return 0; } break;
    case WM_MBUTTONDOWN:  // ปุ่มกลางของเมาส์: ลากเพื่อเลื่อนหน้า ไม่ว่าใช้เครื่องมือใดอยู่
      if (A.pdf.IsOpen() && !A.organize) { POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)}; if (PtInRect(&A.rcView, p)) { SetCapture(h); A.drag = D_PAN; A.dragStart = p; A.panX = A.scrollX; A.panY = A.scrollY; } }
      return 0;
    case WM_MBUTTONUP: if (A.drag == D_PAN) { A.drag = D_NONE; ReleaseCapture(); } return 0;
    case WM_SYSKEYDOWN: if (w == VK_LEFT && NavBack()) return 0; break;   // Alt+ลูกศรซ้าย: กลับไปตำแหน่งก่อนคลิกลิงก์
    case WM_COMMAND:
      if ((HWND)l == A.hText && HIWORD(w) == EN_CHANGE) { PlaceTextEdit(); return 0; }   // กล่องพิมพ์โตตามข้อความ
      if ((HWND)l == A.hFontBox && l) { OnFontBox(HIWORD(w)); return 0; }
      if (HIWORD(w) == 0 && l == 0) { Command(LOWORD(w)); return 0; }
      break;
    case WM_CTLCOLOREDIT:
      if ((HWND)l == A.hText) {  // กล่องพิมพ์บนหน้า: พื้นขาวเหมือนกระดาษ (โน้ตเป็นสีเหลืองอ่อน) ตัวอักษรสีที่เลือก
        static HBRUSH noteBrush = CreateSolidBrush(RGB(255, 247, 200));
        SetBkColor((HDC)w, A.te.note ? RGB(255, 247, 200) : RGB(255, 255, 255)); SetTextColor((HDC)w, A.te.color);
        return (LRESULT)(A.te.note ? noteBrush : (HBRUSH)GetStockObject(WHITE_BRUSH));
      }
      SetBkColor((HDC)w, SURFACE); SetTextColor((HDC)w, TEXT); return (LRESULT)g_editBrush;
    case WM_TIMER:
      if (w == 1) { KillTimer(h, 1); A.toast.clear(); Redraw(); }
      if (w == 2) { PollSpool(); PollDisk(); }
      if (w == 3) { KillTimer(h, 3); if (A.hot >= 0 && A.down < 0) { A.tipOn = true; Redraw(); } }
      return 0;
    case WM_UPDATE_FOUND: OnUpdateFound(w != 0, (wchar_t*)l); return 0;
    case WM_UPDATE_FILE: OnUpdateFile((wchar_t*)l); return 0;
    case WM_DROPFILES: {
      HDROP d = (HDROP)w; UINT n = DragQueryFileW(d, 0xFFFFFFFF, nullptr, 0);
      std::vector<std::wstring> files;
      for (UINT i = 0; i < n; i++) { wchar_t p[MAX_PATH * 2]; if (DragQueryFileW(d, i, p, MAX_PATH * 2)) files.push_back(p); }
      DragFinish(d);
      bool allPdf = !files.empty();
      for (auto& f : files) if (Ext(f) != L"pdf") allPdf = false;
      if (allPdf) { for (auto& f : files) OpenPath(f); }   // ลากไฟล์ PDF หลายไฟล์มาวาง: เปิดไฟล์ละแท็บ
      else if (!files.empty()) BuildFromFiles(files, false, files.size() == 1 ? Stem(files[0]) : T(L"เอกสารที่สร้างใหม่"));
      return 0;
    }
    case WM_CLOSE:
      EndTextEdit(true);
      if (A.fullscreen) ToggleFullscreen();   // กลับเป็นหน้าต่างปกติก่อน จะได้จำขนาดหน้าต่างที่ถูกต้อง
      for (int i = 0; i < (int)g_tabs.size(); i++) {   // ถามบันทึกทีละแท็บที่มีการแก้ไข
        if (!g_tabs[i]->dirty) continue;
        SwitchTab(i);
        if (!ConfirmClose()) return 0;
      }
      DestroyWindow(h);
      return 0;
    case WM_COPYDATA: {  // อีกโปรเซสส่งพาธไฟล์มาให้เปิดเป็นแท็บ (เช่น ดับเบิลคลิกไฟล์ PDF ใน Explorer ขณะโปรแกรมเปิดอยู่)
      COPYDATASTRUCT* cd = (COPYDATASTRUCT*)l;
      if (cd && cd->dwData == 0x57504446 && cd->cbData >= sizeof(wchar_t)) {
        std::wstring p((const wchar_t*)cd->lpData, cd->cbData / sizeof(wchar_t));
        while (!p.empty() && p.back() == 0) p.pop_back();
        if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
        // Windows ไม่ให้โปรเซสที่อยู่เบื้องหลังดันหน้าต่างตัวเองขึ้นมา: โปรเซสที่ส่งมาให้สิทธิ์ไว้แล้ว (AllowSetForegroundWindow)
        // ถ้ายังไม่ขึ้น ให้ผูกอินพุตกับเธรดของหน้าต่างที่อยู่หน้าสุดชั่วคราวแล้วลองอีกครั้ง
        if (!SetForegroundWindow(h) || GetForegroundWindow() != h) {
          DWORD fg = GetWindowThreadProcessId(GetForegroundWindow(), nullptr), me = GetCurrentThreadId();
          if (fg && fg != me && AttachThreadInput(fg, me, TRUE)) {
            BringWindowToTop(h); SetForegroundWindow(h);
            AttachThreadInput(fg, me, FALSE);
          }
        }
        OpenPath(p);
        return TRUE;
      }
      return FALSE;
    }
    case WM_DESTROY: {
      // จำตำแหน่งและขนาดหน้าต่าง (ขนาดตอนไม่ได้ขยายเต็มจอ) และสถานะขยายเต็มจอ ไว้ใช้ตอนเปิดครั้งหน้า
      WINDOWPLACEMENT wp{}; wp.length = sizeof wp;
      if (GetWindowPlacement(h, &wp)) {
        PutSetting(L"WinL", wp.rcNormalPosition.left); PutSetting(L"WinT", wp.rcNormalPosition.top);
        PutSetting(L"WinR", wp.rcNormalPosition.right); PutSetting(L"WinB", wp.rcNormalPosition.bottom);
        PutSetting(L"ZoomMode", g_zoomMode); PutSetting(L"ZoomPct", g_zoomPct);
        PutSetting(L"WinMax", wp.showCmd == SW_SHOWMAXIMIZED || (wp.showCmd == SW_SHOWMINIMIZED && (wp.flags & WPF_RESTORETOMAXIMIZED)) ? 1 : 0);
      }
      PostQuitMessage(0);
      return 0;
    }
  }
  return DefWindowProcW(h, m, w, l);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int show) {
  SetProcessDPIAware();
  HDC sdc = GetDC(nullptr); g_dpi = GetDeviceCaps(sdc, LOGPIXELSX); ReleaseDC(nullptr, sdc);
  GdiplusStartupInput gsi; ULONG_PTR gtok; GdiplusStartup(&gtok, &gsi, nullptr);
  CoInitialize(nullptr);
  FPDF_InitLibrary();
  LoadEmbeddedFonts();
  InitFonts();

  WNDCLASSEXW wc{}; wc.cbSize = sizeof wc; wc.style = CS_DBLCLKS; wc.lpfnWndProc = WndProc; wc.hInstance = inst;
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = L"WPdfViewerMain";
  wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1)); wc.hIconSm = wc.hIcon;
  RegisterClassExW(&wc);

  A.langSet = GetSetting(L"Lang", 0); A.themeSet = GetSetting(L"Theme", 0);
  LoadRecent();
  g_zoomMode = GetSetting(L"ZoomMode", ZM_WIDTH); if (g_zoomMode < ZM_WIDTH || g_zoomMode > ZM_CUSTOM) g_zoomMode = ZM_WIDTH;
  g_zoomPct = max(10, min(800, GetSetting(L"ZoomPct", 100)));
  g_remWin = GetSetting(L"WinRemember", 1) != 0; g_startPane = GetSetting(L"StartPane", 1) != 0; g_askLinks = GetSetting(L"AskLinks", 1) != 0; g_autoUpdate = GetSetting(L"AutoUpdate", 1) != 0; g_lcdText = GetSetting(L"LcdText", 1) != 0;
  g_authorPc = GetSetting(L"AuthorPc", 1) != 0; g_formColor = min(2, max(0, GetSetting(L"FormColor", 0))); g_fsBg = min(2, max(0, GetSetting(L"FsBg", 0))); g_fsClick = GetSetting(L"FsClick", 1) != 0; g_fsPageNo = GetSetting(L"FsPageNo", 1) != 0;
  g_prScale = min(2, max(0, GetSetting(L"PrScale", 0))); g_prAnnots = GetSetting(L"PrAnnots", 1) != 0; g_prGray = GetSetting(L"PrGray", 0) != 0; g_prLast = GetSetting(L"PrLast", 1) != 0;
  g_recentMax = min(20, max(5, GetSetting(L"RecentMax", 10))); g_lastPrinter = GetSettingStr(L"LastPrinter");
  A.showPane = g_startPane != 0;
  A.fontSize = min(96, max(6, GetSetting(L"TextSize", 14)));
  { std::wstring face = GetSettingStr(L"TextFont"); if (!face.empty() && face.size() < LF_FACESIZE) lstrcpyW(A.textFont.lfFaceName, face.c_str()); }
  g_zoomOpen = min(3, max(0, GetSetting(L"ZoomOpen", 0))); g_defTool = GetSetting(L"DefTool", 0) == 1; g_formHL = GetSetting(L"FormHL", 1) != 0; g_author = GetSettingStr(L"Author");
  A.cols = GetSetting(L"Cols", 1) == 2 ? 2 : 1; A.cover = GetSetting(L"Cover", 0) != 0; A.continuous = GetSetting(L"Continuous", 1) != 0;
  int argc = 0; LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  std::wstring file, title, shot, saveto, diskCopy, updFetch; bool updTest = false, temp = false, demo = false; std::vector<std::wstring> convert; std::vector<int> runs; int setup = 0; std::wstring printTo, importSig, printMode, splitTest, mergeTest; std::vector<std::wstring> more, typed; std::vector<std::array<int, 4>> drags;
  for (int i = 1; i < argc; i++) {
    std::wstring a = argv[i];
    if (a == L"--temp" && i + 1 < argc) { temp = true; file = argv[++i]; }
    else if (a == L"--reg-default") setup |= 1;   // คำสั่งเงียบสำหรับตัวติดตั้ง / ตัวถอนการติดตั้ง
    else if (a == L"--reg-addin") setup |= 2;
    else if (a == L"--reg-ctx") setup |= 4;
    else if (a == L"--unreg-all") setup |= 8;
    else if (a == L"--lang" && i + 1 < argc) { std::wstring v = argv[++i]; A.langSet = v == L"th" ? 2 : v == L"sys" ? 1 : 0; }
    else if (a == L"--theme" && i + 1 < argc) { std::wstring v = argv[++i]; A.themeSet = v == L"dark" ? 2 : v == L"light" ? 1 : 0; }
    else if (a == L"--title" && i + 1 < argc) title = argv[++i];
    else if (a == L"--shot" && i + 1 < argc) { shot = argv[++i]; g_quiet = true; }
    else if (a == L"--run" && i + 1 < argc) { for (wchar_t* t = wcstok(argv[++i], L","); t; t = wcstok(nullptr, L",")) runs.push_back(_wtoi(t)); }
    // โหมดทดสอบ: --tap x,y คลิก, --dbl x,y ดับเบิลคลิก (พิกัดในหน้าต่าง), --type ข้อความ พิมพ์ลงกล่องพิมพ์แล้วยืนยัน; ทำตามลำดับร่วมกับ --run
    else if ((a == L"--tap" || a == L"--dbl") && i + 1 < argc) { int x = 0, y = 0; swscanf(argv[++i], L"%d,%d", &x, &y); runs.push_back((a == L"--tap" ? 10000000 : 30000000) + x * 4000 + y); }
    // --drag x1,y1,x2,y2 กดเมาส์ ลาก แล้วปล่อย, --key vk กดปุ่มคีย์บอร์ด (รหัส virtual key เช่น 46 = Delete)
    else if (a == L"--drag" && i + 1 < argc) { std::array<int, 4> d{}; swscanf(argv[++i], L"%d,%d,%d,%d", &d[0], &d[1], &d[2], &d[3]); drags.push_back(d); runs.push_back(60000000 + (int)drags.size() - 1); }
    else if (a == L"--key" && i + 1 < argc) runs.push_back(70000000 + _wtoi(argv[++i]));
    else if (a == L"--pick" && i + 1 < argc) g_pickTest = argv[++i];
    else if (a == L"--prefs" && i + 1 < argc) g_prefsTestCat = _wtoi(argv[++i]);   // โหมดทดสอบ: หมวดของหน้าตั้งค่าที่จะเปิด
    else if (a == L"--find" && i + 1 < argc) { typed.push_back(argv[++i]); runs.push_back(80000000 + (int)typed.size() - 1); }   // โหมดทดสอบ: ค้นหาข้อความนี้
    else if (a == L"--type" && i + 1 < argc) { typed.push_back(argv[++i]); runs.push_back(50000000 + (int)typed.size() - 1); }
    else if (a == L"--print" && i + 1 < argc) printTo = argv[++i];   // โหมดทดสอบ: พิมพ์ทุกหน้าไปที่ Microsoft Print to PDF ลงไฟล์นี้โดยไม่ถาม
    else if (a == L"--password" && i + 1 < argc) g_testPw = argv[++i];     // โหมดทดสอบ: รหัสผ่านสำหรับเปิดไฟล์และสำหรับคำสั่งใส่รหัสผ่าน
    else if (a == L"--compare" && i + 1 < argc) g_testCompare = argv[++i];  // โหมดทดสอบ: ไฟล์ที่จะเปรียบเทียบด้วย
    else if (a == L"--printmode" && i + 1 < argc) printMode = argv[++i];   // โหมดทดสอบ: ตัวเลือกการพิมพ์ เช่น nup4,gray,rev,odd,booklet
    else if (a == L"--mergetest" && i + 1 < argc) mergeTest = argv[++i];   // โหมดทดสอบ: เปิดหน้าต่างรายการรวมไฟล์ด้วยไฟล์เหล่านี้ (คั่นด้วย |) โดยไม่ผ่านหน้าต่างเลือกไฟล์
    else if (a == L"--split" && i + 1 < argc) splitTest = argv[++i];   // โหมดทดสอบ: --split "โหมด|ค่า|โฟลเดอร์" แยกไฟล์โดยไม่ถาม ผลอยู่ใน split.log ในโฟลเดอร์นั้น
    else if (a == L"--importsig" && i + 1 < argc) importSig = argv[++i];   // โหมดทดสอบ: นำเข้ารูปเป็นลายเซ็นแล้วออก
    else if (a == L"--demo") demo = true;
    else if (a == L"--saveto" && i + 1 < argc) saveto = argv[++i];
    else if (a == L"--diskcopy" && i + 1 < argc) diskCopy = argv[++i];   // โหมดทดสอบ: เขียนไฟล์นี้ทับไฟล์ที่เปิดอยู่ เหมือนโปรแกรมอื่นแก้ไฟล์ แล้วตรวจการโหลดใหม่
    else if (a == L"--updatecheck") { updTest = true; if (i + 1 < argc && argv[i + 1][0] == L'/') g_updPath = argv[++i]; }   // โหมดทดสอบ: ถามเลขรุ่นล่าสุดแล้วแสดงผลในแถบแจ้ง (ระบุพาธของ repo อื่นได้)
    else if (a == L"--updatefetch" && i + 1 < argc) updFetch = argv[++i];   // โหมดทดสอบ: ดาวน์โหลดตัวติดตั้งรุ่นล่าสุดลงไฟล์นี้ (ไม่เปิดตัวติดตั้ง)
    else if (a == L"--convert") { for (i++; i < argc; i++) convert.push_back(argv[i]); }
    else if (a.rfind(L"--", 0) != 0) { if (file.empty()) file = a; else more.push_back(a); }
  }
  LocalFree(argv);
  if (!importSig.empty()) return ImportSigImage(importSig, NewSigPath(L".png")) ? 0 : 1;
  if (setup) {  // ทำงานลงทะเบียนให้ตัวติดตั้งแล้วออก ไม่เปิดหน้าต่าง
    g_quiet = true;
    if (setup & 8) UnregisterAll();
    else {
      if (setup & 1) RegisterDefaultApp(true);
      if (setup & 2) ToggleOfficeAddin(1);
      if (setup & 4) ToggleContextMenu(1);
    }
    return 0;
  }
  // ถ้าโปรแกรมเปิดอยู่แล้ว ส่งไฟล์ไปให้หน้าต่างนั้นเปิดเป็นแท็บ แล้วจบโปรเซสนี้ (ยกเว้นโหมดทดสอบและไฟล์ชั่วคราว)
  if (!file.empty() && !temp && shot.empty() && saveto.empty() && convert.empty() && runs.empty() && !demo) {
    if (HWND other = FindWindowW(L"WPdfViewerMain", nullptr)) {
      bool sent = true;
      // โปรเซสนี้เพิ่งถูกผู้ใช้สั่งเปิดจึงมีสิทธิ์ดันหน้าต่างขึ้นหน้าสุด: ส่งต่อสิทธิ์นั้นให้โปรแกรมที่เปิดอยู่ ไม่อย่างนั้นหน้าต่างจะค้างอยู่ด้านหลัง
      DWORD otherPid = 0; GetWindowThreadProcessId(other, &otherPid);
      if (otherPid) AllowSetForegroundWindow(otherPid);
      std::vector<std::wstring> all{file}; all.insert(all.end(), more.begin(), more.end());
      for (auto& f : all) {
        wchar_t full[MAX_PATH * 2];
        if (!GetFullPathNameW(f.c_str(), MAX_PATH * 2, full, nullptr)) lstrcpynW(full, f.c_str(), MAX_PATH * 2);
        COPYDATASTRUCT cd{0x57504446, (DWORD)((wcslen(full) + 1) * sizeof(wchar_t)), full};
        DWORD_PTR res = 0;
        if (!SendMessageTimeoutW(other, WM_COPYDATA, 0, (LPARAM)&cd, SMTO_ABORTIFHUNG, 15000, &res)) sent = false;
      }
      if (sent) return 0;
    }
  }
  // ฟอร์มของ PDF: วาดหน้าใหม่เมื่อช่องกรอกเปลี่ยน (เฉพาะแท็บที่แสดงอยู่) และถือว่าเอกสารถูกแก้เมื่อค่าเปลี่ยน
  g_formHooks.invalidate = [](PdfDoc* d, FPDF_PAGE page) {
    if (!g_tab || d != &A.pdf) return;
    for (int i = 0; i < (int)A.pdf.pages.size(); i++) if (A.pdf.pages[i] == page) { ClearCache(i); break; }
    Redraw();
  };
  g_formHooks.change = [](PdfDoc* d) { if (g_tab && d == &A.pdf && !A.dirty) SetDirty(true); };
  ApplyLang(); ApplyTheme();  // ตั้งภาษาและสีก่อนสร้างหน้าต่าง จะได้ไม่กะพริบ
  CreateWindowExW(0, wc.lpszClassName, APP, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, S(1280), S(860), nullptr, nullptr, inst, nullptr);
  int wdpi = WindowDpi(A.hwnd);
  if (wdpi != g_dpi) {  // หน้าต่างไปเกิดบนจอที่ scale ต่างจากจอหลัก
    int old = g_dpi; RECT wr; GetWindowRect(A.hwnd, &wr);
    SetDpi(wdpi);
    SetWindowPos(A.hwnd, nullptr, 0, 0, MulDiv(wr.right - wr.left, wdpi, old), MulDiv(wr.bottom - wr.top, wdpi, old), SWP_NOMOVE | SWP_NOZORDER);
  }
  ApplyLang(); ApplyTheme();
  // คืนตำแหน่งและขนาดหน้าต่างจากครั้งก่อน (ไม่ทำในโหมดทดสอบ และไม่ทำถ้าตำแหน่งเดิมอยู่นอกจอทุกจอ เช่น ถอดจอที่สองออกไปแล้ว)
  if (shot.empty() && g_remWin) {
    RECT wr{GetSetting(L"WinL", 0), GetSetting(L"WinT", 0), GetSetting(L"WinR", 0), GetSetting(L"WinB", 0)};
    bool maxed = GetSetting(L"WinMax", 0) != 0;
    if (wr.right - wr.left >= 400 && wr.bottom - wr.top >= 300) {
      WINDOWPLACEMENT wp{}; wp.length = sizeof wp; wp.showCmd = SW_HIDE; wp.rcNormalPosition = wr;
      HMONITOR mon = MonitorFromRect(&wr, MONITOR_DEFAULTTONULL);
      if (mon) {
        if (FindWindowExW(nullptr, A.hwnd, L"WPdfViewerMain", nullptr) || FindWindowExW(nullptr, nullptr, L"WPdfViewerMain", nullptr) != A.hwnd) OffsetRect(&wp.rcNormalPosition, S(28), S(28));   // มีหน้าต่างอื่นของโปรแกรมอยู่แล้ว: เยื้องไม่ให้ทับกันพอดี
        SetWindowPlacement(A.hwnd, &wp);
      }
    }
    if (maxed && (show == SW_SHOWNORMAL || show == SW_SHOWDEFAULT || show == SW_SHOW)) show = SW_SHOWMAXIMIZED;
  }
  ShowWindow(A.hwnd, show);
  if (!convert.empty()) BuildFromFiles(convert, false, convert.size() == 1 ? Stem(convert[0]) : T(L"เอกสารที่สร้างใหม่"));
  else if (!file.empty()) {
    LoadFile(file, temp, title);
    if (temp) DeleteFileW(file.c_str());
    for (auto& f : more) OpenPath(f);   // ไฟล์ที่เหลือเปิดเป็นแท็บถัดไป
  }
  UpdateWindow(A.hwnd);
  if (demo && A.pdf.IsOpen()) {  // โหมดทดสอบ: วาดเส้น + วางลายเซ็น + ข้อความ โดยไม่ใช้เมาส์จริง
    SetTool(T_INK);
    RECT r = PageRect(0);
    OnLDown(POINT{r.left + S(80), r.top + S(330)});
    for (int k = 1; k <= 8; k++) OnMove(POINT{r.left + S(80) + k * S(40), r.top + S(330) + ((k % 2) ? S(40) : 0)});
    OnLUp(POINT{r.left + S(400), r.top + S(330)});
    SetTool(T_SELECT);
    A.signature = {{PointF(0, 60), PointF(40, 0), PointF(80, 60), PointF(120, 10), PointF(170, 50)}, {PointF(10, 75), PointF(180, 70)}};
    InsertSignature();
    double x, y; A.pdf.PageSize(0, x, y);
    FPDF_PAGEOBJECT t = MakeTextPath(L"ทดสอบตัดคำภาษาไทย ที่นี่ น้ำ ปั๊ม ผู้ใหญ่ กตัญญู ป้ำเป๋อ ข้อความยาวเพื่อดูว่าขึ้นบรรทัดใหม่ตรงขอบคำหรือไม่ Text tool wraps at word boundaries", 16, PALETTE[1], 300);
    if (t) { FPDFPageObj_Transform(t, 1, 0, 0, 1, 60, y - 330); AddObj(0, t, A.nextGroup++); PageChanged(0); }
  }
  for (int c : runs) {
    if (c >= 80000000) { SetWindowTextW(A.hFind, typed[c - 80000000].c_str()); Command(C_FIND_NEXT); }
    else if (c >= 70000000) OnKey((WPARAM)(c - 70000000));
    else if (c >= 60000000) {
      auto d = drags[c - 60000000]; POINT p0{d[0], d[1]}, p1{d[2], d[3]};
      OnMove(p0); OnLDown(p0);
      for (int k = 1; k <= 6; k++) OnMove(POINT{p0.x + (p1.x - p0.x) * k / 6, p0.y + (p1.y - p0.y) * k / 6});
      OnLUp(p1);
    }
    else if (c >= 50000000 && A.formFocus) { for (wchar_t ch : typed[c - 50000000]) FormChar(ch); }
    else if (c >= 50000000) { if (A.te.on) { SetWindowTextW(A.hText, typed[c - 50000000].c_str()); EndTextEdit(true); } }
    else if (c >= 10000000) {
      bool dbl = c >= 30000000; int v = c - (dbl ? 30000000 : 10000000); POINT p{v / 4000, v % 4000};
      OnMove(p);
      if (dbl) { if (!OnDblClick(p)) OnLDown(p); } else OnLDown(p);
      OnLUp(p);
    }
    else if (c < 0) {  // ค่าติดลบ = จำลองการคลิกเมาส์จริงบนปุ่มของคำสั่งนั้น (โหมดทดสอบ)
      RECT r = BtnRect(-c); POINT p{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
      OnMove(p); OnLDown(p); OnLUp(p); A.tipOn = true;
    } else Command(c);
  }
  if (updTest) { std::wstring v = LatestVersion(); A.toast = L"LATEST " + (v.empty() ? std::wstring(L"?") : v) + L" / THIS " + APP_VERSION + L" / CMP " + std::to_wstring(VerCmp(v, APP_VERSION)); }
  if (!updFetch.empty()) A.toast = FetchSetup(updFetch) ? L"FETCH OK" : L"FETCH FAILED";
  if (!diskCopy.empty() && A.pdf.IsOpen()) { CopyFileW(diskCopy.c_str(), A.path.c_str(), FALSE); PollDisk(); PollDisk(); }
  if (!saveto.empty() && A.pdf.IsOpen()) SaveTo(saveto);
  if (!printTo.empty() && A.pdf.IsOpen()) {
    PrintJob j; j.printer = L"Microsoft Print to PDF"; LoadPrinter(j);
    for (int i = 0; i < A.pdf.Count(); i++) j.pages.push_back(i);
    if (printMode.find(L"nup") != std::wstring::npos) { j.mode = 1; j.nup = max(2, _wtoi(printMode.c_str() + printMode.find(L"nup") + 3)); }
    if (printMode.find(L"booklet") != std::wstring::npos) j.mode = 2;
    j.gray = printMode.find(L"gray") != std::wstring::npos; j.reverse = printMode.find(L"rev") != std::wstring::npos; j.border = printMode.find(L"border") != std::wstring::npos;
    if (printMode.find(L"odd") != std::wstring::npos) j.subset = 1;
    A.toast = RunPrint(j, printTo.c_str()) ? L"PRINT OK " + g_printErr : L"PRINT FAILED: " + g_printErr;
    WriteFileBytes(printTo + L".log", Bytes(A.toast.begin(), A.toast.end()));
  }
  if (!mergeTest.empty()) {
    std::vector<std::wstring> mf;
    for (size_t pos = 0; pos <= mergeTest.size();) { size_t e = mergeTest.find(L'|', pos); if (e == std::wstring::npos) e = mergeTest.size(); mf.push_back(mergeTest.substr(pos, e - pos)); pos = e + 1; }
    if (A.pdf.IsOpen()) mf.insert(mf.begin(), L"");
    if (MergeDialog(mf)) BuildFromFiles(mf, true, T(L"ไฟล์ที่รวมแล้ว"));
  }
  if (!splitTest.empty() && A.pdf.IsOpen()) {
    size_t p1 = splitTest.find(L'|'), p2 = splitTest.rfind(L'|');
    std::wstring err, dir = splitTest.substr(p2 + 1);
    auto parts = SplitPlan(_wtoi(splitTest.c_str()), splitTest.substr(p1 + 1, p2 - p1 - 1), err);
    std::wstring log = err.empty() ? L"SPLIT " + std::to_wstring(WriteParts(parts, dir)) : L"ERROR: " + err;
    WriteFileBytes(dir + L"\\split.log", Bytes(log.begin(), log.end()));
  }
  if (!shot.empty()) {  // โหมดทดสอบ: บันทึกภาพหน้าต่างแล้วปิด
    RECT cr; GetClientRect(A.hwnd, &cr);
    HDC dc = GetDC(A.hwnd), mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, cr.right, cr.bottom); HGDIOBJ old = SelectObject(mem, bmp);
    Paint(mem); SelectObject(mem, old);
    CLSID png; EncoderClsid(L"image/png", &png);
    Bitmap* b = Bitmap::FromHBITMAP(bmp, nullptr); b->Save(shot.c_str(), &png, nullptr); delete b;
    DeleteObject(bmp); DeleteDC(mem); ReleaseDC(A.hwnd, dc);
    return 0;
  }

  if (!g_quiet && runs.empty() && g_autoUpdate && GetSetting(L"UpdateDay", 0) != Today()) CheckForUpdates(false);   // วันละครั้ง ทำในเธรดเบื้องหลัง ไม่หน่วงการเปิดโปรแกรม
  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
  A.pdf.Close();
  FPDF_DestroyLibrary();
  GdiplusShutdown(gtok);
  return 0;
}
