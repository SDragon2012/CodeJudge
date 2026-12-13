// CodeJudge C++  -  Win32 (MinGW-w64, Unicode)
// Ban chinh sua: bo "Chay thu (F5)" va khung "Ket qua", phan cham bai hien thi bang thanh tien trinh.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#undef _WIN32_IE
#define _WIN32_IE 0x0A00
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <richedit.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <psapi.h>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <algorithm>
#include <regex>
#include <atomic>
#include <cstdio>
#include <cwchar>
#include <cmath>

// ------------------------------------------------------------------ ids
enum {
    ID_NEW = 101, ID_OPEN, ID_SAVE, ID_COMPILE, ID_JUDGE, ID_GPP, ID_HELP,
    ID_EDIT = 201, ID_TIME, ID_MEM, ID_PTS, ID_IO, ID_STATUS, ID_BAR, ID_LIST, ID_DETAIL,
    ID_LBL_TIME = 301, ID_LBL_MEM, ID_LBL_PTS, ID_LBL_IO
};
enum { TM_HL = 1, TM_ANIM = 2 };
#define WM_APP_UI (WM_APP + 1)

// ------------------------------------------------------------------ globals
static HINSTANCE g_inst;
static HWND g_wnd, g_edit, g_bar, g_status, g_list, g_detail;
struct TestRow { std::wstring name, label, time, detail; int verdict = 0; int score = 0; };
static std::vector<TestRow> g_rows;
static HWND g_btn[7];
static const int g_btnIds[7] = { ID_NEW, ID_OPEN, ID_SAVE, ID_COMPILE, ID_JUDGE, ID_GPP, ID_HELP };
static HWND g_lbl[4], g_inTime, g_inMem, g_inPts, g_inIO;
static HFONT g_ui, g_uiBold;
static HBRUSH g_bgBrush;
static HWND g_hover;
static int g_dpi = 96;
static std::wstring g_path, g_gpp, g_exeDir, g_ini, g_work;
static bool g_dirty = false, g_busy = false, g_loading = false;
static std::atomic<bool> g_cancel(false);
static HANDLE g_thread = nullptr;
static HACCEL g_accel;

static const COLORREF C_BG = RGB(243, 245, 248);
static const COLORREF C_TEXT = RGB(32, 36, 44);
static const COLORREF C_MUTED = RGB(96, 104, 118);
static const COLORREF C_ACCENT = RGB(0, 103, 192);

static int S(int v) { return MulDiv(v, g_dpi, 96); }

// ------------------------------------------------------------------ strings / files
static std::string W2U(const std::wstring& w) {
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), 0, 0, 0, 0);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, 0, 0);
    return s;
}
static std::wstring U2W(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), (int)s.size(), 0, 0);
    UINT cp = CP_UTF8;
    if (n <= 0) { cp = CP_ACP; n = MultiByteToWideChar(cp, 0, s.data(), (int)s.size(), 0, 0); }
    std::wstring w(n, 0);
    MultiByteToWideChar(cp, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}
static bool ReadFileBytes(const std::wstring& p, std::string& out) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return false;
    out.clear();
    char buf[65536]; DWORD n;
    while (ReadFile(h, buf, sizeof buf, &n, 0) && n) out.append(buf, n);
    CloseHandle(h);
    return true;
}
static bool WriteFileBytes(const std::wstring& p, const std::string& data) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0; bool ok = true;
    if (!data.empty()) ok = WriteFile(h, data.data(), (DWORD)data.size(), &n, 0) && n == data.size();
    CloseHandle(h);
    return ok;
}
static bool FileExists(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
static std::wstring Trim(const std::wstring& s) {
    size_t a = s.find_first_not_of(L" \t\r\n"), b = s.find_last_not_of(L" \t\r\n");
    return a == std::wstring::npos ? L"" : s.substr(a, b - a + 1);
}
static std::wstring Lower(std::wstring s) { for (auto& c : s) c = (wchar_t)towlower(c); return s; }
static std::wstring FileNameOnly(const std::wstring& p) {
    size_t i = p.find_last_of(L"\\/");
    return i == std::wstring::npos ? p : p.substr(i + 1);
}
static void DeleteDirContents(const std::wstring& dir) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::wstring n = fd.cFileName;
        if (n == L"." || n == L"..") continue;
        std::wstring full = dir + L"\\" + n;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { DeleteDirContents(full); RemoveDirectoryW(full.c_str()); }
        else { SetFileAttributesW(full.c_str(), FILE_ATTRIBUTE_NORMAL); DeleteFileW(full.c_str()); }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

// ------------------------------------------------------------------ settings
static std::wstring IniGet(const wchar_t* key, const wchar_t* def) {
    wchar_t buf[1024];
    GetPrivateProfileStringW(L"cfg", key, def, buf, 1024, g_ini.c_str());
    return buf;
}
static void IniSet(const wchar_t* key, const std::wstring& v) {
    WritePrivateProfileStringW(L"cfg", key, v.c_str(), g_ini.c_str());
}
static int ReadIntEdit(HWND e, int def, int lo, int hi) {
    wchar_t b[32]; GetWindowTextW(e, b, 32);
    int v = _wtoi(b);
    if (v <= 0) v = def;
    return std::max(lo, std::min(hi, v));
}

// ------------------------------------------------------------------ editor
static std::wstring GetEditorText() {
    GETTEXTLENGTHEX gl = { GTL_DEFAULT, 1200 };
    LONG len = (LONG)SendMessageW(g_edit, EM_GETTEXTLENGTHEX, (WPARAM)&gl, 0);
    if (len <= 0) return L"";
    std::wstring t((size_t)len + 1, L'\0');
    GETTEXTEX gt = {};
    gt.cb = (DWORD)((len + 1) * sizeof(wchar_t));
    gt.flags = GT_DEFAULT;
    gt.codepage = 1200;
    SendMessageW(g_edit, EM_GETTEXTEX, (WPARAM)&gt, (LPARAM)&t[0]);
    t.resize(wcslen(t.c_str()));
    return t;
}
static void ApplyTabs() {
    CHARRANGE old; SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&old);
    CHARRANGE all = { 0, -1 }; SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&all);
    PARAFORMAT pf = {}; pf.cbSize = sizeof pf; pf.dwMask = PFM_TABSTOPS; pf.cTabCount = MAX_TAB_STOPS;
    for (int i = 0; i < MAX_TAB_STOPS; i++) pf.rgxTabs[i] = 484 * (i + 1);
    SendMessageW(g_edit, EM_SETPARAFORMAT, 0, (LPARAM)&pf);
    SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&old);
}
static void SetEditorText(const std::wstring& src) {
    std::wstring t; t.reserve(src.size());
    for (size_t i = 0; i < src.size(); i++) {
        if (src[i] == L'\r') { t += L'\r'; if (i + 1 < src.size() && src[i + 1] == L'\n') i++; }
        else if (src[i] == L'\n') t += L'\r';
        else t += src[i];
    }
    g_loading = true;
    SETTEXTEX st = { ST_DEFAULT, 1200 };
    SendMessageW(g_edit, EM_SETTEXTEX, (WPARAM)&st, (LPARAM)t.c_str());
    ApplyTabs();
    g_loading = false;
}

static const std::set<std::wstring> kKeywords = {
    L"if", L"else", L"for", L"while", L"do", L"switch", L"case", L"default", L"break", L"continue", L"return", L"goto",
    L"try", L"catch", L"throw", L"int", L"long", L"short", L"char", L"bool", L"double", L"float", L"void", L"unsigned",
    L"signed", L"auto", L"const", L"static", L"struct", L"class", L"enum", L"union", L"typedef", L"template", L"typename",
    L"namespace", L"using", L"public", L"private", L"protected", L"virtual", L"override", L"final", L"inline",
    L"constexpr", L"nullptr", L"true", L"false", L"new", L"delete", L"sizeof", L"this", L"operator", L"explicit",
    L"volatile", L"register", L"extern", L"mutable", L"noexcept", L"decltype" };
static const std::set<std::wstring> kTypes = {
    L"string", L"vector", L"map", L"set", L"unordered_map", L"unordered_set", L"pair", L"queue", L"priority_queue",
    L"deque", L"stack", L"bitset", L"list", L"multiset", L"multimap", L"array", L"tuple", L"cin", L"cout", L"cerr",
    L"endl", L"ios", L"ll", L"ull", L"std", L"iterator", L"wchar_t", L"size_t", L"int64_t", L"uint64_t", L"int32_t",
    L"uint32_t" };

