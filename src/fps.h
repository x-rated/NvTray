// FPS overlay: snimky se pocitaji z ETW udalosti Present (DXGI / D3D9), nic se neinjektuje.
// Spusteni ETW relace vyzaduje spravce (nebo skupinu "Performance Log Users").

static const GUID ETW_DXGI = { 0xCA11C036, 0x0102, 0x4A2D, { 0xA6, 0xAD, 0xF0, 0x3C, 0xFE, 0xD5, 0xD3, 0xC9 } };
static const GUID ETW_D3D9 = { 0x783ACA0A, 0x790E, 0x4D7F, { 0x84, 0x51, 0xAA, 0x85, 0x05, 0x11, 0xC6, 0xB9 } };
static wchar_t ETW_NAME[] = L"NvTrayFps";

static std::atomic<DWORD> g_fpsPid{0};
static std::mutex g_fpsLock;
static std::deque<ULONGLONG> g_frames; // casy snimku ve 100 ns, poslednich 30 s
static TRACEHANDLE g_session, g_consumer = INVALID_PROCESSTRACE_HANDLE;
static std::thread g_etw;
static bool statOn(const wchar_t* key) { return ini(L"overlay", key, L"1") == L"1"; }
static HFONT g_font;
static int g_fontPx;
static wstring g_osdText;

static void WINAPI onEvent(PEVENT_RECORD e) {
    const EVENT_HEADER& h = e->EventHeader;
    if (h.ProcessId != g_fpsPid) return;
    USHORT id = h.EventDescriptor.Id;
    bool present = (IsEqualGUID(h.ProviderId, ETW_DXGI) && (id == 42 || id == 55)) // Present, PresentMultiplaneOverlay
                || (IsEqualGUID(h.ProviderId, ETW_D3D9) && id == 1);
    if (!present) return;
    ULONGLONG t = h.TimeStamp.QuadPart;
    std::lock_guard<std::mutex> l(g_fpsLock);
    g_frames.push_back(t);
    while (!g_frames.empty() && t - g_frames.front() > 300000000ULL) g_frames.pop_front();
}

struct TraceProps { EVENT_TRACE_PROPERTIES p; wchar_t name[64]; };
static TraceProps traceProps() {
    TraceProps t = {};
    t.p.Wnode.BufferSize = sizeof(t); t.p.Wnode.Flags = WNODE_FLAG_TRACED_GUID; t.p.Wnode.ClientContext = 1;
    t.p.LogFileMode = EVENT_TRACE_REAL_TIME_MODE; t.p.FlushTimer = 1;
    t.p.LoggerNameOffset = sizeof(EVENT_TRACE_PROPERTIES);
    return t;
}

static void etwStop() {
    if (!g_session) return;
    TraceProps t = traceProps();
    ControlTraceW(g_session, nullptr, &t.p, EVENT_TRACE_CONTROL_STOP);
    g_session = 0;
    if (g_consumer != INVALID_PROCESSTRACE_HANDLE) CloseTrace(g_consumer);
    if (g_etw.joinable()) g_etw.join();
    g_consumer = INVALID_PROCESSTRACE_HANDLE;
}

static ULONG etwStart() {
    if (g_session) return ERROR_SUCCESS;
    TraceProps t = traceProps();
    ControlTraceW(0, ETW_NAME, &t.p, EVENT_TRACE_CONTROL_STOP); // zbytek po padu
    t = traceProps();
    ULONG r = StartTraceW(&g_session, ETW_NAME, &t.p);
    if (r != ERROR_SUCCESS) { g_session = 0; return r; }
    for (const GUID* g : { &ETW_DXGI, &ETW_D3D9 })
        EnableTraceEx2(g_session, g, EVENT_CONTROL_CODE_ENABLE_PROVIDER, TRACE_LEVEL_VERBOSE, 0, 0, 0, nullptr);
    EVENT_TRACE_LOGFILEW lf = {};
    lf.LoggerName = ETW_NAME;
    lf.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD;
    lf.EventRecordCallback = onEvent;
    g_consumer = OpenTraceW(&lf);
    if (g_consumer == INVALID_PROCESSTRACE_HANDLE) { r = GetLastError(); etwStop(); return r; }
    g_etw = std::thread([] { ProcessTrace(&g_consumer, 1, nullptr, nullptr); });
    return ERROR_SUCCESS;
}

static void osdCreate(HINSTANCE inst) {
    WNDCLASSW wc = {}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = inst; wc.lpszClassName = L"NvTrayOsd";
    RegisterClassW(&wc);
    g_osd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        L"NvTrayOsd", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
}

