#include "audio.h"

// ============================ синтез (48 кГц) ============================
namespace {
const int SR = 48000;
const double TAU = 6.283185307179586;

struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0; }
    float proc(float x) {
        float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    // RBJ cookbook
    void lowpass(float fc, float q) {
        float w = (float)(TAU * clampf(fc, 10.f, SR * 0.45f) / SR), cs = std::cos(w), al = std::sin(w) / (2.f * q);
        float a0 = 1.f + al;
        b0 = (1.f - cs) * 0.5f / a0; b1 = (1.f - cs) / a0; b2 = b0; a1 = -2.f * cs / a0; a2 = (1.f - al) / a0;
    }
    void highpass(float fc, float q) {
        float w = (float)(TAU * clampf(fc, 10.f, SR * 0.45f) / SR), cs = std::cos(w), al = std::sin(w) / (2.f * q);
        float a0 = 1.f + al;
        b0 = (1.f + cs) * 0.5f / a0; b1 = -(1.f + cs) / a0; b2 = b0; a1 = -2.f * cs / a0; a2 = (1.f - al) / a0;
    }
    void bandpass(float fc, float q) {
        float w = (float)(TAU * clampf(fc, 10.f, SR * 0.45f) / SR), cs = std::cos(w), al = std::sin(w) / (2.f * q);
        float a0 = 1.f + al;
        b0 = al / a0; b1 = 0.f; b2 = -al / a0; a1 = -2.f * cs / a0; a2 = (1.f - al) / a0;
    }
};

void ensure(std::vector<float>& v, int n) { if ((int)v.size() < n) v.resize((size_t)n, 0.f); }

void normalize(std::vector<float>& v, float peak) {
    float m = 0;
    for (float x : v) m = std::max(m, std::fabs(x));
    if (m > 1e-5f) for (float& x : v) x *= peak / m;
}

// Мягкое ограничение (ламповая сатурация) — делает громкие удары плотнее.
void saturate(std::vector<float>& v, float drive) {
    float inv = 1.f / std::tanh(drive);
    for (float& x : v) x = std::tanh(x * drive) * inv;
}

float rnd(Rng& r) { return r.f(); } // [0,1)

// Слой шума: t0 — задержка, dur — длительность, decay — скорость затухания (1/с),
// lp0→lp1 и hp0→hp1 — срезы в начале и в конце (Гц), attack — время атаки (с).
void addNoise(std::vector<float>& v, float t0, float dur, float amp, float decay, float lp0, float lp1, float hp0, float hp1, float attack, Rng& rng) {
    int s0 = (int)(t0 * SR), n = (int)(dur * SR);
    if (n <= 0) return;
    ensure(v, s0 + n);
    float lp = 0, hpIn = 0, hp = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / (float)SR, k = (float)i / (float)n;
        float nz = rnd(rng) * 2.f - 1.f;
        float lpC = clampf(lerpf(lp0, lp1, k) / (float)SR, 0.001f, 0.49f) * 2.f * PI_F;
        float lpk = 1.f - std::exp(-lpC);
        lp += (nz - lp) * lpk;
        float hpC = clampf(lerpf(hp0, hp1, k) / (float)SR, 0.001f, 0.49f) * 2.f * PI_F;
        float hpk = 1.f - std::exp(-hpC);
        hpIn += (lp - hpIn) * hpk;
        hp = lp - hpIn;
        float env = std::exp(-t * decay);
        if (attack > 1e-5f) env *= std::min(1.f, t / attack);
        v[s0 + i] += hp * amp * env;
    }
}

// Тон с уходом частоты f0→f1 и затуханием. shape — доля 2-й/3-й гармоник, attack — время атаки (с).
void addTone(std::vector<float>& v, float t0, float dur, float f0, float f1, float amp, float decay, float shape = 0.f, float attack = 0.002f) {
    int s0 = (int)(t0 * SR), n = (int)(dur * SR);
    if (n <= 0) return;
    ensure(v, s0 + n);
    double ph = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / (float)SR, k = (float)i / (float)n;
        float f = f0 * std::pow(f1 / f0, k);
        ph += TAU * f / SR;
        float s = (float)std::sin(ph);
        if (shape > 0.f) s += shape * 0.5f * (float)std::sin(ph * 2.0) + shape * 0.28f * (float)std::sin(ph * 3.0) + shape * 0.12f * (float)std::sin(ph * 4.0);
        float env = std::exp(-t * decay);
        if (attack > 1e-5f) env *= std::min(1.f, t / attack);
        float tail = std::min(1.f, (1.f - k) * dur * 30.f + 0.001f);
        v[s0 + i] += s * env * tail * amp;
    }
}

