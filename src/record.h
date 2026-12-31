// Nahravani pres ffmpeg.
static bool recording() { return g_ff.hProcess != nullptr; }
#include "rec_overlay.h"
static HWND g_osd; // okno statistik (fps.h)
static void recTick() {
    ULONGLONG t = GetTickCount64() - g_recStart;
    if (t < REC_LEAD) { recCountdown((int)((REC_LEAD - t + 999) / 1000)); return; }
    SetTimer(g_wnd, TIMER_REC, 500, nullptr); // po odpoctu staci pomalejsi obnovovani
    recShow(g_osd, osdPos());
}

static bool g_replay;       // okamzity zaznam zapnuty uzivatelem (behem bezneho nahravani je pozastaveny)
static void closeAudioPipe() { CloseHandle(g_pipe); g_pipe = INVALID_HANDLE_VALUE; }
static bool createAudioPipe() {
    g_pipe = CreateNamedPipeW(PIPE, PIPE_ACCESS_OUTBOUND, PIPE_TYPE_BYTE | PIPE_WAIT, 1, 1 << 18, 0, 0, nullptr);
    return g_pipe != INVALID_HANDLE_VALUE;
}
static void startAudio() { g_stopAudio = false; g_audio = std::thread(audioThread); }
static void stopAudio() {
    g_stopAudio = true;
    HANDLE c = CreateFileW(PIPE, GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr); // odblokuje ConnectNamedPipe
    if (c != INVALID_HANDLE_VALUE) CloseHandle(c);
    if (g_audio.joinable()) g_audio.join();
    closeAudioPipe();
}

static wstring g_recCmd;   // posledni prikaz, do logu pri neuspechu
static bool g_recHung;     // ffmpeg na zastaveni nereagoval a musel se ukoncit

