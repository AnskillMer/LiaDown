// LiaDown — игровая логика: игрок, инструменты, разрушение, цели, меню, HUD.
#include "game.h"
#include "game_impl.h"
#include <cstdlib>
#include "audio.h"
#include <GLES3/gl3.h>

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
        missionLimit = 240.f;
        noTargetsLeft = false;
    }
}

// ------------------------------- настройки -------------------------------
void GameBase::loadSettings() {
    uint8_t buf[32];
    if (plat.loadData("settings.cfg", buf, sizeof(buf)) && buf[0] == 7) {
        settings.quality = clampf((float)buf[1], 0, 2);
        settings.sound = buf[2] != 0;
        float s;
        std::memcpy(&s, buf + 4, 4);
        if (s > 0.2f && s < 4.f) settings.sens = s;
    }
}

void GameBase::saveSettings() {
    uint8_t buf[32] = {0};
    buf[0] = 7;
    buf[1] = (uint8_t)settings.quality;
    buf[2] = settings.sound ? 1 : 0;
    std::memcpy(buf + 4, &settings.sens, 4);
    plat.saveData("settings.cfg", buf, sizeof(buf));
}

void GameBase::applySettings() {
    int ssz = settings.quality == 0 ? 0 : (settings.quality == 1 ? 1024 : 2048);
    r.setShadowMapSize(ssz);
    maxParticles = settings.quality == 0 ? 480 : (settings.quality == 1 ? 760 : 1100);
}

void GameBase::play(int sfx, float vol, float pitch) {
    if (settings.sound) audioPlay(sfx, vol, pitch);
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
                score += 2000;
                popupVal = 2000; popupT = 1.6f; popupText = "ЦЕЛЬ УНИЧТОЖЕНА  +2000";
                play(SFX_WIN, 0.55f);
                plat.vibrate(40);
            } else t.remaining = rem;
        }
        if (t.destroyed) done++;
    }
    if (done >= 3 && state == ST_PLAY) {
        resultWin = true;
        state = ST_RESULT;
        resultTime = missionTime;
        finalScore = score + std::max(0, (int)(missionLimit - missionTime)) * 15;
        score = finalScore;
        play(SFX_WIN, 0.9f);
        plat.vibrate(80);
    }
}

// ------------------------------- разрушение -------------------------------
void GameBase::addScoreFor(const CarveStat& st) {
    int pts = (int)(st.scoreSum * 10.f + 0.5f);
    if (pts <= 0) return;
    score += pts;
    if (popupT < 0.25f) { popupVal = pts; popupT = 1.0f; popupText.clear(); }
    else if (popupText.empty()) popupVal += pts;
}

CarveStat GameBase::carve(Vec3 centerVox, float radiusVox, float jitter, int maxDebris, float power, bool chain) {
    CarveStat st;
    debrisBuf.clear();
    st = world.carveSphere(centerVox, radiusVox, jitter, maxDebris, debrisBuf, rng);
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
    return st;
}

void GameBase::spawnDebris(const std::vector<DestroyedVoxel>& vox, Vec3 centerVox, float power) {
    const float csize = VOXEL;
    for (const DestroyedVoxel& dv : vox) {
        if ((int)particles.size() >= maxParticles) {
            // вытесняем самый старый «лежачий» обломок или дым
            int victim = -1;
            for (size_t k = 0; k < particles.size(); k++) {
                if (particles[k].kind != 0 || particles[k].life < 4.f) { victim = (int)k; break; }
            }
            if (victim < 0) continue;
            particles[victim] = particles.back();
            particles.pop_back();
        }
        const MatDef& md = matDef(dv.mat);
        Particle p;
        p.kind = 0;
        Vec3 vc(dv.x + 0.5f, dv.y + 0.5f, dv.z + 0.5f);
        p.pos = vc * csize + Vec3(rng.range(-0.03f, 0.03f), rng.range(-0.03f, 0.03f), rng.range(-0.03f, 0.03f));
        Vec3 out = normalize(vc - centerVox + Vec3(rng.range(-0.4f, 0.4f), rng.range(-0.2f, 0.6f), rng.range(-0.4f, 0.4f)));
        p.vel = out * (power * rng.range(0.35f, 1.25f)) + Vec3(rng.range(-0.8f, 0.8f), rng.range(0.4f, 2.2f), rng.range(-0.8f, 0.8f));
        p.size = csize * rng.range(0.5f, 0.92f);
        float var = rng.range(0.82f, 1.12f);
        float lr = md.r / 255.f, lg = md.g / 255.f, lb = md.b / 255.f;
        p.r = lr * lr * var; p.g = lg * lg * var; p.b = lb * lb * var; p.a = 1.f;
        if (dv.mat == M_EXPLOSIVE) p.emis = 0.5f;
        else if (md.kind == MK_EMISSIVE && dv.mat != M_LAMP) p.emis = 0.85f;
        // случайная начальная ориентация
        float ax = rng.range(-1.f, 1.f), ay = rng.range(-1.f, 1.f), az = rng.range(-1.f, 1.f), ang = rng.range(0.f, 6.28f);
        Vec3 axis = normalize(Vec3(ax, ay, az) + Vec3(0.001f, 0.002f, 0.003f));
        float s = std::sin(ang * 0.5f);
        p.qx = axis.x * s; p.qy = axis.y * s; p.qz = axis.z * s; p.qw = std::cos(ang * 0.5f);
        p.angVel = Vec3(rng.range(-7.f, 7.f), rng.range(-7.f, 7.f), rng.range(-7.f, 7.f));
        p.life = p.maxLife = rng.range(4.5f, 9.f);
        p.gravity = 16.f; p.drag = 0.25f;
        p.mat = dv.mat;
        particles.push_back(p);
    }
}

void GameBase::spawnSmoke(Vec3 pos, int count, float spread, float up, float sizeMin, float sizeMax, float life, float shade) {
    for (int i = 0; i < count; i++) {
        if ((int)particles.size() >= maxParticles) {
            int victim = -1;
            for (size_t k = 0; k < particles.size(); k++) if (particles[k].kind != 0) { victim = (int)k; break; }
            if (victim < 0) continue;
            particles[victim] = particles.back();
            particles.pop_back();
        }
        Particle p;
        p.kind = 1;
        p.pos = pos + Vec3(rng.range(-spread, spread), rng.range(-spread * 0.6f, spread * 0.6f), rng.range(-spread, spread));
        p.vel = Vec3(rng.range(-1.2f, 1.2f), up * rng.range(0.5f, 1.3f), rng.range(-1.2f, 1.2f));
        p.size = rng.range(sizeMin, sizeMax);
        p.grow = rng.range(0.25f, 0.6f);
        float sh = shade * rng.range(0.75f, 1.15f);
        p.r = sh; p.g = sh * 0.97f; p.b = sh * 0.93f; p.a = 0.55f;
        p.emis = 0; p.life = p.maxLife = life * rng.range(0.7f, 1.2f);
        p.gravity = -0.35f; p.drag = 1.6f;
        p.angVel = Vec3(rng.range(-1.f, 1.f), rng.range(-1.f, 1.f), rng.range(-1.f, 1.f));
        p.qw = 1; p.kind = 1; p.mat = 0;
        particles.push_back(p);
    }
}

void GameBase::spawnSparks(Vec3 pos, int count, float power) {
    for (int i = 0; i < count; i++) {
        if ((int)particles.size() >= maxParticles) break;
        Particle p;
        p.kind = 2;
        p.pos = pos + Vec3(rng.range(-0.08f, 0.08f), rng.range(-0.08f, 0.08f), rng.range(-0.08f, 0.08f));
        Vec3 d = normalize(Vec3(rng.range(-1.f, 1.f), rng.range(-0.3f, 1.f), rng.range(-1.f, 1.f)));
        p.vel = d * power * rng.range(0.4f, 1.3f);
        p.size = rng.range(0.025f, 0.06f);
        p.r = 1.f; p.g = rng.range(0.45f, 0.8f); p.b = 0.15f; p.a = 1.f;
        p.emis = 1.0f; p.life = p.maxLife = rng.range(0.25f, 0.7f);
        p.gravity = 7.f; p.drag = 0.8f; p.qw = 1; p.kind = 2;
        particles.push_back(p);
    }
}

