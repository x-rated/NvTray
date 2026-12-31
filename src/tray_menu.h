// Nabidka u ikony a jeji prikazy.
// ---------------------------------------------------------------- menu
static void addApp() {
    wchar_t file[2048] = L"";
    OPENFILENAMEW o = { sizeof(o) };
    o.hwndOwner = g_wnd; o.lpstrFilter = T(L"Programs (*.exe)\0*.exe\0"); o.lpstrFile = file; o.nMaxFile = 2048;
    o.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&o)) return;
    for (auto& a : g_apps) if (!lstrcmpiW(a.c_str(), file)) return;
    if (g_apps.size() < 50) { g_apps.push_back(file); saveApps(); }
}

static void appCommand(int cmd) {
    int i = (cmd - CMD_APP) / 100, act = (cmd - CMD_APP) % 100;
    if (i < 0 || i >= (int)g_apps.size()) return;
    Drs d;
    bool removeApp = act == 3;
    if (!d.find(g_apps[i], !removeApp)) {
        if (!removeApp) { balloon(T(L"NVAPI error ") + std::to_wstring((int)d.st), T(L"Could not create the profile. Try running as administrator.")); return; }
    } else {
        if (act == 1) d.set(ID_SM, d.get(ID_SM) ? 0 : 1);
        if (act == 2) {
            bool on = !d.get(ID_DV);
            if (on && !d.get(ID_DV_INT)) d.set(ID_DV_INT, 50);
            if (on && !d.get(ID_DV_SAT)) d.set(ID_DV_SAT, 50);
            if (on) d.set(0x00980896 /* Game Filters Enable */, 1);
            d.set(ID_DV, on);
        }
        if (act >= 10 && act <= 20) d.set(ID_DV_INT, (act - 10) * 10);
        if (act >= 30 && act <= 40) d.set(ID_DV_SAT, (act - 30) * 10);
        if (removeApp) for (NvU32 id : { ID_SM, ID_DV, ID_DV_SAT, ID_DV_INT, (NvU32)0x00980896 }) d.remove(id);
        d.save();
        g_livePid = 0; // po navratu do hry poslat nove hodnoty
        if (d.st != NVAPI_OK) { balloon(T(L"NVAPI error ") + std::to_wstring((int)d.st), T(L"The setting was not saved. Try running as administrator.")); return; }
        if (!removeApp) {
            Drs check; // zpetne precteni z ovladace v nove relaci
            if (check.find(g_apps[i], false))
                balloon(T(L"Saved, the driver now has:"), L"Smooth Motion " + wstring(check.get(ID_SM) ? T(L"on") : T(L"off"))
                    + L", Vibrance " + (check.get(ID_DV) ? T(L"on") : T(L"off"))
                    + T(L", intensity ") + std::to_wstring(check.get(ID_DV_INT))
                    + T(L" %, saturation ") + std::to_wstring(check.get(ID_DV_SAT)) + T(L" %. Vibrance is sent when you switch to the program."));
        }
    }
    if (removeApp) { g_apps.erase(g_apps.begin() + i); saveApps(); }
}

static HMENU percentMenu(int base, NvU32 current) {
    HMENU m = CreatePopupMenu();
    for (int v = 0; v <= 10; ++v)
        AppendMenuW(m, MF_STRING | (current == (NvU32)v * 10 ? MF_CHECKED : 0), base + v, (std::to_wstring(v * 10) + L" %").c_str());
    return m;
}

// spusteni po prihlaseni do Windows: HKCU\...\Run (bez prav spravce)
static const wchar_t* RUN_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static wstring runCommand() { wchar_t exe[2048]; GetModuleFileNameW(nullptr, exe, 2048); return L"\"" + wstring(exe) + L"\""; }
static bool autostartOn() {
    wchar_t v[2100]; DWORD n = sizeof(v);
    return RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, L"NvTray", RRF_RT_REG_SZ, nullptr, v, &n) == ERROR_SUCCESS && !lstrcmpiW(v, runCommand().c_str());
}
static void setAutostart(bool on) {
    wstring c = runCommand();
    LSTATUS r = on ? RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"NvTray", REG_SZ, c.c_str(), (DWORD)((c.size() + 1) * 2))
                   : RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"NvTray");
    if (r != ERROR_SUCCESS) balloon(L"NvTray", T(L"Could not save the startup setting."));
}

