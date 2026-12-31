// Polozka "Maximalni limity grafiky": hodnota v ini, predani pomocnikovi a hlaseni vysledku.
static bool gpuMaxOn() { return ini(L"gpu", L"maxlimits", L"1") == L"1"; }

// report = po kliknuti v nabidce: pockat na vysledek a ukazat ho
static void gpuMaxApply(bool max, bool report) {
    bool helper = g_share && g_share->alive && GetTickCount64() - g_share->alive < 4000;
    DWORD gen = (DWORD)GetTickCount64() | 1;
    if (g_share) { // bezi-li pomocnik az pozdeji, pozadavek si precte
        g_share->gpuWant = max; g_share->gpuGen = gen;
        SetEvent(g_shareEvent);
    }
    GpuLimits r = { -1, -1, -1, true };
    if (!helper) r = gpuLimitsSet(max); // projde jen s pravy spravce
    else if (report) {
        for (int i = 0; i < 200 && g_share->gpuDone != gen; ++i) Sleep(10);
        if (g_share->gpuDone == gen) r = g_share->gpu;
    }
    if (!report) return;
    if (gpuLimitsOk(r)) {
        wstring text;
        auto add = [&](const wchar_t* name, int v, const wchar_t* unit) {
            if (v >= 0) text += (text.empty() ? L"" : L", ") + wstring(T(name)) + L" " + std::to_wstring(v) + unit;
        };
        add(L"power", r.power, L" %");
        add(L"temperature", r.temp, L" °C");
        add(L"voltage", r.volt, L" %");
        balloon(T(L"GPU limits"), text);
    } else {
        balloon(T(L"GPU limits"), T(L"Could not set the limits."));
        if (!helper && !helperInstalled()) askSetup(false, true);
    }
}
