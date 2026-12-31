// Automaticky OC: OC Scanner v ovladaci (stejny jako v NVIDIA App), nedokumentovane funkce NVAPI. Bezi v pomocnikovi,
// protoze chce prava spravce. Po dokoncenem skenu necha vysledek nasazeny; vraci se pri zruseni, chybe a odskrtnutim v menu.
// Vysledek si drzi ovladac sam (i po restartu), takze se nikam neuklada.
#define OC_MAP L"Local\\NvTrayOc"
enum { OC_RUNNING = 1, OC_DONE, OC_CANCELLED, OC_HOT, OC_FAILED, OC_DIRTY };
enum { OC_SCAN = 0, OC_OFF = 1 };
struct OcShare { DWORD gen, cmd, done, cancel, state, percent; }; // gen a cmd zapisuje NvTray, zbytek pomocnik

namespace oc {
typedef int (__cdecl *Fn)(void*, void*);
static OcShare* share;
static volatile LONG events, progress, stop, ended;
static uint32_t u32(const unsigned char* p) { uint32_t v; memcpy(&v, p, 4); return v; }
static void put(unsigned char* p, uint32_t v) { memcpy(p, &v, 4); }
static uint32_t __stdcall onStatus(void*, const unsigned char* st) {
    if (!st) return 0;
    InterlockedIncrement(&events);
    InterlockedExchange(&progress, (LONG)u32(st + 0x50));
    InterlockedExchange(&ended, u32(st + 0x48) == 1); // posledni hlaseni ve stavu 1 = ovladac skoncil (0 = bezi)
    return u32(st + 0x64);
}

struct Curve { unsigned char info[6188], status[7208], control[9248]; };
static bool readCurve(void* gpu, Curve& c) {
    memset(&c, 0, sizeof(c));
    Fn info = (Fn)g_query(0x507b4b59), status = (Fn)g_query(0x21537ad4), control = (Fn)g_query(0x23f1b133);
    put(c.info, sizeof(c.info) | 0x10000);
    if (!info || !status || !control || info(gpu, c.info) != 0) return false;
    put(c.status, sizeof(c.status) | 0x10000); memcpy(c.status + 4, c.info + 4, 16);
    put(c.control, sizeof(c.control) | 0x10000); memcpy(c.control + 4, c.info + 4, 32);
    return status(gpu, c.status) == 0 && control(gpu, c.control) == 0;
}
static int call(unsigned id, void* gpu) {
    unsigned char b[68] = {}; put(b, 0x10044);
    Fn f = (Fn)g_query(id);
    return f ? f(gpu, b) : -9999;
}
// hlaseni prubehu: 152 B, callback na obou mistech, kde ho ovladac muze cekat
static void subscribe(void* gpu, bool on) {
    unsigned char b[152] = {}; put(b, 0x10098);
    if (on) {
        void* cb = (void*)onStatus;
        b[0x30] = 1;
        memcpy(b + 0x50, &cb, sizeof(cb)); memcpy(b + 0x78, &cb, sizeof(cb));
    }
    Fn f = (Fn)g_query(0x1cb41116);
    if (f) f(gpu, b);
}

struct Load { unsigned util, temp, watts; };
static Load load() {
    struct Util { unsigned gpu, mem; };
    static void* dev;
    static int (*util)(void*, Util*);
    static int (*temp)(void*, int, unsigned*);
    static int (*power)(void*, unsigned*);
    if (!dev) {
        HMODULE m = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        auto init = m ? (int (*)())(void*)GetProcAddress(m, "nvmlInit_v2") : nullptr;
        auto handle = m ? (int (*)(unsigned, void**))(void*)GetProcAddress(m, "nvmlDeviceGetHandleByIndex_v2") : nullptr;
        if (init && handle && init() == 0 && handle(0, &dev) == 0) {
            util = (int (*)(void*, Util*))(void*)GetProcAddress(m, "nvmlDeviceGetUtilizationRates");
            temp = (int (*)(void*, int, unsigned*))(void*)GetProcAddress(m, "nvmlDeviceGetTemperature");
            power = (int (*)(void*, unsigned*))(void*)GetProcAddress(m, "nvmlDeviceGetPowerUsage");
        }
    }
    Load out = {}; Util u = {}; unsigned mw = 0;
    if (util && util(dev, &u) == 0) out.util = u.gpu;
    if (temp) temp(dev, 0, &out.temp);
    if (power && power(dev, &mw) == 0) out.watts = mw / 1000;
    return out;
}
// NvTray zrusil, skoncil, nebo konci pomocnik
static bool cancelled() {
    HANDLE tray = OpenMutexW(SYNCHRONIZE, FALSE, L"NvTraySingle");
    if (tray) CloseHandle(tray);
    return !tray || share->cancel || stop;
}
static bool offsetsSame(const Curve& a, const Curve& b) {
    for (int i = 0; i < 127; ++i)
        if (u32(a.control + 68 + i * 36 + 20) != u32(b.control + 68 + i * 36 + 20)) return false;
    return true;
}
static bool firstGpu(void*& gpu) {
    auto enumerate = (decltype(&NvAPI_EnumPhysicalGPUs))g_query(0xe5ac921f);
    NvPhysicalGpuHandle gpus[NVAPI_MAX_PHYSICAL_GPUS] = {}; NvU32 count = 0;
    if (!enumerate || enumerate(gpus, &count) != NVAPI_OK || !count) return false;
    gpu = gpus[0];
    return true;
}
// odskrtnuti v menu
static int revert() {
    void* gpu;
    if (!firstGpu(gpu)) return OC_FAILED;
    call(0xc28b73de, gpu); // Stop
    Sleep(2000);
    return call(0xcc727b22, gpu) == 0 ? OC_DONE : OC_FAILED; // Revert
}
static int scan() {
    void* gpu;
    if (!firstGpu(gpu)) return OC_FAILED;
    static Curve before, after;
    if (!readCurve(gpu, before)) return OC_FAILED; // bez krivky by neslo overit vraceni
    call(0xc28b73de, gpu); // uklid: Stop
    Sleep(2000);
    subscribe(gpu, true);
    InterlockedExchange(&events, 0); InterlockedExchange(&progress, 0); InterlockedExchange(&ended, 0); // co prislo pred startem, patri minulemu skenu
    int state = OC_FAILED;
    if (call(0xbc4aee25, gpu) == 0) { // Start
        int hot = 0, quiet = 0, best = 0;
        LONG last = 0;
        bool loaded = false;
        for (int second = 0; second < 45 * 60; ++second) {
            Sleep(1000);
            if (cancelled()) { state = OC_CANCELLED; break; }
            Load l = load();
            LONG p = progress;
            if (p >= 0 && p <= 100) best = std::max(best, (int)p); // prubeh obcas o kousek couvne
            share->percent = std::min(best, 99);
            hot = l.temp >= 95 ? hot + 1 : 0;
            if (hot >= 10) { state = OC_HOT; break; }
            if (!events && second > 60) break;
            // konec se pozna jen podle zateze a prubehu: hlaseni o stavu se na to pouzit neda
            if (l.util >= 30 && l.watts >= 180) loaded = true;
            if (loaded && ended) { state = OC_DONE; break; }
            // zaloha, kdyby hlaseni neprislo; vytizeni se nebere, bezna plocha ho obcas zvedne
            quiet = l.watts < 180 && p == last ? quiet + 1 : 0;
            last = p;
            if (loaded && quiet >= 150) { state = OC_DONE; break; }
            if (!loaded && second > 300) break;
        }
    }
    // dokonceny sken: vysledek zustava nasazeny (bez hlaseni o konci se za dokonceny nepovazuje)
    if (state == OC_DONE && ended) { subscribe(gpu, false); return OC_DONE; }
    if (state == OC_DONE) state = OC_FAILED;
    // ovladac muze po zastaveni jeste chvili zapisovat: vraceni se overuje na krivce a pripadne opakuje
    bool restored = false;
    for (int attempt = 0; attempt < 6 && !restored; ++attempt) {
        call(0xc28b73de, gpu); // Stop
        Sleep(3000);
        call(0xcc727b22, gpu); // Revert
        Sleep(3000);
        restored = readCurve(gpu, after) && offsetsSame(before, after);
    }
    subscribe(gpu, false);
    if (!restored) state = OC_DIRTY;
    return state;
}
static DWORD WINAPI thread(void* map) {
    share = (OcShare*)MapViewOfFile((HANDLE)map, FILE_MAP_WRITE, 0, 0, sizeof(OcShare));
    if (share) {
        DWORD gen = share->gen;
        share->percent = 0; share->state = OC_RUNNING; share->done = gen;
        share->state = share->cmd == OC_OFF ? revert() : scan();
        UnmapViewOfFile(share);
    }
    CloseHandle((HANDLE)map);
    return 0;
}
static HANDLE running;
// vola smycka pomocnika: spusti sken, kdyz o nej NvTray pozada
static void poll(bool nvReady) {
    if (running) {
        if (WaitForSingleObject(running, 0) != WAIT_OBJECT_0) return;
        CloseHandle(running); running = nullptr;
    }
    static DWORD seen;
    HANDLE map = OpenFileMappingW(FILE_MAP_WRITE, FALSE, OC_MAP);
    OcShare* s = map ? (OcShare*)MapViewOfFile(map, FILE_MAP_WRITE, 0, 0, sizeof(OcShare)) : nullptr;
    DWORD gen = s ? s->gen : 0;
    bool wanted = gen && gen != seen && !s->cancel;
    if (s) {
        if (wanted && !nvReady) { s->state = OC_FAILED; s->done = gen; }
        UnmapViewOfFile(s);
    }
    if (wanted) seen = gen;
    if (wanted && nvReady) {
        running = CreateThread(nullptr, 0, thread, map, 0, nullptr);
        if (running) return; // map zavre vlakno
    }
    if (map) CloseHandle(map);
}
// pri konci pomocnika: pockat, az sken vrati puvodni stav
static void finish() {
    if (!running) return;
    InterlockedExchange(&stop, 1);
    WaitForSingleObject(running, 60000);
}
}
