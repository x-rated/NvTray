// Vlastni kresleni kontextove nabidky s Acrylic pozadim, vzhled podle nabidek Windows 11.
struct MItem { wstring text, key; bool sub, sep, pad, radio; wchar_t icon; int iconX, textX; };
static std::vector<std::unique_ptr<MItem>> g_items;
static HHOOK g_menuHook;
constexpr int MENU_INSET = 5; // odsazeni od okraje (v 96dpi bodech): zvyrazneni, oddelovace, nahore a dole
static HFONT g_menuFont, g_menuBold, g_menuKey, g_menuIcon, g_menuGlyph;
static bool g_menuDark;

static std::vector<HWND> g_menuWnds; // v poradi otevirani

// nabidka, ze ktere tahle vyjizdi (posledni viditelna pred ni), jinak nullptr
static HWND parentMenu(HWND w) {
    HWND parent = nullptr;
    for (HWND h : g_menuWnds) {
        if (h == w) break;
        if (IsWindowVisible(h)) parent = h;
    }
    return parent;
}

// podnabidka prekryje rodice o kus vic, jako ve Windows
static void overlapParent(HWND w, WINDOWPOS* p) {
    HWND parent = parentMenu(w);
    if (!parent || (p->flags & SWP_NOMOVE)) return;
    RECT pr, wr; GetWindowRect(parent, &pr); GetWindowRect(w, &wr);
    int cx = (p->flags & SWP_NOSIZE) ? wr.right - wr.left : p->cx;
    bool right = p->x + cx / 2 > (pr.left + pr.right) / 2;
    p->x = right ? pr.right - dp(6) : pr.left - cx + dp(6);
}

static void acrylicWindow(HWND w) {
    bool isSub = parentMenu(w) != nullptr;
    // barvy okraje podle nabidek Windows: podnabidka ho ma o neco vyraznejsi
    COLORREF border = g_menuDark ? (isSub ? RGB(72, 72, 72) : RGB(58, 58, 58)) : (isSub ? RGB(224, 224, 224) : RGB(237, 237, 237));
    acrylic(w, g_menuDark ? 0xB8262626u : 0xD8F9F9F9u, g_menuDark, border);
}

// okraj okna nabidky vyplnime cernou = pro DWM pruhledna
static void clearFrame(HWND w, HDC dc) {
    RECT wr, cr; GetWindowRect(w, &wr); GetClientRect(w, &cr);
    POINT p = { 0, 0 }; ClientToScreen(w, &p);
    OffsetRect(&cr, p.x - wr.left, p.y - wr.top);
    OffsetRect(&wr, -wr.left, -wr.top);
    int saved = SaveDC(dc);
    ExcludeClipRect(dc, cr.left, cr.top, cr.right, cr.bottom);
    FillRect(dc, &wr, (HBRUSH)GetStockObject(BLACK_BRUSH));
    RestoreDC(dc, saved);
}

static LRESULT CALLBACK menuWndProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    WNDPROC old = (WNDPROC)GetPropW(w, L"NvTrayOld");
    if (msg == WM_NCPAINT) {
        HDC dc = GetWindowDC(w); clearFrame(w, dc); ReleaseDC(w, dc);
        return 0;
    }
    if (msg == WM_NCDESTROY) { SetWindowLongPtrW(w, GWLP_WNDPROC, (LONG_PTR)old); RemovePropW(w, L"NvTrayOld"); }
    LRESULT r = CallWindowProcW(old, w, msg, wp, lp);
    if (msg == WM_CREATE) acrylicWindow(w);
    if (msg == WM_WINDOWPOSCHANGING) overlapParent(w, (WINDOWPOS*)lp);
    if (msg == WM_PRINT) clearFrame(w, (HDC)wp);
    return r;
}

static LRESULT CALLBACK menuHook(int code, WPARAM wp, LPARAM lp) {
    if (code == HCBT_CREATEWND) {
        HWND w = (HWND)wp;
        wchar_t cls[16];
        if (GetClassNameW(w, cls, 16) && !lstrcmpW(cls, L"#32768")) {
            SetPropW(w, L"NvTrayOld", (HANDLE)GetWindowLongPtrW(w, GWLP_WNDPROC));
            SetWindowLongPtrW(w, GWLP_WNDPROC, (LONG_PTR)menuWndProc);
            g_menuWnds.push_back(w);
        }
    }
    return CallNextHookEx(g_menuHook, code, wp, lp);
}

