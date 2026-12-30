#include "world.h"

// ------------------------------- материалы -------------------------------
static const MatDef kMats[M_COUNT] = {
    /* air        */ {"air", 0, 0, 0, MK_OPAQUE, 0.f, 0.f},
    /* asphalt    */ {"asphalt", 54, 56, 61, MK_OPAQUE, 2.2f, 0.f},
    /* concrete   */ {"concrete", 152, 150, 143, MK_OPAQUE, 1.6f, 0.f},
    /* brick      */ {"brick", 143, 69, 48, MK_OPAQUE, 1.0f, 0.f},
    /* wood       */ {"wood", 160, 108, 58, MK_OPAQUE, 0.7f, 0.f},
    /* metal      */ {"metal", 132, 138, 146, MK_OPAQUE, 2.6f, 0.f},
    /* glass      */ {"glass", 158, 208, 228, MK_GLASS, 0.25f, 0.f},
    /* dirt       */ {"dirt", 96, 72, 50, MK_OPAQUE, 0.6f, 0.f},
    /* rubber     */ {"rubber", 30, 31, 34, MK_OPAQUE, 0.5f, 0.f},
    /* red        */ {"red", 184, 42, 34, MK_OPAQUE, 0.8f, 0.f},
    /* blue       */ {"blue", 40, 88, 158, MK_OPAQUE, 0.8f, 0.f},
    /* yellow     */ {"yellow", 222, 172, 44, MK_OPAQUE, 0.8f, 0.f},
    /* orange     */ {"orange", 222, 100, 30, MK_OPAQUE, 0.8f, 0.f},
    /* target     */ {"target", 255, 78, 44, MK_EMISSIVE, 2.0f, 1.0f},
    /* explosive  */ {"explosive", 236, 62, 32, MK_EXPLOSIVE, 0.6f, 0.45f},
    /* lamp       */ {"lamp", 255, 230, 164, MK_EMISSIVE, 0.5f, 1.0f},
    /* leaves     */ {"leaves", 66, 118, 50, MK_OPAQUE, 0.3f, 0.f},
    /* white      */ {"white", 210, 208, 200, MK_OPAQUE, 1.2f, 0.f},
    /* darkwood   */ {"darkwood", 92, 62, 38, MK_OPAQUE, 0.8f, 0.f},
    /* stone      */ {"stone", 118, 118, 114, MK_OPAQUE, 2.0f, 0.f},
    /* neon       */ {"neon", 70, 226, 255, MK_EMISSIVE, 1.4f, 1.0f},
    /* sand       */ {"sand", 198, 178, 130, MK_OPAQUE, 0.4f, 0.f},
    /* steel_dark */ {"steel_dark", 74, 78, 86, MK_OPAQUE, 2.8f, 0.f},
    /* gold       */ {"gold", 226, 180, 76, MK_OPAQUE, 1.2f, 0.f},
};

const MatDef& matDef(uint8_t m) {
    if (m >= M_COUNT) return kMats[M_AIR];
    return kMats[m];
}

// ------------------------------- базовые операции -------------------------------
static inline int chunkIndex(int cx, int cy, int cz) { return (cy * CHZ + cz) * CHX + cx; }

void World::markDirty(int x, int y, int z) {
    if (x < 0 || y < 0 || z < 0 || x >= VOX_W || y >= VOX_H || z >= VOX_D) return;
    int cx = x / CH, cy = y / CH, cz = z / CH;
    int lx = x - cx * CH, ly = y - cy * CH, lz = z - cz * CH;
    for (int dx = -1; dx <= 1; dx++) {
        if ((dx < 0 && lx > 0) || (dx > 0 && lx < CH - 1)) continue;
        for (int dy = -1; dy <= 1; dy++) {
            if ((dy < 0 && ly > 0) || (dy > 0 && ly < CH - 1)) continue;
            for (int dz = -1; dz <= 1; dz++) {
                if ((dz < 0 && lz > 0) || (dz > 0 && lz < CH - 1)) continue;
                int nx = cx + dx, ny = cy + dy, nz = cz + dz;
                if (nx < 0 || ny < 0 || nz < 0 || nx >= CHX || ny >= CHY || nz >= CHZ) continue;
                chunks[chunkIndex(nx, ny, nz)].dirty = true;
            }
        }
    }
}

void World::set(int x, int y, int z, uint8_t m) {
    if (x < 0 || y < 0 || z < 0 || x >= VOX_W || y >= VOX_H || z >= VOX_D) return;
    int i = idx(x, y, z);
    if (vox[i] == m) return;
    vox[i] = m;
    markDirty(x, y, z);
}

