// Hlavicky, preklad, ID zprav a prikazu, globalni stav.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commdlg.h>
#include <shlwapi.h>
#include <winhttp.h>
#include <sddl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <dxgi.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <pdh.h>
#include <winioctl.h>
#include <objbase.h>  // s WIN32_LEAN_AND_MEAN je nutne uvest zvlast
#include <wincodec.h>
#include <wincrypt.h>
#include <lmcons.h>
#include <lmaccess.h>
#include <algorithm>
#include <math.h>
#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <evntrace.h>
#include <evntcons.h>
#include <string>
#include <unordered_map>
#include <thread>
#include <vector>
#include "version.h"
#undef small // Windows SDK (rpcndr.h) ma "#define small char"
#include "sal_shim.h"
#include "nvapi.h"

using std::wstring;

#include "lang.h"       // preklady: T(L"anglicky text")

static int dp(int v) { return MulDiv(v, GetDpiForSystem(), 96); } // body pri 100 % -> pixely
const DWORD CAPTURE_HIDDEN = 0x11; // WDA_EXCLUDEFROMCAPTURE: okno neni na snimcich ani ve videu
static const NvU32 ID_SM = 0xB0D384C0, ID_DV = 0x00980880, ID_DV_SAT = 0x00ABAB13, ID_DV_INT = 0x00ABAB22;
enum { WM_TRAY = WM_APP + 1, WM_DRIVER, WM_SAVED, WM_SHOTFAIL, WM_MICFAIL, WM_OCR, WM_UPDATE, WM_GAMESOUNDFAIL, WM_FFREADY };
enum { HOTKEY_REC = 1, HOTKEY_SAVE, HOTKEY_FPS, HOTKEY_SHOT, HOTKEY_SNIP };
enum { TIMER_FF = 1, TIMER_DRV, TIMER_LIVE, TIMER_OSD, TIMER_REC, TIMER_DELAY, TIMER_GPU, TIMER_OC };
enum { CMD_ADD = 1, CMD_REC, CMD_EXIT, CMD_NEWDRV, CMD_AUTOSTART, CMD_RPSAVE, CMD_RPOFF, CMD_RPLEN = 20, CMD_FPSOFF = 30, CMD_POS = 31, CMD_ABOUT = 42, CMD_CAPOSD = 43, CMD_COPYSHOT = 44, CMD_COPYVIDEO = 45, CMD_MIC = 46 /* 46-48 */, CMD_SOUND = 50 /* 50-51 */, CMD_STAT = 55 /* 55-57 */, CMD_UPDATE = 53, CMD_NEWAPP = 54, CMD_FFMPEG = 58, CMD_GPUMAX = 59, CMD_OC = 60, CMD_BPC = 100, CMD_APP = 1000 }; // CMD_APP + index*100 + akce

// co se ulozilo (WM_SAVED nese SavedMsg*)
enum { SAVED_REC, SAVED_REPLAY, SAVED_SHOT };
struct SavedMsg { int kind; std::wstring path; bool noSound; };

static HWND g_wnd;
// kind = SAVED_*; hlasi se hlavnimu oknu, at soubor otevre klik na oznameni
static void postSaved(int kind, const wstring& path, bool noSound) {
    SavedMsg* m = new SavedMsg{ kind, path, noSound };
    if (!PostMessageW(g_wnd, WM_SAVED, 0, (LPARAM)m)) delete m;
}
static wstring g_dir, g_ini, g_balloonUrl;
static std::vector<wstring> g_apps;
static DWORD g_livePid; // proces, do ktereho uz je Vibrance poslana (0 = poslat znovu)