// ikonky ze systemoveho pisma Segoe Fluent Icons, stejne jako nabidky Windows
static wchar_t menuIcon(const wstring& t) {
    const struct { const wchar_t* text; wchar_t icon; } map[] = {
        { T(L"Add application…"), 0xE710 }, 
        { T(L"Stop recording"), 0xE71A }, { T(L"Instant replay"), 0xE81C },
        { T(L"Statistics"), 0xE9D9 }, { L"FPS", 8 }, { L"GPU", 9 }, { L"CPU", 10 }, /* 8-10 = stejne kresby jako v overlayi */ { T(L"Screenshots and recording"), 0xE7C8 }, { T(L"Settings"), 0xE713 }, { T(L"Exit"), 0xE7E8 }, { T(L"About"), 0xE946 },
        { T(L"Start with Windows"), 0xE7B5 }, { T(L"Monitor colors"), 0xE790 }, { T(L"Maximum GPU limits"), 0xEC4A }, { T(L"Automatic OC"), 0xE945 },
        { T(L"Check for updates"), 0xE895 }, { T(L"Recorded sound"), 0xE767 }, { T(L"All system sound"), 0xE767 }, { T(L"Game only"), 0xE7FC }, { T(L"Overlay in screenshots and videos"), 0xE7B3 },
        { T(L"Off"), 0xE711 }, { L"1 min", 0xE823 }, { L"5 min", 0xE823 }, { L"10 min", 0xE823 },
        { T(L"Top left"), 1 }, { T(L"Top center"), 2 }, { T(L"Top right"), 3 },
        { T(L"Bottom left"), 4 }, { T(L"Bottom center"), 5 }, { T(L"Bottom right"), 6 },
        { L"Smooth Motion", 0xE768 }, { L"RTX Dynamic Vibrance", 0xE790 }, { T(L"Intensity"), 0xE706 },
        { T(L"Saturation"), 7 }, { T(L"Remove and restore defaults"), 0xE74D },
        { L"RGB 8 bit", 0xE790 }, { L"RGB 10 bit", 0xE790 },
        { T(L"Copy to clipboard"), 0xE8C8 }, { T(L"Screenshots"), 0xE722 }, { T(L"Videos"), 0xE714 },
        { T(L"Microphone"), 0xE720 }, { T(L"Mix with game sound"), 0xE9E9 }, { T(L"Separate track"), 0xE8D6 } };
    for (auto& i : map) if (t == i.text) return i.icon;
    if (!t.compare(0, wcslen(T(L"Save the last ")), T(L"Save the last "))) return 0xE74E;
    if (!t.compare(0, wcslen(T(L"Download new driver ")), T(L"Download new driver "))) return 0xE896;
    if (!t.compare(0, wcslen(T(L"Download NvTray ")), T(L"Download NvTray "))) return 0xE896;
    for (const wchar_t* start : { T(L"Download ffmpeg "), T(L"Downloading ffmpeg… ") })
        if (!t.compare(0, wcslen(start), start)) return 0xE896;
    if (t.size() > 4 && !lstrcmpiW(t.c_str() + t.size() - 4, L".exe")) return 0xE7FC;
    return 0;
}

// prazdny radek nahore a dole = stejne odsazeni, jake maji nabidky Windows
static void addPad(HMENU m, UINT pos) {
    auto it = std::make_unique<MItem>();
    it->sep = it->pad = true;
    MENUITEMINFOW s = { sizeof(s) };
    s.fMask = MIIM_FTYPE | MIIM_DATA | MIIM_STATE;
    s.fType = MFT_SEPARATOR | MFT_OWNERDRAW; s.fState = MFS_DISABLED;
    s.dwItemData = (ULONG_PTR)it.get();
    InsertMenuItemW(m, pos, TRUE, &s);
    g_items.push_back(std::move(it));
}