void World::clear() {
    std::fill(vox.begin(), vox.end(), (uint8_t)0);
    for (int i = 0; i < NCHUNKS; i++) chunks[i].dirty = true;
    totalDestroyed = totalPlaced = 0;
}

// ------------------------------- меширование -------------------------------
struct FaceDir {
    int dx, dy, dz;       // нормаль
    int ux, uy, uz;       // касательная u
    int vx, vy, vz;       // касательная v (u x v = нормаль)
    int bx, by, bz;       // базовая точка грани (смещение от угла вокселя)
};

static const FaceDir kFaces[6] = {
    { 1, 0, 0,  0, 1, 0,  0, 0, 1,  1, 0, 0}, // +X
    {-1, 0, 0,  0, 0, 1,  0, 1, 0,  0, 0, 0}, // -X
    { 0, 1, 0,  0, 0, 1,  1, 0, 0,  0, 1, 0}, // +Y
    { 0,-1, 0,  1, 0, 0,  0, 0, 1,  0, 0, 0}, // -Y
    { 0, 0, 1,  1, 0, 0,  0, 1, 0,  0, 0, 1}, // +Z
    { 0, 0,-1,  0, 1, 0,  1, 0, 0,  0, 0, 0}, // -Z
};

void World::buildChunkMesh(int cx, int cy, int cz) {
    Chunk& ch = chunks[chunkIndex(cx, cy, cz)];
    ch.opaque.clear();
    ch.glass.clear();
    const int bx = cx * CH, by = cy * CH, bz = cz * CH;

    for (int y = 0; y < CH; y++) {
        const int wy = by + y;
        for (int z = 0; z < CH; z++) {
            const int wz = bz + z;
            for (int x = 0; x < CH; x++) {
                const int wx = bx + x;
                const uint8_t m = vox[idx(wx, wy, wz)];
                if (!m) continue;
                const bool glass = isGlassMat(m);
                const MatDef& md = matDef(m);
                uint32_t hsh = hash3(wx, wy, wz);
                float var = 1.f + ((hsh & 255) / 255.f - 0.5f) * 0.13f;
                const uint8_t cr = (uint8_t)clampf(md.r * var, 0, 255);
                const uint8_t cg = (uint8_t)clampf(md.g * var, 0, 255);
                const uint8_t cb = (uint8_t)clampf(md.b * var, 0, 255);
                std::vector<VoxVert>& out = glass ? ch.glass : ch.opaque;

                for (int f = 0; f < 6; f++) {
                    const FaceDir& fd = kFaces[f];
                    const int nxw = wx + fd.dx, nyw = wy + fd.dy, nzw = wz + fd.dz;
                    const uint8_t nm = get(nxw, nyw, nzw);
                    if (nm != 0) {
                        // грань видна, только если сосед — стекло, а текущий воксель непрозрачный
                        if (glass || !isGlassMat(nm)) continue;
                    }
                    static const int kCornerA[4] = {0, 1, 1, 0};
                    static const int kCornerB[4] = {0, 0, 1, 1};
                    for (int k = 0; k < 4; k++) {
                        const int ca = kCornerA[k], cb2 = kCornerB[k];
                        VoxVert v;
                        v.x = (int16_t)(x + fd.bx + fd.ux * ca + fd.vx * cb2);
                        v.y = (int16_t)(y + fd.by + fd.uy * ca + fd.vy * cb2);
                        v.z = (int16_t)(z + fd.bz + fd.uz * ca + fd.vz * cb2);
                        v.nx = (int8_t)fd.dx; v.ny = (int8_t)fd.dy; v.nz = (int8_t)fd.dz;
                        // AO
                        int level = 3;
                        if (!glass) {
                            const int duA = ca ? 1 : -1;
                            const int dvB = cb2 ? 1 : -1;
                            const int s1 = opaque(nxw + fd.ux * duA, nyw + fd.uy * duA, nzw + fd.uz * duA);
                            const int s2 = opaque(nxw + fd.vx * dvB, nyw + fd.vy * dvB, nzw + fd.vz * dvB);
                            const int co = opaque(nxw + fd.ux * duA + fd.vx * dvB, nyw + fd.uy * duA + fd.vy * dvB,
                                                  nzw + fd.uz * duA + fd.vz * dvB);
                            level = (s1 && s2) ? 0 : 3 - (s1 + s2 + co);
                        }
                        static const float kAoBright[4] = {0.42f, 0.62f, 0.81f, 1.0f};
                        v.ao = (uint8_t)(kAoBright[level] * 255.f);
                        v.r = cr; v.g = cg; v.b = cb;
                        // свечение: обычные материалы 0, взрывчатка — слабое, emissive — полное
                        v.emis = glass ? 0 : (m == M_EXPLOSIVE ? 105 : (md.kind == MK_EMISSIVE ? 255 : 0));
                        v.pad0 = v.pad1 = 0;
                        out.push_back(v);
                    }
                }
            }
        }
    }
    ch.dirty = false;
    ch.version++;
}