void GameBase::explode(Vec3 posM, float radiusVox, float shakeMul) {
    Vec3 cv = posM / VOXEL;
    CarveStat st = carve(cv, radiusVox, 0.22f, 200, 7.5f * std::min(1.6f, radiusVox / 8.f), true);
    // визуал и звук — всегда, даже если воксели не задело
    spawnSmoke(posM, 12, 0.5f, 2.4f, 0.35f, 0.75f, 2.2f, 0.28f);
    if (st.total > 0) spawnSmoke(posM, 8, 0.8f, 1.4f, 0.45f, 0.95f, 2.8f, 0.42f);
    spawnSparks(posM + Vec3(0, 0.15f, 0), 26, 10.f);
    float d = dist(posM, eyePos());
    float att = clampf(1.f - d / 34.f, 0.12f, 1.f);
    play(SFX_EXPLOSION, 0.95f * att, rng.range(0.9f, 1.08f));
    play(SFX_CRUMBLE, 0.5f * att, rng.range(0.85f, 1.1f));
    shake = std::max(shake, 0.55f * att * shakeMul);
    plat.vibrate((int)(60 * att * shakeMul));
    updateTargets();
}

void GameBase::updateExplosions(float dt) {
    for (size_t i = 0; i < pendingExpl.size();) {
        pendingExpl[i].delay -= dt;
        if (pendingExpl[i].delay <= 0.f) {
            Vec3 posM = pendingExpl[i].pos * VOXEL;
            float rad = pendingExpl[i].radius;
            pendingExpl.erase(pendingExpl.begin() + i);
            explode(posM, rad, 0.8f);
        } else i++;
    }
}

// ------------------------------- частицы -------------------------------
static inline bool solidAtV(const World& w, const Vec3& p) {
    return w.solid((int)std::floor(p.x), (int)std::floor(p.y), (int)std::floor(p.z));
}

void GameBase::updateParticles(float dt) {
    for (size_t i = 0; i < particles.size();) {
        Particle& p = particles[i];
        p.life -= dt;
        if (p.life <= 0.f) {
            particles[i] = particles.back();
            particles.pop_back();
            continue;
        }
        if (p.kind != 0) {
            // дым и искры: без столкновений с вокселями
            p.vel.y -= p.gravity * dt;
            p.vel *= std::max(0.f, 1.f - p.drag * dt);
            p.pos += p.vel * dt;
            if (p.kind == 1) {
                p.size += p.grow * dt;
                float k = p.life / p.maxLife;
                p.a = 0.5f * std::min(1.f, k * 2.2f) * std::min(1.f, (1.f - k) * 8.f + 0.25f);
                // интегрируем поворот
                float hx = 0.5f * p.angVel.x * dt, hy = 0.5f * p.angVel.y * dt, hz = 0.5f * p.angVel.z * dt;
                float qx = p.qx + hx * p.qw, qy = p.qy + hy * p.qw, qz = p.qz + hz * p.qw, qw = p.qw - hx * p.qx - hy * p.qy - hz * p.qz;
                float l = std::sqrt(qx * qx + qy * qy + qz * qz + qw * qw);
                if (l > 1e-6f) { p.qx = qx / l; p.qy = qy / l; p.qz = qz / l; p.qw = qw / l; }
            } else if (p.kind == 2) {
                p.a = clampf(p.life / p.maxLife * 1.6f, 0.f, 1.f);
            }
            i++;
            continue;
        }
        // обломок
        p.vel.y -= p.gravity * dt;
        p.vel *= std::max(0.f, 1.f - p.drag * dt);
        // вращение (кватернион)
        float hx = 0.5f * p.angVel.x * dt, hy = 0.5f * p.angVel.y * dt, hz = 0.5f * p.angVel.z * dt;
        {
            float qx = p.qx + hx * p.qw + (hy * p.qz - hz * p.qy);
            float qy = p.qy + hy * p.qw + (hz * p.qx - hx * p.qz);
            float qz = p.qz + hz * p.qw + (hx * p.qy - hy * p.qx);
            float qw = p.qw - (hx * p.qx + hy * p.qy + hz * p.qz);
            float l = std::sqrt(qx * qx + qy * qy + qz * qz + qw * qw);
            if (l > 1e-6f) { p.qx = qx / l; p.qy = qy / l; p.qz = qz / l; p.qw = qw / l; }
        }
        Vec3 oldP = p.pos / VOXEL;
        Vec3 np = oldP + (p.vel * dt) / VOXEL;
        bool collided = false;
        if (solidAtV(world, np)) {
            collided = true;
            // по Y
            Vec3 t(np.x, np.y, oldP.z);
            if (solidAtV(world, t)) {
                p.vel.y = std::fabs(p.vel.y) > 1.2f ? -p.vel.y * 0.32f : 0.f;
                np.y = oldP.y;
            }
            // по X
            t = Vec3(np.x, np.y, oldP.z);
            if (solidAtV(world, t)) {
                p.vel.x = -p.vel.x * 0.35f;
                np.x = oldP.x;
            }
            // по Z
            t = Vec3(np.x, np.y, np.z);
            if (solidAtV(world, t)) {
                p.vel.z = -p.vel.z * 0.35f;
                np.z = oldP.z;
            }
            if (solidAtV(world, np)) { np = oldP; p.vel = Vec3(0, 0, 0); }
            // трение при касании
            p.vel.x *= 0.9f; p.vel.z *= 0.9f;
            p.angVel *= 0.65f;
        }
        p.pos = np * VOXEL;
        // затухание в конце жизни
        if (p.life < 0.6f) p.size = std::max(0.005f, p.size * (1.f - dt / p.life));
        if (collided && p.vel.y == 0.f && length(p.vel) < 0.35f) {
            // лежит: продолжаем только вращение с затуханием
            p.angVel *= std::max(0.f, 1.f - 8.f * dt);
        }
        (void)rotateVecQuat;
        i++;
    }
}

// ------------------------------- игрок -------------------------------
Vec3 GameBase::eyePos() const {
    float bobY = -std::fabs(std::sin(player.bob)) * 0.032f * std::min(1.f, playerSpeed / 4.5f);
    return Vec3(player.pos.x, player.pos.y + EYE_H + player.camStep + bobY, player.pos.z);
}

bool GameBase::collideAt(const Vec3& p) const {
    const float x0 = p.x - PW, x1 = p.x + PW, y0 = p.y + 0.002f, y1 = p.y + PH - 0.002f, z0 = p.z - PW, z1 = p.z + PW;
    int ix0 = (int)std::floor(x0 / VOXEL), ix1 = (int)std::floor(x1 / VOXEL);
    int iy0 = (int)std::floor(y0 / VOXEL), iy1 = (int)std::floor(y1 / VOXEL);
    int iz0 = (int)std::floor(z0 / VOXEL), iz1 = (int)std::floor(z1 / VOXEL);
    for (int y = iy0; y <= iy1; y++)
        for (int z = iz0; z <= iz1; z++)
            for (int x = ix0; x <= ix1; x++)
                if (world.solid(x, y, z)) return true;
    return false;
}

