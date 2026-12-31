// Vyrez: schranka, rozpoznani textu, nahrani oblasti a jeji obrys.
// ---- vysledky
// r = obdelnik v obraze; poly = volny tvar (body mimo nej budou bile)
static void snipCopy(const RECT& r, const std::vector<POINT>* poly = nullptr) {
    int w = r.right - r.left, h = r.bottom - r.top;
    if (w < 1 || h < 1) return;
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + (size_t)w * h * 4);
    if (!mem) return;
    BYTE* data = (BYTE*)GlobalLock(mem);
    BITMAPINFOHEADER head = { sizeof(head), w, h, 1, 32, BI_RGB };
    memcpy(data, &head, sizeof(head));
    DWORD* out = (DWORD*)(data + sizeof(head));
    // volny tvar: nejdriv vse bile, pak se po celych radcich prekopiruje jen vnitrek (oblast jako seznam obdelniku)
    std::vector<RECT> parts = { r };
    if (poly) {
        parts.clear();
        std::fill(out, out + (size_t)w * h, 0xFFFFFFFF);
        HRGN rgn = CreatePolygonRgn(poly->data(), (int)poly->size(), WINDING);
        DWORD size = rgn ? GetRegionData(rgn, 0, nullptr) : 0;
        std::vector<BYTE> buffer(size);
        RGNDATA* d = (RGNDATA*)buffer.data();
        if (size && GetRegionData(rgn, size, d)) parts.assign((RECT*)d->Buffer, (RECT*)d->Buffer + d->rdh.nCount);
        if (rgn) DeleteObject(rgn);
    }
    for (const RECT& part : parts) {
        RECT in;
        if (!IntersectRect(&in, &part, &r)) continue;
        for (int y = in.top; y < in.bottom; ++y) { // CF_DIB ma radky odspodu
            DWORD* to = out + (size_t)(r.bottom - 1 - y) * w + (in.left - r.left);
            const DWORD* from = g_snip.pixels + (size_t)y * g_snip.w + in.left;
            for (int x = 0; x < in.right - in.left; ++x) to[x] = from[x] | 0xFF000000;
        }
    }
    GlobalUnlock(mem);
    clipboardPut(CF_DIB, mem);
}

// snimek okna s pruhlednosti: PNG, a pro programy bez pruhlednosti obrazek s bilymi rohy
static bool snipCopyWindow(HWND hwnd) {
    Snip& s = g_snip;
    HWND root = hwnd;
    for (auto& w : s.shapes) if (w.hwnd == hwnd) root = w.root;
    std::vector<const shape::Window*> members;
    bool known = false;
    for (auto& w : s.shapes)
        if (w.root == root) {
            members.push_back(&w);
            if (w.hwnd == root) known = shape::usable(w);
        }
    if (!known) return false; // tvar hlavniho okna nemame nebo je divny: obycejny vyrez
    RECT r;
    std::vector<DWORD> px = shape::compose(members, s.pixels, s.w, s.h, dp(12), r);
    if (px.empty()) return false;
    clipboardAlpha(px.data(), r.right - r.left, r.bottom - r.top);
    return true;
}

static bool clipboardText(const wstring& text) {
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!mem) return false;
    memcpy(GlobalLock(mem), text.c_str(), bytes);
    GlobalUnlock(mem);
    return clipboardPut(CF_UNICODETEXT, mem);
}
static void ocrRun(std::vector<BYTE> pixels, int w, int h) {
    wstring text;
    int code = ocr::recognize(pixels, w, h, text);
    if (code == ocr::OK && !clipboardText(text)) code = ocr::FAILED_;
    PostMessageW(g_wnd, WM_OCR, code, 0);
}

