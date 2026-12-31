// NvTray - prenosna tray utilita: Smooth Motion / RTX Dynamic Vibrance, AV1 nahravani, hlidani ovladace.
// Jediny prekladany soubor; moduly se vkladaji v poradi zavislosti (kazdy vidi jen ty nad sebou).
#include "common.h"
#include "nvapi_drs.h"
#include "settings.h"
#include "ffpath.h"     // kde je ffmpeg
#include "gpulimits.h"  // limity grafiky na maximum
#include "ocscan.h"     // automaticky OC (bezi v pomocnikovi)
#include "keys.h"       // klavesove zkratky z ini
#include "mix.h"        // michani mikrofonu
#include "rec_io.h"
#include "draw.h"
#include "names.h"      // jmeno hry do nazvu souboru
#include "record.h"     // + rec_overlay.h: odpocet a indikator REC
#include "replay.h"     // okamzity zaznam

static void trayIcon() {
    bool rec = recording();
    g_nid.uFlags = NIF_ICON | NIF_TIP;
    g_nid.hIcon = appIcon(rec ? 2 : g_replay ? 3 : g_rpError ? 4 : 1);
    lstrcpynW(g_nid.szTip, rec ? keyParen(T(L"NvTray - RECORDING"), HOTKEY_REC).c_str() : g_replay ? keyParen(T(L"NvTray - instant replay"), HOTKEY_SAVE).c_str()
        : g_rpError ? T(L"NvTray - instant replay failed, see ffmpeg.log") : L"NvTray", 128);
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}
#include "vercmp.h"
#include "driver.h"
struct ManualCheck { int done; wstring text, url; }; // vsechny odpovedi v jednom oznameni
static ManualCheck g_manual;
static void manualResult(const wstring& title, const wstring& text, const wstring& url);
#include "update.h"     // nova verze na GitHubu
#include "vibrance.h"
#include "temp.h"       // teplota a spotreba CPU
#include "helper.h"     // pomocnik se zvysenymi pravy (zkratky, teplota CPU)
#include "stats.h"      // vytizeni CPU/GPU
#include "fps.h"        // mereni a ukazatel FPS
#include "color.h"      // barevna hloubka monitoru
#include "game.h"       // rozpoznani hry a jeji jmeno
#include "notify.h"     // schranka a oznameni o ulozeni
#include "shot.h"       // screenshot do AVIF
#include "dialog.h"     // zpravy a potvrzeni (tmavy rezim)
#include "ocr.h"        // text z obrazku
#include "snip.h"       // vyrez na PrtScr
#include "about.h"      // okno O aplikaci
#include "ffupdate.h"   // verze a stazeni ffmpeg

static bool g_fpsOn;
static const wchar_t* POS_NAMES[6] = { L"Top left", L"Top center", L"Top right", L"Bottom left", L"Bottom center", L"Bottom right" }; // prekladaji se az v nabidce
static HANDLE g_mutex;

#include "setup.h"
#include "gpumax.h"
#include "ocui.h"
#include "tray_menu.h"

// nacte zkratky z ini a zaregistruje je; pri opakovanem volani jen kdyz se opravdu zmenily
static void keysApply() {
    static wstring current;
    Shortcut old[5];
    std::copy(std::begin(g_keys), std::end(g_keys), old);
    wstring bad = keysLoad(), now = bad;
    for (auto& k : g_keys) now += L"|" + k.label;
    if (now == current) return;
    bool first = current.empty();
    current = now;
    if (!bad.empty()) balloon(T(L"Invalid shortcut in NvTray.ini"), bad + T(L" - using the default."));
    if (!first) for (int id = 1; id <= 5; ++id) keyUnregister(id);
    for (int id : { HOTKEY_REC, HOTKEY_SHOT, HOTKEY_FPS })
        if (!keyRegister(id)) balloon(L"NvTray", T(L"Another program already uses ") + keyLabel(id) + L".");
    if (!keyRegister(HOTKEY_SNIP))
        balloon(T(L"Snip"), g_keys[HOTKEY_SNIP - 1].vk == VK_SNAPSHOT
            ? T(L"PrtScr is taken. Turn off the Print screen key for screen capture in Settings > Accessibility > Keyboard and restart NvTray.")
            : T(L"Another program already uses ") + keyLabel(HOTKEY_SNIP) + L".");
    if (!first && g_replay) keyRegister(HOTKEY_SAVE); // jinak ji registruje az zapnuti okamziteho zaznamu
    if (!first) trayIcon(); // popisek u ikony obsahuje zkratku
}

