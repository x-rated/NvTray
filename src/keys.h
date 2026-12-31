// Klavesove zkratky z NvTray.ini, sekce [keys]. Prazdna hodnota zkratku vypne.
struct Shortcut { const wchar_t* name; const wchar_t* def; UINT mods, vk; wstring label; };
static Shortcut g_keys[] = { // poradi odpovida HOTKEY_* (od 1)
    { L"record", L"Alt+F9", 0, 0, L"" }, { L"replay", L"Alt+F10", 0, 0, L"" }, { L"fps", L"Alt+R", 0, 0, L"" },
    { L"screenshot", L"Alt+F1", 0, 0, L"" }, { L"snip", L"PrtScr", 0, 0, L"" } };
static const struct { const wchar_t* name; UINT vk; } KEY_NAMES[] = {
    { L"PrtScr", VK_SNAPSHOT }, { L"Pause", VK_PAUSE }, { L"ScrollLock", VK_SCROLL }, { L"Insert", VK_INSERT }, { L"Delete", VK_DELETE },
    { L"Home", VK_HOME }, { L"End", VK_END }, { L"PageUp", VK_PRIOR }, { L"PageDown", VK_NEXT }, { L"Space", VK_SPACE } };

// "Ctrl+Shift+F5" -> modifikatory, klavesa a sjednoceny popisek
static bool keyParse(const wstring& text, Shortcut& k) {
    UINT mods = 0, vk = 0;
    wstring key;
    size_t a = 0;
    for (;;) {
        size_t b = text.find(L'+', a);
        wstring part = text.substr(a, b == wstring::npos ? wstring::npos : b - a);
        part.erase(0, part.find_first_not_of(L' '));
        part.erase(part.find_last_not_of(L' ') + 1);
        auto is = [&](const wchar_t* s) { return !lstrcmpiW(part.c_str(), s); };
        if (b != wstring::npos) {
            if (is(L"Ctrl")) mods |= MOD_CONTROL;
            else if (is(L"Alt")) mods |= MOD_ALT;
            else if (is(L"Shift")) mods |= MOD_SHIFT;
            else if (is(L"Win")) mods |= MOD_WIN;
            else return false;
            a = b + 1;
            continue;
        }
        for (auto& n : KEY_NAMES) if (is(n.name)) { vk = n.vk; key = n.name; }
        if (!vk && part.size() == 1 && iswalnum(part[0]) && part[0] < 128) { vk = towupper(part[0]); key = wstring(1, (wchar_t)vk); }
        if (!vk && part.size() >= 2 && towupper(part[0]) == L'F') {
            int f = _wtoi(part.c_str() + 1);
            if (f >= 1 && f <= 24) { vk = VK_F1 + f - 1; key = L"F" + std::to_wstring(f); }
        }
        break;
    }
    // pismeno nebo cislice bez Ctrl/Alt/Win by sebraly bezne psani
    if (!vk || (vk < 128 && (iswalnum((wint_t)vk) || vk == VK_SPACE) && vk >= 32 && !(vk >= VK_PRIOR && vk <= VK_DELETE) && !(mods & (MOD_CONTROL | MOD_ALT | MOD_WIN)))) return false;
    k.mods = mods; k.vk = vk;
    k.label = wstring(mods & MOD_WIN ? L"Win+" : L"") + (mods & MOD_CONTROL ? L"Ctrl+" : L"") + (mods & MOD_ALT ? L"Alt+" : L"") + (mods & MOD_SHIFT ? L"Shift+" : L"") + key;
    return true;
}

