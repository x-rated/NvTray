// Tvary oken pro snimek okna: kazde okno se nasnima pres Windows Graphics Capture i s pruhlednosti (zaoblene
// rohy, okraj, nabidky). MinGW pro to hlavicky nema, rozhrani (poradi metod a IID) jsou z C++/WinRT hlavicek SDK.
#include <d3d11.h>
namespace shape {
struct SizeI { INT32 w, h; };
struct Item : ocr::Inspectable { // IGraphicsCaptureItem
    virtual HRESULT STDMETHODCALLTYPE get_DisplayName(void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Size(SizeI*) = 0;
};
struct Interop : IUnknown { // IGraphicsCaptureItemInterop
    virtual HRESULT STDMETHODCALLTYPE CreateForWindow(HWND, REFIID, void**) = 0;
};
struct Session : ocr::Inspectable { // IGraphicsCaptureSession
    virtual HRESULT STDMETHODCALLTYPE StartCapture() = 0;
};
struct SessionFlag : ocr::Inspectable { // IGraphicsCaptureSession2 (kurzor) a 3 (zluty ramecek)
    virtual HRESULT STDMETHODCALLTYPE get(bool*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put(bool) = 0;
};
struct Frame : ocr::Inspectable { // IDirect3D11CaptureFrame
    virtual HRESULT STDMETHODCALLTYPE get_Surface(IUnknown**) = 0;
};
struct Pool : ocr::Inspectable { // IDirect3D11CaptureFramePool
    virtual HRESULT STDMETHODCALLTYPE Recreate(void*, INT32, INT32, SizeI) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryGetNextFrame(Frame**) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_FrameArrived(void*, INT64*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_FrameArrived(INT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateCaptureSession(void*, Session**) = 0;
};
struct PoolStatics2 : ocr::Inspectable { // IDirect3D11CaptureFramePoolStatics2
    virtual HRESULT STDMETHODCALLTYPE CreateFreeThreaded(void*, int, INT32, SizeI, Pool**) = 0;
};
struct DxgiAccess : IUnknown { // IDirect3DDxgiInterfaceAccess
    virtual HRESULT STDMETHODCALLTYPE GetInterface(REFIID, void**) = 0;
};
struct Closable : ocr::Inspectable { virtual HRESULT STDMETHODCALLTYPE Close() = 0; };

static const IID IID_Interop = { 0x3628E81B, 0x3CAC, 0x4C60, { 0xB7, 0xF4, 0x23, 0xCE, 0x0E, 0x0C, 0x33, 0x56 } };
static const IID IID_Item = { 0x79C3F95B, 0x31F7, 0x4EC2, { 0xA4, 0x64, 0x63, 0x2E, 0xF5, 0xD3, 0x07, 0x60 } };
static const IID IID_Session2 = { 0x2C39AE40, 0x7D2E, 0x5044, { 0x80, 0x4E, 0x8B, 0x67, 0x99, 0xD4, 0xCF, 0x9E } };
static const IID IID_Session3 = { 0xF2CDD966, 0x22AE, 0x5EA1, { 0x95, 0x96, 0x3A, 0x28, 0x93, 0x44, 0xC3, 0xBE } };
static const IID IID_PoolStatics2 = { 0x589B103F, 0x6BBC, 0x5DF5, { 0xA9, 0x91, 0x02, 0xE2, 0x8B, 0x3B, 0x66, 0xD5 } };
static const IID IID_Access = { 0xA9B3D012, 0x3DF2, 0x4EE3, { 0xB8, 0xD1, 0x86, 0x95, 0xF4, 0x57, 0xD3, 0xC1 } };
static const IID IID_Closable = { 0x30D5A829, 0x7FA4, 0x4026, { 0x83, 0xBB, 0xD7, 0x5B, 0xAE, 0x4E, 0xA9, 0x9E } };
static const IID IID_Texture = { 0x6F15AAF2, 0xD208, 0x4E89, { 0x9A, 0xB4, 0x48, 0x95, 0x35, 0xD3, 0x4F, 0x9C } };
static const IID IID_Dxgi = { 0x54EC77FA, 0x1377, 0x44E6, { 0x8C, 0x32, 0x88, 0xFD, 0x5F, 0x44, 0xC8, 0x4C } };

struct Window {
    HWND hwnd, root;          // root = okno, ke kteremu patri (u nabidek), jinak hwnd
    RECT r;                   // souradnice zamrzleho obrazu, bez oriznuti
    std::vector<DWORD> px;    // BGRA s prednasobenou pruhlednosti, velikost r; prazdne = tvar se nepodarilo zjistit
};

template <class T> static void close(T*& p) { // uzavre a uvolni WinRT objekt
    if (!p) return;
    Closable* c = nullptr;
    if (SUCCEEDED(p->QueryInterface(IID_Closable, (void**)&c))) { c->Close(); c->Release(); }
    p->Release(); p = nullptr;
}

// Nabidky maji stin i jemny obrys nakresleny primo ve svem okne a oboji je poloprusvitne. Stin se zahodi.
// Obrys (pruh siroky reach kolem plne plochy) se podlozi barvou nabidky, takze na libovolnem pozadi vypada
// stejne. Vysledne znacky pro slozeni: 255 = plocha, 254 = obrys, mene = vyhlazena hrana.
static void preparePopup(std::vector<DWORD>& px, int w, int h, int reach) {
    if (px.empty()) return;
    const std::vector<DWORD> src = px;
    auto alpha = [&](int x, int y) { return src[(size_t)y * w + x] >> 24; };
    int first = 0;
    while (first < h && alpha(w / 2, first) < 200) ++first;
    unsigned outline = first > 0 && first < h ? alpha(w / 2, first - 1) : 0; // sila obrysu; 0 = zadny okraj kolem
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            DWORD p = src[(size_t)y * w + x], &out = px[(size_t)y * w + x];
            unsigned a = p >> 24;
            if (a >= 200) { out = p | 0xFF000000; continue; }
            out = 0;
            if (!a || !outline) continue;
            int best = reach * reach * 2 + 1;
            DWORD solid = 0;
            for (int j = std::max(0, y - reach); j <= std::min(h - 1, y + reach); ++j)
                for (int i = std::max(0, x - reach); i <= std::min(w - 1, x + reach); ++i) {
                    int d = (i - x) * (i - x) + (j - y) * (j - y);
                    if (d < best && alpha(i, j) >= 200) { best = d; solid = src[(size_t)j * w + i]; }
                }
            if (!solid) continue; // daleko od plochy: stin
            unsigned cover = a >= outline ? 254 : a * 254 / outline, under = 255 - outline;
            out = cover << 24;
            for (int k = 0; k < 24; k += 8) {
                unsigned v = std::min(255u, (unsigned)(((p >> k) & 255) * outline / a + ((solid >> k) & 255) * under / 255)); // obrys pres plochu
                out |= (v * cover / 255) << k; // zpet na prednasobene
            }
        }
}

// Ve snimku okna zustava v koutech za zaoblenim zbytek stinu od Windows. Spicka kouta ukazuje jeho silu
// (s malou rezervou), stred stejne hrany pruhlednost ramecku; co je mezi tim, se prepocita, at hrana
// zustane hladka. Stin je cerny, takze barvy (prednasobene) zustavaji, meni se jen pruhlednost.
static void trimCorners(std::vector<DWORD>& px, int w, int h) {
    if (px.empty() || w < 8 || h < 8) return;
    int n = std::min(32, std::min(w, h) / 2);
    for (int c = 0; c < 4; ++c) {
        bool right = c & 1, bottom = c > 1;
        unsigned tip = px[(size_t)(bottom ? h - 1 : 0) * w + (right ? w - 1 : 0)] >> 24;
        // vodorovna a svisla hrana nemaji stejnou pruhlednost; plati slabsi, aby se rovny ramecek nezmenil
        unsigned ref = std::min(px[(size_t)(bottom ? h - 1 : 0) * w + w / 2] >> 24, px[(size_t)(bottom ? h - 1 - n : n) * w + (right ? w - 1 : 0)] >> 24), low = tip + 20;
        if (tip >= 128 || ref <= low) continue; // ostry roh
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                DWORD& p = px[(size_t)(bottom ? h - 1 - j : j) * w + (right ? w - 1 - i : i)];
                unsigned a = p >> 24;
                if (a >= ref) continue;
                p = a <= low ? 0 : (p & 0xFFFFFF) | ((a - low) * ref / (ref - low)) << 24;
            }
    }
}

// nasnima vsechna okna najednou; co do 400 ms nedorazi, zustane bez tvaru
static void grab(std::vector<Window>& list) {
    HMODULE d3d = LoadLibraryExW(L"d3d11.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    HMODULE rt = LoadLibraryExW(L"combase.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!d3d || !rt || list.empty()) return;
    typedef HRESULT (WINAPI *ToWinRT)(IUnknown*, IUnknown**);
    auto create = (PFN_D3D11_CREATE_DEVICE)(void*)GetProcAddress(d3d, "D3D11CreateDevice");
    auto wrap = (ToWinRT)(void*)GetProcAddress(d3d, "CreateDirect3D11DeviceFromDXGIDevice");
    auto factory = (ocr::RoFactory)(void*)GetProcAddress(rt, "RoGetActivationFactory");
    auto str = (ocr::StrCreate)(void*)GetProcAddress(rt, "WindowsCreateString");
    auto del = (ocr::StrDelete)(void*)GetProcAddress(rt, "WindowsDeleteString");
    if (!create || !wrap || !factory || !str || !del) return;
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    {
        ocr::Ref<Interop> interop; ocr::Ref<PoolStatics2> pools;
        ocr::Ref<ID3D11Device> device; ocr::Ref<ID3D11DeviceContext> context; ocr::Ref<IUnknown> dxgi, winrt;
        auto get = [&](const wchar_t* name, REFIID iid, void** out) {
            ocr::HStr s = nullptr;
            if (FAILED(str(name, (UINT32)wcslen(name), &s))) return;
            factory(s, iid, out);
            del(s);
        };
        get(L"Windows.Graphics.Capture.GraphicsCaptureItem", IID_Interop, (void**)&interop.p);
        get(L"Windows.Graphics.Capture.Direct3D11CaptureFramePool", IID_PoolStatics2, (void**)&pools.p);
        if (interop.p && pools.p
            && SUCCEEDED(create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &device.p, nullptr, &context.p))
            && SUCCEEDED(device->QueryInterface(IID_Dxgi, (void**)&dxgi.p)) && SUCCEEDED(wrap(dxgi.p, &winrt.p))) {
            struct Job { Window* w; Item* item = nullptr; Pool* pool = nullptr; Session* session = nullptr; bool done = false; };
            std::vector<Job> jobs;
            for (auto& w : list) {
                Job j; j.w = &w;
                SizeI size = {};
                if (FAILED(interop->CreateForWindow(w.hwnd, IID_Item, (void**)&j.item)) || !j.item) continue;
                j.item->get_Size(&size);
                // jina velikost nez ramecek okna = nevime, kam obraz patri
                if (abs(size.w - (int)(w.r.right - w.r.left)) <= 2 && abs(size.h - (int)(w.r.bottom - w.r.top)) <= 2
                    && SUCCEEDED(pools->CreateFreeThreaded(winrt.p, 87 /* Bgra8 */, 1, size, &j.pool)) && j.pool
                    && SUCCEEDED(j.pool->CreateCaptureSession(j.item, &j.session)) && j.session) {
                    SessionFlag* f = nullptr;
                    if (SUCCEEDED(j.session->QueryInterface(IID_Session2, (void**)&f))) { f->put(false); f->Release(); }
                    if (SUCCEEDED(j.session->QueryInterface(IID_Session3, (void**)&f))) { f->put(false); f->Release(); }
                    if (FAILED(j.session->StartCapture())) j.done = true;
                } else j.done = true;
                jobs.push_back(j);
            }
            ULONGLONG until = GetTickCount64() + 400;
            for (bool waiting = true; waiting && GetTickCount64() < until;) {
                waiting = false;
                for (auto& j : jobs) {
                    if (j.done) continue;
                    Frame* frame = nullptr;
                    if (FAILED(j.pool->TryGetNextFrame(&frame)) || !frame) { waiting = true; continue; }
                    j.done = true;
                    ocr::Ref<IUnknown> surface; ocr::Ref<DxgiAccess> access; ocr::Ref<ID3D11Texture2D> texture, copy;
                    if (SUCCEEDED(frame->get_Surface(&surface.p)) && SUCCEEDED(surface->QueryInterface(IID_Access, (void**)&access.p))
                        && SUCCEEDED(access->GetInterface(IID_Texture, (void**)&texture.p))) {
                        D3D11_TEXTURE2D_DESC d;
                        texture->GetDesc(&d);
                        d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.MiscFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                        D3D11_MAPPED_SUBRESOURCE m;
                        if (SUCCEEDED(device->CreateTexture2D(&d, nullptr, &copy.p))) {
                            context->CopyResource(copy.p, texture.p);
                            if (SUCCEEDED(context->Map(copy.p, 0, D3D11_MAP_READ, 0, &m))) {
                                int w = j.w->r.right - j.w->r.left, h = j.w->r.bottom - j.w->r.top;
                                j.w->px.assign((size_t)w * h, 0);
                                for (int y = 0; y < h && y < (int)d.Height; ++y)
                                    memcpy(&j.w->px[(size_t)y * w], (const BYTE*)m.pData + (size_t)y * m.RowPitch, std::min<size_t>(w, d.Width) * 4);
                                context->Unmap(copy.p, 0);
                                if (j.w->root != j.w->hwnd) preparePopup(j.w->px, w, h, (int)(GetDpiForWindow(j.w->hwnd) + 48) / 96); // obrys ma 1 bod
                                else trimCorners(j.w->px, w, h);
                            }
                        }
                    }
                    close(frame);
                }
                if (waiting) Sleep(5);
            }
            for (auto& j : jobs) {
                close(j.session); close(j.pool);
                if (j.item) j.item->Release();
            }
        }
    }
    if (SUCCEEDED(com)) CoUninitialize();
}

// Pojistka pro neobvykla okna: uvnitr (bez okraje) musi byt aspon 90 % plochy neprusvitne, jinak by snimek
// vysel deravy nebo pruhledny a je lepsi obycejny vyrez.
static bool usable(const Window& m) {
    int w = m.r.right - m.r.left, h = m.r.bottom - m.r.top, b = 4;
    if (m.px.empty() || w <= 2 * b || h <= 2 * b) return false;
    size_t solid = 0;
    for (int y = b; y < h - b; ++y)
        for (int x = b; x < w - b; ++x) solid += (m.px[(size_t)y * w + x] >> 24) >= 200;
    return solid * 10 >= (size_t)(w - 2 * b) * (h - 2 * b) * 9;
}

// Slozi vysledek: tvar (pruhlednost) z oken, barvy uvnitr ze zamrzleho obrazu. members shora dolu.
// Vraci pixely shora dolu s nepredenasobenou pruhlednosti a v out jejich obdelnik v obraze.
static std::vector<DWORD> compose(const std::vector<const Window*>& members, const DWORD* screen, int sw, int sh, int corner, RECT& out) {
    SetRectEmpty(&out);
    RECT all = { 0, 0, sw, sh };
    for (const Window* m : members) {
        int w = m->r.right - m->r.left, h = m->r.bottom - m->r.top;
        RECT used = { w, h, 0, 0 };
        if (m->px.empty()) used = { 0, 0, w, h };
        else for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (m->px[(size_t)y * w + x] >> 24) used = { std::min<LONG>(used.left, x), std::min<LONG>(used.top, y), std::max<LONG>(used.right, x + 1), std::max<LONG>(used.bottom, y + 1) };
        if (used.right <= used.left) continue;
        OffsetRect(&used, m->r.left, m->r.top);
        RECT in;
        if (IntersectRect(&in, &used, &all)) UnionRect(&out, &out, &in);
    }
    int ow = out.right - out.left, oh = out.bottom - out.top;
    if (ow < 1 || oh < 1) return {};
    std::vector<DWORD> res((size_t)ow * oh, 0);
    for (int y = 0; y < oh; ++y)
        for (int x = 0; x < ow; ++x) {
            int X = x + out.left, Y = y + out.top;
            unsigned a = 0, c[3] = {};
            bool edge = false, top = true;
            unsigned popup = 0; // u nabidky nahore jeji znacka z preparePopup
            for (const Window* m : members) {
                if (X < m->r.left || Y < m->r.top || X >= m->r.right || Y >= m->r.bottom) continue;
                int w = m->r.right - m->r.left, h = m->r.bottom - m->r.top, mx = X - m->r.left, my = Y - m->r.top;
                DWORD p = m->px.empty() ? 0xFF000000 : m->px[(size_t)my * w + mx];
                if (!(p >> 24)) continue;
                if (top) { // okraj okna: tam se berou barvy z okna, aby neprosvitalo pozadi
                    int dx = std::min(mx, w - 1 - mx), dy = std::min(my, h - 1 - my);
                    edge = !m->px.empty() && (dx < 3 || dy < 3 || (dx < corner && dy < corner));
                    top = false;
                    if (m->root != m->hwnd && !m->px.empty()) popup = p >> 24;
                }
                unsigned rest = 255 - a; // skladani pod to, co uz tu je
                for (int i = 0; i < 3; ++i) c[i] += ((p >> (i * 8)) & 255) * rest / 255;
                a += (p >> 24) * rest / 255;
                if (a >= 255) break;
            }
            if (!a) continue;
            DWORD v;
            bool screenColor = a >= (edge ? 250u : 128u);
            if (popup) { // obrys a hrana nabidky: barva z nabidky, pokud pod nimi neni plne okno
                bool covered = false;
                for (const Window* m : members)
                    if (m->root == m->hwnd && !m->px.empty() && X >= m->r.left && Y >= m->r.top && X < m->r.right && Y < m->r.bottom)
                        covered = (m->px[(size_t)(Y - m->r.top) * (m->r.right - m->r.left) + (X - m->r.left)] >> 24) == 255;
                screenColor = popup == 255 || covered;
                if (popup == 254 && !covered) a = 255, c[0] = c[0] * 255 / 254, c[1] = c[1] * 255 / 254, c[2] = c[2] * 255 / 254;
            }
            if (screenColor) v = screen[(size_t)Y * sw + X] | 0xFF000000;
            else {
                v = a << 24;
                for (int i = 0; i < 3; ++i) v |= std::min(255u, c[i] * 255 / a) << (i * 8);
            }
            res[(size_t)y * ow + x] = v;
        }
    return res;
}
}
