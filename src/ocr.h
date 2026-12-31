// Text z obrazku pres Windows OCR (WinRT) primo z aplikace. MinGW pro to hlavicky nema, rozhrani (poradi metod
// a IID) jsou prepsana z C++/WinRT hlavicek Windows SDK; volame jen to, co je potreba.
namespace ocr {
typedef void* HStr;
typedef HRESULT (WINAPI *RoInit)(int);
typedef void (WINAPI *RoUninit)();
typedef HRESULT (WINAPI *RoFactory)(HStr, REFIID, void**);
typedef HRESULT (WINAPI *StrCreate)(const wchar_t*, UINT32, HStr*);
typedef HRESULT (WINAPI *StrDelete)(HStr);
typedef const wchar_t* (WINAPI *StrRaw)(HStr, UINT32*);

struct Inspectable : IUnknown { // IInspectable
    virtual HRESULT STDMETHODCALLTYPE GetIids(ULONG*, IID**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetRuntimeClassName(HStr*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetTrustLevel(int*) = 0;
};
struct BufferStatics : Inspectable { // ICryptographicBufferStatics
    virtual HRESULT STDMETHODCALLTYPE Compare(void*, void*, unsigned char*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GenerateRandom(UINT32, void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GenerateRandomNumber(UINT32*) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateFromByteArray(UINT32, BYTE*, IUnknown**) = 0;
};
struct BitmapStatics : Inspectable { // ISoftwareBitmapStatics
    virtual HRESULT STDMETHODCALLTYPE Copy(void*, void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE Convert(void*, int, void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE ConvertWithAlpha(void*, int, int, void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateCopyFromBuffer(void*, int, int, int, IUnknown**) = 0;
};
struct AsyncOp : Inspectable { // IAsyncOperation<OcrResult>
    virtual HRESULT STDMETHODCALLTYPE put_Completed(void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Completed(void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetResults(IUnknown**) = 0;
};
struct AsyncInfo : Inspectable { // IAsyncInfo
    virtual HRESULT STDMETHODCALLTYPE get_Id(UINT32*) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Status(int*) = 0;
};
struct Engine : Inspectable { // IOcrEngine
    virtual HRESULT STDMETHODCALLTYPE RecognizeAsync(void*, AsyncOp**) = 0;
};
struct EngineStatics : Inspectable { // IOcrEngineStatics
    virtual HRESULT STDMETHODCALLTYPE get_MaxImageDimension(UINT32*) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_AvailableRecognizerLanguages(void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsLanguageSupported(void*, unsigned char*) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryCreateFromLanguage(void*, Engine**) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryCreateFromUserProfileLanguages(Engine**) = 0;
};
struct Lines : Inspectable { // IVectorView<OcrLine>
    virtual HRESULT STDMETHODCALLTYPE GetAt(UINT32, IUnknown**) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Size(UINT32*) = 0;
};
struct Result : Inspectable { // IOcrResult
    virtual HRESULT STDMETHODCALLTYPE get_Lines(Lines**) = 0;
};
struct Line : Inspectable { // IOcrLine
    virtual HRESULT STDMETHODCALLTYPE get_Words(void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Text(HStr*) = 0;
};
static const IID IID_BufferStatics = { 0x320B7E22, 0x3CB0, 0x4CDF, { 0x86, 0x63, 0x1D, 0x28, 0x91, 0x00, 0x65, 0xEB } };
static const IID IID_BitmapStatics = { 0xDF0385DB, 0x672F, 0x4A9D, { 0x80, 0x6E, 0xC2, 0x44, 0x2F, 0x34, 0x3E, 0x86 } };
static const IID IID_EngineStatics = { 0x5BFFA85A, 0x3384, 0x3540, { 0x99, 0x40, 0x69, 0x91, 0x20, 0xD4, 0x28, 0xA8 } };
static const IID IID_Result = { 0x9BD235B2, 0x175B, 0x3D6A, { 0x92, 0xE2, 0x38, 0x8C, 0x20, 0x6E, 0x2F, 0x63 } };
static const IID IID_AsyncInfo = { 0x00000036, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };

template <class T> struct Ref { // uvolni rozhrani na konci
    T* p = nullptr;
    ~Ref() { if (p) p->Release(); }
    T* operator->() const { return p; }
};
enum { OK = 0, FAILED_ = 1, NOTEXT = 2, NOLANGUAGE = 3 };

// pixely BGRA shora dolu; vysledek do text
static int recognize(std::vector<BYTE>& pixels, int w, int h, wstring& text) {
    HMODULE lib = LoadLibraryExW(L"combase.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!lib) return FAILED_;
    auto init = (RoInit)(void*)GetProcAddress(lib, "RoInitialize");
    auto uninit = (RoUninit)(void*)GetProcAddress(lib, "RoUninitialize");
    auto factory = (RoFactory)(void*)GetProcAddress(lib, "RoGetActivationFactory");
    auto create = (StrCreate)(void*)GetProcAddress(lib, "WindowsCreateString");
    auto destroy = (StrDelete)(void*)GetProcAddress(lib, "WindowsDeleteString");
    auto raw = (StrRaw)(void*)GetProcAddress(lib, "WindowsGetStringRawBuffer");
    if (!init || !uninit || !factory || !create || !destroy || !raw || FAILED(init(1 /* MTA */))) return FAILED_;
    int result = [&]() -> int { // rozhrani se uvolni drive nez RoUninitialize
        auto get = [&](const wchar_t* name, REFIID iid, void** out) {
            HStr s = nullptr;
            if (FAILED(create(name, (UINT32)wcslen(name), &s))) return false;
            HRESULT hr = factory(s, iid, out);
            destroy(s);
            return SUCCEEDED(hr);
        };
        Ref<BufferStatics> buffers; Ref<BitmapStatics> bitmaps; Ref<EngineStatics> engines;
        Ref<IUnknown> buffer, bitmap, raw_; Ref<Engine> engine; Ref<AsyncOp> op; Ref<AsyncInfo> info; Ref<Result> res; Ref<Lines> lines;
        if (!get(L"Windows.Security.Cryptography.CryptographicBuffer", IID_BufferStatics, (void**)&buffers.p)
            || !get(L"Windows.Graphics.Imaging.SoftwareBitmap", IID_BitmapStatics, (void**)&bitmaps.p)
            || !get(L"Windows.Media.Ocr.OcrEngine", IID_EngineStatics, (void**)&engines.p)) return FAILED_;
        if (FAILED(engines->TryCreateFromUserProfileLanguages(&engine.p))) return FAILED_;
        if (!engine.p) return NOLANGUAGE;
        if (FAILED(buffers->CreateFromByteArray((UINT32)pixels.size(), pixels.data(), &buffer.p))
            || FAILED(bitmaps->CreateCopyFromBuffer(buffer.p, 87 /* Bgra8 */, w, h, &bitmap.p))
            || FAILED(engine->RecognizeAsync(bitmap.p, &op.p))
            || FAILED(op->QueryInterface(IID_AsyncInfo, (void**)&info.p))) return FAILED_;
        int status = 0;
        for (int i = 0; i < 600; ++i) {
            if (FAILED(info->get_Status(&status)) || status) break;
            Sleep(50);
        }
        if (status != 1 /* Completed */ || FAILED(op->GetResults(&raw_.p)) || FAILED(raw_->QueryInterface(IID_Result, (void**)&res.p))
            || FAILED(res->get_Lines(&lines.p))) return FAILED_;
        UINT32 count = 0;
        lines->get_Size(&count);
        for (UINT32 i = 0; i < count; ++i) {
            Ref<IUnknown> item;
            if (FAILED(lines->GetAt(i, &item.p)) || !item.p) continue;
            Line* line = static_cast<Line*>(static_cast<Inspectable*>(item.p)); // GetAt vraci primo IOcrLine
            HStr s = nullptr;
            if (FAILED(line->get_Text(&s))) continue;
            UINT32 len = 0;
            const wchar_t* chars = raw(s, &len);
            if (!text.empty()) text += L"\r\n";
            text.append(chars, len);
            destroy(s);
        }
        return text.empty() ? NOTEXT : OK;
    }();
    uninit();
    return result;
}
}