void GameBase::updatePlayer(float dt, Vec2 move) {
    Player& pl = player;
    Vec3 fwd = dirFromAngles(pl.yaw, 0.f);
    Vec3 right = rightFromYaw(pl.yaw);
    float ml = std::sqrt(move.x * move.x + move.y * move.y);
    if (ml > 1.f) { move.x /= ml; move.y /= ml; ml = 1.f; }
    float speed = (move.y > 0.72f && ml > 0.93f) ? 6.1f : 4.5f;
    Vec3 wish = right * move.x + fwd * move.y;
    Vec3 target = wish * speed;
    float accel = pl.onGround ? 13.f : 3.5f;
    float k = 1.f - std::exp(-accel * dt);
    pl.vel.x = lerpf(pl.vel.x, target.x, k);
    pl.vel.z = lerpf(pl.vel.z, target.z, k);
    if (jumpTouch >= 0 && pl.onGround) {
        pl.vel.y = 6.05f;
        pl.onGround = false;
        play(SFX_JUMP, 0.35f);
    }
    pl.vel.y -= 17.f * dt;
    if (pl.vel.y < -32.f) pl.vel.y = -32.f;

    // --- X / Z со ступеньками ---
    const float stepH = 0.56f;
    for (int axis = 0; axis < 2; axis++) {
        float d = (axis == 0 ? pl.vel.x : pl.vel.z) * dt;
        if (std::fabs(d) < 1e-6f) continue;
        Vec3 np = pl.pos;
        if (axis == 0) np.x += d; else np.z += d;
        if (!collideAt(np)) { pl.pos = np; continue; }
        // попытка шагнуть вверх (только на земле)
        bool stepped = false;
        if (pl.onGround) {
            for (float h = 0.14f; h <= stepH + 0.01f; h += 0.14f) {
                Vec3 tp = np; tp.y = pl.pos.y + h;
                if (!collideAt(tp) && !collideAt(Vec3(tp.x, tp.y + 0.02f, tp.z))) {
                    pl.pos = tp;
                    pl.camStep -= (tp.y - (pl.pos.y - h));
                    pl.camStep = clampf(pl.camStep, -stepH, 0.f);
                    stepped = true;
                    break;
                }
            }
        }
        if (!stepped) {
            if (axis == 0) pl.vel.x = 0.f; else pl.vel.z = 0.f;
        }
    }

    // --- Y ---
    {
        float ny = pl.pos.y + pl.vel.y * dt;
        Vec3 np = pl.pos; np.y = ny;
        if (collideAt(np)) {
            if (pl.vel.y <= 0.f) {
                if (ny < 0.f) { ny = 0.f; pl.pos.y = 0.f; }
                else {
                    int vy = (int)std::floor(ny / VOXEL);
                    float top = (vy + 1) * VOXEL;
                    if (top > pl.pos.y + 0.001f) pl.pos.y = top; else pl.pos.y = pl.pos.y + 0.0005f;
                }
                if (pl.vel.y < -7.f) { shake = std::max(shake, 0.14f); play(SFX_STEP, 0.5f); }
                pl.vel.y = 0.f;
                pl.onGround = true;
            } else {
                pl.vel.y = 0.f;
            }
        } else {
            pl.pos.y = ny;
            pl.onGround = false;
        }
    }
    // визуальное сглаживание ступенек
    pl.camStep *= std::exp(-dt * 16.f);
    if (std::fabs(pl.camStep) < 0.001f) pl.camStep = 0.f;

    // скорость и покачивание
    float hs = std::sqrt(pl.vel.x * pl.vel.x + pl.vel.z * pl.vel.z);
    playerSpeed = hs;
    if (pl.onGround && hs > 0.4f) {
        pl.bob += dt * (5.5f + hs * 1.25f);
        pl.stepDist += hs * dt;
        if (pl.stepDist > 2.3f) { pl.stepDist = 0.f; play(SFX_STEP, 0.28f, rng.range(0.9f, 1.1f)); }
    } else {
        pl.bob += dt * 1.2f;
    }
}

// ------------------------------- инструменты -------------------------------
void GameBase::triggerUse() {
    tapFire = true;
}

void GameBase::updateTools(float dt) {
    if (cooldown > 0) cooldown -= dt;
    if (swingT > 0) {
        swingT -= dt;
        if (!swingHit && swingT <= swingDur - 0.15f) {
            swingHit = true;
            hammerImpact();
        }
        if (swingT < 0) swingT = 0;
    }
    if (recoilT > 0) { recoilT -= dt; if (recoilT < 0) recoilT = 0; }

    bool wantFire = (state == ST_PLAY) && (fireTouch >= 0 || tapFire);
    drillOn = false;
    int tk = curTool;
    if (wantFire && cooldown <= 0.f) {
        if (tk == 0) {
            swingT = swingDur; swingHit = false; cooldown = 0.58f; tapFire = false;
            play(SFX_SWING, 0.45f, rng.range(0.92f, 1.08f));
        } else if (tk == 1) {
            fireShotgun(); cooldown = 0.85f; recoilT = recoilDur = 0.3f; tapFire = false;
        } else if (tk == 2) {
            fireRocket(); cooldown = 1.45f; recoilT = recoilDur = 0.45f; tapFire = false;
        } else {
            sculptorTick();
            cooldown = 0.045f; tapFire = false;
            if (fireTouch >= 0) drillOn = true;
            else tapFire = false;
        }
    }
    if (tk == 3 && !(fireTouch >= 0 && state == ST_PLAY)) tapFire = false;
    audioSetLoop(0, (drillOn && settings.sound) ? 0.85f : 0.f);
}

void GameBase::hammerImpact() {
    Vec3 eye = eyePos();
    Vec3 fwd = dirFromAngles(player.yaw, player.pitch);
    RayHit h = world.raycast(eye / VOXEL, fwd, 3.4f / VOXEL, true);
    if (!h.hit) return;
    Vec3 c(h.x + 0.5f + h.nx * 0.45f, h.y + 0.5f + h.ny * 0.45f, h.z + 0.5f + h.nz * 0.45f);
    CarveStat st = carve(c, 3.2f, 0.32f, 34, 3.6f, true);
    if (st.total > 0) {
        play(SFX_HAMMER_HIT, 0.9f, rng.range(0.92f, 1.08f));
        spawnSmoke(c * VOXEL, 3, 0.22f, 0.8f, 0.12f, 0.24f, 0.9f, 0.45f);
        shake = std::max(shake, 0.16f);
        plat.vibrate(18);
        updateTargets();
    }
}

void GameBase::fireShotgun() {
    Vec3 eye = eyePos();
    Vec3 fwd = dirFromAngles(player.yaw, player.pitch);
    Vec3 right = rightFromYaw(player.yaw);
    Vec3 up = cross(right, fwd);
    int totalDestroyed = 0;
    for (int i = 0; i < 9; i++) {
        float ang = rng.range(0.f, 6.2832f), rad = rng.range(0.f, 1.f);
        float spread = rad * 0.085f;
        Vec3 d = normalize(fwd + right * (std::cos(ang) * spread) + up * (std::sin(ang) * spread));
        RayHit h = world.raycast(eye / VOXEL, d, 42.f / VOXEL, true);
        if (!h.hit) continue;
        Vec3 c(h.x + 0.5f + h.nx * 0.35f, h.y + 0.5f + h.ny * 0.35f, h.z + 0.5f + h.nz * 0.35f);
        CarveStat st = carve(c, 1.05f, 0.35f, 5, 2.6f, true);
        totalDestroyed += st.total;
        if (st.total > 0) spawnSmoke(c * VOXEL, 1, 0.08f, 0.5f, 0.07f, 0.15f, 0.6f, 0.5f);
    }
    play(SFX_SHOTGUN, 0.95f, rng.range(0.94f, 1.05f));
    spawnSmoke(eye + fwd * 0.8f, 3, 0.06f, 0.5f, 0.06f, 0.14f, 0.7f, 0.62f);
    shake = std::max(shake, 0.22f);
    plat.vibrate(30);
    if (totalDestroyed > 0) updateTargets();
    (void)swingT;
}

void GameBase::fireRocket() {
    Vec3 eye = eyePos();
    Vec3 fwd = dirFromAngles(player.yaw, player.pitch);
    Vec3 right = rightFromYaw(player.yaw);
    Vec3 up = cross(right, fwd);
    Rocket rk;
    rk.pos = eye + fwd * 0.55f + right * 0.16f - up * 0.16f;
    // если старт оказался в стене — поднимаем чуть вперёд по камере
    rk.vel = fwd * 25.f;
    rk.life = 4.f;
    rk.trailTimer = 0.f;
    rockets.push_back(rk);
    play(SFX_ROCKET_FIRE, 0.95f, rng.range(0.95f, 1.05f));
    shake = std::max(shake, 0.2f);
    plat.vibrate(25);
}

