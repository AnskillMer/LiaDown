#include "audio.h"

namespace {
const int SR = 48000;
struct Voice {
    bool active = false;
    int sfx = 0;
    double pos = 0;
    float vol = 1.f, pitch = 1.f;
    uint32_t serial = 0;
};
const int MAXV = 20;
std::vector<float> gPcm[SFX_COUNT];
Voice gVoices[MAXV];
uint32_t gSerial = 1;
float gLoop[2] = {0, 0};
float gLoopLevel[2] = {0, 0};

struct Noise {
    uint32_t s = 12345;
    float next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (s & 0xffffff) / 8388608.f - 1.f; }
};

void normalize(std::vector<float>& v, float peak) {
    float m = 0;
    for (float x : v) m = std::max(m, std::fabs(x));
    if (m > 1e-5f) for (float& x : v) x *= peak / m;
}

void makeNoiseBurst(std::vector<float>& v, float dur, float decay, float lpCut, float hpMix, float pitchDrop, Rng& rng) {
    int n = (int)(dur * SR);
    v.assign(n, 0.f);
    float lp = 0, lp2 = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / SR;
        float env = std::exp(-t * decay);
        float nz = rng.f() * 2.f - 1.f;
        float cut = clampf(lpCut * (1.f - pitchDrop * (t / dur)), 0.01f, 1.f);
        lp += (nz - lp) * cut;
        lp2 += (lp - lp2) * cut;
        v[i] = lp2 * env + nz * hpMix * env * std::exp(-t * decay * 3.f);
    }
}

void addTone(std::vector<float>& v, float startT, float dur, float f0, float f1, float amp, float decay, float shape = 0.f) {
    int s0 = (int)(startT * SR), n = (int)(dur * SR);
    if ((int)v.size() < s0 + n) v.resize(s0 + n, 0.f);
    double ph = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / n;
        float f = f0 + (f1 - f0) * t;
        ph += 2.0 * 3.14159265358979 * f / SR;
        float s = std::sin((float)ph);
        if (shape > 0.f) s = s + shape * std::sin((float)ph * 2.f) * 0.5f + shape * std::sin((float)ph * 3.f) * 0.25f;
        float env = std::min(1.f, t * 40.f) * std::exp(-t * dur * decay);
        v[s0 + i] += s * env * amp;
    }
}

void buildAll() {
    Rng rng; rng.seed(777);
    // клик UI
    addTone(gPcm[SFX_CLICK], 0, 0.06f, 880, 660, 0.5f, 30, 0.3f);
    // замах
    makeNoiseBurst(gPcm[SFX_SWING], 0.22f, 14, 0.08f, 0.0f, 0.5f, rng);
    // удар кувалды
    {
        auto& v = gPcm[SFX_HAMMER_HIT];
        makeNoiseBurst(v, 0.35f, 16, 0.35f, 0.35f, 0.7f, rng);
        addTone(v, 0, 0.28f, 120, 42, 0.9f, 18);
        normalize(v, 0.95f);
    }
    // выстрел дробовика
    {
        auto& v = gPcm[SFX_SHOTGUN];
        makeNoiseBurst(v, 0.5f, 11, 0.55f, 0.6f, 0.85f, rng);
        addTone(v, 0, 0.3f, 160, 40, 0.8f, 16);
        normalize(v, 0.95f);
    }
    // пуск ракеты
    {
        auto& v = gPcm[SFX_ROCKET_FIRE];
        makeNoiseBurst(v, 0.7f, 5.5f, 0.25f, 0.15f, 0.3f, rng);
        addTone(v, 0, 0.5f, 300, 90, 0.35f, 7, 1.0f);
        normalize(v, 0.9f);
    }
    // взрыв
    {
        auto& v = gPcm[SFX_EXPLOSION];
        makeNoiseBurst(v, 1.6f, 3.2f, 0.09f, 0.25f, 0.4f, rng);
        addTone(v, 0, 1.1f, 90, 28, 1.2f, 4.5);
        makeNoiseBurst(v, 0.12f, 30, 0.8f, 0.9f, 0.2f, rng);
        normalize(v, 1.0f);
    }
    // треск дерева
    makeNoiseBurst(gPcm[SFX_BREAK_WOOD], 0.28f, 18, 0.4f, 0.4f, 0.6f, rng);
    normalize(gPcm[SFX_BREAK_WOOD], 0.7f);
    // стекло
    {
        auto& v = gPcm[SFX_BREAK_GLASS];
        for (int k = 0; k < 9; k++) addTone(v, k * 0.022f + rng.f() * 0.01f, 0.16f, 2600 + rng.f() * 3800, 2000 + rng.f() * 2000, 0.3f, 22);
        auto nz = std::vector<float>();
        makeNoiseBurst(nz, 0.16f, 26, 0.9f, 0.7f, 0.2f, rng);
        v.insert(v.end(), nz.begin(), nz.end());
        normalize(v, 0.7f);
    }
    // обвал
    {
        auto& v = gPcm[SFX_CRUMBLE];
        makeNoiseBurst(v, 0.9f, 4.5f, 0.12f, 0.25f, 0.3f, rng);
        normalize(v, 0.85f);
    }
    // прыжок
    addTone(gPcm[SFX_JUMP], 0, 0.14f, 180, 320, 0.35f, 14);
    // шаг
    makeNoiseBurst(gPcm[SFX_STEP], 0.07f, 45, 0.25f, 0.2f, 0.5f, rng);
    normalize(gPcm[SFX_STEP], 0.35f);
    // победа: короткая мажорная фраза
    {
        auto& v = gPcm[SFX_WIN];
        float notes[4] = {523.25f, 659.25f, 783.99f, 1046.5f};
        for (int i = 0; i < 4; i++) addTone(v, i * 0.12f, 0.5f, notes[i], notes[i], 0.4f, 4.5f, 0.6f);
        normalize(v, 0.8f);
    }
    // поражение
    {
        auto& v = gPcm[SFX_FAIL];
        float notes[3] = {392.f, 329.6f, 261.6f};
        for (int i = 0; i < 3; i++) addTone(v, i * 0.18f, 0.5f, notes[i], notes[i] * 0.98f, 0.4f, 4.0f, 0.6f);
        normalize(v, 0.8f);
    }
    // бип
    addTone(gPcm[SFX_BEEP], 0, 0.09f, 1200, 1200, 0.4f, 22);
}

