// Zvuk (WASAPI loopback) a dokonceni MP4.
// ---------------------------------------------------------------- nahravani
static const wchar_t* PIPE = L"\\\\.\\pipe\\nvtray_audio";
static PROCESS_INFORMATION g_ff;
static HANDLE g_ffIn, g_pipe = INVALID_HANDLE_VALUE;
static std::thread g_audio;
static std::atomic<bool> g_stopAudio;
static std::thread g_remux;
static wstring g_recTmp, g_recFinal, g_recFps;

// Preulozi fragmentovany zaznam na bezne MP4 s presne pravidelnymi casy snimku (bez prekodovani).
// Kdyz se to nepovede, zustane puvodni soubor.
static void remux(wstring ff, wstring tmp, wstring fin, wstring fps, bool trim) {
    wstring cmd = L"\"" + ff + L"\" -y -v error" + (trim ? L" -ss 3.001" : L"") + L" -i \"" + tmp + L"\" -map 0 -c copy -bsf:v \"setts=ts=STARTPTS+N/(" + fps
        + L"*TB):duration=1/(" + fps + L"*TB)\" -shortest -movflags +faststart \"" + fin + L"\"";
    STARTUPINFOW si = { sizeof(si) }; PROCESS_INFORMATION pi = {};
    DWORD code = 1;
    if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    if (code == 0) DeleteFileW(tmp.c_str());
    else { DeleteFileW(fin.c_str()); MoveFileW(tmp.c_str(), fin.c_str()); }
}

// WASAPI loopback (+ mikrofon) -> pojmenovana roura (48 kHz, float; stereo, se samostatnou stopou mikrofonu 4 kanaly)
enum { MIC_OFF, MIC_MIX, MIC_TRACK };
static const wchar_t* MIC_VOLUME = L"3.0"; // vychozi zesileni, bezny mikrofon je jinak proti hre moc potichu
static int g_mic; // volba platna pro bezici ffmpeg (nastavi ji ffCommand)
static int micMode() { int m = _wtoi(ini(L"rec", L"mic", L"0").c_str()); return m == MIC_MIX || m == MIC_TRACK ? m : MIC_OFF; }
static unsigned long long g_audioBytes;   // kolik skutecneho zvuku odeslo do ffmpeg (bez doplneneho ticha)
static bool g_audioOk;                    // podarilo se otevrit zaznam zvuku

// Zvuk jen ze hry: process loopback (jen dany proces a jeho potomci). Ciselnik a struktura z audioclientactivationparams.h,
// ktery MinGW nema. g_soundPid urcuje hlavni vlakno (gameSoundTrack), 0 = vsechen zvuk.
static std::atomic<DWORD> g_soundPid{0};
static bool gameSoundOnly() { return ini(L"rec", L"sound", L"all") == L"game"; }

struct ActivateDone : IActivateAudioInterfaceCompletionHandler, IAgileObject {
    std::atomic<ULONG> refs{1};
    HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    virtual ~ActivateDone() { CloseHandle(done); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (id == __uuidof(IUnknown) || id == __uuidof(IActivateAudioInterfaceCompletionHandler)) *out = static_cast<IActivateAudioInterfaceCompletionHandler*>(this);
        else if (id == __uuidof(IAgileObject)) *out = static_cast<IAgileObject*>(this);
        else { *out = nullptr; return E_NOINTERFACE; }
        AddRef(); return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG n = --refs; if (!n) delete this; return n; }
    HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation*) override { SetEvent(done); return S_OK; }
};

