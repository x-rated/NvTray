// Michani mikrofonu se zvukem hry (48 kHz, stereo, float; ciste funkce bez Windows).
#include <cmath>
// Hodiny udava zvuk hry, mikrofon ceka ve fronte: k n snimkum hry se vezme n snimku mikrofonu.
// mekky omezovac: do 0,7 beze zmeny, vys se plynule blizi k 1 (zesileny hlasity mikrofon neprasta)
static float softLimit(float x) {
    float a = x < 0 ? -x : x;
    if (a <= 0.7f) return x;
    float y = 0.7f + 0.3f * std::tanh((a - 0.7f) / 0.3f);
    return x < 0 ? -y : y;
}
struct MicQueue {
    std::vector<float> data; // L, R, L, R...
    bool primed = false;     // zacit (i znovu po vypadku) az s malou zasobou, at to nelupe
    void push(const float* p, size_t frames) {
        if (p) data.insert(data.end(), p, p + frames * 2);
        else data.insert(data.end(), frames * 2, 0.0f);
        if (data.size() > 96000) data.erase(data.begin(), data.end() - 96000); // nejvys 1 s
    }
    // separate: vystup 4 kanaly (hra L, R, mikrofon L, R), jinak 2 kanaly se souctem. game == nullptr = ticho.
    void mix(const float* game, size_t frames, bool separate, float gain, std::vector<float>& out) {
        if (!primed && data.size() >= 2880) primed = true; // 30 ms
        size_t have = primed ? data.size() / 2 : 0;
        if (have > frames) have = frames;
        int ch = separate ? 4 : 2;
        out.assign(frames * ch, 0.0f);
        for (size_t i = 0; i < frames; ++i)
            for (int c = 0; c < 2; ++c) {
                float g = game ? game[i * 2 + c] : 0.0f;
                float m = i < have ? data[i * 2 + c] * gain : 0.0f;
                if (separate) { out[i * 4 + c] = g; out[i * 4 + 2 + c] = softLimit(m); }
                else out[i * 2 + c] = i < have ? softLimit(g + m) : g; // soucet hry a hlasu nesmi presahnout 1
            }
        data.erase(data.begin(), data.begin() + have * 2);
        if (primed && have < frames) primed = false;
    }
    // mikrofon ma vlastni hodiny: kdyz se fronta nahromadi, zahodit nejstarsi, at se nezpozduje.
    // Volat az po zpracovani vsech cekajicich paketu hry, jinak by po zaseknuti vlakna vznikla dira.
    void trim() {
        if (data.size() > 5760) data.erase(data.begin(), data.end() - 2880); // nad 60 ms zpet na 30 ms
    }
};