// percentIcon = ikonka nadrazene polozky (Intenzita / Saturace) pro jeji hodnoty v %
static void ownerDraw(HMENU m, wchar_t percentIcon = 0) {
    std::vector<MItem*> list;
    bool icons = false, checks = false;
    for (int i = 0, n = GetMenuItemCount(m); i < n; ++i) {
        wchar_t buf[512] = L"";
        MENUITEMINFOW mi = { sizeof(mi) };
        mi.fMask = MIIM_STRING | MIIM_FTYPE | MIIM_SUBMENU | MIIM_STATE;
        mi.dwTypeData = buf; mi.cch = 512;
        if (!GetMenuItemInfoW(m, i, TRUE, &mi)) continue;
        auto it = std::make_unique<MItem>();
        it->sep = (mi.fType & MFT_SEPARATOR) != 0;
        it->sub = mi.hSubMenu != nullptr;
        if (!it->sep) it->text = buf;
        size_t tab = it->text.find(L'\t');
        if (tab != wstring::npos) { it->key = it->text.substr(tab + 1); it->text.resize(tab); }
        it->icon = it->sep ? 0 : menuIcon(it->text);
        if (!it->sep && !it->icon && it->sub) it->icon = 0xE7F4; // monitory v Barvach monitoru
        // zatrzitko maji jen prepinace zap/vyp, vyber z vice moznosti ma puntik
        it->radio = it->text != T(L"Screenshots") && it->text != T(L"Videos") && it->text != T(L"Overlay in screenshots and videos") && it->text != L"FPS" && it->text != L"GPU" && it->text != L"CPU" && it->text != L"Smooth Motion" && it->text != L"RTX Dynamic Vibrance" && it->text != T(L"Start with Windows");
        if (!it->sep && it->text.size() > 2 && !it->text.compare(it->text.size() - 2, 2, L" %")) it->icon = percentIcon;
        if (mi.hSubMenu) ownerDraw(mi.hSubMenu, it->icon);
        icons = icons || it->icon;
        checks = checks || (mi.fState & MFS_CHECKED);
        list.push_back(it.get());
        MENUITEMINFOW s = { sizeof(s) };
        s.fMask = MIIM_FTYPE | MIIM_DATA;
        s.fType = mi.fType | MFT_OWNERDRAW;
        s.dwItemData = (ULONG_PTR)it.get();
        SetMenuItemInfoW(m, i, TRUE, &s);
        g_items.push_back(std::move(it));
    }
    // sloupce jako ve Windows: (zaskrtnuti) (ikonka) text
    for (MItem* it : list) {
        it->iconX = checks ? dp(30) : dp(12);
        it->textX = icons ? it->iconX + dp(28) : dp(34);
    }
    addPad(m, GetMenuItemCount(m));
    addPad(m, 0);
}

static void menuMeasure(MEASUREITEMSTRUCT* m) {
    MItem* it = (MItem*)m->itemData;
    if (it->sep) { m->itemHeight = it->pad ? dp(MENU_INSET) - dp(2) : dp(9); m->itemWidth = 0; return; }
    HDC dc = GetDC(g_wnd);
    HGDIOBJ old = SelectObject(dc, g_menuBold);
    SIZE t = {}, k = {};
    GetTextExtentPoint32W(dc, it->text.c_str(), (int)it->text.size(), &t);
    if (!it->key.empty()) { SelectObject(dc, g_menuKey); GetTextExtentPoint32W(dc, it->key.c_str(), (int)it->key.size(), &k); }
    SelectObject(dc, old); ReleaseDC(g_wnd, dc);
    m->itemHeight = dp(32);
    m->itemWidth = it->textX + t.cx + (k.cx ? dp(28) + k.cx : 0) + dp(it->sub || k.cx ? 36 : 14); // za zkratkou je vzdy misto na sipku, at jsou v jednom sloupci
}

// premultiplied ARGB pixely do bufferu
static void fillAlpha(RGBQUAD* px, int stride, int w, int h, RECT r, int radius, BYTE gray, BYTE alpha) {
    for (int y = std::max(0L, r.top); y < std::min<LONG>(h, r.bottom); ++y)
        for (int x = std::max(0L, r.left); x < std::min<LONG>(w, r.right); ++x) {
            int cx = x < r.left + radius ? r.left + radius - x : x >= r.right - radius ? x - (r.right - radius - 1) : 0;
            int cy = y < r.top + radius ? r.top + radius - y : y >= r.bottom - radius ? y - (r.bottom - radius - 1) : 0;
            if (cx * cx + cy * cy > radius * radius) continue;
            BYTE c = (BYTE)(gray * alpha / 255);
            px[y * stride + x] = { c, c, c, alpha };
        }
}

// vyhlazeny puntik (premultiplied)
static void fillDot(RGBQUAD* px, int stride, int w, int h, float cx, float cy, float r, BYTE gray) {
    for (int y = std::max(0, (int)(cy - r - 1)); y < std::min(h, (int)(cy + r + 2)); ++y)
        for (int x = std::max(0, (int)(cx - r - 1)); x < std::min(w, (int)(cx + r + 2)); ++x) {
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            float a = std::min(1.0f, std::max(0.0f, r + 0.5f - sqrtf(dx * dx + dy * dy)));
            if (a <= 0) continue;
            RGBQUAD& p = px[y * stride + x];
            auto mix = [&](BYTE old, int src) { return (BYTE)(src * a + old * (1 - a)); };
            p = { mix(p.rgbBlue, gray), mix(p.rgbGreen, gray), mix(p.rgbRed, gray), mix(p.rgbReserved, 255) };
        }
}