static IAudioClient* activateProcessAudio(DWORD pid) {
    struct Params { int type; DWORD pid; int mode; } params = { 1 /* process loopback */, pid, 0 /* vcetne potomku */ };
    PROPVARIANT v = {};
    v.vt = VT_BLOB; v.blob.cbSize = sizeof(params); v.blob.pBlobData = (BYTE*)&params;
    typedef HRESULT (WINAPI *Fn)(LPCWSTR, REFIID, PROPVARIANT*, IActivateAudioInterfaceCompletionHandler*, IActivateAudioInterfaceAsyncOperation**);
    HMODULE lib = LoadLibraryExW(L"mmdevapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    Fn activate = lib ? (Fn)(void*)GetProcAddress(lib, "ActivateAudioInterfaceAsync") : nullptr;
    if (!activate) return nullptr;
    ActivateDone* handler = new ActivateDone;
    IActivateAudioInterfaceAsyncOperation* op = nullptr;
    IAudioClient* client = nullptr;
    if (SUCCEEDED(activate(L"VAD\\Process_Loopback", __uuidof(IAudioClient), &v, handler, &op)) && WaitForSingleObject(handler->done, 3000) == WAIT_OBJECT_0) {
        HRESULT result = E_FAIL; IUnknown* unknown = nullptr;
        if (SUCCEEDED(op->GetActivateResult(&result, &unknown)) && SUCCEEDED(result) && unknown) unknown->QueryInterface(__uuidof(IAudioClient), (void**)&client);
        if (unknown) unknown->Release();
    }
    if (op) op->Release();
    handler->Release();
    return client;
}

// zaznam zvuku: pid 0 = vse, co hraje na vychozim zarizeni, jinak jen dany program
struct Loopback {
    IAudioClient* client = nullptr;
    IAudioCaptureClient* capture = nullptr;
    HANDLE ready = nullptr; // process loopback vyzaduje udalost, ctu ale dal v pravidelnem cyklu
    bool open(IMMDevice* dev, DWORD pid, const WAVEFORMATEX& f, DWORD conv) {
        close();
        DWORD flags = AUDCLNT_STREAMFLAGS_LOOPBACK | conv;
        if (pid) {
            client = activateProcessAudio(pid);
            flags |= AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
        } else if (dev && FAILED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&client))) client = nullptr;
        bool ok = client && SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 10000000, 0, &f, nullptr));
        if (ok && pid) ok = (ready = CreateEventW(nullptr, FALSE, FALSE, nullptr)) && SUCCEEDED(client->SetEventHandle(ready));
        ok = ok && SUCCEEDED(client->GetService(__uuidof(IAudioCaptureClient), (void**)&capture)) && SUCCEEDED(client->Start());
        if (!ok) close();
        return ok;
    }
    void close() {
        if (client) client->Stop();
        if (capture) capture->Release();
        if (client) client->Release();
        if (ready) CloseHandle(ready);
        client = nullptr; capture = nullptr; ready = nullptr;
    }
};

