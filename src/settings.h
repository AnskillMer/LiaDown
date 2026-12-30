// LiaDown — настройки игры: 86 параметров в 6 разделах, пресеты качества, сериализация.
// Все значения хранятся как float (bool — 0/1, перечисления — индекс), поэтому
// таблица параметров (ParamDef) описывает каждый пункт универсально: подпись,
// раздел, тип, границы и шаг. Экран настроек и файл settings.cfg работают через эту таблицу.
#pragma once
#include "common.h"
#include <cstddef>

namespace cfg {

enum Section { S_GRAPHICS = 0, S_SOUND, S_CONTROLS, S_PHYSICS, S_INTERFACE, S_GAMEPLAY, S_COUNT };
enum PType { PT_BOOL = 0, PT_INT, PT_FLOAT, PT_ENUM };

struct Settings {
    // ------------------------- ГРАФИКА (22) -------------------------
    float preset = 2;          // пресет качества 0..3
    float drawDist = 120;      // дальность прорисовки, м
    float fogDensity = 0.021f; // плотность тумана
    float fov = 74;            // угол обзора, градусы
    float shadows = 1;         // тени от солнца
    float shadowRes = 1;       // 0=1024, 1=1536, 2=2048
    float shadowSoft = 1.2f;   // мягкость теней (множитель ядра PCF)
    float gamma = 2.2f;
    float exposure = 1.05f;
    float brightness = 1.0f;
    float contrast = 1.05f;
    float saturation = 1.08f;
    float sunIntensity = 1.0f;
    float ambient = 1.0f;      // заполняющий свет неба
    float aoStrength = 1.0f;   // сила затенения в углах (AO)
    float emissive = 1.0f;     // яркость светящихся материалов
    float specular = 1.0f;     // сила бликов
    float clouds = 0.8f;       // плотность облаков
    float cloudQuality = 2;    // 0..2 (октавы шума)
    float glassAlpha = 0.42f;  // прозрачность стекла
    float particles = 2;       // качество частиц 0..2
    float debrisShadows = 1;   // тени от обломков и дыма

    // ------------------------- ЗВУК (14) -------------------------
    float masterVol = 1.0f;
    float sfxVol = 1.0f;
    float uiVol = 0.8f;
    float ambientVol = 0.55f;   // ветер и гул окружения
    float explosionVol = 1.0f;
    float weaponVol = 1.0f;
    float breakVol = 1.0f;
    float stepVol = 0.8f;
    float pitchVar = 1.0f;      // разброс высоты тона
    float reverb = 0.35f;       // реверберация
    float echo = 0.15f;         // эхо
    float stereo = 1.0f;        // ширина стереопанорамы
    float voices = 24;          // макс. одновременных голосов (8..32)
    float audioQuality = 2;     // 0 эконом, 1 стандарт, 2 кино

    // ------------------------- УПРАВЛЕНИЕ (15) -------------------------
    float sens = 1.0f;          // чувствительность обзора
    float sensY = 1.0f;         // чувствительность по вертикали
    float invertY = 0;          // инверсия вертикали
    float invertX = 0;          // инверсия горизонтали
    float joySize = 1.0f;       // размер джойстика
    float deadzone = 0.12f;     // мёртвая зона джойстика
    float moveSpeed = 1.0f;     // скорость ходьбы
    float sprintMul = 1.35f;    // множитель бега
    float jumpForce = 1.0f;     // сила прыжка
    float tapFire = 1;          // тап по экрану применяет инструмент
    float lookSmooth = 0.35f;   // инерция обзора
    float haptics = 1.0f;       // сила вибрации
    float fireBtnSize = 1.0f;   // размер кнопки «ОГОНЬ»
    float crosshair = 2;        // 0 выкл, 1 простой, 2 полный
    float autoSprint = 1;       // бег при полном отклонении джойстика

