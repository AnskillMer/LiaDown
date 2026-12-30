// Внутреннее состояние игры: базовый класс GameBase (тело Game::Impl) и общие данные.
#pragma once
#include "common.h"
#include "render.h"
#include "world.h"
#include "settings.h"

static const float EYE_H = 1.62f; // высота глаз над ногами
static const float PH = 1.76f;    // рост игрока
static const float PW = 0.26f;    // полуширина игрока
static const float JOY_R = 120.f; // радиус джойстика в design-пикселях

// Поза модели инструмента в пространстве камеры (метры): смещение, повороты в градусах, масштаб.
struct Pose {
    Vec3 off;
    float yaw = 0, pitch = 0, roll = 0, scale = 1.f;
};

static const char* const kToolNames[4] = {"КУВАЛДА", "ДРОБОВИК", "РАКЕТА", "СКУЛЬПТОР"};

// Подобраны под модели Sculta (см. scripts/models/*.sculta); модель смотрит вдоль +Y (вперёд после поворота на 90°).
static const Pose kPoses[4] = {
    /* кувалда  */ {Vec3(0.34f, -0.24f, -0.56f), 14.f, 0.f, 0.f, 0.62f},
    /* дробовик */ {Vec3(0.34f, -0.24f, -0.60f), 14.f, 0.f, 0.f, 0.60f},
    /* ракета   */ {Vec3(0.36f, -0.26f, -0.62f), 12.f, 0.f, 0.f, 0.60f},
    /* скульптор*/ {Vec3(0.33f, -0.25f, -0.50f), 14.f, 0.f, 0.f, 0.72f},
};

struct GameBase {
    // ---------------- типы ----------------
    enum State { ST_MENU = 0, ST_PLAY, ST_PAUSE, ST_RESULT };
    enum {
        B_NONE = 0,
        B_PLAY, B_MISSION, B_SETTINGS, B_EXIT,
        B_RESUME, B_RESTART, B_TOMENU, B_AGAIN,
        B_PAUSE, B_FIRE, B_JUMP,
        B_TOOL0, B_TOOL1, B_TOOL2, B_TOOL3,
        // экран настроек: вкладки разделов, прокрутка, сброс раздела, закрытие
        B_TAB0, B_TAB1, B_TAB2, B_TAB3, B_TAB4, B_TAB5,
        B_SET_UP, B_SET_DOWN, B_SET_RESET, B_SET_CLOSE,
        B_SB_RESET, // «сброс мира» в паузе песочницы
        B_PARAM_BASE = 1000 // id параметра i: B_PARAM_BASE + i*2 (+0 — минус/предыдущее, +1 — плюс/следующее)
    };
    static const int SET_VISIBLE = 7; // видимых строк параметров на экране настроек
    static constexpr float SET_ROW_H = 58.f;
    struct Target {
        std::string name;
        int x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
        int total = 0, remaining = 0;
        bool destroyed = false;
    };
    struct Rocket { Vec3 pos, vel; float life = 0.f, trailTimer = 0.f; };
    struct PendingExpl { Vec3 pos; float delay = 0.f, radius = 8.f; };
    struct Touch { int id = -1; Vec2 pos, start; float time = 0.f; int role = 0; bool moved = false; };
    struct Btn { int id = 0; float x = 0, y = 0, w = 0, h = 0; bool circle = false; };
    struct Rect { float x = 0, y = 0, w = 0, h = 0; };
    struct Player {
        Vec3 pos, vel;
        float yaw = 0.f, pitch = 0.f;
        bool onGround = false;
        float bob = 0.f, stepDist = 0.f, camStep = 0.f;
    };
    struct ViewPose { Vec3 eye, fwd, right; float fov = 1.1f; };

    // ---------------- данные ----------------
    Platform& plat;
    Renderer r;
    World world;
    Rng rng;

    State state = ST_MENU;
    int mode = 0; // 0 — меню, 1 — миссия, 2 — песочница
    cfg::Settings settings;
    bool settingsOpen = false;

    // состояние экрана настроек
    int setTab = 0;        // активный раздел (cfg::Section)
    float setScroll = 0.f; // прокрутка списка в строках (целевая)
    float setScrollVis = 0.f; // плавно догоняющая прокрутка
    int setDragTouch = -1;
    float setDragY = 0.f, setDragScroll0 = 0.f;
    int ambState = -1;

    int toolModel[4] = {-1, -1, -1, -1};

    std::vector<Particle> particles;
    std::vector<DestroyedVoxel> debrisBuf;
    std::vector<Rocket> rockets;
    std::vector<PendingExpl> pendingExpl;
    int maxParticles = 1100;