static void audioThread() {
    g_audioBytes = 0; g_audioOk = false;
    if (!ConnectNamedPipe(g_pipe, nullptr) && GetLastError() != ERROR_PIPE_CONNECTED) return;
    if (g_stopAudio) return;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator* en = nullptr; IMMDevice* dev = nullptr;
    IAudioClient *ren = nullptr; IAudioRenderClient* rc = nullptr;
    WAVEFORMATEX f = {}; f.wFormatTag = 3 /*float*/; f.nChannels = 2; f.nSamplesPerSec = 48000;
    f.wBitsPerSample = 32; f.nBlockAlign = 8; f.nAvgBytesPerSec = 48000 * 8;
    const DWORD conv = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en)))
        en->GetDefaultAudioEndpoint(eRender, eConsole, &dev);
    Loopback loop;
    DWORD source = 0, failed = 0; // odkud se prave nahrava; hra, u ktere to nevyslo
    bool ok = loop.open(dev, 0, f, conv);
    // prepnuti na zvuk hry a zpet (hra se muze spustit az behem okamziteho zaznamu)
    auto follow = [&]() {
        DWORD want = g_soundPid;
        if (want == source || (want && want == failed)) return;
        if (want && loop.open(dev, want, f, conv)) source = want;
        else {
            if (want) { failed = want; PostMessageW(g_wnd, WM_GAMESOUNDFAIL, 0, 0); }
            source = 0;
            loop.open(dev, 0, f, conv);
        }
        ok = loop.capture != nullptr;
    };
    follow();
    g_audioOk = ok;
    // mikrofon = vychozi zaznamove zarizeni Windows
    IMMDevice* micDev = nullptr; IAudioClient* mic = nullptr; IAudioCaptureClient* mc = nullptr;
    MicQueue queue;
    float gain = (float)_wtof(ini(L"rec", L"mic_volume", MIC_VOLUME).c_str());
    if (gain <= 0) gain = (float)_wtof(MIC_VOLUME); // prazdna nebo nesmyslna hodnota
    if (g_mic && !(en && SUCCEEDED(en->GetDefaultAudioEndpoint(eCapture, eConsole, &micDev))
        && SUCCEEDED(micDev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&mic))
        && SUCCEEDED(mic->Initialize(AUDCLNT_SHAREMODE_SHARED, conv, 2000000, 0, &f, nullptr))
        && SUCCEEDED(mic->GetService(__uuidof(IAudioCaptureClient), (void**)&mc))
        && SUCCEEDED(mic->Start()))) {
        if (mc) { mc->Release(); mc = nullptr; }
        PostMessageW(g_wnd, WM_MICFAIL, 0, 0); // nahrava se dal, jen bez mikrofonu
    }
    std::vector<float> out;
    // posle do roury n snimku zvuku hry (nullptr = ticho) i s mikrofonem
    auto send = [&](const BYTE* game, size_t n) {
        DWORD w;
        if (!g_mic) {
            if (!game) { out.assign(n * 2, 0.0f); game = (const BYTE*)out.data(); }
            return WriteFile(g_pipe, game, (DWORD)(n * 8), &w, nullptr) != 0;
        }
        queue.mix((const float*)game, n, g_mic == MIC_TRACK, gain, out);
        return WriteFile(g_pipe, out.data(), (DWORD)(out.size() * sizeof(float)), &w, nullptr) != 0;
    };
    // loopback pri uplnem tichu nedodava data, proto hrajeme ticho
    UINT32 frames = 0;
    if (dev && SUCCEEDED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&ren))
        && SUCCEEDED(ren->Initialize(AUDCLNT_SHAREMODE_SHARED, conv, 2000000, 0, &f, nullptr))
        && SUCCEEDED(ren->GetBufferSize(&frames))
        && SUCCEEDED(ren->GetService(__uuidof(IAudioRenderClient), (void**)&rc))) ren->Start();
    ULONGLONG last = GetTickCount64(); // kdy naposledy odesel nejaky zvuk
    while (!g_stopAudio) {
        Sleep(10);
        follow();
        UINT32 pad = 0; BYTE* d = nullptr;
        if (rc && SUCCEEDED(ren->GetCurrentPadding(&pad)) && frames > pad && SUCCEEDED(rc->GetBuffer(frames - pad, &d)))
            rc->ReleaseBuffer(frames - pad, AUDCLNT_BUFFERFLAGS_SILENT);
        UINT32 n = 0; bool broken = false;
        while (mc && SUCCEEDED(mc->GetNextPacketSize(&n)) && n) { // nejdriv vybrat mikrofon
            DWORD flags = 0;
            if (FAILED(mc->GetBuffer(&d, &n, &flags, nullptr, nullptr))) break;
            queue.push(flags & AUDCLNT_BUFFERFLAGS_SILENT ? nullptr : (const float*)d, n);
            mc->ReleaseBuffer(n);
        }
        while (ok && !broken && SUCCEEDED(loop.capture->GetNextPacketSize(&n)) && n) {
            DWORD flags = 0;
            if (FAILED(loop.capture->GetBuffer(&d, &n, &flags, nullptr, nullptr))) break;
            broken = !send(flags & AUDCLNT_BUFFERFLAGS_SILENT ? nullptr : d, n);
            if (!broken) g_audioBytes += n * 8;
            last = GetTickCount64();
            loop.capture->ReleaseBuffer(n);
        }
        if (broken) break;
        queue.trim();
        // nektera zarizeni (napr. X-Fi v urcitych rezimech) do zaznamu neposilaji nic a ffmpeg by
        // na zvuk cekal donekonecna, takze po 200 ms vypadku (i bez zvukoveho zarizeni) doplnujeme ticho sami
        ULONGLONG now = GetTickCount64();
        if (now - last >= 200) {
            if (!send(nullptr, (size_t)(now - last - 100) * 48)) break;
            last = now - 100;
        }
    }
    if (mic) mic->Stop();
    if (mc) mc->Release();
    if (mic) mic->Release();
    if (micDev) micDev->Release();
    loop.close();
    if (ren) ren->Stop();
    if (rc) rc->Release();
    if (ren) ren->Release();
    if (dev) dev->Release();
    if (en) en->Release();
    CoUninitialize();
}
