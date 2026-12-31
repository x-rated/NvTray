// Pomocnik se zvysenymi pravy: kopie NvTray.exe s parametrem --helper ve slozce zapisovatelne jen spravcem,
// spoustena naplanovanou ulohou bez dotazu. Chyta zkratky (i nad okny spravce, viz keys.h), cte teplotu CPU
// a nastavuje limity grafiky.
// Bezi jen dokud bezi NvTray. Ve slozce je jen tenhle jeden soubor.
static const wchar_t* HELPER_TASK = L"NvTrayHelper";
static const wchar_t* HELPER_EXE = L"NvTrayHelper.exe";

static wstring helperDir() { return systemDir(FOLDERID_ProgramData) + L"\\NvTray"; }
static wstring systemExe(const wchar_t* name) {
    wchar_t dir[MAX_PATH]; GetSystemDirectoryW(dir, MAX_PATH);
    return wstring(dir) + L"\\" + name;
}
static bool runHidden(const wstring& exe, const wstring& args, bool wait) {
    wstring cmd = L"\"" + exe + L"\" " + args;
    STARTUPINFOW si = { sizeof(si) }; PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return false;
    DWORD code = 0;
    if (wait) { WaitForSingleObject(pi.hProcess, 20000); GetExitCodeProcess(pi.hProcess, &code); }
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return code == 0;
}
// nainstalovany a stejne verze jako tahle aplikace
static bool helperInstalled() {
    HMODULE m = LoadLibraryExW((helperDir() + L"\\" + HELPER_EXE).c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
    if (!m) return false;
    HRSRC r = FindResourceW(m, MAKEINTRESOURCEW(13), (LPCWSTR)RT_RCDATA);
    bool same = r && SizeofResource(m, r) == (DWORD)lstrlenA(HELPER_VERSION)
        && !memcmp(LockResource(LoadResource(m, r)), HELPER_VERSION, lstrlenA(HELPER_VERSION));
    FreeLibrary(m);
    return same;
}
static void startHelper() { if (helperInstalled()) runHidden(systemExe(L"schtasks.exe"), wstring(L"/run /tn ") + HELPER_TASK, false); }

// Uloha: jen na vyzadani, v prihlasene relaci s nejvyssimi pravy. Pres XML, protoze vychozi nastaveni
// schtasks ji po 3 dnech ukonci a na baterii nespusti.
static wstring helperTaskXml(const wstring& sid, const wstring& exe) {
    return L"<?xml version=\"1.0\" encoding=\"UTF-16\"?>\r\n"
        L"<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">"
        L"<Principals><Principal id=\"a\"><UserId>" + sid + L"</UserId><LogonType>InteractiveToken</LogonType><RunLevel>HighestAvailable</RunLevel></Principal></Principals>"
        L"<Settings><MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy><DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>"
        L"<StopIfGoingOnBatteries>false</StopIfGoingOnBatteries><AllowStartOnDemand>true</AllowStartOnDemand><ExecutionTimeLimit>PT0S</ExecutionTimeLimit><Priority>5</Priority></Settings>"
        L"<Actions Context=\"a\"><Exec><Command>" + exe + L"</Command><Arguments>--helper</Arguments></Exec></Actions></Task>";
}

// vola se uz s pravy spravce; sid = uzivatel, pro ktereho se uloha zaklada
static bool installHelper(const wstring& sid) {
    wstring dir = helperDir();
    // vlastnik Administrators, zapis jen SYSTEM a Administrators, ostatni jen cteni
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"O:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;0x1200a9;;;BU)", 1, &sd, nullptr)) return false;
    SECURITY_ATTRIBUTES sa = { sizeof(sa), sd, FALSE };
    bool made = CreateDirectoryW(dir.c_str(), &sa) || GetLastError() == ERROR_ALREADY_EXISTS;
    DWORD attr = GetFileAttributesW(dir.c_str());
    bool ok = made && attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_REPARSE_POINT)
        && SetFileSecurityW(dir.c_str(), OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, sd);
    LocalFree(sd);
    if (!ok) return false;
    wstring schtasks = systemExe(L"schtasks.exe");
    // bezici a predchozi pomocnik (NvTrayCpuTemp = jen teplota, z vyvojovych verzi)
    runHidden(schtasks, wstring(L"/end /tn ") + HELPER_TASK, true);
    runHidden(schtasks, L"/end /tn NvTrayCpuTemp", true);
    runHidden(schtasks, L"/delete /f /tn NvTrayCpuTemp", true);
    Sleep(500);
    // ve slozce nesmi zustat nic ciziho (podstrcena DLL by se nacetla s pravy spravce)
    WIN32_FIND_DATAW fd;
    HANDLE find = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (find == INVALID_HANDLE_VALUE) return false;
    bool clean = true;
    do {
        if (!lstrcmpW(fd.cFileName, L".") || !lstrcmpW(fd.cFileName, L"..")) continue;
        wstring item = dir + L"\\" + fd.cFileName;
        clean = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? RemoveDirectoryW(item.c_str()) : DeleteFileW(item.c_str());
    } while (clean && FindNextFileW(find, &fd));
    FindClose(find);
    if (!clean) return false;
    wchar_t exe[2048]; GetModuleFileNameW(nullptr, exe, 2048);
    wstring target = dir + L"\\" + HELPER_EXE, xml = dir + L"\\task.xml";
    if (!CopyFileW(exe, target.c_str(), TRUE)) return false;
    wstring text = L"\xFEFF" + helperTaskXml(sid, target);
    HANDLE f = CreateFileW(xml.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD w; WriteFile(f, text.data(), (DWORD)(text.size() * sizeof(wchar_t)), &w, nullptr); CloseHandle(f);
    ok = runHidden(schtasks, wstring(L"/create /f /tn ") + HELPER_TASK + L" /xml \"" + xml + L"\"", true);
    DeleteFileW(xml.c_str());
    return ok;
}