int World::rebuildDirty() {
    int n = 0;
    for (int cy = 0; cy < CHY; cy++)
        for (int cz = 0; cz < CHZ; cz++)
            for (int cx = 0; cx < CHX; cx++) {
                Chunk& ch = chunks[chunkIndex(cx, cy, cz)];
                if (ch.dirty) {
                    buildChunkMesh(cx, cy, cz);
                    n++;
                }
            }
    return n;
}

// ------------------------------- рейкаст -------------------------------
RayHit World::raycast(Vec3 o, Vec3 d, float maxDist, bool includeGlass) const {
    RayHit h;
    int x = (int)std::floor(o.x), y = (int)std::floor(o.y), z = (int)std::floor(o.z);
    const int stepX = d.x > 0 ? 1 : -1;
    const int stepY = d.y > 0 ? 1 : -1;
    const int stepZ = d.z > 0 ? 1 : -1;
    const float tdx = d.x != 0 ? std::fabs(1.f / d.x) : 1e30f;
    const float tdy = d.y != 0 ? std::fabs(1.f / d.y) : 1e30f;
    const float tdz = d.z != 0 ? std::fabs(1.f / d.z) : 1e30f;
    float tmx = d.x > 0 ? (x + 1 - o.x) * tdx : (o.x - x) * tdx;
    float tmy = d.y > 0 ? (y + 1 - o.y) * tdy : (o.y - y) * tdy;
    float tmz = d.z > 0 ? (z + 1 - o.z) * tdz : (o.z - z) * tdz;
    int nx = 0, ny = 0, nz = 0;
    float t = 0;
    for (int i = 0; i < 2048; i++) {
        if (x >= 0 && y >= 0 && z >= 0 && x < VOX_W && y < VOX_H && z < VOX_D) {
            uint8_t m = vox[idx(x, y, z)];
            if (m && (includeGlass || !isGlassMat(m))) {
                h.hit = true; h.x = x; h.y = y; h.z = z;
                h.nx = nx; h.ny = ny; h.nz = nz; h.t = t;
                return h;
            }
        } else if ((x < 0 && stepX < 0) || (y < 0 && stepY < 0) || (z < 0 && stepZ < 0) ||
                   (x >= VOX_W && stepX > 0) || (y >= VOX_H && stepY > 0) || (z >= VOX_D && stepZ > 0)) {
            break; // вышли за пределы и удаляемся
        }
        if (tmx < tmy && tmx < tmz) {
            x += stepX; t = tmx; tmx += tdx; nx = -stepX; ny = 0; nz = 0;
        } else if (tmy < tmz) {
            y += stepY; t = tmy; tmy += tdy; nx = 0; ny = -stepY; nz = 0;
        } else {
            z += stepZ; t = tmz; tmz += tdz; nx = 0; ny = 0; nz = -stepZ;
        }
        if (t > maxDist) break;
    }
    return h;
}

bool World::lineOfSight(Vec3 a, Vec3 b) const {
    Vec3 d = b - a;
    float len = length(d);
    if (len < 1e-4f) return true;
    return !raycast(a, d / len, len, true).hit;
}

// ------------------------------- разрушение -------------------------------
CarveStat World::carveSphere(Vec3 c, float r, float jitter, int maxDebris, std::vector<DestroyedVoxel>& debris, Rng& rng) {
    CarveStat st;
    debris.clear();
    lastExplosiveHits.clear();
    if (r <= 0.05f) return st;
    const int x0 = std::max(0, (int)std::floor(c.x - r - 1)), x1 = std::min(VOX_W - 1, (int)std::floor(c.x + r + 1));
    const int y0 = std::max(0, (int)std::floor(c.y - r - 1)), y1 = std::min(VOX_H - 1, (int)std::floor(c.y + r + 1));
    const int z0 = std::max(0, (int)std::floor(c.z - r - 1)), z1 = std::min(VOX_D - 1, (int)std::floor(c.z + r + 1));
    int reservoir = 0;
    for (int y = y0; y <= y1; y++)
        for (int z = z0; z <= z1; z++)
            for (int x = x0; x <= x1; x++) {
                uint8_t m = vox[idx(x, y, z)];
                if (!m) continue;
                float dx = x + 0.5f - c.x, dy = y + 0.5f - c.y, dz = z + 0.5f - c.z;
                float d2 = dx * dx + dy * dy + dz * dz;
                float rr = r;
                if (jitter > 0.f) {
                    float n = ((hash3(x, y, z) & 1023) / 1023.f - 0.5f);
                    rr = r * (1.f + n * jitter);
                }
                if (d2 > rr * rr) continue;
                vox[idx(x, y, z)] = 0;
                markDirty(x, y, z);
                const MatDef& md = matDef(m);
                if (st.total == 0) { st.firstX = x; st.firstY = y; st.firstZ = z; }
                st.total++;
                st.byKind[md.kind]++;
                st.scoreSum += md.hardness;
                if (m == M_TARGET) st.target++;
                if (md.kind == MK_EXPLOSIVE) {
                    st.explosive++;
                    if (lastExplosiveHits.size() < 64) lastExplosiveHits.push_back(Vec3(x + 0.5f, y + 0.5f, z + 0.5f));
                }
                if (md.kind == MK_GLASS) st.glass++;
                if (m == M_WOOD || m == M_DARKWOOD) st.wood++;
                if (m == M_METAL || m == M_STEEL_DARK) st.metal++;
                DestroyedVoxel dv{(uint8_t)m, (int16_t)x, (int16_t)y, (int16_t)z};
                reservoir++;
                if ((int)debris.size() < maxDebris) debris.push_back(dv);
                else {
                    int j = (int)(rng.next() % (uint32_t)reservoir);
                    if (j < maxDebris) debris[j] = dv;
                }
            }
    totalDestroyed += st.total;
    return st;
}