    Target targets[3];
    Player player;
    float playerSpeed = 0.f;

    int score = 0, destroyedCount = 0, placedCount = 0;
    float missionTime = 0.f, missionLimit = 240.f, playTime = 0.f;
    int finalScore = 0;
    float resultTime = 0.f;
    bool resultWin = false;
    bool noTargetsLeft = false;

    int curTool = 0;
    float cooldown = 0.f, swingT = 0.f, swingDur = 0.42f, recoilT = 0.f, recoilDur = 0.3f;
    bool swingHit = true;
    bool drillOn = false;
    bool tapFire = false;
    float sculptorTap = 0.f;
    int fireTouch = -1, jumpTouch = -1;
    int fireSlot = 0;
    int touchId[4] = {-1, -1, -1, -1};

    float popupT = 0.f, shake = 0.f, hurtFlash = 0.f, hintT = 0.f;
    int popupVal = 0;
    std::string popupText;

    std::vector<Touch> touches;
    int joyId = -1, lookId = -1;
    Vec2 joy, joyOrigin;
    bool joyActive = false;
    Vec2 lookVel;

    std::vector<Btn> buttons;

    float uiScale = 1.f;
    float fps = 0.f, fpsAccum = 0.f;
    int fpsFrames = 0;
    float menuTime = 0.f;

    explicit GameBase(Platform& p) : plat(p) {}

    // ---------------- методы (определены в game.cpp) ----------------
    void init();
    void resetWorld();
    void startGame(int m);
    void loadSettings();
    void saveSettings();
    void applySettings();
    void play(int sfx, float vol = 1.f, float pitch = 1.f, float pan = 0.f);
    void vibrate(int ms);
    void applyPreset(int preset);
    void adjustParam(int idx, int dir);
    void formatParam(const cfg::ParamDef& d, float v, char* out, size_t n) const;
    int setSectionCount() const;
    float setMaxScroll() const;
    int pauseCount() const;
    float toolCooldown(int t) const;

    void updateTargets();
    void addScoreFor(const CarveStat& st);
    CarveStat carve(Vec3 centerVox, float radiusVox, float jitter, int maxDebris, float power, bool chain);
    // Обрушение: воксели над полостью, потерявшие опору, падают обломками.
    void collapseCheck(Vec3 centerVox, float radiusVox);
    void spawnDebris(const std::vector<DestroyedVoxel>& vox, Vec3 centerVox, float power);
    void spawnSmoke(Vec3 pos, int count, float spread, float up, float sizeMin, float sizeMax, float life, float shade);
    void spawnSparks(Vec3 pos, int count, float power);
    void explode(Vec3 posM, float radiusVox, float shakeMul);
    void updateExplosions(float dt);
    void updateParticles(float dt);

    Vec3 eyePos() const;
    bool collideAt(const Vec3& p) const;
    void updatePlayer(float dt, Vec2 move);

    void triggerUse();
    void updateTools(float dt);
    void hammerImpact();
    void fireShotgun();
    void fireRocket();
    void sculptorTick();
    void updateRockets(float dt);

    void handleEvents(std::vector<TouchEvent>& events);
    void clearTouches();
    int hitButton(const Vec2& p) const;
    void activateButton(int id);
    void onDown(int id, Vec2 p);
    void onMove(int id, Vec2 p);
    void onUp(int id, bool cancel);

    void update(float dt);
    void tick(float dt, std::vector<TouchEvent>& events, int w, int h);
    void render();
    ViewPose computeView() const;
    void drawViewmodel(const FrameParams& fp);

    Rect menuRect(int i) const;
    Rect pauseRect(int i) const;
    Rect resultRect(int i) const;
    // геометрия экрана настроек
    Rect setPanel() const;
    Rect setTabRect(int i) const;
    Rect setRowRect(int slot) const;
    Rect setMinusRect(int slot) const;
    Rect setValueRect(int slot) const;
    Rect setPlusRect(int slot) const;
    Rect setListRect() const;
    Rect setScrollUpRect() const;
    Rect setScrollDownRect() const;
    Rect setResetRect() const;
    Rect setCloseRect() const;
    Rect toolPill(int i) const;
    Vec2 fireBtnPos() const;
    Vec2 jumpBtnPos() const;
    Vec2 pauseBtnPos() const;
    void collectButtons();
    void drawButton(const Rect& rc, const char* label, uint32_t base, uint32_t textCol, float fontSize, float radius);
    void drawMenu();
    void drawSettings();
    void drawHud();
    void drawPause();
    void drawResult();
};
