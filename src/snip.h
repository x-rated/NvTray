// PrtScr: obraz zamrzne a nahore je lista jako u Vystrizku.
// Foto: obdelnik / volny tvar / okno / cela obrazovka -> schranka, "text" -> rozpoznany text do schranky.
// Video: obdelnik / okno / cela obrazovka se nahrava do MP4 (zastaveni Alt+F9).
enum { SN_PHOTO, SN_VIDEO, SN_RECT, SN_WINDOW, SN_FULL, SN_FREE, SN_TEXT, SN_CLOSE, SN_MODE, SN_D3, SN_D5, SN_D10, SN_COUNT };
// polozky vyjizdeci nabidky: tvar vyberu a zpozdeni snimku
static bool snipInMenu(int id) { return (id >= SN_RECT && id <= SN_TEXT) || id >= SN_D3; }
static const int SN_DELAYS[] = { 3, 5, 10 };
static void snipCountdown(int seconds);
struct SnipWin { RECT r; HWND hwnd; };
#include "winshape.h"

static struct Snip {
    HWND wnd;
    HDC image, dimmed, back;          // zamrzly obraz, ztmavena kopie, buffer pro kresleni
    HBITMAP bmp[3];
    DWORD *pixels, *backPixels;
    POINT origin, down;               // levy horni roh virtualni plochy; misto stisku
    int w, h, hover, shape, unit;     // unit = 44 px pri 100 %
    int area;                         // tvar vyberu zvoleny v nabidce
    bool menu;
    COLORREF accent;
    RECT list, seg;                   // vyjizdeci nabidka, ramecek prepinace
    bool video, pressed;
    RECT sel, bar, button[SN_COUNT];
    HFONT font, icons, small;
    std::vector<POINT> path;          // volny tvar
    std::vector<SnipWin> windows;     // viditelna okna shora dolu (souradnice obrazu)
    std::vector<shape::Window> shapes; // jejich tvary s pruhlednosti, shora dolu
} g_snip;

static BOOL CALLBACK snipCollect(HWND w, LPARAM) {
    BOOL cloaked = FALSE; RECT r;
    DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    if (!IsWindowVisible(w) || IsIconic(w) || cloaked || (GetWindowLongW(w, GWL_EXSTYLE) & WS_EX_TRANSPARENT)) return TRUE;
    if (DwmGetWindowAttribute(w, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r)) != S_OK && !GetWindowRect(w, &r)) return TRUE; // bez stinu okolo
    OffsetRect(&r, -g_snip.origin.x, -g_snip.origin.y);
    RECT all = { 0, 0, g_snip.w, g_snip.h }, in;
    if (IntersectRect(&in, &r, &all)) g_snip.windows.push_back({ in, w });
    return TRUE;
}

// ke kteremu oknu patri nabidka / vyskakovaci okenko; jinak vraci okno samo
static HWND snipRoot(HWND w) {
    LONG style = GetWindowLongW(w, GWL_STYLE), ex = GetWindowLongW(w, GWL_EXSTYLE);
    wchar_t cls[32] = L"";
    GetClassNameW(w, cls, 32);
    bool menu = !lstrcmpW(cls, L"#32768"), owned = GetWindow(w, GW_OWNER) != nullptr;
    if (!menu && ((style & WS_CAPTION) == WS_CAPTION || !(style & WS_POPUP) || (!owned && !(ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE))))) return w;
    if (owned) return GetAncestor(w, GA_ROOTOWNER);
    DWORD thread = GetWindowThreadProcessId(w, nullptr);
    for (auto& x : g_snip.windows)
        if (x.hwnd != w && GetWindowThreadProcessId(x.hwnd, nullptr) == thread && (GetWindowLongW(x.hwnd, GWL_STYLE) & WS_CAPTION) == WS_CAPTION) return x.hwnd;
    return w;
}
// tvary vsech aspon zcasti viditelnych oken, hned pri zmrazeni (nez se zavrou nabidky)
static void snipShapes() {
    Snip& s = g_snip;
    s.shapes.clear();
    HRGN free = CreateRectRgn(0, 0, s.w, s.h);
    for (auto& x : s.windows) {
        if (s.shapes.size() >= 24) break;
        wchar_t cls[32] = L"";
        GetClassNameW(x.hwnd, cls, 32);
        if (!lstrcmpW(cls, L"Progman") || !lstrcmpW(cls, L"WorkerW") || !RectInRegion(free, &x.r)) continue;
        HRGN r = CreateRectRgnIndirect(&x.r);
        CombineRgn(free, free, r, RGN_DIFF);
        DeleteObject(r);
        shape::Window w = { x.hwnd, snipRoot(x.hwnd), {}, {} };
        if (DwmGetWindowAttribute(x.hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &w.r, sizeof(w.r)) != S_OK) continue;
        OffsetRect(&w.r, -s.origin.x, -s.origin.y);
        s.shapes.push_back(std::move(w));
    }
    DeleteObject(free);
    shape::grab(s.shapes);
}