int World::countMat(int x0, int y0, int z0, int x1, int y1, int z1, uint8_t m) const {
    x0 = std::max(0, x0); y0 = std::max(0, y0); z0 = std::max(0, z0);
    x1 = std::min(VOX_W, x1); y1 = std::min(VOX_H, y1); z1 = std::min(VOX_D, z1);
    int n = 0;
    for (int y = y0; y < y1; y++)
        for (int z = z0; z < z1; z++)
            for (int x = x0; x < x1; x++)
                if (vox[idx(x, y, z)] == m) n++;
    return n;
}

bool World::placeVoxel(int x, int y, int z, uint8_t m) {
    if (x < 0 || y < 0 || z < 0 || x >= VOX_W || y >= VOX_H || z >= VOX_D) return false;
    if (vox[idx(x, y, z)] != 0 || m == M_AIR) return false;
    set(x, y, z, m);
    totalPlaced++;
    return true;
}

// ------------------------------- модели-воксели -------------------------------
bool World::loadProps(const std::vector<uint8_t>& data) {
    props.clear();
    if (data.size() < 8) return false;
    if (std::memcmp(data.data(), "LVX1", 4) != 0) return false;
    size_t p = 4;
    auto rd32 = [&]() { uint32_t v; std::memcpy(&v, data.data() + p, 4); p += 4; return v; };
    auto rd16 = [&]() { uint16_t v; std::memcpy(&v, data.data() + p, 2); p += 2; return v; };
    uint32_t count = rd32();
    for (uint32_t i = 0; i < count && p + 30 <= data.size(); i++) {
        Prop pr;
        char name[25];
        std::memcpy(name, data.data() + p, 24);
        name[24] = 0;
        p += 24;
        pr.name = name;
        pr.sx = rd16(); pr.sy = rd16(); pr.sz = rd16();
        size_t n = (size_t)pr.sx * pr.sy * pr.sz;
        if (p + n > data.size()) break;
        pr.v.assign(data.begin() + p, data.begin() + p + n);
        p += n;
        props.push_back(std::move(pr));
    }
    return !props.empty();
}

const Prop* World::findProp(const char* name) const {
    for (const Prop& p : props)
        if (p.name == name) return &p;
    return nullptr;
}

bool World::stampProp(const char* name, int cx, int groundY, int cz, int rot, bool skipAir) {
    const Prop* pr = findProp(name);
    if (!pr) return false;
    rot = ((rot % 4) + 4) % 4;
    const int rw = (rot & 1) ? pr->sz : pr->sx;
    const int rd = (rot & 1) ? pr->sx : pr->sz;
    const int mx = cx - rw / 2, mz = cz - rd / 2;
    for (int y = 0; y < pr->sy; y++)
        for (int z = 0; z < pr->sz; z++)
            for (int x = 0; x < pr->sx; x++) {
                uint8_t m = pr->at(x, y, z);
                if (!m) continue;
                int rx, rz;
                switch (rot) {
                    case 0: rx = x; rz = z; break;
                    case 1: rx = z; rz = pr->sx - 1 - x; break;
                    case 2: rx = pr->sx - 1 - x; rz = pr->sz - 1 - z; break;
                    default: rx = pr->sz - 1 - z; rz = x; break;
                }
                int wx = mx + rx, wy = groundY + y, wz = mz + rz;
                if (wx < 0 || wy < 0 || wz < 0 || wx >= VOX_W || wy >= VOX_H || wz >= VOX_D) continue;
                if (skipAir && vox[idx(wx, wy, wz)] != 0) continue;
                if (vox[idx(wx, wy, wz)] != m) { vox[idx(wx, wy, wz)] = m; markDirty(wx, wy, wz); }
            }
    return true;
}