static void ColorRange(int a, int b, COLORREF c, bool italic = false) {
    if (b <= a) return;
    CHARRANGE r = { a, b };
    SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&r);
    CHARFORMAT2W cf = {}; cf.cbSize = sizeof cf;
    cf.dwMask = CFM_COLOR | CFM_ITALIC; cf.crTextColor = c; cf.dwEffects = italic ? CFE_ITALIC : 0;
    SendMessageW(g_edit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
}
static void Highlight() {
    if (g_loading) return;
    std::wstring t = GetEditorText();
    CHARRANGE sel; SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&sel);
    POINT sc = {}; SendMessageW(g_edit, EM_GETSCROLLPOS, 0, (LPARAM)&sc);
    DWORD mask = (DWORD)SendMessageW(g_edit, EM_GETEVENTMASK, 0, 0);
    SendMessageW(g_edit, EM_SETEVENTMASK, 0, 0);
    SendMessageW(g_edit, WM_SETREDRAW, FALSE, 0);

    CHARRANGE all = { 0, -1 }; SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&all);
    CHARFORMAT2W d = {}; d.cbSize = sizeof d;
    d.dwMask = CFM_COLOR | CFM_ITALIC | CFM_BOLD | CFM_BACKCOLOR;
    d.crTextColor = RGB(30, 30, 30); d.dwEffects = CFE_AUTOBACKCOLOR;
    SendMessageW(g_edit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&d);

    const COLORREF cKw = RGB(0, 92, 197), cTy = RGB(38, 127, 153), cStr = RGB(163, 21, 21),
        cCom = RGB(0, 128, 0), cNum = RGB(9, 134, 88), cPre = RGB(175, 0, 219);
    int n = (int)t.size(), i = 0;
    bool lineStart = true;
    while (i < n) {
        wchar_t c = t[i];
        if (c == L'\r') { lineStart = true; i++; continue; }
        if (c == L' ' || c == L'\t') { i++; continue; }
        if (c == L'/' && i + 1 < n && t[i + 1] == L'/') {
            int j = i; while (j < n && t[j] != L'\r') j++;
            ColorRange(i, j, cCom, true); i = j; continue;
        }
        if (c == L'/' && i + 1 < n && t[i + 1] == L'*') {
            int j = i + 2; while (j + 1 < n && !(t[j] == L'*' && t[j + 1] == L'/')) j++;
            j = std::min(n, j + 2);
            ColorRange(i, j, cCom, true); i = j; lineStart = false; continue;
        }
        if (c == L'#' && lineStart) {
            int j = i; while (j < n && t[j] != L'\r') j++;
            ColorRange(i, j, cPre); i = j; continue;
        }
        lineStart = false;
        if (c == L'"' || c == L'\'') {
            int j = i + 1;
            while (j < n && t[j] != c && t[j] != L'\r') { if (t[j] == L'\\' && j + 1 < n) j++; j++; }
            if (j < n && t[j] == c) j++;
            ColorRange(i, j, cStr); i = j; continue;
        }
        if (iswdigit(c)) {
            int j = i; while (j < n && (iswalnum(t[j]) || t[j] == L'.')) j++;
            ColorRange(i, j, cNum); i = j; continue;
        }
        if (iswalpha(c) || c == L'_') {
            int j = i; while (j < n && (iswalnum(t[j]) || t[j] == L'_')) j++;
            std::wstring w = t.substr(i, j - i);
            if (kKeywords.count(w)) ColorRange(i, j, cKw);
            else if (kTypes.count(w)) ColorRange(i, j, cTy);
            i = j; continue;
        }
        i++;
    }
    SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&sel);
    SendMessageW(g_edit, EM_SETSCROLLPOS, 0, (LPARAM)&sc);
    SendMessageW(g_edit, EM_SETEVENTMASK, 0, mask);
    SendMessageW(g_edit, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_edit, 0, FALSE);
}
static void MarkErrorLine(int line) {
    if (line < 1) return;
    LRESULT idx = SendMessageW(g_edit, EM_LINEINDEX, line - 1, 0);
    if (idx < 0) return;
    LRESULT len = SendMessageW(g_edit, EM_LINELENGTH, idx, 0);
    DWORD mask = (DWORD)SendMessageW(g_edit, EM_GETEVENTMASK, 0, 0);
    SendMessageW(g_edit, EM_SETEVENTMASK, 0, 0);
    CHARRANGE r = { (LONG)idx, (LONG)(idx + len) };
    SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&r);
    CHARFORMAT2W cf = {}; cf.cbSize = sizeof cf; cf.dwMask = CFM_BACKCOLOR; cf.crBackColor = RGB(255, 214, 214);
    SendMessageW(g_edit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
    CHARRANGE c = { (LONG)idx, (LONG)idx };
    SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&c);
    SendMessageW(g_edit, EM_SCROLLCARET, 0, 0);
    SendMessageW(g_edit, EM_SETEVENTMASK, 0, mask);
    SetFocus(g_edit);
}
static LRESULT CALLBACK EditSub(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (m == WM_PASTE) { SendMessageW(h, EM_PASTESPECIAL, CF_UNICODETEXT, 0); return 0; }
    return DefSubclassProc(h, m, w, l);
}

// ------------------------------------------------------------------ progress bar (custom drawn)
enum BarState { BS_IDLE, BS_COMPILING, BS_RUNNING, BS_OK, BS_PARTIAL, BS_BAD, BS_STOPPED };
static BarState g_barState = BS_IDLE;
static double g_barDisp = 0, g_barTarget = 0;
static int g_shimmer = 0, g_marq = 0;
static std::wstring g_barText = L"Sẵn sàng";

