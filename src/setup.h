// Zapinani ukazatele FPS a jednorazove nastaveni s pravy spravce.
static void osdTick() {
    if (g_snip.wnd) { ShowWindow(g_osd, SW_HIDE); return; } // lista vyrezu musi byt nahore
    HWND fg = GetForegroundWindow();
    DWORD pid = 0; GetWindowThreadProcessId(fg, &pid);
    // snimky se pocitaji pro kazde okno v popredi, podle nich se pozna hra
    if (g_fpsPid != pid) { std::lock_guard<std::mutex> l(g_fpsLock); g_fpsPid = pid; g_frames.clear(); }
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(MonitorFromWindow(fg, MONITOR_DEFAULTTOPRIMARY), &mi);
    bool game = looksLikeGame(fg, pid, mi.rcMonitor);
    // mimo hry jen udaje o GPU a CPU (FPS plochy nic nerika)
    osdShow(fg, osdPos(), game);
}

static void fpsDisable() {
    KillTimer(g_wnd, TIMER_OSD);
    ShowWindow(g_osd, SW_HIDE);
    etwStop();
    g_fpsOn = false;
}

static wstring userSid() {
    HANDLE tok; BYTE buf[256]; DWORD len = 0; LPWSTR sid = nullptr; wstring r;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return r;
    if (GetTokenInformation(tok, TokenUser, buf, sizeof(buf), &len) && ConvertSidToStringSidW(((TOKEN_USER*)buf)->User.Sid, &sid)) { r = sid; LocalFree(sid); }
    CloseHandle(tok);
    return r;
}

// Bezi uz jako spravce: prida uzivatele do "Performance Log Users" (S-1-5-32-559),
// od pristiho prihlaseni pak mereni FPS spravce nepotrebuje.
static void addToPerfGroup(const wstring& sid) {
    PSID user = nullptr, group = nullptr;
    wchar_t name[256], domain[256]; DWORD nameLen = 256, domainLen = 256; SID_NAME_USE use;
    // jmeno skupiny se lisi podle jazyka Windows, proto se hleda podle SID
    if (ConvertStringSidToSidW(sid.c_str(), &user) && ConvertStringSidToSidW(L"S-1-5-32-559", &group)
        && LookupAccountSidW(nullptr, group, name, &nameLen, domain, &domainLen, &use)) {
        LOCALGROUP_MEMBERS_INFO_0 member = { user };
        NetLocalGroupAddMembers(nullptr, name, 0, (LPBYTE)&member, 1);
    }
    if (user) LocalFree(user);
    if (group) LocalFree(group);
}

// Znacka "stazeno z internetu" na exe, kvuli ktere se Windows pred spustenim pta.
static wstring zoneStream() { wchar_t exe[2048]; GetModuleFileNameW(nullptr, exe, 2048); return wstring(exe) + L":Zone.Identifier"; }
static bool downloadMarked() { return GetFileAttributesW(zoneStream().c_str()) != INVALID_FILE_ATTRIBUTES; }

// Jeden dialog pro vse jednorazove: odblokovani staženeho exe, opravneni pro FPS a pomocnik teploty CPU (ty dva se spravcem).
// Po potvrzeni se NvTray restartuje jako spravce a tahle instance konci.
static void askSetup(bool needFps, bool needHelper) {
    bool admin = needFps || needHelper, marked = downloadMarked();
    if (!admin && !marked) return;
    wstring text = T(L"NvTray can set up the following once:\n");
    if (marked) text += T(L"\n•  unblocking NvTray.exe so Windows stops asking on start (the file is marked as downloaded from the internet)");
    if (needFps) text += T(L"\n•  FPS measurement (adds your account to the 'Performance Log Users' group)");
    if (needHelper) text += tempPossible() ? T(L"\n•  a helper for shortcuts in administrator windows, GPU limits and for CPU temperature (C:\\ProgramData\\NvTray and a scheduled task)")
                                          : T(L"\n•  a helper for shortcuts in administrator windows, GPU limits (C:\\ProgramData\\NvTray and a scheduled task)");
    if (admin) text += T(L"\n\nWindows will ask for administrator confirmation.");
    text += T(L"\n\nContinue?");
    if (dialogShow(T(L"Set up NvTray"), text.c_str(), true) != IDYES) {
        iniSet(L"setup", L"declined", L"1");
        return;
    }
    if (marked) DeleteFileW(zoneStream().c_str());
    if (!admin) return;
    wchar_t exe[2048]; GetModuleFileNameW(nullptr, exe, 2048);
    wstring arg = L"--setup " + userSid();
    CloseHandle(g_mutex); g_mutex = nullptr;
    if ((INT_PTR)ShellExecuteW(nullptr, L"runas", exe, arg.c_str(), nullptr, SW_SHOW) > 32) { DestroyWindow(g_wnd); return; }
    g_mutex = CreateMutexW(nullptr, TRUE, L"NvTraySingle");
}

static void fpsEnable() {
    ULONG r = etwStart();
    if (r == ERROR_ACCESS_DENIED) {
        iniSet(L"overlay", L"fps", L"1");
        askSetup(true, !helperInstalled());
        return;
    }
    if (r != ERROR_SUCCESS) { balloon(T(L"FPS counter"), T(L"Could not start the measurement, error ") + std::to_wstring(r)); return; }
    g_fpsOn = true;
    iniSet(L"overlay", L"fps", L"1");
    SetTimer(g_wnd, TIMER_OSD, 500, nullptr);
}

// pri spusteni: zeptat se najednou na vse (jen dokud to uzivatel neodmitne)
static void startupSetup() {
    if (ini(L"setup", L"declined", L"0") == L"1") return;
    bool running = g_fpsOn, needFps = false;
    if (!running) {
        needFps = etwStart() == ERROR_ACCESS_DENIED;
        etwStop();
    }
    askSetup(needFps, !helperInstalled());
}