void GameBase::sculptorTick() {
    Vec3 eye = eyePos();
    Vec3 fwd = dirFromAngles(player.yaw, player.pitch);
    RayHit h = world.raycast(eye / VOXEL, fwd, 9.5f / VOXEL, true);
    if (!h.hit) return;
    Vec3 c(h.x + 0.5f + h.nx * 0.25f, h.y + 0.5f + h.ny * 0.25f, h.z + 0.5f + h.nz * 0.25f);
    CarveStat st = carve(c, 1.35f, 0.25f, 7, 2.0f, true);
    Vec3 hitM = (Vec3(h.x + 0.5f, h.y + 0.5f, h.z + 0.5f) + Vec3(h.nx, h.ny, h.nz) * 0.45f) * VOXEL;
    if (st.total > 0) {
        spawnSparks(hitM, 4, 3.2f);
        if (rng.f() < 0.5f) spawnSmoke(hitM, 1, 0.05f, 0.3f, 0.05f, 0.13f, 0.5f, 0.4f);
        shake = std::max(shake, 0.035f);
        updateTargets();
    }
}

void GameBase::updateRockets(float dt) {
    for (size_t i = 0; i < rockets.size();) {
        Rocket& rk = rockets[i];
        rk.life -= dt;
        rk.vel.y -= 2.2f * dt;
        Vec3 step = rk.vel * dt;
        float len = length(step);
        RayHit h = world.raycast(rk.pos / VOXEL, step / std::max(len, 1e-5f), len / VOXEL, true);
        bool boom = false;
        Vec3 boomPos = rk.pos;
        if (h.hit) {
            boom = true;
            boomPos = (Vec3(h.x + 0.5f, h.y + 0.5f, h.z + 0.5f) + Vec3(h.nx, h.ny, h.nz) * 0.35f) * VOXEL;
        } else {
            rk.pos += step;
            if (rk.pos.y < 0.f || rk.life <= 0.f || rk.pos.x < 0 || rk.pos.z < 0 || rk.pos.x > VOX_W * VOXEL || rk.pos.z > VOX_D * VOXEL) {
                boom = true; boomPos = rk.pos;
            }
        }
        rk.trailTimer -= dt;
        if (rk.trailTimer <= 0.f && !boom) {
            rk.trailTimer = 0.018f;
            spawnSmoke(rk.pos, 1, 0.03f, 0.2f, 0.07f, 0.14f, 0.9f, 0.68f);
            if ((int)particles.size() < maxParticles) {
                Particle p; p.kind = 2; p.pos = rk.pos; p.vel = Vec3(rng.range(-0.3f, 0.3f), rng.range(-0.3f, 0.3f), rng.range(-0.3f, 0.3f));
                p.size = 0.07f; p.r = 1.f; p.g = 0.6f; p.b = 0.2f; p.a = 1.f; p.emis = 1.f; p.life = p.maxLife = 0.16f; p.gravity = 0.f; p.qw = 1; p.kind = 2;
                particles.push_back(p);
            }
        }
        if (boom) {
            rockets.erase(rockets.begin() + i);
            explode(boomPos, 11.0f, 1.f);
        } else i++;
    }
}

// ------------------------------- ввод -------------------------------
void GameBase::handleEvents(std::vector<TouchEvent>& events) {
    for (const TouchEvent& e : events) {
        if (e.type == TouchEvent::BACK) {
            if (settingsOpen) { settingsOpen = false; saveSettings(); }
            else if (state == ST_PLAY) { state = ST_PAUSE; clearTouches(); }
            else if (state == ST_PAUSE) { state = ST_PLAY; clearTouches(); }
            else if (state == ST_RESULT) { state = ST_MENU; clearTouches(); }
            else plat.finish();
            continue;
        }
        if (e.type == TouchEvent::DOWN) onDown(e.id, Vec2(e.x / uiScale, e.y / uiScale));
        else if (e.type == TouchEvent::MOVE) onMove(e.id, Vec2(e.x / uiScale, e.y / uiScale));
        else onUp(e.id, e.type == TouchEvent::CANCEL);
    }
}

void GameBase::clearTouches() {
    touches.clear();
    joyId = -1; lookId = -1; fireTouch = -1; jumpTouch = -1;
    joy = Vec2(0, 0); joyOrigin = Vec2(0, 0); joyActive = false;
}

int GameBase::hitButton(const Vec2& p) const {
    // прямоугольные кнопки (панель инструментов и т.п.) приоритетнее круглых:
    // круг «ВВЕРХ» частично перекрывает пилюлю «СКУЛЬПТОР», и тап по ней должен выбирать инструмент
    for (const Btn& b : buttons) {
        if (!b.circle && p.x >= b.x && p.x <= b.x + b.w && p.y >= b.y && p.y <= b.y + b.h) return b.id;
    }
    for (const Btn& b : buttons) {
        if (!b.circle) continue;
        float dx = p.x - (b.x + b.w * 0.5f), dy = p.y - (b.y + b.h * 0.5f);
        float rad = b.w * 0.5f;
        if (dx * dx + dy * dy <= rad * rad) return b.id;
    }
    return 0;
}

void GameBase::activateButton(int id) {
    switch (id) {
        case B_PLAY: startGame(0); break;
        case B_MISSION: startGame(1); break;
        case B_SETTINGS: settingsOpen = true; audioPlay(SFX_CLICK, 0.6f); break;
        case B_EXIT: plat.finish(); break;
        case B_RESUME: state = ST_PLAY; audioPlay(SFX_CLICK, 0.6f); break;
        case B_RESTART: startGame(mode); break;
        case B_TOMENU: state = ST_MENU; mode = 0; audioPlay(SFX_CLICK, 0.6f); break;
        case B_AGAIN: startGame(mode); break;
        case B_PAUSE: state = ST_PAUSE; audioPlay(SFX_CLICK, 0.6f); break;
        case B_QUAL: settings.quality = (settings.quality + 1) % 3; applySettings(); saveSettings(); play(SFX_CLICK, 0.6f); break;
        case B_SHADOWS: settings.quality = (settings.quality == 0) ? 1 : 0; applySettings(); saveSettings(); play(SFX_CLICK, 0.6f); break;
        case B_SENS_DN: settings.sens = clampf(settings.sens - 0.15f, 0.35f, 3.f); saveSettings(); play(SFX_CLICK, 0.6f); break;
        case B_SENS_UP: settings.sens = clampf(settings.sens + 0.15f, 0.35f, 3.f); saveSettings(); play(SFX_CLICK, 0.6f); break;
        case B_SOUND: settings.sound = !settings.sound; saveSettings(); if (settings.sound) audioPlay(SFX_CLICK, 0.6f); break;
        case B_SET_CLOSE: settingsOpen = false; saveSettings(); audioPlay(SFX_CLICK, 0.6f); break;
        default: break;
    }
}

void GameBase::onDown(int id, Vec2 p) {
    // кнопки интерфейса
    int b = hitButton(p);
    if (b) {
        if (state == ST_PLAY) {
            if (b >= B_TOOL0 && b <= B_TOOL3) {
                curTool = b - B_TOOL0;
                cooldown = std::min(cooldown, 0.12f);
                tapFire = false;
                play(SFX_CLICK, 0.55f);
                return;
            }
            if (b == B_FIRE) { fireTouch = id; touchId[fireSlot = (fireSlot + 1) & 3] = id; return; }
            if (b == B_JUMP) { jumpTouch = id; return; }
        }
        activateButton(b);
        return;
    }
    if (state != ST_PLAY) return;
    Touch t;
    t.id = id; t.pos = p; t.start = p; t.time = playTime; t.moved = false;
    if (p.x < r.designW * 0.44f && p.y > r.designH * 0.18f) {
        if (joyId < 0) {
            joyId = id; joyOrigin = p; joy = Vec2(0, 0); joyActive = true;
            t.role = 1;
        } else t.role = 0;
    } else if (lookId < 0) {
        lookId = id; t.role = 2;
    } else t.role = 0;
    touches.push_back(t);
}

void GameBase::onMove(int id, Vec2 p) {
    if (id == fireTouch) return;
    if (id == jumpTouch) return;
    for (Touch& t : touches) {
        if (t.id != id) continue;
        Vec2 d = p - t.pos;
        if (t.role == 1) {
            Vec2 v = (p - joyOrigin) * (1.f / JOY_R);
            float l = std::sqrt(v.x * v.x + v.y * v.y);
            if (l > 1.f) v = v * (1.f / l);
            joy = v;
        } else if (t.role == 2) {
            float k = 0.0034f * settings.sens;
            player.yaw += d.x * k;
            player.pitch -= d.y * k;
            player.pitch = clampf(player.pitch, -1.45f, 1.45f);
            lookVel.x = lerpf(lookVel.x, d.x, 0.35f);
            lookVel.y = lerpf(lookVel.y, d.y, 0.35f);
            if (length(p - t.start) > 16.f) t.moved = true;
        }
        t.pos = p;
        return;
    }
}

