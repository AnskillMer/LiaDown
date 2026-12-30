// Рендерер: воксельные чанки, теневой проход, небо, частицы, модели Sculta, UI.
#pragma once
#include <GLES3/gl3.h>
#include "common.h"
#include "world.h"

struct Particle {
    Vec3 pos, vel;
    float size = 0.06f;
    float r = 1, g = 1, b = 1, a = 1;
    float qx = 0, qy = 0, qz = 0, qw = 1;
    Vec3 angVel;
    float emis = 0;
    float life = 1.f, maxLife = 1.f;
    float drag = 0.f, gravity = 16.f;
    float grow = 0.f;       // скорость роста размера (дым)
    uint8_t kind = 0;       // 0 — обломок, 1 — дым, 2 — искра
    uint8_t mat = 0;
};

struct FrameParams {
    Vec3 camPos;
    Vec3 camFwd, camRight, camUp;
    float fovY = 1.15f;
    float aspect = 2.2f;
    float time = 0;
    bool shadows = true;
    float fogDensity = 0.018f;
    float sunScale = 1.f;       // яркость солнца
    float ambient = 1.f;        // заполняющий свет неба
    float farDist = 120.f;      // дальность прорисовки, м
    float aoStrength = 1.f;     // затенение в углах
    float emisBoost = 1.f;      // яркость светящихся материалов
    float specular = 1.f;       // сила бликов
    float shadowSoft = 1.2f;    // мягкость теней (множитель ядра PCF)
    float skyTime = 0.f;        // время анимации неба (не замирает в паузе)
    // постобработка
    float gamma = 2.2f;
    float exposure = 1.05f;
    float brightness = 1.0f;
    float contrast = 1.05f;
    float saturation = 1.08f;
    // небо, стекло, частицы
    float clouds = 0.8f;        // покрытие облаков 0..1
    float cloudOct = 4.f;       // число октав шума облаков
    float glassAlpha = 0.42f;   // прозрачность стекла
    bool particleShadow = true; // тени от обломков и дыма
    Vec3 shake{0, 0, 0};
};

struct UiVert {
    float x, y, u, vv;
    uint8_t r, g, b, a;
    float mode, p0, hw, hh;
};

class Renderer {
public:
    int screenW = 1, screenH = 1;
    int designW = 1280, designH = 720;
    float uiScale = 1.f;
    bool shadowsAvailable = true;
    int shadowSize = 0; // текущий размер карты теней (0 — выключена)
    int desiredShadowSize = 1536;

    // статистика
    int lastDrawQuads = 0, lastDrawCalls = 0;

    bool init();
    void shutdown();
    void resize(int w, int h, int ds);

    // ---- мир ----
    void setShadowMapSize(int size); // 0 | 1024 | 1536 | 2048
    void uploadDirtyChunks(World& world);
    void renderScene(World& world, const FrameParams& fp, const std::vector<Particle>& parts);

    // ---- модели Sculta ----
    bool loadModels(const std::vector<uint8_t>& data);
    int modelId(const char* name) const;
    int modelCount() const { return (int)models.size(); }
    int modelIcount(int id) const { return id >= 0 && id < (int)models.size() ? models[id].icount : 0; }
    void drawViewmodel(int modelId, const Mat4& mvp, const Mat4& modelView, const Vec3& sunView, float dim);
    void drawWorldModel(int modelId, const Mat4& mvp, const Mat4& model, const Vec3& camPos, float fogDensity, float dim);

    // ---- UI (координаты — design-пиксели, Y вниз) ----
    void beginUI(int dw, int dh);
    void uiRect(float x, float y, float w, float h, uint32_t rgba, float radius = 0.f);
    void uiRectGrad(float x, float y, float w, float h, uint32_t top, uint32_t bottom);
    void uiRectGradH(float x, float y, float w, float h, uint32_t left, uint32_t right);
    void uiText(float x, float y, float size, uint32_t rgba, const char* text, int align = 0); // align: 0 left, 1 center, 2 right; y — верх строки
    float textWidth(const char* text, float size) const;
    float textHeight(float size) const { return size * 1.18f; }
    void uiFlush();

    // шрифт
    struct Glyph { uint32_t cp; int16_t x, y, w, h; float adv, ox, oy; };
    std::vector<Glyph> glyphs;
    float fontLineH = 50, fontAscent = 40;
    int fontAtlasW = 0, fontAtlasH = 0, fontPx = 44;
    bool loadFont(const std::vector<uint8_t>& data);
    const Glyph* findGlyph(uint32_t cp) const;

private:
    struct ChunkGpu { GLuint vao = 0, vbo = 0; int quads = 0; GLuint vaoG = 0, vboG = 0; int quadsG = 0; uint32_t version = 0xffffffffu; };
    std::vector<ChunkGpu> chunkGpu;
    struct Model { std::string name; GLuint vao = 0, vbo = 0, ibo = 0; int icount = 0; };
    std::vector<Model> models;
    bool glReady = false;
    // ... GL-объекты определены в render.cpp через pimpl-поля
    struct Impl;
    Impl* impl = nullptr;

public:
    Renderer();
    ~Renderer();
};