// Звон (модальная составляющая): затухающий тон с лёгкой расстройкой — металл, стекло, натянутая струна.
void addRing(std::vector<float>& v, float t0, float dur, float freq, float amp, float decay, Rng& rng) {
    int s0 = (int)(t0 * SR), n = (int)(dur * SR);
    if (n <= 0) return;
    ensure(v, s0 + n);
    float det = 1.f + (rnd(rng) - 0.5f) * 0.006f;
    double ph = 0, ph2 = 0.7;
    for (int i = 0; i < n; i++) {
        float t = (float)i / (float)SR;
        ph += TAU * freq * det / SR; ph2 += TAU * freq * det * 1.006f / SR;
        float env = std::exp(-t * decay) * std::min(1.f, t * 900.f);
        float s = (float)(std::sin(ph) + 0.5 * std::sin(ph2));
        v[s0 + i] += s * env * amp * 0.67f;
    }
}

// Резонансный щелчок (треск дерева, осколок, камешек).
void addCrack(std::vector<float>& v, float t0, float freq, float amp, float decay, float noiseAmt, Rng& rng) {
    int s0 = (int)(t0 * SR), n = (int)(0.12f * SR);
    ensure(v, s0 + n);
    Biquad bp; bp.bandpass(freq, 2.2f);
    for (int i = 0; i < n; i++) {
        float t = (float)i / (float)SR;
        float nz = rnd(rng) * 2.f - 1.f;
        float s = (rnd(rng) * 2.f - 1.f) * noiseAmt + bp.proc(nz) * 3.f;
        v[s0 + i] += s * std::exp(-t * decay) * amp * std::min(1.f, t * 4000.f);
    }
}

// Синтезированные сэмплы (моно, 48 кГц) для каждого эффекта.
std::vector<float> gPcm[SFX_COUNT];