void GameBase::onUp(int id, bool cancel) {
    if (id == fireTouch) { fireTouch = -1; return; }
    if (id == jumpTouch) { jumpTouch = -1; return; }
    for (size_t i = 0; i < touches.size(); i++) {
        Touch& t = touches[i];
        if (t.id != id) continue;
        if (t.role == 1) {
            joyId = -1; joyActive = false; joy = Vec2(0, 0);
        } else if (t.role == 2) {
            if (!cancel && !t.moved && (playTime - t.time) < 0.3f) {
                // короткий тап по зоне обзора — удар/выстрел
                if (cooldown <= 0.f) {
                    if (curTool == 0) { swingT = swingDur; swingHit = false; cooldown = 0.58f; play(SFX_SWING, 0.45f); }
                    else if (curTool == 1) { fireShotgun(); cooldown = 0.85f; recoilT = recoilDur = 0.3f; }
                    else if (curTool == 2) { fireRocket(); cooldown = 1.45f; recoilT = recoilDur = 0.45f; }
                    else { sculptorTap = 0.12f; }
                }
            }
            lookId = -1;
        }
        touches.erase(touches.begin() + i);
        return;
    }
}

// ------------------------------- обновление -------------------------------
void GameBase::update(float dt) {
    menuTime += dt;
    playTime += dt;
    if (hintT > 0) hintT -= dt;
    if (popupT > 0) popupT -= dt;
    lookVel = lookVel * std::exp(-dt * 9.f);
    if (shake > 0) { shake -= dt * 1.6f; if (shake < 0) shake = 0; }

    if (state == ST_PLAY) {
        if (mode == 1) {
            missionTime += dt;
            if (missionTime >= missionLimit) {
                resultWin = false;
                state = ST_RESULT;
                resultTime = missionTime;
                finalScore = score;
                play(SFX_FAIL, 0.9f);
                clearTouches();
            }
        }
        Vec2 move = joyActive ? joy : Vec2(0, 0);
        // мёртвая зона
        if (length(move) < 0.12f) move = Vec2(0, 0);
        else {
            float l = length(move);
            float m2 = (l - 0.12f) / 0.88f;
            move = move * (m2 / l);
        }
        // инверсия Y: джойстик вверх (отрицательный y экрана) → вперёд
        updatePlayer(dt, Vec2(move.x, -move.y));
        if (sculptorTap > 0) {
            sculptorTap -= dt;
            if (cooldown <= 0.f) { sculptorTick(); cooldown = 0.06f; }
        }
        updateTools(dt);
        updateRockets(dt);
        updateExplosions(dt);
        updateTargets();
    } else if (state == ST_PAUSE) {
        audioSetLoop(0, 0.f);
    } else {
        audioSetLoop(0, 0.f);
    }
    if (state == ST_PLAY || state == ST_PAUSE || state == ST_RESULT) updateParticles(dt);
    else if (!particles.empty()) particles.clear();
}

// ------------------------------- кадр -------------------------------
void GameBase::tick(float dt, std::vector<TouchEvent>& events, int w, int h) {
    if (w != r.screenW || h != r.screenH) {
        r.resize(w, h, 0);
        uiScale = (float)h / (float)r.designH;
    }
    fpsAccum += dt; fpsFrames++;
    if (fpsAccum >= 0.5f) { fps = fpsFrames / fpsAccum; fpsAccum = 0; fpsFrames = 0; }
    collectButtons();
    handleEvents(events);
    update(dt);
    world.rebuildDirty();
    r.uploadDirtyChunks(world);
    render();
}

void GameBase::render() {
    const int W = r.designW, H = r.designH;
    FrameParams fp;
    ViewPose vp = computeView();
    fp.camPos = vp.eye; fp.camFwd = vp.fwd; fp.camRight = vp.right; fp.camUp = cross(vp.right, vp.fwd);
    fp.fovY = vp.fov;
    fp.time = menuTime;
    fp.shadows = r.shadowsAvailable && r.shadowSize > 0;
    fp.fogDensity = 0.021f;
    r.renderScene(world, fp, particles);

    if (state == ST_PLAY || state == ST_PAUSE || state == ST_RESULT) drawViewmodel(fp);

    r.beginUI(W, H);
    if (state == ST_MENU) drawMenu();
    else {
        drawHud();
        if (state == ST_PAUSE) drawPause();
        else if (state == ST_RESULT) drawResult();
    }
    if (settingsOpen) drawSettings();
    r.uiFlush();
    (void)H;
}

GameBase::ViewPose GameBase::computeView() const {
    ViewPose v;
    if (state == ST_MENU) {
        float t = menuTime * 0.06f + 2.35f;
        const Vec3 center(10.f, 2.3f, 9.0f);
        Vec3 eye(center.x + std::cos(t) * 12.2f, 3.1f + std::sin(menuTime * 0.13f) * 1.3f, center.z + std::sin(t) * 12.2f);
        Vec3 look(center.x + std::sin(menuTime * 0.21f) * 1.0f, 2.2f, center.z - 0.5f);
        v.eye = eye;
        v.fwd = normalize(look - eye);
        v.right = normalize(cross(v.fwd, Vec3(0, 1, 0)));
        v.fov = radf(58.f);
        return v;
    }
    Vec3 sh(0, 0, 0);
    if (shake > 0.001f) {
        float s = shake * shake;
        sh = Vec3(std::sin(menuTime * 71.f) * 0.5f + std::sin(menuTime * 113.f + 1.3f) * 0.5f,
                  std::sin(menuTime * 89.f + 0.7f) * 0.6f + std::sin(menuTime * 131.f) * 0.4f,
                  std::sin(menuTime * 97.f + 2.1f) * 0.5f) * s * 0.09f;
    }
    float yaw = player.yaw + sh.x * 0.35f, pitch = clampf(player.pitch + sh.y * 0.35f, -1.5f, 1.5f);
    v.eye = eyePos() + Vec3(sh.x, sh.y, sh.z) * 0.6f;
    v.fwd = dirFromAngles(yaw, pitch);
    v.right = rightFromYaw(yaw);
    v.fov = radf(74.f);
    return v;
}

