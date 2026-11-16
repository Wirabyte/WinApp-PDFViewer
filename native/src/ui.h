// W-PDFViewer - drawing helpers, icons, custom scrollbar, small modal dialogs
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <string>
#include <vector>
using std::max;
using std::min;
#include <gdiplus.h>
#include "lang.h"

namespace ui {
using namespace Gdiplus;

inline int g_dpi = 96;
inline int S(int v) { return MulDiv(v, g_dpi, 96); }
inline HFONT g_font = nullptr, g_fontBold = nullptr, g_fontSmall = nullptr, g_fontTitle = nullptr;

inline Color C(COLORREF c, BYTE a = 255) { return Color(a, GetRValue(c), GetGValue(c), GetBValue(c)); }

// ---------- theme (สว่าง / มืด) ----------
const COLORREF WHITE = RGB(255, 255, 255), BRAND_RED = RGB(220, 38, 38);
inline bool g_dark = false;
inline COLORREF ACCENT, ACCENT_HOT, ACCENT_SOFT, ACCENT_LINE, ON_ACCENT, BG, PANEL, BAR, TABBAR, SURFACE, LINE, TEXT, MUTED, HOVER, PRESS, ICON, DISABLED;
inline void SetTheme(bool dark) {
  g_dark = dark;
  if (!dark) {
    ACCENT = RGB(79, 70, 229); ACCENT_HOT = RGB(67, 56, 202); ACCENT_SOFT = RGB(238, 242, 255); ACCENT_LINE = RGB(199, 210, 254); ON_ACCENT = WHITE;
    BG = RGB(233, 235, 239); PANEL = RGB(247, 248, 250); BAR = RGB(255, 255, 255); TABBAR = RGB(226, 229, 235); SURFACE = RGB(255, 255, 255);
    LINE = RGB(218, 221, 228); TEXT = RGB(31, 36, 48); MUTED = RGB(107, 114, 128); HOVER = RGB(236, 238, 242); PRESS = RGB(220, 223, 230);
    ICON = RGB(60, 66, 80); DISABLED = RGB(175, 180, 190);
  } else {
    ACCENT = RGB(140, 150, 255); ACCENT_HOT = RGB(165, 173, 255); ACCENT_SOFT = RGB(50, 53, 88); ACCENT_LINE = RGB(72, 78, 130); ON_ACCENT = RGB(18, 20, 38);
    BG = RGB(28, 29, 32); PANEL = RGB(38, 40, 44); BAR = RGB(43, 45, 49); TABBAR = RGB(24, 25, 28); SURFACE = RGB(30, 31, 34);
    LINE = RGB(64, 67, 74); TEXT = RGB(230, 232, 236); MUTED = RGB(152, 158, 170); HOVER = RGB(60, 63, 70); PRESS = RGB(76, 79, 87);
    ICON = RGB(206, 210, 218); DISABLED = RGB(102, 106, 115);
  }
}
struct ThemeInit { ThemeInit() { SetTheme(false); } };
inline ThemeInit g_themeInit;

/** โหลดฟอนต์ UI ที่ฝังอยู่ใน exe (Sarabun, Prompt) ให้ใช้ได้เฉพาะในโปรแกรมนี้ ไม่ติดตั้งลงเครื่อง */
inline bool g_fontsLoaded = false;
inline void LoadEmbeddedFonts() {
  HINSTANCE inst = GetModuleHandleW(nullptr);
  int ok = 0;
  for (int id = 201; id <= 203; id++) {
    HRSRC r = FindResourceW(inst, MAKEINTRESOURCEW(id), RT_RCDATA);
    HGLOBAL g = r ? LoadResource(inst, r) : nullptr;
    DWORD n = 0;
    if (g && AddFontMemResourceEx(LockResource(g), SizeofResource(inst, r), nullptr, &n) && n) ok++;
  }
  g_fontsLoaded = ok == 3;
}
/** เนื้อหาใช้ Sarabun, หัวข้อและแท็บใช้ Prompt. ถ้าโหลดฟอนต์ที่ฝังไว้ไม่ได้จะกลับไปใช้ Segoe UI */
inline void InitFonts() {
  auto mk = [](int pt, int weight, const wchar_t* face) {
    return CreateFontW(-MulDiv(pt, g_dpi, 72), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face);
  };
  for (HFONT f : {g_font, g_fontBold, g_fontSmall, g_fontTitle}) if (f) DeleteObject(f);
  if (g_fontsLoaded) {
    g_font = mk(10, FW_NORMAL, L"Sarabun");
    g_fontSmall = mk(9, FW_NORMAL, L"Sarabun");
    g_fontBold = mk(9, FW_MEDIUM, L"Prompt Medium");
    g_fontTitle = mk(12, FW_SEMIBOLD, L"Prompt SemiBold");
  } else {
    g_font = mk(9, FW_NORMAL, L"Segoe UI");
    g_fontSmall = mk(8, FW_NORMAL, L"Segoe UI");
    g_fontBold = mk(9, FW_SEMIBOLD, L"Segoe UI");
    g_fontTitle = mk(12, FW_SEMIBOLD, L"Segoe UI");
  }
}

inline void FillRc(HDC dc, const RECT& rc, COLORREF c) {
  SetBkColor(dc, c);
  ExtTextOutW(dc, 0, 0, ETO_OPAQUE, &rc, nullptr, 0, nullptr);
}

inline void Text(HDC dc, const std::wstring& s, RECT rc, COLORREF color, UINT fmt = DT_LEFT, HFONT font = nullptr) {
  HGDIOBJ old = SelectObject(dc, font ? font : g_font);
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, color);
  DrawTextW(dc, s.c_str(), (int)s.size(), &rc, fmt | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
  SelectObject(dc, old);
}

inline int TextW(HDC dc, const std::wstring& s, HFONT font = nullptr) {
  HGDIOBJ old = SelectObject(dc, font ? font : g_font);
  SIZE sz{};
  GetTextExtentPoint32W(dc, s.c_str(), (int)s.size(), &sz);
  SelectObject(dc, old);
  return sz.cx;
}

inline void RoundPath(GraphicsPath& p, const RectF& r, float rad) {
  float d = rad * 2;
  if (d > r.Width) d = r.Width;
  if (d > r.Height) d = r.Height;
  p.AddArc(r.X, r.Y, d, d, 180, 90);
  p.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90);
  p.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90);
  p.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90);
  p.CloseFigure();
}