void buildAll() {
    Rng rng; rng.seed(777);
    auto& C = gPcm;

    // ---- клик интерфейса: мягкий пластиковый щелчок ----
    addTone(C[SFX_CLICK], 0, 0.05f, 1180, 760, 0.35f, 70, 0.2f, 0.0006f);
    addNoise(C[SFX_CLICK], 0, 0.03f, 0.35f, 160, 9000, 2500, 1400, 900, 0.0004f, rng);
    addTone(C[SFX_CLICK], 0.012f, 0.05f, 2100, 1500, 0.12f, 90);
    normalize(C[SFX_CLICK], 0.55f);

    // ---- бип ----
    addTone(C[SFX_BEEP], 0, 0.11f, 1320, 1320, 0.4f, 26, 0.35f, 0.003f);
    normalize(C[SFX_BEEP], 0.55f);

    // ---- замах кувалды: шум ветра с «пролетающим» фильтром ----
    {
        auto& v = C[SFX_SWING];
        addNoise(v, 0.0f, 0.26f, 0.5f, 7.0f, 320, 1900, 120, 420, 0.06f, rng);
        addNoise(v, 0.02f, 0.20f, 0.22f, 12.f, 2600, 700, 700, 200, 0.03f, rng);
        Biquad bp; bp.bandpass(520, 1.1f);
        for (float& x : v) x = bp.proc(x) * 1.6f;
        normalize(v, 0.45f);
    }

    // ---- удар кувалды: тяжёлый низ + металлический лязг + осыпь ----
    {
        auto& v = C[SFX_HAMMER_HIT];
        addNoise(v, 0, 0.10f, 0.9f, 46, 7000, 1800, 600, 300, 0.0003f, rng); // атака
        addNoise(v, 0, 0.42f, 0.7f, 13, 1700, 240, 120, 60, 0.001f, rng);      // тело
        addTone(v, 0, 0.36f, 150, 44, 1.0f, 12, 0.25f, 0.0015f);             // низ
        addRing(v, 0.004f, 0.42f, 412, 0.22f, 15, rng);
        addRing(v, 0.006f, 0.36f, 689, 0.18f, 19, rng);
        addRing(v, 0.008f, 0.30f, 1143, 0.13f, 24, rng);
        addRing(v, 0.010f, 0.24f, 1730, 0.09f, 30, rng);
        for (int k = 0; k < 5; k++) addCrack(v, 0.02f + rnd(rng) * 0.16f, 900 + rnd(rng) * 1500, 0.22f, 55, 0.25f, rng);
        saturate(v, 1.6f);
        normalize(v, 0.95f);
    }

    // ---- металлический удар (кувалда по металлу) ----
    {
        auto& v = C[SFX_METAL_HIT];
        addNoise(v, 0, 0.06f, 0.7f, 80, 9000, 3000, 900, 500, 0.0002f, rng);
        addRing(v, 0, 0.9f, 331, 0.34f, 6.5f, rng);
        addRing(v, 0, 0.8f, 577, 0.30f, 8.0f, rng);
        addRing(v, 0, 0.7f, 941, 0.24f, 10.f, rng);
        addRing(v, 0, 0.55f, 1487, 0.18f, 13.f, rng);
        addRing(v, 0, 0.40f, 2311, 0.12f, 17.f, rng);
        addTone(v, 0, 0.20f, 130, 60, 0.6f, 22, 0.2f, 0.001f);
        saturate(v, 1.3f);
        normalize(v, 0.9f);
    }

    // ---- выстрел дробовика: щелчок, раскат, низ, лязг помпы ----
    {
        auto& v = C[SFX_SHOTGUN];
        addNoise(v, 0, 0.045f, 1.0f, 90, 11000, 4000, 1500, 700, 0.0002f, rng);  // щелчок
        addNoise(v, 0, 0.65f, 0.9f, 7.5f, 5200, 300, 180, 70, 0.0008f, rng);     // раскат
        addNoise(v, 0, 0.9f, 0.35f, 4.0f, 900, 160, 60, 35, 0.01f, rng);         // низкий хвост
        addTone(v, 0, 0.42f, 165, 38, 1.05f, 9.5f, 0.3f, 0.001f);                // панч
        addRing(v, 0.002f, 0.35f, 260, 0.12f, 26, rng);
        addRing(v, 0.004f, 0.25f, 1730, 0.05f, 34, rng);
        addCrack(v, 0.24f, 1500, 0.12f, 60, 0.3f, rng);                          // помпа
        addCrack(v, 0.31f, 1050, 0.10f, 55, 0.3f, rng);
        saturate(v, 2.0f);
        normalize(v, 0.98f);
    }

    // ---- пуск ракеты: воспламенение, шипение, низкий «вумп» ----
    {
        auto& v = C[SFX_ROCKET_FIRE];
        addNoise(v, 0, 0.05f, 0.9f, 70, 9000, 2500, 500, 300, 0.0003f, rng);
        addNoise(v, 0.01f, 1.2f, 0.55f, 3.0f, 1400, 700, 150, 500, 0.04f, rng);
        addTone(v, 0, 0.7f, 240, 62, 0.7f, 5.0f, 0.6f, 0.004f);
        addTone(v, 0.02f, 1.0f, 86, 52, 0.45f, 3.5f, 0.3f, 0.03f);
        Biquad bp; bp.bandpass(900, 0.8f);
        for (size_t i = 0; i < v.size(); i++) {
            float t = (float)i / (float)SR;
            if (i > (size_t)(0.05f * SR)) v[i] = bp.proc(v[i]) * (1.f + 0.6f * std::sin(t * 43.f)) + v[i] * 0.45f;
        }
        saturate(v, 1.5f);
        normalize(v, 0.92f);
    }

    // ---- взрыв: вспышка, суб-низ, раскат, обломки ----
    {
        auto& v = C[SFX_EXPLOSION];
        addNoise(v, 0, 0.055f, 1.0f, 80, 12000, 3500, 1200, 500, 0.0002f, rng);  // вспышка
        addNoise(v, 0, 1.9f, 0.85f, 2.1f, 3600, 110, 110, 32, 0.002f, rng);       // раскат
        addNoise(v, 0.01f, 2.4f, 0.40f, 1.3f, 520, 80, 32, 22, 0.03f, rng);       // низкий гул
        addTone(v, 0, 1.3f, 78, 23, 1.15f, 3.2f, 0.35f, 0.002f);                 // суб-удар
        addTone(v, 0.008f, 1.0f, 45, 27, 0.55f, 3.0f, 0.2f, 0.01f);
        for (int k = 0; k < 14; k++) addCrack(v, 0.16f + rnd(rng) * 1.25f, 500 + rnd(rng) * 2200, 0.10f + rnd(rng) * 0.08f, 34 + rnd(rng) * 20, 0.5f, rng);
        saturate(v, 1.9f);
        normalize(v, 1.0f);
    }

    // ---- треск дерева: серия сухих щелчков и скрип ----
    {
        auto& v = C[SFX_BREAK_WOOD];
        for (int k = 0; k < 7; k++) {
            float tt = k * 0.011f + rnd(rng) * 0.012f;
            addCrack(v, tt, 360 + rnd(rng) * 420, 0.5f + rnd(rng) * 0.4f, 46 + rnd(rng) * 30, 0.5f, rng);
            addRing(v, tt, 0.10f, 240 + rnd(rng) * 260, 0.22f, 38, rng);
        }
        addNoise(v, 0, 0.22f, 0.45f, 20, 1900, 500, 160, 90, 0.002f, rng);
        saturate(v, 1.4f);
        normalize(v, 0.75f);
    }

    // ---- стекло: россыпь высоких звенящих мод + шорох осколков ----
    {
        auto& v = C[SFX_BREAK_GLASS];
        for (int k = 0; k < 16; k++) {
            float f = 2400 + rnd(rng) * 5200;
            addRing(v, k * 0.014f + rnd(rng) * 0.02f, 0.10f + rnd(rng) * 0.22f, f, 0.20f + rnd(rng) * 0.2f, 20 + rnd(rng) * 26, rng);
        }
        addNoise(v, 0, 0.05f, 0.9f, 85, 14000, 6000, 2400, 1800, 0.0003f, rng);
        addNoise(v, 0.05f, 0.45f, 0.28f, 9.5f, 8500, 4500, 2600, 2200, 0.004f, rng);
        for (int k = 0; k < 10; k++) addCrack(v, 0.05f + rnd(rng) * 0.42f, 3200 + rnd(rng) * 4200, 0.18f, 70, 0.6f, rng);
        normalize(v, 0.78f);
    }

    // ---- обвал: низкий дробный грохот ----
    {
        auto& v = C[SFX_CRUMBLE];
        addNoise(v, 0, 1.1f, 0.8f, 3.4f, 1500, 180, 60, 30, 0.02f, rng);
        for (int k = 0; k < 22; k++) addCrack(v, rnd(rng) * 0.85f, 180 + rnd(rng) * 900, 0.14f + rnd(rng) * 0.2f, 18 + rnd(rng) * 22, 0.6f, rng);
        addTone(v, 0, 0.8f, 70, 34, 0.5f, 5.5f, 0.3f, 0.02f);
        Biquad lp; lp.lowpass(2800, 0.7f);
        for (float& x : v) x = lp.proc(x);
        normalize(v, 0.88f);
    }

    // ---- прыжок: толчок + шорох одежды ----
    {
        auto& v = C[SFX_JUMP];
        addTone(v, 0, 0.16f, 150, 260, 0.32f, 15, 0.2f, 0.004f);
        addNoise(v, 0, 0.12f, 0.32f, 26, 1600, 700, 200, 140, 0.008f, rng);
        normalize(v, 0.45f);
    }

    // ---- шаг: глухой удар подошвы + песок/гравий ----
    {
        auto& v = C[SFX_STEP];
        addTone(v, 0, 0.09f, 105, 62, 0.6f, 42, 0.15f, 0.002f);
        addNoise(v, 0, 0.075f, 0.5f, 52, 1900, 500, 120, 80, 0.001f, rng);
        addNoise(v, 0.006f, 0.05f, 0.16f, 70, 5500, 2500, 1400, 1100, 0.003f, rng);
        normalize(v, 0.42f);
    }

    // ---- победа: мажорное арпеджио с колокольчиком ----
    {
        auto& v = C[SFX_WIN];
        float notes[5] = {523.25f, 659.25f, 783.99f, 1046.5f, 1318.5f};
        for (int i = 0; i < 5; i++) {
            addTone(v, i * 0.10f, 0.65f, notes[i], notes[i], 0.32f, 4.6f, 0.55f, 0.004f);
            addRing(v, i * 0.10f, 0.55f, notes[i] * 2.f, 0.10f, 7.f, rng);
        }
        normalize(v, 0.8f);
    }

    // ---- поражение: минорный спуск ----
    {
        auto& v = C[SFX_FAIL];
        float notes[4] = {392.f, 349.2f, 293.7f, 233.1f};
        for (int i = 0; i < 4; i++) {
            addTone(v, i * 0.19f, 0.62f, notes[i], notes[i] * 0.985f, 0.36f, 3.8f, 0.65f, 0.006f);
        }
        normalize(v, 0.8f);
    }
}