void GameBase::drawViewmodel(const FrameParams& fp) {
    (void)fp;
    int id = toolModel[curTool];
    if (id < 0) return;
    const Pose& base = kPoses[curTool];
    Pose p = base;
    // покачивание при ходьбе
    float bobAmt = clampf(playerSpeed / 4.5f, 0.f, 1.f);
    p.off.x += std::sin(player.bob) * 0.012f * bobAmt;
    p.off.y += -std::fabs(std::sin(player.bob)) * 0.016f * bobAmt + std::sin(menuTime * 1.7f) * 0.004f;
    // инерция обзора
    p.off.x += clampf(-lookVel.x * 0.00035f, -0.03f, 0.03f);
    p.off.y += clampf(lookVel.y * 0.00035f, -0.03f, 0.03f);
    p.yaw += clampf(-lookVel.x * 0.05f, -5.f, 5.f);
    p.pitch += clampf(lookVel.y * 0.05f, -5.f, 5.f);

    if (curTool == 0 && swingT > 0) {
        float pr = 1.f - swingT / swingDur; // 0..1
        if (pr < 0.34f) {
            float k = smoothstepf(0.f, 0.34f, pr);
            p.pitch += 26.f * k; p.roll -= 22.f * k; p.off.y += 0.09f * k; p.off.z += 0.07f * k; p.off.x += 0.03f * k;
        } else if (pr < 0.56f) {
            float k = smoothstepf(0.34f, 0.56f, pr);
            p.pitch += lerpf(26.f, -38.f, k); p.roll += lerpf(-22.f, 18.f, k);
            p.off.y += lerpf(0.09f, -0.20f, k); p.off.z += lerpf(0.07f, -0.15f, k); p.off.x += lerpf(0.03f, -0.10f, k);
        } else {
            float k = smoothstepf(0.56f, 1.f, pr);
            p.pitch += lerpf(-38.f, 0.f, k); p.roll += lerpf(18.f, 0.f, k);
            p.off.y += lerpf(-0.20f, 0.f, k); p.off.z += lerpf(-0.15f, 0.f, k); p.off.x += lerpf(-0.10f, 0.f, k);
        }
    }
    if (recoilT > 0 && (curTool == 1 || curTool == 2)) {
        float k = recoilT / recoilDur;
        float kick = std::sin(clampf(k, 0.f, 1.f) * PI_F * 0.5f);
        p.off.z += (curTool == 1 ? 0.055f : 0.11f) * kick;
        p.off.y += 0.018f * kick;
        p.pitch += (curTool == 1 ? 7.f : 12.f) * kick;
    }
    if (curTool == 3 && drillOn) {
        p.off.x += std::sin(menuTime * 83.f) * 0.003f;
        p.off.y += std::sin(menuTime * 67.f + 1.f) * 0.003f;
        p.pitch += -1.5f;
    }

    Mat4 proj = matPerspective(radf(62.f), (float)r.screenW / (float)r.screenH, 0.02f, 6.f);
    Mat4 vm = matTranslate(p.off) * matRotY(radf(90.f + p.yaw)) * matRotX(radf(p.pitch)) * matRotZ(radf(p.roll)) * matScale(Vec3(p.scale));
    Mat4 mvp = proj * vm;
    // направление на солнце в пространстве камеры
    Mat4 invRot = Mat4::identity();
    for (int c = 0; c < 3; c++) for (int rw = 0; rw < 3; rw++) invRot.m[c * 4 + rw] = vm.m[rw * 4 + c] / (p.scale * p.scale);
    Vec3 sunW = normalize(Vec3(0.42f, 0.80f, 0.36f));
    Vec3 sunView = normalize(transformDir(invRot, sunW));

    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    r.drawViewmodel(id, mvp, vm, sunView, 1.0f);
}

// ------------------------------- кнопки и отрисовка UI -------------------------------
GameBase::Rect GameBase::menuRect(int i) const {
    const float x = 104.f;
    switch (i) {
        case 0: return Rect{x, 318.f, 430.f, 82.f};
        case 1: return Rect{x, 414.f, 520.f, 82.f};
        case 2: return Rect{x, 510.f, 430.f, 66.f};
        default: return Rect{x, 590.f, 300.f, 58.f};
    }
}
GameBase::Rect GameBase::pauseRect(int i) const {
    float cx = r.designW * 0.5f;
    return Rect{cx - 250.f, 286.f + i * 92.f, 500.f, 74.f};
}
GameBase::Rect GameBase::resultRect(int i) const {
    float cx = r.designW * 0.5f;
    return Rect{cx - 250.f + i * 270.f, 548.f, 230.f, 72.f};
}
GameBase::Rect GameBase::settingsRect(int i) const {
    // 0 качество, 1 тени, 2 сенс-, 3 сенс+, 4 звук, 5 закрыть
    float cx = r.designW * 0.5f;
    float x = cx - 380.f;
    switch (i) {
        case 0: return Rect{x, 250.f, 500.f, 62.f};
        case 1: return Rect{x, 326.f, 500.f, 62.f};
        case 2: return Rect{x, 408.f, 72.f, 62.f};
        case 3: return Rect{x + 426.f, 408.f, 72.f, 62.f};
        case 4: return Rect{x, 492.f, 500.f, 62.f};
        default: return Rect{cx - 160.f, 600.f, 320.f, 66.f};
    }
}
GameBase::Rect GameBase::toolPill(int i) const {
    const float pw = 176.f, ph = 64.f, gap = 12.f;
    float total = 4 * pw + 3 * gap;
    float x0 = r.designW * 0.5f - total * 0.5f + 60.f;
    return Rect{x0 + i * (pw + gap), r.designH - ph - 20.f, pw, ph};
}
Vec2 GameBase::fireBtnPos() const { return Vec2(r.designW - 138.f, r.designH - 148.f); }
Vec2 GameBase::jumpBtnPos() const { return Vec2(r.designW - 318.f, r.designH - 108.f); }
Vec2 GameBase::pauseBtnPos() const { return Vec2(r.designW - 58.f, 56.f); }

void GameBase::collectButtons() {
    buttons.clear();
    auto add = [&](int id, const Rect& rc, bool circle = false) { buttons.push_back(Btn{id, rc.x, rc.y, rc.w, rc.h, circle}); };
    if (settingsOpen) {
        add(B_QUAL, settingsRect(0)); add(B_SHADOWS, settingsRect(1));
        add(B_SENS_DN, settingsRect(2)); add(B_SENS_UP, settingsRect(3));
        add(B_SOUND, settingsRect(4)); add(B_SET_CLOSE, settingsRect(5));
        return;
    }
    if (state == ST_MENU) {
        add(B_PLAY, menuRect(0)); add(B_MISSION, menuRect(1)); add(B_SETTINGS, menuRect(2)); add(B_EXIT, menuRect(3));
    } else if (state == ST_PLAY) {
        Vec2 fp = fireBtnPos(), jp = jumpBtnPos(), pp = pauseBtnPos();
        add(B_FIRE, Rect{fp.x - 92.f, fp.y - 92.f, 184.f, 184.f}, true);
        add(B_JUMP, Rect{jp.x - 66.f, jp.y - 66.f, 132.f, 132.f}, true);
        add(B_PAUSE, Rect{pp.x - 40.f, pp.y - 40.f, 80.f, 80.f}, true);
        for (int i = 0; i < 4; i++) add(B_TOOL0 + i, toolPill(i));
    } else if (state == ST_PAUSE) {
        for (int i = 0; i < 3; i++) add(i == 0 ? B_RESUME : (i == 1 ? B_RESTART : B_TOMENU), pauseRect(i));
    } else if (state == ST_RESULT) {
        add(B_AGAIN, resultRect(0)); add(B_TOMENU, resultRect(1));
    }
}

void GameBase::drawButton(const Rect& rc, const char* label, uint32_t base, uint32_t textCol, float fontSize, float radius) {
    r.uiRect(rc.x + 4.f, rc.y + 6.f, rc.w, rc.h, RGBA(0, 0, 0, 90), radius);
    r.uiRect(rc.x, rc.y, rc.w, rc.h, base, radius);
    r.uiText(rc.x + rc.w * 0.5f, rc.y + rc.h * 0.5f - fontSize * 0.66f, fontSize, textCol, label, 1);
}

void GameBase::drawMenu() {
    const int W = r.designW, H = r.designH;
    (void)H;
    // затемнение слева для читаемости (плавно растворяется вправо)
    r.uiRectGradH(0, 0, 980, 720, RGBA(8, 10, 16, 242), RGBA(8, 10, 16, 0));
    // заголовок
    r.uiRect(104, 84, 10, 112, COL_ACCENT, 4);
    r.uiText(132, 62, 118, COL_WHITE, "LiaDown");
    r.uiText(136, 200, 26, COL_ACCENT, "ВОКСЕЛЬНАЯ ПЕСОЧНИЦА РАЗРУШЕНИЙ");
    r.uiText(136, 238, 21, COL_DIM, "Разрушай всё: мир состоит из вокселей.");

    drawButton(menuRect(0), "ИГРАТЬ", COL_ACCENT, RGBA(20, 12, 6), 36, 16);
    drawButton(menuRect(1), "МИССИЯ: ЛИКВИДАЦИЯ", RGBA(28, 36, 52), COL_WHITE, 34, 16);
    r.uiRect(menuRect(1).x, menuRect(1).y, 6, menuRect(1).h, COL_ACCENT2, 3);
    drawButton(menuRect(2), "НАСТРОЙКИ", RGBA(28, 34, 46), COL_WHITE, 28, 14);
    drawButton(menuRect(3), "ВЫХОД", RGBA(24, 28, 38), COL_DIM, 24, 12);

    // подсказка по управлению
    float hx = 104.f, hy = 672.f;
    r.uiText(hx, hy, 19, COL_DIM, "Слева — джойстик движения  ·  Справа — свайп-обзор  ·  Тап справа — удар/выстрел");
    (void)W;
    // небольшая плашка справа сверху
    float bw = 392.f;
    r.uiRect(r.designW - bw - 26.f, 26.f, bw, 54.f, RGBA(10, 13, 20, 150), 14.f);
    r.uiText(r.designW - bw - 12.f, 39.f, 18, COL_DIM, "OpenGL ES 3.0  ·  модели: Sculta");
}

