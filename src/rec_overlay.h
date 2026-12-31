// Cerveny indikator nahravani nad hrou. Diky WDA_EXCLUDEFROMCAPTURE neni videt ve videu.
static HWND g_recWnd;
static HFONT g_recFont, g_countFont;
static ULONGLONG g_recStart;
constexpr ULONGLONG REC_LEAD = 3000; // odpocet 3-2-1; co se za tu dobu nahralo, se z videa odrizne

static wstring videosDir() { return userDir(L"videos", FOLDERID_Videos); }

static void recCreate(HINSTANCE inst) {
    WNDCLASSW wc = {}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = inst; wc.lpszClassName = L"NvTrayRec";
    RegisterClassW(&wc);
    g_recWnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        L"NvTrayRec", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
    SetWindowDisplayAffinity(g_recWnd, CAPTURE_HIDDEN);
}

// velke cislo uprostred obrazovky (ve videu videt neni)
static void recCountdown(int number) {
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY), &mi);
    int px = (mi.rcMonitor.bottom - mi.rcMonitor.top) / 12, side = px * 2;
    if (g_countFont) DeleteObject(g_countFont);
    g_countFont = CreateFontW(-px, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, FF_DONTCARE, L"Segoe UI Variable Display");
    SetWindowPos(g_recWnd, HWND_TOPMOST, (mi.rcMonitor.left + mi.rcMonitor.right - side) / 2,
        (mi.rcMonitor.top + mi.rcMonitor.bottom - side) / 2, side, side, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    wchar_t text[8]; wsprintfW(text, L"%d", number);
    overlayRender(g_recWnd, g_countFont, { { text, RGB(255, 255, 255) } });
}

// Karticka nahravani ma stejny styl jako statistiky. Kdyz jsou videt, sedi pod nimi ve stejne sirce,
// jinak stoji samostatne na jejich miste. Zustava vlastnim oknem, aby nikdy nebyla ve videu.
static int overlayPx(const RECT& monitor) {
    int px = _wtoi(ini(L"overlay", L"size", L"0").c_str());
    if (px <= 0) px = (monitor.bottom - monitor.top) / 80;
    return px < 16 ? 16 : px;
}
static int recHeight(int px) { return px * 2; }
static int recGap(int px) { return px / 4; }
static wstring recHint() { return g_keyOk[HOTKEY_REC - 1] ? L"  \u00B7  " + keyLabel(HOTKEY_REC) + T(L" stops") : wstring(); }
static HFONT recFont(int px) {
    static int size;
    if (px != size) {
        if (g_recFont) DeleteObject(g_recFont);
        g_recFont = CreateFontW(-px, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, FF_DONTCARE, L"Segoe UI");
        size = px;
    }
    return g_recFont;
}
// sirka podle skutecneho textu (s rezervou na delsi nahravky), aby se cas neorizl
static int recWidth(int px) { return overlayWidth(g_recWnd, recFont(px), L"\u25CF  REC 000:00" + recHint()) + px * 3 / 2; }

static void recShow(HWND stats, int pos) {
    bool below = IsWindowVisible(stats);
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(MonitorFromWindow(below ? stats : GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY), &mi);
    const RECT& m = mi.rcMonitor;
    int px = overlayPx(m), h = recHeight(px), gap = px / 2, w = recWidth(px), x, y;
    if (below) {
        RECT r; GetWindowRect(stats, &r);
        x = r.left; w = r.right - r.left; y = r.bottom + recGap(px);
    } else {
        x = pos % 3 == 0 ? m.left + gap : pos % 3 == 1 ? (m.left + m.right - w) / 2 : m.right - w - gap;
        y = pos < 3 ? m.top + gap : m.bottom - h - gap;
    }
    SetWindowPos(g_recWnd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    ULONGLONG s = (GetTickCount64() - g_recStart - REC_LEAD) / 1000;
    wchar_t time[32]; wsprintfW(time, L"  REC %02u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
    overlayRender(g_recWnd, recFont(px), { { L"\u25CF", RGB(255, 60, 60) }, { time + recHint(), RGB(255, 255, 255) } });
}