// ============================ голоса и микшер ============================
const int MAXV = 32;
struct Voice {
    bool active = false;
    int sfx = 0;
    double pos = 0;
    float vol = 1.f, pitch = 1.f, pan = 0.f;
    uint32_t serial = 0;
};
Voice gVoices[MAXV];
uint32_t gSerial = 1;
float gLoop[2] = {0, 0};
float gLoopLevel[2] = {0, 0};
AudioConfig gCfg;

float categoryGain(int sfx) {
    switch (sfx) {
        case SFX_CLICK: case SFX_BEEP: return gCfg.ui;
        case SFX_EXPLOSION: case SFX_CRUMBLE: return gCfg.explosions;
        case SFX_SHOTGUN: case SFX_ROCKET_FIRE: case SFX_HAMMER_HIT: case SFX_SWING: case SFX_METAL_HIT: return gCfg.weapons;
        case SFX_BREAK_WOOD: case SFX_BREAK_GLASS: return gCfg.breaks;
        case SFX_JUMP: case SFX_STEP: return gCfg.steps;
        default: return gCfg.sfx;
    }
}

// ---- эмбиент: ветер (два слоя шума с медленными порывами) + далёкий гул ----
float gWindLp1 = 0, gWindLp2 = 0, gWindHp = 0, gWindPh = 0, gWindSlow = 0;
float gDrillPhase = 0, gDrillNoise = 0, gDrillLp = 0;
uint32_t gWindNz = 2463534242u;