// telo pomocnika (--helper)
static int helperMain() {
    CreateMutexW(nullptr, TRUE, L"NvTrayHelper");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    MSG m;
    PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE); // fronta pro WM_HOTKEY
    TempReader temp;
    bool haveTemp = temp.open();
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, KEYS_EVENT);
    HWND wnd = nullptr;
    DWORD gen = 0;
    ULONGLONG nextTemp = 0;
    DWORD gpuGen = 0;
    bool nvReady = nvInit();
    auto release = [] { for (int id = 1; id <= 5; ++id) UnregisterHotKey(nullptr, id); };
    for (int missing = 0; missing < 10;) {
        DWORD woke = MsgWaitForMultipleObjects(1, &event, FALSE, 1000, QS_ALLINPUT);
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message != WM_HOTKEY || !IsWindow(wnd)) continue;
            DWORD pid = 0; GetWindowThreadProcessId(wnd, &pid);
            AllowSetForegroundWindow(pid); // aby lista vyrezu sla nahoru
            PostMessageW(wnd, WM_HOTKEY, m.wParam, m.lParam);
        }
        HANDLE tray = OpenMutexW(SYNCHRONIZE, FALSE, L"NvTraySingle");
        if (tray) { CloseHandle(tray); missing = 0; }
        else { if (woke == WAIT_TIMEOUT) ++missing; release(); wnd = nullptr; continue; }
        // mapovani se nedrzi otevrene, at po skonceni NvTray zmizi
        HANDLE map = OpenFileMappingW(FILE_MAP_WRITE, FALSE, KEYS_MAP);
        KeyShare* s = map ? (KeyShare*)MapViewOfFile(map, FILE_MAP_WRITE, 0, 0, sizeof(KeyShare)) : nullptr;
        if (s) {
            if (s->gen && (s->wnd != wnd || s->gen != gen)) {
                release();
                gen = s->gen; wnd = s->wnd;
                wchar_t cls[16] = L"";
                DWORD ok = 0;
                // posila se jen oknu NvTray, ne cemukoli, co by si o to reklo
                if (GetClassNameW(wnd, cls, 16) && !lstrcmpW(cls, L"NvTray"))
                    for (int i = 0; i < 5; ++i) {
                        UINT mods = s->key[i].mods, vk = s->key[i].vk;
                        if ((s->want & (1u << i)) && vk && keyElevatable(mods, vk) && RegisterHotKey(nullptr, i + 1, mods | MOD_NOREPEAT, vk)) ok |= 1u << i;
                    }
                s->ok = ok; s->done = gen;
            }
            if (s->gpuGen && s->gpuGen != gpuGen) { // jen dve pevne akce: maxima / vychozi
                gpuGen = s->gpuGen;
                s->gpu = nvReady ? gpuLimitsSet(s->gpuWant != 0) : GpuLimits{ -1, -1, -1, true };
                s->gpuDone = gpuGen;
            }
            s->alive = GetTickCount64();
            UnmapViewOfFile(s);
        }
        if (map) CloseHandle(map);
        oc::poll(nvReady);
        if (haveTemp && GetTickCount64() >= nextTemp) { nextTemp = GetTickCount64() + 950; temp.tick(); }
    }
    oc::finish();
    return 0;
}
