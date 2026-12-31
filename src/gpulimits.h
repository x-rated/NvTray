// Limity grafiky (prikon, teplota, napeti) na maximum, jako posuvniky v NVIDIA App. Jde o nedokumentovane funkce
// NVAPI (rozlozeni struktur podle nvapi-rs). Maximum i vychozi hodnoty hlasi sama karta, nic neni natvrdo.
// Zapis chce prava spravce, proto to dela pomocnik (helper.h).
struct GpuLimits { int power, temp, volt; bool failed; }; // %, stupne C, %; -1 = karta neumi / nepovedlo se

struct NvPowerInfo { NvU32 version; BYTE valid, count, pad[2]; struct { NvU32 pstate, a, b, min, c, d, def, e, f, max, g; } entry[4]; };
struct NvPowerStatus { NvU32 version, count; struct { NvU32 pstate, a, power, b; } entry[4]; };
struct NvThermalInfo { NvU32 version; BYTE count, flags, pad[2]; struct { INT32 controller; NvU32 a; INT32 min, def, max; NvU32 flags; } entry[4]; };
struct NvThermalStatus { NvU32 version, count; struct { INT32 controller; NvU32 value, flags; } entry[4]; }; // teplota * 256
struct NvVoltBoost { NvU32 version, percent, unknown[8]; };
static_assert(sizeof(NvPowerInfo) == 184 && sizeof(NvPowerStatus) == 72 && sizeof(NvThermalInfo) == 104
    && sizeof(NvThermalStatus) == 56 && sizeof(NvVoltBoost) == 40, "velikost struktur NVAPI");

// max = true nastavi maxima, false vrati vychozi hodnoty
static GpuLimits gpuLimitsSet(bool max) {
    GpuLimits out = { -1, -1, -1, false };
    if (!g_query) return out;
    typedef NvAPI_Status (__cdecl *Fn)(NvPhysicalGpuHandle, void*);
    auto fn = [](unsigned id) { return nv<Fn>(id); };
    auto enumerate = nv<decltype(&NvAPI_EnumPhysicalGPUs)>(0xe5ac921f);
    Fn powerInfo = fn(0x34206d86), powerGet = fn(0x70916171), powerSet = fn(0xad95f5ed);
    Fn tempInfo = fn(0x0d258bb5), tempGet = fn(0xe9c425a1), tempSet = fn(0x34c0b13d);
    Fn voltGet = fn(0x9df23ca1), voltSet = fn(0xb9306d9b);
    NvPhysicalGpuHandle gpu[NVAPI_MAX_PHYSICAL_GPUS] = {};
    NvU32 count = 0;
    if (!enumerate || enumerate(gpu, &count) != NVAPI_OK) return out;
    for (NvU32 g = 0; g < count; ++g) {
        NvPowerInfo pi = {}; pi.version = sizeof(pi) | 0x10000;
        NvPowerStatus ps = {}; ps.version = sizeof(ps) | 0x10000;
        if (powerInfo && powerGet && powerSet && powerInfo(gpu[g], &pi) == NVAPI_OK && pi.count && powerGet(gpu[g], &ps) == NVAPI_OK && ps.count) {
            NvU32 value = 0;
            for (NvU32 i = 0; i < pi.count && i < 4; ++i)
                if (!i || pi.entry[i].pstate == ps.entry[0].pstate) value = max ? pi.entry[i].max : pi.entry[i].def;
            if (value) {
                ps.entry[0].power = value; // v tisicinach procenta
                if (powerSet(gpu[g], &ps) == NVAPI_OK) out.power = value / 1000;
                else out.failed = true;
            }
        }
        NvThermalInfo ti = {}; ti.version = sizeof(ti) | 0x20000;
        NvThermalStatus ts = {}; ts.version = sizeof(ts) | 0x20000;
        if (tempInfo && tempGet && tempSet && tempInfo(gpu[g], &ti) == NVAPI_OK && ti.count && tempGet(gpu[g], &ts) == NVAPI_OK && ts.count) {
            int set = -1;
            for (NvU32 i = 0; i < ts.count && i < 4; ++i)
                for (NvU32 k = 0; k < ti.count && k < 4; ++k) {
                    INT32 value = max ? ti.entry[k].max : ti.entry[k].def;
                    if (ti.entry[k].controller != ts.entry[i].controller || value <= 0) continue;
                    ts.entry[i].value = value;
                    if (set < 0) set = value >> 8;
                }
            if (set >= 0) {
                if (tempSet(gpu[g], &ts) == NVAPI_OK) out.temp = set;
                else out.failed = true;
            }
        }
        NvVoltBoost vb = {}; vb.version = sizeof(vb) | 0x10000;
        if (voltGet && voltSet && voltGet(gpu[g], &vb) == NVAPI_OK) {
            vb.percent = max ? 100 : 0;
            if (voltSet(gpu[g], &vb) == NVAPI_OK) out.volt = vb.percent;
            else out.failed = true;
        }
    }
    return out;
}
static bool gpuLimitsOk(const GpuLimits& l) { return !l.failed && (l.power >= 0 || l.temp >= 0 || l.volt >= 0); }