static void SetBar(BarState st, double target, const std::wstring& text) {
    g_barState = st; g_barTarget = target; g_barText = text;
    if (st == BS_IDLE || st == BS_COMPILING) g_barDisp = (st == BS_IDLE) ? 0 : g_barDisp;
    InvalidateRect(g_bar, 0, FALSE);
}
static void BarColors(COLORREF& top, COLORREF& bot) {
    switch (g_barState) {
    case BS_OK: top = RGB(70, 205, 130); bot = RGB(30, 160, 95); break;
    case BS_PARTIAL: top = RGB(250, 190, 70); bot = RGB(235, 140, 30); break;
    case BS_BAD: top = RGB(240, 100, 90); bot = RGB(200, 55, 50); break;
    case BS_STOPPED: top = RGB(176, 182, 194); bot = RGB(140, 147, 160); break;
    default: top = RGB(70, 150, 235); bot = RGB(0, 103, 192); break;
    }
}
static void Grad(HDC dc, int x0, int y0, int x1, int y1, COLORREF a, COLORREF b, bool horizontal) {
    TRIVERTEX v[2] = {
        { x0, y0, (COLOR16)(GetRValue(a) << 8), (COLOR16)(GetGValue(a) << 8), (COLOR16)(GetBValue(a) << 8), 0 },
        { x1, y1, (COLOR16)(GetRValue(b) << 8), (COLOR16)(GetGValue(b) << 8), (COLOR16)(GetBValue(b) << 8), 0 } };
    GRADIENT_RECT gr = { 0, 1 };
    GradientFill(dc, v, 2, &gr, 1, horizontal ? GRADIENT_FILL_RECT_H : GRADIENT_FILL_RECT_V);
}
static void PaintBar(HDC dc, RECT rc) {
    int W = rc.right, H = rc.bottom;
    HBRUSH bg = CreateSolidBrush(C_BG); FillRect(dc, &rc, bg); DeleteObject(bg);
    int rad = H;  // fully rounded ends
    HRGN rgn = CreateRoundRectRgn(0, 0, W + 1, H + 1, rad, rad);
    HBRUSH track = CreateSolidBrush(RGB(224, 228, 236)); FillRgn(dc, rgn, track); DeleteObject(track);

    SelectClipRgn(dc, rgn);
    COLORREF top, bot; BarColors(top, bot);
    int fillL = 0, fillR = 0;
    if (g_barState == BS_COMPILING) {
        int seg = W * 30 / 100;
        double p = (double)g_marq / 1000.0;                // 0..1
        int x = (int)(-seg + p * (W + seg));
        fillL = x; fillR = x + seg;
    } else if (g_barState != BS_IDLE) {
        fillL = 0; fillR = (int)(W * std::min(1000.0, std::max(0.0, g_barDisp)) / 1000.0);
    }
    if (fillR > fillL) {
        int a = std::max(0, fillL), b = std::min(W, fillR);
        if (b > a) {
            Grad(dc, a, 0, b, H, top, bot, false);
            if (g_barState == BS_RUNNING || g_barState == BS_COMPILING) {   // shimmer
                int bw = S(90);
                int sx = (g_shimmer % (W + bw)) - bw;
                int x0 = std::max(a, sx), x1 = std::min(b, sx + bw);
                if (x1 > x0) {
                    COLORREF lt = RGB(std::min(255, GetRValue(top) + 55), std::min(255, GetGValue(top) + 55), std::min(255, GetBValue(top) + 55));
                    int mid = sx + bw / 2;
                    if (mid > x0) Grad(dc, x0, 0, std::min(mid, x1), H, bot, lt, true);
                    if (x1 > mid) Grad(dc, std::max(mid, x0), 0, x1, H, lt, bot, true);
                }
            }
        }
    }
    // text: white on fill, dark on track
    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ of = SelectObject(dc, g_uiBold);
    RECT tr = { 0, 0, W, H };
    std::wstring txt = g_barText;
    if (g_barState == BS_RUNNING) {
        wchar_t b[32]; swprintf(b, 32, L"%d%%", (int)(g_barDisp / 10.0 + 0.5)); txt = b;
    }
    int split = (g_barState == BS_COMPILING) ? -1 : fillR;
    if (g_barState == BS_COMPILING) {
        SetTextColor(dc, RGB(60, 68, 82));
        DrawTextW(dc, txt.c_str(), -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    } else {
        SelectClipRgn(dc, rgn); IntersectClipRect(dc, 0, 0, std::max(0, split), H);
        SetTextColor(dc, RGB(255, 255, 255));
        DrawTextW(dc, txt.c_str(), -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectClipRgn(dc, rgn); IntersectClipRect(dc, std::max(0, split), 0, W, H);
        SetTextColor(dc, RGB(60, 68, 82));
        DrawTextW(dc, txt.c_str(), -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    SelectObject(dc, of);
    SelectClipRgn(dc, 0);
    HBRUSH bd = CreateSolidBrush(RGB(204, 210, 222)); FrameRgn(dc, rgn, bd, 1, 1); DeleteObject(bd);
    DeleteObject(rgn);
}
static LRESULT CALLBACK BarProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        PaintBar(mem, rc);
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

// ------------------------------------------------------------------ owner-drawn buttons
static LRESULT CALLBACK BtnSub(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (m == WM_MOUSEMOVE && g_hover != h) {
        g_hover = h;
        TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 }; TrackMouseEvent(&t);
        InvalidateRect(h, 0, FALSE);
    } else if (m == WM_MOUSELEAVE) {
        if (g_hover == h) g_hover = nullptr;
        InvalidateRect(h, 0, FALSE);
    }
    return DefSubclassProc(h, m, w, l);
}
static void DrawBtn(const DRAWITEMSTRUCT* d) {
    bool primary = d->CtlID == ID_JUDGE;
    bool dis = (d->itemState & ODS_DISABLED) != 0, sel = (d->itemState & ODS_SELECTED) != 0, hot = (d->hwndItem == g_hover);
    HDC dc = d->hDC; RECT r = d->rcItem;
    FillRect(dc, &r, g_bgBrush);
    COLORREF fill, border, text;
    if (primary) {
        bool stop = g_busy;
        COLORREF a = stop ? RGB(200, 55, 50) : C_ACCENT, b = stop ? RGB(160, 40, 38) : RGB(0, 75, 160), c = stop ? RGB(220, 80, 74) : RGB(20, 120, 210);
        fill = dis ? RGB(160, 190, 225) : sel ? b : hot ? c : a; border = fill; text = RGB(255, 255, 255);
    } else {
        fill = dis ? RGB(236, 238, 242) : sel ? RGB(222, 227, 237) : hot ? RGB(240, 244, 252) : RGB(255, 255, 255);
        border = dis ? RGB(221, 224, 230) : hot ? RGB(120, 160, 215) : RGB(200, 205, 214);
        text = dis ? RGB(150, 155, 165) : C_TEXT;
    }
    HPEN pen = CreatePen(PS_SOLID, 1, border); HBRUSH br = CreateSolidBrush(fill);
    HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, br);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, S(8), S(8));
    SelectObject(dc, op); SelectObject(dc, ob); DeleteObject(pen); DeleteObject(br);
    wchar_t t[64]; GetWindowTextW(d->hwndItem, t, 64);
    SetBkMode(dc, TRANSPARENT); SetTextColor(dc, text);
    HGDIOBJ of = SelectObject(dc, primary ? g_uiBold : g_ui);
    if (sel) OffsetRect(&r, 0, 1);
    DrawTextW(dc, t, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, of);
}

// ------------------------------------------------------------------ text popup (help / compile errors)
static bool g_dlgOpen = false;
static HWND g_dlgEdit, g_dlgBtn;
static std::wstring g_dlgText; static bool g_dlgMono = false;
static HFONT g_monoFont;
static LRESULT CALLBACK TextProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE: {
        g_dlgEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", g_dlgText.c_str(),
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, 0, 0, 10, 10, h, (HMENU)1, g_inst, 0);
        g_dlgBtn = CreateWindowExW(0, L"BUTTON", L"Đóng", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 0, 0, 10, 10, h, (HMENU)IDOK, g_inst, 0);
        SendMessageW(g_dlgEdit, WM_SETFONT, (WPARAM)(g_dlgMono ? g_monoFont : g_ui), TRUE);
        SendMessageW(g_dlgBtn, WM_SETFONT, (WPARAM)g_ui, TRUE);
        SendMessageW(g_dlgEdit, EM_SETSEL, 0, 0);
        return 0;
    }
    case WM_SIZE: {
        int W = LOWORD(l), H = HIWORD(l), m2 = S(12), bh = S(32), bw = S(100);
        MoveWindow(g_dlgEdit, m2, m2, W - 2 * m2, H - 3 * m2 - bh, TRUE);
        MoveWindow(g_dlgBtn, W - m2 - bw, H - m2 - bh, bw, bh, TRUE);
        return 0;
    }
    case WM_CTLCOLORSTATIC: SetBkColor((HDC)w, RGB(255, 255, 255)); SetTextColor((HDC)w, C_TEXT); return (LRESULT)GetStockObject(WHITE_BRUSH);
    case WM_COMMAND: if (LOWORD(w) == IDOK || LOWORD(w) == IDCANCEL) { DestroyWindow(h); } return 0;
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_DESTROY: g_dlgOpen = false; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static void ShowTextDialog(HWND parent, const wchar_t* title, const std::wstring& text, bool mono, int wDp = 760, int hDp = 520) {
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc = { sizeof wc }; wc.lpfnWndProc = TextProc; wc.hInstance = g_inst;
        wc.hCursor = LoadCursor(0, IDC_ARROW); wc.hbrBackground = g_bgBrush; wc.lpszClassName = L"CJTextWnd";
        wc.hIcon = LoadIcon(g_inst, MAKEINTRESOURCE(100));
        RegisterClassExW(&wc); reg = true;
    }
    g_dlgText = text; g_dlgMono = mono;
    RECT pr; GetWindowRect(parent, &pr);
    int W = S(wDp), H = S(hDp);
    int x = pr.left + ((pr.right - pr.left) - W) / 2, y = pr.top + ((pr.bottom - pr.top) - H) / 2;
    g_dlgOpen = true;
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, L"CJTextWnd", title, WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_VISIBLE,
        x, y, W, H, parent, 0, g_inst, 0);
    EnableWindow(parent, FALSE);
    MSG msg;
    while (g_dlgOpen && GetMessageW(&msg, 0, 0, 0) > 0) {
        if (!IsDialogMessageW(dlg, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
    EnableWindow(parent, TRUE);
    SetForegroundWindow(parent);
}

static const wchar_t* kHelp =
    L"===== HƯỚNG DẪN NHANH CODEJUDGE C++ =====\r\n\r\n"
    L"1) VIẾT CODE: gõ vào khung soạn thảo, hoặc bấm [Mở file] để mở file .cpp. [Lưu] hoặc Ctrl+S để lưu.\r\n\r\n"
    L"2) BIÊN DỊCH (F9): kiểm tra lỗi. Nếu lỗi, phần mềm giải thích bằng tiếng Việt và tô sáng dòng lỗi đầu tiên.\r\n\r\n"
    L"3) CHẤM BÀI (F10): chọn thư mục test. Mỗi test gồm 2 file cùng tên:\r\n"
    L"     01.in  + 01.out        hoặc        TEST01.INP + TEST01.OUT\r\n"
    L"   (.in/.inp = dữ liệu vào, .out = kết quả đúng). Cũng nhận kiểu mỗi test là một thư mục con\r\n"
    L"   (vd CONGDON\\TEST 1\\CONGDON.INP + CONGDON.OUT): chọn thư mục CONGDON.\r\n"
    L"   Tiến độ hiện bằng thanh tiến trình ở cuối cửa sổ. Kết quả hiện ở bảng bên phải (Test, Kết quả, Thời gian, Điểm);\r\n"
    L"   bấm vào một dòng để xem chi tiết: input, output chuẩn, output của bạn, chỗ khác nhau và gợi ý.\r\n"
    L"   Bấm F10 một lần nữa trong lúc đang chấm để dừng.\r\n\r\n"
    L"4) Ý NGHĨA KẾT QUẢ: AC đúng | WA sai kết quả | TLE quá thời gian | MLE quá bộ nhớ | RE lỗi khi chạy.\r\n\r\n"
    L"5) CÁC Ô CÀI ĐẶT: Thời gian (ms) và Bộ nhớ (MB) là giới hạn mỗi test; Điểm/test là điểm cho mỗi test đúng.\r\n\r\n"
    L"6) BÀI ĐỌC/GHI FILE: nếu code có freopen(\"BAI.inp\",\"r\",stdin) thì phần mềm tự nhận. Muốn tự đặt tên,\r\n"
    L"   nhập vào ô [File vào/ra]:  BAI  (dùng BAI.inp/BAI.out)  hoặc  a.in;a.out. Bài dùng cin/cout thì để trống.\r\n\r\n"
    L"7) CHƯA CÓ g++? Cài MinGW-w64 (MSYS2 hoặc WinLibs) rồi bấm [Chọn g++] để chỉ tới g++.exe.\r\n\r\n"
    L"Phím tắt: F1 hướng dẫn | F9 biên dịch | F10 chấm bài / dừng | Ctrl+S lưu | Ctrl+O mở | Ctrl+N mới\r\n";

// ------------------------------------------------------------------ g++ lookup / compile
static std::wstring FindGpp(const std::wstring& pref) {
    if (!pref.empty() && FileExists(pref)) return pref;
    const wchar_t* abs[] = {
        L"C:\\msys64\\ucrt64\\bin\\g++.exe", L"C:\\msys64\\mingw64\\bin\\g++.exe", L"C:\\mingw64\\bin\\g++.exe",
        L"C:\\MinGW\\bin\\g++.exe", L"C:\\Program Files\\CodeBlocks\\MinGW\\bin\\g++.exe",
        L"C:\\Program Files (x86)\\CodeBlocks\\MinGW\\bin\\g++.exe", L"C:\\Dev-Cpp\\MinGW64\\bin\\g++.exe",
        L"C:\\TDM-GCC-64\\bin\\g++.exe" };
    std::wstring rel[] = { g_exeDir + L"\\mingw64\\bin\\g++.exe", g_exeDir + L"\\MinGW\\bin\\g++.exe" };
    for (auto& p : rel) if (FileExists(p)) return p;
    for (auto p : abs) if (FileExists(p)) return p;
    wchar_t buf[MAX_PATH];
    if (SearchPathW(0, L"g++.exe", 0, MAX_PATH, buf, 0)) return buf;
    return L"";
}
static const wchar_t* kNoGpp =
    L"KHÔNG TÌM THẤY g++.\r\nHãy cài MinGW-w64 (vd: MSYS2 hoặc WinLibs) rồi bấm nút \"Chọn g++\" để chỉ đường dẫn tới g++.exe.\r\n"
    L"Hoặc đặt thư mục mingw64 cạnh file CodeJudge.exe (mingw64\\bin\\g++.exe) để phần mềm tự nhận.\r\n";

static HANDLE OpenNul(bool write) {
    SECURITY_ATTRIBUTES sa = { sizeof sa, 0, TRUE };
    return CreateFileW(L"NUL", write ? GENERIC_WRITE : GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, 0);
}
static bool Has(const std::string& s, const char* k) { return s.find(k) != std::string::npos; }
static std::wstring Hint(const std::string& m) {
    if (Has(m, "expected ';'")) return L"Thiếu dấu chấm phẩy ';' (thường ở cuối dòng này hoặc dòng ngay trước).";
    if (Has(m, "was not declared in this scope")) return L"Dùng biến/hàm chưa khai báo (gõ sai tên, thiếu #include hoặc using namespace std;).";
    if (Has(m, "No such file or directory")) return L"Không tìm thấy file thư viện trong #include.";
    if (Has(m, "does not name a type")) return L"Tên kiểu dữ liệu không đúng, hoặc thiếu #include / using namespace std;.";
    if (Has(m, "expected '}'") || Has(m, "expected declaration before '}'")) return L"Thừa hoặc thiếu dấu ngoặc nhọn { }.";
    if (Has(m, "expected ')'")) return L"Thiếu dấu ngoặc đóng ')'.";
    if (Has(m, "expected '('")) return L"Thiếu dấu ngoặc mở '('.";
    if (Has(m, "invalid conversion") || Has(m, "cannot convert")) return L"Gán hoặc truyền sai kiểu dữ liệu.";
    if (Has(m, "redeclaration") || Has(m, "redefinition") || Has(m, "conflicting declaration")) return L"Khai báo trùng tên biến/hàm.";
    if (Has(m, "no match for")) return L"Phép toán hoặc hàm không phù hợp với kiểu dữ liệu đang dùng.";
    if (Has(m, "too many arguments") || Has(m, "too few arguments")) return L"Gọi hàm sai số lượng tham số.";
    if (Has(m, "expected primary-expression")) return L"Biểu thức viết chưa đúng (thiếu toán hạng hoặc thừa dấu).";
    if (Has(m, "jump to case label") || Has(m, "crosses initialization")) return L"Khai báo biến trong 'case' mà không có { }.";
    if (Has(m, "must return 'int'")) return L"Kiểu trả về của hàm chưa đúng (main phải là int main()).";
    return L"Xem thông báo gốc của GCC bên dưới.";
}
struct CompileResult { bool ok = false; DWORD ms = 0; std::wstring text; int line = 0; };

static std::wstring BuildErrorText(const std::string& raw, int& firstLine) {
    firstLine = 0;
    std::wstring out = L"CE – Lỗi biên dịch\r\n\r\n";
    bool got = false;
    size_t pos = 0;
    while (pos < raw.size()) {
        size_t e = raw.find('\n', pos); if (e == std::string::npos) e = raw.size();
        std::string ln = raw.substr(pos, e - pos); pos = e + 1;
        while (!ln.empty() && (ln.back() == '\r')) ln.pop_back();
        size_t k = ln.find("main.cpp:");
        if (k == std::string::npos) continue;
        size_t p = k + 9; int line = 0; bool dig = false;
        while (p < ln.size() && isdigit((unsigned char)ln[p])) { line = line * 10 + (ln[p] - '0'); p++; dig = true; }
        if (!dig) continue;
        size_t er = ln.find("error:", p);
        if (er == std::string::npos) continue;
        std::string msg = ln.substr(er + 6);
        while (!msg.empty() && msg[0] == ' ') msg.erase(0, 1);
        if (!got) firstLine = line;
        got = true;
        wchar_t nb[16]; swprintf(nb, 16, L"%d", line);
        out += L"• Dòng "; out += nb; out += L": "; out += Hint(msg);
        out += L"\r\n    GCC: "; out += U2W(msg); out += L"\r\n";
    }
    if (!got) {
        if (Has(raw, "undefined reference to `main'") || Has(raw, "WinMain")) out += L"• Chương trình chưa có hàm main().\r\n";
    }
    out += L"\r\n--- Thông báo gốc của GCC ---\r\n";
    std::wstring rw = U2W(raw);
    std::wstring fixed; fixed.reserve(rw.size() + 64);
    for (size_t i = 0; i < rw.size(); i++) {
        if (rw[i] == L'\n' && (i == 0 || rw[i - 1] != L'\r')) fixed += L'\r';
        fixed += rw[i];
    }
    return out + fixed;
}

static CompileResult CompileCode(const std::wstring& code, const std::wstring& work, const std::wstring& gpp) {
    CompileResult cr;
    std::string src = W2U(code);
    std::string norm; norm.reserve(src.size());
    for (size_t i = 0; i < src.size(); i++) {
        if (src[i] == '\r') { if (i + 1 < src.size() && src[i + 1] == '\n') continue; norm += '\n'; }
        else norm += src[i];
    }
    WriteFileBytes(work + L"\\main.cpp", norm);
    DeleteFileW((work + L"\\prog.exe").c_str());

    size_t sl = gpp.find_last_of(L"\\/");
    if (sl != std::wstring::npos) {
        wchar_t* old = _wgetenv(L"PATH");
        std::wstring dirp = gpp.substr(0, sl);
        if (!old || !wcsstr(old, dirp.c_str())) {
            std::wstring np = dirp + L";" + (old ? old : L"");
            SetEnvironmentVariableW(L"PATH", np.c_str());
        }
    }
    SetEnvironmentVariableW(L"LC_ALL", L"C");

    HANDLE rd = 0, wr = 0;
    SECURITY_ATTRIBUTES sa = { sizeof sa, 0, TRUE };
    CreatePipe(&rd, &wr, &sa, 0);
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = OpenNul(false);
    STARTUPINFOW si = { sizeof si };
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE;
    si.hStdInput = nul; si.hStdOutput = wr; si.hStdError = wr;
    std::wstring cmd = L"\"" + gpp + L"\" main.cpp -o prog.exe -O2 -std=c++17 -static -Wl,--stack,268435456";
    PROCESS_INFORMATION pi = {};
    ULONGLONG t0 = GetTickCount64();
    BOOL ok = CreateProcessW(0, &cmd[0], 0, 0, TRUE, CREATE_NO_WINDOW, 0, work.c_str(), &si, &pi);
    CloseHandle(wr); if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    std::string raw;
    if (ok) {
        char buf[4096]; DWORD n;
        while (ReadFile(rd, buf, sizeof buf, &n, 0) && n) raw.append(buf, n);
        WaitForSingleObject(pi.hProcess, INFINITE);
        DWORD ec = 1; GetExitCodeProcess(pi.hProcess, &ec);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        cr.ok = (ec == 0) && FileExists(work + L"\\prog.exe");
    } else raw = "Không chạy được g++.";
    CloseHandle(rd);
    cr.ms = (DWORD)(GetTickCount64() - t0);
    if (!cr.ok) cr.text = BuildErrorText(raw, cr.line);
    return cr;
}

// ------------------------------------------------------------------ tests / running
struct TestCase { std::wstring in, out; };
static bool IsIn(const std::wstring& e) { return e == L"inp" || e == L"in" || e == L"input"; }
static bool IsOut(const std::wstring& e) { return e == L"out" || e == L"ans" || e == L"output" || e == L"ou" || e == L"answer"; }
static void FindTests(const std::wstring& dir, int depth, std::vector<TestCase>& v) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    std::map<std::wstring, TestCase> m; std::vector<std::wstring> subs;
    do {
        std::wstring n = fd.cFileName;
        if (n == L"." || n == L"..") continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { subs.push_back(dir + L"\\" + n); continue; }
        size_t d = n.find_last_of(L'.');
        if (d == std::wstring::npos) continue;
        std::wstring base = Lower(n.substr(0, d)), ext = Lower(n.substr(d + 1));
        if (IsIn(ext)) { if (m[base].in.empty()) m[base].in = dir + L"\\" + n; }
        else if (IsOut(ext)) { if (m[base].out.empty()) m[base].out = dir + L"\\" + n; }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    for (auto& kv : m) if (!kv.second.in.empty() && !kv.second.out.empty()) v.push_back(kv.second);
    if (depth < 4) for (auto& s : subs) FindTests(s, depth + 1, v);
}
struct IOMode { std::wstring inName, outName; };
static IOMode DetectIO(const std::wstring& codeW, const std::wstring& field) {
    IOMode io;
    std::wstring f = Trim(field);
    if (!f.empty()) {
        size_t sc = f.find(L';');
        if (sc != std::wstring::npos) { io.inName = Trim(f.substr(0, sc)); io.outName = Trim(f.substr(sc + 1)); }
        else { io.inName = f + L".inp"; io.outName = f + L".out"; }
        io.inName = FileNameOnly(io.inName); io.outName = FileNameOnly(io.outName);
        return io;
    }
    std::string c = W2U(codeW);
    try {
        std::smatch m;
        std::regex rin("freopen\\s*\\(\\s*\"([^\"]+)\"\\s*,\\s*\"r\"\\s*,\\s*stdin\\s*\\)");
        std::regex rout("freopen\\s*\\(\\s*\"([^\"]+)\"\\s*,\\s*\"w\"\\s*,\\s*stdout\\s*\\)");
        std::regex fin("ifstream\\s+\\w+\\s*\\(\\s*\"([^\"]+)\"");
        std::regex fout("ofstream\\s+\\w+\\s*\\(\\s*\"([^\"]+)\"");
        if (std::regex_search(c, m, rin)) io.inName = FileNameOnly(U2W(m[1]));
        else if (std::regex_search(c, m, fin)) io.inName = FileNameOnly(U2W(m[1]));
        if (std::regex_search(c, m, rout)) io.outName = FileNameOnly(U2W(m[1]));
        else if (std::regex_search(c, m, fout)) io.outName = FileNameOnly(U2W(m[1]));
    } catch (...) {}
    return io;
}
static std::vector<std::string> NormLines(const std::string& s) {
    std::vector<std::string> L; std::string cur;
    for (char ch : s) {
        if (ch == '\n') { while (!cur.empty() && (cur.back() == ' ' || cur.back() == '\t' || cur.back() == '\r')) cur.pop_back(); L.push_back(cur); cur.clear(); }
        else cur += ch;
    }
    while (!cur.empty() && (cur.back() == ' ' || cur.back() == '\t' || cur.back() == '\r')) cur.pop_back();
    L.push_back(cur);
    while (!L.empty() && L.back().empty()) L.pop_back();
    return L;
}
static ULONGLONG CpuMs(HANDLE p) {
    FILETIME c, e, k, u;
    if (!GetProcessTimes(p, &c, &e, &k, &u)) return 0;
    ULARGE_INTEGER a, b; a.LowPart = k.dwLowDateTime; a.HighPart = k.dwHighDateTime; b.LowPart = u.dwLowDateTime; b.HighPart = u.dwHighDateTime;
    return (a.QuadPart + b.QuadPart) / 10000ULL;
}
enum Verdict { V_AC, V_WA, V_TLE, V_MLE, V_RE, V_ERR };
struct RunRes { Verdict v = V_ERR; ULONGLONG ms = 0; SIZE_T kb = 0; DWORD ec = 0; std::string actual, expected, err; };

static RunRes RunTest(const std::wstring& work, const TestCase& t, const IOMode& io, int timeMs, int memMB) {
    RunRes rr;
    DeleteFileW((work + L"\\_out.txt").c_str()); DeleteFileW((work + L"\\_err.txt").c_str());
    if (!io.inName.empty()) CopyFileW(t.in.c_str(), (work + L"\\" + io.inName).c_str(), FALSE);
    if (!io.outName.empty()) DeleteFileW((work + L"\\" + io.outName).c_str());

    SECURITY_ATTRIBUTES sa = { sizeof sa, 0, TRUE };
    HANDLE hin = io.inName.empty()
        ? CreateFileW(t.in.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0)
        : OpenNul(false);
    HANDLE hout = CreateFileW((work + L"\\_out.txt").c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    HANDLE herr = CreateFileW((work + L"\\_err.txt").c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (hin == INVALID_HANDLE_VALUE || hout == INVALID_HANDLE_VALUE || herr == INVALID_HANDLE_VALUE) {
        if (hin != INVALID_HANDLE_VALUE) CloseHandle(hin);
        if (hout != INVALID_HANDLE_VALUE) CloseHandle(hout);
        if (herr != INVALID_HANDLE_VALUE) CloseHandle(herr);
        return rr;
    }
    HANDLE job = CreateJobObjectW(0, 0);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = {};
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY | JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION;
        li.ProcessMemoryLimit = (SIZE_T)memMB * 1024 * 1024;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li);
    }
    STARTUPINFOW si = { sizeof si };
    si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = hin; si.hStdOutput = hout; si.hStdError = herr;
    std::wstring cmd = L"\"" + work + L"\\prog.exe\"";
    PROCESS_INFORMATION pi = {};
    BOOL ok = CreateProcessW(0, &cmd[0], 0, 0, TRUE, CREATE_SUSPENDED | CREATE_NO_WINDOW, 0, work.c_str(), &si, &pi);
    CloseHandle(hin); CloseHandle(hout); CloseHandle(herr);
    if (!ok) { if (job) CloseHandle(job); return rr; }
    bool assigned = job && AssignProcessToJobObject(job, pi.hProcess);
    ResumeThread(pi.hThread);

    bool tle = false, cancelled = false;
    ULONGLONG t0 = GetTickCount64();
    for (;;) {
        DWORD w = WaitForSingleObject(pi.hProcess, 10);
        if (w == WAIT_OBJECT_0) break;
        if (g_cancel) { cancelled = true; TerminateProcess(pi.hProcess, 1); break; }
        ULONGLONG cpu = CpuMs(pi.hProcess), wall = GetTickCount64() - t0;
        if (cpu > (ULONGLONG)timeMs || wall > (ULONGLONG)timeMs * 3 + 1000) { tle = true; TerminateProcess(pi.hProcess, 1); break; }
    }
    WaitForSingleObject(pi.hProcess, 3000);
    DWORD ec = 0; GetExitCodeProcess(pi.hProcess, &ec);
    ULONGLONG cpu = CpuMs(pi.hProcess), wall = GetTickCount64() - t0;
    rr.ms = cpu ? cpu : wall;
    SIZE_T peak = 0;
    if (assigned) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = {};
        if (QueryInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li, 0)) peak = li.PeakProcessMemoryUsed;
    }
    if (!peak) { PROCESS_MEMORY_COUNTERS pmc = {}; pmc.cb = sizeof pmc; if (GetProcessMemoryInfo(pi.hProcess, &pmc, sizeof pmc)) peak = pmc.PeakPagefileUsage; }
    rr.kb = peak / 1024;
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    if (job) CloseHandle(job);
    if (cancelled) { rr.v = V_ERR; return rr; }
    rr.ec = ec;
    ReadFileBytes(work + L"\\_err.txt", rr.err);
    ReadFileBytes(io.outName.empty() ? work + L"\\_out.txt" : work + L"\\" + io.outName, rr.actual);
    bool haveExp = ReadFileBytes(t.out, rr.expected);

    if (tle || rr.ms > (ULONGLONG)timeMs) { rr.v = V_TLE; return rr; }
    SIZE_T limit = (SIZE_T)memMB * 1024 * 1024;
    if (ec == 0xC0000017u || (ec != 0 && peak >= limit / 10 * 9) || (ec == 3 && peak >= limit / 2)) { rr.v = V_MLE; return rr; }
    if (ec != 0) { rr.v = V_RE; return rr; }
    if (!haveExp) { rr.v = V_ERR; return rr; }
    rr.v = (NormLines(rr.actual) == NormLines(rr.expected)) ? V_AC : V_WA;
    return rr;
}

