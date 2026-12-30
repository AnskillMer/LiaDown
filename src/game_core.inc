
// ------------------------------- вспомогательное -------------------------------
static inline uint32_t RGBA(int r, int g, int b, int a = 255) {
    return ((uint32_t)r << 24) | ((uint32_t)g << 16) | ((uint32_t)b << 8) | (uint32_t)a;
}
static inline uint32_t withAlpha(uint32_t c, int a) { return (c & 0xffffff00u) | (uint32_t)a; }

static const uint32_t COL_ACCENT = RGBA(255, 140, 44);
static const uint32_t COL_ACCENT2 = RGBA(86, 220, 255);
static const uint32_t COL_WHITE = RGBA(240, 244, 250);
static const uint32_t COL_DIM = RGBA(170, 180, 196);
static const uint32_t COL_DARK = RGBA(12, 14, 20);
static const uint32_t COL_PANEL = RGBA(14, 17, 25, 214);
static const uint32_t COL_RED = RGBA(255, 86, 60);
static const uint32_t COL_GREEN = RGBA(120, 230, 140);
static const uint32_t COL_CARD = RGBA(26, 32, 46, 235);
static const uint32_t COL_ROW = RGBA(22, 27, 38, 200);

// Альфа панелей HUD с учётом настройки «Непрозрачность панелей» (0.85 — базовое значение).
static inline int pa(const cfg::Settings& s, int a) {
    return (int)clampf((float)a * s.panelAlpha / 0.85f, 0.f, 255.f);
}

static Vec3 dirFromAngles(float yaw, float pitch) {
    float cp = std::cos(pitch);
    return Vec3(std::sin(yaw) * cp, std::sin(pitch), -std::cos(yaw) * cp);
}
static Vec3 rightFromYaw(float yaw) { return Vec3(std::cos(yaw), 0.f, std::sin(yaw)); }

static Vec3 rotateVecQuat(const Vec3& v, float qx, float qy, float qz, float qw) {
    // v' = v + 2*q.xyz x (q.xyz x v + q.w*v)
    Vec3 q(qx, qy, qz);
    Vec3 t = cross(q, v) + v * qw;
    return v + cross(q, t) * 2.f;
}

// ============================ Game::Impl ============================
struct Game::Impl : public GameBase {
    explicit Impl(Platform& p) : GameBase(p) {}
};

Game::Game(Platform& plat) : impl(new Impl(plat)) {}
Game::~Game() { delete impl; }
void Game::init() { impl->init(); }
void Game::tick(float dt, std::vector<TouchEvent>& events, int w, int h) { impl->tick(dt, events, w, h); }

// ------------------------------- init -------------------------------
void GameBase::init() {
    rng.seed(1337);
    r.init();
    audioInit();

    std::vector<uint8_t> data;
    if (plat.asset("font.bin", data)) r.loadFont(data);
    else LOGI("не найден assets/font.bin");
    if (plat.asset("models.bin", data)) r.loadModels(data);
    else LOGI("не найден assets/models.bin");
    if (plat.asset("props.bin", data)) world.loadProps(data);
    else LOGI("не найден assets/props.bin");

    toolModel[0] = r.modelId("hammer");
    toolModel[1] = r.modelId("shotgun");
    toolModel[2] = r.modelId("launcher");
    toolModel[3] = r.modelId("sculptor");
    LOGI("модели инструментов: %d %d %d %d", toolModel[0], toolModel[1], toolModel[2], toolModel[3]);

    loadSettings();
    applySettings();
    resetWorld();
    state = ST_MENU;
    plat.audioStart();
}