void World::box(int x0, int y0, int z0, int x1, int y1, int z1, uint8_t m) {
    x0 = std::max(0, x0); y0 = std::max(0, y0); z0 = std::max(0, z0);
    x1 = std::min(VOX_W, x1); y1 = std::min(VOX_H, y1); z1 = std::min(VOX_D, z1);
    for (int y = y0; y < y1; y++)
        for (int z = z0; z < z1; z++)
            for (int x = x0; x < x1; x++) {
                int i = idx(x, y, z);
                if (vox[i] != m) { vox[i] = m; }
            }
    // помечаем затронутые чанки
    for (int y = y0; y < y1; y++)
        for (int z = z0; z < z1; z++)
            for (int x = x0; x < x1; x++) {
                if (x == x0 || x == x1 - 1 || y == y0 || y == y1 - 1 || z == z0 || z == z1 - 1) markDirty(x, y, z);
            }
}

void World::boxHollow(int x0, int y0, int z0, int x1, int y1, int z1, uint8_t m) {
    box(x0, y0, z0, x1, y1, z0 + 1, m);
    box(x0, y0, z1 - 1, x1, y1, z1, m);
    box(x0, y0, z0, x0 + 1, y1, z1, m);
    box(x1 - 1, y0, z0, x1, y1, z1, m);
    box(x0, y1 - 1, z0, x1, y1, z1, m);
}

// ------------------------------- генерация карты -------------------------------
namespace {
void buildTree(World& w, int cx, int gy, int cz, uint32_t seed, int height) {
    for (int y = 0; y < height; y++) w.box(cx - 1, gy + y, cz - 1, cx + 1, gy + y + 1, cz + 1, M_DARKWOOD);
    // ветви
    w.box(cx - 3, gy + height - 4, cz, cx, gy + height - 3, cz + 1, M_DARKWOOD);
    w.box(cx + 1, gy + height - 2, cz - 3, cx + 2, gy + height - 1, cz, M_DARKWOOD);
    // крона: несколько шаров
    Rng r; r.seed(seed);
    for (int i = 0; i < 5; i++) {
        float ox = r.range(-4.f, 4.f), oz = r.range(-4.f, 4.f), oy = r.range(-1.f, 3.f);
        float rad = r.range(3.6f, 5.2f);
        Vec3 c(cx + ox, gy + height + 2 + oy, cz + oz);
        for (int y = (int)(c.y - rad); y <= (int)(c.y + rad); y++)
            for (int z = (int)(c.z - rad); z <= (int)(c.z + rad); z++)
                for (int x = (int)(c.x - rad); x <= (int)(c.x + rad); x++) {
                    float dx = x + 0.5f - c.x, dy = y + 0.5f - c.y, dz = z + 0.5f - c.z;
                    float n = ((hash3(x, y, z) & 255) / 255.f) * 1.6f;
                    if (dx * dx + dy * dy + dz * dz < rad * rad * (0.75f + n * 0.25f)) {
                        if (x < 5 || z < 5 || x > VOX_W - 6 || z > VOX_D - 6) continue;
                        w.box(x, y, z, x + 1, y + 1, z + 1, M_LEAVES);
                    }
                }
    }
}

void buildCrystal(World& w, int cx, int baseY, int cz) {
    // pedestal
    w.box(cx - 5, baseY, cz - 5, cx + 5, baseY + 3, cz + 5, M_CONCRETE);
    w.box(cx - 4, baseY + 3, cz - 4, cx + 4, baseY + 4, cz + 4, M_STONE);
    struct Spire { int ox, oz, h, r; };
    const Spire spires[4] = {{0, 0, 13, 3}, {-3, 2, 8, 2}, {3, -2, 9, 2}, {2, 3, 6, 2}};
    for (const Spire& s : spires) {
        for (int y = 0; y < s.h; y++) {
            float t = (float)y / s.h;
            float rr = s.r * (1.f - t * 0.8f);
            int ir = (int)std::ceil(rr);
            for (int dz = -ir; dz <= ir; dz++)
                for (int dx = -ir; dx <= ir; dx++) {
                    if (dx * dx + dz * dz > rr * rr + 0.3f) continue;
                    int lx = cx + s.ox + dx, lz = cz + s.oz + dz, ly = baseY + 4 + y;
                    bool core = (dx * dx + dz * dz) <= std::max(0.f, rr - 1.2f) * std::max(0.f, rr - 1.2f) && y > 1 && y < s.h - 1;
                    w.box(lx, ly, lz, lx + 1, ly + 1, lz + 1, core ? M_TARGET : M_NEON);
                }
        }
    }
}
} // namespace

