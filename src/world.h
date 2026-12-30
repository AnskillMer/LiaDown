// Воксельный мир: материалы, чанки, меширование с AO, рейкасты, разрушение, штамповка воксельных моделей.
#pragma once
#include "common.h"

static const int VOX_W = 160;
static const int VOX_H = 64;
static const int VOX_D = 160;
static const int CH = 16;
static const int CHX = VOX_W / CH;
static const int CHY = VOX_H / CH;
static const int CHZ = VOX_D / CH;
static const int NCHUNKS = CHX * CHY * CHZ;
static const float VOXEL = 0.125f; // размер вокселя в метрах

enum MatId {
    M_AIR = 0,
    M_ASPHALT, M_CONCRETE, M_BRICK, M_WOOD, M_METAL, M_GLASS, M_DIRT, M_RUBBER,
    M_RED, M_BLUE, M_YELLOW, M_ORANGE, M_TARGET, M_EXPLOSIVE, M_LAMP, M_LEAVES,
    M_WHITE, M_DARKWOOD, M_STONE, M_NEON, M_SAND, M_STEEL_DARK, M_GOLD,
    M_COUNT
};

enum MatKind { MK_OPAQUE = 0, MK_GLASS = 1, MK_EMISSIVE = 2, MK_EXPLOSIVE = 3 };

struct MatDef {
    const char* name;
    uint8_t r, g, b;
    uint8_t kind;
    float hardness; // множитель очков
    float emit;     // сила свечения
};
const MatDef& matDef(uint8_t m);
inline bool isGlassMat(uint8_t m) { return m != 0 && matDef(m).kind == MK_GLASS; }
inline bool isEmissiveMat(uint8_t m) { return m != 0 && matDef(m).kind == MK_EMISSIVE; }

// Вершина воксельного меша: 16 байт. Позиция — целые координаты внутри чанка (0..16).
struct VoxVert {
    int16_t x, y, z;        // 0..16 (воксели внутри чанка)
    int8_t nx, ny, nz;      // нормаль
    uint8_t ao;             // яркость AO (0..255)
    uint8_t r, g, b;        // sRGB цвет материала
    uint8_t emis;           // коэффициент свечения (0..255)
    uint8_t pad0, pad1;
};
static_assert(sizeof(VoxVert) == 16, "VoxVert must be 16 bytes");

struct Chunk {
    std::vector<VoxVert> opaque, glass;
    bool dirty = true;       // нужно перестроить CPU-меш
    uint32_t version = 0;    // растёт после каждой перестройки CPU-меша (рендер сравнивает с GPU-версией)
};

struct RayHit {
    bool hit = false;
    int x = 0, y = 0, z = 0;      // воксель
    int nx = 0, ny = 0, nz = 0;   // нормаль грани
    float t = 0;                  // расстояние в вокселях
};

struct DestroyedVoxel {
    uint8_t mat;
    int16_t x, y, z;
};

struct CarveStat {
    int total = 0;
    int byKind[4] = {0, 0, 0, 0};
    int target = 0, explosive = 0, glass = 0, wood = 0, metal = 0;
    int firstX = 0, firstY = 0, firstZ = 0;
    float scoreSum = 0.f; // сумма твёрдости разрушенных вокселей
};

struct Prop {
    std::string name;
    int sx = 0, sy = 0, sz = 0;
    std::vector<uint8_t> v;
    bool valid() const { return sx > 0 && sy > 0 && sz > 0 && v.size() == (size_t)sx * sy * sz; }
    uint8_t at(int x, int y, int z) const {
        if (x < 0 || y < 0 || z < 0 || x >= sx || y >= sy || z >= sz) return 0;
        return v[(y * sz + z) * sx + x];
    }
};

class World {
public:
    std::vector<uint8_t> vox;
    Chunk chunks[NCHUNKS];
    std::vector<Prop> props;

    World() : vox((size_t)VOX_W * VOX_H * VOX_D, 0) {}

    static inline int idx(int x, int y, int z) { return (y * VOX_D + z) * VOX_W + x; }
    inline uint8_t get(int x, int y, int z) const {
        if (x < 0 || y < 0 || z < 0 || x >= VOX_W || y >= VOX_H || z >= VOX_D) return 0;
        return vox[idx(x, y, z)];
    }
    inline bool solid(int x, int y, int z) const { return get(x, y, z) != 0; }
    inline bool opaque(int x, int y, int z) const {
        uint8_t m = get(x, y, z);
        return m != 0 && !isGlassMat(m);
    }
    void set(int x, int y, int z, uint8_t m);
    void markDirty(int x, int y, int z);

    void clear();
    void generate(uint32_t seed); // процедурная карта «Промзона»

    void buildChunkMesh(int cx, int cy, int cz);
    // Перестраивает CPU-меши всех грязных чанков; возвращает число перестроенных.
    int rebuildDirty();

    RayHit raycast(Vec3 o, Vec3 d, float maxDist, bool includeGlass = true) const;
    bool lineOfSight(Vec3 a, Vec3 b) const;

    // Разрушает воксели в сфере. debris получает до maxDebris случайных разрушенных вокселей (для частиц).
    CarveStat carveSphere(Vec3 c, float r, float jitter, int maxDebris, std::vector<DestroyedVoxel>& debris, Rng& rng);
    // Ставит воксель, только если там воздух (для «Скульптора» в режиме восстановления не используется).
    bool placeVoxel(int x, int y, int z, uint8_t m);

    bool loadProps(const std::vector<uint8_t>& data);
    const Prop* findProp(const char* name) const;
    // Штампует модель: центр подошвы в (cx, groundY, cz), поворот rot (0..3) на 90° по Y.
    bool stampProp(const char* name, int cx, int groundY, int cz, int rot = 0, bool skipAir = false);

    // Прямоугольные примитивы для генерации карты.
    void box(int x0, int y0, int z0, int x1, int y1, int z1, uint8_t m); // [x0,x1) и т.д.
    void boxHollow(int x0, int y0, int z0, int x1, int y1, int z1, uint8_t m);

    int totalDestroyed = 0;
    int totalPlaced = 0;
    std::vector<Vec3> lastExplosiveHits; // центры разрушенных EXPLOSIVE-вокселей (воксельные координаты), заполняет carveSphere
    int countMat(int x0, int y0, int z0, int x1, int y1, int z1, uint8_t m) const;
};

// Формат GPU-ресурсов чанков не хранится здесь: рендер сам забирает Chunk::dirty-флаги.
