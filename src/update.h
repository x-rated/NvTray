// Nova verze NvTray na GitHubu. Jen upozorni a otevre stranku vydani - nic nestahuje ani nespousti.
static const wchar_t* RELEASES_PAGE = L"https://github.com/x-rated/NvTray/releases/latest";
struct UpdateMsg { wstring title, text, url, version; bool manual = false, ff = false, now = false; }; // ff = tyka se ffmpeg, now = vysledek stahovani // version jen kdyz je novejsi
static wstring g_appVer; // polozka v menu

static void checkUpdate(bool manual) {
    if (!manual && ini(L"update", L"check", L"1") != L"1") return;
    std::thread([manual] {
        auto post = [manual](const wstring& title, const wstring& text, const wstring& url, const wstring& version) {
            UpdateMsg* m = new UpdateMsg{ title, text, url, version, manual };
            if (!PostMessageW(g_wnd, WM_UPDATE, 0, (LPARAM)m)) delete m;
        };
        std::string body = httpGet(L"api.github.com", L"/repos/x-rated/NvTray/releases/latest");
        std::string tag = jsonValue(body, "tag_name");
        // bez jedineho vydani GitHub odpovi "Not Found"
        if (tag.empty() && body.find("\"Not Found\"") == std::string::npos) {
            if (manual) post(T(L"Update"), T(L"Could not check for updates."), L"", L"");
            return;
        }
        if (versionNewer(tag, NVTRAY_VERSION)) {
            if (tag[0] == 'v' || tag[0] == 'V') tag.erase(0, 1);
            wstring version(tag.begin(), tag.end());
            bool quiet = !manual && ini(L"update", L"notified", L"") == version; // automaticky jen jednou
            iniSet(L"update", L"notified", version.c_str());
            post(quiet ? wstring() : T(L"New version of NvTray: ") + version, T(L"Click to open the download page."), RELEASES_PAGE, version);
        } else if (manual) post(T(L"Update"), T(L"You have the latest version of NvTray."), L"", L"");
    }).detach();
}