void GameBase::drawSettings() {
    const int W = r.designW, H = r.designH;
    r.uiRect(0, 0, (float)W, (float)H, RGBA(4, 6, 10, 190));
    float cx = W * 0.5f, px = cx - 440.f, py = 140.f, pw = 880.f, ph = 560.f;
    r.uiRect(px, py, pw, ph, COL_PANEL, 26.f);
    r.uiRect(px, py, pw, 8.f, COL_ACCENT, 4.f);
    r.uiText(px + 40.f, py + 34.f, 44.f, COL_WHITE, "НАСТРОЙКИ");

    static const char* qNames[3] = {"НИЗКОЕ", "СРЕДНЕЕ", "ВЫСОКОЕ"};
    static const char* sNames[2] = {"БЕЗ ТЕНЕЙ", "ТЕНИ ВКЛ"};

    Rect q = settingsRect(0);
    r.uiText(q.x + 20.f, q.y + 18.f, 27.f, COL_WHITE, "Графика");
    r.uiRect(q.x + 250.f, q.y + 2.f, 250.f, q.h - 4.f, RGBA(34, 42, 58), 14.f);
    r.uiText(q.x + 375.f, q.y + 16.f, 27.f, COL_ACCENT, qNames[settings.quality], 1);

    Rect sh = settingsRect(1);
    r.uiText(sh.x + 20.f, sh.y + 18.f, 27.f, COL_WHITE, "Тени от солнца");
    r.uiRect(sh.x + 250.f, sh.y + 2.f, 250.f, sh.h - 4.f, RGBA(34, 42, 58), 14.f);
    r.uiText(sh.x + 375.f, sh.y + 16.f, 27.f, settings.quality > 0 && r.shadowsAvailable ? COL_ACCENT : COL_DIM, sNames[r.shadowsAvailable && settings.quality > 0 ? 1 : 0], 1);

    Rect sd = settingsRect(2), su = settingsRect(3);
    r.uiText(sd.x + 20.f, sd.y + 18.f, 27.f, COL_WHITE, "Чувствительность обзора");
    drawButton(sd, "−", RGBA(34, 42, 58), COL_WHITE, 34, 14);
    drawButton(su, "+", RGBA(34, 42, 58), COL_WHITE, 34, 14);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", settings.sens);
    r.uiText(sd.x + 250.f + 189.f, sd.y + 16.f, 27.f, COL_ACCENT, buf, 1);

    Rect snd = settingsRect(4);
    r.uiText(snd.x + 20.f, snd.y + 18.f, 27.f, COL_WHITE, "Звук");
    r.uiRect(snd.x + 250.f, snd.y + 2.f, 250.f, snd.h - 4.f, RGBA(34, 42, 58), 14.f);
    r.uiText(snd.x + 375.f, snd.y + 16.f, 27.f, settings.sound ? COL_ACCENT : COL_DIM, settings.sound ? "ВКЛ" : "ВЫКЛ", 1);

    drawButton(settingsRect(5), "ГОТОВО", COL_ACCENT, RGBA(20, 12, 6), 30, 16);
    (void)py; (void)ph;
}

