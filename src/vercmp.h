// Porovnani verzi "v1.2.3" a cteni textove hodnoty z JSON (ciste funkce bez Windows).
static std::string jsonValue(const std::string& json, const char* key, size_t from = 0) {
    size_t p = json.find(std::string("\"") + key + "\"", from);
    if (p == std::string::npos) return "";
    p = json.find(':', p);
    if (p == std::string::npos) return "";
    p = json.find_first_not_of(" \t\r\n", p + 1);
    if (p == std::string::npos || json[p] != '"') return "";
    std::string v;
    for (++p; p < json.size() && json[p] != '"'; ++p) { if (json[p] == '\\' && p + 1 < json.size()) ++p; v += json[p]; }
    return v;
}
static bool versionNewer(const std::string& a, const std::string& b) {
    auto next = [](const std::string& s, size_t& i) {
        while (i < s.size() && (s[i] < '0' || s[i] > '9')) ++i;
        long n = 0;
        while (i < s.size() && s[i] >= '0' && s[i] <= '9') { if (n < 100000000) n = n * 10 + (s[i] - '0'); ++i; }
        return n;
    };
    size_t i = 0, j = 0;
    for (int part = 0; part < 4; ++part) {
        long x = next(a, i), y = next(b, j);
        if (x != y) return x > y;
    }
    return false;
}
// cislo vydani z vystupu "ffmpeg -version"; vyvojove buildy (datum, N-12345) nejdou porovnat -> ""
static std::string ffVersionFrom(const std::string& out) {
    size_t p = out.find("ffmpeg version ");
    if (p == std::string::npos) return "";
    p += 15;
    if (p + 1 < out.size() && out[p] == 'n' && out[p + 1] >= '0' && out[p + 1] <= '9') ++p; // BtbN: n9.1
    std::string v;
    while (p < out.size() && ((out[p] >= '0' && out[p] <= '9') || out[p] == '.')) v += out[p++];
    size_t dot = v.find('.');
    if (v.empty() || (dot == std::string::npos ? v.size() : dot) >= 4) return ""; // 2026-12-28-git
    return v;
}
