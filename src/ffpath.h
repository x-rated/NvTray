// Kde je ffmpeg.exe: [paths] ffmpeg= v ini (soubor nebo slozka), jinak vedle NvTray, jinak v PATH.
static wstring ffOwn() { return g_dir + L"\\ffmpeg.exe"; }
static bool fileExists(const wstring& f) {
    DWORD a = GetFileAttributesW(f.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
// "" = nikde neni
static wstring ffPath() {
    wstring set = iniPath(L"ffmpeg");
    if (!set.empty()) {
        if (PathIsDirectoryW(set.c_str())) set += L"\\ffmpeg.exe";
        if (fileExists(set)) return set;
    }
    if (fileExists(ffOwn())) return ffOwn();
    static wchar_t env[32768];
    DWORD n = GetEnvironmentVariableW(L"PATH", env, 32768);
    wstring path = n && n < 32768 ? env : L"";
    for (size_t a = 0; a < path.size();) {
        size_t b = path.find(L';', a);
        wstring dir = path.substr(a, b == wstring::npos ? b : b - a);
        a = b == wstring::npos ? path.size() : b + 1;
        // jen uplne cesty, at se nespusti nahodny soubor z aktualni slozky
        if (dir.size() > 2 && !PathIsRelativeW(dir.c_str()) && fileExists(dir + L"\\ffmpeg.exe")) return dir + L"\\ffmpeg.exe";
    }
    return L"";
}
static const wchar_t* FF_CLICK = L"nvtray:ffmpeg"; // klik na oznameni = nabidnout stazeni
