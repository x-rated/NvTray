// Je okno hra? A jeji jmeno do nazvu souboru.
// Hra = program ze seznamu, nebo okno bez titulku pres cely monitor, ktere rychle vykresluje snimky
// (stejne udalosti jako pro FPS). Se schovanym ukazatelem (Alt+R) se snimky nemeri a staci cela obrazovka.
// Jednou poznana hra zustava hrou i pri nacitani nebo propadu FPS.
static bool looksLikeGame(HWND w, DWORD pid, const RECT& monitor) {
    static DWORD known;
    if (pid == known || listedApp(processPath(pid))) return true;
    RECT r; wchar_t cls[32] = L"";
    GetClassNameW(w, cls, 32);
    if (!lstrcmpW(cls, L"Progman") || !lstrcmpW(cls, L"WorkerW")) return false; // plocha
    if ((GetWindowLongW(w, GWL_STYLE) & WS_CAPTION) == WS_CAPTION || !GetWindowRect(w, &r)
        || r.left > monitor.left || r.top > monitor.top || r.right < monitor.right || r.bottom < monitor.bottom) return false;
    if (!g_session) return true;
    if (g_fpsPid != pid) return false;
    FILETIME f; GetSystemTimeAsFileTime(&f);
    ULONGLONG now = ((ULONGLONG)f.dwHighDateTime << 32) | f.dwLowDateTime;
    std::lock_guard<std::mutex> l(g_fpsLock);
    int n = 0; // udalosti chodi az s vterinovym zpozdenim, proto okno 3 s
    for (auto it = g_frames.rbegin(); it != g_frames.rend() && *it + 30000000ULL > now; ++it) ++n;
    if (n >= 45) known = pid;
    return n >= 45;
}

static wstring versionText(const std::vector<BYTE>& info, const wchar_t* name) {
    struct Lang { WORD language, codepage; }* lang = nullptr;
    UINT n = 0;
    if (!VerQueryValueW(info.data(), L"\\VarFileInfo\\Translation", (void**)&lang, &n) || n < sizeof(Lang)) return L"";
    wchar_t key[96];
    wsprintfW(key, L"\\StringFileInfo\\%04x%04x\\%s", lang->language, lang->codepage, name);
    wchar_t* value = nullptr;
    return VerQueryValueW(info.data(), key, (void**)&value, &n) && n ? wstring(value) : wstring();
}
// "Jmeno hry_" do nazvu souboru, kdyz je okno hra; jinak nic
static wstring gameTag(HWND w) {
    DWORD pid = 0;
    if (!w || !GetWindowThreadProcessId(w, &pid) || pid == GetCurrentProcessId()) return L"";
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTOPRIMARY), &mi);
    if (!looksLikeGame(w, pid, mi.rcMonitor)) return L"";
    wstring path = processPath(pid), description, product;
    DWORD unused = 0, size = path.empty() ? 0 : GetFileVersionInfoSizeW(path.c_str(), &unused);
    std::vector<BYTE> info(size);
    if (size && GetFileVersionInfoW(path.c_str(), 0, size, info.data())) {
        description = versionText(info, L"FileDescription");
        product = versionText(info, L"ProductName");
    }
    wchar_t title[256] = L""; GetWindowTextW(w, title, 256);
    wstring name = pickName(description, product, title, path.empty() ? L"" : PathFindFileNameW(path.c_str()));
    return name.empty() ? name : name + L"_";
}

// Ktery program se ma nahravat, kdyz je zvoleny zvuk "jen ze hry": nahravane okno, jinak posledni hra,
// ktera byla v popredi (po prepnuti jinam zustava, dokud bezi). Bez hry 0 = vsechen zvuk.
static void gameSoundTrack() {
    static DWORD pid;
    static HANDLE process; // drzi se otevreny, at Windows cislo nepouzije pro jiny program
    DWORD now = 0;
    HWND w = g_nameTarget && recording() ? g_nameTarget : GetForegroundWindow();
    DWORD front = 0;
    if (w && GetWindowThreadProcessId(w, &front) && front != GetCurrentProcessId()) {
        MONITORINFO mi = { sizeof(mi) };
        GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTOPRIMARY), &mi);
        if (w == g_nameTarget || looksLikeGame(w, front, mi.rcMonitor)) now = front;
    }
    if (process && (!gameSoundOnly() || WaitForSingleObject(process, 0) == WAIT_OBJECT_0)) { CloseHandle(process); process = nullptr; pid = 0; }
    if (gameSoundOnly() && now && now != pid) {
        if (process) CloseHandle(process);
        process = OpenProcess(SYNCHRONIZE, FALSE, now);
        pid = now;
    }
    g_soundPid = pid;
}
