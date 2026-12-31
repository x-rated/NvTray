// Ulozene soubory: schranka, oznameni, a behem hry misto nej male "Ulozeno".
static bool clipboardPut(UINT format, HGLOBAL mem) {
    bool ok = false;
    for (int i = 0; i < 10 && !ok; ++i) { // schranku muze mit chvili otevrenou jiny program
        if (OpenClipboard(g_wnd)) {
            EmptyClipboard();
            ok = SetClipboardData(format, mem) != nullptr;
            CloseClipboard();
        }
        if (!ok) Sleep(20);
    }
    if (!ok) GlobalFree(mem);
    return ok;
}
// PNG z pixelu BGRA shora dolu (pres WIC)
static HGLOBAL pngEncode(const DWORD* px, int w, int h) {
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IWICImagingFactory* wic = nullptr; IStream* stream = nullptr; IWICBitmapEncoder* encoder = nullptr; IWICBitmapFrameEncode* frame = nullptr;
    HGLOBAL mem = nullptr;
    bool ok = false;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (void**)&wic))
        && SUCCEEDED(CreateStreamOnHGlobal(nullptr, FALSE, &stream))) {
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        ok = SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))
            && SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache))
            && SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr))
            && SUCCEEDED(frame->SetSize(w, h)) && SUCCEEDED(frame->SetPixelFormat(&format))
            && IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA)
            && SUCCEEDED(frame->WritePixels(h, w * 4, w * 4 * h, (BYTE*)px))
            && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
        GetHGlobalFromStream(stream, &mem);
    }
    if (frame) frame->Release();
    if (encoder) encoder->Release();
    if (stream) stream->Release();
    if (wic) wic->Release();
    if (SUCCEEDED(com)) CoUninitialize();
    if (!ok && mem) { GlobalFree(mem); mem = nullptr; }
    return mem;
}
// do schranky PNG s pruhlednosti a zaroven bitmapa na bilem pozadi
static void clipboardAlpha(const DWORD* px, int w, int h) {
    HGLOBAL dib = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + (size_t)w * h * 4);
    if (!dib) return;
    BYTE* data = (BYTE*)GlobalLock(dib);
    BITMAPINFOHEADER head = { sizeof(head), w, h, 1, 32, BI_RGB };
    memcpy(data, &head, sizeof(head));
    DWORD* out = (DWORD*)(data + sizeof(head));
    for (int y = 0; y < h; ++y) // CF_DIB ma radky odspodu
        for (int x = 0; x < w; ++x) {
            DWORD p = px[(size_t)y * w + x], a = p >> 24, v = 0xFF000000;
            for (int i = 0; i < 24; i += 8) v |= ((((p >> i) & 255) * a + 255 * (255 - a)) / 255) << i;
            out[(size_t)(h - 1 - y) * w + x] = v;
        }
    GlobalUnlock(dib);
    HGLOBAL png = pngEncode(px, w, h);
    bool ok = false;
    for (int i = 0; i < 10 && !ok; ++i) {
        if (OpenClipboard(g_wnd)) {
            EmptyClipboard();
            if (png && SetClipboardData(RegisterClipboardFormatW(L"PNG"), png)) png = nullptr;
            ok = SetClipboardData(CF_DIB, dib) != nullptr;
            CloseClipboard();
        }
        if (!ok) Sleep(20);
    }
    if (png) GlobalFree(png);
    if (!ok) GlobalFree(dib);
}
// obrazek z pixelu shora dolu (BGRX)
static void clipboardImage(const BYTE* pixels, int w, int h) {
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + (size_t)w * h * 4);
    if (!mem) return;
    BYTE* data = (BYTE*)GlobalLock(mem);
    BITMAPINFOHEADER head = { sizeof(head), w, h, 1, 32, BI_RGB };
    memcpy(data, &head, sizeof(head));
    DWORD* to = (DWORD*)(data + sizeof(head));
    const DWORD* from = (const DWORD*)pixels;
    for (int y = 0; y < h; ++y) // CF_DIB ma radky odspodu
        for (int x = 0; x < w; ++x) to[(size_t)(h - 1 - y) * w + x] = from[(size_t)y * w + x] | 0xFF000000;
    GlobalUnlock(mem);
    clipboardPut(CF_DIB, mem);
}
// soubor jako po Ctrl+C v Pruzkumniku
static void clipboardFile(const wstring& path) {
    size_t size = sizeof(DROPFILES) + (path.size() + 2) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, size);
    if (!mem) return;
    DROPFILES* d = (DROPFILES*)GlobalLock(mem);
    d->pFiles = sizeof(DROPFILES); d->fWide = TRUE;
    memcpy((BYTE*)d + sizeof(DROPFILES), path.c_str(), path.size() * sizeof(wchar_t));
    GlobalUnlock(mem);
    clipboardPut(CF_HDROP, mem);
}
static bool copyScreenshots() { return ini(L"copy", L"screenshots", L"1") == L"1"; }
static bool copyVideos() { return ini(L"copy", L"videos", L"0") == L"1"; }