// ---- chi tiet tung test (giai thich nhu CodeJudge cu)
static std::wstring Crlf(const std::wstring& in) {
    std::wstring o; o.reserve(in.size() + 16);
    for (size_t i = 0; i < in.size(); i++) {
        if (in[i] == L'\r') continue;
        if (in[i] == L'\n') o += L"\r\n"; else o += in[i];
    }
    return o;
}
static std::wstring Clip(const std::string& s, size_t n = 3000) {
    std::wstring w = Crlf(U2W(s.size() > n ? s.substr(0, n) : s));
    if (s.size() > n) w += L"\r\n... (đã cắt bớt)";
    return w;
}
static std::wstring ClipLine(const std::string& s) {
    std::wstring w = U2W(s.size() > 160 ? s.substr(0, 160) : s);
    if (s.size() > 160) w += L"...";
    return w;
}
static std::wstring BuildDetail(const std::wstring& name, const RunRes& rr, int timeMs, int memMB, const std::string& input) {
    wchar_t b[256];
    std::wstring d = L"Test " + name + L"\r\n";
    swprintf(b, 256, L"Thời gian: %llu ms   Bộ nhớ: %llu KB\r\n\r\n", (unsigned long long)rr.ms, (unsigned long long)rr.kb);
    d += b;
    switch (rr.v) {
    case V_AC: d += L"Đúng (Accepted).\r\n"; break;
    case V_TLE:
        swprintf(b, 256, L"Chạy quá %d ms.\r\n", timeMs); d += b;
        d += L" - Vòng lặp vô hạn?\r\n - Thuật toán quá chậm (vd O(n^2) với n lớn)?\r\n - Nhập/xuất chậm: dùng ios::sync_with_stdio(false); cin.tie(0);\r\n";
        break;
    case V_MLE:
        swprintf(b, 256, L"Dùng quá %d MB bộ nhớ.\r\n", memMB); d += b;
        d += L" - Mảng/vector quá lớn hoặc cấp phát vô hạn.\r\n";
        break;
    case V_RE:
        swprintf(b, 256, L"Chương trình kết thúc bất thường. Mã thoát: 0x%08lX\r\n", (unsigned long)rr.ec); d += b;
        d += L" - Truy cập ngoài mảng hoặc con trỏ null.\r\n - Tràn stack: đệ quy quá sâu hoặc mảng cục bộ quá lớn.\r\n"
             L" - Chia cho 0 / tràn số nguyên.\r\n - abort(): assert sai, exception không bắt, hoặc bad_alloc.\r\n";
        if (!rr.err.empty()) { d += L"\r\nstderr:\r\n"; d += Clip(rr.err, 1500); d += L"\r\n"; }
        break;
    case V_WA: {
        std::vector<std::string> A = NormLines(rr.expected), B = NormLines(rr.actual);
        size_t i = 0, n = std::min(A.size(), B.size());
        while (i < n && A[i] == B[i]) i++;
        static const std::string none;
        const std::string& a = i < A.size() ? A[i] : none; const std::string& c = i < B.size() ? B[i] : none;
        size_t col = 0, m = std::min(a.size(), c.size());
        while (col < m && a[col] == c[col]) col++;
        swprintf(b, 256, L"Khác nhau đầu tiên ở dòng %d, cột %d\r\n", (int)i + 1, (int)col + 1); d += b;
        d += L"  Chuẩn  : "; d += ClipLine(a); d += L"\r\n  Của bạn: "; d += ClipLine(c);
        d += L"\r\n\r\nGợi ý nguyên nhân:\r\n";
        bool empty = true; for (char ch : rr.actual) if (!isspace((unsigned char)ch)) { empty = false; break; }
        if (empty) d += L" - Chương trình không in gì: quên in kết quả, hoặc đọc/ghi sai tên file (freopen).\r\n";
        if (A.size() != B.size()) {
            swprintf(b, 256, L" - Số dòng khác nhau (chuẩn %d, của bạn %d): in thừa/thiếu dòng hoặc xuống dòng sai.\r\n", (int)A.size(), (int)B.size()); d += b;
        }
        d += L" - Kiểm tra định dạng in (dấu cách, chữ hoa/thường, dấu câu) và các trường hợp đặc biệt.\r\n"
             L" - Sai giá trị số: kiểm tra tràn số (dùng long long), chia nguyên/chia thực, công thức và trường hợp biên (n = 0, 1, số âm).\r\n"
             L" - Biến/mảng chưa khởi tạo hoặc chưa reset giữa các lần chạy cũng có thể gây sai.\r\n";
        break;
    }
    default: d += L"Không chạy được test này (kiểm tra file .out hoặc quyền truy cập).\r\n"; return d;
    }
    d += L"\r\n--- Input ---\r\n"; d += Clip(input);
    d += L"\r\n--- Output chuẩn ---\r\n"; d += Clip(rr.expected);
    d += L"\r\n--- Output của bạn ---\r\n"; d += Clip(rr.actual);
    d += L"\r\n";
    return d;
}
static std::wstring TestName(const std::wstring& root, const TestCase& t) {
    std::wstring r = root; while (r.size() > 3 && (r.back() == L'\\' || r.back() == L'/')) r.pop_back();
    size_t ls = t.in.find_last_of(L"\\/");
    std::wstring dir = t.in.substr(0, ls), f = t.in.substr(ls + 1);
    if (dir.size() > r.size() && _wcsnicmp(dir.c_str(), r.c_str(), r.size()) == 0) return dir.substr(r.size() + 1);
    size_t d = f.find_last_of(L'.');
    return d == std::wstring::npos ? f : f.substr(0, d);
}

