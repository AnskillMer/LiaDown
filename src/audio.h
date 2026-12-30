// Процедурный звук: все эффекты синтезируются в памяти при старте (без аудиофайлов).
// Многослойный синтез (атака + тело + низ + хвост), фильтры, реверберация, эхо,
// стереопанорама, ветер окружения; параметры задаются через AudioConfig из настроек.
#pragma once
#include "common.h"

enum Sfx {
    SFX_CLICK = 0,
    SFX_SWING,
    SFX_HAMMER_HIT,
    SFX_SHOTGUN,
    SFX_ROCKET_FIRE,
    SFX_EXPLOSION,
    SFX_BREAK_WOOD,
    SFX_BREAK_GLASS,
    SFX_CRUMBLE,
    SFX_JUMP,
    SFX_STEP,
    SFX_WIN,
    SFX_FAIL,
    SFX_BEEP,
    SFX_METAL_HIT,
    SFX_COUNT
};

struct AudioConfig {
    float master = 1.f, sfx = 1.f, ui = 0.8f, ambient = 0.55f;
    float explosions = 1.f, weapons = 1.f, breaks = 1.f, steps = 0.8f;
    float reverb = 0.35f, echo = 0.15f, stereo = 1.f;
    float ambientOn = 0.45f; // уровень ветра окружения (0 — выкл)
    int voices = 24;         // 8..32
    int quality = 2;         // 0 эконом (без реверба), 1 стандарт, 2 кино
};

void audioInit();
void audioPlay(int sfx, float volume = 1.f, float pitch = 1.f, float pan = 0.f);
// 0 — луч «Скульптора», 1 — гул летящей ракеты
void audioSetLoop(int which, float level);
void audioSetConfig(const AudioConfig& c);
void audioMix(float* out, int frames, int channels, int sampleRate);