// velikost pisma: overlayPx (z ini, jinak podle rozliseni monitoru)
// pos: 0-2 nahore (vlevo, uprostred, vpravo), 3-5 dole
static void osdShow(HWND game, int pos, bool withFps) {
    double fps = 0, low = 0;
    {
        std::lock_guard<std::mutex> l(g_fpsLock);
        if (g_frames.size() > 2) {
            ULONGLONG last = g_frames.back();
            int n = 0; ULONGLONG first = last;
            for (auto it = g_frames.rbegin(); it != g_frames.rend() && last - *it <= 10000000ULL; ++it) { first = *it; ++n; }
            if (last > first) fps = (n - 1) * 1e7 / (double)(last - first);
            // Casy mezi volanimi Present kmitaji (napr. 29 + 12 ms), i kdyz je obraz plynuly.
            // Proto se FPS pocita v klouzavych oknech 250 ms a low je 99. percentil z nich:
            // kmitani se vyrusi, skutecny pokles trvajici aspon ctvrt sekundy se projevi.
            std::vector<double> rate; rate.reserve(g_frames.size());
            size_t start = 0;
            for (size_t i = 1; i < g_frames.size(); ++i) {
                while (start + 1 < i && g_frames[i] - g_frames[start + 1] >= 2500000ULL) ++start;
                ULONGLONG span = g_frames[i] - g_frames[start];
                if (span >= 2500000ULL) rate.push_back((i - start) * 1e7 / (double)span);
            }
            if (!rate.empty()) {
                size_t k = rate.size() / 100;
                std::nth_element(rate.begin(), rate.begin() + k, rate.end());
                low = rate[k];
            }
        }
    }
    wchar_t t[64];
    if (fps > 0) wsprintfW(t, L"%d FPS  \u00B7  %d low", (int)(fps + 0.5), (int)(low + 0.5));
    else lstrcpyW(t, L"-- FPS  \u00B7  -- low");

    bool showFps = withFps && statOn(L"stats_fps"), showGpu = statOn(L"stats_gpu"), showCpu = statOn(L"stats_cpu");
    if (!showFps && !showGpu && !showCpu) { ShowWindow(g_osd, SW_HIDE); return; }

    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(MonitorFromWindow(game, MONITOR_DEFAULTTONEAREST), &mi);
    int px = overlayPx(mi.rcMonitor);
    if (px != g_fontPx) {
        if (g_font) DeleteObject(g_font);
        g_font = CreateFontW(-px, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, FF_DONTCARE, L"Segoe UI");
        g_fontPx = px;
    }
    const RECT& m = mi.rcMonitor;
    const COLORREF white = RGB(255, 255, 255);
    // jen FPS = jeden kratky radek, s GPU nebo CPU tabulka
    bool table = showGpu || showCpu;
    std::vector<OverlayText> rows;
    g_osdText = t;
    if (table) {
        auto cell = [&](double v, size_t digits, const wchar_t* unit) { return L"\t    " + padded(fps > 0 ? (int)(v + 0.5) : -1, digits) + L"\t" + unit; };
        g_osdText = L"\1\tFPS" + cell(fps, 3, L" avg") + cell(low, 4, L" low");
        wstring gpu, cpu;
        statLines(gpu, cpu);
        if (showFps) rows.push_back({ g_osdText, white });
        if (showGpu) rows.push_back({ gpu, white });
        if (showCpu) rows.push_back({ cpu, white });
    }
    int w = 0;
    if (table) for (int c : columnWidths(g_osd, g_font, rows)) w += c;
    else {
        wstring widest = g_osdText;
        for (auto& ch : widest) if (ch >= L'0' && ch <= L'9') ch = L'0';
        w = overlayWidth(g_osd, g_font, widest);
    }
    w += px * 3 / 2;
    int line = px * 3 / 2, h = !table ? px * 2 : line * (10 * (int)rows.size() + 6) / 10, gap = px / 2;
    bool rec = recording() && GetTickCount64() - g_recStart >= REC_LEAD;
    if (rec) w = std::max(w, recWidth(px));
    int x = pos % 3 == 0 ? m.left + gap : pos % 3 == 1 ? (m.left + m.right - w) / 2 : m.right - w - gap;
    int y = pos < 3 ? m.top + gap : m.bottom - h - gap - (rec ? recHeight(px) + recGap(px) : 0); // dole uvolnit misto pro REC
    SetWindowPos(g_osd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    if (table) overlayRender(g_osd, g_font, rows, true);
    else overlayRender(g_osd, g_font, { { g_osdText, white } });
    if (rec) recShow(g_osd, pos);
}
