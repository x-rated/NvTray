// Teplota a prikon CPU (Intel, AMD Ryzen) pres ovladac PawnIO. PawnIO pousti jen spravce, proto je cte pomocnik
// (helper.h) a predava je sdilenou pameti.
static const wchar_t* TEMP_MAP = L"Local\\NvTrayCpuTemp";
struct TempShare { ULONGLONG tick; int celsius, watts; };

static wstring cpuInfo(const wchar_t* name) {
    wchar_t v[128] = L""; DWORD n = sizeof(v);
    RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", name, RRF_RT_REG_SZ, nullptr, v, &n);
    return v;
}
enum { CPU_OTHER, CPU_INTEL, CPU_AMD };
static int cpuKind() {
    wstring vendor = cpuInfo(L"VendorIdentifier");
    if (vendor == L"GenuineIntel") return CPU_INTEL;
    // "AMD64 Family 25 Model ..." - modul umi rady 17h az 1Ah (Ryzen)
    wstring id = cpuInfo(L"Identifier");
    size_t p = id.find(L"Family ");
    int family = p == wstring::npos ? 0 : _wtoi(id.c_str() + p + 7);
    return vendor == L"AuthenticAMD" && family >= 0x17 && family <= 0x1A ? CPU_AMD : CPU_OTHER;
}
// nektere starsi Ryzeny hlasi teplotu zamerne posunutou nahoru
static int amdOffset(const wstring& name) {
    for (auto& o : { std::make_pair(L"1600X", 20), std::make_pair(L"1700X", 20), std::make_pair(L"1800X", 20), std::make_pair(L"2700X", 10),
                     std::make_pair(L"Threadripper 19", 27), std::make_pair(L"Threadripper 29", 27) })
        if (name.find(o.first) != wstring::npos) return o.second;
    return 0;
}
// registr THM_TCON_CUR_TMP: bity 31-21 po 0,125 C, nekdy v rozsahu posunutem o 49 C
static int amdCelsius(ULONG raw, int offset) {
    int milli = (int)(raw >> 21) * 125;
    if ((raw & 0x80000) || (raw & 0x30000) == 0x30000) milli -= 49000;
    return (milli + 500) / 1000 - offset;
}
// lze teplotu CPU vubec zprovoznit? (ovladac PawnIO staci, knihovnu ani dalsi soubory nepotrebujeme)
static bool tempPossible() {
    HKEY k;
    if (cpuKind() == CPU_OTHER || RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\PawnIO", 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS) return false;
    RegCloseKey(k);
    return true;
}
// cteni uvnitr pomocnika: open() jednou, tick() pak kazdou vterinu
struct TempReader {
    HANDLE pawn = INVALID_HANDLE_VALUE, pci = nullptr;
    TempShare* share = nullptr;
    bool amd = false; int offset = 0; double joule = 0; DWORD lastEnergy = 0; ULONGLONG lastTime = 0;
    bool call(const char* fn, ULONG64 reg, ULONG64& out) {
        struct { char name[32]; ULONG64 reg; } in = {};
        lstrcpynA(in.name, fn, sizeof(in.name)); in.reg = reg;
        DWORD got = 0;
        return DeviceIoControl(pawn, CTL_CODE(41394, 0x841, METHOD_BUFFERED, FILE_ANY_ACCESS), &in, sizeof(in), &out, sizeof(out), &got, nullptr) && got == sizeof(out);
    }
    bool msr(ULONG64 reg, ULONG64& out) { return call("ioctl_read_msr", reg, out); }
    bool smn(ULONG64 reg, ULONG64& out) {
        if (pci) { DWORD r = WaitForSingleObject(pci, 100); if (r != WAIT_OBJECT_0 && r != WAIT_ABANDONED) return false; }
        bool ok = call("ioctl_read_smn", reg, out);
        if (pci) ReleaseMutex(pci);
        return ok;
    }
    bool open() {
        if (!tempPossible()) return false;
        // primo ovladac (stejne jako PawnIOLib): nahrat podepsany modul a volat jeho funkci
        pawn = CreateFileW(L"\\\\?\\GLOBALROOT\\Device\\PawnIO", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (pawn == INVALID_HANDLE_VALUE) return false;
        amd = cpuKind() == CPU_AMD;
        HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(amd ? 12 : 10), (LPCWSTR)RT_RCDATA); // IntelMSR.bin / AMDFamily17.bin z PawnIO.Modules
        void* blob = res ? LockResource(LoadResource(nullptr, res)) : nullptr;
        DWORD got = 0;
        if (!blob || !DeviceIoControl(pawn, CTL_CODE(41394, 0x821, METHOD_BUFFERED, FILE_ANY_ACCESS), blob, SizeofResource(nullptr, res), nullptr, 0, &got, nullptr)) return false;
        PSECURITY_DESCRIPTOR sd = nullptr; // cist smi prihlaseny uzivatel
        ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;GA;;;BA)(A;;GR;;;IU)", 1, &sd, nullptr);
        SECURITY_ATTRIBUTES sa = { sizeof(sa), sd, FALSE };
        HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, sizeof(TempShare), TEMP_MAP);
        share = map ? (TempShare*)MapViewOfFile(map, FILE_MAP_WRITE, 0, 0, sizeof(TempShare)) : nullptr;
        if (!share) return false;
        // AMD: teplota je za sbernici SMN, o kterou se programy na mereni deli pres spolecny mutex
        if (amd) { pci = CreateMutexW(nullptr, FALSE, L"Global\\Access_PCI"); offset = amdOffset(cpuInfo(L"ProcessorNameString")); }
        ULONG64 units = 0;
        joule = msr(amd ? 0xC0010299 : 0x606, units) ? 1.0 / (1u << ((units >> 8) & 0x1F)) : 0;
        return true;
    }
    void tick() {
        if (!share) return;
        ULONG64 target, status, energy;
        // prikon pouzdra: citac energie (RAPL) / uplynuly cas
        if (joule > 0 && msr(amd ? 0xC001029B : 0x611, energy)) {
            ULONGLONG now = GetTickCount64();
            share->watts = lastTime && now > lastTime ? (int)((DWORD)((DWORD)energy - lastEnergy) * joule * 1000 / (now - lastTime) + 0.5) : -1; // citac pretece, rozdil v 32 bitech
            lastEnergy = (DWORD)energy; lastTime = now;
        } else share->watts = -1;
        if (amd) {
            if (smn(0x00059800, status)) { share->celsius = amdCelsius((ULONG)status, offset); share->tick = GetTickCount64(); }
        } else if (msr(0x1A2 /* TjMax */, target) && msr(0x1B1 /* teplota pouzdra CPU */, status)) {
            share->celsius = (int)((target >> 16) & 0xFF) - (int)((status >> 16) & 0x7F);
            share->tick = GetTickCount64();
        }
    }
};

