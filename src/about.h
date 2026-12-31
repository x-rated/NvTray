// Okno "O aplikaci": stejny vzhled jako ostatni dialogy (dialog.h), zkratky ve dvou sloupcich.
static void showAbout() {
    static bool open;
    if (open) { // uz je otevrene (treba schovane za jinym oknem): jen ho dat dopredu
        SetForegroundWindow(FindWindowW(L"NvTrayDialog", nullptr));
        return;
    }
    open = true;
    const struct { int key; const wchar_t* what; } list[] = {
        { HOTKEY_SHOT, T(L"Screenshot to a file") },
        { HOTKEY_SNIP, T(L"Snip, copy text, record a region") },
        { HOTKEY_REC, T(L"Start / stop recording") },
        { HOTKEY_SAVE, T(L"Save instant replay") },
        { HOTKEY_FPS, T(L"Statistics") } };
    std::vector<DialogRow> rows;
    for (auto& x : list) rows.push_back({ keyLabel(x.key).empty() ? L"-" : keyLabel(x.key), x.what });
    HICON icon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, dp(32), dp(32), 0);
    wstring text = wstring(T(L"Version ")) + L"" NVTRAY_VERSION + T(L"\n\nKeyboard shortcuts");
    dialogShow(L"NvTray", text.c_str(), false, &rows, icon);
    DestroyIcon(icon);
    open = false;
}