inline void FillRound(HDC dc, const RECT& rc, int rad, Color fill, const Color* border = nullptr) {
  Graphics g(dc);
  g.SetSmoothingMode(SmoothingModeAntiAlias);
  RectF r((float)rc.left, (float)rc.top, (float)(rc.right - rc.left - 1), (float)(rc.bottom - rc.top - 1));
  GraphicsPath p;
  RoundPath(p, r, (float)rad);
  SolidBrush b(fill);
  g.FillPath(&b, &p);
  if (border) { Pen pen(*border, 1); g.DrawPath(&pen, &p); }
}

// ---------- icons: SVG path data (24x24 grid, stroked) ----------
inline const char* IconData(const std::string& name) {
  static const std::map<std::string, const char*> m = {
    {"open", "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"},
    {"save", "M5 3h11l3 3v13a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2zM8 3v5h7V3M7 21v-7h10v7"},
    {"print", "M7 9V3h10v6M7 18H4v-7a2 2 0 0 1 2-2h12a2 2 0 0 1 2 2v7h-3M7 14h10v7H7z"},
    {"up", "M6 15l6-6 6 6"}, {"down", "M6 9l6 6 6-6"},
    {"minus", "M4 12a8 8 0 1 0 16 0a8 8 0 1 0-16 0M8 12h8"},
    {"plus", "M4 12a8 8 0 1 0 16 0a8 8 0 1 0-16 0M8 12h8M12 8v8"},
    {"rotate", "M20 11a8 8 0 1 0-2.3 6.3M20 4v7h-7"}, {"rotl", "M4 11a8 8 0 1 1 2.3 6.3M4 4v7h7"},
    {"search", "M4 11a7 7 0 1 0 14 0a7 7 0 1 0-14 0M21 21l-4.3-4.3"},
    {"text", "M5 7V4h14v3M12 4v16M9 20h6"},
    {"pen", "M4 20l1-5L16 4l4 4L9 19zM14 6l4 4"},
    {"highlight", "M9 14l8-9 4 4-9 8zM9 14l-3 3v3h3l3-3M3 21h9"},
    {"image", "M4 5h16v14H4zM4 16l5-5 4 4 3-3 4 4M8 9h.5"},
    {"sign", "M3 17c3-6 5-10 7-10c2 0 0 8 2 8c2 0 2-4 4-4c2 0 1 4 5 4M3 21h18"},
    {"merge", "M4 3h9v5M4 3v14h5M11 8h9v13h-9z"},
    {"split", "M4 3h7v18H4zM13 3h7v18h-7zM15 12h3M6 12h3"},
    {"pages", "M6 3h9l4 4v14H6zM15 3v4h4"},
    {"create", "M6 3h9l4 4v14H6zM15 3v4h4M12 11v6M9 14h6"},
    {"plug", "M9 7V3M15 7V3M7 7h10v4a5 5 0 0 1-10 0zM12 16v5"},
    {"undo", "M9 14L4 9l5-5M4 9h10a6 6 0 0 1 0 12h-3"},
    {"close", "M6 6l12 12M18 6L6 18"},
    {"trash", "M4 7h16M9 7V4h6v3M6 7l1 14h10l1-14"},
    {"thumbs", "M5 3h9v12H5zM10 9h9v12h-9z"},
    {"fitw", "M3 4v16M21 4v16M7 12h10M7 12l3-3M7 12l3 3M17 12l-3-3M17 12l-3 3"},
    {"fitp", "M5 3h14v18H5zM12 7v10M12 7l-2.5 2.5M12 7l2.5 2.5M12 17l-2.5-2.5M12 17l2.5-2.5"},
    {"lock", "M6 11h12v10H6zM8 11V8a4 4 0 0 1 8 0"},
    {"number", "M6 3h12v18H6zM10 17h4"},
    {"water", "M12 3c4 5 6 8 6 11a6 6 0 0 1-12 0c0-3 2-6 6-11z"},
    {"word", "M6 3h9l4 4v14H6zM15 3v4h4M9 12l1.5 6 1.5-4 1.5 4 1.5-6"},
    {"cursor", "M6 3l12 9-5.5 1 3 6-2 1-3-6L6 18z"},
    {"menu", "M4 6h16M4 12h16M4 18h16"},
    {"add", "M12 5v14M5 12h14"},
    {"sub", "M5 12h14"}, {"check", "M5 12.5l4.5 4.5L19 7"}, {"chev", "M9 6l6 6-6 6"}, {"grid", "M4 4h7v7H4zM13 4h7v7h-7zM4 13h7v7H4zM13 13h7v7h-7z"}, {"bookmark", "M7 3h10v18l-5-4.5L7 21z"}, {"stamp", "M9 3h6v4.5l2 4.5v3H7v-3l2-4.5zM5 20h14M7 15h10"}, {"crop", "M7 3v14h14M3 7h14v14"}, {"headfoot", "M5 3h14v18H5zM8 7h8M8 17h8"}, {"gear", "M12 8.5a3.5 3.5 0 1 0 0 7a3.5 3.5 0 0 0 0-7zM12 3v2.5M12 18.5V21M3 12h2.5M18.5 12H21M5.6 5.6l1.8 1.8M16.6 16.6l1.8 1.8M5.6 18.4l1.8-1.8M16.6 7.4l1.8-1.8"}, {"redact", "M4 6h16v4H4zM4 14h9v4H4zM16 14h4v4h-4z"}, {"compare", "M4 4h7v16H4zM13 4h7v16h-7zM6.5 9h2M6.5 12h2M15.5 9h2M15.5 15h2"}, {"compress", "M12 3v7M9 7l3 3l3-3M12 21v-7M9 17l3-3l3 3M4 12h16"}, {"link", "M10 14a4 4 0 0 0 5.7 0l3-3a4 4 0 0 0-5.7-5.7l-1 1M14 10a4 4 0 0 0-5.7 0l-3 3a4 4 0 0 0 5.7 5.7l1-1"}, {"hand", "M8 12V5.5a1.5 1.5 0 0 1 3 0V11M11 10.5v-6a1.5 1.5 0 0 1 3 0v6.5M14 11V6a1.5 1.5 0 0 1 3 0v8.5c0 3.8-2.4 6.5-6 6.5c-2.6 0-4.2-1.3-5.6-3.8L3.6 13.6a1.5 1.5 0 0 1 2.6-1.5L8 14.5"},
    {"al", "M4 6h16M4 10h10M4 14h16M4 18h10"}, {"ac", "M4 6h16M7 10h10M4 14h16M7 18h10"},
    {"ar", "M4 6h16M10 10h10M4 14h16M10 18h10"}, {"aj", "M4 6h16M4 10h16M4 14h16M4 18h16"},
    {"note", "M5 4h14v11l-5 5H5zM14 20v-5h5M8 9h8M8 12.5h5"},
    {"editobj", "M4 5h10M9 5v9M4 19h6M14 14l6-6 2 2-6 6h-2z"},
    {"seal", "M12 3a6 6 0 1 0 0 12a6 6 0 1 0 0-12M8.5 14.2L7 21l5-2.5 5 2.5-1.5-6.8M9.3 9.2l2 2 3.6-3.6"},
    {"sun", "M8 12a4 4 0 1 0 8 0a4 4 0 1 0-8 0M12 2v2.5M12 19.5V22M2 12h2.5M19.5 12H22M5 5l1.7 1.7M17.3 17.3L19 19M5 19l1.7-1.7M17.3 6.7L19 5"},
    {"moon", "M20 14.5A8.5 8.5 0 1 1 9.5 4a6.5 6.5 0 0 0 10.5 10.5z"},
    {"book", "M12 6.5C10 5 7 4.5 3.5 4.5v13.5c3.5 0 6.5.5 8.5 2c2-1.5 5-2 8.5-2V4.5C17 4.5 14 5 12 6.5zM12 6.5V20"},
  };
  auto it = m.find(name);
  return it == m.end() ? "" : it->second;
}