// prazdny vysledek se smaze a do ffmpeg.log se zapise, co se spoustelo
static void recFailed(ULONGLONG length) {
    DeleteFileW(g_recTmp.c_str());
    wstring text = L"\r\n[NvTray] prazdna nahravka po " + std::to_wstring(length / 1000) + L" s"
        + (g_recHung ? L", ffmpeg nereagoval na zastaveni" : L"")
        + L", zvuk " + (g_audioOk ? L"ok, " : L"nedostupny, ") + std::to_wstring(g_audioBytes / 1024) + L" KiB" + L"\r\n" + g_recCmd + L"\r\n";
    int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    std::string utf(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), &utf[0], n, nullptr, nullptr);
    HANDLE f = CreateFileW((g_dir + L"\\ffmpeg.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) { DWORD w; WriteFile(f, utf.data(), n, &w, nullptr); CloseHandle(f); }
}

// false = nahravka je prazdna
static bool cleanupRecording(bool notify = true) {
    // prvni 3 vteriny (odpocet a rozjezd se zaseky) se z videa odrizne; velmi kratke nahravky zustanou cele
    ULONGLONG length = GetTickCount64() - g_recStart;
    bool trim = length >= 5000, cancelled = length < REC_LEAD; // zastaveni behem odpoctu nahravku zahodi
    stopAudio();
    CloseHandle(g_ffIn); CloseHandle(g_ff.hThread); CloseHandle(g_ff.hProcess);
    g_ff = {};
    if (g_remux.joinable()) g_remux.join();
    WIN32_FILE_ATTRIBUTE_DATA info;
    bool empty = !cancelled && (!GetFileAttributesExW(g_recTmp.c_str(), GetFileExInfoStandard, &info) || (!info.nFileSizeLow && !info.nFileSizeHigh));
    if (cancelled) DeleteFileW(g_recTmp.c_str());
    else if (empty) recFailed(length);
    else {
        wstring ff = ffPath(), tmp = g_recTmp, fin = g_recFinal, fps = g_recFps;
        bool noSound = !g_audioBytes;
        g_remux = std::thread([=] {
            remux(ff, tmp, fin, fps, trim);
            if (notify && PathFileExistsW(fin.c_str())) postSaved(SAVED_REC, fin, noSound); // az kdyz je soubor hotovy
        });
    }
    KillTimer(g_wnd, TIMER_FF);
    KillTimer(g_wnd, TIMER_REC);
    ShowWindow(g_recWnd, SW_HIDE);
    trayIcon();
    if (g_replay) SetTimer(g_wnd, TIMER_FF, 1000, nullptr); // okamzity zaznam se znovu spusti v replayCheck
    g_recHung = false;
    return !empty;
}

static wstring recFps() { return std::to_wstring(std::max(1, _wtoi(ini(L"rec", L"fps", L"60").c_str()))); }
// snimani pres Windows.Graphics.Capture
static wstring g_region;   // jen pro nahravani vybrane oblasti / okna z listy PrtScr
static wstring captureSource() {
    return L"gfxcapture=" + (g_region.empty() ? L"monitor_idx=" + ini(L"rec", L"monitor", L"0") : g_region) + L":max_framerate=" + recFps() + L",setpts=PTS-STARTPTS";
}
static wstring gameTag(HWND w);    // "Jmeno hry_", mimo hru nic (viz game.h)
static HWND g_nameTarget;          // nahravane okno; jinak rozhoduje aktivni okno
static void gameSoundTrack();       // game.h
static wstring newVideoName() {
    SYSTEMTIME t; GetLocalTime(&t);
    wchar_t out[64];
    wsprintfW(out, L"%04d-%02d-%02d_%02d-%02d-%02d.mp4", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    return videosDir() + L"\\NvTray_" + gameTag(g_nameTarget ? g_nameTarget : GetForegroundWindow()) + out;
}
// stderr pro ffmpeg: ffmpeg.log vznikne az s prvni chybou
static HANDLE ffLog() {
    SECURITY_ATTRIBUTES sa = { sizeof(sa), nullptr, TRUE };
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return nullptr;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    std::thread([rd] {
        char buf[4096]; DWORD n, w;
        HANDLE file = INVALID_HANDLE_VALUE;
        while (ReadFile(rd, buf, sizeof(buf), &n, nullptr) && n) {
            if (file == INVALID_HANDLE_VALUE)
                file = CreateFileW((g_dir + L"\\ffmpeg.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, 0, nullptr);
            WriteFile(file, buf, n, &w, nullptr);
        }
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        CloseHandle(rd);
    }).detach();
    return wr;
}

// spolecna cast prikazu (bez vystupu) pro nahravani i okamzity zaznam
static wstring ffCommand(const wstring& ff, bool replay) {
    // Posun zvuku v sekundach (zaporny = zvuk driv), vychozi hodnoty zmerene testovacim videem.
    // Delame ho filtrem: -itsoffset se ve fragmentovanem MP4 u zapornych hodnot ztraci.
    double off = _wtof(ini(replay ? L"replay" : L"rec", L"audio_offset", replay ? L"-0.40" : L"-0.27").c_str());
    wstring af = L"anull";
    if (off < 0) af = L"atrim=start=" + std::to_wstring(-off) + L",asetpts=PTS-STARTPTS";
    else if (off > 0) af = L"adelay=" + std::to_wstring((int)(off * 1000)) + L":all=1";
    g_mic = micMode();
    gameSoundTrack(); // at zvukove vlakno zacne rovnou se spravnym zdrojem
    // zvuk ma vlastni filtry, ve spolecnem s obrazem brzdil snimani
    wstring audio = L" -map 0:a -af " + af;
    if (g_mic == MIC_TRACK) // 4 kanaly z roury rozdelit na dve stereo stopy: hra a mikrofon
        audio = L" -map 0:a -map 0:a -filter:a:0 \"" + af + L",pan=stereo|c0=c0|c1=c1\" -filter:a:1 \"" + af + L",pan=stereo|c0=c2|c1=c3\""
            L" -metadata:s:a:0 handler_name=Game -metadata:s:a:1 handler_name=Microphone -disposition:a:0 default -disposition:a:1 0";
    return L"\"" + ff + L"\" -y -hide_banner -loglevel error"
        L" -f f32le -ar 48000 -ac " + (g_mic == MIC_TRACK ? L"4" : L"2") + L" -i " + PIPE +
        L" -filter_complex " + captureSource() + L"[v] -map [v]" + audio +
        L" -fps_mode cfr -r " + recFps() +
        L" -c:v av1_nvenc -preset " + ini(L"rec", L"preset", L"p1") + L" -split_encode_mode forced -rc vbr -cq " + ini(L"rec", L"cq", L"30") + L" -b:v 0"
        L" -g " + recFps() + // klicovy snimek kazdou vterinu, aby sel zacatek odriznout bez prekodovani
        L" -c:a aac -b:a 192k -movflags +frag_keyframe+empty_moov+default_base_moof";
}

static void replayKill();
// Prvni spusteni ffmpeg po zapnuti PC trva dlouho (166 MB z disku, kontrola antivirem, start NVENC).
// Proto ho chvili po startu NvTray jednou naprazdno spustime na pozadi s nizkou prioritou.
static void ffWarmUp() {
    std::thread([] {
        Sleep(5000);
        wstring ff = ffPath();
        if (ff.empty()) return;
        wstring cmd = L"\"" + ff + L"\" -hide_banner -loglevel quiet -f lavfi -i nullsrc -frames:v 1 -c:v av1_nvenc -f null -";
        STARTUPINFOW si = { sizeof(si) }; PROCESS_INFORMATION pi = {};
        if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, g_dir.c_str(), &si, &pi)) return;
        WaitForSingleObject(pi.hProcess, 60000);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }).detach();
}

static void startRecording() {
    wstring ff = ffPath();
    if (ff.empty()) { balloon(T(L"ffmpeg.exe is missing"), T(L"Click to download it."), FF_CLICK); return; }
    replayKill();
    g_recFinal = newVideoName();
    g_recTmp = g_recFinal.substr(0, g_recFinal.size() - 4) + L".part.mp4";
    g_recFps = recFps();

    if (!createAudioPipe()) return;

    wstring cmd = ffCommand(ff, false) + L" \"" + g_recTmp + L"\"";

    SECURITY_ATTRIBUTES sa = { sizeof(sa), nullptr, TRUE };
    HANDLE rd, wr;
    CreatePipe(&rd, &wr, &sa, 0);
    SetHandleInformation(wr, HANDLE_FLAG_INHERIT, 0);
    HANDLE log = ffLog();
    STARTUPINFOW si = { sizeof(si) };
    si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = rd; si.hStdOutput = log; si.hStdError = log;
    g_recCmd = cmd;
    recCountdown(3); // hned, spusteni ffmpeg muze chvili trvat
    BOOL ok = CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, g_dir.c_str(), &si, &g_ff);
    CloseHandle(rd); CloseHandle(log);
    if (!ok) { CloseHandle(wr); closeAudioPipe(); g_ff = {}; ShowWindow(g_recWnd, SW_HIDE); balloon(T(L"Recording"), T(L"Could not start ffmpeg.")); return; }
    g_ffIn = wr;
    startAudio();
    SetTimer(g_wnd, TIMER_FF, 1000, nullptr);
    g_recStart = GetTickCount64();
    SetTimer(g_wnd, TIMER_REC, 100, nullptr);
    recTick();
    trayIcon();
}

static void stopRecording() {
    DWORD w; WriteFile(g_ffIn, "q", 1, &w, nullptr);
    g_recHung = WaitForSingleObject(g_ff.hProcess, 15000) != WAIT_OBJECT_0;
    if (g_recHung) TerminateProcess(g_ff.hProcess, 1);
    if (!cleanupRecording()) balloon(T(L"Recording failed"), T(L"No video was saved, see ffmpeg.log."));
}