void GameBase::resetWorld() {
    world.generate(20261230u);
    world.rebuildDirty();
    r.uploadDirtyChunks(world);
    particles.clear();
    rockets.clear();
    pendingExpl.clear();
    // цели миссии
    struct T { const char* name; int x0, y0, z0, x1, y1, z1; };
    // области с запасом перекрывают воксельные модели целей (M_TARGET встречается только в них)
    static const T defs[3] = {
        {"Генератор", 102, 9, 40, 132, 26, 64},
        {"Тотем", 86, 9, 82, 106, 36, 102},
        {"Кристалл", 103, 12, 105, 122, 31, 124},
    };
    for (int i = 0; i < 3; i++) {
        targets[i].name = defs[i].name;
        targets[i].x0 = defs[i].x0; targets[i].y0 = defs[i].y0; targets[i].z0 = defs[i].z0;
        targets[i].x1 = defs[i].x1; targets[i].y1 = defs[i].y1; targets[i].z1 = defs[i].z1;
        targets[i].total = world.countMat(defs[i].x0, defs[i].y0, defs[i].z0, defs[i].x1, defs[i].y1, defs[i].z1, M_TARGET);
        targets[i].remaining = targets[i].total;
        targets[i].destroyed = targets[i].total == 0;
    }
    // игрок
    player.pos = Vec3(34.f * VOXEL, 9.f * VOXEL + 0.01f, 130.f * VOXEL);
    player.vel = Vec3(0, 0, 0);
    player.yaw = 0.80f;
    player.pitch = -0.04f;
    player.onGround = false;
    player.bob = 0; player.stepDist = 0; player.camStep = 0;
    score = 0; destroyedCount = 0; placedCount = 0;
    missionTime = 0; playTime = 0;
    curTool = 0; cooldown = 0; swingT = 0; swingDur = 0.42f; swingHit = true; recoilT = 0; recoilDur = 0.3f;
    drillOn = false; fireTouch = -1; jumpTouch = -1;
    popupT = 0; popupVal = 0; shake = 0; hurtFlash = 0;
    noTargetsLeft = false;
}

void GameBase::startGame(int m) {
    mode = m;
    resetWorld();
    curTool = std::max(0, std::min(3, (int)std::lround(settings.startTool)));
    // отладочная точка старта для автотестов desktop-харнесса: LD_SPAWN="vx vy vz yaw pitch"
    if (const char* s = getenv("LD_SPAWN")) {
        float vx, vy, vz, yw, pt;
        if (std::sscanf(s, "%f %f %f %f %f", &vx, &vy, &vz, &yw, &pt) == 5) {
            player.pos = Vec3(vx * VOXEL, vy * VOXEL, vz * VOXEL);
            player.yaw = yw; player.pitch = pt;
            player.vel = Vec3(0, 0, 0);
        }
    }
    state = ST_PLAY;
    hintT = (getenv("LD_NOHINT") ? 0.f : 10.f);
    audioPlay(SFX_CLICK, 0.7f);
    if (mode == 1) {
        missionLimit = settings.missionTime;
        noTargetsLeft = false;
    } else {
        // песочница: без таймера, если он не включён настройкой «Таймер в песочнице»
        missionLimit = settings.sandboxTimer > 0.5f ? settings.missionTime : 0.f;
    }
    ambState = -1;
}

// ------------------------------- настройки -------------------------------
void GameBase::loadSettings() {
    // settings.cfg формата LDS2 (фиксированный размер kFileBytes); старые/битые файлы игнорируются
    static uint8_t buf[cfg::kFileBytes];
    if (!plat.loadData("settings.cfg", buf, (size_t)cfg::kFileBytes)) {
        LOGI("settings.cfg: нет файла или старый формат, используются настройки по умолчанию");
    } else {
        std::vector<uint8_t> in(buf, buf + cfg::kFileBytes);
        if (!cfg::deserialize(in, settings)) LOGI("settings.cfg: неизвестный формат, используются настройки по умолчанию");
    }
    cfg::clampSettings(settings);
    // отладочная строка для автотестов: LD_SET="idx:val,idx:val" (переопределяет параметры после загрузки)
    if (const char* s = getenv("LD_SET")) {
        while (*s) {
            int idx = -1; float v = 0.f; int used = 0;
            if (std::sscanf(s, "%d:%f%n", &idx, &v, &used) == 2 && idx >= 0 && idx < cfg::PARAM_COUNT) {
                cfg::val(settings, cfg::kParams[idx]) = v;
            }
            const char* comma = std::strchr(s, ',');
            if (!comma) break;
            s = comma + 1;
        }
        cfg::clampSettings(settings);
    }
}