static const SnipWin* snipWindowAt(POINT p) {
    for (auto& x : g_snip.windows) if (PtInRect(&x.r, p)) return &x;
    return nullptr;
}
// monitor v souradnicich obrazu
static RECT snipMonitor(POINT p, HMONITOR* handle = nullptr) {
    HMONITOR m = MonitorFromPoint({ p.x + g_snip.origin.x, p.y + g_snip.origin.y }, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(m, &mi);
    OffsetRect(&mi.rcMonitor, -g_snip.origin.x, -g_snip.origin.y);
    if (handle) *handle = m;
    return mi.rcMonitor;
}

#include "snip_draw.h"
#include "snip_output.h"

static void snipClick(int id) {
    Snip& s = g_snip;
    bool menu = s.menu;
    s.menu = false;
    if (id == SN_CLOSE) { DestroyWindow(s.wnd); return; }
    // zpozdeni je jednorazove: panel zmizi, po odpoctu se otevre znovu
    if (id >= SN_D3) { DestroyWindow(s.wnd); snipCountdown(SN_DELAYS[id - SN_D3]); return; }
    if (id == SN_MODE) s.menu = !menu;
    else if (id == SN_PHOTO || (id == SN_VIDEO && !recording())) {
        s.video = id == SN_VIDEO;
        if (s.video && s.area >= SN_FREE) s.area = SN_RECT;
        s.shape = s.area;
    }
    else if (id == SN_FULL) { snipLayout(); snipFull(); return; }
    else if (id >= SN_RECT && id <= SN_TEXT) s.area = s.shape = id;
    snipLayout();
    s.hover = -1;
    SetRectEmpty(&s.sel);
    InvalidateRect(s.wnd, nullptr, FALSE);
}

// kratke probliknuti vysledneho volneho tvaru, at je videt, co se zkopirovalo
static void snipFlash() {
    Snip& s = g_snip;
    BitBlt(s.back, 0, 0, s.w, s.h, s.dimmed, 0, 0, SRCCOPY);
    HRGN rgn = CreatePolygonRgn(s.path.data(), (int)s.path.size(), WINDING);
    if (!rgn) return;
    SelectClipRgn(s.back, rgn);
    BitBlt(s.back, 0, 0, s.w, s.h, s.image, 0, 0, SRCCOPY);
    SelectClipRgn(s.back, nullptr);
    HPEN pen = CreatePen(PS_SOLID, sx(2), RGB(255, 255, 255));
    HGDIOBJ oldPen = SelectObject(s.back, pen), oldBrush = SelectObject(s.back, GetStockObject(NULL_BRUSH));
    Polygon(s.back, s.path.data(), (int)s.path.size());
    SelectObject(s.back, oldPen); SelectObject(s.back, oldBrush);
    DeleteObject(pen); DeleteObject(rgn);
    HDC dc = GetDC(s.wnd);
    BitBlt(dc, 0, 0, s.w, s.h, s.back, 0, 0, SRCCOPY);
    ReleaseDC(s.wnd, dc);
    GdiFlush();
    Sleep(350);
}

static void snipRelease() {
    Snip& s = g_snip;
    RECT sel = s.sel;
    if (s.shape == SN_WINDOW) {
        const SnipWin* x = snipWindowAt(s.down);
        if (s.video) {
            wchar_t cls[32] = L"";
            if (x) GetClassNameW(x->hwnd, cls, 32);
            if (x && lstrcmpW(cls, L"Progman") && lstrcmpW(cls, L"WorkerW")) {
                wchar_t t[100];
                wsprintfW(t, L"hwnd=%I64u:capture_border=1:width=-2:height=-2", (unsigned long long)(UINT_PTR)x->hwnd);
                snipRecord(t, nullptr, x->hwnd);
            } else snipRecord(snipRegion(snipMonitor(s.down), s.down)); // plocha
            return;
        }
        if (!x || !snipCopyWindow(x->hwnd)) snipCopy(x ? x->r : snipMonitor(s.down));
        DestroyWindow(s.wnd);
        return;
    }
    if (sel.right - sel.left < 5 || sel.bottom - sel.top < 5) return; // samotne kliknuti nic neudela
    if (s.video) {
        RECT used;
        wstring region = snipRegion(sel, s.down, &used);
        snipRecord(region, &used);
        return;
    }
    if (s.shape == SN_TEXT) snipText(sel);
    else if (s.shape == SN_FREE && s.path.size() > 2) { snipCopy(sel, &s.path); snipFlash(); }
    else snipCopy(sel);
    DestroyWindow(s.wnd);
}

static void snipFree() {
    Snip& s = g_snip;
    for (HDC dc : { s.image, s.dimmed, s.back }) DeleteDC(dc);
    for (HBITMAP b : s.bmp) DeleteObject(b);
    if (s.font) DeleteObject(s.font);
    if (s.icons) DeleteObject(s.icons);
    if (s.small) DeleteObject(s.small);
    s.font = s.icons = s.small = nullptr;
    s.windows.clear(); s.path.clear(); std::vector<shape::Window>().swap(s.shapes);
}

static LRESULT CALLBACK snipProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    Snip& s = g_snip;
    POINT p = { (short)LOWORD(lp), (short)HIWORD(lp) };
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(w, &ps);
        BitBlt(s.back, 0, 0, s.w, s.h, s.dimmed, 0, 0, SRCCOPY);
        const RECT& r = s.sel;
        if (!IsRectEmpty(&r) && s.shape != SN_FREE) { // volny tvar se pri kresleni nezvyraznuje, jen cara
            BitBlt(s.back, r.left, r.top, r.right - r.left, r.bottom - r.top, s.image, r.left, r.top, SRCCOPY);
            FrameRect(s.back, &r, (HBRUSH)GetStockObject(WHITE_BRUSH));
        }
        if (s.path.size() > 1) {
            HGDIOBJ old = SelectObject(s.back, GetStockObject(WHITE_PEN));
            Polyline(s.back, s.path.data(), (int)s.path.size());
            SelectObject(s.back, old);
        }
        snipBar();
        BitBlt(dc, 0, 0, s.w, s.h, s.back, 0, 0, SRCCOPY);
        EndPaint(w, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN:
        if (snipOnBar(p)) {
            int i = snipHit(p);
            if (i >= 0) snipClick(i);
            return 0;
        }
        if (s.menu) { s.menu = false; snipLayout(); InvalidateRect(w, nullptr, FALSE); return 0; } // klik mimo jen zavre nabidku
        s.down = p; s.pressed = true; SetCapture(w);
        s.path.clear();
        if (s.shape == SN_FREE) s.path.push_back(p);
        return 0;
    case WM_MOUSEMOVE: {
        p.x = std::max(0L, std::min<LONG>(p.x, s.w - 1)); p.y = std::max(0L, std::min<LONG>(p.y, s.h - 1));
        int hover = -1;
        if (!s.pressed) hover = snipHit(p);
        RECT r = {};
        if (s.pressed && s.shape != SN_WINDOW) {
            if (s.shape == SN_FREE) {
                s.path.push_back(p);
                LONG l = p.x, t = p.y, rr = p.x, b = p.y;
                for (auto& q : s.path) { l = std::min(l, q.x); t = std::min(t, q.y); rr = std::max(rr, q.x); b = std::max(b, q.y); }
                r = { l, t, rr + 1, b + 1 };
            } else r = { std::min(p.x, s.down.x), std::min(p.y, s.down.y), std::max(p.x, s.down.x) + 1, std::max(p.y, s.down.y) + 1 };
        } else if (s.shape == SN_WINDOW && !snipOnBar(p) && !s.menu) {
            const SnipWin* x = snipWindowAt(p);
            r = x ? x->r : snipMonitor(p);
        }
        if (s.pressed || hover != s.hover || !EqualRect(&r, &s.sel)) { s.hover = hover; s.sel = r; InvalidateRect(w, nullptr, FALSE); }
        return 0;
    }
    case WM_LBUTTONUP:
        if (s.pressed) {
            s.pressed = false; ReleaseCapture();
            snipRelease();
            if (s.wnd) { s.path.clear(); SetRectEmpty(&s.sel); InvalidateRect(w, nullptr, FALSE); }
        }
        return 0;
    case WM_SETCURSOR: {
        POINT c; GetCursorPos(&c); ScreenToClient(w, &c);
        SetCursor(LoadCursor(nullptr, snipOnBar(c) || s.menu ? IDC_ARROW : IDC_CROSS));
        return TRUE;
    }
    case WM_RBUTTONUP: DestroyWindow(w); return 0;
    case WM_KEYDOWN:
        if (wp != VK_ESCAPE) return 0;
        if (!s.menu) DestroyWindow(w);
        else { s.menu = false; snipLayout(); InvalidateRect(w, nullptr, FALSE); }
        return 0;
    case WM_ACTIVATE: if (LOWORD(wp) == WA_INACTIVE) PostMessageW(w, WM_CLOSE, 0, 0); return 0;
    case WM_DESTROY:
        ReleaseCapture();
        snipFree();
        s.wnd = nullptr;
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

static void snipOpen(int area = SN_RECT) {
    Snip& s = g_snip;
    if (s.wnd) return;
    s.origin = { GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN) };
    s.w = GetSystemMetrics(SM_CXVIRTUALSCREEN); s.h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    s.pressed = false; s.video = false; s.shape = s.area = area; s.hover = -1; s.menu = false; s.accent = dialogAccent(true); // svetly odstin pro tmavou listu
    SetRectEmpty(&s.sel); SetRectEmpty(&s.bar);
    s.unit = dp(44);

    bool osd = IsWindowVisible(g_osd) && !captureOverlay(), rec = IsWindowVisible(g_recWnd);
    if (osd) ShowWindow(g_osd, SW_HIDE);
    if (rec) ShowWindow(g_recWnd, SW_HIDE);
    if (osd || rec) { DwmFlush(); DwmFlush(); }

    BITMAPINFO bi = {};
    bi.bmiHeader = { sizeof(BITMAPINFOHEADER), s.w, -s.h, 1, 32, BI_RGB };
    void* bits[3] = {};
    HDC screen = GetDC(nullptr);
    for (int i = 0; i < 3; ++i) {
        s.bmp[i] = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits[i], nullptr, 0);
        HDC dc = CreateCompatibleDC(screen);
        SelectObject(dc, s.bmp[i]);
        (i == 0 ? s.image : i == 1 ? s.dimmed : s.back) = dc;
    }
    bool ok = bits[0] && bits[1] && bits[2] && BitBlt(s.image, 0, 0, s.w, s.h, screen, s.origin.x, s.origin.y, SRCCOPY);
    ReleaseDC(nullptr, screen);
    if (ok) {
        GdiFlush();
        s.pixels = (DWORD*)bits[0]; s.backPixels = (DWORD*)bits[2];
        for (size_t i = 0, n = (size_t)s.w * s.h; i < n; ++i) ((DWORD*)bits[1])[i] = (s.pixels[i] >> 1) & 0x7F7F7F;
        EnumWindows(snipCollect, 0); // jeste pred zobrazenim vyberoveho okna
        snipShapes();
    }
    if (osd) ShowWindow(g_osd, SW_SHOWNOACTIVATE);
    if (rec) ShowWindow(g_recWnd, SW_SHOWNOACTIVATE);

    static bool registered;
    if (!registered) {
        WNDCLASSW wc = {}; wc.lpfnWndProc = snipProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"NvTraySnip";
        registered = RegisterClassW(&wc) != 0;
    }
    if (ok) {
        s.font = CreateFontW(-dp(14), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, FF_DONTCARE, L"Segoe UI Variable Text");
        s.icons = CreateFontW(-dp(16), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, FF_DONTCARE, L"Segoe Fluent Icons");
        s.small = CreateFontW(-dp(10), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, FF_DONTCARE, L"Segoe Fluent Icons");
        snipLayout();
        s.wnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"NvTraySnip", L"", WS_POPUP, s.origin.x, s.origin.y, s.w, s.h, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    }
    if (!s.wnd) {
        snipFree();
        balloon(T(L"Snip"), T(L"Could not capture the screen."));
        return;
    }
    ShowWindow(g_osd, SW_HIDE); // ukazatel by prekryval listu; po zavreni ho vrati osdTick
    ShowWindow(s.wnd, SW_SHOW);
    SetForegroundWindow(s.wnd);
}