// poloha FPS ukazatele: obrazovka s vyplnenym obdelnikem na danem miste (0-2 nahore, 3-5 dole)
static void drawPosIcon(RGBQUAD* px, int stride, int w, int h, int x, int pos, BYTE fg) {
    int iw = dp(16), ih = dp(13), t = std::max(1, dp(1)), y = (h - ih) / 2;
    BYTE a = 230;
    fillAlpha(px, stride, w, h, { x, y, x + iw, y + t }, 0, fg, a);
    fillAlpha(px, stride, w, h, { x, y + ih - t, x + iw, y + ih }, 0, fg, a);
    fillAlpha(px, stride, w, h, { x, y + t, x + t, y + ih - t }, 0, fg, a);
    fillAlpha(px, stride, w, h, { x + iw - t, y + t, x + iw, y + ih - t }, 0, fg, a);
    int bw = dp(6), bh = dp(4), m = t + dp(1), col = pos % 3;
    int bx = col == 0 ? x + m : col == 1 ? x + (iw - bw) / 2 : x + iw - m - bw;
    int by = pos < 3 ? y + m : y + ih - m - bh;
    fillAlpha(px, stride, w, h, { bx, by, bx + bw, by + bh }, 0, fg, a);
}

// obrys kapky (saturace); Segoe Fluent Icons ma jen plnou
static void drawDropIcon(RGBQUAD* px, int stride, int w, int h, int x, BYTE gray) {
    float u = (float)dp(16), r = u * 0.34f, len = u * 0.55f, t = std::max(1.0f, u / 15.0f);
    float cx = x + u / 2, top = h / 2.0f - (len + r) / 2;
    float sa = r / len, ca = sqrtf(1 - sa * sa), side = len * ca;
    for (int j = std::max(0, (int)top - 1); j < std::min(h, (int)(top + len + r) + 2); ++j)
        for (int i = std::max(0, x - 1); i < std::min(w, x + (int)u + 2); ++i) {
            float dx = fabsf(i + 0.5f - cx), dy = j + 0.5f - top;
            // vzdalenost od obrysu: nahore rovne boky, dole kruznice
            float d = dx * sa + dy * ca < side ? dx * ca - dy * sa : sqrtf(dx * dx + (dy - len) * (dy - len)) - r;
            float a = std::min(1.0f, std::max(0.0f, t / 2 + 0.5f - fabsf(d)));
            if (a <= 0) continue;
            RGBQUAD& p = px[j * stride + i];
            auto mix = [&](BYTE old, int src) { return (BYTE)(src * a + old * (1 - a)); };
            p = { mix(p.rgbBlue, gray), mix(p.rgbGreen, gray), mix(p.rgbRed, gray), mix(p.rgbReserved, 255) };
        }
}