void GameBase::drawHud() {
    const float W = (float)r.designW, H = (float)r.designH;
    const bool playing = (state == ST_PLAY);

    // ---- прицел ----
    if (state != ST_RESULT) {
        float cx = W * 0.5f, cy = H * 0.5f;
        // подсветка при наведении на воксель
        Vec3 eye = eyePos(), fwd = dirFromAngles(player.yaw, player.pitch);
        RayHit ah = world.raycast(eye / VOXEL, fwd, 40.f / VOXEL, true);
        uint32_t cc = ah.hit ? COL_ACCENT : RGBA(255, 255, 255, 210);
        float gap = 7.f, len = 9.f, th = 2.6f;
        r.uiRect(cx - gap - len, cy - th * 0.5f, len, th, cc, 1.3f);
        r.uiRect(cx + gap, cy - th * 0.5f, len, th, cc, 1.3f);
        r.uiRect(cx - th * 0.5f, cy - gap - len, th, len, cc, 1.3f);
        r.uiRect(cx - th * 0.5f, cy + gap, th, len, cc, 1.3f);
        r.uiRect(cx - 2.f, cy - 2.f, 4.f, 4.f, cc, 2.f);
        if (ah.hit && playing) {
            // индикатор дальности
            const MatDef& md = matDef(world.get(ah.x, ah.y, ah.z));
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%s · %.1f м", md.name, ah.t * VOXEL);
            r.uiText(cx, cy + 34.f, 17, withAlpha(COL_WHITE, 190), buf, 1);
        }
    }

    // ---- счёт ----
    r.uiRect(22.f, 20.f, 300.f, 96.f, COL_PANEL, 18.f);
    r.uiRect(22.f, 20.f, 8.f, 96.f, COL_ACCENT, 4.f);
    r.uiText(46.f, 30.f, 18, COL_DIM, "ОЧКИ");
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%d", score);
    r.uiText(46.f, 52.f, 46, COL_WHITE, buf);
    std::snprintf(buf, sizeof(buf), "Разрушено вокселей: %d", destroyedCount);
    r.uiRect(22.f, 124.f, 300.f, 34.f, RGBA(10, 13, 20, 150), 12.f);
    r.uiText(38.f, 131.f, 18, COL_DIM, buf);

    // ---- миссия ----
    if (mode == 1) {
        float pw = 420.f, px = W * 0.5f - pw * 0.5f, py = 18.f;
        r.uiRect(px, py, pw, 118.f, COL_PANEL, 18.f);
        float tleft = std::max(0.f, missionLimit - missionTime);
        int mm = (int)(tleft / 60.f), ss = (int)tleft % 60;
        std::snprintf(buf, sizeof(buf), "%02d:%02d", mm, ss);
        r.uiText(px + 22.f, py + 12.f, 18, COL_DIM, "ДО КОНЦА ОПЕРАЦИИ");
        r.uiText(px + 22.f, py + 34.f, 42, tleft < 30.f ? COL_RED : COL_WHITE, buf);
        int done = 0;
        for (int i = 0; i < 3; i++) if (targets[i].destroyed) done++;
        r.uiText(px + pw - 22.f, py + 14.f, 20, COL_DIM, "ЦЕЛИ", 2);
        std::snprintf(buf, sizeof(buf), "%d / 3", done);
        r.uiText(px + pw - 22.f, py + 40.f, 42, done >= 3 ? COL_GREEN : COL_ACCENT, buf, 2);
        // полоски целей
        for (int i = 0; i < 3; i++) {
            const Target& t = targets[i];
            float bx = px + 22.f + i * 128.f, by = py + 92.f, bw = 116.f;
            float frac = t.total > 0 ? (float)t.remaining / (float)t.total : 0.f;
            r.uiRect(bx, by, bw, 16.f, RGBA(40, 46, 60), 8.f);
            if (!t.destroyed) r.uiRect(bx, by, std::max(4.f, bw * frac), 16.f, COL_RED, 8.f);
            else r.uiText(bx + bw * 0.5f, by - 2.f, 16, COL_GREEN, "УНИЧТОЖЕНО", 1);
        }
    }

    // ---- fps и пауза ----
    Vec2 pp = pauseBtnPos();
    r.uiRect(pp.x - 40.f, pp.y - 40.f, 80.f, 80.f, COL_PANEL, 40.f);
    r.uiRect(pp.x - 11.f, pp.y - 16.f, 8.f, 32.f, COL_WHITE, 2.f);
    r.uiRect(pp.x + 3.f, pp.y - 16.f, 8.f, 32.f, COL_WHITE, 2.f);
    std::snprintf(buf, sizeof(buf), "%.0f FPS", fps);
    r.uiText(pp.x - 54.f, pp.y - 12.f, 19, withAlpha(COL_WHITE, 170), buf, 2);

    if (playing) {
        // ---- джойстик ----
        if (joyActive) {
            float bx = joyOrigin.x, by = joyOrigin.y;
            r.uiRect(bx - JOY_R, by - JOY_R, JOY_R * 2.f, JOY_R * 2.f, RGBA(255, 255, 255, 26), JOY_R);
            r.uiRect(bx - JOY_R + 6.f, by - JOY_R + 6.f, JOY_R * 2.f - 12.f, JOY_R * 2.f - 12.f, RGBA(12, 15, 22, 70), JOY_R - 6.f);
            float kx = bx + joy.x * JOY_R * 0.72f, ky = by + joy.y * JOY_R * 0.72f;
            r.uiRect(kx - 42.f, ky - 42.f, 84.f, 84.f, RGBA(255, 255, 255, 60), 42.f);
            r.uiRect(kx - 30.f, ky - 30.f, 60.f, 60.f, withAlpha(COL_ACCENT, 235), 30.f);
        }

        // ---- кнопка «ОГОНЬ» ----
        Vec2 fp = fireBtnPos();
        bool fireDown = fireTouch >= 0;
        r.uiRect(fp.x - 88.f, fp.y - 88.f, 176.f, 176.f, fireDown ? withAlpha(COL_ACCENT, 150) : RGBA(255, 255, 255, 26), 88.f);
        r.uiRect(fp.x - 74.f, fp.y - 74.f, 148.f, 148.f, fireDown ? COL_ACCENT : RGBA(16, 20, 30, 170), 74.f);
        r.uiText(fp.x, fp.y - 14.f, 25, fireDown ? RGBA(24, 14, 6) : COL_WHITE, "ОГОНЬ", 1);

        // ---- кнопка «ПРЫЖОК» ----
        Vec2 jp = jumpBtnPos();
        bool jumpDown = jumpTouch >= 0;
        r.uiRect(jp.x - 62.f, jp.y - 62.f, 124.f, 124.f, jumpDown ? withAlpha(COL_ACCENT2, 150) : RGBA(255, 255, 255, 26), 62.f);
        r.uiRect(jp.x - 52.f, jp.y - 52.f, 104.f, 104.f, jumpDown ? COL_ACCENT2 : RGBA(16, 20, 30, 170), 52.f);
        r.uiText(jp.x, jp.y - 11.f, 22, jumpDown ? RGBA(8, 20, 28) : COL_WHITE, "ВВЕРХ", 1);

        // ---- панель инструментов ----
        for (int i = 0; i < 4; i++) {
            Rect rc = toolPill(i);
            bool sel = (i == curTool);
            r.uiRect(rc.x, rc.y + 4.f, rc.w, rc.h, RGBA(0, 0, 0, 80), 16.f);
            r.uiRect(rc.x, rc.y, rc.w, rc.h, sel ? COL_ACCENT : RGBA(16, 20, 30, 190), 16.f);
            r.uiText(rc.x + rc.w * 0.5f, rc.y + rc.h * 0.5f - 15.f, 25, sel ? RGBA(22, 12, 4) : COL_WHITE, kToolNames[i], 1);
            // полоска перезарядки
            if (sel && cooldown > 0 && curTool != 3) {
                float cd = curTool == 0 ? 0.58f : (curTool == 1 ? 0.85f : 1.45f);
                float k = clampf(cooldown / cd, 0.f, 1.f);
                r.uiRect(rc.x + 12.f, rc.y + rc.h - 9.f, (rc.w - 24.f) * (1.f - k), 4.f, RGBA(22, 12, 4, 200), 2.f);
            }
        }

        // ---- всплывающие очки ----
        if (popupT > 0) {
            float a = clampf(popupT / 0.35f, 0.f, 1.f);
            float y = H * 0.5f - 72.f - (1.f - clampf(popupT / 1.f, 0.f, 1.f)) * 26.f;
            if (popupText.empty()) {
                std::snprintf(buf, sizeof(buf), "+%d", popupVal);
                r.uiText(W * 0.5f, y, 34, withAlpha(COL_ACCENT, (int)(255 * a)), buf, 1);
            } else {
                r.uiText(W * 0.5f, y, 32, withAlpha(COL_ACCENT, (int)(255 * a)), popupText.c_str(), 1);
            }
        }

        // ---- подсказка в начале игры ----
        if (hintT > 0) {
            float a = clampf(hintT / 2.f, 0.f, 1.f);
            const char* hint = "Слева — движение · Справа — обзор · Тап справа или «ОГОНЬ» — применить инструмент";
            float tw = r.textWidth(hint, 22.f);
            r.uiRect(W * 0.5f - tw * 0.5f - 24.f, H - 250.f, tw + 48.f, 44.f, withAlpha(RGBA(10, 13, 20, 170), (int)(170 * a)), 14.f);
            r.uiText(W * 0.5f, H - 240.f, 22, withAlpha(COL_WHITE, (int)(235 * a)), hint, 1);
        }
    }
}

void GameBase::drawPause() {
    const int W = r.designW, H = r.designH;
    r.uiRect(0, 0, (float)W, (float)H, RGBA(4, 6, 10, 170));
    float cx = W * 0.5f, px = cx - 310.f, py = 160.f, pw = 620.f, ph = 520.f;
    r.uiRect(px, py, pw, ph, COL_PANEL, 26.f);
    r.uiRect(px, py, pw, 8.f, COL_ACCENT, 4.f);
    r.uiText(cx, py + 36.f, 54, COL_WHITE, "ПАУЗА", 1);
    drawButton(pauseRect(0), "ПРОДОЛЖИТЬ", COL_ACCENT, RGBA(20, 12, 6), 32, 16);
    drawButton(pauseRect(1), "ЗАНОВО", RGBA(30, 38, 54), COL_WHITE, 30, 16);
    drawButton(pauseRect(2), "В МЕНЮ", RGBA(24, 30, 42), COL_DIM, 28, 16);
}

void GameBase::drawResult() {
    const int W = r.designW, H = r.designH;
    r.uiRect(0, 0, (float)W, (float)H, RGBA(4, 6, 10, 180));
    float cx = W * 0.5f, px = cx - 390.f, py = 170.f, pw = 780.f, ph = 480.f;
    r.uiRect(px, py, pw, ph, COL_PANEL, 28.f);
    r.uiRect(px, py, pw, 8.f, resultWin ? COL_GREEN : COL_RED, 4.f);
    r.uiText(cx, py + 34.f, 56, resultWin ? COL_GREEN : COL_RED, resultWin ? "ЦЕЛЬ УНИЧТОЖЕНА!" : "ВРЕМЯ ВЫШЛО", 1);
    r.uiText(cx, py + 112.f, 24, COL_DIM, mode == 1 ? "Операция «Ликвидация»" : "Свободная игра", 1);
    char buf[64];
    int mm = (int)(resultTime / 60.f), ss = (int)resultTime % 60;
    std::snprintf(buf, sizeof(buf), "%02d:%02d", mm, ss);
    float colW = 210.f;
    float bx = cx - colW * 1.5f + 20.f;
    r.uiText(bx + colW * 0.5f, py + 168.f, 20, COL_DIM, "ВРЕМЯ", 1);
    r.uiText(bx + colW * 0.5f, py + 194.f, 42, COL_WHITE, buf, 1);
    std::snprintf(buf, sizeof(buf), "%d", destroyedCount);
    r.uiText(bx + colW * 1.5f, py + 168.f, 20, COL_DIM, "ВОКСЕЛЕЙ РАЗБИТО", 1);
    r.uiText(bx + colW * 1.5f, py + 194.f, 42, COL_WHITE, buf, 1);
    std::snprintf(buf, sizeof(buf), "%d", finalScore);
    r.uiText(bx + colW * 2.5f, py + 168.f, 20, COL_DIM, "ИТОГОВЫЙ СЧЁТ", 1);
    r.uiText(bx + colW * 2.5f, py + 194.f, 42, COL_ACCENT, buf, 1);
    drawButton(resultRect(0), "ЕЩЁ РАЗ", COL_ACCENT, RGBA(20, 12, 6), 30, 16);
    drawButton(resultRect(1), "В МЕНЮ", RGBA(30, 38, 54), COL_WHITE, 28, 16);
    (void)H;
}