// po rucni uprave ini se zmeny projevi bez restartu (kontrola jen data souboru)
static void iniReload(bool& busy) {
    static FILETIME seen;
    WIN32_FILE_ATTRIBUTE_DATA info;
    if (!GetFileAttributesExW(g_ini.c_str(), GetFileExInfoStandard, &info) || !CompareFileTime(&info.ftLastWriteTime, &seen)) return;
    seen = info.ftLastWriteTime;
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, g_ini.c_str()); // zahodit mezipamet Windows
    int lang = g_lang;
    langSet(ini(L"general", L"language", L"auto"));
    keysApply();
    if (g_lang != lang) trayIcon();
    g_apps.clear(); loadApps();
    applyCapture();
    if (replayRunning() && micMode() != g_mic) replayKill(); // replayCheck ho spusti s novou volbou
    bool fps = ini(L"overlay", L"fps", L"0") == L"1";
    if (fps != g_fpsOn && !busy) { busy = true; if (fps) fpsEnable(); else fpsDisable(); busy = false; }
}

static void manualResult(const wstring& title, const wstring& text, const wstring& url) {
    // u nove verze je dulezite, co vyslo (nadpis), jinak staci text
    wstring line = url.empty() ? text : title;
    g_manual.text += (g_manual.text.empty() ? L"" : L"\n") + line;
    if (g_manual.url.empty() || g_manual.url == FF_CLICK) g_manual.url = url.empty() ? g_manual.url : url; // odkaz na web ma prednost, ffmpeg je i v menu
    if (++g_manual.done == 3) { balloon(T(L"Update"), g_manual.text, g_manual.url); g_manual = {}; }
}