// SVG elliptical arc (endpoint form) -> cubic beziers
inline void SvgArc(GraphicsPath& p, PointF& cur, float rx, float ry, float phiDeg, bool large, bool sweep, float x, float y) {
  const double PI = 3.14159265358979323846;
  if (rx == 0 || ry == 0) { p.AddLine(cur, PointF(x, y)); cur = PointF(x, y); return; }
  double phi = phiDeg * PI / 180, cp = cos(phi), sp = sin(phi);
  double dx = (cur.X - x) / 2.0, dy = (cur.Y - y) / 2.0;
  double x1 = cp * dx + sp * dy, y1 = -sp * dx + cp * dy;
  double rxa = fabs(rx), rya = fabs(ry);
  double lam = x1 * x1 / (rxa * rxa) + y1 * y1 / (rya * rya);
  if (lam > 1) { rxa *= sqrt(lam); rya *= sqrt(lam); }
  double num = rxa * rxa * rya * rya - rxa * rxa * y1 * y1 - rya * rya * x1 * x1;
  double den = rxa * rxa * y1 * y1 + rya * rya * x1 * x1;
  double co = sqrt(max(0.0, num / den)) * (large == sweep ? -1 : 1);
  double cxp = co * rxa * y1 / rya, cyp = -co * rya * x1 / rxa;
  double cx = cp * cxp - sp * cyp + (cur.X + x) / 2.0, cy = sp * cxp + cp * cyp + (cur.Y + y) / 2.0;
  auto ang = [](double ux, double uy, double vx, double vy) {
    double a = atan2(ux * vy - uy * vx, ux * vx + uy * vy);
    return a;
  };
  double t1 = ang(1, 0, (x1 - cxp) / rxa, (y1 - cyp) / rya);
  double dt = ang((x1 - cxp) / rxa, (y1 - cyp) / rya, (-x1 - cxp) / rxa, (-y1 - cyp) / rya);
  if (!sweep && dt > 0) dt -= 2 * PI;
  if (sweep && dt < 0) dt += 2 * PI;
  int segs = (int)ceil(fabs(dt) / (PI / 2) - 1e-9);
  if (segs < 1) segs = 1;
  double d = dt / segs, k = 4.0 / 3.0 * tan(d / 4);
  auto pt = [&](double t, double ox, double oy) {
    double ex = rxa * (cos(t) + ox), ey = rya * (sin(t) + oy);
    return PointF((float)(cp * ex - sp * ey + cx), (float)(sp * ex + cp * ey + cy));
  };
  for (int i = 0; i < segs; i++) {
    double a = t1 + i * d, b = a + d;
    PointF p0 = pt(a, 0, 0), p3 = pt(b, 0, 0);
    PointF c1 = pt(a, -k * sin(a) - 0, 0), c2 = pt(b, 0, 0);
    // control points: P0 + k*T0, P3 - k*T3 (ในพิกัดวงรี)
    c1 = PointF((float)(cp * (rxa * (cos(a) - k * sin(a))) - sp * (rya * (sin(a) + k * cos(a))) + cx),
                (float)(sp * (rxa * (cos(a) - k * sin(a))) + cp * (rya * (sin(a) + k * cos(a))) + cy));
    c2 = PointF((float)(cp * (rxa * (cos(b) + k * sin(b))) - sp * (rya * (sin(b) - k * cos(b))) + cx),
                (float)(sp * (rxa * (cos(b) + k * sin(b))) + cp * (rya * (sin(b) - k * cos(b))) + cy));
    p.AddBezier(p0, c1, c2, p3);
  }
  cur = PointF(x, y);
}

