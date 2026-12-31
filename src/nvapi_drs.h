// NVAPI a profily ovladace (DRS).
// ---------------------------------------------------------------- NVAPI
typedef void* (*QueryFn)(unsigned int);
static QueryFn g_query;
template <class T> static T nv(unsigned id) { return reinterpret_cast<T>(g_query(id)); }

#if defined(_M_ARM64) || defined(__aarch64__)
static const wchar_t* NVAPI_DLL = L"nvapia64.dll"; // jmeno z knihovny aarch64 v NVAPI SDK
#else
static const wchar_t* NVAPI_DLL = L"nvapi64.dll";
#endif

static bool nvInit() {
    HMODULE m = LoadLibraryExW(NVAPI_DLL, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m) return false;
    g_query = reinterpret_cast<QueryFn>(GetProcAddress(m, "nvapi_QueryInterface"));
    return g_query && nv<decltype(&NvAPI_Initialize)>(0x0150e828)() == NVAPI_OK;
}

static void setStr(NvAPI_UnicodeString& d, const wstring& s) {
    size_t n = s.size() < NVAPI_UNICODE_STRING_MAX - 1 ? s.size() : NVAPI_UNICODE_STRING_MAX - 1;
    memcpy(d, s.c_str(), n * 2); d[n] = 0;
}

struct Drs {
    NvDRSSessionHandle s = nullptr; NvDRSProfileHandle p = nullptr; NvAPI_Status st = NVAPI_ERROR;
    Drs() {
        st = nv<decltype(&NvAPI_DRS_CreateSession)>(0x0694d52e)(&s);
        if (st == NVAPI_OK) st = nv<decltype(&NvAPI_DRS_LoadSettings)>(0x375dbd6b)(s);
    }
    ~Drs() { if (s) nv<decltype(&NvAPI_DRS_DestroySession)>(0xdad9cff8)(s); }

    bool find(const wstring& exe, bool create) {
        if (st != NVAPI_OK) return false;
        NvAPI_UnicodeString name; setStr(name, exe);
        std::vector<NVDRS_APPLICATION> app(1); app[0].version = NVDRS_APPLICATION_VER;
        if (nv<decltype(&NvAPI_DRS_FindApplicationByName)>(0xeee566b2)(s, name, &p, &app[0]) == NVAPI_OK) return true;
        if (!create) return false;
        wstring file = PathFindFileNameW(exe.c_str()), prof = L"NvTray - " + exe;
        std::vector<NVDRS_PROFILE> pr(1); memset(&pr[0], 0, sizeof(NVDRS_PROFILE));
        pr[0].version = NVDRS_PROFILE_VER; setStr(pr[0].profileName, prof);
        st = nv<decltype(&NvAPI_DRS_CreateProfile)>(0xcc176068)(s, &pr[0], &p);
        if (st == NVAPI_PROFILE_NAME_IN_USE) {
            NvAPI_UnicodeString pn; setStr(pn, prof);
            st = nv<decltype(&NvAPI_DRS_FindProfileByName)>(0x7e4a9a0b)(s, pn, &p);
        }
        if (st != NVAPI_OK) return false;
        std::vector<NVDRS_APPLICATION> a(1); memset(&a[0], 0, sizeof(NVDRS_APPLICATION));
        a[0].version = NVDRS_APPLICATION_VER; setStr(a[0].appName, exe); setStr(a[0].userFriendlyName, file);
        st = nv<decltype(&NvAPI_DRS_CreateApplication)>(0x4347a9de)(s, p, &a[0]);
        return st == NVAPI_OK;
    }
    // Novejsi varianty Get/SetSetting (jako v nvidiaProfileInspector).
    typedef NvAPI_Status (__cdecl *GetNewFn)(NvDRSSessionHandle, NvDRSProfileHandle, NvU32, NVDRS_SETTING*, NvU32*);
    typedef NvAPI_Status (__cdecl *SetNewFn)(NvDRSSessionHandle, NvDRSProfileHandle, NVDRS_SETTING*, NvU32, NvU32);
    NvU32 get(NvU32 id) {
        std::vector<NVDRS_SETTING> v(1); memset(&v[0], 0, sizeof(NVDRS_SETTING)); v[0].version = NVDRS_SETTING_VER;
        NvU32 x = 0;
        GetNewFn f = nv<GetNewFn>(0xEA99498D);
        return f && f(s, p, id, &v[0], &x) == NVAPI_OK ? v[0].u32CurrentValue : 0;
    }
    void set(NvU32 id, NvU32 value) {
        std::vector<NVDRS_SETTING> v(1); memset(&v[0], 0, sizeof(NVDRS_SETTING));
        v[0].version = NVDRS_SETTING_VER; v[0].settingId = id;
        v[0].settingType = NVDRS_DWORD_TYPE; v[0].u32CurrentValue = value;
        SetNewFn f = nv<SetNewFn>(0x8A2CF5F5);
        NvAPI_Status r = f ? f(s, p, &v[0], 0, 0) : NVAPI_NO_IMPLEMENTATION;
        if (r != NVAPI_OK) st = r;
    }
    void remove(NvU32 id) { nv<decltype(&NvAPI_DRS_DeleteProfileSetting)>(0xe4a26362)(s, p, id); }
    void save() { if (st == NVAPI_OK) st = nv<decltype(&NvAPI_DRS_SaveSettings)>(0xfcbc7e14)(s); }
};