static LRESULT CALLBACK proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    static const UINT taskbar = RegisterWindowMessageW(L"TaskbarCreated");
    static bool busy = false;
    static DriverMsg* later; // oznameni o ovladaci odlozene po dobu hry
    static UpdateMsg* laterApp; // totez pro novou verzi NvTray
    static UpdateMsg* laterFf;  // a ffmpeg
    switch (msg) {
    case WM_MEASUREITEM:
        if (((MEASUREITEMSTRUCT*)lp)->CtlType != ODT_MENU) break;
        menuMeasure((MEASUREITEMSTRUCT*)lp); return TRUE;
    case WM_DRAWITEM:
        if (((DRAWITEMSTRUCT*)lp)->CtlType != ODT_MENU) break;
        menuDraw((DRAWITEMSTRUCT*)lp); return TRUE;
    case WM_TRAY:
        if ((LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_LBUTTONUP) && !busy) { busy = true; showMenu(); busy = false; }
        else if (LOWORD(lp) == NIN_BALLOONUSERCLICK && g_balloonUrl == FF_CLICK) ffAskDownload();
        else if (LOWORD(lp) == NIN_BALLOONUSERCLICK && !g_balloonUrl.empty()) ShellExecuteW(nullptr, L"open", g_balloonUrl.c_str(), nullptr, nullptr, SW_SHOW);
        return 0;
    case WM_HOTKEY:
        if (wp == HOTKEY_SAVE) replaySave();
        else if (wp == HOTKEY_SHOT) screenshot();
        else if (wp == HOTKEY_SNIP) snipStart();
        else if (wp == HOTKEY_FPS) {
            if (g_fpsOn) { fpsDisable(); iniSet(L"overlay", L"fps", L"0"); }
            else if (!busy) { busy = true; fpsEnable(); busy = false; }
        }
        else recording() ? stopRecording() : startRecording();
        return 0;
    case WM_OCR:
        balloon(T(L"Text from image"),
            wp == 0 ? T(L"The text is in the clipboard.")
            : wp == 2 ? T(L"No text found in the area.")
            : wp == 3 ? T(L"Windows has no text recognition for your language.")
            : T(L"Text recognition failed."));
        return 0;
    case WM_MICFAIL:
        balloon(T(L"Microphone"), T(L"Could not open the microphone, recording without it. Check the device and Windows privacy settings."));
        return 0;
    case WM_SHOTFAIL:
        balloon(T(L"Screenshot"), T(L"Could not save the screenshot, see ffmpeg.log."));
        return 0;
    case WM_SAVED: {
        SavedMsg* m = (SavedMsg*)lp;
        fileSaved(m->kind, m->path, m->noSound);
        delete m; return 0;
    }
    case WM_UPDATE: {
        UpdateMsg* u = (UpdateMsg*)lp;
        if (u->now) { progressClose(); balloon(u->title, u->text, u->url); delete u; return 0; }
        if (!u->version.empty()) (u->ff ? g_ffVer : g_appVer) = u->version;
        if (u->manual) manualResult(u->title, u->text, u->url);
        else if (!u->title.empty()) {
            UpdateMsg*& later2 = u->ff ? laterFf : laterApp;
            if (inGame()) { delete later2; later2 = u; return 0; }
            balloon(u->title, u->text, u->url);
        }
        delete u; return 0;
    }
    case WM_FFREADY:
        progressClose();
        if (g_ffCancel) { ffCleanup(); g_ffVerified = false; g_ffBusy = false; return 0; }
        ffInstall();
        if (g_ffBusy) balloon(L"ffmpeg", T(L"The new ffmpeg will be used after recording ends."));
        return 0;
    case WM_GAMESOUNDFAIL:
        balloon(T(L"Recorded sound"), T(L"Could not capture the game sound, recording everything instead."));
        return 0;
    case WM_DRIVER: {
        DriverMsg* d = (DriverMsg*)lp;
        if (!d->version.empty()) { g_newVer = d->version; g_newUrl = d->download; }
        if (d->manual) manualResult(d->title, d->text, d->url);
        else if (!d->title.empty()) {
            if (inGame()) { delete later; later = d; return 0; } // behem hry nerusit, ukaze se po ni
            balloon(d->title, d->text, d->url);
        }
        delete d; return 0;
    }
    case WM_POWERBROADCAST:  // po uspani a po zmene ovladace se limity vraci na vychozi
    case WM_DISPLAYCHANGE:
        if (msg == WM_DISPLAYCHANGE || wp == PBT_APMRESUMEAUTOMATIC) SetTimer(w, TIMER_GPU, 5000, nullptr);
        break;
    case WM_TIMER:
        if (wp == TIMER_GPU) { KillTimer(w, TIMER_GPU); if (gpuMaxOn()) gpuMaxApply(true, false); }
        else if (wp == TIMER_OC) ocTick();
        else if (wp == TIMER_DRV) { checkDriver(false); checkUpdate(false); checkFfmpeg(false); }
        else if (wp == TIMER_LIVE) {
            if (!busy) iniReload(busy);
            liveApply();
            keysHandover();
            gameSoundTrack();
            for (UpdateMsg** u : { &laterApp, &laterFf })
                if (*u && !inGame()) { balloon((*u)->title, (*u)->text, (*u)->url); delete *u; *u = nullptr; break; }
            ffInstall();
            if (later && !inGame()) { balloon(later->title, later->text, later->url); delete later; later = nullptr; }
        }
        else if (wp == TIMER_DELAY) snipDelayTick();
        else if (wp == TIMER_OSD) osdTick();
        else if (wp == TIMER_REC) recTick();
        else if (recording() && WaitForSingleObject(g_ff.hProcess, 0) == WAIT_OBJECT_0) { cleanupRecording(false); balloon(T(L"Recording ended"), T(L"See ffmpeg.log for the reason.")); }
        else replayCheck();
        return 0;
    case WM_ENDSESSION: if (wp) { g_replay = false; if (recording()) stopRecording(); } return 0;
    case WM_DESTROY:
        for (int id = 1; id <= 5; ++id) keyUnregister(id); // pomocnik je pusti hned, ne az si vsimne konce
        replayOff();
        if (recording()) stopRecording();
        fpsDisable();
        if (g_remux.joinable()) g_remux.join();
        Shell_NotifyIconW(NIM_DELETE, &g_nid); PostQuitMessage(0); return 0;
    }
    if (msg == taskbar) { g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP; Shell_NotifyIconW(NIM_ADD, &g_nid); trayIcon(); return 0; }
    return DefWindowProcW(w, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR args, int) {
    if (!lstrcmpW(args, L"--helper")) return helperMain();
    g_mutex = CreateMutexW(nullptr, TRUE, L"NvTraySingle");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    SetProcessDPIAware();
    wchar_t path[2048]; GetModuleFileNameW(nullptr, path, 2048); PathRemoveFileSpecW(path);
    g_dir = path; g_ini = g_dir + L"\\NvTray.ini";
    langSet(ini(L"general", L"language", L"auto"));
    DeleteFileW((g_dir + L"\\ffmpeg.log").c_str());
    if (!nvInit()) { dialogShow(L"NvTray", T(L"NVAPI is not available (NVIDIA driver missing?)."), false); return 1; }
    loadApps();
    // bezime s pravy spravce po potvrzeni dialogu
    bool setupFailed = false;
    if (!wcsncmp(args, L"--setup S-1-", 12) && !wcschr(args + 8, L'\'')) {
        addToPerfGroup(args + 8);
        if (!helperInstalled()) setupFailed = !installHelper(args + 8);
    }

    notifyIdentity(); // pred ikonkou v liste
    WNDCLASSW wc = {}; wc.lpfnWndProc = proc; wc.hInstance = inst; wc.lpszClassName = L"NvTray";
    RegisterClassW(&wc);
    g_wnd = CreateWindowExW(0, L"NvTray", L"NvTray", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
    g_nid.cbSize = sizeof(g_nid); g_nid.hWnd = g_wnd; g_nid.uID = 1; g_nid.uCallbackMessage = WM_TRAY;
    g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP; g_nid.hIcon = appIcon(1);
    lstrcpyW(g_nid.szTip, L"NvTray");
    Shell_NotifyIconW(NIM_ADD, &g_nid);
    pathsDefaults();
    if (ini(L"general", L"language", L"").empty()) iniSet(L"general", L"language", L"auto");
    if (ini(L"rec", L"mic_volume", L"").empty()) iniSet(L"rec", L"mic_volume", MIC_VOLUME); // at je v ini videt
    ffCleanup(); // zbytky po preruseném stahovani
    keysShareOpen();
    keysApply();
    if (ini(L"gpu", L"maxlimits", L"").empty()) iniSet(L"gpu", L"maxlimits", L"1"); // at je v ini videt
    if (gpuMaxOn()) gpuMaxApply(true, false); // vypnuto = na limity se nesaha
    SetTimer(g_wnd, TIMER_DRV, 6 * 60 * 60 * 1000, nullptr);
    SetTimer(g_wnd, TIMER_LIVE, 3000, nullptr);

    osdCreate(inst);
    recCreate(inst);
    applyCapture();
    if (setupFailed) balloon(L"NvTray", T(L"Could not set up the helper."));
    iniFormat();
    ffWarmUp();
    if (ini(L"overlay", L"fps", L"0") == L"1") fpsEnable();
    if (IsWindow(g_wnd) && !*args) startupSetup();
    if (IsWindow(g_wnd)) startHelper();
    // az po pripadnem restartu jako spravce, at upozorneni neposlou obe instance
    if (IsWindow(g_wnd)) { checkDriver(false); checkUpdate(false); checkFfmpeg(false); }

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}
