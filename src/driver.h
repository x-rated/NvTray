// Kontrola noveho ovladace.
// ---------------------------------------------------------------- ovladac
struct DriverMsg { wstring title, text, url, version, download; bool manual = false; }; // version jen kdyz je novejsi
static wstring g_newVer, g_newUrl; // polozka v menu (funguje i s vypnutymi notifikacemi)

static std::string httpGet(const wchar_t* host, const wstring& path) {
    std::string body;
    HINTERNET s = WinHttpOpen(L"NvTray/" NVTRAY_VERSION, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    HINTERNET c = s ? WinHttpConnect(s, host, INTERNET_DEFAULT_HTTPS_PORT, 0) : nullptr;
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path.c_str(), nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE) : nullptr;
    if (r && WinHttpSendRequest(r, nullptr, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)) {
        char buf[4096]; DWORD n = 0;
        while (WinHttpReadData(r, buf, sizeof(buf), &n) && n && body.size() < 1000000) body.append(buf, n);
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    return body;
}
static std::string jsonStr(const std::string& j, const char* key) { // hodnota z casti s udaji o ovladaci
    size_t p = j.find("\"DriverAttributes\"");
    return p == std::string::npos ? std::string() : jsonValue(j, key, p);
}
static wstring urlText(const std::string& s) {
    wstring w(s.begin(), s.end());
    if (w.empty()) return w;
    std::vector<wchar_t> b(w.begin(), w.end()); b.push_back(0);
    UrlUnescapeW(b.data(), nullptr, nullptr, URL_UNESCAPE_INPLACE);
    return b.data();
}
static wstring deviceKey() {
    IDXGIFactory1* f = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&f))) return L"";
    wstring key; IDXGIAdapter1* a = nullptr;
    for (UINT i = 0; key.empty() && f->EnumAdapters1(i, &a) == S_OK; ++i) {
        DXGI_ADAPTER_DESC1 d;
        if (SUCCEEDED(a->GetDesc1(&d)) && d.VendorId == 0x10DE) {
            wchar_t b[64];
            wsprintfW(b, L"%04X_%04X_%04X_%04X", d.DeviceId, d.VendorId, HIWORD(d.SubSysId), LOWORD(d.SubSysId));
            key = b;
        }
        a->Release();
    }
    f->Release();
    return key;
}
static void checkDriver(bool manual) {
    std::thread([manual] {
        auto post = [manual](const wstring& t, const wstring& x, const wstring& u) {
            PostMessageW(g_wnd, WM_DRIVER, 0, (LPARAM)new DriverMsg{ t, x, u, L"", L"", manual });
        };
        NvU32 ver = 0; NvAPI_ShortString branch;
        wstring key = deviceKey();
        if (key.empty() || nv<decltype(&NvAPI_SYS_GetDriverAndBranchVersion)>(0x2926aaad)(&ver, branch) != NVAPI_OK) {
            if (manual) post(T(L"Driver"), T(L"Could not detect the graphics card or driver version."), L"");
            return;
        }
        // %22 = uvozovka, %7B %7D = slozene zavorky
        wstring q = L"%7B%22dIDa%22:%5B%22" + key + L"%22%5D,%22osC%22:%2210.0%22,%22is6%22:%221%22,%22iLp%22:%220%22,%22dch%22:%221%22,%22upCRD%22:%220%22%7D";
        std::string body = httpGet(L"gfwsl.geforce.com",
            L"/nvidia_web_services/controller.gfeclientcontent.NG.php/com.nvidia.services.GFEClientContent_NG.getDispDrvrByDevid/" + q);
        std::string latest = jsonStr(body, "Version");
        if (latest.empty()) { if (manual) post(T(L"Driver"), T(L"The NVIDIA service did not respond."), L""); return; }
        wstring wurl = urlText(jsonStr(body, "DetailsURL")), wlatest(latest.begin(), latest.end());
        if (wurl.rfind(L"https://", 0) != 0) wurl = L"https://www.nvidia.com/en-us/drivers/";
        wchar_t cur[32]; wsprintfW(cur, L"%u.%02u", ver / 100, ver % 100);
        double a = _wtof(cur), b = _wtof(wlatest.c_str());
        if (b > a + 0.001) {
            wstring wdl = urlText(jsonStr(body, "DownloadURL"));
            if (wdl.rfind(L"https://", 0) != 0 || wdl.find(L".nvidia.com/") == wstring::npos) wdl = wurl;
            // automaticka notifikace jen jednou pro kazdou verzi, polozka v menu zustava
            bool quiet = !manual && ini(L"driver", L"notified", L"") == wlatest;
            iniSet(L"driver", L"notified", wlatest.c_str());
            PostMessageW(g_wnd, WM_DRIVER, 0, (LPARAM)new DriverMsg{ quiet ? L"" : T(L"New driver ") + wlatest,
                wstring(T(L"You have ")) + cur + T(L". Click for the release notes."), wurl, wlatest, wdl, manual });
        }
        else if (manual) post(T(L"Driver"), wstring(T(L"You have the latest version ")) + cur + L".", L"");
    }).detach();
}
