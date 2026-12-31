// Verze ffmpeg a jeho stazeni z gyan.dev. Stahuje se jen po potvrzeni, jen vedle NvTray a nasadi se az
// po kontrole souctu a toho, ze umi vse potrebne.
static const wchar_t* FF_HOST = L"www.gyan.dev";
static const wchar_t* FF_ZIP = L"/ffmpeg/builds/ffmpeg-release-essentials.zip";
static wstring g_ffVer;              // verze nabizena ke stazeni (polozka v menu)
static std::atomic<bool> g_ffBusy{false};
static std::atomic<bool> g_ffVerified{false}; // stazeny soubor prosel kontrolou a ceka na nasazeni
static std::atomic<int> g_ffPercent{0};
static std::atomic<bool> g_ffCancel{false};

static std::string runCapture(const wstring& exe, const wstring& args) {
    std::string out;
    SECURITY_ATTRIBUTES sa = { sizeof(sa), nullptr, TRUE };
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return out;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    wstring cmd = L"\"" + exe + L"\" " + args;
    STARTUPINFOW si = { sizeof(si) };
    si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = wr; si.hStdError = wr;
    PROCESS_INFORMATION pi = {};
    BOOL ok = CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(wr);
    if (ok) {
        char buf[4096]; DWORD n = 0;
        while (ReadFile(rd, buf, sizeof(buf), &n, nullptr) && n && out.size() < 1000000) out.append(buf, n);
        WaitForSingleObject(pi.hProcess, 30000);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    CloseHandle(rd);
    return out;
}
static std::string ffLatest() {
    std::string v = httpGet(FF_HOST, L"/ffmpeg/builds/release-version");
    while (!v.empty() && (unsigned char)v.back() <= ' ') v.pop_back();
    bool plain = !v.empty() && v.size() < 16 && v.find_first_not_of("0123456789.") == std::string::npos;
    return plain ? v : std::string();
}

static void checkFfmpeg(bool manual) {
    if (!manual && ini(L"update", L"check", L"1") != L"1") return;
    std::thread([manual] {
        auto post = [manual](const wstring& title, const wstring& text, const wstring& url, const wstring& version) {
            UpdateMsg* m = new UpdateMsg{ title, text, url, version, manual, true };
            if (!PostMessageW(g_wnd, WM_UPDATE, 0, (LPARAM)m)) delete m;
        };
        std::string latest = ffLatest();
        if (latest.empty()) { if (manual) post(T(L"Update"), T(L"Could not check the ffmpeg version."), L"", L""); return; }
        wstring version(latest.begin(), latest.end()), path = ffPath();
        std::string mine = path.empty() ? std::string() : ffVersionFrom(runCapture(path, L"-hide_banner -version"));
        if (!path.empty() && mine.empty()) { if (manual) post(T(L"Update"), T(L"This ffmpeg build cannot be compared."), L"", L""); return; }
        if (!path.empty() && !versionNewer(latest, mine)) { if (manual) post(T(L"Update"), T(L"You have the latest version of ffmpeg."), L"", L""); return; }
        if (path.empty()) { // chybi uplne: nabidnout po kazdem spusteni
            static std::atomic<bool> offered{false};
            bool again = offered.exchange(true);
            post(manual || !again ? T(L"ffmpeg.exe is missing") : L"", T(L"Click to download it."), FF_CLICK, version);
            return;
        }
        bool quiet = !manual && ini(L"update", L"ffmpeg_notified", L"") == version; // automaticky jen jednou
        iniSet(L"update", L"ffmpeg_notified", version.c_str());
        // cizi kopii (z ini nebo PATH) neprepisujeme, jen o ni rekneme
        if (lstrcmpiW(path.c_str(), ffOwn().c_str())) {
            wstring text = T(L"Newer ffmpeg (update it yourself): ") + version;
            if (manual || !quiet) post(manual ? wstring(T(L"Update")) : text, text, L"", L"");
            return;
        }
        post(quiet ? wstring() : T(L"New version of ffmpeg: ") + version, T(L"Click to download it."), FF_CLICK, version);
    }).detach();
}

static bool httpFile(const wchar_t* host, const wchar_t* path, const wstring& file) {
    bool ok = false;
    HINTERNET s = WinHttpOpen(L"NvTray/" NVTRAY_VERSION, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    HINTERNET c = s ? WinHttpConnect(s, host, INTERNET_DEFAULT_HTTPS_PORT, 0) : nullptr;
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path, nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE) : nullptr;
    DWORD code = 0, size = sizeof(code), total = 0, len = sizeof(total);
    if (r && WinHttpSendRequest(r, nullptr, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)
        && WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &size, nullptr) && code == 200) {
        WinHttpQueryHeaders(r, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &total, &len, nullptr);
        HANDLE f = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        if (f != INVALID_HANDLE_VALUE) {
            static char buf[1 << 16];
            unsigned long long done = 0;
            DWORD n = 0, w = 0;
            ok = true;
            for (;;) {
                if (g_ffCancel || !WinHttpReadData(r, buf, sizeof(buf), &n)) { ok = false; break; }
                if (!n) break;
                if (!WriteFile(f, buf, n, &w, nullptr) || w != n || (done += n) > 600000000ULL) { ok = false; break; }
                if (total) g_ffPercent = (int)(done * 100 / total);
            }
            CloseHandle(f);
            if (total && done != total) ok = false;
        }
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    return ok;
}
static std::string sha256File(const wstring& file) {
    std::string hex;
    HANDLE f = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return hex;
    HCRYPTPROV prov = 0; HCRYPTHASH hash = 0;
    if (CryptAcquireContextW(&prov, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT) && CryptCreateHash(prov, CALG_SHA_256, 0, 0, &hash)) {
        static BYTE buf[1 << 16];
        DWORD n = 0; bool ok = true;
        while (ok && ReadFile(f, buf, sizeof(buf), &n, nullptr) && n) ok = CryptHashData(hash, buf, n, 0) != 0;
        BYTE out[32]; DWORD len = sizeof(out);
        if (ok && CryptGetHashParam(hash, HP_HASHVAL, out, &len, 0))
            for (BYTE b : out) { hex += "0123456789abcdef"[b >> 4]; hex += "0123456789abcdef"[b & 15]; }
    }
    if (hash) CryptDestroyHash(hash);
    if (prov) CryptReleaseContext(prov, 0);
    CloseHandle(f);
    return hex;
}
// co NvTray od ffmpeg potrebuje; vraci prvni chybejici vec
static std::string ffMissingFeature(const wstring& exe) {
    std::string filters = runCapture(exe, L"-hide_banner -filters"), encoders = runCapture(exe, L"-hide_banner -encoders");
    if (filters.find("gfxcapture") == std::string::npos) return "gfxcapture";
    for (const char* e : { "av1_nvenc", "libaom-av1" }) if (encoders.find(e) == std::string::npos) return e;
    return "";
}

static wstring ffWorkDir() { return g_dir + L"\\ffmpeg-download"; }
static void ffCleanup() {
    DeleteFileW((ffWorkDir() + L"\\ffmpeg.zip").c_str());
    DeleteFileW((ffWorkDir() + L"\\ffmpeg.exe").c_str());
    RemoveDirectoryW(ffWorkDir().c_str());
}
static void ffDownloadThread() {
    auto fail = [](const wstring& text) {
        ffCleanup();
        g_ffBusy = false;
        if (g_ffCancel) return; // zruseno uzivatelem, bez hlaseni
        UpdateMsg* m = new UpdateMsg{ L"ffmpeg", text, L"", L"", false, false };
        m->now = true;
        if (!PostMessageW(g_wnd, WM_UPDATE, 0, (LPARAM)m)) delete m;
    };
    ffCleanup();
    wstring dir = ffWorkDir(), zip = dir + L"\\ffmpeg.zip", exe = dir + L"\\ffmpeg.exe";
    if (!CreateDirectoryW(dir.c_str(), nullptr)) return fail(T(L"Could not download ffmpeg."));
    std::string sum = httpGet(FF_HOST, wstring(FF_ZIP) + L".sha256");
    if (!httpFile(FF_HOST, FF_ZIP, zip)) return fail(T(L"Could not download ffmpeg."));
    for (auto& c : sum) c = (char)tolower((unsigned char)c);
    std::string mine = sha256File(zip);
    if (mine.size() != 64 || sum.compare(0, 64, mine)) return fail(T(L"The downloaded file is damaged, nothing was changed."));
    // tar.exe je soucast Windows; ze zipu se vytahne jen bin\ffmpeg.exe
    wchar_t sys[MAX_PATH]; GetSystemDirectoryW(sys, MAX_PATH);
    runCapture(wstring(sys) + L"\\tar.exe", L"-xf \"" + zip + L"\" -C \"" + dir + L"\" --strip-components=2 \"*/bin/ffmpeg.exe\"");
    DeleteFileW(zip.c_str());
    if (!fileExists(exe)) return fail(T(L"Could not download ffmpeg."));
    std::string missing = ffMissingFeature(exe);
    if (g_ffCancel) return fail(L"");
    if (!missing.empty()) return fail(T(L"The new ffmpeg cannot do what NvTray needs, nothing was changed. Missing: ") + wstring(missing.begin(), missing.end()));
    g_ffVerified = true;
    PostMessageW(g_wnd, WM_FFREADY, 0, 0);
}
static const wchar_t* ffProgressText() {
    static wstring s;
    s = g_ffPercent < 100 ? T(L"Downloading ffmpeg… ") + std::to_wstring(g_ffPercent) + L" %" : wstring(T(L"Checking the downloaded file…"));
    return s.c_str();
}
static bool ocBusy(); // behem automatickeho OC patri okno s prubehem jemu
static void ffAskDownload() {
    if (ocBusy()) return;
    if (g_ffBusy.exchange(true)) { if (g_progressWnd && IsWindow(g_progressWnd)) SetForegroundWindow(g_progressWnd); return; }
    wstring text = T(L"Download ffmpeg from gyan.dev (about 110 MB) and save it next to NvTray?");
    if (!g_ffVer.empty()) text += L"\n\nffmpeg " + g_ffVer;
    if (dialogShow(L"ffmpeg", text.c_str(), true) != IDYES) { g_ffBusy = false; return; }
    g_ffPercent = 0;
    g_ffVerified = false;
    g_ffCancel = false;
    progressShow(L"ffmpeg", &g_ffPercent, &g_ffCancel, ffProgressText);
    std::thread(ffDownloadThread).detach();
}
// nasazeni na hlavnim vlakne; kdyz soubor zrovna bezi (nahravani), zkusi se znovu pozdeji
static void ffInstall() {
    if (!g_ffVerified || g_ffCancel || recording()) return;
    wstring exe = ffWorkDir() + L"\\ffmpeg.exe";
    if (!fileExists(exe)) return;
    if (replayRunning()) replayKill(); // replayCheck ho zase spusti
    if (!MoveFileExW(exe.c_str(), ffOwn().c_str(), MOVEFILE_REPLACE_EXISTING)) return;
    ffCleanup();
    wstring version = g_ffVer;
    g_ffVer.clear();
    g_ffBusy = false;
    g_ffVerified = false;
    balloon(L"ffmpeg", T(L"ffmpeg is ready.") + (version.empty() ? wstring() : L" " + version), L"");
}