inline float windNoise() {
    gWindNz ^= gWindNz << 13; gWindNz ^= gWindNz >> 17; gWindNz ^= gWindNz << 5;
    return ((gWindNz & 0xffff) / 32768.f) - 1.f;
}

void mixAmbient(float* out, int frames, int channels, int rate, float gain) {
    if (gain < 0.001f) return;
    const float dt = 1.f / (float)rate;
    for (int i = 0; i < frames; i++) {
        gWindPh += dt * 0.11f; if (gWindPh > TAU) gWindPh -= (float)TAU;
        gWindSlow += dt * 0.37f; if (gWindSlow > TAU) gWindSlow -= (float)TAU;
        float gust = 0.55f + 0.30f * std::sin(gWindPh) + 0.15f * std::sin(gWindSlow * 1.7f + 1.3f);
        float n = windNoise();
        gWindLp1 += (n - gWindLp1) * 0.045f;
        gWindLp2 += (gWindLp1 - gWindLp2) * 0.02f;
        gWindHp += (gWindLp2 - gWindHp) * 0.35f;
        float w = (gWindLp2 - gWindHp * 0.6f) * gust * 1.9f;
        float low = std::sin(gWindPh * 0.5f * 41.f) * 0.012f + std::sin(gWindSlow * 0.5f * 53.f) * 0.01f;
        float l = (w + low) * gain * 0.55f;
        float r = (w * (0.86f + 0.14f * std::sin(gWindPh * 2.3f)) + low) * gain * 0.55f;
        out[i * channels] += l;
        if (channels > 1) out[i * channels + 1] += r;
    }
}

