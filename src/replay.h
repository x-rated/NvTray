// Okamzity zaznam: ffmpeg posila fragmentovane MP4 (1 fragment = 1 s) do roury, posledni minuty drzime v RAM.
typedef std::shared_ptr<std::vector<char>> Frag;
static PROCESS_INFORMATION g_rp;
static HANDLE g_rpIn, g_rpOut;
static std::thread g_rpRead;
static std::mutex g_rpLock;
static std::vector<char> g_rpHead;
static std::deque<Frag> g_rpBuf;
static size_t g_rpBytes;
static int g_rpFails;
static ULONGLONG g_rpStarted;
static bool g_rpError; // zaznam se vypnul kvuli chybe -> seda ikonka

static int replayMinutes() { int m = _wtoi(ini(L"replay", L"min", L"5").c_str()); return m < 1 || m > 10 ? 5 : m; }
static bool replayRunning() { return g_rp.hProcess != nullptr; }

static bool readAll(HANDLE h, char* p, size_t n) {
    while (n) {
        DWORD r = 0;
        if (!ReadFile(h, p, (DWORD)std::min<size_t>(n, 1 << 20), &r, nullptr) || !r) return false;
        p += r; n -= r;
    }
    return true;
}

// cte MP4 boxy: ftyp+moov je hlavicka, kazda dvojice moof+mdat jeden fragment
static void replayReader(HANDLE out, size_t maxFrags, size_t maxBytes) {
    std::vector<char> box; Frag cur; int skip = 2; // prvni 2 s = rozjezd se zaseky
    for (;;) {
        unsigned char h[8];
        if (!readAll(out, (char*)h, 8)) break;
        size_t size = ((size_t)h[0] << 24) | (h[1] << 16) | (h[2] << 8) | h[3];
        if (size < 8 || size > (1u << 29)) break;
        box.assign((char*)h, (char*)h + 8); box.resize(size);
        if (!readAll(out, box.data() + 8, size - 8)) break;
        const char* type = (const char*)h + 4;
        if (!memcmp(type, "ftyp", 4) || !memcmp(type, "moov", 4)) {
            std::lock_guard<std::mutex> l(g_rpLock);
            g_rpHead.insert(g_rpHead.end(), box.begin(), box.end());
        } else if (!memcmp(type, "moof", 4)) {
            cur = std::make_shared<std::vector<char>>(box);
        } else if (!memcmp(type, "mdat", 4) && cur) {
            cur->insert(cur->end(), box.begin(), box.end());
            if (skip) --skip;
            else {
                std::lock_guard<std::mutex> l(g_rpLock);
                g_rpBuf.push_back(cur); g_rpBytes += cur->size();
                while (g_rpBuf.size() > 1 && (g_rpBuf.size() > maxFrags || g_rpBytes > maxBytes)) {
                    g_rpBytes -= g_rpBuf.front()->size(); g_rpBuf.pop_front();
                }
            }
            cur.reset();
        }
    }
}

static void replayClear() {
    std::lock_guard<std::mutex> l(g_rpLock);
    g_rpHead.clear(); g_rpBuf.clear(); g_rpBytes = 0;
}

// ukonci ffmpeg; obsah bufferu zustava, dokud se nespusti znovu
static void replayKill() {
    if (!replayRunning()) return;
    DWORD w; WriteFile(g_rpIn, "q", 1, &w, nullptr);
    if (WaitForSingleObject(g_rp.hProcess, 5000) != WAIT_OBJECT_0) TerminateProcess(g_rp.hProcess, 1);
    stopAudio();
    if (g_rpRead.joinable()) g_rpRead.join();
    CloseHandle(g_rpIn); CloseHandle(g_rpOut); CloseHandle(g_rp.hThread); CloseHandle(g_rp.hProcess);
    g_rp = {};
}

