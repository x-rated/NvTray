// Acrylic a kresleni prekryvu nad hrou.
// ---------------------------------------------------------------- acrylic (nabidka i prekryvy nad hrou)
// Nezdokumentovane SetWindowCompositionAttribute: na rozdil od oficialniho pozadi funguje i u neaktivniho okna.
static void acrylic(HWND w, DWORD tint /* AABBGGRR */, bool dark, COLORREF border) {
    struct Accent { int state, flags; DWORD color; int anim; };
    struct Data { int attr; void* data; SIZE_T size; };
    typedef BOOL(WINAPI* Fn)(HWND, Data*);
    Fn set = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowCompositionAttribute"));
    Accent a = { 4 /* acrylic blur behind */, 2, tint, 0 };
    Data d = { 19 /* WCA_ACCENT_POLICY */, &a, sizeof(a) };
    if (set) set(w, &d);
    int round = 2 /* DWMWCP_ROUND */; DwmSetWindowAttribute(w, 33, &round, sizeof(round));
    BOOL dm = dark; DwmSetWindowAttribute(w, 20, &dm, sizeof(dm));
    DwmSetWindowAttribute(w, 34 /* DWMWA_BORDER_COLOR */, &border, sizeof(border));
}

struct OverlayText { wstring text; COLORREF color; };
static int overlayWidth(HWND w, HFONT font, const wstring& s) {
    HDC dc = GetDC(w);
    HGDIOBJ old = SelectObject(dc, font);
    SIZE t = {};
    GetTextExtentPoint32W(dc, s.c_str(), (int)s.size(), &t);
    SelectObject(dc, old); ReleaseDC(w, dc);
    return t.cx;
}
// Linkove ikonky radku (mrizka 24 x 24): \1 FPS (tachometr), \2 GPU (karta), \3 CPU (cip)
static void overlayIcon(RGBQUAD* px, int width, int height, wchar_t id, float x0, float y0, float size, int gray, float alpha, bool thin = false /* v nabidce: linky jako u ostatnich ikon */) {
    struct Seg { float ax, ay, bx, by; };
    std::vector<Seg> s;
    auto line = [&](float ax, float ay, float bx, float by) { s.push_back({ ax, ay, bx, by }); };
    auto rect = [&](float l, float t, float r, float b) { line(l, t, r, t); line(r, t, r, b); line(r, b, l, b); line(l, b, l, t); };
    auto arc = [&](float cx, float cy, float r, float from, float to) {
        for (int i = 0; i < 24; ++i) {
            float a = (from + (to - from) * i / 24) * 0.0174533f, b = (from + (to - from) * (i + 1) / 24) * 0.0174533f;
            line(cx + r * cosf(a), cy + r * sinf(a), cx + r * cosf(b), cy + r * sinf(b));
        }
    };
    if (id == 1) { arc(12, 14, 9, 150, 390); line(12, 14, 16.5f, 8.5f); arc(12, 14, 1, 0, 360); }
    else if (id == 2) {
        line(3, 4, 3, 20); rect(3, 7, 21, 17); arc(15, 12, 3, 0, 360);
        line(6.5f, 10, 6.5f, 14); line(9.5f, 10, 9.5f, 14); line(7, 17, 7, 19.5f); line(7, 19.5f, 12, 19.5f); line(12, 19.5f, 12, 17);
    } else {
        rect(6, 6, 18, 18); rect(10, 10, 14, 14);
        for (float p : { 9.0f, 15.0f }) { line(p, 3, p, 6); line(p, 18, p, 21); line(3, p, 6, p); line(18, p, 21, p); }
    }
    float k = size / 24, half = thin ? std::max(0.6f, 0.65f * k) : std::max(0.8f, 0.85f * k);
    for (int y = std::max(0, (int)y0 - 1); y < std::min(height, (int)(y0 + size) + 2); ++y)
        for (int x = std::max(0, (int)x0 - 1); x < std::min(width, (int)(x0 + size) + 2); ++x) {
            float d = 1e9f, qx = x + 0.5f - x0, qy = y + 0.5f - y0;
            for (auto& g : s) {
                float ax = g.ax * k, ay = g.ay * k, vx = g.bx * k - ax, vy = g.by * k - ay, len = vx * vx + vy * vy;
                float t = len > 0 ? std::min(1.0f, std::max(0.0f, ((qx - ax) * vx + (qy - ay) * vy) / len)) : 0;
                d = std::min(d, hypotf(qx - ax - t * vx, qy - ay - t * vy));
            }
            float a = std::min(1.0f, std::max(0.0f, half + 0.5f - d)) * alpha;
            if (a <= 0) continue;
            RGBQUAD& p = px[y * width + x]; // premultiplikovana alfa
            BYTE c = (BYTE)(gray * a + p.rgbBlue * (1 - a)), g = (BYTE)(gray * a + p.rgbGreen * (1 - a)), r = (BYTE)(gray * a + p.rgbRed * (1 - a));
            p = { c, g, r, (BYTE)(255 * a + p.rgbReserved * (1 - a)) };
        }
}
static int iconSize(HWND w, HFONT font) { return overlayWidth(w, font, L"000") * 3 / 5 + 2; }
// Sirky sloupcu tabulky (bunky radku oddelene '\t'); cislice se meri jako nuly, at sirka neposkakuje
static std::vector<int> columnWidths(HWND w, HFONT font, const std::vector<OverlayText>& rows) {
    std::vector<int> cols;
    for (auto& r : rows) {
        size_t a = 0, i = 0;
        for (;;) {
            size_t b = r.text.find(L'\t', a);
            wstring cell = r.text.substr(a, b == wstring::npos ? b : b - a);
            for (auto& ch : cell) if (ch >= L'0' && ch <= L'9') ch = L'0';
            if (i == cols.size()) cols.push_back(0);
            cols[i] = std::max(cols[i], !cell.empty() && cell[0] < 32 ? iconSize(w, font) * 7 / 5 /* s mezerou pred popiskem */ : overlayWidth(w, font, cell)); ++i;
            if (b == wstring::npos) break;
            a = b + 1;
        }
    }
    return cols;
}
// Prekryv nad hrou: polopruhledne tmave pozadi se zaoblenymi rohy a okrajem, text plne kryci.
// Pruhlednost kreslime sami po pixelech (UpdateLayeredWindow), acrylic u vrstveneho okna nefunguje.
static void overlayRender(HWND w, HFONT font, const std::vector<OverlayText>& parts, bool rows = false /* kazda cast na vlastnim radku */) {
    RECT wr; GetWindowRect(w, &wr);
    int width = wr.right - wr.left, height = wr.bottom - wr.top;
    BITMAPINFO bi = {};
    bi.bmiHeader = { sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB };
    RGBQUAD* px = nullptr;
    HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, (void**)&px, nullptr, 0);
    if (bmp) {
        HGDIOBJ oldBmp = SelectObject(dc, bmp);
        float radius = std::min(height * 0.24f, 14.0f * GetDpiForSystem() / 96), bg = 0.5f /* kryti pozadi */, edge = 0.7f;
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                // vzdalenost od okraje zaobleneho obdelniku (zaporna = uvnitr)
                float dx = fabsf(x + 0.5f - width / 2.0f) - (width / 2.0f - radius), dy = fabsf(y + 0.5f - height / 2.0f) - (height / 2.0f - radius);
                float d = hypotf(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) - radius;
                float cover = std::min(1.0f, std::max(0.0f, 0.5f - d));
                bool border = d > -1.2f;
                float al = cover * (border ? edge : bg), gray = border ? 130.0f : 18.0f;
                BYTE c = (BYTE)(gray * al);
                px[y * width + x] = { c, c, c, (BYTE)(255 * al) };
            }
        HGDIOBJ oldFont = SelectObject(dc, font);
        HTHEME th = OpenThemeData(w, L"Window");
        int total = 0;
        std::vector<int> cols;
        if (rows) { cols = columnWidths(w, font, parts); for (int c : cols) total += c; }
        else for (auto& p : parts) total += overlayWidth(w, font, p.text);
        int left = (width - total) / 2;
        int lineH = rows ? height * 10 / (10 * (int)parts.size() + 6) : height; // okraj nahore a dole 0,3 radku
        RECT t = { left, rows ? (height - lineH * (int)parts.size()) / 2 : 0, width, height };
        if (rows) t.bottom = t.top + lineH;
        if (rows) {
            float size = (float)iconSize(w, font);
            int r = 0;
            for (auto& p : parts) {
                if (!p.text.empty() && p.text[0] < 32) {
                    float y = t.top + lineH * r + (lineH - size) / 2;
                    overlayIcon(px, width, height, p.text[0], left + 1.0f, y + 2, size, 0, 0.8f); // stin
                    overlayIcon(px, width, height, p.text[0], (float)left, y, size, 255, 1.0f);
                }
                ++r;
            }
        }
        for (auto& p : parts) {
            DTTOPTS o = { sizeof(o) };
            o.dwFlags = DTT_COMPOSITED | DTT_TEXTCOLOR;
            auto draw = [&](RECT at, COLORREF color) {
                o.crText = color;
                size_t a = 0, i = 0;
                for (;;) { // po bunkach, kazdy sloupec zacina na pevnem miste
                    size_t b = p.text.find(L'\t', a);
                    int len = (int)((b == wstring::npos ? p.text.size() : b) - a);
                    if (len > 0 && p.text[a] >= 32) DrawThemeTextEx(th, dc, 0, 0, p.text.c_str() + a, len, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX, &at, &o);
                    if (b == wstring::npos) break;
                    at.left += cols[i++]; a = b + 1;
                }
            };
            RECT shadow = t; OffsetRect(&shadow, 1, 2);
            draw(shadow, RGB(0, 0, 0)); // stin drzi citelnost i na svetlem pozadi
            draw(t, p.color);
            if (rows) OffsetRect(&t, 0, lineH);
            else t.left += overlayWidth(w, font, p.text);
        }
        CloseThemeData(th);
        SIZE size = { width, height }; POINT src = { 0, 0 };
        BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        UpdateLayeredWindow(w, screen, nullptr, &size, dc, &src, 0, &blend, ULW_ALPHA);
        SelectObject(dc, oldFont); SelectObject(dc, oldBmp); DeleteObject(bmp);
    }
    DeleteDC(dc); ReleaseDC(nullptr, screen);
}