// ------------------------------------------------------------------ worker thread
enum { K_COMPILING = 1, K_PROGRESS, K_COMPILE_OK, K_COMPILE_ERR, K_JUDGE_DONE, K_CANCELLED, K_ERROR, K_ROW };
struct UiMsg { int kind = 0; int a = 0, b = 0; std::wstring text; TestRow row; };
struct Job { bool judge; std::wstring code, dir, io, gpp; int timeMs, memMB, pts; };
static void Post(int kind, int a = 0, int b = 0, const std::wstring& text = L"") {
    UiMsg* m = new UiMsg; m->kind = kind; m->a = a; m->b = b; m->text = text;
    PostMessageW(g_wnd, WM_APP_UI, 0, (LPARAM)m);
}
static DWORD WINAPI Worker(LPVOID p) {
    Job* j = (Job*)p;
    CreateDirectoryW(g_work.c_str(), 0);
    Post(K_COMPILING);
    std::wstring gpp = FindGpp(j->gpp);
    if (gpp.empty()) { Post(K_ERROR, 0, 0, kNoGpp); delete j; return 0; }
    CompileResult cr = CompileCode(j->code, g_work, gpp);
    if (g_cancel) { Post(K_CANCELLED); delete j; return 0; }
    if (!cr.ok) { Post(K_COMPILE_ERR, cr.line, 0, cr.text); delete j; return 0; }
    if (!j->judge) { Post(K_COMPILE_OK, (int)cr.ms); delete j; return 0; }

    std::vector<TestCase> tests;
    FindTests(j->dir, 0, tests);
    if (tests.empty()) {
        Post(K_ERROR, 0, 0, L"Không tìm thấy test (cặp .inp/.out hoặc .in/.out, nằm trực tiếp trong thư mục hoặc trong các thư mục con) tại:\r\n" + j->dir);
        delete j; return 0;
    }
    std::sort(tests.begin(), tests.end(), [](const TestCase& a, const TestCase& b) { return StrCmpLogicalW(a.in.c_str(), b.in.c_str()) < 0; });
    IOMode io = DetectIO(j->code, j->io);
    int total = (int)tests.size(), ac = 0;
    double sumMs = 0; SIZE_T maxKb = 0;
    Post(K_PROGRESS, 0, total);
    for (int i = 0; i < total; i++) {
        if (g_cancel) { Post(K_CANCELLED); delete j; return 0; }
        RunRes r = RunTest(g_work, tests[i], io, j->timeMs, j->memMB);
        if (g_cancel) { Post(K_CANCELLED); delete j; return 0; }
        if (r.v == V_AC) ac++;
        sumMs += (double)r.ms; maxKb = std::max(maxKb, r.kb);
        {
            static const wchar_t* lab[] = { L"AC", L"WA", L"TLE", L"MLE", L"RE", L"ERR" };
            UiMsg* um = new UiMsg; um->kind = K_ROW;
            TestRow& row = um->row;
            row.name = TestName(j->dir, tests[i]);
            row.label = lab[r.v]; row.verdict = (int)r.v;
            wchar_t tb[32]; swprintf(tb, 32, L"%.3fs", r.ms / 1000.0); row.time = tb;
            row.score = (r.v == V_AC) ? j->pts : 0;
            std::string input; ReadFileBytes(tests[i].in, input);
            row.detail = BuildDetail(row.name, r, j->timeMs, j->memMB, input);
            PostMessageW(g_wnd, WM_APP_UI, 0, (LPARAM)um);
        }
        Post(K_PROGRESS, i + 1, total);
    }
    wchar_t buf[256];
    swprintf(buf, 256, L"Tổng điểm: %d/%d   |   AC: %d/%d   |   Thời gian TB: %.3fs   |   RAM lớn nhất: %lu KB",
        ac * j->pts, total * j->pts, ac, total, total ? sumMs / total / 1000.0 : 0.0, (unsigned long)maxKb);
    Post(K_JUDGE_DONE, ac, total, buf);
    delete j;
    return 0;
}