static void menuDraw(DRAWITEMSTRUCT* d) {
    MItem* it = (MItem*)d->itemData;
    RECT r = d->rcItem;
    int w = r.right - r.left, h = r.bottom - r.top;
    BP_PAINTPARAMS pp = { sizeof(pp), BPPF_ERASE, nullptr, nullptr };
    HDC dc = nullptr;
    HPAINTBUFFER buf = BeginBufferedPaint(d->hDC, &r, BPBF_TOPDOWNDIB, &pp, &dc);
    if (!buf) return;
    RGBQUAD* px = nullptr; int stride = 0;
    GetBufferedPaintBits(buf, &px, &stride);
    BYTE fg = g_menuDark ? 255 : 0;
    if (it->sep) {
        if (!it->pad) fillAlpha(px, stride, w, h, { dp(MENU_INSET), h / 2, w - dp(MENU_INSET), h / 2 + 1 }, 0, fg, g_menuDark ? 32 : 16);
    } else {
        if (d->itemState & ODS_SELECTED) fillAlpha(px, stride, w, h, { dp(MENU_INSET), dp(2), w - dp(MENU_INSET), h - dp(2) }, dp(4), fg, g_menuDark ? 28 : 10);
        HTHEME th = OpenThemeData(g_wnd, L"Menu");
        DTTOPTS o = { sizeof(o) };
        o.dwFlags = DTT_COMPOSITED | DTT_TEXTCOLOR;
        o.crText = g_menuDark ? RGB(245, 245, 245) : RGB(26, 26, 26);
        SelectObject(dc, (d->itemState & ODS_DEFAULT) ? g_menuBold : g_menuFont);
        auto text = [&](const wstring& s, RECT t, DWORD align) {
            DrawThemeTextEx(th, dc, 0, 0, s.c_str(), (int)s.size(), align | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX, &t, &o);
        };
        if ((d->itemState & ODS_CHECKED) && it->radio) fillDot(px, stride, w, h, (float)dp(16), h / 2.0f, dp(5) / 2.0f, g_menuDark ? 200 : 80);
        else if (d->itemState & ODS_CHECKED) { SelectObject(dc, g_menuGlyph); text(L"\uE73E", { r.left + dp(10), r.top, r.right, r.bottom }, DT_LEFT); }
        if (it->icon >= 1 && it->icon <= 6) drawPosIcon(px, stride, w, h, it->iconX, it->icon - 1, fg);
        else if (it->icon >= 8 && it->icon <= 10)
            overlayIcon(px, stride, h, (wchar_t)(it->icon - 7), (float)it->iconX, (h - dp(16)) / 2.0f, (float)dp(16), g_menuDark ? 245 : 26, 1.0f, true);
        else if (it->icon == 7) drawDropIcon(px, stride, w, h, it->iconX, g_menuDark ? 240 : 30);
        else if (it->icon) {
            SelectObject(dc, g_menuIcon);
            text(wstring(1, it->icon), { r.left + it->iconX, r.top, r.right, r.bottom }, DT_LEFT);
        }
        SelectObject(dc, (d->itemState & ODS_DEFAULT) ? g_menuBold : g_menuFont);
        text(it->text, { r.left + it->textX, r.top, r.right, r.bottom }, DT_LEFT);
        o.crText = g_menuDark ? RGB(190, 190, 190) : RGB(95, 95, 95);
        SelectObject(dc, g_menuKey);
        if (!it->key.empty()) text(it->key, { r.left, r.top, r.right - dp(36), r.bottom }, DT_RIGHT);
        if (it->sub) { SelectObject(dc, g_menuGlyph); text(L"\uE76C", { r.left, r.top, r.right - dp(14), r.bottom }, DT_RIGHT); }
        CloseThemeData(th);
    }
    EndBufferedPaint(buf, TRUE);
    // jinak by Windows pres polozku jeste nakreslil vlastni sipku podnabidky
    if (it->sub) ExcludeClipRect(d->hDC, r.left, r.top, r.right, r.bottom);
}

// pripravi nabidku pred TrackPopupMenu; po zavreni zavolat menuStyleEnd
static UINT menuStyle(HMENU m) {
    g_menuDark = systemDark();
    NONCLIENTMETRICSW nc = { sizeof(nc) };
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(nc), &nc, 0);
    LOGFONTW f = nc.lfMenuFont;
    lstrcpyW(f.lfFaceName, L"Segoe UI Variable Text");
    f.lfHeight = -dp(14); // nabidky Windows 11; lfMenuFont je starsich 12 px
    g_menuFont = CreateFontIndirectW(&f);
    f.lfWeight = FW_BOLD; g_menuBold = CreateFontIndirectW(&f);
    f.lfWeight = FW_NORMAL; f.lfHeight = -dp(12); g_menuKey = CreateFontIndirectW(&f);
    lstrcpyW(f.lfFaceName, L"Segoe Fluent Icons");
    f.lfHeight = -dp(16); g_menuIcon = CreateFontIndirectW(&f);
    f.lfHeight = -dp(12); g_menuGlyph = CreateFontIndirectW(&f);
    BufferedPaintInit();
    ownerDraw(m);
    MENUINFO mi = { sizeof(mi) };
    mi.fMask = MIM_BACKGROUND | MIM_APPLYTOSUBMENUS;
    mi.hbrBack = (HBRUSH)GetStockObject(BLACK_BRUSH);
    SetMenuInfo(m, &mi);
    g_menuHook = SetWindowsHookExW(WH_CBT, menuHook, nullptr, GetCurrentThreadId());
    return TPM_NOANIMATION;
}

static void menuStyleEnd() {
    UnhookWindowsHookEx(g_menuHook); g_menuHook = nullptr;
    BufferedPaintUnInit();
    for (HFONT f : { g_menuFont, g_menuBold, g_menuKey, g_menuIcon, g_menuGlyph }) DeleteObject(f);
    g_items.clear();
    g_menuWnds.clear();
}