    // ------------------------- ФИЗИКА (13) -------------------------
    float gravity = 1.0f;       // гравитация обломков
    float bounce = 0.35f;       // упругость обломков
    float friction = 0.55f;     // трение обломков
    float debrisLife = 1.0f;    // время жизни обломков
    float debrisCount = 1.0f;   // количество обломков
    float debrisSpin = 1.0f;    // вращение обломков
    float explPower = 1.0f;     // сила взрывов
    float explRadius = 1.0f;    // радиус взрывов
    float collapse = 0.5f;      // обрушение непрочных конструкций (0..1)
    float wind = 0.25f;         // ветер (дым, пыль)
    float smoke = 1.0f;         // количество дыма
    float sparks = 1.0f;        // количество искр
    float voxelRest = 1.0f;     // «физичность»: опора и трение об воксели

    // ------------------------- ИНТЕРФЕЙС (10) -------------------------
    float showFps = 1;
    float showHints = 1;
    float showScore = 1;        // панель очков
    float showDestroyed = 1;    // счётчик вокселей
    float showMaterial = 1;     // материал и дальность под прицелом
    float panelAlpha = 0.85f;   // непрозрачность панелей HUD
    float popups = 1;           // всплывающие очки
    float shakeAmount = 1.0f;   // сила тряски камеры
    float sandboxHud = 1;       // подсказки режима песочницы
    float resultDetails = 1;    // подробная статистика на экране итогов