// Луч «Скульптора»: вибрирующий тон + отфильтрованный шум, слегка стерео.
void mixDrill(float* out, int frames, int channels, int rate) {
    float tgt = gLoopLevel[0];
    static uint32_t nz = 99991;
    for (int i = 0; i < frames; i++) {
        gLoop[0] += (tgt - gLoop[0]) * 0.0009f;
        float lvl = gLoop[0];
        if (lvl < 0.001f) { gLoop[0] = 0; continue; }
        gDrillPhase += (float)(TAU * (140.f + 34.f * std::sin(gDrillPhase * 0.011f) + 9.f * std::sin(gDrillPhase * 0.07f)) / rate);
        if (gDrillPhase > TAU) gDrillPhase -= (float)TAU;
        nz ^= nz << 13; nz ^= nz >> 17; nz ^= nz << 5;
        float n = ((nz & 0xffff) / 32768.f - 1.f);
        gDrillNoise += (n - gDrillNoise) * 0.45f;
        gDrillLp += (gDrillNoise - gDrillLp) * 0.12f;
        float pulse = 0.8f + 0.2f * std::sin(gDrillPhase * 0.5f);
        float s = (std::sin(gDrillPhase) * 0.30f + std::sin(gDrillPhase * 2.0f) * 0.12f + gDrillLp * 0.7f) * lvl * 0.5f * pulse;
        float s2 = (std::sin(gDrillPhase * 1.013f) * 0.28f + gDrillNoise * 0.18f + gDrillLp * 0.4f) * lvl * 0.5f * pulse;
        out[i * channels] += s;
        if (channels > 1) out[i * channels + 1] += s2;
    }
}

// ---- реверберация + эхо (стерео, хвост копится в кольцевых линиях) ----
const int FX = 16384; // ~341 мс при 48 кГц (степень двойки)
float gRevL[FX] = {0}, gRevR[FX] = {0}, gEchoL[FX] = {0}, gEchoR[FX] = {0};
int gFxPos = 0;
} // namespace

// ============================ публичный интерфейс ============================
void audioInit() {
    for (int i = 0; i < SFX_COUNT; i++) gPcm[i].clear();
    Rng rng; rng.seed(4242);
    buildAll();
    for (int i = 0; i < MAXV; i++) gVoices[i] = Voice();
    for (int i = 0; i < FX; i++) gRevL[i] = gRevR[i] = gEchoL[i] = gEchoR[i] = 0.f;
    gFxPos = 0;
}

void audioPlay(int sfx, float volume, float pitch, float pan) {
    if (sfx < 0 || sfx >= SFX_COUNT || gPcm[sfx].empty()) return;
    int lim = std::max(8, std::min(MAXV, gCfg.voices));
    int pick = 0;
    uint32_t oldest = 0xffffffffu;
    for (int i = 0; i < lim; i++) {
        if (!gVoices[i].active) { pick = i; oldest = 0; break; }
        if (gVoices[i].serial < oldest) { oldest = gVoices[i].serial; pick = i; }
    }
    Voice& v = gVoices[pick];
    v.active = true;
    v.sfx = sfx;
    v.pos = 0;
    v.vol = volume * gCfg.master * categoryGain(sfx);
    v.pitch = clampf(pitch, 0.25f, 4.f);
    // лёгкая случайная панорама, если явная не задана
    float jitter = ((float)((gSerial * 2654435761u) >> 24) / 255.f - 0.5f) * 0.36f;
    v.pan = clampf(pan + jitter * (std::fabs(pan) > 0.01f ? 0.3f : 1.f), -1.f, 1.f) * gCfg.stereo;
    v.pan = clampf(v.pan, -1.f, 1.f);
    v.serial = gSerial++;
}

void audioSetLoop(int which, float level) {
    if (which >= 0 && which < 2) gLoopLevel[which] = clampf(level, 0.f, 1.f);
}

void audioSetConfig(const AudioConfig& c) {
    gCfg = c;
    gCfg.master = clampf(gCfg.master, 0.f, 2.f);
    gCfg.voices = std::max(8, std::min(MAXV, gCfg.voices));
    gCfg.quality = std::max(0, std::min(2, gCfg.quality));
    gCfg.reverb = clampf(gCfg.reverb, 0.f, 1.f);
    gCfg.echo = clampf(gCfg.echo, 0.f, 1.f);
}

