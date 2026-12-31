// Polozka "Automaticky OC": zaskrtnuta = vysledek skenu je nasazeny ([gpu] autooc=1).
static OcShare* g_oc;
static DWORD g_ocGen;
static ULONGLONG g_ocAsked;
static bool g_ocRunning;
static DWORD g_ocCmd;
static std::atomic<int> g_ocPercent;
static std::atomic<bool> g_ocCancel;

static bool ocBusy() { return g_ocRunning; }
static bool ocOn() { return ini(L"gpu", L"autooc", L"0") == L"1"; }
static const wchar_t* ocProgressText() {
    static wstring s;
    ULONGLONG sec = (GetTickCount64() - g_ocAsked) / 1000;
    wchar_t time[16]; swprintf(time, 16, L" (%u:%02u)\n", (unsigned)(sec / 60), (unsigned)(sec % 60));
    s = T(L"Testing the graphics card… ") + std::to_wstring(g_ocPercent) + L" %" + time + T(L"This takes about 10 minutes.");
    return s.c_str();
}
static void ocStart() {
    if (g_ocRunning) { if (g_progressWnd && IsWindow(g_progressWnd)) SetForegroundWindow(g_progressWnd); return; }
    if (g_ffBusy) return;
    if (!(g_share && g_share->alive && GetTickCount64() - g_share->alive < 4000)) {
        if (!helperInstalled()) askSetup(false, true);
        else { startHelper(); balloon(T(L"Automatic OC"), T(L"The helper is starting, try again in a moment.")); }
        return;
    }
    DWORD cmd = ocOn() ? OC_OFF : OC_SCAN;
    if (cmd == OC_SCAN) {
        wstring text = T(L"The driver will test the card under full load and find how far it can be overclocked. It takes about 10 minutes and the driver or computer may freeze. Close games and save your work.\n\nThe result stays applied until you uncheck Automatic OC.\n\nStart?");
        if (dialogShow(T(L"Automatic OC"), text.c_str(), true) != IDYES) return;
    }
    if (!g_oc) {
        HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(OcShare), OC_MAP);
        g_oc = map ? (OcShare*)MapViewOfFile(map, FILE_MAP_WRITE, 0, 0, sizeof(OcShare)) : nullptr;
        if (!g_oc) return;
    }
    g_ocCmd = cmd;
    g_ocPercent = 0; g_ocCancel = false; g_ocRunning = true;
    g_ocAsked = GetTickCount64();
    g_ocGen = (DWORD)g_ocAsked | 1;
    g_oc->cancel = 0; g_oc->state = 0; g_oc->percent = 0;
    g_oc->cmd = cmd;
    g_oc->gen = g_ocGen;
    SetEvent(g_shareEvent);
    if (cmd == OC_SCAN) progressShow(T(L"Automatic OC"), &g_ocPercent, &g_ocCancel, ocProgressText);
    SetTimer(g_wnd, TIMER_OC, 500, nullptr);
}
static void ocTick() {
    if (g_ocCancel) g_oc->cancel = 1;
    bool taken = g_oc->done == g_ocGen;
    g_ocPercent = g_oc->percent;
    int state = taken ? (int)g_oc->state : GetTickCount64() - g_ocAsked > 10000 ? OC_FAILED : 0;
    bool helperGone = GetTickCount64() - g_ocAsked > 10000 && !(g_share->alive && GetTickCount64() - g_share->alive < 8000);
    if (helperGone) state = OC_FAILED;
    if (state < OC_DONE) return;
    KillTimer(g_wnd, TIMER_OC);
    g_oc->cancel = 1;
    g_ocRunning = false;
    if (g_ocCmd == OC_OFF) {
        if (state == OC_DONE) iniSet(L"gpu", L"autooc", L"0");
        balloon(T(L"Automatic OC"), state == OC_DONE ? T(L"Turned off, the original settings were restored.") : T(L"The original settings could not be restored. Restart the computer."));
        return;
    }
    if (state == OC_DONE) iniSet(L"gpu", L"autooc", L"1");
    progressClose();
    balloon(T(L"Automatic OC"),
        state == OC_DIRTY ? T(L"The original settings could not be restored. Restart the computer.")
        : state == OC_DONE ? T(L"Done, the graphics card is overclocked. Uncheck Automatic OC to turn it off.")
        : state == OC_CANCELLED ? T(L"Cancelled, the original settings were restored.")
        : state == OC_HOT ? T(L"Stopped: the graphics card was too hot.")
        : T(L"The test failed."));
}