static bool replaySpawn() {
    replayClear();
    wstring ff = ffPath();
    if (ff.empty()) { balloon(T(L"ffmpeg.exe is missing"), T(L"Click to download it."), FF_CLICK); return false; }
    if (!createAudioPipe()) return false;
    wstring cmd = ffCommand(ff, true) + L" -flush_packets 1 -f mp4 pipe:1";

    SECURITY_ATTRIBUTES sa = { sizeof(sa), nullptr, TRUE };
    HANDLE inR, inW, outR, outW;
    CreatePipe(&inR, &inW, &sa, 0);
    CreatePipe(&outR, &outW, &sa, 1 << 22);
    SetHandleInformation(inW, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
    HANDLE log = ffLog();
    STARTUPINFOW si = { sizeof(si) };
    si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = inR; si.hStdOutput = outW; si.hStdError = log;
    BOOL ok = CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, g_dir.c_str(), &si, &g_rp);
    CloseHandle(inR); CloseHandle(outW); CloseHandle(log);
    if (!ok) { CloseHandle(inW); CloseHandle(outR); closeAudioPipe(); g_rp = {}; balloon(T(L"Instant replay"), T(L"Could not start ffmpeg.")); return false; }
    g_rpIn = inW; g_rpOut = outR;
    int mb = std::max(100, _wtoi(ini(L"replay", L"max_mb", L"4096").c_str()));
    g_rpRead = std::thread(replayReader, outR, (size_t)replayMinutes() * 60, (size_t)mb << 20);
    startAudio();
    g_rpStarted = GetTickCount64();
    SetTimer(g_wnd, TIMER_FF, 1000, nullptr);
    return true;
}

static void replayOff() {
    g_replay = false;
    keyUnregister(HOTKEY_SAVE);
    replayKill();
    replayClear();
    g_rpError = false;
    trayIcon();
}

static void replayOn() {
    g_rpFails = 0;
    g_rpError = false;
    if (!recording() && !replaySpawn()) return;
    g_replay = true;
    trayIcon();
    if (!keyRegister(HOTKEY_SAVE))
        balloon(T(L"Instant replay"), T(L"Another program uses the save shortcut, save from the menu."));
    else balloon(T(L"Instant replay is running"), T(L"You can save the last ") + std::to_wstring(replayMinutes()) + T(L" min with ")
        + (keyLabel(HOTKEY_SAVE).empty() ? wstring(T(L"the menu")) : keyLabel(HOTKEY_SAVE)) + L".");
}

// ffmpeg muze spadnout (napr. pri zmene rozliseni) - zkusime ho znovu, po 3 rychlych padech to vzdame
static void replayCheck() {
    if (!g_replay || recording()) return;
    if (replayRunning()) {
        if (WaitForSingleObject(g_rp.hProcess, 0) != WAIT_OBJECT_0) return;
        g_rpFails = GetTickCount64() - g_rpStarted < 10000 ? g_rpFails + 1 : 0;
        replayKill();
    }
    if (g_rpFails >= 3 || !replaySpawn()) { replayOff(); g_rpError = true; trayIcon(); balloon(T(L"Instant replay turned off"), T(L"See ffmpeg.log for the reason.")); }
}

static void replaySave() {
    std::vector<char> head; std::deque<Frag> buf;
    { std::lock_guard<std::mutex> l(g_rpLock); head = g_rpHead; buf = g_rpBuf; }
    if (head.empty() || buf.empty()) { balloon(T(L"Instant replay"), T(L"Nothing to save yet.")); return; }
    wstring fin = newVideoName(), tmp = fin.substr(0, fin.size() - 4) + L".part.mp4";
    wstring ff = ffPath(), fps = recFps();
    if (g_remux.joinable()) g_remux.join();
    g_remux = std::thread([head, buf, ff, tmp, fin, fps] {
        HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        bool ok = f != INVALID_HANDLE_VALUE;
        DWORD w = 0;
        if (ok) ok = WriteFile(f, head.data(), (DWORD)head.size(), &w, nullptr) && w == head.size();
        for (auto& b : buf) if (ok) ok = WriteFile(f, b->data(), (DWORD)b->size(), &w, nullptr) && w == b->size();
        if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
        if (ok) remux(ff, tmp, fin, fps, false);
        else DeleteFileW(tmp.c_str());
        postSaved(SAVED_REPLAY, ok && PathFileExistsW(fin.c_str()) ? fin : wstring(), false);
    });
}