// nacte zkratky; chybejici radky doplni do ini, at je videt, co se da menit. Vraci seznam spatne zapsanych.
static wstring keysLoad() {
    wstring bad;
    for (auto& k : g_keys) {
        wstring v = ini(L"keys", k.name, L"?");
        if (v == L"?") { v = k.def; iniSet(L"keys", k.name, k.def); }
        if (v.empty()) { k.vk = 0; k.label.clear(); }
        else if (!keyParse(v, k)) { bad += (bad.empty() ? L"" : L", ") + v; keyParse(k.def, k); }
    }
    return bad;
}
static const wstring& keyLabel(int hotkey) { return g_keys[hotkey - 1].label; }
// text s prilepenou zkratkou; vypnuta zkratka = nic
static wstring keyTab(const wstring& text, int hotkey) { return keyLabel(hotkey).empty() ? text : text + L"\t" + keyLabel(hotkey); }
static wstring keyParen(const wstring& text, int hotkey) { return keyLabel(hotkey).empty() ? text : text + L" (" + keyLabel(hotkey) + L")"; }
// Windows zkratku nepreda obycejnemu programu, kdyz je aktivni okno spravce (Spravce uloh...). Proto je, pokud bezi
// pomocnik se zvysenymi pravy (helper.h), registruje on a NvTray jen posila WM_HOTKEY. Domluva pres sdilenou pamet.
static const wchar_t* KEYS_MAP = L"Local\\NvTrayKeys";
static const wchar_t* KEYS_EVENT = L"Local\\NvTrayKeysEvent";
struct KeyShare { HWND wnd; DWORD want, gen, done, ok; ULONGLONG alive; struct { UINT mods, vk; } key[5];
    DWORD gpuWant, gpuGen, gpuDone; GpuLimits gpu; }; // limity grafiky (gpulimits.h)
static KeyShare* g_share;
static HANDLE g_shareEvent;
static DWORD g_wanted;   // bity zkratek, ktere maji byt zaregistrovane
static bool g_viaHelper; // registruje je pomocnik
static bool g_keyOk[5];  // zkratka je opravdu nase (nedrzi ji jiny program)

// pomocnikovi jen kombinace, ktere nejdou zneuzit k odposlechu psani v oknech spravce
static bool keyElevatable(UINT mods, UINT vk) {
    return (mods & (MOD_CONTROL | MOD_ALT | MOD_WIN)) || (vk >= VK_F1 && vk <= VK_F24) || vk == VK_SNAPSHOT;
}
static bool keyLocal(int hotkey) {
    const Shortcut& k = g_keys[hotkey - 1];
    return !k.vk || RegisterHotKey(g_wnd, hotkey, k.mods | MOD_NOREPEAT, k.vk);
}
// preda pomocnikovi aktualni seznam a pocka na vysledek; false = neodpovida
static bool keysPush() {
    for (int i = 0; i < 5; ++i) g_share->key[i] = { g_keys[i].mods, g_keys[i].vk };
    g_share->wnd = g_wnd; g_share->want = g_wanted;
    DWORD gen = ++g_share->gen;
    SetEvent(g_shareEvent);
    for (int i = 0; i < 50 && g_share->done != gen; ++i) Sleep(10);
    return g_share->done == gen;
}
static void keysShareOpen() {
    HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(KeyShare), KEYS_MAP);
    g_share = map ? (KeyShare*)MapViewOfFile(map, FILE_MAP_WRITE, 0, 0, sizeof(KeyShare)) : nullptr;
    g_shareEvent = CreateEventW(nullptr, FALSE, FALSE, KEYS_EVENT);
}
// false = zkratku uz pouziva nekdo jiny
static bool keyRegister(int hotkey) {
    const Shortcut& k = g_keys[hotkey - 1];
    DWORD bit = 1u << (hotkey - 1);
    g_wanted |= bit;
    bool ok = g_viaHelper && keysPush() ? (keyElevatable(k.mods, k.vk) ? !k.vk || (g_share->ok & bit) : keyLocal(hotkey)) : keyLocal(hotkey);
    g_keyOk[hotkey - 1] = ok && k.vk;
    return ok;
}
static void keyUnregister(int hotkey) {
    g_wanted &= ~(1u << (hotkey - 1));
    UnregisterHotKey(g_wnd, hotkey);
    if (g_viaHelper) keysPush();
}
// kdyz se pomocnik objevi (nebo zmizi), prevezme zkratky (nebo se vrati sem)
static void keysHandover() {
    bool alive = g_share && g_share->alive && GetTickCount64() - g_share->alive < 4000;
    if (alive == g_viaHelper) return;
    g_viaHelper = alive;
    DWORD wanted = g_wanted;
    for (int id = 1; id <= 5; ++id) UnregisterHotKey(g_wnd, id);
    for (int id = 1; id <= 5; ++id) if (wanted & (1u << (id - 1))) keyRegister(id);
}