inline void ParseSvgPath(const char* d, GraphicsPath& path) {
  const char* s = d;
  PointF cur(0, 0), start(0, 0);
  char cmd = 0;
  auto skip = [&]() { while (*s == ' ' || *s == ',') s++; };
  auto isNum = [&]() { skip(); return (*s >= '0' && *s <= '9') || *s == '-' || *s == '.' || *s == '+'; };
  auto num = [&]() -> float {
    skip();
    char* end = nullptr;
    float v = strtof(s, &end);
    s = end;
    return v;
  };
  while (true) {
    skip();
    if (!*s) break;
    if (isalpha((unsigned char)*s)) cmd = *s++;
    else if (cmd == 'M') cmd = 'L';
    else if (cmd == 'm') cmd = 'l';
    bool rel = cmd >= 'a';
    float ox = rel ? cur.X : 0, oy = rel ? cur.Y : 0;
    switch (cmd) {
      case 'M': case 'm': { float x = num() + ox, y = num() + oy; path.StartFigure(); cur = start = PointF(x, y); break; }
      case 'L': case 'l': { PointF n(num() + ox, num() + oy); path.AddLine(cur, n); cur = n; break; }
      case 'H': case 'h': { PointF n(num() + ox, cur.Y); path.AddLine(cur, n); cur = n; break; }
      case 'V': case 'v': { PointF n(cur.X, num() + oy); path.AddLine(cur, n); cur = n; break; }
      case 'C': case 'c': {
        float a = num(), b = num(), c = num(), e = num(), f = num(), g = num();
        PointF c1(a + ox, b + oy), c2(c + ox, e + oy), n(f + ox, g + oy);
        path.AddBezier(cur, c1, c2, n);
        cur = n;
        break;
      }
      case 'A': case 'a': {
        float rx = num(), ry = num(), rot = num(), fl = num(), fs = num(), x = num() + ox, y = num() + oy;
        SvgArc(path, cur, rx, ry, rot, fl != 0, fs != 0, x, y);
        break;
      }
      case 'Z': case 'z': path.CloseFigure(); cur = start; break;
      default: return;
    }
    if (cmd != 'Z' && cmd != 'z' && !isNum() && !isalpha((unsigned char)*s) && *s) return;
  }
}

inline void DrawIcon(HDC dc, const std::string& name, int x, int y, int size, Color color, float stroke = 1.7f) {
  static std::map<std::string, GraphicsPath*> cache;
  GraphicsPath*& p = cache[name];
  if (!p) { p = new GraphicsPath(); ParseSvgPath(IconData(name), *p); }
  Graphics g(dc);
  g.SetSmoothingMode(SmoothingModeAntiAlias);
  g.TranslateTransform((float)x, (float)y);
  g.ScaleTransform(size / 24.0f, size / 24.0f);
  Pen pen(color, stroke);
  pen.SetLineJoin(LineJoinRound);
  pen.SetStartCap(LineCapRound);
  pen.SetEndCap(LineCapRound);
  g.DrawPath(&pen, p);
}

// ---------- custom scrollbar (บาง มน ไม่มีปุ่มลูกศร) ----------
struct ScrollBar {
  RECT rc{};
  bool vert = true, hot = false, drag = false;
  int total = 0, page = 0, pos = 0, dragOff = 0;

  int MaxPos() const { return max(0, total - page); }
  bool Visible() const { return total > page && page > 0; }
  int Len() const { return vert ? rc.bottom - rc.top : rc.right - rc.left; }
  int ThumbLen() const { return max(S(36), (int)((double)Len() * page / max(1, total))); }
  RECT Thumb() const {
    int tl = ThumbLen(), off = MaxPos() ? (int)((double)(Len() - tl) * pos / MaxPos()) : 0;
    RECT t = rc;
    if (vert) { t.top = rc.top + off; t.bottom = t.top + tl; } else { t.left = rc.left + off; t.right = t.left + tl; }
    return t;
  }
  bool Hit(POINT pt) const { return Visible() && PtInRect(&rc, pt); }
  /** เริ่มลาก (หรือกระโดดไปตำแหน่งที่คลิกถ้าคลิกนอก thumb); คืนตำแหน่งใหม่ */
  int Begin(POINT pt) {
    RECT t = Thumb();
    int p = vert ? pt.y : pt.x, t0 = vert ? t.top : t.left;
    drag = true;
    dragOff = PtInRect(&t, pt) ? p - t0 : ThumbLen() / 2;
    return Track(pt);
  }
  int Track(POINT pt) const {
    int p = (vert ? pt.y - rc.top : pt.x - rc.left) - dragOff, span = Len() - ThumbLen();
    if (span <= 0) return 0;
    return min(MaxPos(), max(0, (int)((double)p * MaxPos() / span)));
  }
  void Draw(HDC dc) const {
    if (!Visible()) return;
    RECT t = Thumb();
    int pad = (hot || drag) ? S(2) : S(4);
    if (vert) { t.left += pad; t.right -= S(2); t.top += S(2); t.bottom -= S(2); }
    else { t.top += pad; t.bottom -= S(2); t.left += S(2); t.right -= S(2); }
    BYTE v = g_dark ? 175 : 95;
    FillRound(dc, t, S(6), Color((hot || drag) ? 170 : 110, v, (BYTE)(v + 6), (BYTE)(v + 18)));
  }
};

