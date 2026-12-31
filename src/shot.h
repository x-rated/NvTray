// Screenshot (Alt+F1) do slozky Obrazky ve formatu AVIF. Kvalita se voli sama:
// hra 4:2:0 a mensi soubor (~q50), aplikace 4:4:4 a temer bezztratove, at zustane ostry text.
// Overlay (FPS, GPU, CPU) na snimcich a videich jen na prani; indikator nahravani nikdy.
static bool captureOverlay() { return ini(L"shot", L"overlay", L"0") == L"1"; }
static void applyCapture() {
    SetWindowDisplayAffinity(g_osd, captureOverlay() ? 0 : CAPTURE_HIDDEN);
    SetWindowDisplayAffinity(g_recWnd, CAPTURE_HIDDEN);
}

static void shotEncode(std::vector<BYTE> pixels, int w, int h, bool game, wstring out) {
    wstring quality = ini(L"shot", game ? L"game_crf" : L"app_crf", game ? L"32" : L"4"); // mensi cislo = lepsi obraz
    wstring cmd = L"\"" + ffPath() + L"\" -y -hide_banner -loglevel error -f rawvideo -pixel_format bgr0 -video_size "
        + std::to_wstring(w) + L"x" + std::to_wstring(h) + L" -i - -frames:v 1 -vf scale=out_color_matrix=bt709:out_range=pc,format="
        + (game ? L"yuv420p" : L"yuv444p") + L" -c:v libaom-av1 -still-picture 1 -crf " + quality + L" -b:v 0 -cpu-used 6 -row-mt 1"
        + L" -color_range pc -colorspace bt709 -color_primaries bt709 -color_trc iec61966-2-1 \"" + out + L"\"";
    SECURITY_ATTRIBUTES sa = { sizeof(sa), nullptr, TRUE };
    HANDLE rd = nullptr, wr = nullptr;
    bool ok = false;
    if (CreatePipe(&rd, &wr, &sa, 0)) {
        SetHandleInformation(wr, HANDLE_FLAG_INHERIT, 0);
        HANDLE log = ffLog();
        STARTUPINFOW si = { sizeof(si) };
        si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = rd; si.hStdError = log;
        PROCESS_INFORMATION pi = {};
        bool started = CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, nullptr, &si, &pi);
        CloseHandle(rd);
        if (log) CloseHandle(log);
        if (started) {
            size_t done = 0; DWORD n = 0;
            while (done < pixels.size() && WriteFile(wr, pixels.data() + done, (DWORD)std::min<size_t>(pixels.size() - done, 1 << 20), &n, nullptr)) done += n;
            CloseHandle(wr); wr = nullptr;
            DWORD code = 1;
            WaitForSingleObject(pi.hProcess, 60000); GetExitCodeProcess(pi.hProcess, &code);
            ok = code == 0;
            CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        }
        if (wr) CloseHandle(wr);
    }
    if (!ok) { DeleteFileW(out.c_str()); PostMessageW(g_wnd, WM_SHOTFAIL, 0, 0); }
    else postSaved(SAVED_SHOT, out, false);
}

static void screenshot() {
    if (ffPath().empty()) { balloon(T(L"ffmpeg.exe is missing"), T(L"Click to download it."), FF_CLICK); return; }
    HWND fg = GetForegroundWindow();
    DWORD pid = 0; GetWindowThreadProcessId(fg, &pid);
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(MonitorFromWindow(fg, MONITOR_DEFAULTTOPRIMARY), &mi);
    bool game = looksLikeGame(fg, pid, mi.rcMonitor);
    int w = mi.rcMonitor.right - mi.rcMonitor.left, h = mi.rcMonitor.bottom - mi.rcMonitor.top;

    // vlastni prekryvy na snimek nepatri
    bool osd = IsWindowVisible(g_osd) && !captureOverlay(), rec = IsWindowVisible(g_recWnd);
    if (osd) ShowWindow(g_osd, SW_HIDE);
    if (rec) ShowWindow(g_recWnd, SW_HIDE);
    if (osd || rec) { DwmFlush(); DwmFlush(); }

    std::vector<BYTE> pixels;
    BITMAPINFO bi = {};
    bi.bmiHeader = { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB };
    void* bits = nullptr;
    HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bmp) {
        HGDIOBJ old = SelectObject(dc, bmp);
        if (BitBlt(dc, 0, 0, w, h, screen, mi.rcMonitor.left, mi.rcMonitor.top, SRCCOPY)) {
            GdiFlush();
            pixels.assign((BYTE*)bits, (BYTE*)bits + (size_t)w * h * 4);
        }
        SelectObject(dc, old); DeleteObject(bmp);
    }
    DeleteDC(dc); ReleaseDC(nullptr, screen);
    if (osd) ShowWindow(g_osd, SW_SHOWNOACTIVATE);
    if (rec) ShowWindow(g_recWnd, SW_SHOWNOACTIVATE);
    if (pixels.empty()) { PostMessageW(g_wnd, WM_SHOTFAIL, 0, 0); return; }
    if (copyScreenshots()) clipboardImage(pixels.data(), w, h); // hned, at jde vlozit driv, nez dobehne AVIF

    SYSTEMTIME t; GetLocalTime(&t);
    wchar_t name[64];
    wsprintfW(name, L"%04d-%02d-%02d_%02d-%02d-%02d-%03d.avif", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    std::thread(shotEncode, std::move(pixels), w, h, game, userDir(L"pictures", FOLDERID_Pictures) + L"\\NvTray_" + gameTag(fg) + name).detach(); // kodovani bezi na pozadi
}
