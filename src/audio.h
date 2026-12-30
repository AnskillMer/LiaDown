// Процедурный звук: все эффекты синтезируются в памяти при старте (без аудиофайлов).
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
    SFX_COUNT
};

void audioInit();
void audioPlay(int sfx, float volume = 1.f, float pitch = 1.f);
// 0 — луч «Скульптора», 1 — гул летящей ракеты
void audioSetLoop(int which, float level);
void audioMix(float* out, int frames, int channels, int sampleRate);