static const wchar_t* STAT_KEYS[] = { L"stats_fps", L"stats_gpu", L"stats_cpu" };
static const wchar_t* STAT_NAMES[] = { L"FPS", L"GPU", L"CPU" };

#include "menu_style.h"

static void showMenu() {
    std::vector<Mon> mons = monitors();
    HMENU m = CreatePopupMenu();
    {
        Drs d;
        for (size_t i = 0; i < g_apps.size(); ++i) {
            bool has = d.find(g_apps[i], false);
            int base = CMD_APP + (int)i * 100;
            HMENU s = CreatePopupMenu();
            AppendMenuW(s, MF_STRING | (has && d.get(ID_SM) ? MF_CHECKED : 0), base + 1, L"Smooth Motion");
            AppendMenuW(s, MF_STRING | (has && d.get(ID_DV) ? MF_CHECKED : 0), base + 2, L"RTX Dynamic Vibrance");
            AppendMenuW(s, MF_POPUP, (UINT_PTR)percentMenu(base + 10, has ? d.get(ID_DV_INT) : 0), T(L"Intensity"));
            AppendMenuW(s, MF_POPUP, (UINT_PTR)percentMenu(base + 30, has ? d.get(ID_DV_SAT) : 0), T(L"Saturation"));
            AppendMenuW(s, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(s, MF_STRING, base + 3, T(L"Remove and restore defaults"));
            AppendMenuW(m, MF_POPUP, (UINT_PTR)s, PathFindFileNameW(g_apps[i].c_str()));
        }
    }
    AppendMenuW(m, MF_STRING, CMD_ADD, T(L"Add application…"));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    if (recording()) AppendMenuW(m, MF_STRING, CMD_REC, keyTab(T(L"Stop recording"), HOTKEY_REC).c_str());
    HMENU stats = CreatePopupMenu();
    AppendMenuW(stats, MF_STRING | (g_fpsOn ? 0 : MF_CHECKED), CMD_FPSOFF, T(L"Off"));
    for (int i = 0; i < 6; ++i) AppendMenuW(stats, MF_STRING | (g_fpsOn && osdPos() == i ? MF_CHECKED : 0), CMD_POS + i, T(POS_NAMES[i]));
    AppendMenuW(stats, MF_SEPARATOR, 0, nullptr);
    for (int i = 0; i < 3; ++i) AppendMenuW(stats, MF_STRING | (statOn(STAT_KEYS[i]) ? MF_CHECKED : 0), CMD_STAT + i, STAT_NAMES[i]);
    AppendMenuW(m, MF_POPUP, (UINT_PTR)stats, keyTab(T(L"Statistics"), HOTKEY_FPS).c_str());
    HMENU capture = CreatePopupMenu();
    HMENU rp = CreatePopupMenu();
    if (g_replay) {
        AppendMenuW(rp, MF_STRING, CMD_RPSAVE, keyTab(T(L"Save the last ") + std::to_wstring(replayMinutes()) + L" min", HOTKEY_SAVE).c_str());
        AppendMenuW(rp, MF_SEPARATOR, 0, nullptr);
    }
    AppendMenuW(rp, MF_STRING | (g_replay ? 0 : MF_CHECKED), CMD_RPOFF, T(L"Off"));
    const int lens[] = { 1, 5, 10 };
    for (int i = 0; i < 3; ++i) AppendMenuW(rp, MF_STRING | (g_replay && replayMinutes() == lens[i] ? MF_CHECKED : 0), CMD_RPLEN + i, (std::to_wstring(lens[i]) + L" min").c_str());
    AppendMenuW(capture, MF_POPUP, (UINT_PTR)rp, keyTab(T(L"Instant replay"), HOTKEY_SAVE).c_str());
    HMENU mic = CreatePopupMenu();
    const wchar_t* micNames[] = { T(L"Off"), T(L"Mix with game sound"), T(L"Separate track") };
    for (int i = 0; i < 3; ++i) AppendMenuW(mic, MF_STRING | (micMode() == i ? MF_CHECKED : 0), CMD_MIC + i, micNames[i]);
    AppendMenuW(capture, MF_POPUP, (UINT_PTR)mic, T(L"Microphone"));
    HMENU sound = CreatePopupMenu();
    AppendMenuW(sound, MF_STRING | (gameSoundOnly() ? 0 : MF_CHECKED), CMD_SOUND, T(L"All system sound"));
    AppendMenuW(sound, MF_STRING | (gameSoundOnly() ? MF_CHECKED : 0), CMD_SOUND + 1, T(L"Game only"));
    AppendMenuW(capture, MF_POPUP, (UINT_PTR)sound, T(L"Recorded sound"));
    AppendMenuW(capture, MF_SEPARATOR, 0, nullptr);
    HMENU copy = CreatePopupMenu();
    AppendMenuW(copy, MF_STRING | (copyScreenshots() ? MF_CHECKED : 0), CMD_COPYSHOT, T(L"Screenshots"));
    AppendMenuW(copy, MF_STRING | (copyVideos() ? MF_CHECKED : 0), CMD_COPYVIDEO, T(L"Videos"));
    AppendMenuW(capture, MF_POPUP, (UINT_PTR)copy, T(L"Copy to clipboard"));
    AppendMenuW(capture, MF_STRING | (captureOverlay() ? MF_CHECKED : 0), CMD_CAPOSD, T(L"Overlay in screenshots and videos"));
    AppendMenuW(m, MF_POPUP, (UINT_PTR)capture, T(L"Screenshots and recording"));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    // nabidka stazeni jen kdyz je co stahovat, ve vlastni skupince nad Nastavenim
    if (!g_newVer.empty()) {
        AppendMenuW(m, MF_STRING, CMD_NEWDRV, (T(L"Download new driver ") + g_newVer).c_str());
        SetMenuDefaultItem(m, CMD_NEWDRV, FALSE); // tucne
    }
    if (!g_appVer.empty()) AppendMenuW(m, MF_STRING, CMD_NEWAPP, (T(L"Download NvTray ") + g_appVer).c_str());
    bool loading = g_ffBusy;
    if (loading) AppendMenuW(m, MF_STRING, CMD_FFMPEG, (T(L"Downloading ffmpeg… ") + std::to_wstring(g_ffPercent) + L" %").c_str());
    else if (!g_ffVer.empty()) AppendMenuW(m, MF_STRING, CMD_FFMPEG, (T(L"Download ffmpeg ") + g_ffVer).c_str());
    if (!g_newVer.empty() || !g_appVer.empty() || loading || !g_ffVer.empty()) AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    HMENU settings = CreatePopupMenu();
    HMENU colors = CreatePopupMenu();
    for (size_t i = 0; i < mons.size() && i < 16; ++i) {
        int cur = monitorBpc(mons[i].id);
        HMENU sub = CreatePopupMenu();
        AppendMenuW(sub, MF_STRING | (cur == 8 ? MF_CHECKED : 0), CMD_BPC + i * 2, L"RGB 8 bit");
        AppendMenuW(sub, MF_STRING | (cur == 10 ? MF_CHECKED : 0), CMD_BPC + i * 2 + 1, L"RGB 10 bit");
        AppendMenuW(colors, MF_POPUP, (UINT_PTR)sub, mons[i].name.c_str());
    }
    AppendMenuW(settings, MF_STRING | (autostartOn() ? MF_CHECKED : 0), CMD_AUTOSTART, T(L"Start with Windows"));
    AppendMenuW(settings, MF_POPUP, (UINT_PTR)colors, T(L"Monitor colors"));
    AppendMenuW(settings, MF_STRING | (gpuMaxOn() ? MF_CHECKED : 0), CMD_GPUMAX, T(L"Maximum GPU limits"));
    AppendMenuW(settings, MF_STRING | (ocOn() ? MF_CHECKED : 0), CMD_OC, T(L"Automatic OC"));
    AppendMenuW(settings, MF_STRING, CMD_UPDATE, T(L"Check for updates"));
    AppendMenuW(m, MF_POPUP, (UINT_PTR)settings, T(L"Settings"));
    AppendMenuW(m, MF_STRING, CMD_ABOUT, T(L"About"));
    AppendMenuW(m, MF_STRING, CMD_EXIT, T(L"Exit"));
    POINT pt; GetCursorPos(&pt);
    SetForegroundWindow(g_wnd);
    UINT style = menuStyle(m);
    // Windows po kliknuti necha polozku "dohasnout"; s nasim pruhlednym pozadim je pri tom cerna.
    // Po dobu nabidky efekt vypneme (jen pro bezici relaci, nic se neuklada) a hned vratime.
    BOOL fade = FALSE;
    SystemParametersInfoW(SPI_GETSELECTIONFADE, 0, &fade, 0);
    if (fade) SystemParametersInfoW(SPI_SETSELECTIONFADE, 0, (PVOID)FALSE, 0);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | style, pt.x, pt.y, 0, g_wnd, nullptr);
    DestroyMenu(m);
    if (fade) SystemParametersInfoW(SPI_SETSELECTIONFADE, 0, (PVOID)TRUE, 0);
    menuStyleEnd();
    if (cmd == CMD_ADD) addApp();
    else if (cmd == CMD_REC) recording() ? stopRecording() : startRecording();
    else if (cmd == CMD_RPOFF) { if (g_replay) replayOff(); }
    else if (cmd == CMD_RPSAVE) replaySave();
    else if (cmd == CMD_AUTOSTART) setAutostart(!autostartOn());
    else if (cmd == CMD_OC) ocStart();
    else if (cmd == CMD_GPUMAX) { bool on = !gpuMaxOn(); iniSet(L"gpu", L"maxlimits", on ? L"1" : L"0"); gpuMaxApply(on, true); }
    else if (cmd >= CMD_RPLEN && cmd < CMD_RPLEN + 3) {
        const int v[] = { 1, 5, 10 };
        bool same = g_replay && replayMinutes() == v[cmd - CMD_RPLEN];
        iniSet(L"replay", L"min", std::to_wstring(v[cmd - CMD_RPLEN]).c_str());
        if (!g_replay) replayOn();
        else if (!same && !recording()) { replayKill(); replayCheck(); } // nova delka = buffer od zacatku
    }
    else if (cmd == CMD_FPSOFF) {
        if (g_fpsOn) fpsDisable();
        iniSet(L"overlay", L"fps", L"0");
    }
    else if (cmd >= CMD_POS && cmd < CMD_POS + 6) {
        iniSet(L"overlay", L"pos", std::to_wstring(cmd - CMD_POS).c_str());
        if (!g_fpsOn) fpsEnable();
    }
    else if (cmd >= CMD_STAT && cmd < CMD_STAT + 3) {
        const wchar_t* key = STAT_KEYS[cmd - CMD_STAT];
        // vypnute statistiky kliknuti zapne i s vybranou polozkou
        iniSet(L"overlay", key, g_fpsOn && statOn(key) ? L"0" : L"1");
        if (!g_fpsOn) fpsEnable();
    }
    else if (cmd >= CMD_BPC && cmd < CMD_BPC + 32 && (size_t)(cmd - CMD_BPC) / 2 < mons.size())
        setMonitorBpc(mons[(cmd - CMD_BPC) / 2].id, (cmd - CMD_BPC) % 2 ? 10 : 8);
    else if (cmd == CMD_NEWDRV) ShellExecuteW(nullptr, L"open", g_newUrl.c_str(), nullptr, nullptr, SW_SHOW);
    else if (cmd == CMD_ABOUT) showAbout();
    else if (cmd == CMD_FFMPEG) ffAskDownload();
    else if (cmd == CMD_UPDATE) { g_manual = {}; checkDriver(true); checkUpdate(true); checkFfmpeg(true); }
    else if (cmd == CMD_NEWAPP) ShellExecuteW(nullptr, L"open", RELEASES_PAGE, nullptr, nullptr, SW_SHOW);
    else if (cmd >= CMD_SOUND && cmd < CMD_SOUND + 2) { iniSet(L"rec", L"sound", cmd == CMD_SOUND ? L"all" : L"game"); gameSoundTrack(); }
    else if (cmd == CMD_CAPOSD) { iniSet(L"shot", L"overlay", captureOverlay() ? L"0" : L"1"); applyCapture(); }
    else if (cmd == CMD_COPYSHOT) iniSet(L"copy", L"screenshots", copyScreenshots() ? L"0" : L"1");
    else if (cmd == CMD_COPYVIDEO) iniSet(L"copy", L"videos", copyVideos() ? L"0" : L"1");
    else if (cmd >= CMD_MIC && cmd < CMD_MIC + 3) {
        iniSet(L"rec", L"mic", std::to_wstring(cmd - CMD_MIC).c_str());
        // okamzity zaznam se spusti znovu s novou volbou; bezici nahravka dobehne po staru
        if (g_replay && !recording() && micMode() != g_mic) { replayKill(); replayCheck(); }
    }
    else if (cmd == CMD_EXIT) DestroyWindow(g_wnd);
    else if (cmd >= CMD_APP) appCommand(cmd);
}