// bezi hra? (rozpoznani z game.h, navic exkluzivni cela obrazovka)
static bool inGame() {
    QUERY_USER_NOTIFICATION_STATE state;
    if (SHQueryUserNotificationState(&state) == S_OK && state == QUNS_RUNNING_D3D_FULL_SCREEN) return true;
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (!fg || !GetWindowThreadProcessId(fg, &pid) || pid == GetCurrentProcessId()) return false;
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(MonitorFromWindow(fg, MONITOR_DEFAULTTOPRIMARY), &mi);
    return looksLikeGame(fg, pid, mi.rcMonitor);
}

// male oznameni dole uprostred na 2 s; neni videt ve videu ani na snimcich a neda se na nej kliknout
static LRESULT CALLBACK toastProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_TIMER) { KillTimer(w, 1); ShowWindow(w, SW_HIDE); return 0; }
    return DefWindowProcW(w, msg, wp, lp);
}
static void toast(const wstring& text) {
    static HWND w;
    static HFONT font;
    static int fontPx;
    if (!w) {
        WNDCLASSW wc = {}; wc.lpfnWndProc = toastProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"NvTrayToast";
        RegisterClassW(&wc);
        w = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            L"NvTrayToast", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, wc.hInstance, nullptr);
        if (!w) return;
        SetWindowDisplayAffinity(w, CAPTURE_HIDDEN);
    }
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY), &mi);
    int screen = mi.rcMonitor.bottom - mi.rcMonitor.top, px = std::max(16, screen / 70);
    if (!font || px != fontPx) {
        if (font) DeleteObject(font);
        fontPx = px;
        font = CreateFontW(-px, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, FF_DONTCARE, L"Segoe UI");
    }
    wstring line = L"\u2713  " + text;
    int width = overlayWidth(w, font, line) + px * 2, height = px * 5 / 2;
    SetWindowPos(w, HWND_TOPMOST, (mi.rcMonitor.left + mi.rcMonitor.right - width) / 2,
        mi.rcMonitor.bottom - height - screen / 10, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    overlayRender(w, font, { { line, RGB(255, 255, 255) } });
    SetTimer(w, 1, 2000, nullptr);
}

// kind = SAVED_*; prazdna cesta = ulozeni se nepovedlo
static void fileSaved(int kind, const wstring& path, bool noSound) {
    if (path.empty()) { balloon(T(L"Instant replay"), T(L"Could not write the file.")); return; }
    if (kind != SAVED_SHOT && copyVideos()) clipboardFile(path);
    wstring title = kind == SAVED_SHOT ? T(L"Screenshot saved")
        : kind == SAVED_REPLAY ? T(L"Replay saved") : T(L"Recording saved");
    if (noSound) title += T(L" without sound");
    if (inGame()) { toast(title); return; }
    balloon(title, noSound ? wstring(T(L"The audio device delivered no sound. Click to open."))
        : T(L"Click to open: ") + wstring(PathFindFileNameW(path.c_str())), path);
}