void GameBase::saveSettings() {
    std::vector<uint8_t> out;
    cfg::serialize(settings, out);
    plat.saveData("settings.cfg", out.data(), (int)out.size());
}

void GameBase::applySettings() {
    cfg::clampSettings(settings);
    // тени: выключены или один из трёх размеров карты
    int ssz = 0;
    if (settings.shadows > 0.5f) {
        int rsel = (int)std::lround(settings.shadowRes);
        ssz = rsel <= 0 ? 1024 : (rsel == 1 ? 1536 : 2048);
    }
    r.setShadowMapSize(ssz);
    int pq = std::max(0, std::min(2, (int)std::lround(settings.particles)));
    maxParticles = pq == 0 ? 600 : (pq == 1 ? 1000 : 1500);

    AudioConfig ac;
    ac.master = settings.masterVol;
    ac.sfx = settings.sfxVol;
    ac.ui = settings.uiVol;
    ac.ambient = settings.ambientVol;
    ac.explosions = settings.explosionVol;
    ac.weapons = settings.weaponVol;
    ac.breaks = settings.breakVol;
    ac.steps = settings.stepVol;
    ac.reverb = settings.reverb;
    ac.echo = settings.echo;
    ac.stereo = settings.stereo;
    ac.voices = (int)std::lround(settings.voices);
    ac.quality = (int)std::lround(settings.audioQuality);
    // ветер окружения: тише в паузе и на экране итогов
    ac.ambientOn = settingsOpen ? 0.25f : (state == ST_PLAY ? 0.65f : (state == ST_MENU ? 0.45f : 0.25f));
    audioSetConfig(ac);
}

void GameBase::applyPreset(int preset) {
    cfg::applyPreset(settings, preset);
    applySettings();
    saveSettings();
}

void GameBase::vibrate(int ms) {
    if (settings.haptics > 0.01f) plat.vibrate((int)((float)ms * settings.haptics));
}

void GameBase::play(int sfx, float vol, float pitch, float pan) {
    // лёгкий случайный разброс высоты тона (настройка «Разброс высоты тона»)
    if (settings.pitchVar > 0.001f) pitch *= 1.f + rng.range(-0.06f, 0.06f) * settings.pitchVar;
    audioPlay(sfx, vol, pitch, pan);
}

void GameBase::formatParam(const cfg::ParamDef& d, float v, char* out, size_t n) const {
    switch (d.type) {
        case cfg::PT_ENUM: {
            int k = std::max(0, std::min((int)d.nnames - 1, (int)std::lround(v)));
            std::snprintf(out, n, "%s", d.names[k]);
            break;
        }
        case cfg::PT_BOOL:
            std::snprintf(out, n, "%s", v > 0.5f ? "ВКЛ" : "ВЫКЛ");
            break;
        case cfg::PT_INT:
            if (d.suffix && d.suffix[0]) std::snprintf(out, n, "%d%s", (int)std::lround(v), d.suffix);
            else std::snprintf(out, n, "%d", (int)std::lround(v));
            break;
        default: {
            int dec = d.step >= 0.099f ? 2 : 3;
            if (d.suffix && d.suffix[0]) std::snprintf(out, n, "%.*f%s", dec, v, d.suffix);
            else std::snprintf(out, n, "%.*f", dec, v);
            break;
        }
    }
}

void GameBase::adjustParam(int idx, int dir) {
    if (idx < 0 || idx >= cfg::PARAM_COUNT) return;
    const cfg::ParamDef& d = cfg::kParams[idx];
    if ((int)d.section != setTab) return;
    if (idx == 0) {
        // «Качество графики» — пресет: меняет только раздел «Графика» (кроме FOV)
        int np = (((int)std::lround(settings.preset) + dir) % 4 + 4) % 4;
        cfg::applyPreset(settings, np);
    } else {
        float& v = cfg::val(settings, d);
        if (d.type == cfg::PT_ENUM) {
            int cnt = (int)d.nnames;
            v = (float)((((int)std::lround(v) + dir) % cnt + cnt) % cnt);
        } else if (d.type == cfg::PT_BOOL) {
            v = v > 0.5f ? 0.f : 1.f;
        } else {
            v = clampf(v + d.step * (float)dir, d.min, d.max);
            if (d.type == cfg::PT_INT) v = std::round(v / d.step) * d.step;
            v = clampf(v, d.min, d.max);
        }
    }
    applySettings();
    saveSettings();
    // в разделе «Звук» — короткий бип для оценки громкости, иначе щелчок
    if (d.section == cfg::S_SOUND) audioPlay(SFX_BEEP, 0.55f, 1.f, 0.f);
    else audioPlay(SFX_CLICK, 0.6f);
}

