// Vyrez: kresleni listy a nabidky, jejich rozlozeni.
// ---- kresleni listy: vyhlazene primo do pixelu
static void snipPut(int x, int y, COLORREF c, float a) {
    Snip& s = g_snip;
    if (x < 0 || y < 0 || x >= s.w || y >= s.h || a <= 0) return;
    DWORD& p = s.backPixels[(size_t)y * s.w + x];
    int b = (int)(GetBValue(c) * a + (p & 255) * (1 - a)), g = (int)(GetGValue(c) * a + ((p >> 8) & 255) * (1 - a)), r = (int)(GetRValue(c) * a + ((p >> 16) & 255) * (1 - a));
    p = 0xFF000000 | (r << 16) | (g << 8) | b;
}
static void snipRound(const RECT& r, float radius, COLORREF color, float alpha = 1.0f, COLORREF edge = CLR_INVALID) {
    float cx = (r.left + r.right) / 2.0f, cy = (r.top + r.bottom) / 2.0f;
    for (int y = r.top; y < r.bottom; ++y)
        for (int x = r.left; x < r.right; ++x) {
            float dx = fabsf(x + 0.5f - cx) - ((r.right - r.left) / 2.0f - radius), dy = fabsf(y + 0.5f - cy) - ((r.bottom - r.top) / 2.0f - radius);
            float d = hypotf(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) - radius;
            float cover = std::min(1.0f, std::max(0.0f, 0.5f - d));
            snipPut(x, y, color, cover * alpha);
            if (edge != CLR_INVALID && d > -1.2f) snipPut(x, y, edge, cover * 0.14f);
        }
}
// acrylic: rozmazany obsah pod plochou (obraz stoji, takze staci jednou zmensit a zvetsit), tonovani, okraj
static void snipAcrylic(const RECT& r, float radius, COLORREF tint = RGB(32, 32, 32), float cover = 0.78f) {
    Snip& s = g_snip;
    int w = r.right - r.left, h = r.bottom - r.top, k = 16, sw = w / k + 2, sh = h / k + 2;
    std::vector<float> small((size_t)sw * sh * 3, 0), count((size_t)sw * sh, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            int px = r.left + x, py = r.top + y;
            if (px < 0 || py < 0 || px >= s.w || py >= s.h) continue;
            DWORD p = s.backPixels[(size_t)py * s.w + px];
            size_t i = (size_t)(y / k) * sw + x / k;
            small[i * 3] += (p >> 16) & 255; small[i * 3 + 1] += (p >> 8) & 255; small[i * 3 + 2] += p & 255; count[i] += 1;
        }
    for (size_t i = 0; i < count.size(); ++i) if (count[i] > 0) for (int c = 0; c < 3; ++c) small[i * 3 + c] /= count[i];
    for (size_t i = 0; i < count.size(); ++i) if (count[i] == 0 && i > 0) for (int c = 0; c < 3; ++c) small[i * 3 + c] = small[(i - 1) * 3 + c];
    float cx = w / 2.0f, cy = h / 2.0f;
    int maxX = (w - 1) / k, maxY = (h - 1) / k;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float fx = std::min((float)maxX, std::max(0.0f, (x + 0.5f) / k - 0.5f)), fy = std::min((float)maxY, std::max(0.0f, (y + 0.5f) / k - 0.5f));
            int x0 = (int)fx, y0 = (int)fy, x1 = std::min(x0 + 1, maxX), y1 = std::min(y0 + 1, maxY);
            float tx = fx - x0, ty = fy - y0, v[3];
            for (int c = 0; c < 3; ++c)
                v[c] = (small[((size_t)y0 * sw + x0) * 3 + c] * (1 - tx) + small[((size_t)y0 * sw + x1) * 3 + c] * tx) * (1 - ty)
                     + (small[((size_t)y1 * sw + x0) * 3 + c] * (1 - tx) + small[((size_t)y1 * sw + x1) * 3 + c] * tx) * ty;
            float dx = fabsf(x + 0.5f - cx) - (cx - radius), dy = fabsf(y + 0.5f - cy) - (cy - radius);
            float d = hypotf(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) - radius;
            snipPut(r.left + x, r.top + y, RGB((int)v[0], (int)v[1], (int)v[2]), std::min(1.0f, std::max(0.0f, 0.5f - d)));
        }
    snipRound(r, radius, tint, cover, RGB(255, 255, 255));
}
static int sx(int v) { return MulDiv(v, g_snip.unit, 44); }
// ikonky ze Segoe Fluent Icons (jako Vystrizky); "text z obrazku" v pismu neni, ten kreslime
static void snipIcon(int id, const RECT& at, COLORREF color) {
    static const wchar_t* GLYPH[SN_COUNT] = { L"\uE722", L"\uE714", L"\uF407", L"\uF7ED", L"\uE9A6", L"\uF408", nullptr, L"\uE711", nullptr, L"\uE916", L"\uE916", L"\uE916" };
    Snip& s = g_snip;
    if (GLYPH[id]) {
        RECT r = at;
        SelectObject(s.back, s.icons); SetBkMode(s.back, TRANSPARENT); SetTextColor(s.back, color);
        DrawTextW(s.back, GLYPH[id], 1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
        GdiFlush();
        return;
    }
    static const float SEG[][4] = { { 3, 7, 3, 3 }, { 3, 3, 7, 3 }, { 17, 3, 21, 3 }, { 21, 3, 21, 7 }, { 21, 17, 21, 21 }, { 21, 21, 17, 21 }, { 7, 21, 3, 21 }, { 3, 21, 3, 17 }, { 7.5f, 8.5f, 16.5f, 8.5f }, { 7.5f, 12, 16.5f, 12 }, { 7.5f, 15.5f, 13, 15.5f } };
    float size = (float)sx(18), k = size / 24, x0 = (at.left + at.right - size) / 2, y0 = (at.top + at.bottom - size) / 2, half = std::max(0.6f, 0.65f * k);
    for (int y = (int)y0 - 2; y < (int)(y0 + size) + 3; ++y)
        for (int x = (int)x0 - 2; x < (int)(x0 + size) + 3; ++x) {
            float d = 1e9f, qx = x + 0.5f - x0, qy = y + 0.5f - y0;
            for (auto& g : SEG) {
                float ax = g[0] * k, ay = g[1] * k, vx = g[2] * k - ax, vy = g[3] * k - ay, len = vx * vx + vy * vy;
                float t = len > 0 ? std::min(1.0f, std::max(0.0f, ((qx - ax) * vx + (qy - ay) * vy) / len)) : 0;
                d = std::min(d, hypotf(qx - ax - t * vx, qy - ay - t * vy));
            }
            snipPut(x, y, color, std::min(1.0f, std::max(0.0f, half + 0.5f - d)));
        }
}

static bool snipShown(int id) {
    Snip& s = g_snip;
    if (id >= SN_D3) return s.menu && !s.video; // video ma odpocet vzdy
    if (snipInMenu(id)) return s.menu && !(s.video && id >= SN_FREE); // polozky nabidky
    return true;
}
static const wchar_t* snipName(int id);
static void snipLayout() {
    Snip& s = g_snip;
    int width = sx(10 + 76 + 12 + 56 + 17 + 36 + 10), height = sx(50);
    POINT c; GetCursorPos(&c);
    static RECT mon;
    if (IsRectEmpty(&s.bar)) mon = snipMonitor({ c.x - s.origin.x, c.y - s.origin.y }); // lista se pri prepnuti nestehuje
    int x = (mon.left + mon.right - width) / 2, y = mon.top + sx(22), top = y + sx(9), bottom = top + sx(32);
    s.bar = { x, y, x + width, y + height };
    for (auto& r : s.button) r = {};
    auto place = [&](int id, int& at, int w) { s.button[id] = { at, top, at + sx(w), bottom }; at += sx(w); };
    x += sx(10);
    s.seg = { x, top, x + sx(76), bottom };
    place(SN_PHOTO, x, 38); place(SN_VIDEO, x, 38);
    x += sx(12); place(SN_MODE, x, 56);
    x += sx(17); place(SN_CLOSE, x, 36);
    s.list = {};
    if (!s.menu) return;
    int left = s.button[SN_MODE].left - sx(4), row = y + sx(9), rows = s.video ? 3 : 5;
    int wide = sx(160); // delsi preklady nabidku rozsiri
    SelectObject(s.back, s.font);
    for (int id = SN_RECT; id <= SN_D10; ++id) {
        if (!snipInMenu(id)) continue;
        SIZE size; const wchar_t* name = snipName(id);
        if (GetTextExtentPoint32W(s.back, name, lstrlenW(name), &size)) wide = std::max(wide, (int)size.cx + sx(36 + 5 + 16));
    }
    s.list = { left, y + sx(3), left + wide, y + sx(11) + rows * sx(37) + (s.video ? 0 : sx(9) + 3 * sx(37)) };
    for (int id = SN_RECT; id <= SN_TEXT; ++id)
        if (snipShown(id)) { s.button[id] = { left + sx(5), row, s.list.right - sx(5), row + sx(33) }; row += sx(37); }
    row += sx(9); // oddelovac
    for (int id = SN_D3; id < SN_COUNT; ++id)
        if (snipShown(id)) { s.button[id] = { left + sx(5), row, s.list.right - sx(5), row + sx(33) }; row += sx(37); }
}
static int snipHit(POINT p) { // nabidka lezi nad listou
    Snip& s = g_snip;
    if (s.menu && PtInRect(&s.list, p)) {
        for (int i = 0; i < SN_COUNT; ++i) if (snipInMenu(i) && PtInRect(&s.button[i], p)) return i;
        return -1;
    }
    for (int i = 0; i < SN_COUNT; ++i) if (!snipInMenu(i) && PtInRect(&s.button[i], p)) return i;
    return -1;
}
static bool snipOnBar(POINT p) { return PtInRect(&g_snip.bar, p) || (g_snip.menu && PtInRect(&g_snip.list, p)); }
static const wchar_t* snipName(int id) {
    switch (id) {
    case SN_PHOTO: return T(L"Photo");
    case SN_VIDEO: {
        static wstring busy;
        busy = keyParen(T(L"Already recording"), HOTKEY_REC);
        return recording() ? busy.c_str() : T(L"Video");
    }
    case SN_RECT: return T(L"Rectangle");
    case SN_FREE: return T(L"Freeform");
    case SN_WINDOW: return T(L"Window");
    case SN_FULL: return T(L"Full screen");
    case SN_TEXT: return T(L"Text from image");
    case SN_D3: return T(L"In 3 s");
    case SN_D5: return T(L"In 5 s");
    case SN_D10: return T(L"In 10 s");
    default: return T(L"Close (Esc)");
    }
}
static void snipText14(const wchar_t* text, RECT r, UINT format) {
    Snip& s = g_snip;
    GdiFlush();
    SelectObject(s.back, s.font); SetBkMode(s.back, TRANSPARENT); SetTextColor(s.back, RGB(255, 255, 255));
    DrawTextW(s.back, text, -1, &r, format | DT_VCENTER | DT_SINGLELINE);
}
static void snipBar() {
    Snip& s = g_snip;
    const COLORREF white = RGB(255, 255, 255);
    float corner = (float)sx(4);
    GdiFlush();
    snipAcrylic(s.bar, (float)sx(8));
    snipRound(s.seg, corner, white, 0.03f, white); // prepinac foto / video (Segmented)
    for (int i : { SN_PHOTO, SN_VIDEO, SN_MODE, SN_CLOSE }) {
        RECT at = s.button[i];
        bool checked = i == (s.video ? SN_VIDEO : SN_PHOTO);
        if (checked) {
            snipRound(at, corner, white, 0.09f, white);
            int cx = (at.left + at.right) / 2;
            snipRound({ cx - sx(8), at.bottom - sx(3), cx + sx(8), at.bottom }, sx(3) / 2.0f, s.accent);
        } else if (i == s.hover || (i == SN_MODE && s.menu)) snipRound(at, corner, white, 0.07f);
        if (i == SN_MODE) {
            RECT icon = { at.left + sx(4), at.top, at.left + sx(34), at.bottom }, chevron = { at.left + sx(34), at.top, at.right - sx(4), at.bottom };
            snipIcon(s.area, icon, white);
            SelectObject(s.back, s.small); SetTextColor(s.back, white);
            DrawTextW(s.back, L"\uE70D", 1, &chevron, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
            GdiFlush();
        } else snipIcon(i, at, white);
    }
    int line = s.button[SN_CLOSE].left - sx(9);
    snipRound({ line, s.bar.top + sx(14), line + std::max(1, sx(1)), s.bar.bottom - sx(14) }, 0, white, 0.12f);
    if (s.menu) {
        snipAcrylic(s.list, (float)sx(8), RGB(44, 44, 44), 0.9f); // vysouvaci nabidka je ve Windows svetlejsi nez lista
        if (!s.video) { // oddelovac pred zpozdenim, stejne odsazeny jako zvyrazneni
            int y = s.button[SN_D3].top - sx(7);
            snipRound({ s.list.left + sx(5), y, s.list.right - sx(5), y + std::max(1, sx(1)) }, 0, white, 0.12f);
        }
        for (int i = 0; i < SN_COUNT; ++i) {
            if (!snipInMenu(i) || !snipShown(i)) continue;
            RECT at = s.button[i];
            bool chosen = i == s.area; // zpozdeni jsou jednorazove akce, nezustavaji vybrana
            if (chosen || i == s.hover) snipRound(at, corner, white, i == s.hover ? 0.09f : 0.06f);
            if (chosen) snipRound({ at.left, (at.top + at.bottom) / 2 - sx(8), at.left + sx(3), (at.top + at.bottom) / 2 + sx(8) }, sx(3) / 2.0f, s.accent);
            snipIcon(i, { at.left + sx(9), at.top, at.left + sx(31), at.bottom }, white);
            snipText14(snipName(i), { at.left + sx(36), at.top, at.right, at.bottom }, DT_LEFT);
        }
        return;
    }
    if (s.hover < 0) return;
    const wchar_t* text = s.hover == SN_MODE ? T(L"Snip area") : snipName(s.hover);
    SelectObject(s.back, s.font);
    SIZE size; GetTextExtentPoint32W(s.back, text, lstrlenW(text), &size);
    int cx = (s.button[s.hover].left + s.button[s.hover].right) / 2;
    RECT tip = { cx - size.cx / 2 - sx(9), s.bar.bottom + sx(6), cx + size.cx / 2 + sx(9), s.bar.bottom + sx(16) + size.cy };
    GdiFlush();
    snipAcrylic(tip, (float)sx(4));
    snipText14(text, tip, DT_CENTER);
}