// ---------- modal helpers ----------
// กล่องโต้ตอบกลางของโปรแกรม: สีตามธีม (พื้น ข้อความ ช่องพิมพ์ รายการ) และปุ่มที่โปรแกรมวาดเอง
inline void DarkTitle(HWND h);
inline COLORREF ModalBg() { return g_dark ? RGB(43, 45, 49) : RGB(255, 255, 255); }
inline COLORREF ModalField() { return g_dark ? RGB(30, 31, 34) : RGB(255, 255, 255); }
inline HBRUSH ModalBrush(bool field) {
  static HBRUSH b[2] = {nullptr, nullptr}; static COLORREF c[2] = {0xFFFFFFFF, 0xFFFFFFFF};
  COLORREF want = field ? ModalField() : ModalBg();
  if (!b[field] || c[field] != want) { if (b[field]) DeleteObject(b[field]); b[field] = CreateSolidBrush(want); c[field] = want; }
  return b[field];
}
/** วาดปุ่มกดของกล่องโต้ตอบ (ปุ่มแบบ BS_OWNERDRAW): มุมมน สีตามธีม ปุ่มหลัก (มี prop WPdfPrimary) เป็นสีเน้น */
inline void DrawModalButton(DRAWITEMSTRUCT* di) {
  bool primary = GetPropW(di->hwndItem, L"WPdfPrimary") != nullptr, down = (di->itemState & ODS_SELECTED) != 0;
  bool off = (di->itemState & ODS_DISABLED) != 0, focus = (di->itemState & ODS_FOCUS) != 0;
  RECT r = di->rcItem;
  FillRect(di->hDC, &r, ModalBrush(false));
  InflateRect(&r, -1, -1);
  Color bd = C(focus ? ACCENT : LINE);
  if (primary && !off) FillRound(di->hDC, r, S(6), C(down ? ACCENT_HOT : ACCENT));
  else FillRound(di->hDC, r, S(6), C(down ? PRESS : ModalBg()), &bd);
  wchar_t t[160] = L""; GetWindowTextW(di->hwndItem, t, 160);
  Text(di->hDC, t, r, off ? DISABLED : primary ? ON_ACCENT : TEXT, DT_CENTER, g_fontBold);
}
/** วาดช่องติ๊กหรือปุ่มตัวเลือก (ใช้กับ NM_CUSTOMDRAW ของปุ่ม): สถานะยังเป็นของตัวควบคุมเอง จึงใช้ BM_GETCHECK ได้ตามปกติ */
inline void DrawModalCheck(HWND h, HDC dc, RECT r) {
  bool radio = (GetWindowLongW(h, GWL_STYLE) & 0xF) == BS_AUTORADIOBUTTON || (GetWindowLongW(h, GWL_STYLE) & 0xF) == BS_RADIOBUTTON;
  bool on = SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED, off = !IsWindowEnabled(h), focus = GetFocus() == h;
  FillRect(dc, &r, ModalBrush(false));
  int sz = S(16), bx = r.left + 1, by = (r.top + r.bottom - sz) / 2;
  RECT b{bx, by, bx + sz, by + sz};
  COLORREF edge = off ? DISABLED : focus ? ACCENT : g_dark ? RGB(120, 124, 134) : RGB(140, 146, 158);
  COLORREF fill = on && !off ? ACCENT : ModalField();
  Color ec = C(on && !off ? ACCENT : edge);
  FillRound(dc, b, radio ? sz / 2 : S(4), C(fill), &ec);
  if (on && radio) { RECT d{bx + sz / 2 - S(3), by + sz / 2 - S(3), bx + sz / 2 + S(3), by + sz / 2 + S(3)}; FillRound(dc, d, S(3), C(off ? DISABLED : ON_ACCENT)); }
  else if (on) DrawIcon(dc, "check", bx + S(2), by + S(2), sz - S(4), C(off ? DISABLED : ON_ACCENT), 2.6f);
  wchar_t t[200] = L""; GetWindowTextW(h, t, 200);
  RECT tr{bx + sz + S(7), r.top, r.right, r.bottom};
  Text(dc, t, tr, off ? DISABLED : TEXT, DT_LEFT, (HFONT)SendMessageW(h, WM_GETFONT, 0, 0));
}
/** รายการเลือก (COMBOBOX แบบ dropdown list) ที่วาดช่องปิดเองตามธีม: กรอบมุมมน ข้อความที่เลือก และลูกศร */
inline LRESULT CALLBACK ThemedComboProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  WNDPROC old = (WNDPROC)GetPropW(h, L"WPdfOldProc");
  if (m == WM_ERASEBKGND) return 1;
  if (m == WM_PAINT) {
    PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
    RECT r; GetClientRect(h, &r);
    FillRect(dc, &r, ModalBrush(false));
    bool off = !IsWindowEnabled(h), focus = GetFocus() == h;
    Color bd = C(focus ? ACCENT : LINE);
    RECT b = r; InflateRect(&b, -1, -1);
    FillRound(dc, b, S(5), C(off ? ModalBg() : ModalField()), &bd);
    int sel = (int)SendMessageW(h, CB_GETCURSEL, 0, 0);
    if (sel >= 0 && SendMessageW(h, CB_GETLBTEXTLEN, sel, 0) < 500) {
      wchar_t t[512] = L""; SendMessageW(h, CB_GETLBTEXT, sel, (LPARAM)t);
      RECT tr{r.left + S(8), r.top, r.right - S(24), r.bottom};
      Text(dc, t, tr, off ? DISABLED : TEXT, DT_LEFT, (HFONT)SendMessageW(h, WM_GETFONT, 0, 0));
    }
    DrawIcon(dc, "down", r.right - S(20), (r.top + r.bottom - S(12)) / 2, S(12), C(off ? DISABLED : MUTED), 2.0f);
    EndPaint(h, &ps);
    return 0;
  }
  if (m == WM_NCDESTROY) { RemovePropW(h, L"WPdfOldProc"); SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)old); }
  return old ? CallWindowProcW(old, h, m, w, l) : DefWindowProcW(h, m, w, l);
}
inline void ThemeCombo(HWND h) {
  if (GetPropW(h, L"WPdfOldProc")) return;
  SetPropW(h, L"WPdfOldProc", (HANDLE)GetWindowLongPtrW(h, GWLP_WNDPROC));
  SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)ThemedComboProc);
}
struct ModalState {
  bool done = false;
  int result = 0;
  HWND edit = nullptr;
  std::vector<std::vector<PointF>>* strokes = nullptr;
  bool drawing = false;
  RECT pad{};
  std::function<void(int)> onCmd;   // ปุ่มอื่นนอกจาก ตกลง/ยกเลิก ของกล่องนั้น (ส่งรหัสปุ่มมา)
};

