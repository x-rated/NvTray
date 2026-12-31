// Vystupni barvy monitoru (RGB, 8/10 bit) - stejne jako "Pouzit nastaveni barev NVIDIA" v ovladacim panelu.
struct Mon { wstring name; NvU32 id; };

static std::vector<Mon> monitors() {
    std::vector<Mon> out;
    DISPLAY_DEVICEW d = { sizeof(d) };
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &d, 0); ++i) {
        if (!(d.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)) continue;
        char name[32] = {};
        WideCharToMultiByte(CP_ACP, 0, d.DeviceName, -1, name, 31, nullptr, nullptr);
        NvU32 id = 0;
        auto f = nv<decltype(&NvAPI_DISP_GetDisplayIdByDisplayName)>(0xae457190);
        if (f && f(name, &id) == NVAPI_OK) out.push_back({ d.DeviceName + 4, id }); // bez "\\.\"
    }
    return out;
}

static int colorControl(NvU32 id, NV_COLOR_DATA& c, NvU8 cmd) {
    c.version = NV_COLOR_DATA_VER; c.size = sizeof(c); c.cmd = cmd;
    auto f = nv<decltype(&NvAPI_Disp_ColorControl)>(0x92f9d80d);
    return f ? f(id, &c) : NVAPI_NO_IMPLEMENTATION;
}

static int monitorBpc(NvU32 id) {
    NV_COLOR_DATA c = {};
    if (colorControl(id, c, NV_COLOR_CMD_GET) != NVAPI_OK) return 0;
    return c.data.bpc == NV_BPC_10 ? 10 : c.data.bpc == NV_BPC_8 ? 8 : 0;
}

static void setMonitorBpc(NvU32 id, int bpc) {
    NV_COLOR_DATA old = {};
    int r = colorControl(id, old, NV_COLOR_CMD_GET);
    NV_COLOR_DATA c = old;
    c.data.colorFormat = NV_COLOR_FORMAT_RGB;
    c.data.bpc = bpc == 10 ? NV_BPC_10 : NV_BPC_8;
    c.data.colorSelectionPolicy = NV_COLOR_SELECTION_POLICY_USER;
    if (r == NVAPI_OK) r = colorControl(id, c, NV_COLOR_CMD_SET);
    if (r != NVAPI_OK) { balloon(T(L"Monitor colors"), T(L"Could not apply the setting, NVAPI error ") + std::to_wstring(r)); return; }
    // pojistka proti cerne obrazovce: bez potvrzeni do 15 s se vrati puvodni stav
    typedef int (WINAPI *BoxFn)(HWND, LPCWSTR, LPCWSTR, UINT, WORD, DWORD);
    BoxFn box = (BoxFn)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "MessageBoxTimeoutW");
    int ans = box ? box(nullptr, T(L"Keep the new color settings?\nThey revert in 15 s without confirmation."), L"NvTray",
        MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION | MB_SETFOREGROUND, 0, 15000) : IDYES;
    if (ans != IDYES) colorControl(id, old, NV_COLOR_CMD_SET);
}