// ------------------------------------------------------------------ UI helpers
static void UpdateTitle() {
    std::wstring t = L"CodeJudge C++ - ";
    t += g_path.empty() ? L"(chưa đặt tên)" : FileNameOnly(g_path);
    if (g_dirty) t += L" *";
    SetWindowTextW(g_wnd, t.c_str());
}
static void SetStatus(const std::wstring& s) { SetWindowTextW(g_status, s.c_str()); }
static void SetBusy(bool b) {
    g_busy = b;
    for (int i = 0; i < 7; i++) if (g_btnIds[i] != ID_JUDGE) EnableWindow(g_btn[i], !b);
    SetWindowTextW(g_btn[4], b ? L"Dừng (F10)" : L"Chấm bài (F10)");
    InvalidateRect(g_btn[4], 0, TRUE);
    EnableWindow(g_inTime, !b); EnableWindow(g_inMem, !b); EnableWindow(g_inPts, !b); EnableWindow(g_inIO, !b);
    SendMessageW(g_edit, EM_SETREADONLY, b, 0);
}
static void SaveSettings() {
    IniSet(L"gpp", g_gpp);
    wchar_t b[32];
    GetWindowTextW(g_inTime, b, 32); IniSet(L"time", b);
    GetWindowTextW(g_inMem, b, 32); IniSet(L"mem", b);
    GetWindowTextW(g_inPts, b, 32); IniSet(L"pts", b);
    wchar_t io[260]; GetWindowTextW(g_inIO, io, 260); IniSet(L"io", io);
}
static bool SaveFileAs(bool as) {
    if (g_path.empty() || as) {
        wchar_t f[MAX_PATH] = L"";
        if (!g_path.empty()) wcsncpy(f, g_path.c_str(), MAX_PATH - 1);
        OPENFILENAMEW o = { sizeof o }; o.hwndOwner = g_wnd;
        o.lpstrFilter = L"C++ (*.cpp)\0*.cpp\0Tất cả\0*.*\0"; o.lpstrFile = f; o.nMaxFile = MAX_PATH;
        o.lpstrDefExt = L"cpp"; o.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
        if (!GetSaveFileNameW(&o)) return false;
        g_path = f;
    }
    std::wstring t = GetEditorText(), crlf;
    for (wchar_t c : t) { if (c == L'\r') crlf += L"\r\n"; else crlf += c; }
    if (!WriteFileBytes(g_path, W2U(crlf))) { MessageBoxW(g_wnd, L"Không lưu được file.", L"CodeJudge", MB_ICONERROR); return false; }
    g_dirty = false; UpdateTitle();
    return true;
}
static bool ConfirmDiscard() {
    if (!g_dirty) return true;
    int r = MessageBoxW(g_wnd, L"File chưa được lưu. Lưu lại không?", L"CodeJudge", MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDCANCEL) return false;
    if (r == IDYES) return SaveFileAs(false);
    return true;
}
static void DoNew() {
    if (!ConfirmDiscard()) return;
    SetEditorText(L"#include <bits/stdc++.h>\nusing namespace std;\n\nint main() {\n    ios::sync_with_stdio(false);\n    cin.tie(nullptr);\n    \n    return 0;\n}\n");
    g_path.clear(); g_dirty = false; Highlight(); UpdateTitle();
    SetBar(BS_IDLE, 0, L"Sẵn sàng"); SetStatus(L"Sẵn sàng.");
}
static void DoOpen() {
    if (!ConfirmDiscard()) return;
    wchar_t f[MAX_PATH] = L"";
    OPENFILENAMEW o = { sizeof o }; o.hwndOwner = g_wnd;
    o.lpstrFilter = L"C++ (*.cpp;*.cc;*.cxx;*.h)\0*.cpp;*.cc;*.cxx;*.h\0Tất cả\0*.*\0";
    o.lpstrFile = f; o.nMaxFile = MAX_PATH; o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&o)) return;
    std::string raw;
    if (!ReadFileBytes(f, raw)) { MessageBoxW(g_wnd, L"Không mở được file.", L"CodeJudge", MB_ICONERROR); return; }
    if (raw.size() >= 3 && (unsigned char)raw[0] == 0xEF && (unsigned char)raw[1] == 0xBB && (unsigned char)raw[2] == 0xBF) raw.erase(0, 3);
    SetEditorText(U2W(raw));
    g_path = f; g_dirty = false; Highlight(); UpdateTitle();
    SetBar(BS_IDLE, 0, L"Sẵn sàng"); SetStatus(L"Sẵn sàng.");
}
static void DoChooseGpp() {
    wchar_t f[MAX_PATH] = L"g++.exe";
    OPENFILENAMEW o = { sizeof o }; o.hwndOwner = g_wnd;
    o.lpstrFilter = L"g++.exe\0g++.exe\0Tất cả\0*.*\0"; o.lpstrFile = f; o.nMaxFile = MAX_PATH; o.Flags = OFN_FILEMUSTEXIST;
    if (!GetOpenFileNameW(&o)) return;
    g_gpp = f; SaveSettings();
    SetStatus(L"Đã chọn g++: " + g_gpp);
}
static bool PickFolder(HWND owner, std::wstring& out) {
    IFileOpenDialog* d = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, 0, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return false;
    DWORD o = 0; d->GetOptions(&o); d->SetOptions(o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    d->SetTitle(L"Chọn thư mục chứa bộ test (.inp/.out hoặc .in/.out)");
    d->SetOkButtonLabel(L"Chọn thư mục này");
    if (FAILED(d->Show(owner))) { d->Release(); return false; }
    IShellItem* it = nullptr;
    if (FAILED(d->GetResult(&it))) { d->Release(); return false; }
    PWSTR p = nullptr; bool ok = false;
    if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p)) && p) { out = p; CoTaskMemFree(p); ok = true; }
    it->Release(); d->Release();
    return ok;
}
static void StartJob(bool judge) {
    if (g_busy) { if (judge) { g_cancel = true; SetStatus(L"Đang dừng..."); } return; }
    std::wstring code = GetEditorText();
    if (Trim(code).empty()) { MessageBoxW(g_wnd, L"Chưa có code.", L"CodeJudge", MB_ICONINFORMATION); return; }
    std::wstring dir;
    if (judge && !PickFolder(g_wnd, dir)) return;
    SaveSettings();
    Job* j = new Job;
    j->judge = judge; j->code = code; j->dir = dir; j->gpp = g_gpp;
    wchar_t io[260]; GetWindowTextW(g_inIO, io, 260); j->io = io;
    j->timeMs = ReadIntEdit(g_inTime, 1000, 50, 60000);
    j->memMB = ReadIntEdit(g_inMem, 256, 16, 4096);
    j->pts = ReadIntEdit(g_inPts, 10, 1, 1000);
    if (judge) {
        g_rows.clear(); ListView_DeleteAllItems(g_list);
        SetWindowTextW(g_detail, L"Đang chấm...");
    }
    g_cancel = false;
    g_barDisp = 0;
    SetBusy(true);
    SetBar(BS_COMPILING, 0, L"Đang biên dịch…");
    SetStatus(judge ? L"Đang biên dịch trước khi chấm..." : L"Đang biên dịch...");
    if (g_thread) { CloseHandle(g_thread); g_thread = nullptr; }
    g_thread = CreateThread(0, 0, Worker, j, 0, 0);
}
static void OnUi(UiMsg* m) {
    switch (m->kind) {
    case K_COMPILING:
        SetBar(BS_COMPILING, 0, L"Đang biên dịch…");
        break;
    case K_PROGRESS: {
        g_barDisp = std::min(g_barDisp, 1000.0 * m->a / std::max(1, m->b));
        SetBar(BS_RUNNING, 1000.0 * m->a / std::max(1, m->b), L"");
        wchar_t b[96]; swprintf(b, 96, L"Đang chấm test %d/%d...", std::min(m->a + 1, m->b), m->b);
        SetStatus(b);
        break;
    }
    case K_COMPILE_OK: {
        SetBusy(false);
        g_barDisp = 0;
        SetBar(BS_OK, 1000, L"Biên dịch thành công");
        wchar_t b[96]; swprintf(b, 96, L"Biên dịch thành công (%d ms).", m->a); SetStatus(b);
        break;
    }
    case K_COMPILE_ERR:
        SetBusy(false);
        g_barDisp = 0;
        SetBar(BS_BAD, 1000, L"Lỗi biên dịch");
        SetStatus(L"Lỗi biên dịch.");
        MarkErrorLine(m->a);
        ShowTextDialog(g_wnd, L"Lỗi biên dịch", m->text, true);
        break;
    case K_ROW: {
        g_rows.push_back(m->row);
        int idx = (int)g_rows.size() - 1;
        LVITEMW it = {}; it.mask = LVIF_TEXT; it.iItem = idx; it.pszText = (LPWSTR)m->row.name.c_str();
        ListView_InsertItem(g_list, &it);
        ListView_SetItemText(g_list, idx, 1, (LPWSTR)m->row.label.c_str());
        ListView_SetItemText(g_list, idx, 2, (LPWSTR)m->row.time.c_str());
        wchar_t sb[16]; swprintf(sb, 16, L"%d", m->row.score);
        ListView_SetItemText(g_list, idx, 3, sb);
        ListView_EnsureVisible(g_list, idx, FALSE);
        break;
    }
    case K_JUDGE_DONE: {
        SetBusy(false);
        {
            int first = -1;
            for (size_t i = 0; i < g_rows.size(); i++) if (g_rows[i].verdict != 0) { first = (int)i; break; }
            if (first >= 0) {
                ListView_SetItemState(g_list, first, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                ListView_EnsureVisible(g_list, first, FALSE);
            } else {
                SetWindowTextW(g_detail, L"Tất cả test đều đúng. Bấm vào một dòng để xem chi tiết (input, output chuẩn, output của bạn).");
            }
        }
        BarState st = (m->a == m->b) ? BS_OK : (m->a == 0 ? BS_BAD : BS_PARTIAL);
        wchar_t b[96]; swprintf(b, 96, L"Hoàn tất  ·  AC %d/%d", m->a, m->b);
        SetBar(st, 1000, b);
        SetStatus(m->text);
        break;
    }
    case K_CANCELLED:
        SetBusy(false);
        SetBar(BS_STOPPED, g_barDisp, L"Đã dừng");
        SetStatus(L"Đã dừng chấm bài.");
        break;
    case K_ERROR:
        SetBusy(false);
        SetBar(BS_IDLE, 0, L"Sẵn sàng");
        SetStatus(L"Không thể chấm bài.");
        MessageBoxW(g_wnd, m->text.c_str(), L"CodeJudge", MB_ICONWARNING);
        break;
    }
    delete m;
}

// ------------------------------------------------------------------ layout / window
static void Layout() {
    RECT rc; GetClientRect(g_wnd, &rc);
    int W = rc.right, H = rc.bottom, mg = S(12);
    HDC dc = GetDC(g_wnd); HGDIOBJ of = SelectObject(dc, g_uiBold);
    const wchar_t* names[7] = { L"Mới", L"Mở file", L"Lưu", L"Biên dịch (F9)", L"Chấm bài (F10)", L"Chọn g++", L"Hướng dẫn (F1)" };
    int x = mg, y = mg, bh = S(36);
    for (int i = 0; i < 7; i++) {
        SIZE sz; GetTextExtentPoint32W(dc, names[i], (int)wcslen(names[i]), &sz);
        int bw = std::max(S(64), (int)sz.cx + S(34));
        if (i == 4) bw = std::max(bw, S(138));                       // keeps width when it reads "Dừng (F10)"
        MoveWindow(g_btn[i], x, y, bw, bh, TRUE);
        x += bw + S(8);
        if (i == 2 || i == 4) x += S(6);
    }
    SelectObject(dc, g_ui);
    int y2 = y + bh + S(12), eh = S(26); x = mg;
    HWND lbls[4] = { g_lbl[0], g_lbl[1], g_lbl[2], g_lbl[3] };
    HWND eds[4] = { g_inTime, g_inMem, g_inPts, g_inIO };
    int ew[4] = { S(70), S(64), S(56), S(120) };
    for (int i = 0; i < 4; i++) {
        wchar_t t[128]; GetWindowTextW(lbls[i], t, 128);
        SIZE sz; GetTextExtentPoint32W(dc, t, (int)wcslen(t), &sz);
        MoveWindow(lbls[i], x, y2 + (eh - sz.cy) / 2, sz.cx + S(2), sz.cy + S(2), TRUE);
        x += sz.cx + S(8);
        MoveWindow(eds[i], x, y2, ew[i], eh, TRUE);
        x += ew[i] + S(18);
    }
    SelectObject(dc, of); ReleaseDC(g_wnd, dc);
    int barH = S(30), stH = S(20);
    int barY = H - mg - barH, stY = barY - S(6) - stH;
    int edTop = y2 + eh + S(12), edBot = stY - S(8);
    int contentH = std::max(S(60), edBot - edTop);
    int leftW = (W - 3 * mg) / 2, rightW = W - 3 * mg - leftW, rx = mg * 2 + leftW;
    MoveWindow(g_edit, mg, edTop, leftW, contentH, TRUE);
    int listH = contentH * 45 / 100;
    MoveWindow(g_list, rx, edTop, rightW, listH, TRUE);
    MoveWindow(g_detail, rx, edTop + listH + S(8), rightW, contentH - listH - S(8), TRUE);
    {
        int cw = rightW - S(24);
        ListView_SetColumnWidth(g_list, 0, cw * 34 / 100);
        ListView_SetColumnWidth(g_list, 1, cw * 22 / 100);
        ListView_SetColumnWidth(g_list, 2, cw * 24 / 100);
        ListView_SetColumnWidth(g_list, 3, cw * 20 / 100);
    }
    MoveWindow(g_status, mg, stY, W - 2 * mg, stH, TRUE);
    MoveWindow(g_bar, mg, barY, W - 2 * mg, barH, TRUE);
}
static HWND MakeLabel(const wchar_t* t, int id) {
    HWND h = CreateWindowExW(0, L"STATIC", t, WS_CHILD | WS_VISIBLE | SS_NOPREFIX, 0, 0, 10, 10, g_wnd, (HMENU)(INT_PTR)id, g_inst, 0);
    SendMessageW(h, WM_SETFONT, (WPARAM)g_ui, TRUE);
    return h;
}
static HWND MakeEdit(int id, const wchar_t* text, bool number) {
    HWND h = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | (number ? ES_NUMBER | ES_CENTER : 0),
        0, 0, 10, 10, g_wnd, (HMENU)(INT_PTR)id, g_inst, 0);
    SendMessageW(h, WM_SETFONT, (WPARAM)g_ui, TRUE);
    return h;
}
static void OnCreate() {
    const wchar_t* names[7] = { L"Mới", L"Mở file", L"Lưu", L"Biên dịch (F9)", L"Chấm bài (F10)", L"Chọn g++", L"Hướng dẫn (F1)" };
    for (int i = 0; i < 7; i++) {
        g_btn[i] = CreateWindowExW(0, L"BUTTON", names[i], WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 10, 10, g_wnd, (HMENU)(INT_PTR)g_btnIds[i], g_inst, 0);
        SetWindowSubclass(g_btn[i], BtnSub, 1, 0);
    }
    g_lbl[0] = MakeLabel(L"Thời gian (ms):", ID_LBL_TIME);
    g_inTime = MakeEdit(ID_TIME, IniGet(L"time", L"1000").c_str(), true);
    g_lbl[1] = MakeLabel(L"Bộ nhớ (MB):", ID_LBL_MEM);
    g_inMem = MakeEdit(ID_MEM, IniGet(L"mem", L"256").c_str(), true);
    g_lbl[2] = MakeLabel(L"Điểm/test:", ID_LBL_PTS);
    g_inPts = MakeEdit(ID_PTS, IniGet(L"pts", L"10").c_str(), true);
    g_lbl[3] = MakeLabel(L"File vào/ra (trống = tự nhận):", ID_LBL_IO);
    g_inIO = MakeEdit(ID_IO, IniGet(L"io", L"").c_str(), false);
    SendMessageW(g_inIO, EM_SETLIMITTEXT, 255, 0);

    LoadLibraryW(L"Msftedit.dll");
    g_edit = CreateWindowExW(0, L"RICHEDIT50W", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | WS_VSCROLL | WS_HSCROLL |
        ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_WANTRETURN | ES_NOHIDESEL, 0, 0, 10, 10, g_wnd, (HMENU)ID_EDIT, g_inst, 0);
    SendMessageW(g_edit, EM_SETBKGNDCOLOR, 0, RGB(255, 255, 255));
    CHARFORMAT2W cf = {}; cf.cbSize = sizeof cf; cf.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR;
    wcscpy(cf.szFaceName, L"Consolas"); cf.yHeight = 220; cf.crTextColor = RGB(30, 30, 30);
    SendMessageW(g_edit, EM_SETCHARFORMAT, SCF_ALL, (LPARAM)&cf);
    SendMessageW(g_edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(8), S(8)));
    SendMessageW(g_edit, EM_SETEVENTMASK, 0, ENM_CHANGE);
    SetWindowSubclass(g_edit, EditSub, 1, 0);

    g_list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
        0, 0, 10, 10, g_wnd, (HMENU)ID_LIST, g_inst, 0);
    ListView_SetExtendedListViewStyle(g_list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    SendMessageW(g_list, WM_SETFONT, (WPARAM)g_ui, TRUE);
    {
        const wchar_t* cn[4] = { L"Test", L"Kết quả", L"Thời gian", L"Điểm" };
        for (int i = 0; i < 4; i++) {
            LVCOLUMNW c = {}; c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT; c.fmt = LVCFMT_LEFT; c.cx = S(100); c.pszText = (LPWSTR)cn[i];
            ListView_InsertColumn(g_list, i, &c);
        }
    }
    g_detail = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"Chưa chấm bài.\r\nBấm \"Chấm bài (F10)\" để chọn thư mục test. Sau khi chấm, chọn một dòng kết quả để xem chi tiết (input, output chuẩn, output của bạn, gợi ý).",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_AUTOHSCROLL, 0, 0, 10, 10, g_wnd, (HMENU)ID_DETAIL, g_inst, 0);
    SendMessageW(g_detail, WM_SETFONT, (WPARAM)g_monoFont, TRUE);
    SendMessageW(g_detail, EM_SETSEL, 0, 0);

    g_status = CreateWindowExW(0, L"STATIC", L"Sẵn sàng.", WS_CHILD | WS_VISIBLE | SS_NOPREFIX | SS_ENDELLIPSIS, 0, 0, 10, 10, g_wnd, (HMENU)ID_STATUS, g_inst, 0);
    SendMessageW(g_status, WM_SETFONT, (WPARAM)g_ui, TRUE);

    WNDCLASSEXW bc = { sizeof bc }; bc.lpfnWndProc = BarProc; bc.hInstance = g_inst; bc.hCursor = LoadCursor(0, IDC_ARROW); bc.lpszClassName = L"CJBar";
    RegisterClassExW(&bc);
    g_bar = CreateWindowExW(0, L"CJBar", L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, g_wnd, (HMENU)ID_BAR, g_inst, 0);

    g_gpp = IniGet(L"gpp", L"");
    SetEditorText(L"#include <bits/stdc++.h>\nusing namespace std;\n\nint main() {\n    ios::sync_with_stdio(false);\n    cin.tie(nullptr);\n    \n    return 0;\n}\n");
    Highlight();
    g_dirty = false;
    UpdateTitle();
    Layout();
    SetTimer(g_wnd, TM_ANIM, 16, 0);
}
static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE: g_wnd = h; OnCreate(); return 0;
    case WM_SIZE: if (g_edit && w != SIZE_MINIMIZED) Layout(); return 0;
    case WM_GETMINMAXINFO: { MINMAXINFO* mi = (MINMAXINFO*)l; mi->ptMinTrackSize.x = S(960); mi->ptMinTrackSize.y = S(560); return 0; }
    case WM_COMMAND: {
        int id = LOWORD(w);
        if (id == ID_EDIT && HIWORD(w) == EN_CHANGE) {
            if (!g_loading) { if (!g_dirty) { g_dirty = true; UpdateTitle(); } SetTimer(h, TM_HL, 120, 0); }
            return 0;
        }
        switch (id) {
        case ID_NEW: if (!g_busy) DoNew(); break;
        case ID_OPEN: if (!g_busy) DoOpen(); break;
        case ID_SAVE: if (!g_busy) SaveFileAs(false); break;
        case ID_COMPILE: StartJob(false); break;
        case ID_JUDGE: StartJob(true); break;
        case ID_GPP: if (!g_busy) DoChooseGpp(); break;
        case ID_HELP: ShowTextDialog(h, L"Hướng dẫn", kHelp, false); break;
        }
        return 0;
    }
    case WM_DRAWITEM: if (((DRAWITEMSTRUCT*)l)->CtlType == ODT_BUTTON) { DrawBtn((DRAWITEMSTRUCT*)l); return TRUE; } break;
    case WM_NOTIFY: {
        NMHDR* nh = (NMHDR*)l;
        if (nh->hwndFrom == g_list) {
            if (nh->code == LVN_ITEMCHANGED) {
                NMLISTVIEW* nl = (NMLISTVIEW*)l;
                if ((nl->uChanged & LVIF_STATE) && (nl->uNewState & LVIS_SELECTED) && nl->iItem >= 0 && nl->iItem < (int)g_rows.size()) {
                    SetWindowTextW(g_detail, g_rows[nl->iItem].detail.c_str());
                    SendMessageW(g_detail, EM_SETSEL, 0, 0);
                }
            } else if (nh->code == NM_CUSTOMDRAW) {
                NMLVCUSTOMDRAW* cd = (NMLVCUSTOMDRAW*)l;
                if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
                if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                    size_t i = (size_t)cd->nmcd.dwItemSpec;
                    if (i < g_rows.size()) {
                        switch (g_rows[i].verdict) {
                        case V_AC: cd->clrText = RGB(22, 140, 80); break;
                        case V_WA: cd->clrText = RGB(205, 50, 45); break;
                        case V_TLE: case V_MLE: cd->clrText = RGB(200, 110, 20); break;
                        default: cd->clrText = RGB(160, 50, 150); break;
                        }
                    }
                    return CDRF_NEWFONT;
                }
            }
        }
        break;
    }
    case WM_CTLCOLORSTATIC:
        if ((HWND)l == g_detail) { SetBkColor((HDC)w, RGB(255, 255, 255)); SetTextColor((HDC)w, C_TEXT); return (LRESULT)GetStockObject(WHITE_BRUSH); }
        SetBkColor((HDC)w, C_BG);
        SetTextColor((HDC)w, (HWND)l == g_status ? C_MUTED : C_TEXT);
        return (LRESULT)g_bgBrush;
    case WM_TIMER:
        if (w == TM_HL) { KillTimer(h, TM_HL); Highlight(); }
        else if (w == TM_ANIM) {
            bool redraw = false;
            double diff = g_barTarget - g_barDisp;
            if (g_barState != BS_IDLE && g_barState != BS_COMPILING && std::fabs(diff) > 0.4) {
                double step = diff * 0.12;
                if (std::fabs(step) < 1.5) step = diff > 0 ? 1.5 : -1.5;
                g_barDisp = (std::fabs(step) >= std::fabs(diff)) ? g_barTarget : g_barDisp + step;
                redraw = true;
            }
            if (g_barState == BS_RUNNING || g_barState == BS_COMPILING) {
                g_shimmer += S(5); g_marq = (g_marq + 14) % 1000; redraw = true;
            }
            if (redraw) InvalidateRect(g_bar, 0, FALSE);
        }
        return 0;
    case WM_APP_UI: OnUi((UiMsg*)l); return 0;
    case WM_CLOSE: {
        if (g_busy) {
            if (MessageBoxW(h, L"Đang chấm/biên dịch. Vẫn thoát?", L"CodeJudge", MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
            g_cancel = true;
        }
        if (!ConfirmDiscard()) return 0;
        DestroyWindow(h);
        return 0;
    }
    case WM_DESTROY:
        SaveSettings();
        g_cancel = true;
        if (g_thread) { WaitForSingleObject(g_thread, 4000); CloseHandle(g_thread); g_thread = nullptr; }
        DeleteDirContents(g_work); RemoveDirectoryW(g_work.c_str());
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, LPWSTR, int nShow) {
    g_inst = hi;
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    CoInitializeEx(0, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX ic = { sizeof ic, ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS | ICC_WIN95_CLASSES };
    InitCommonControlsEx(&ic);
    HDC sdc = GetDC(0); g_dpi = GetDeviceCaps(sdc, LOGPIXELSX); ReleaseDC(0, sdc);

    wchar_t exe[MAX_PATH]; GetModuleFileNameW(0, exe, MAX_PATH);
    g_exeDir = exe; g_exeDir = g_exeDir.substr(0, g_exeDir.find_last_of(L"\\/"));
    g_ini = g_exeDir + L"\\settings.ini";
    wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp);
    std::wstring t = tmp; while (!t.empty() && t.back() == L'\\') t.pop_back();
    wchar_t pid[32]; swprintf(pid, 32, L"%lu", GetCurrentProcessId());
    g_work = t + L"\\CodeJudge_" + pid;

    g_ui = CreateFontW(-MulDiv(9, g_dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    g_uiBold = CreateFontW(-MulDiv(9, g_dpi, 72), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    g_monoFont = CreateFontW(-MulDiv(10, g_dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, FIXED_PITCH, L"Consolas");
    g_bgBrush = CreateSolidBrush(C_BG);

    WNDCLASSEXW wc = { sizeof wc };
    wc.lpfnWndProc = WndProc; wc.hInstance = hi; wc.hCursor = LoadCursor(0, IDC_ARROW);
    wc.hbrBackground = g_bgBrush; wc.lpszClassName = L"CodeJudgeWnd";
    wc.hIcon = LoadIcon(hi, MAKEINTRESOURCE(100)); wc.hIconSm = wc.hIcon;
    RegisterClassExW(&wc);

    ACCEL ac[] = {
        { FVIRTKEY, VK_F1, ID_HELP }, { FVIRTKEY, VK_F9, ID_COMPILE }, { FVIRTKEY, VK_F10, ID_JUDGE },
        { FVIRTKEY | FCONTROL, 'S', ID_SAVE }, { FVIRTKEY | FCONTROL, 'O', ID_OPEN }, { FVIRTKEY | FCONTROL, 'N', ID_NEW } };
    g_accel = CreateAcceleratorTableW(ac, 6);

    HWND w = CreateWindowExW(0, L"CodeJudgeWnd", L"CodeJudge C++", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, S(1240), S(740), 0, 0, hi, 0);
    if (!w) return 1;
    ShowWindow(w, nShow); UpdateWindow(w);
    SetFocus(g_edit);

    MSG msg;
    while (GetMessageW(&msg, 0, 0, 0) > 0) {
        if (!TranslateAcceleratorW(w, g_accel, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
    CoUninitialize();
    return (int)msg.wParam;
}