static void snipText(const RECT& r) {
    int w = r.right - r.left, h = r.bottom - r.top;
    if (w < 1 || h < 1) return;
    int k = w * 2 <= 2600 && h * 2 <= 2600 ? 2 : 1; // male pismo se po zvetseni cte lip
    BITMAPINFO bi = {};
    bi.bmiHeader = { sizeof(BITMAPINFOHEADER), w * k, -h * k, 1, 32, BI_RGB };
    void* bits = nullptr;
    HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (bmp) {
        HGDIOBJ old = SelectObject(dc, bmp);
        SetStretchBltMode(dc, HALFTONE); SetBrushOrgEx(dc, 0, 0, nullptr);
        StretchBlt(dc, 0, 0, w * k, h * k, g_snip.image, r.left, r.top, w, h, SRCCOPY);
        GdiFlush();
        std::vector<BYTE> pixels((BYTE*)bits, (BYTE*)bits + (size_t)w * k * h * k * 4);
        for (size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 255; // GDI nechava pruhlednost nulovou
        std::thread(ocrRun, std::move(pixels), w * k, h * k).detach();
        SelectObject(dc, old); DeleteObject(bmp);
    }
    DeleteDC(dc);
}

// oblast monitoru jako ofiznuti pro gfxcapture (sude rozmery, aspon 160 x 128 kvuli enkoderu)
static wstring snipRegion(RECT r, POINT at, RECT* used = nullptr) {
    HMONITOR handle;
    RECT m = snipMonitor(at, &handle), in;
    IntersectRect(&in, &r, &m); r = in;
    auto fit = [](LONG& a, LONG& b, LONG lo, LONG hi, LONG least) {
        LONG len = std::min(hi - lo, std::max(least, (b - a) & ~1L));
        a = std::max(lo, std::min(a, hi - len)); b = a + len;
    };
    fit(r.left, r.right, m.left, m.right, 160);
    fit(r.top, r.bottom, m.top, m.bottom, 128);
    if (used) { *used = r; OffsetRect(used, g_snip.origin.x, g_snip.origin.y); }
    wchar_t t[200];
    wsprintfW(t, L"hmonitor=%I64u:crop_left=%d:crop_top=%d:crop_right=%d:crop_bottom=%d:width=-2:height=-2",
        (unsigned long long)(UINT_PTR)handle, (int)(r.left - m.left), (int)(r.top - m.top), (int)(m.right - r.right), (int)(m.bottom - r.bottom));
    return t;
}
// cerveny obrys nahravane oblasti: kolem ni (ne pres ni), klikani projde a ve videu ani na snimcich neni
static HWND g_frameTarget; // nahravane okno; u vyrezu obrazovky nullptr
static RECT g_frameRect;
static void framePlace(HWND w) {
    RECT r = g_frameRect;
    if (g_frameTarget) {
        if (!IsWindow(g_frameTarget) || IsIconic(g_frameTarget) ||
            DwmGetWindowAttribute(g_frameTarget, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r)) != S_OK) { ShowWindow(w, SW_HIDE); return; }
    }
    int t = std::max(2, dp(2));
    InflateRect(&r, t, t);
    int width = r.right - r.left, height = r.bottom - r.top;
    static SIZE last; static HWND lastWnd;
    if (lastWnd != w || last.cx != width || last.cy != height) {
        HRGN outer = CreateRectRgn(0, 0, width, height), inner = CreateRectRgn(t, t, width - t, height - t);
        CombineRgn(outer, outer, inner, RGN_DIFF);
        DeleteObject(inner);
        SetWindowRgn(w, outer, TRUE); // oblast uz patri oknu
        lastWnd = w; last = { width, height };
    }
    // vzdy pod odpoctem / indikatorem REC, jinak se o poradi pretahuji a linka poblikava
    SetWindowPos(w, IsWindowVisible(g_recWnd) ? g_recWnd : HWND_TOPMOST, r.left, r.top, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}
static LRESULT CALLBACK frameProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_TIMER) {
        if (!recording()) DestroyWindow(w);
        else framePlace(w);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}
static void frameShow() {
    static HWND frame;
    if (IsWindow(frame)) DestroyWindow(frame);
    static bool registered;
    if (!registered) {
        WNDCLASSW wc = {}; wc.lpfnWndProc = frameProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"NvTrayFrame";
        wc.hbrBackground = CreateSolidBrush(RGB(255, 60, 60));
        registered = RegisterClassW(&wc) != 0;
    }
    frame = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        L"NvTrayFrame", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!frame) return;
    SetLayeredWindowAttributes(frame, 0, 255, LWA_ALPHA);
    SetWindowDisplayAffinity(frame, CAPTURE_HIDDEN);
    framePlace(frame);
    SetTimer(frame, 1, g_frameTarget ? 30 : 250, nullptr); // okno muze jezdit, vyrez stoji
}

static void snipRecord(const wstring& region, const RECT* area = nullptr, HWND target = nullptr) {
    DestroyWindow(g_snip.wnd); // nejdriv pryc se zamrzlym obrazem
    if (recording()) return;
    g_region = region;
    g_nameTarget = target;
    startRecording();
    g_region.clear();
    g_nameTarget = nullptr;
    if (recording() && (area || target)) {
        g_frameTarget = target;
        g_frameRect = area ? *area : RECT{};
        frameShow();
    }
}

// cela obrazovka (tlacitko)
static void snipFull() {
    Snip& s = g_snip;
    POINT c = { (s.bar.left + s.bar.right) / 2, s.bar.top };
    RECT m = snipMonitor(c);
    if (s.video) { snipRecord(snipRegion(m, c)); return; }
    snipCopy(m); DestroyWindow(s.wnd);
}