inline LRESULT CALLBACK ModalProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  ModalState* st = (ModalState*)GetWindowLongPtrW(h, GWLP_USERDATA);
  switch (m) {
    case WM_COMMAND:
      if (st && (LOWORD(w) == IDOK || LOWORD(w) == IDCANCEL)) { st->result = LOWORD(w); st->done = true; return 0; }
      if (st && st->onCmd && HIWORD(w) == BN_CLICKED) { st->onCmd(LOWORD(w)); return 0; }
      if (st && LOWORD(w) == 100 && st->strokes) { st->strokes->clear(); InvalidateRect(h, nullptr, TRUE); return 0; }
      break;
    case WM_CLOSE:
      if (st) { st->result = IDCANCEL; st->done = true; }
      return 0;
    case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN:
      SetBkMode((HDC)w, TRANSPARENT); SetTextColor((HDC)w, TEXT);
      return (LRESULT)ModalBrush(false);
    case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX:
      SetBkColor((HDC)w, ModalField()); SetTextColor((HDC)w, TEXT);
      return (LRESULT)ModalBrush(true);
    case WM_ERASEBKGND: { RECT cr; GetClientRect(h, &cr); FillRect((HDC)w, &cr, ModalBrush(false)); return 1; }
    case WM_DRAWITEM: {  // ปุ่มของกล่องโต้ตอบ: วาดเองให้เข้ากับธีม ปุ่มหลักเป็นสีเน้น
      DRAWITEMSTRUCT* di = (DRAWITEMSTRUCT*)l;
      if (di->CtlType != ODT_BUTTON) break;
      DrawModalButton(di);
      return TRUE;
    }
    case WM_LBUTTONDOWN:
      if (st && st->strokes) {
        POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        if (PtInRect(&st->pad, pt)) {
          SetCapture(h);
          st->drawing = true;
          st->strokes->push_back({PointF((float)pt.x, (float)pt.y)});
        }
      }
      return 0;
    case WM_MOUSEMOVE:
      if (st && st->drawing) {
        POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        pt.x = min(max(pt.x, st->pad.left), st->pad.right);
        pt.y = min(max(pt.y, st->pad.top), st->pad.bottom);
        st->strokes->back().push_back(PointF((float)pt.x, (float)pt.y));
        InvalidateRect(h, &st->pad, FALSE);
      }
      return 0;
    case WM_LBUTTONUP:
      if (st && st->drawing) { st->drawing = false; ReleaseCapture(); }
      return 0;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(h, &ps);
      if (st && st->strokes) {
        // วาดลงบิตแมปในหน่วยความจำก่อนแล้วค่อยส่งขึ้นจอทีเดียว ไม่งั้นจะกะพริบทุกครั้งที่ลากเมาส์
        int pw = st->pad.right - st->pad.left, ph = st->pad.bottom - st->pad.top;
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, pw, ph);
        HGDIOBJ oldBmp = SelectObject(mem, bmp);
        {
          Graphics g(mem);
          g.SetSmoothingMode(SmoothingModeAntiAlias);
          g.TranslateTransform((REAL)-st->pad.left, (REAL)-st->pad.top);
          SolidBrush white(Color(255, 255, 255));
          g.FillRectangle(&white, (INT)st->pad.left, (INT)st->pad.top, pw, ph);
          Pen border(Color(160, 165, 175), 1);
          border.SetDashStyle(DashStyleDash);
          g.DrawRectangle(&border, (INT)st->pad.left, (INT)st->pad.top, pw - 1, ph - 1);
          Pen pen(Color(20, 30, 90), (REAL)S(2) + 0.5f);
          pen.SetLineJoin(LineJoinRound);
          pen.SetStartCap(LineCapRound);
          pen.SetEndCap(LineCapRound);
          for (auto& s : *st->strokes) {
            if (s.size() > 1) g.DrawLines(&pen, s.data(), (INT)s.size());
          }
        }
        BitBlt(dc, st->pad.left, st->pad.top, pw, ph, mem, 0, 0, SRCCOPY);
        SelectObject(mem, oldBmp); DeleteObject(bmp); DeleteDC(mem);
      }
      EndPaint(h, &ps);
      return 0;
    }
  }
  return DefWindowProcW(h, m, w, l);
}

inline HWND CreateModal(HWND owner, const wchar_t* title, int w, int h, ModalState* st) {
  static bool reg = false;
  HINSTANCE inst = GetModuleHandleW(nullptr);
  if (!reg) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = ModalProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    wc.lpszClassName = L"WPdfModal";
    RegisterClassW(&wc);
    reg = true;
  }
  RECT o;
  GetWindowRect(owner, &o);
  RECT r{0, 0, S(w), S(h)};
  AdjustWindowRect(&r, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE);
  int ww = r.right - r.left, hh = r.bottom - r.top;
  HWND d = CreateWindowExW(WS_EX_DLGMODALFRAME, L"WPdfModal", title, WS_POPUP | WS_CAPTION | WS_SYSMENU,
                           o.left + (o.right - o.left - ww) / 2, o.top + (o.bottom - o.top - hh) / 2, ww, hh, owner, nullptr, inst, nullptr);
  SetWindowLongPtrW(d, GWLP_USERDATA, (LONG_PTR)st);
  DarkTitle(d);
  return d;
}