int GameBase::setSectionCount() const {
    int b, e; cfg::sectionRange(setTab, b, e);
    return e - b;
}
float GameBase::setMaxScroll() const {
    return std::max(0.f, (float)(setSectionCount() - SET_VISIBLE));
}
float GameBase::toolCooldown(int t) const {
    float base = t == 0 ? 0.58f : (t == 1 ? 0.85f : (t == 2 ? 1.45f : 0.06f));
    return base * settings.cooldownMul;
}

// ------------------------------- цели -------------------------------
void GameBase::updateTargets() {
    if (mode != 1 || state != ST_PLAY) return;
    int done = 0;
    for (int i = 0; i < 3; i++) {
        Target& t = targets[i];
        if (!t.destroyed) {
            int rem = world.countMat(t.x0, t.y0, t.z0, t.x1, t.y1, t.z1, M_TARGET);
            if (rem <= 0) {
                t.destroyed = true;
                t.remaining = 0;
                int bonus = (int)(settings.targetBonus * settings.scoreMul + 0.5f);
                score += bonus;
                char pb[64];
                std::snprintf(pb, sizeof(pb), "ЦЕЛЬ УНИЧТОЖЕНА  +%d", bonus);
                popupVal = bonus; popupT = 1.6f; popupText = pb;
                play(SFX_WIN, 0.55f);
                vibrate(40);
            } else t.remaining = rem;
        }
        if (t.destroyed) done++;
    }
    if (done >= 3 && state == ST_PLAY) {
        resultWin = true;
        state = ST_RESULT;
        resultTime = missionTime;
        finalScore = score + std::max(0, (int)(missionLimit - missionTime)) * (int)std::lround(settings.timeBonus);
        score = finalScore;
        play(SFX_WIN, 0.9f);
        vibrate(80);
    }
}

// ------------------------------- разрушение -------------------------------
void GameBase::addScoreFor(const CarveStat& st) {
    int pts = (int)(st.scoreSum * 10.f * settings.scoreMul + 0.5f);
    if (pts <= 0) return;
    score += pts;
    if (popupT < 0.25f) { popupVal = pts; popupT = 1.0f; popupText.clear(); }
    else if (popupText.empty()) popupVal += pts;
}

CarveStat GameBase::carve(Vec3 centerVox, float radiusVox, float jitter, int maxDebris, float power, bool chain) {
    CarveStat st;
    debrisBuf.clear();
    int md = std::max(1, (int)std::lround((float)maxDebris * settings.debrisCount));
    st = world.carveSphere(centerVox, radiusVox, jitter, md, debrisBuf, rng);
    if (st.total == 0) return st;
    destroyedCount += st.total;
    addScoreFor(st);
    if (chain) {
        for (const Vec3& eh : world.lastExplosiveHits) {
            PendingExpl pe;
            pe.pos = eh;
            pe.delay = 0.08f + rng.f() * 0.14f;
            pe.radius = std::max(6.f, radiusVox * 1.05f);
            pendingExpl.push_back(pe);
        }
    }
    if (!debrisBuf.empty()) spawnDebris(debrisBuf, centerVox, power);
    if (st.glass > 0) play(SFX_BREAK_GLASS, 0.55f);
    if (st.wood > 2) play(SFX_BREAK_WOOD, 0.5f);
    if (settings.collapse > 0.01f) collapseCheck(centerVox, radiusVox);
    return st;
}