// Синтез лучей «Скульптора» (наполняется по требованию в audioMix).
float gDrillPhase = 0;
float gDrillNoise = 0;
void mixDrill(float* out, int frames, int channels, int rate) {
    float tgt = gLoopLevel[0];
    static uint32_t nz = 99991;
    for (int i = 0; i < frames; i++) {
        gLoop[0] += (tgt - gLoop[0]) * 0.0008f;
        float lvl = gLoop[0];
        if (lvl < 0.001f) { gLoop[0] = 0; continue; }
        gDrillPhase += 2.f * PI_F * (150.f + 40.f * std::sin(gDrillPhase * 0.011f)) / rate;
        if (gDrillPhase > 2.f * PI_F) gDrillPhase -= 2.f * PI_F;
        nz ^= nz << 13; nz ^= nz >> 17; nz ^= nz << 5;
        float n = ((nz & 0xffff) / 32768.f - 1.f);
        gDrillNoise += (n - gDrillNoise) * 0.35f;
        float s = (std::sin(gDrillPhase) * 0.35f + gDrillNoise * 0.45f) * lvl * 0.5f;
        float s2 = (std::sin(gDrillPhase * 2.01f) * 0.3f + n * 0.12f) * lvl * 0.5f;
        out[i * channels] += s;
        if (channels > 1) out[i * channels + 1] += s2;
    }
}
} // namespace

void audioInit() {
    for (int i = 0; i < SFX_COUNT; i++) gPcm[i].clear();
    buildAll();
}

void audioPlay(int sfx, float volume, float pitch) {
    if (sfx < 0 || sfx >= SFX_COUNT || gPcm[sfx].empty()) return;
    int pick = 0;
    uint32_t oldest = 0xffffffffu;
    for (int i = 0; i < MAXV; i++) {
        if (!gVoices[i].active) { pick = i; oldest = 0; break; }
        if (gVoices[i].serial < oldest) { oldest = gVoices[i].serial; pick = i; }
    }
    Voice& v = gVoices[pick];
    v.active = true;
    v.sfx = sfx;
    v.pos = 0;
    v.vol = volume;
    v.pitch = pitch;
    v.serial = gSerial++;
}

void audioSetLoop(int which, float level) {
    if (which >= 0 && which < 2) gLoopLevel[which] = clampf(level, 0.f, 1.f);
}

void audioMix(float* out, int frames, int channels, int sampleRate) {
    for (int i = 0; i < frames * channels; i++) out[i] = 0.f;
    for (int vi = 0; vi < MAXV; vi++) {
        Voice& v = gVoices[vi];
        if (!v.active) continue;
        const std::vector<float>& pcm = gPcm[v.sfx];
        for (int i = 0; i < frames; i++) {
            int i0 = (int)v.pos;
            if (i0 >= (int)pcm.size() - 1) { v.active = false; break; }
            float f = (float)(v.pos - i0);
            float s = pcm[i0] + (pcm[i0 + 1] - pcm[i0]) * f;
            float o = s * v.vol;
            out[i * channels] += o;
            if (channels > 1) out[i * channels + 1] += o;
            v.pos += v.pitch * (double)sampleRate / (double)SR;
        }
    }
    mixDrill(out, frames, channels, sampleRate);
    for (int i = 0; i < frames * channels; i++) {
        float s = out[i];
        out[i] = s < -1.f ? -1.f : (s > 1.f ? 1.f : s);
    }
}