inline HWND Child(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id) {
  // ปุ่มกดธรรมดาเปลี่ยนเป็นแบบที่กล่องโต้ตอบวาดเอง (ดู WM_DRAWITEM ใน ModalProc); ช่องพิมพ์ใช้ขอบเรียบแทนขอบนูนสีสว่าง
  DWORD type = style & 0xF;
  bool push = wcscmp(cls, L"BUTTON") == 0 && (type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON);
  if (push) style = (style & ~0xFul) | BS_OWNERDRAW;
  if (wcscmp(cls, L"EDIT") == 0) style |= WS_BORDER;
  HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style,
                           S(x), S(y), S(w), S(h), parent, (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
  SendMessageW(c, WM_SETFONT, (WPARAM)g_font, TRUE);
  if (push && type == BS_DEFPUSHBUTTON) SetPropW(c, L"WPdfPrimary", (HANDLE)1);
  return c;
}

inline int RunModal(HWND owner, HWND dlg, ModalState* st) {
  EnableWindow(owner, FALSE);
  ShowWindow(dlg, SW_SHOW);
  MSG msg;
  while (!st->done) {
    BOOL r = GetMessageW(&msg, nullptr, 0, 0);
    if (r <= 0) { if (r == 0) PostQuitMessage((int)msg.wParam); st->result = IDCANCEL; break; }
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) { st->result = IDCANCEL; break; }
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN && st->edit &&
        !(GetWindowLongW(st->edit, GWL_STYLE) & ES_MULTILINE)) { st->result = IDOK; break; }
    if (!IsDialogMessageW(dlg, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
  }
  EnableWindow(owner, TRUE);
  SetForegroundWindow(owner);
  return st->result;
}

/** กล่องรับข้อความ; คืน true เมื่อกดตกลง */
inline bool InputBox(HWND owner, const wchar_t* title, const wchar_t* prompt, std::wstring& value, bool multiline = false, bool password = false) {
  ModalState st;
  int h = multiline ? 230 : 130;
  HWND d = CreateModal(owner, title, 420, h, &st);
  Child(d, L"STATIC", prompt, 0, 14, 12, 392, 20, -1);
  DWORD es = WS_TABSTOP | ES_AUTOHSCROLL | (password ? ES_PASSWORD : 0);
  if (multiline) es = WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL;
  st.edit = Child(d, L"EDIT", value.c_str(), es, 14, 36, 392, multiline ? 140 : 24, 101);
  Child(d, L"BUTTON", T(L"ตกลง"), WS_TABSTOP | BS_DEFPUSHBUTTON, 226, h - 40, 86, 28, IDOK);
  Child(d, L"BUTTON", T(L"ยกเลิก"), WS_TABSTOP, 320, h - 40, 86, 28, IDCANCEL);
  SetFocus(st.edit);
  SendMessageW(st.edit, EM_SETSEL, 0, -1);
  bool ok = RunModal(owner, d, &st) == IDOK;
  if (ok) {
    int n = GetWindowTextLengthW(st.edit);
    value.resize(n);
    if (n) GetWindowTextW(st.edit, &value[0], n + 1);
  }
  DestroyWindow(d);
  return ok;
}

/** กล่องวาดลายเซ็น; strokes เป็นพิกัดพิกเซล (y ลงล่าง) */
inline bool SignaturePad(HWND owner, std::vector<std::vector<PointF>>& strokes) {
  ModalState st;
  st.strokes = &strokes;
  HWND d = CreateModal(owner, T(L"เซ็นเอกสาร"), 520, 300, &st);
  Child(d, L"STATIC", T(L"วาดลายเซ็นในกรอบด้วยเมาส์ ปากกา หรือนิ้ว"), 0, 14, 10, 490, 20, -1);
  st.pad = RECT{S(14), S(36), S(506), S(246)};
  Child(d, L"BUTTON", T(L"ล้าง"), WS_TABSTOP, 14, 258, 86, 28, 100);
  Child(d, L"BUTTON", T(L"วางลายเซ็น"), WS_TABSTOP | BS_DEFPUSHBUTTON, 312, 258, 100, 28, IDOK);
  Child(d, L"BUTTON", T(L"ยกเลิก"), WS_TABSTOP, 420, 258, 86, 28, IDCANCEL);
  bool ok = RunModal(owner, d, &st) == IDOK;
  DestroyWindow(d);
  size_t pts = 0;
  for (auto& s : strokes) pts += s.size();
  return ok && pts > 1;
}

// ---------- กล่องข้อความที่โปรแกรมวาดเอง (ใช้แทน MessageBox ของ Windows: สีตามธีม ฟอนต์และปุ่มแบบเดียวกับโปรแกรม) ----------
/** แถบชื่อหน้าต่างสีมืดเมื่อใช้ธีมมืด (Windows 10 ขึ้นไป; รุ่นเก่าจะเมินคำสั่งนี้) */
inline void DarkTitle(HWND h) {
  static HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
  typedef HRESULT(WINAPI* Fn)(HWND, DWORD, LPCVOID, DWORD);
  static Fn f = dwm ? (Fn)(void*)GetProcAddress(dwm, "DwmSetWindowAttribute") : nullptr;
  BOOL on = g_dark;
  if (f && f(h, 20, &on, sizeof on) != 0) f(h, 19, &on, sizeof on);
}
struct MsgState {
  bool done = false; int result = 0, hot = -1, cancelId = 0;
  std::wstring text; UINT icon = 0;
  std::vector<std::pair<int, std::wstring>> btns; std::vector<RECT> rc; RECT rcText{};
};
inline LRESULT CALLBACK MsgProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  MsgState* st = (MsgState*)GetWindowLongPtrW(h, GWLP_USERDATA);
  if (!st) return DefWindowProcW(h, m, w, l);
  auto hit = [&](POINT p) { for (size_t i = 0; i < st->rc.size(); i++) if (PtInRect(&st->rc[i], p)) return (int)i; return -1; };
  switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps; HDC pdc = BeginPaint(h, &ps);
      RECT cr; GetClientRect(h, &cr);
      HDC dc = CreateCompatibleDC(pdc); HBITMAP bmp = CreateCompatibleBitmap(pdc, cr.right, cr.bottom); HGDIOBJ old = SelectObject(dc, bmp);
      COLORREF bg = g_dark ? RGB(43, 45, 49) : RGB(255, 255, 255), foot = g_dark ? RGB(36, 38, 42) : RGB(245, 246, 249);
      FillRc(dc, cr, bg);
      RECT fr{0, cr.bottom - S(60), cr.right, cr.bottom}; FillRc(dc, fr, foot);
      RECT fl{0, fr.top, cr.right, fr.top + 1}; FillRc(dc, fl, LINE);
      // ไอคอนวงกลมตามชนิดของข้อความ
      COLORREF ic = st->icon == MB_ICONWARNING ? RGB(217, 150, 10) : st->icon == MB_ICONERROR ? BRAND_RED : ACCENT;
      const wchar_t* glyph = st->icon == MB_ICONQUESTION ? L"?" : st->icon == MB_ICONINFORMATION ? L"i" : L"!";
      { Graphics g(dc); g.SetSmoothingMode(SmoothingModeAntiAlias); SolidBrush b(C(ic)); g.FillEllipse(&b, (REAL)S(24), (REAL)S(24), (REAL)S(40), (REAL)S(40)); }
      Text(dc, glyph, RECT{S(24), S(24), S(64), S(64)}, st->icon == MB_ICONWARNING ? RGB(40, 30, 6) : ON_ACCENT, DT_CENTER, g_fontTitle);
      HGDIOBJ of = SelectObject(dc, g_font);
      SetBkMode(dc, TRANSPARENT); SetTextColor(dc, TEXT);
      RECT tr = st->rcText;
      DrawTextW(dc, st->text.c_str(), (int)st->text.size(), &tr, DT_WORDBREAK | DT_NOPREFIX);
      SelectObject(dc, of);
      for (size_t i = 0; i < st->btns.size(); i++) {
        bool primary = i == 0, hot = (int)i == st->hot;
        if (primary) FillRound(dc, st->rc[i], S(6), C(hot ? ACCENT_HOT : ACCENT));
        else { Color bd = C(LINE); FillRound(dc, st->rc[i], S(6), C(hot ? HOVER : bg), &bd); }
        Text(dc, st->btns[i].second, st->rc[i], primary ? ON_ACCENT : TEXT, DT_CENTER, g_fontBold);
      }
      BitBlt(pdc, 0, 0, cr.right, cr.bottom, dc, 0, 0, SRCCOPY);
      SelectObject(dc, old); DeleteObject(bmp); DeleteDC(dc);
      EndPaint(h, &ps);
      return 0;
    }
    case WM_MOUSEMOVE: { int i = hit(POINT{GET_X_LPARAM(l), GET_Y_LPARAM(l)}); if (i != st->hot) { st->hot = i; InvalidateRect(h, nullptr, FALSE); } return 0; }
    case WM_LBUTTONUP: { int i = hit(POINT{GET_X_LPARAM(l), GET_Y_LPARAM(l)}); if (i >= 0) { st->result = st->btns[i].first; st->done = true; } return 0; }
    case WM_KEYDOWN:
      if (w == VK_RETURN || w == VK_SPACE) { st->result = st->btns[0].first; st->done = true; }
      else if (w == VK_ESCAPE) { st->result = st->cancelId; st->done = true; }
      else for (auto& b : st->btns) if ((w == 'Y' && b.first == IDYES) || (w == 'N' && b.first == IDNO)) { st->result = b.first; st->done = true; }
      return 0;
    case WM_CLOSE: st->result = st->cancelId; st->done = true; return 0;
  }
  return DefWindowProcW(h, m, w, l);
}
/** ใช้แทน MessageBoxW: รองรับ MB_OK, MB_OKCANCEL, MB_YESNO, MB_YESNOCANCEL และไอคอนคำถาม ข้อมูล คำเตือน ข้อผิดพลาด */
inline int MessageBoxThemed(HWND owner, const wchar_t* text, const wchar_t* caption, UINT flags) {
  static bool reg = false;
  HINSTANCE inst = GetModuleHandleW(nullptr);
  if (!reg) { WNDCLASSW wc{}; wc.lpfnWndProc = MsgProc; wc.hInstance = inst; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = L"WPdfMsg"; RegisterClassW(&wc); reg = true; }
  if (!g_font) InitFonts();
  MsgState st;
  st.text = text ? text : L""; st.icon = flags & MB_ICONMASK;
  UINT type = flags & MB_TYPEMASK;
  if (type == MB_YESNO || type == MB_YESNOCANCEL) { st.btns = {{IDYES, T(L"ใช่")}, {IDNO, T(L"ไม่")}}; st.cancelId = IDNO; }
  else st.btns = {{IDOK, T(L"ตกลง")}};
  if (type == MB_OKCANCEL || type == MB_YESNOCANCEL) { st.btns.push_back({IDCANCEL, T(L"ยกเลิก")}); st.cancelId = IDCANCEL; }
  if (type == MB_OK) st.cancelId = IDOK;
  // ขนาดหน้าต่างตามความยาวข้อความ
  HDC sdc = GetDC(nullptr);
  HGDIOBJ of = SelectObject(sdc, g_font);
  int tw = S(360);
  RECT m{0, 0, tw, 0};
  DrawTextW(sdc, st.text.c_str(), (int)st.text.size(), &m, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
  SelectObject(sdc, of); ReleaseDC(nullptr, sdc);
  int cw = S(84) + max(tw, (int)m.right) + S(24), th = max((int)m.bottom, S(40)), ch = S(24) + th + S(24) + S(60);
  st.rcText = RECT{S(84), S(24) + (th - m.bottom) / 2, cw - S(24), S(24) + th + S(8)};
  int bx = cw - S(20);
  for (size_t i = st.btns.size(); i-- > 0;) { RECT b{bx - S(96), ch - S(60) + S(14), bx, ch - S(14)}; st.rc.insert(st.rc.begin(), b); bx -= S(96) + S(10); }
  RECT r{0, 0, cw, ch}; AdjustWindowRect(&r, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE);
  int ww = r.right - r.left, wh = r.bottom - r.top, x, y;
  RECT o;
  if (owner && GetWindowRect(owner, &o)) { x = o.left + (o.right - o.left - ww) / 2; y = o.top + (o.bottom - o.top - wh) / 2; }
  else { x = (GetSystemMetrics(SM_CXSCREEN) - ww) / 2; y = (GetSystemMetrics(SM_CYSCREEN) - wh) / 2; }
  HWND d = CreateWindowExW(WS_EX_DLGMODALFRAME, L"WPdfMsg", caption ? caption : L"", WS_POPUP | WS_CAPTION | WS_SYSMENU, x, y, ww, wh, owner, nullptr, inst, nullptr);
  SetWindowLongPtrW(d, GWLP_USERDATA, (LONG_PTR)&st);
  DarkTitle(d);
  if (owner) EnableWindow(owner, FALSE);
  ShowWindow(d, SW_SHOW); SetFocus(d);
  MSG msg;
  while (!st.done) {
    BOOL got = GetMessageW(&msg, nullptr, 0, 0);
    if (got <= 0) { if (got == 0) PostQuitMessage((int)msg.wParam); st.result = st.cancelId; break; }
    TranslateMessage(&msg); DispatchMessageW(&msg);
  }
  if (owner) { EnableWindow(owner, TRUE); SetForegroundWindow(owner); }
  DestroyWindow(d);
  return st.result;
}

}  // namespace ui