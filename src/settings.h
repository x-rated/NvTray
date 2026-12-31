// Bublina u ikony, NvTray.ini, seznam programu, pomocne funkce.
// ---------------------------------------------------------------- tray
static NOTIFYICONDATAW g_nid;
static void balloon(const wstring& title, const wstring& text, const wstring& url = L"") {
    g_balloonUrl = url;
    g_nid.uFlags = NIF_INFO; g_nid.dwInfoFlags = NIIF_NONE; // ikonka je uz v hlavicce oznameni
    lstrcpynW(g_nid.szInfoTitle, title.c_str(), 64); lstrcpynW(g_nid.szInfo, text.c_str(), 256);
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}
// Nazev a ikonka v hlavicce oznameni: Windows je u neinstalovaneho programu vezme jen z tohoto zapisu v registru.
static const wchar_t* AUMID = L"NvTray";
static void notifyIdentity() {
    SetCurrentProcessExplicitAppUserModelID(AUMID);
    wchar_t local[MAX_PATH] = L"";
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH)) return;
    wstring png = wstring(local) + L"\\NvTray";
    CreateDirectoryW(png.c_str(), nullptr);
    png += L"\\notify.png";
    HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(11), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
    HGLOBAL data = res ? LoadResource(nullptr, res) : nullptr;
    if (!data) return;
    HANDLE f = CreateFileW(png.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) { DWORD n; WriteFile(f, LockResource(data), SizeofResource(nullptr, res), &n, nullptr); CloseHandle(f); }
    const wchar_t* key = L"Software\\Classes\\AppUserModelId\\NvTray";
    RegSetKeyValueW(HKEY_CURRENT_USER, key, L"DisplayName", REG_SZ, L"NvTray", 14);
    RegSetKeyValueW(HKEY_CURRENT_USER, key, L"IconUri", REG_SZ, png.c_str(), (DWORD)(png.size() + 1) * 2);
}
static void trayIcon(); // stav se bere z nahravani a okamziteho zaznamu
// 1 klid, 2 nahravani, 3 okamzity zaznam, 4 chyba (viz app.rc)
static HICON appIcon(int id) {
    return (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(id), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
}

// ---------------------------------------------------------------- nastaveni
// Uprava vzhledu ini: prazdny radek mezi sekcemi a zarovnana rovnitka. Windows mezery kolem '=' pri cteni ignoruje.
static std::string iniPretty(const std::string& in) {
    auto trim = [](const std::string& s) {
        size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    };
    std::vector<std::string> lines;
    size_t width = 0;
    for (size_t a = 0; a < in.size();) {
        size_t b = in.find('\n', a);
        if (b == std::string::npos) b = in.size();
        std::string l = trim(in.substr(a, b - a));
        a = b + 1;
        if (l.empty()) continue;
        size_t eq = l.find('=');
        if (l[0] != '[' && l[0] != ';' && eq != std::string::npos) width = std::max(width, trim(l.substr(0, eq)).size());
        lines.push_back(l);
    }
    std::string out;
    for (auto& l : lines) {
        size_t eq = l.find('=');
        if (l[0] == '[' && !out.empty()) out += "\r\n";
        if (l[0] != '[' && l[0] != ';' && eq != std::string::npos) {
            std::string key = trim(l.substr(0, eq)), value = trim(l.substr(eq + 1));
            l = key + std::string(width - key.size(), ' ') + (value.empty() ? " =" : " = " + value);
        }
        out += l + "\r\n";
    }
    return out;
}
static void iniFormat() {
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, g_ini.c_str()); // vyprazdni mezipamet Windows
    HANDLE f = CreateFileW(g_ini.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD size = GetFileSize(f, nullptr), n = 0;
    std::string in(size < 100000 ? size : 0, 0);
    if (!in.empty()) ReadFile(f, &in[0], (DWORD)in.size(), &n, nullptr);
    CloseHandle(f);
    if (in.empty() || n != in.size() || in.find('\0') != std::string::npos) return; // UTF-16 nechame byt
    std::string out = iniPretty(in);
    if (out == in) return;
    wstring tmp = g_ini + L".tmp"; // pres docasny soubor, at se nastaveni neztrati
    f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    BOOL ok = WriteFile(f, out.data(), (DWORD)out.size(), &n, nullptr) && n == out.size();
    CloseHandle(f);
    if (ok) MoveFileExW(tmp.c_str(), g_ini.c_str(), MOVEFILE_REPLACE_EXISTING);
    else DeleteFileW(tmp.c_str());
}
static void iniSet(const wchar_t* sec, const wchar_t* key, const wchar_t* value) {
    WritePrivateProfileStringW(sec, key, value, g_ini.c_str());
    iniFormat();
}
static wstring ini(const wchar_t* sec, const wchar_t* key, const wchar_t* def) {
    wchar_t b[2048]; GetPrivateProfileStringW(sec, key, def, b, 2048, g_ini.c_str()); return b;
}
static void saveApps() {
    iniSet(L"apps", nullptr, nullptr);
    for (size_t i = 0; i < g_apps.size(); ++i)
        iniSet(L"apps", std::to_wstring(i).c_str(), g_apps[i].c_str());
}
static void loadApps() {
    for (int i = 0; i < 50; ++i) {
        wstring a = ini(L"apps", std::to_wstring(i).c_str(), L"");
        if (!a.empty()) g_apps.push_back(a);
    }
}

// cela cesta k exe beziciho procesu (prazdna, kdyz ji nejde zjistit)
static wstring processPath(DWORD pid) {
    HANDLE h = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr;
    if (!h) return L"";
    wchar_t path[2048]; DWORD len = 2048;
    BOOL ok = QueryFullProcessImageNameW(h, 0, path, &len);
    CloseHandle(h);
    return ok ? path : L"";
}
// program ze seznamu se stejnym jmenem exe, jinak nullptr
static const wstring* listedApp(const wstring& path) {
    for (auto& a : g_apps) if (!path.empty() && !lstrcmpiW(PathFindFileNameW(a.c_str()), PathFindFileNameW(path.c_str()))) return &a;
    return nullptr;
}
static int osdPos() { int p = _wtoi(ini(L"overlay", L"pos", L"0").c_str()); return p >= 0 && p < 6 ? p : 0; }

static wstring systemDir(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr; wstring d;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &p))) d = p;
    CoTaskMemFree(p);
    return d;
}
// Slozka z ini ([paths]), jinak systemova. V ceste smi byt promenne Windows (%USERPROFILE% apod.). Neexistujici se vytvori; kdyz to nejde, plati systemova.
// hodnota ze sekce [paths] s rozvinutymi promennymi; relativni cesta je od slozky NvTray
static wstring iniPath(const wchar_t* key) {
    wstring d = ini(L"paths", key, L"");
    // Poznamkovy blok uklada cisty text jako UTF-8, ale Windows ini cte jako ANSI: hacky a carky prevest zpet
    char bytes[4096]; wchar_t wide[2048]; BOOL lost = FALSE;
    if (WideCharToMultiByte(CP_ACP, 0, d.c_str(), -1, bytes, sizeof(bytes), nullptr, &lost) && !lost &&
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, -1, wide, 2048)) d = wide;
    while (!d.empty() && (d.back() == L'\\' || d.back() == L'"')) d.pop_back();
    if (!d.empty() && d[0] == L'"') d.erase(0, 1);
    // vlastni %Pictures% / %Videos% (Windows je nema): aktualni systemova slozka, i po presunuti
    for (auto& v : { std::make_pair(L"%Pictures%", &FOLDERID_Pictures), std::make_pair(L"%Videos%", &FOLDERID_Videos) }) {
        size_t len = wcslen(v.first);
        if (d.size() >= len && !_wcsnicmp(d.c_str(), v.first, len)) d = systemDir(*v.second) + d.substr(len);
    }
    wchar_t full[2048];
    DWORD n = ExpandEnvironmentStringsW(d.c_str(), full, 2048);
    if (n && n <= 2048) d = full;
    if (!d.empty() && PathIsRelativeW(d.c_str())) d = g_dir + L"\\" + d;
    return d;
}
static wstring userDir(const wchar_t* key, REFKNOWNFOLDERID id) {
    wstring d = iniPath(key);
    if (!d.empty()) {
        SHCreateDirectoryExW(nullptr, d.c_str(), nullptr);
        if (PathIsDirectoryW(d.c_str())) return d;
    }
    d = systemDir(id);
    return d.empty() ? g_dir : d;
}
// chybejici nebo prazdne radky se predvyplni
static void pathsDefaults() {
    for (auto& item : { std::make_pair(L"pictures", L"%Pictures%"), std::make_pair(L"videos", L"%Videos%") })
        if (ini(L"paths", item.first, L"").empty()) iniSet(L"paths", item.first, item.second);
    if (ini(L"paths", L"ffmpeg", L"?") == L"?") iniSet(L"paths", L"ffmpeg", L""); // at je v ini videt
}
