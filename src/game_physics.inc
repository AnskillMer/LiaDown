
// Обрушение конструкций: после разрушения ищем воксели над полостью, у которых не осталось
// пути опоры к земле или к нетронутому массиву за границей области проверки. Такие воксели
// выпадают из мира и превращаются в физические обломки. Поиск ограничен небольшим объёмом
// над центром разрушения, число падающих вокселей за один удар ограничено настройкой «Обрушение».
void GameBase::collapseCheck(Vec3 c, float radiusVox) {
    int cx = (int)std::floor(c.x), cy = (int)std::floor(c.y), cz = (int)std::floor(c.z);
    int hr = std::min(14, (int)std::ceil(radiusVox) + 2);
    int x0 = std::max(0, cx - hr), x1 = std::min(VOX_W - 1, cx + hr);
    int z0 = std::max(0, cz - hr), z1 = std::min(VOX_D - 1, cz + hr);
    int y0 = std::max(0, cy - 1), y1 = std::min(VOX_H - 1, cy + (int)std::ceil(radiusVox) + 9);
    int nx = x1 - x0 + 1, ny = y1 - y0 + 1, nz = z1 - z0 + 1;
    int cells = nx * ny * nz;
    if (getenv("LD_LOGCOLLAPSE")) LOGI("collapseCheck: c=(%.1f %.1f %.1f) r=%.1f cells=%d y=%d..%d", c.x, c.y, c.z, radiusVox, cells, y0, y1);
    if (cells <= 0 || cells > 24000) return;
    std::vector<uint8_t> state((size_t)cells, 0); // 0 — не проверен, 1 — в очереди/опора, 2 — обработан
    std::vector<int> queue;
    queue.reserve(512);
    auto id = [&](int x, int y, int z) { return ((y - y0) * nz + (z - z0)) * nx + (x - x0); };
    // «опора»: воксели на земле/на нижней границе области или на её боковых стенках —
    // они связаны с массивом за пределами области проверки
    for (int y = y0; y <= y1; y++)
        for (int z = z0; z <= z1; z++)
            for (int x = x0; x <= x1; x++) {
                if (!world.solid(x, y, z)) continue;
                bool border = (y == y0 || x == x0 || x == x1 || z == z0 || z == z1);
                if (border) { state[id(x, y, z)] = 1; queue.push_back(id(x, y, z)); }
            }
    const int dx6[6] = {1, -1, 0, 0, 0, 0}, dy6[6] = {0, 0, 1, -1, 0, 0}, dz6[6] = {0, 0, 0, 0, 1, -1};
    for (size_t qi = 0; qi < queue.size(); qi++) {
        int v = queue[qi];
        int x = x0 + v % nx;
        int z = z0 + (v / nx) % nz;
        int y = y0 + v / (nx * nz);
        for (int k = 0; k < 6; k++) {
            int ax = x + dx6[k], ay = y + dy6[k], az = z + dz6[k];
            if (ax < x0 || ax > x1 || ay < y0 || ay > y1 || az < z0 || az > z1) continue;
            int ai = id(ax, ay, az);
            if (state[ai] != 0) continue;
            if (!world.solid(ax, ay, az)) continue;
            state[ai] = 1;
            queue.push_back(ai);
        }
    }
    // всё твёрдое, что не попало в очередь, — без опоры
    std::vector<DestroyedVoxel> falling;
    for (int z = z0; z <= z1; z++)
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                if (state[id(x, y, z)] != 0) continue;
                uint8_t m = world.get(x, y, z);
                if (m == 0) continue;
                DestroyedVoxel dv; dv.mat = m; dv.x = (int16_t)x; dv.y = (int16_t)y; dv.z = (int16_t)z;
                falling.push_back(dv);
            }
    if (falling.empty()) return;
    int limit = std::max(1, (int)(6.f + settings.collapse * 70.f));
    // если без опоры оказалось больше limit вокселей — роняем самые нижние (верх дождётся следующего удара)
    if ((int)falling.size() > limit) {
        std::sort(falling.begin(), falling.end(), [](const DestroyedVoxel& a, const DestroyedVoxel& b) { return a.y < b.y; });
        falling.resize((size_t)limit);
    }
    std::vector<DestroyedVoxel> fallen;
    fallen.reserve(falling.size());
    int extra = 0;
    for (const DestroyedVoxel& dv : falling) {
        uint8_t m = world.get(dv.x, dv.y, dv.z);
        if (m == 0) continue;
        world.set(dv.x, dv.y, dv.z, 0);
        fallen.push_back(dv);
        extra += std::max(1, (int)matDef(m).hardness);
    }
    if (fallen.empty()) return;
    if (getenv("LD_LOGCOLLAPSE")) LOGI("collapse: unsupported=%d limit=%d fallen=%d", (int)falling.size(), limit, (int)fallen.size());
    destroyedCount += (int)fallen.size();
    score += (int)(extra * 6.f * settings.scoreMul + 0.5f);
    spawnDebris(fallen, c, 1.1f);
    play(SFX_CRUMBLE, clampf(0.25f + 0.012f * (float)fallen.size(), 0.25f, 0.8f), rng.range(0.9f, 1.1f));
    shake = std::max(shake, clampf(0.05f + 0.004f * (float)fallen.size(), 0.05f, 0.3f));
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
        float spin = 7.f * settings.debrisSpin;
        p.angVel = Vec3(rng.range(-spin, spin), rng.range(-spin, spin), rng.range(-spin, spin));
        p.life = p.maxLife = rng.range(4.5f, 9.f) * settings.debrisLife;
        p.gravity = 16.f; p.drag = 0.25f;
        p.mat = dv.mat;
        particles.push_back(p);
    }
}

void GameBase::spawnSmoke(Vec3 pos, int count, float spread, float up, float sizeMin, float sizeMax, float life, float shade) {
    // количество дыма масштабируется настройкой (хотя бы одна частица, если запрошена)
    int n = count > 0 ? std::max(1, (int)std::lround((float)count * settings.smoke)) : 0;
    for (int i = 0; i < n; i++) {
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
    count = std::max(0, (int)std::lround((float)count * settings.sparks));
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
    const float rv = std::max(1.5f, radiusVox * settings.explRadius);
    const float pw = settings.explPower;
    CarveStat st = carve(cv, rv, 0.22f, 200, 7.5f * pw * std::min(1.6f, rv / 8.f), settings.chain > 0.5f);
    // визуал и звук — всегда, даже если воксели не задело
    spawnSmoke(posM, 12, 0.5f, 2.4f, 0.35f, 0.75f, 2.2f, 0.28f);
    if (st.total > 0) spawnSmoke(posM, 8, 0.8f, 1.4f, 0.45f, 0.95f, 2.8f, 0.42f);
    spawnSparks(posM + Vec3(0, 0.15f, 0), 26, 10.f * (0.6f + 0.4f * pw));
    float d = dist(posM, eyePos());
    float att = clampf(1.f - d / (34.f * std::max(1.f, settings.explRadius)), 0.12f, 1.f);
    // панорама по направлению взрыва относительно взгляда
    Vec3 toExp = normalize(posM - eyePos());
    float pan = clampf(dot(toExp, rightFromYaw(player.yaw)) * 0.85f, -1.f, 1.f) * (d > 1.5f ? 1.f : 0.2f);
    play(SFX_EXPLOSION, 0.95f * att, rng.range(0.9f, 1.08f), pan);
    play(SFX_CRUMBLE, 0.5f * att, rng.range(0.85f, 1.1f), pan);
    shake = std::max(shake, 0.55f * att * shakeMul);
    vibrate((int)(60.f * att * shakeMul));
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