    // ------------------------- ИГРА (12) -------------------------
    float missionTime = 240;    // время миссии, с (60..600)
    float targetBonus = 2000;   // бонус за уничтожение цели
    float timeBonus = 15;       // бонус за оставшуюся секунду
    float scoreMul = 1.0f;      // множитель очков
    float hammerPower = 1.0f;   // сила кувалды
    float shotgunPower = 1.0f;  // сила дробовика
    float rocketPower = 1.0f;   // сила ракеты
    float sculptorPower = 1.0f; // сила скульптора
    float cooldownMul = 1.0f;   // множитель перезарядки
    float chain = 1;            // цепные взрывы
    float startTool = 0;        // стартовый инструмент 0..3
    float sandboxTimer = 0;     // таймер в песочнице
};

// ------------------------- перечисления (подписи) -------------------------
static const char* const kPresetNames[4] = {"НИЗКОЕ", "СРЕДНЕЕ", "ВЫСОКОЕ", "УЛЬТРА"};
static const char* const kShadowResNames[3] = {"1024", "1536", "2048"};
static const char* const kQuality3[3] = {"НИЗКОЕ", "СРЕДНЕЕ", "ВЫСОКОЕ"};
static const char* const kAudioQNames[3] = {"ЭКОНОМ", "СТАНДАРТ", "КИНО"};
static const char* const kCrossNames[3] = {"ВЫКЛ", "ПРОСТОЙ", "ПОЛНЫЙ"};
static const char* const kToolOptNames[4] = {"КУВАЛДА", "ДРОБОВИК", "РАКЕТА", "СКУЛЬПТОР"};

struct ParamDef {
    const char* label;
    const char* suffix;
    uint8_t section, type;
    uint16_t off;
    float min, max, step;
    const char* const* names;
    uint8_t nnames;
};

#define CFG_OFF(f) ((uint16_t)offsetof(Settings, f))
#define P_BOOL(lbl, sec, f) {lbl, "", (uint8_t)(sec), PT_BOOL, CFG_OFF(f), 0.f, 1.f, 1.f, nullptr, 0}
#define P_INT(lbl, sec, f, mn, mx, st, suf) {lbl, suf, (uint8_t)(sec), PT_INT, CFG_OFF(f), mn, mx, st, nullptr, 0}
#define P_FLT(lbl, sec, f, mn, mx, st, suf) {lbl, suf, (uint8_t)(sec), PT_FLOAT, CFG_OFF(f), mn, mx, st, nullptr, 0}
#define P_ENUM(lbl, sec, f, names) {lbl, "", (uint8_t)(sec), PT_ENUM, CFG_OFF(f), 0.f, (float)(sizeof(names) / sizeof(names[0]) - 1), 1.f, names, (uint8_t)(sizeof(names) / sizeof(names[0]))}

// Таблица всех параметров. Порядок внутри раздела = порядок строк на экране.
static const ParamDef kParams[] = {
    // ======================== ГРАФИКА ========================
    P_ENUM("Качество графики", S_GRAPHICS, preset, kPresetNames),
    P_INT ("Дальность прорисовки", S_GRAPHICS, drawDist, 50.f, 140.f, 10.f, " м"),
    P_FLT ("Плотность тумана", S_GRAPHICS, fogDensity, 0.f, 0.05f, 0.002f, ""),
    P_INT ("Угол обзора", S_GRAPHICS, fov, 60.f, 100.f, 2.f, "°"),
    P_BOOL("Тени от солнца", S_GRAPHICS, shadows),
    P_ENUM("Карта теней", S_GRAPHICS, shadowRes, kShadowResNames),
    P_FLT ("Мягкость теней", S_GRAPHICS, shadowSoft, 0.4f, 2.6f, 0.2f, ""),
    P_FLT ("Экспозиция", S_GRAPHICS, exposure, 0.6f, 1.6f, 0.05f, ""),
    P_FLT ("Яркость", S_GRAPHICS, brightness, 0.7f, 1.4f, 0.05f, ""),
    P_FLT ("Контрастность", S_GRAPHICS, contrast, 0.8f, 1.35f, 0.05f, ""),
    P_FLT ("Насыщенность", S_GRAPHICS, saturation, 0.f, 1.6f, 0.05f, ""),
    P_FLT ("Гамма", S_GRAPHICS, gamma, 1.6f, 2.6f, 0.1f, ""),
    P_FLT ("Яркость солнца", S_GRAPHICS, sunIntensity, 0.5f, 1.6f, 0.05f, ""),
    P_FLT ("Свет неба", S_GRAPHICS, ambient, 0.5f, 1.6f, 0.05f, ""),
    P_FLT ("Затенение углов (AO)", S_GRAPHICS, aoStrength, 0.f, 1.5f, 0.1f, ""),
    P_FLT ("Свечение материалов", S_GRAPHICS, emissive, 0.4f, 2.0f, 0.1f, ""),
    P_FLT ("Сила бликов", S_GRAPHICS, specular, 0.f, 2.0f, 0.1f, ""),
    P_FLT ("Плотность облаков", S_GRAPHICS, clouds, 0.f, 1.0f, 0.05f, ""),
    P_ENUM("Качество облаков", S_GRAPHICS, cloudQuality, kQuality3),
    P_FLT ("Прозрачность стекла", S_GRAPHICS, glassAlpha, 0.2f, 0.7f, 0.04f, ""),
    P_ENUM("Качество частиц", S_GRAPHICS, particles, kQuality3),
    P_BOOL("Тени от обломков", S_GRAPHICS, debrisShadows),

    // ======================== ЗВУК ========================
    P_FLT ("Общая громкость", S_SOUND, masterVol, 0.f, 1.5f, 0.05f, ""),
    P_FLT ("Громкость эффектов", S_SOUND, sfxVol, 0.f, 1.5f, 0.05f, ""),
    P_FLT ("Громкость интерфейса", S_SOUND, uiVol, 0.f, 1.5f, 0.05f, ""),
    P_FLT ("Громкость окружения", S_SOUND, ambientVol, 0.f, 1.5f, 0.05f, ""),
    P_FLT ("Громкость взрывов", S_SOUND, explosionVol, 0.f, 1.5f, 0.05f, ""),
    P_FLT ("Громкость оружия", S_SOUND, weaponVol, 0.f, 1.5f, 0.05f, ""),
    P_FLT ("Громкость разрушений", S_SOUND, breakVol, 0.f, 1.5f, 0.05f, ""),
    P_FLT ("Громкость шагов", S_SOUND, stepVol, 0.f, 1.5f, 0.05f, ""),
    P_FLT ("Разброс высоты тона", S_SOUND, pitchVar, 0.f, 2.0f, 0.1f, ""),
    P_FLT ("Реверберация", S_SOUND, reverb, 0.f, 1.0f, 0.05f, ""),
    P_FLT ("Эхо", S_SOUND, echo, 0.f, 1.0f, 0.05f, ""),
    P_FLT ("Стереоширина", S_SOUND, stereo, 0.f, 1.5f, 0.1f, ""),
    P_INT ("Голосов одновременно", S_SOUND, voices, 8.f, 32.f, 2.f, ""),
    P_ENUM("Качество звука", S_SOUND, audioQuality, kAudioQNames),

    // ======================== УПРАВЛЕНИЕ ========================
    P_FLT ("Чувствительность обзора", S_CONTROLS, sens, 0.3f, 3.0f, 0.1f, ""),
    P_FLT ("Чувствительность по Y", S_CONTROLS, sensY, 0.3f, 3.0f, 0.1f, ""),
    P_BOOL("Инверсия вертикали", S_CONTROLS, invertY),
    P_BOOL("Инверсия горизонтали", S_CONTROLS, invertX),
    P_FLT ("Размер джойстика", S_CONTROLS, joySize, 0.6f, 1.6f, 0.1f, ""),
    P_FLT ("Мёртвая зона джойстика", S_CONTROLS, deadzone, 0.02f, 0.4f, 0.02f, ""),
    P_FLT ("Скорость ходьбы", S_CONTROLS, moveSpeed, 0.6f, 1.6f, 0.05f, ""),
    P_FLT ("Скорость бега", S_CONTROLS, sprintMul, 1.0f, 1.8f, 0.05f, "×"),
    P_FLT ("Сила прыжка", S_CONTROLS, jumpForce, 0.6f, 1.5f, 0.05f, ""),
    P_BOOL("Тап по экрану — выстрел", S_CONTROLS, tapFire),
    P_FLT ("Плавность обзора", S_CONTROLS, lookSmooth, 0.f, 1.f, 0.05f, ""),
    P_FLT ("Сила вибрации", S_CONTROLS, haptics, 0.f, 2.0f, 0.1f, ""),
    P_FLT ("Размер кнопки «ОГОНЬ»", S_CONTROLS, fireBtnSize, 0.75f, 1.3f, 0.05f, ""),
    P_ENUM("Прицел", S_CONTROLS, crosshair, kCrossNames),
    P_BOOL("Автобег", S_CONTROLS, autoSprint),

    // ======================== ФИЗИКА ========================
    P_FLT ("Гравитация обломков", S_PHYSICS, gravity, 0.3f, 2.0f, 0.1f, " g"),
    P_FLT ("Упругость обломков", S_PHYSICS, bounce, 0.f, 0.9f, 0.05f, ""),
    P_FLT ("Трение обломков", S_PHYSICS, friction, 0.f, 1.0f, 0.05f, ""),
    P_FLT ("Время жизни обломков", S_PHYSICS, debrisLife, 0.5f, 2.5f, 0.1f, "×"),
    P_FLT ("Количество обломков", S_PHYSICS, debrisCount, 0.3f, 2.0f, 0.1f, "×"),
    P_FLT ("Вращение обломков", S_PHYSICS, debrisSpin, 0.f, 2.5f, 0.1f, "×"),
    P_FLT ("Сила взрывов", S_PHYSICS, explPower, 0.5f, 2.0f, 0.05f, "×"),
    P_FLT ("Радиус взрывов", S_PHYSICS, explRadius, 0.6f, 1.8f, 0.05f, "×"),
    P_FLT ("Обрушение конструкций", S_PHYSICS, collapse, 0.f, 1.0f, 0.05f, ""),
    P_FLT ("Ветер", S_PHYSICS, wind, 0.f, 1.0f, 0.05f, ""),
    P_FLT ("Количество дыма", S_PHYSICS, smoke, 0.3f, 2.0f, 0.1f, "×"),
    P_FLT ("Количество искр", S_PHYSICS, sparks, 0.3f, 2.5f, 0.1f, "×"),
    P_FLT ("Опора обломков", S_PHYSICS, voxelRest, 0.5f, 1.5f, 0.05f, ""),

    // ======================== ИНТЕРФЕЙС ========================
    P_BOOL("Показывать FPS", S_INTERFACE, showFps),
    P_BOOL("Подсказки в игре", S_INTERFACE, showHints),
    P_BOOL("Панель очков", S_INTERFACE, showScore),
    P_BOOL("Счётчик вокселей", S_INTERFACE, showDestroyed),
    P_BOOL("Материал под прицелом", S_INTERFACE, showMaterial),
    P_FLT ("Непрозрачность панелей", S_INTERFACE, panelAlpha, 0.3f, 1.0f, 0.05f, ""),
    P_BOOL("Всплывающие очки", S_INTERFACE, popups),
    P_FLT ("Сила тряски камеры", S_INTERFACE, shakeAmount, 0.f, 2.0f, 0.1f, "×"),
    P_BOOL("Подсказки песочницы", S_INTERFACE, sandboxHud),
    P_BOOL("Подробные итоги", S_INTERFACE, resultDetails),

    // ======================== ИГРА ========================
    P_INT ("Время миссии", S_GAMEPLAY, missionTime, 60.f, 600.f, 30.f, " с"),
    P_INT ("Бонус за цель", S_GAMEPLAY, targetBonus, 0.f, 5000.f, 250.f, ""),
    P_INT ("Бонус за секунду", S_GAMEPLAY, timeBonus, 0.f, 40.f, 5.f, ""),
    P_FLT ("Множитель очков", S_GAMEPLAY, scoreMul, 0.2f, 3.0f, 0.1f, "×"),
    P_FLT ("Сила кувалды", S_GAMEPLAY, hammerPower, 0.5f, 2.0f, 0.05f, "×"),
    P_FLT ("Сила дробовика", S_GAMEPLAY, shotgunPower, 0.5f, 2.0f, 0.05f, "×"),
    P_FLT ("Сила ракеты", S_GAMEPLAY, rocketPower, 0.5f, 2.0f, 0.05f, "×"),
    P_FLT ("Сила скульптора", S_GAMEPLAY, sculptorPower, 0.5f, 2.0f, 0.05f, "×"),
    P_FLT ("Скорость перезарядки", S_GAMEPLAY, cooldownMul, 0.5f, 1.5f, 0.05f, "×"),
    P_BOOL("Цепные взрывы", S_GAMEPLAY, chain),
    P_ENUM("Стартовый инструмент", S_GAMEPLAY, startTool, kToolOptNames),
    P_BOOL("Таймер в песочнице", S_GAMEPLAY, sandboxTimer),
};
#undef P_BOOL
#undef P_INT
#undef P_FLT
#undef P_ENUM
#undef CFG_OFF

static const int PARAM_COUNT = (int)(sizeof(kParams) / sizeof(kParams[0]));

static const char* const kSectionNames[S_COUNT] = {
    "ГРАФИКА", "ЗВУК", "УПРАВЛЕНИЕ", "ФИЗИКА", "ИНТЕРФЕЙС", "ИГРА"
};

inline float& val(Settings& s, const ParamDef& d) { return *(float*)((char*)&s + d.off); }
inline float val(const Settings& s, const ParamDef& d) { return *(const float*)((const char*)&s + d.off); }

// Индексы параметров раздела: [begin, end)
inline void sectionRange(int sec, int& begin, int& end) {
    begin = 0;
    while (begin < PARAM_COUNT && kParams[begin].section < sec) begin++;
    end = begin;
    while (end < PARAM_COUNT && kParams[end].section == sec) end++;
}

inline void clampSettings(Settings& s) {
    for (int i = 0; i < PARAM_COUNT; i++) {
        const ParamDef& d = kParams[i];
        float& v = val(s, d);
        v = clampf(v, d.min, d.max);
        if (d.type == PT_ENUM) v = (float)(int)std::lround(v);
        if (d.type == PT_INT) v = std::round(v / d.step) * d.step;
    }
}

// Пресет качества меняет только параметры раздела «Графика» (кроме FOV).
inline void applyPreset(Settings& s, int preset) {
    s.preset = (float)clampf((float)preset, 0.f, 3.f);
    switch (preset) {
        case 0: // низкое — для слабых устройств
            s.drawDist = 70; s.fogDensity = 0.032f; s.shadows = 0; s.shadowRes = 0; s.shadowSoft = 0.8f;
            s.exposure = 1.05f; s.brightness = 1.05f; s.contrast = 1.0f; s.saturation = 1.05f; s.gamma = 2.2f;
            s.sunIntensity = 1.0f; s.ambient = 1.05f; s.aoStrength = 0.7f; s.emissive = 1.0f; s.specular = 0.4f;
            s.clouds = 0.55f; s.cloudQuality = 0; s.glassAlpha = 0.42f; s.particles = 0; s.debrisShadows = 0;
            break;
        case 1: // среднее
            s.drawDist = 95; s.fogDensity = 0.026f; s.shadows = 1; s.shadowRes = 0; s.shadowSoft = 1.0f;
            s.exposure = 1.05f; s.brightness = 1.0f; s.contrast = 1.03f; s.saturation = 1.06f; s.gamma = 2.2f;
            s.sunIntensity = 1.0f; s.ambient = 1.0f; s.aoStrength = 0.9f; s.emissive = 1.0f; s.specular = 0.7f;
            s.clouds = 0.7f; s.cloudQuality = 1; s.glassAlpha = 0.42f; s.particles = 1; s.debrisShadows = 1;
            break;
        case 2: // высокое
            s.drawDist = 120; s.fogDensity = 0.021f; s.shadows = 1; s.shadowRes = 1; s.shadowSoft = 1.2f;
            s.exposure = 1.05f; s.brightness = 1.0f; s.contrast = 1.05f; s.saturation = 1.08f; s.gamma = 2.2f;
            s.sunIntensity = 1.0f; s.ambient = 1.0f; s.aoStrength = 1.0f; s.emissive = 1.0f; s.specular = 1.0f;
            s.clouds = 0.8f; s.cloudQuality = 2; s.glassAlpha = 0.42f; s.particles = 2; s.debrisShadows = 1;
            break;
        default: // ультра
            s.drawDist = 140; s.fogDensity = 0.015f; s.shadows = 1; s.shadowRes = 2; s.shadowSoft = 1.6f;
            s.exposure = 1.08f; s.brightness = 1.0f; s.contrast = 1.08f; s.saturation = 1.12f; s.gamma = 2.2f;
            s.sunIntensity = 1.1f; s.ambient = 1.0f; s.aoStrength = 1.15f; s.emissive = 1.15f; s.specular = 1.3f;
            s.clouds = 0.9f; s.cloudQuality = 2; s.glassAlpha = 0.38f; s.particles = 2; s.debrisShadows = 1;
            break;
    }
}

// ------------------------- сериализация -------------------------
// Формат файла settings.cfg: "LDS2" (4 байта), uint32 count, count * float32.
static const uint32_t kFileMagic = 0x3253444Cu; // 'L' 'D' 'S' '2'
static const int kFileBytes = 8 + PARAM_COUNT * 4;

inline void serialize(const Settings& s, std::vector<uint8_t>& out) {
    out.assign((size_t)kFileBytes, 0);
    std::memcpy(out.data(), &kFileMagic, 4);
    uint32_t cnt = (uint32_t)PARAM_COUNT;
    std::memcpy(out.data() + 4, &cnt, 4);
    for (int i = 0; i < PARAM_COUNT; i++) {
        float v = val(s, kParams[i]);
        std::memcpy(out.data() + 8 + i * 4, &v, 4);
    }
}

inline bool deserialize(const std::vector<uint8_t>& in, Settings& s) {
    if ((int)in.size() < 8) return false;
    uint32_t magic = 0, cnt = 0;
    std::memcpy(&magic, in.data(), 4);
    std::memcpy(&cnt, in.data() + 4, 4);
    if (magic != kFileMagic || (int)cnt != PARAM_COUNT || (int)in.size() < 8 + (int)cnt * 4) return false;
    Settings t;
    for (int i = 0; i < PARAM_COUNT; i++) std::memcpy(&val(t, kParams[i]), in.data() + 8 + i * 4, 4);
    clampSettings(t);
    s = t;
    return true;
}

} // namespace cfg