// Zpozdeny snimek: odpocet, pak teprve obraz zamrzne. Dalsi stisk zkratky behem odpoctu listu otevre hned.
static ULONGLONG g_delayUntil; // 0 = zadny odpocet nebezi
static int g_delayShown;
static void snipDelayStop() {
    KillTimer(g_wnd, TIMER_DELAY);
    g_delayUntil = 0;
    if (!recording()) ShowWindow(g_recWnd, SW_HIDE); // behem nahravani patri okno indikatoru REC
    DwmFlush(); DwmFlush();
}
static void snipDelayTick() {
    ULONGLONG now = GetTickCount64();
    if (now >= g_delayUntil) { snipDelayStop(); snipOpen(g_snip.area); return; }
    int left = (int)((g_delayUntil - now + 999) / 1000);
    if (!recording() && left != g_delayShown) { g_delayShown = left; recCountdown(left); }
}
static void snipCountdown(int seconds) {
    g_delayUntil = GetTickCount64() + seconds * 1000ULL;
    g_delayShown = 0;
    SetTimer(g_wnd, TIMER_DELAY, 100, nullptr);
    snipDelayTick();
}
static void snipStart() {
    if (g_snip.wnd) return;
    if (g_delayUntil) { int area = g_snip.area; snipDelayStop(); snipOpen(area); }
    else snipOpen();
}
