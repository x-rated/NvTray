// Jmeno hry do nazvu souboru (ciste textove funkce, bez Windows).
// odstrani znaky, ktere do nazvu souboru nesmi (a znacky (TM)), sjednoti mezery a zkrati
static std::wstring cleanName(const std::wstring& in) {
    std::wstring out;
    for (wchar_t c : in) {
        if (c == L'\u2122' || c == L'\u00AE' || c == L'\u00A9') continue;
        if (c < 32 || std::wstring(L"\\/:*?\"<>|%").find(c) != std::wstring::npos) c = L' ';
        if (c == L' ' && (out.empty() || out.back() == L' ')) continue;
        out += c;
    }
    if (out.size() > 60) out.resize(60);
    if (!out.empty() && out.back() >= 0xD800 && out.back() <= 0xDBFF) out.pop_back(); // nerozpulit znak
    while (!out.empty() && (out.back() == L' ' || out.back() == L'.')) out.pop_back();
    return out;
}
// nic nerikajici nazvy z vlastnosti exe (typicky hry na Unreal Engine)
static bool genericName(const std::wstring& name) {
    std::wstring n = name;
    for (auto& c : n) if (c >= L'A' && c <= L'Z') c = (wchar_t)(c + 32);
    for (const wchar_t* bad : { L"bootstrappackagedgame", L"unrealgame", L"ue4game", L"ue5game", L"win64-shipping", L"wingdk-shipping", L"application", L"launcher" })
        if (n == bad || (std::wstring(bad).find(L"shipping") != std::wstring::npos && n.find(bad) != std::wstring::npos)) return true;
    return n.empty();
}
// prvni pouzitelny: popis exe, nazev produktu, titulek okna, jmeno exe bez pripony
static std::wstring pickName(const std::wstring& description, const std::wstring& product, const std::wstring& title, const std::wstring& exe) {
    for (const std::wstring* s : { &description, &product, &title }) {
        std::wstring n = cleanName(*s);
        if (!genericName(n)) return n;
    }
    size_t dot = exe.rfind(L'.');
    std::wstring stem = dot == std::wstring::npos ? exe : exe.substr(0, dot);
    for (const wchar_t* tail : { L"-Win64-Shipping", L"-WinGDK-Shipping" }) { // Unreal Engine
        size_t n = std::wstring(tail).size();
        if (stem.size() > n && !stem.compare(stem.size() - n, n, tail)) stem.resize(stem.size() - n);
    }
    return cleanName(stem);
}
