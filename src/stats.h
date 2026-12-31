// Teplota, takt a vytizeni GPU (NVAPI), vytizeni a takt CPU (Windows).
// Teplota CPU viz temp.h (Intel a AMD Ryzen + PawnIO).
struct Stats { int gpuUse = -1, gpuTemp = -1, gpuMhz = -1, gpuWatts = -1, cpuUse = -1, cpuMhz = -1; };

static void gpuStats(Stats& s) {
    static NvPhysicalGpuHandle gpu;
    if (!gpu) {
        NvPhysicalGpuHandle all[NVAPI_MAX_PHYSICAL_GPUS] = {}; NvU32 n = 0;
        auto f = nv<decltype(&NvAPI_EnumPhysicalGPUs)>(0xe5ac921f);
        if (!f || f(all, &n) != NVAPI_OK || !n) return;
        gpu = all[0];
    }
    NV_GPU_DYNAMIC_PSTATES_INFO_EX u = {}; u.version = NV_GPU_DYNAMIC_PSTATES_INFO_EX_VER;
    auto use = nv<decltype(&NvAPI_GPU_GetDynamicPstatesInfoEx)>(0x60ded2ed);
    if (use && use(gpu, &u) == NVAPI_OK && u.utilization[0].bIsPresent) s.gpuUse = u.utilization[0].percentage;
    NV_GPU_THERMAL_SETTINGS t = {}; t.version = NV_GPU_THERMAL_SETTINGS_VER;
    auto temp = nv<decltype(&NvAPI_GPU_GetThermalSettings)>(0xe3640a56);
    if (temp && temp(gpu, NVAPI_THERMAL_TARGET_ALL, &t) == NVAPI_OK && t.count) s.gpuTemp = t.sensor[0].currentTemp;
    NV_GPU_CLOCK_FREQUENCIES c = {}; c.version = NV_GPU_CLOCK_FREQUENCIES_VER;
    auto clk = nv<decltype(&NvAPI_GPU_GetAllClockFrequencies)>(0xdcb616c3);
    if (clk && clk(gpu, &c) == NVAPI_OK && c.domain[NVAPI_GPU_PUBLIC_CLOCK_GRAPHICS].bIsPresent)
        s.gpuMhz = c.domain[NVAPI_GPU_PUBLIC_CLOCK_GRAPHICS].frequency / 1000;
}

// prikon GPU umi jen NVML (nvml.dll je soucast ovladace), spravce nepotrebuje
static void gpuPower(Stats& s) {
    typedef int (*Init)(); typedef int (*Get)(unsigned, void**); typedef int (*Power)(void*, unsigned*);
    static void* dev; static Power power; static bool tried;
    if (!tried) {
        tried = true;
        if (HMODULE lib = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
            auto init = (Init)GetProcAddress(lib, "nvmlInit_v2");
            auto get = (Get)GetProcAddress(lib, "nvmlDeviceGetHandleByIndex_v2");
            power = (Power)GetProcAddress(lib, "nvmlDeviceGetPowerUsage");
            if (!init || !get || !power || init() != 0 || get(0, &dev) != 0) dev = nullptr;
        }
    }
    unsigned mw = 0;
    if (dev && power(dev, &mw) == 0) s.gpuWatts = (int)((mw + 500) / 1000);
}

static void cpuStats(Stats& s) {
    static ULONGLONG lastIdle, lastTotal;
    FILETIME i, k, u;
    if (GetSystemTimes(&i, &k, &u)) {
        auto n = [](FILETIME f) { return ((ULONGLONG)f.dwHighDateTime << 32) | f.dwLowDateTime; };
        ULONGLONG idle = n(i), total = n(k) + n(u); // cas jadra uz obsahuje necinnost
        if (lastTotal && total > lastTotal) s.cpuUse = (int)(100 - (idle - lastIdle) * 100 / (total - lastTotal));
        lastIdle = idle; lastTotal = total;
    }
    // takt jako Spravce uloh: zakladni frekvence x "% Processor Performance"
    static PDH_HQUERY query; static PDH_HCOUNTER perf; static DWORD base;
    if (!query) {
        DWORD size = sizeof(base);
        RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"~MHz", RRF_RT_REG_DWORD, nullptr, &base, &size);
        if (PdhOpenQueryW(nullptr, 0, &query) != ERROR_SUCCESS) return;
        PdhAddEnglishCounterW(query, L"\\Processor Information(_Total)\\% Processor Performance", 0, &perf);
        PdhCollectQueryData(query);
        return;
    }
    PDH_FMT_COUNTERVALUE v;
    if (PdhCollectQueryData(query) == ERROR_SUCCESS && PdhGetFormattedCounterValue(perf, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, nullptr, &v) == ERROR_SUCCESS)
        s.cpuMhz = (int)(base * v.doubleValue / 100 + 0.5);
}

// cislo doplnene zleva "cifrovou mezerou" (siroka jako cislice), at se nic neposouva, kdyz pribyde rad
static wstring padded(int v, size_t digits) {
    wstring s = v < 0 ? wstring(L"--") : std::to_wstring(v);
    return s.size() < digits ? wstring(digits - s.size(), L'\u2007') + s : s;
}

// dva radky pod FPS, hodnoty se obnovuji jednou za vterinu
static void statLines(wstring& gpu, wstring& cpu) {
    static Stats s; static ULONGLONG last;
    if (GetTickCount64() - last >= 900) { last = GetTickCount64(); Stats n; gpuStats(n); gpuPower(n); cpuStats(n); s = n; }
    // '\t' oddeluje sloupce: popisek a pak dvojice cislo / jednotka
    auto cell = [](int v, size_t digits, const wchar_t* unit) { return L"\t    " + padded(v, digits) + L"\t" + unit; };
    gpu = L"\2\tGPU" + cell(s.gpuUse, 3, L" %") + cell(s.gpuMhz, 4, L" MHz") + cell(s.gpuWatts, 3, L" W") + cell(s.gpuTemp, 3, L" \u00B0C");
    cpu = L"\3\tCPU" + cell(s.cpuUse, 3, L" %") + cell(s.cpuMhz, 4, L" MHz");
    int t, w;
    cpuSensors(t, w);
    if (t >= 0) cpu += cell(w, 3, L" W") + cell(t, 3, L" \u00B0C");
}