#if defined(_M_ARM64) || defined(__aarch64__)
// ARM64: PawnIO moduly jsou jen pro Intel a AMD. Zbyvaji teplotni zony Windows (Kelvin), bere se nejteplejsi.
// Bez spravce, ale jen pokud je firmware hlasi; prikon takto zjistit nejde. NEOVERENO na skutecnem zarizeni.
static int zoneCelsius() {
    static PDH_HQUERY query;
    static PDH_HCOUNTER counter;
    static bool tried;
    if (!tried) {
        tried = true;
        if (PdhOpenQueryW(nullptr, 0, &query) != ERROR_SUCCESS || PdhAddEnglishCounterW(query, L"\\Thermal Zone Information(*)\\Temperature", 0, &counter) != ERROR_SUCCESS) counter = nullptr;
    }
    if (!counter || PdhCollectQueryData(query) != ERROR_SUCCESS) return -1;
    DWORD size = 0, count = 0;
    PdhGetFormattedCounterArrayW(counter, PDH_FMT_LONG, &size, &count, nullptr);
    if (!size) return -1;
    std::vector<BYTE> data(size);
    auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(data.data());
    if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_LONG, &size, &count, items) != ERROR_SUCCESS) return -1;
    int best = -1;
    for (DWORD i = 0; i < count; ++i) {
        int c = (int)items[i].FmtValue.longValue - 273;
        if (c > 0 && c < 130 && c > best) best = c;
    }
    return best;
}
#endif

// teplota a prikon CPU od pomocnika, -1 = neni k dispozici
static void cpuSensors(int& celsius, int& watts) {
    celsius = watts = -1;
#if defined(_M_ARM64) || defined(__aarch64__)
    celsius = zoneCelsius();
#endif
    HANDLE map = OpenFileMappingW(FILE_MAP_READ, FALSE, TEMP_MAP);
    if (!map) return;
    if (TempShare* s = (TempShare*)MapViewOfFile(map, FILE_MAP_READ, 0, 0, sizeof(TempShare))) {
        if (GetTickCount64() - s->tick < 5000) { celsius = s->celsius; watts = s->watts; }
        UnmapViewOfFile(s);
    }
    CloseHandle(map);
}
