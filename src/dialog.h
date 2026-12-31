// Okna se zpravou a potvrzenim ve vzhledu WinUI 3 ContentDialog: bez titulkove listy, nadpis uvnitr,
// dole oddeleny pruh s tlacitky pres celou sirku, hlavni tlacitko v barve zvyrazneni. Vse kreslime sami.
struct DialogRow { wstring key, what; };
struct Dialog {
    const wchar_t *text, *title;
    HFONT font, titleFont;
    bool dark, yesNo, keyboard;
    int result, focus, hover, pressed, width, textHeight, footer;
    const std::vector<DialogRow>* rows; // dvousloupcovy seznam pod textem
    HICON icon;                        // vedle nadpisu
    const std::atomic<int>* progress = nullptr; // okno s prubehem (0-100), jedine tlacitko Zrusit
    std::atomic<bool>* cancel = nullptr;
};
static bool systemDark() {
    DWORD light = 1, n = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &n);
    return !light;
}
static COLORREF dialogAccent(bool dark) { // tmavy rezim pouziva svetlejsi odstin, svetly tmavsi
    BYTE p[32]; DWORD n = sizeof(p); int i = dark ? 4 : 16;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent", L"AccentPalette", RRF_RT_REG_BINARY, nullptr, p, &n) == ERROR_SUCCESS && n >= 20)
        return RGB(p[i], p[i + 1], p[i + 2]);
    return dark ? RGB(76, 194, 255) : RGB(0, 95, 184);
}
// vyhlazeny zaobleny obdelnik do 32bit bitmapy
static void dialogRound(DWORD* px, int width, int height, RECT r, float radius, COLORREF c) {
    float cx = (r.left + r.right) / 2.0f, cy = (r.top + r.bottom) / 2.0f;
    for (int y = std::max(0L, r.top); y < std::min((long)height, r.bottom); ++y)
        for (int x = std::max(0L, r.left); x < std::min((long)width, r.right); ++x) {
            float dx = fabsf(x + 0.5f - cx) - ((r.right - r.left) / 2.0f - radius), dy = fabsf(y + 0.5f - cy) - ((r.bottom - r.top) / 2.0f - radius);
            float a = std::min(1.0f, std::max(0.0f, 0.5f - (hypotf(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) - radius)));
            if (a <= 0) continue;
            DWORD& p = px[(size_t)y * width + x];
            int rr = (int)(GetRValue(c) * a + ((p >> 16) & 255) * (1 - a)), g = (int)(GetGValue(c) * a + ((p >> 8) & 255) * (1 - a)), b = (int)(GetBValue(c) * a + (p & 255) * (1 - a));
            p = 0xFF000000 | (rr << 16) | (g << 8) | b;
        }
}
static int dialogButtons(const Dialog& d) { return d.yesNo ? 2 : 1; }
static RECT dialogButton(const Dialog& d, int i) { // tlacitka si sirku pruhu deli rovnym dilem
    int pad = dp(24), gap = dp(8), n = dialogButtons(d), w = (d.width - 2 * pad - (n - 1) * gap) / n;
    if (n == 1) return { d.width - pad - (d.width - 2 * pad - gap) / 2, d.footer + pad, d.width - pad, d.footer + pad + dp(32) };
    int x = pad + i * (w + gap);
    return { x, d.footer + pad, x + w, d.footer + pad + dp(32) };
}
static void dialogPaint(HWND w, Dialog& d) {
    PAINTSTRUCT ps; HDC screen = BeginPaint(w, &ps);
    RECT all; GetClientRect(w, &all);
    int width = all.right, height = all.bottom;
    BITMAPINFO bi = {};
    bi.bmiHeader = { sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB };
    void* bits = nullptr;
    HDC dc = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bmp) {
        HGDIOBJ old = SelectObject(dc, bmp);
        DWORD* px = (DWORD*)bits;
        bool dark = d.dark;
        COLORREF accent = dialogAccent(dark), text = dark ? RGB(255, 255, 255) : RGB(26, 26, 26);
        dialogRound(px, width, height, all, 0, dark ? RGB(43, 43, 43) : RGB(255, 255, 255));
        dialogRound(px, width, height, { 0, d.footer, width, height }, 0, dark ? RGB(32, 32, 32) : RGB(243, 243, 243));
        dialogRound(px, width, height, { 0, d.footer, width, d.footer + std::max(1, dp(1)) }, 0, dark ? RGB(29, 29, 29) : RGB(229, 229, 229));
        float corner = (float)dp(4);
        for (int i = 0; i < dialogButtons(d); ++i) {
            RECT r = dialogButton(d, i);
            bool primary = i == 0, hover = d.hover == i, down = hover && d.pressed == i;
            if (d.keyboard && d.focus == i) { // ramecek vyberu z klavesnice
                RECT f = r; InflateRect(&f, dp(3), dp(3));
                dialogRound(px, width, height, f, corner + dp(3), text);
                InflateRect(&f, -dp(2), -dp(2));
                dialogRound(px, width, height, f, corner + dp(1), dark ? RGB(32, 32, 32) : RGB(243, 243, 243));
            }
            // barvy a "zvyseny" okraj tlacitek podle WinUI: ve svetlem rezimu tmavsi spodni hrana, v tmavem svetlejsi horni
            COLORREF fill, edge, strong;
            if (primary) {
                int k = down ? 80 : hover ? 90 : 100; // pri najeti a stisku o neco tlumenejsi
                auto mix = [&](int c) { return dark ? c * k / 100 : c + (255 - c) * (100 - k) / 100; };
                fill = edge = RGB(mix(GetRValue(accent)), mix(GetGValue(accent)), mix(GetBValue(accent)));
                strong = down ? edge : RGB(GetRValue(fill) * 86 / 100, GetGValue(fill) * 86 / 100, GetBValue(fill) * 86 / 100);
            } else {
                fill = dark ? (down ? RGB(39, 39, 39) : hover ? RGB(50, 50, 50) : RGB(45, 45, 45)) : (down ? RGB(245, 245, 245) : hover ? RGB(246, 246, 246) : RGB(251, 251, 251));
                edge = dark ? RGB(48, 48, 48) : RGB(229, 229, 229);
                strong = down ? edge : dark ? RGB(53, 53, 53) : RGB(204, 204, 204);
            }
            dialogRound(px, width, height, r, corner, strong);
            RECT sides = r;
            if (dark && !primary) sides.top += 1; else sides.bottom -= 1;
            dialogRound(px, width, height, sides, corner, edge);
            InflateRect(&r, -1, -1);
            dialogRound(px, width, height, r, corner - 1, fill);
        }
        SetBkMode(dc, TRANSPARENT); SetTextColor(dc, text);
        SelectObject(dc, d.titleFont);
        if (d.icon) DrawIconEx(dc, dp(24), dp(22), d.icon, dp(32), dp(32), 0, nullptr, DI_NORMAL);
        RECT r = { dp(d.icon ? 68 : 24), dp(24), width - dp(24), dp(52) };
        DrawTextW(dc, d.title, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        SelectObject(dc, d.font);
        r = { dp(24), dp(64), width - dp(24), dp(64) + d.textHeight };
        DrawTextW(dc, d.text, -1, &r, DT_WORDBREAK | DT_NOPREFIX);
        if (d.rows) {
            int y = r.bottom + dp(8);
            for (auto& row : *d.rows) {
                RECT key = { dp(24), y, dp(152), y + dp(26) }, what = { dp(152), y, width - dp(24), y + dp(26) };
                DrawTextW(dc, row.key.c_str(), -1, &key, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
                DrawTextW(dc, row.what.c_str(), -1, &what, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
                y += dp(26);
            }
        }
        if (d.progress) { // prouzek prubehu pod textem
            int y = dp(64) + d.textHeight + dp(16), h = std::max(2, dp(4)), full = width - dp(48), done = full * std::min(100, std::max(0, d.progress->load())) / 100;
            dialogRound(px, width, height, { dp(24), y, dp(24) + full, y + h }, h / 2.0f, dark ? RGB(75, 75, 75) : RGB(214, 214, 214));
            if (done >= h) dialogRound(px, width, height, { dp(24), y, dp(24) + done, y + h }, h / 2.0f, accent);
        }
        const wchar_t* labels[2] = { d.progress ? T(L"Cancel") : d.yesNo ? T(L"Yes") : L"OK", T(L"No") };
        for (int i = 0; i < dialogButtons(d); ++i) {
            RECT b = dialogButton(d, i);
            SetTextColor(dc, i == 0 && dark ? RGB(0, 0, 0) : i == 0 ? RGB(255, 255, 255) : text);
            DrawTextW(dc, labels[i], -1, &b, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        }
        GdiFlush();
        BitBlt(screen, 0, 0, width, height, dc, 0, 0, SRCCOPY);
        SelectObject(dc, old); DeleteObject(bmp);
    }
    DeleteDC(dc);
    EndPaint(w, &ps);
}
static void dialogClose(HWND w, Dialog& d, int button) {
    if (d.cancel) *d.cancel = true;
    d.result = !d.yesNo ? IDOK : button == 0 ? IDYES : IDNO;
    DestroyWindow(w);
}

static void dialogTheme(HWND w, bool dark) { // barva okraje okna podle rezimu
    BOOL value = dark;
    DwmSetWindowAttribute(w, 20, &value, sizeof(value));
}

static LRESULT CALLBACK dialogProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    Dialog* d = (Dialog*)GetWindowLongPtrW(w, GWLP_USERDATA);
    if (d) {
        POINT p = { (short)LOWORD(lp), (short)HIWORD(lp) };
        auto at = [&]() { for (int i = 0; i < dialogButtons(*d); ++i) { RECT r = dialogButton(*d, i); if (PtInRect(&r, p)) return i; } return -1; };
        auto redraw = [&]() { InvalidateRect(w, nullptr, FALSE); };
        switch (msg) {
        case WM_PAINT: dialogPaint(w, *d); return 0;
        case WM_SETTINGCHANGE: case WM_DWMCOLORIZATIONCOLORCHANGED: // prepnuti rezimu nebo barvy za behu
            d->dark = systemDark(); dialogTheme(w, d->dark); redraw();
            break;
        case WM_NCHITTEST: { // za plochu mimo tlacitka jde okno pretahnout
            POINT c = p; ScreenToClient(w, &c);
            return c.y < d->footer ? HTCAPTION : HTCLIENT;
        }
        case WM_MOUSEMOVE: {
            TRACKMOUSEEVENT t = { sizeof(t), TME_LEAVE, w, 0 }; TrackMouseEvent(&t);
            if (at() != d->hover) { d->hover = at(); redraw(); }
            return 0;
        }
        case WM_MOUSELEAVE: d->hover = -1; redraw(); return 0;
        case WM_LBUTTONDOWN: d->pressed = at(); if (d->pressed >= 0) SetCapture(w); redraw(); return 0;
        case WM_LBUTTONUP: {
            int i = d->pressed; d->pressed = -1; ReleaseCapture(); redraw();
            if (i >= 0 && i == at()) dialogClose(w, *d, i);
            return 0;
        }
        case WM_KEYDOWN:
            if (wp == VK_TAB || wp == VK_LEFT || wp == VK_RIGHT) { d->keyboard = true; d->focus = (d->focus + 1) % dialogButtons(*d); redraw(); }
            // u prubehu jen po vyberu tabulatorem, at drzeny Enter z potvrzeni stahovani nezrusi
            else if (wp == VK_RETURN || wp == VK_SPACE) { if (!d->progress || d->keyboard) dialogClose(w, *d, d->focus); }
            else if (wp == VK_ESCAPE) dialogClose(w, *d, 1);
            // ano = Y nebo prvni pismeno prekladu (Ano/Áno = A, Ja = J, Tak = T)
            else if (d->yesNo && (wp == 'Y' || wp == (WPARAM)towupper(T(L"Yes")[0]) || (wp == 'A' && T(L"Yes")[0] == L'\u00C1'))) dialogClose(w, *d, 0);
            else if (d->yesNo && wp == 'N') dialogClose(w, *d, 1);
            return 0;
        case WM_CLOSE: dialogClose(w, *d, 1); return 0;
        }
    }
    return DefWindowProcW(w, msg, wp, lp);
}

static HWND dialogWindow(Dialog& d, int height, HINSTANCE inst) {
    HWND w = CreateWindowExW(0, L"NvTrayDialog", L"NvTray", WS_POPUP, (GetSystemMetrics(SM_CXSCREEN) - d.width) / 2, (GetSystemMetrics(SM_CYSCREEN) - height) / 2, d.width, height, nullptr, nullptr, inst, nullptr);
    if (!w) return nullptr;
    SetWindowLongPtrW(w, GWLP_USERDATA, (LONG_PTR)&d);
    DWORD round = 2; // zaoblene rohy a stin jako u oken Windows 11
    DwmSetWindowAttribute(w, 33, &round, sizeof(round));
    dialogTheme(w, d.dark);
    ShowWindow(w, SW_SHOW);
    SetForegroundWindow(w);
    return w;
}
static void dialogRegister(HINSTANCE inst) {
    static bool registered;
    if (registered) return;
    WNDCLASSW wc = {}; wc.lpfnWndProc = dialogProc; wc.hInstance = inst; wc.lpszClassName = L"NvTrayDialog";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    registered = RegisterClassW(&wc) != 0;
}
static HFONT dialogFont(int size, int weight, const wchar_t* face) {
    return CreateFontW(-dp(size), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, FF_DONTCARE, face);
}
// okno s prubehem: neblokuje, kresli se samo dokola; zavreni = zrusit
static HWND g_progressWnd;
static void progressClose() {
    if (g_progressWnd && IsWindow(g_progressWnd)) DestroyWindow(g_progressWnd);
    g_progressWnd = nullptr;
}
static void progressShow(const wchar_t* title, const std::atomic<int>* percent, std::atomic<bool>* cancel, const wchar_t* (*text)()) {
    static Dialog d;
    static const wchar_t* (*current)();
    progressClose();
    HINSTANCE inst = GetModuleHandleW(nullptr);
    dialogRegister(inst);
    if (!d.font) { d.font = dialogFont(14, FW_NORMAL, L"Segoe UI Variable Text"); d.titleFont = dialogFont(20, FW_SEMIBOLD, L"Segoe UI Variable Display"); }
    current = text;
    d.title = title; d.text = current(); d.dark = systemDark(); d.yesNo = d.keyboard = false;
    d.focus = 0; d.hover = d.pressed = -1; d.width = dp(456); d.textHeight = dp(40); d.footer = dp(64 + 40 + 16 + 4 + 24);
    d.progress = percent; d.cancel = cancel; d.rows = nullptr; d.icon = nullptr;
    g_progressWnd = dialogWindow(d, d.footer + dp(24 + 32 + 24), inst);
    if (g_progressWnd) SetTimer(g_progressWnd, 1, 200, [](HWND w, UINT, UINT_PTR, DWORD) { d.text = current(); InvalidateRect(w, nullptr, FALSE); });
}

// vraci IDYES / IDNO; bez yesNo jen tlacitko OK (IDOK)
static int dialogShow(const wchar_t* title, const wchar_t* text, bool yesNo, const std::vector<DialogRow>* rows = nullptr, HICON icon = nullptr) {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    dialogRegister(inst);
    Dialog d = { text, title, nullptr, nullptr, systemDark(), yesNo, false, IDNO, 0, -1, -1, dp(456), 0, 0, rows, icon };
    d.font = dialogFont(14, FW_NORMAL, L"Segoe UI Variable Text");
    d.titleFont = dialogFont(20, FW_SEMIBOLD, L"Segoe UI Variable Display");
    HDC dc = GetDC(nullptr);
    HGDIOBJ old = SelectObject(dc, d.font);
    RECT m = { 0, 0, d.width - dp(48), 0 };
    DrawTextW(dc, text, -1, &m, DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
    SelectObject(dc, old); ReleaseDC(nullptr, dc);
    d.textHeight = m.bottom;
    d.footer = dp(64 + 24) + d.textHeight + (rows ? dp(8 + 26 * (int)rows->size()) : 0);
    int height = d.footer + dp(24 + 32 + 24);
    HWND w = dialogWindow(d, height, inst);
    if (w) {
        MSG msg;
        BOOL got = 1;
        while (IsWindow(w) && (got = GetMessageW(&msg, nullptr, 0, 0)) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        if (got == 0) PostQuitMessage((int)msg.wParam);
    }
    DeleteObject(d.font); DeleteObject(d.titleFont);
    return d.result;
}