void audioMix(float* out, int frames, int channels, int sampleRate) {
    for (int i = 0; i < frames * channels; i++) out[i] = 0.f;
    mixAmbient(out, frames, channels, sampleRate, gCfg.master * gCfg.ambient * gCfg.ambientOn);
    mixDrill(out, frames, channels, sampleRate);

    const float gain = gCfg.master * gCfg.sfx;
    int lim = std::max(8, std::min(MAXV, gCfg.voices));
    for (int vi = 0; vi < lim; vi++) {
        Voice& v = gVoices[vi];
        if (!v.active) continue;
        const std::vector<float>& pcm = gPcm[v.sfx];
        const float gl = v.vol * gain * (v.pan > 0.f ? 1.f - v.pan : 1.f);
        const float gr = v.vol * gain * (v.pan < 0.f ? 1.f + v.pan : 1.f);
        for (int i = 0; i < frames; i++) {
            int i0 = (int)v.pos;
            if (i0 >= (int)pcm.size() - 1) { v.active = false; break; }
            float f = (float)(v.pos - i0);
            float s = pcm[i0] + (pcm[i0 + 1] - pcm[i0]) * f;
            if (channels > 1) { out[i * channels] += s * gl; out[i * channels + 1] += s * gr; }
            else out[i * channels] += s * (gl + gr) * 0.5f;
            v.pos += v.pitch * (double)sampleRate / (double)SR;
        }
    }

    // ---- реверберация и эхо (только при качестве выше «эконом») ----
    const float rev = gCfg.quality >= 1 ? gCfg.reverb : 0.f;
    const float echo = gCfg.quality >= 1 ? gCfg.echo : 0.f;
    const int taps = gCfg.quality >= 2 ? 3 : 2;
    const float send = 0.5f;
    const float revHp = 1.f - 0.25f; // лёгкий срез низа в петле обратной связи
    if (rev > 0.001f || echo > 0.001f) {
        for (int i = 0; i < frames; i++) {
            int p = gFxPos & (FX - 1);
            float inL = out[i * channels], inR = channels > 1 ? out[i * channels + 1] : inL;
            float dryL = inL, dryR = inR;
            if (rev > 0.001f) {
                int d1 = p - 1487, d2 = p - 2713, d3 = p - 4021, d4 = p - 5119, d5 = p - 6263, d6 = p - 7489;
                float aL = gRevL[d1 & (FX - 1)] + gRevL[d2 & (FX - 1)] * 0.72f + (taps > 2 ? gRevL[d3 & (FX - 1)] * 0.5f : 0.f);
                float aR = gRevR[d4 & (FX - 1)] + gRevR[d5 & (FX - 1)] * 0.72f + (taps > 2 ? gRevR[d6 & (FX - 1)] * 0.5f : 0.f);
                float wetL = aL * 0.30f, wetR = aR * 0.30f;
                float fb = 0.64f + 0.16f * rev;
                gRevL[p] = inL * send + ((aL * 0.55f + aR * 0.28f) * fb);
                gRevR[p] = inR * send + ((aR * 0.55f + aL * 0.28f) * fb);
                out[i * channels] += wetL * rev;
                if (channels > 1) out[i * channels + 1] += wetR * rev;
            }
            if (echo > 0.001f) {
                int e1 = (p - 8317) & (FX - 1), e2 = (p - 12007) & (FX - 1);
                float wL = gEchoL[e1] * 0.7f + gEchoL[e2] * 0.3f;
                float wR = gEchoR[e1] * 0.7f + gEchoR[e2] * 0.3f;
                // перекрёстное эхо: отражение приходит в противоположный канал
                gEchoL[p] = inL * send * 0.6f + wR * (0.35f + 0.35f * echo);
                gEchoR[p] = inR * send * 0.6f + wL * (0.35f + 0.35f * echo);
                out[i * channels] += wL * echo * 0.6f;
                if (channels > 1) out[i * channels + 1] += wR * echo * 0.6f;
            }
            (void)dryL; (void)dryR;
            gFxPos++;
        }
    }
    (void)revHp; (void)sampleRate;
    for (int i = 0; i < frames * channels; i++) {
        float s = out[i];
        // мягкий лимитер вместо жёсткого клиппинга
        if (s > 0.85f) s = 0.85f + std::tanh((s - 0.85f) * 1.6f) * 0.15f;
        else if (s < -0.85f) s = -0.85f + std::tanh((s + 0.85f) * 1.6f) * 0.15f;
        out[i] = s;
    }
}
