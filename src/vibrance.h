// Zive nastaveni Dynamic Vibrance v bezici hre.
// ---------------------------------------------------------------- Vibrance do bezici hry
// Soukrome volani NVAPI (stejne pouziva overlay NVIDIA App), struktura podle open-nvidia-app.
struct DeepDvcParams {
    NvU32 version; NvU8 intensity, pad0[3]; NvU32 processId;
    NvU8 saturation, pad1[3]; NvU32 enabled;
};
static_assert(sizeof(DeepDvcParams) == 0x14, "DeepDvcParams");

static void liveApply() {
    DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    if (!pid || pid == g_livePid) return;
    wstring path = processPath(pid);
    const wstring* app = listedApp(path);
    if (!app) return;
    Drs d;
    if (!d.find(*app, false)) return;
    DeepDvcParams p = {};
    p.version = 0x00030014; p.processId = pid;
    p.enabled = d.get(ID_DV) ? 1 : 0;
    p.intensity = (NvU8)d.get(ID_DV_INT); p.saturation = (NvU8)d.get(ID_DV_SAT);
    typedef int (__cdecl *Fn)(DeepDvcParams*);
    Fn f = nv<Fn>(0x0678AF11);
    int r = f ? f(&p) : -3;
    g_livePid = pid;
    balloon(PathFindFileNameW(path.c_str()), r ? T(L"Vibrance in game: NVAPI error ") + std::to_wstring(r)
        : p.enabled ? T(L"Vibrance sent to the game: ") + std::to_wstring(p.intensity) + L" / " + std::to_wstring(p.saturation)
        : wstring(T(L"Vibrance turned off in the game.")));
}