void World::generate(uint32_t seed) {
    clear();
    Rng rng; rng.seed(seed);
    const int G = 9; // верхняя поверхность земли (первый воздушный слой)

    // --- земля -------------------------------------------------------------
    box(0, 0, 0, VOX_W, 8, VOX_D, M_DIRT);
    box(0, 8, 0, VOX_W, 9, VOX_D, M_ASPHALT);
    // песчаные пятна и «грунтовка» у стен
    for (int i = 0; i < 14; i++) {
        int x = rng.irange(12, VOX_W - 24), z = rng.irange(12, VOX_D - 24);
        int rx = rng.irange(4, 9), rz = rng.irange(4, 9);
        for (int dz = -rz; dz <= rz; dz++)
            for (int dx = -rx; dx <= rx; dx++)
                if ((dx * dx) / (float)(rx * rx) + (dz * dz) / (float)(rz * rz) <= 1.f)
                    box(x + dx, 8, z + dz, x + dx + 1, 9, z + dz + 1, (i & 1) ? M_DIRT : M_SAND);
    }
    // разметка/asphalt-заплатки
    for (int i = 0; i < 40; i++) {
        int x = rng.irange(10, VOX_W - 20), z = rng.irange(10, VOX_D - 20);
        int s = rng.irange(1, 3);
        box(x, 8, z, x + s, 9, z + s, M_ASPHALT);
    }

    // --- периметр ----------------------------------------------------------
    auto wallSeg = [&](int x0, int z0, int x1, int z1) {
        box(x0, G, z0, x1, G + 3, z1, M_CONCRETE);
        box(x0, G + 3, z0, x1, G + 14, z1, M_BRICK);
        box(x0, G + 14, z0, x1, G + 16, z1, M_CONCRETE);
    };
    wallSeg(3, 3, 6, VOX_D - 3);            // запад
    wallSeg(VOX_W - 6, 3, VOX_W - 3, VOX_D - 3); // восток
    wallSeg(3, 3, VOX_W - 3, 6);            // север
    wallSeg(3, VOX_D - 6, VOX_W - 3, VOX_D - 3); // юг
    for (int px : {3, VOX_W - 9}) for (int pz : {3, VOX_D - 9}) {
        box(px, G, pz, px + 6, G + 22, pz + 6, M_CONCRETE);
        box(px, G + 22, pz, px + 6, G + 24, pz + 6, M_STONE);
    }

    // --- центральная площадь -------------------------------------------------
    box(84, 8, 88, 138, 9, 140, M_CONCRETE);
    box(84, 8, 88, 138, 9, 89, M_STONE);
    box(84, 8, 139, 138, 9, 140, M_STONE);
    box(84, 8, 88, 85, 9, 140, M_STONE);
    box(137, 8, 88, 138, 9, 140, M_STONE);

    // --- ангар ---------------------------------------------------------------
    {
        const int X0 = 86, X1 = 148, Z0 = 22, Z1 = 86, H = 31; // стены: y G..31, крыша 31..33
        // пол
        box(X0 - 4, 8, Z0 - 4, X1 + 4, 9, Z1 + 4, M_CONCRETE);
        // стены (3 вокселя толщиной)
        box(X0, G, Z0, X1, H, Z0 + 3, M_BRICK);         // северная
        box(X0, G, Z1 - 3, X1, H, Z1, M_BRICK);         // южная (фасад)
        box(X0, G, Z0, X0 + 3, H, Z1, M_BRICK);         // западная
        box(X1 - 3, G, Z0, X1, H, Z1, M_BRICK);         // восточная
        // цоколь
        auto plinth = [&](int x0, int z0, int x1, int z1) { box(x0, G, z0, x1, G + 3, z1, M_CONCRETE); };
        plinth(X0, Z0, X1, Z0 + 3); plinth(X0, Z1 - 3, X1, Z1);
        plinth(X0, Z0, X0 + 3, Z1); plinth(X1 - 3, Z0, X1, Z1);
        // ворота на южном фасаде
        box(106, G, Z1 - 3, 127, G + 16, Z1, M_AIR);
        box(105, G + 16, Z1 - 3, 128, G + 18, Z1, M_STEEL_DARK);
        box(105, G, Z1 - 3, 106, G + 16, Z1, M_STEEL_DARK);
        box(127, G, Z1 - 3, 128, G + 16, Z1, M_STEEL_DARK);
        // въездная рампа-порог
        box(106, 8, Z1 - 6, 127, 9, Z1 - 3, M_STEEL_DARK);
        box(107, 9, Z1 - 5, 126, 10, Z1 - 4, M_STEEL_DARK);
        // боковая дверь на западной стене
        box(X0, G, 60, X0 + 3, G + 14, 66, M_AIR);
        box(X0 - 1, G + 14, 59, X0 + 4, G + 16, 67, M_STEEL_DARK);
        // окна (стекло) на западной и восточной стенах
        for (int wz : {32, 42, 72, 79}) {
            box(X0, G + 8, wz, X0 + 3, G + 15, wz + 5, M_GLASS);
            box(X1 - 3, G + 8, wz, X1, G + 15, wz + 5, M_GLASS);
            box(X0 - 1, G + 7, wz - 1, X0 + 4, G + 8, wz + 6, M_CONCRETE);
            box(X1 - 4, G + 7, wz - 1, X1 + 1, G + 8, wz + 6, M_CONCRETE);
        }
        // окна на северной стене
        for (int wx : {96, 112, 132}) {
            box(wx, G + 9, Z0, wx + 8, G + 15, Z0 + 3, M_GLASS);
        }
        // пилястры снаружи
        for (int px = X0; px < X1; px += 13) {
            if (px > X0 + 3 && px + 2 < X1 - 3) {
                box(px, G, Z1, px + 2, H, Z1 + 1, M_CONCRETE);
                box(px, G, Z0 - 1, px + 2, H, Z0, M_CONCRETE);
            }
        }
        for (int pz = Z0 + 8; pz < Z1 - 8; pz += 13) {
            box(X0 - 1, G, pz, X0, H, pz + 2, M_CONCRETE);
            box(X1, G, pz, X1 + 1, H, pz + 2, M_CONCRETE);
        }
        // крыша с фонарями
        box(X0 - 1, H, Z0 - 1, X1 + 1, H + 2, Z1 + 1, M_CONCRETE);
        box(X0 - 2, H, Z0 - 2, X1 + 2, H + 1, Z1 + 2, M_STONE);
        for (int k = 0; k < 2; k++) {
            int sx0 = k == 0 ? 100 : 128;
            box(sx0, H, 30, sx0 + 10, H + 2, 78, M_GLASS);
            for (int pz = 30; pz <= 78; pz += 8) box(sx0, H + 1, pz, sx0 + 10, H + 2, pz + 1, M_STEEL_DARK);
        }
        // кондиционеры/вентиляция на крыше
        box(138, H + 2, 34, 144, H + 5, 40, M_METAL);
        box(139, H + 3, 35, 143, H + 6, 39, M_STEEL_DARK);
        box(92, H + 2, 60, 97, H + 4, 68, M_METAL);
        // подвесные лампы внутри
        for (int lx : {98, 128}) for (int lz : {40, 68}) {
            box(lx - 2, H - 4, lz - 2, lx + 3, H - 3, lz + 3, M_LAMP);
            box(lx - 3, H - 3, lz - 3, lx + 4, H, lz + 4, M_STEEL_DARK);
            box(lx, H - 8, lz, lx + 1, H - 4, lz + 1, M_STEEL_DARK);
        }
        // стеллаж-полка у восточной стены (металл)
        box(138, G, 46, 145, G + 1, 74, M_METAL);
        box(138, G + 7, 46, 145, G + 8, 74, M_METAL);
        box(138, G, 46, 139, G + 16, 48, M_STEEL_DARK);
        box(138, G, 72, 139, G + 16, 74, M_STEEL_DARK);
        box(144, G, 46, 145, G + 16, 48, M_STEEL_DARK);
        box(144, G, 72, 145, G + 16, 74, M_STEEL_DARK);
        box(138, G + 15, 46, 145, G + 16, 74, M_METAL);
    }

    // --- деревянные леса с настилом (юго-запад) -------------------------------
    {
        const int X0 = 26, Z0 = 26, X1 = 44, Z1 = 44;
        // столбы
        for (int px : {X0, X0 + 4, (X0 + X1) / 2 - 1, X1 - 2}) for (int pz : {Z0, Z0 + 4, (Z0 + Z1) / 2 - 1, Z1 - 2})
            box(px, G, pz, px + 2, G + 22, pz + 2, M_DARKWOOD);
        // настил на высоте 22 (верх y=22)
        box(X0 - 1, G + 12, Z0 - 1, X1 + 1, G + 13, Z1 + 1, M_WOOD);
        // второй ярус
        box(X0 - 1, G + 21, Z0 - 1, X1 + 1, G + 22, Z1 + 1, M_WOOD);
        // ограждение верхнего яруса
        for (int px = X0 - 1; px < X1 + 1; px += 3) {
            box(px, G + 22, Z0 - 1, px + 1, G + 26, Z0, M_DARKWOOD);
            box(px, G + 22, Z1, px + 1, G + 26, Z1 + 1, M_DARKWOOD);
        }
        box(X0 - 1, G + 25, Z0 - 1, X1 + 1, G + 26, Z0, M_WOOD);
        box(X0 - 1, G + 25, Z1, X1 + 1, G + 26, Z1 + 1, M_WOOD);
        box(X0 - 1, G + 25, Z0 - 1, X0, G + 26, Z1 + 1, M_WOOD);
        box(X1, G + 25, Z0 - 1, X1 + 1, G + 26, Z1 + 1, M_WOOD);
        // лестница с восточной стороны: подъём по +Z, 4 вокселя шириной
        for (int i = 0; i < 6; i++) {
            int tx = X1 + 2;
            int tz = Z0 - 2 + i * 2;
            box(tx, G, tz, tx + 4, G + 2 + i * 2, tz + 2, M_WOOD);
        }
        // площадка-переход к настилу первого яруса
        box(X1 + 2, G + 12, Z0 + 8, X1 + 6, G + 13, Z1, M_WOOD);
        // ящики-цели внутри? (декор)
        box(X0 + 8, G + 12, Z0 + 8, X0 + 13, G + 17, Z0 + 13, M_DARKWOOD);
        box(X0 + 9, G + 17, Z0 + 9, X0 + 12, G + 18, Z0 + 12, M_GOLD);
    }

    // --- низкие бетонные барьеры во дворе ------------------------------------
    box(58, G, 96, 76, G + 4, 98, M_CONCRETE);
    box(58, G + 4, 96, 76, G + 5, 98, M_STONE);
    box(64, G, 118, 66, G + 4, 134, M_CONCRETE);
    box(64, G + 4, 118, 66, G + 5, 134, M_STONE);
    box(20, G, 70, 40, G + 3, 72, M_CONCRETE);
    box(150, G, 96, 152, G + 3, 120, M_CONCRETE);

    // --- деревья -------------------------------------------------------------
    buildTree(*this, 16, G, 148, seed + 1, 14);
    buildTree(*this, 145, G, 148, seed + 2, 15);
    buildTree(*this, 148, G, 14, seed + 3, 13);
    buildTree(*this, 14, G, 16, seed + 4, 14);
    // клумбы-песочницы у деревьев
    box(10, 8, 142, 23, 9, 155, M_SAND);

    // --- воксельные модели Sculta --------------------------------------------
    // кристалл-цель на площади
    buildCrystal(*this, 112, G, 114);

    // генератор-цель в ангаре
    stampProp("generator", 117, G, 52, 0);
    // тотем-цель у ворот ангара (слева от входа)
    stampProp("totem", 96, G, 92, 0);

    // автомобиль во дворе
    stampProp("car", 56, G, 62, 1);
    // фонари вдоль дорожки
    stampProp("lamp", 76, G, 44, 2);
    stampProp("lamp", 76, G, 108, 2);
    stampProp("lamp", 136, G, 96, 3);

    // ящики: штабеля у ворот и внутри ангара
    struct CratePos { int x, z, n, rot; };
    const CratePos crates[] = {
        {95, 98, 2, 0}, {127, 96, 3, 1}, {121, 101, 1, 0}, {93, 110, 1, 1},
        {99, 36, 2, 0}, {139, 78, 2, 1}, {101, 77, 1, 0}, {133, 38, 1, 0},
        {67, 50, 2, 0}, {70, 52, 1, 1}, {140, 122, 2, 0}, {136, 125, 1, 1},
    };
    const Prop* crate = findProp("crate");
    const int crateH = crate ? crate->sy : 10;
    for (const CratePos& c : crates) {
        for (int k = 0; k < c.n; k++)
            stampProp("crate", c.x + (k & 1), G + k * crateH, c.z, c.rot + k);
    }

    // взрывоопасные бочки
    const int barrels[][2] = {
        {92, 102}, {90, 104}, {94, 104}, {91, 94}, {88, 99}, {77, 60}, {79, 58},
        {108, 70}, {110, 72}, {109, 66}, {131, 52}, {133, 50}, {130, 48},
        {61, 54}, {30, 50}, {31, 48}, {142, 112}, {144, 114}, {70, 90}, {72, 87},
    };
    for (const auto& b : barrels) stampProp("barrel", b[0], G, b[1], 0);

    // несколько одиночных ящиков на настиле лесов
    stampProp("crate", 33, G + 13, 33, 0);
    stampProp("crate", 38, G + 22, 38, 1);

    totalDestroyed = totalPlaced = 0;
    for (int i = 0; i < NCHUNKS; i++) chunks[i].dirty = true;
}
