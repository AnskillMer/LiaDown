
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
            // дым и искры: без столкновений с вокселями; дым сносит ветром
            if (p.kind == 1) {
                const float w = settings.wind;
                if (w > 0.001f) p.vel += Vec3(0.85f * w, 0.03f * w, 0.32f * w) * dt;
            }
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
        // обломок: гравитация, отскок и трение об воксели — из настроек «Физика»
        const float gScale = settings.gravity;
        const float eRest = clampf(settings.bounce, 0.f, 0.95f);
        const float fr = clampf(settings.friction, 0.f, 1.f);
        const float vr = clampf(settings.voxelRest, 0.5f, 1.5f);
        p.vel.y -= p.gravity * gScale * dt;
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
            // по Y (отскок от горизонтальной поверхности)
            Vec3 t(np.x, np.y, oldP.z);
            if (solidAtV(world, t)) {
                float e = eRest * (0.65f + 0.35f * vr);
                p.vel.y = std::fabs(p.vel.y) > 1.0f ? -p.vel.y * e : 0.f;
                np.y = oldP.y;
                // удар о поверхность сильнее гасит вращение, чем трение
                p.angVel *= 0.75f;
            }
            // по X
            t = Vec3(np.x, np.y, oldP.z);
            if (solidAtV(world, t)) {
                p.vel.x = -p.vel.x * (0.18f + 0.45f * eRest) * vr;
                np.x = oldP.x;
            }
            // по Z
            t = Vec3(np.x, np.y, np.z);
            if (solidAtV(world, t)) {
                p.vel.z = -p.vel.z * (0.18f + 0.45f * eRest) * vr;
                np.z = oldP.z;
            }
            if (solidAtV(world, np)) { np = oldP; p.vel = Vec3(0, 0, 0); }
            // трение при касании: чем выше «трение» и «опора», тем быстрее обломок останавливается
            float keep = clampf(1.f - 0.16f * fr * vr * (1.6f - eRest), 0.55f, 1.f);
            p.vel.x *= keep; p.vel.z *= keep;
            p.angVel *= clampf(1.f - 0.4f * fr * vr, 0.3f, 1.f);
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
    bool sprint = settings.autoSprint > 0.5f && move.y > 0.72f && ml > 0.93f;
    float speed = (sprint ? 4.5f * settings.sprintMul : 4.5f) * settings.moveSpeed;
    Vec3 wish = right * move.x + fwd * move.y;
    Vec3 target = wish * speed;
    float accel = pl.onGround ? 13.f : 3.5f;
    float k = 1.f - std::exp(-accel * dt);
    pl.vel.x = lerpf(pl.vel.x, target.x, k);
    pl.vel.z = lerpf(pl.vel.z, target.z, k);
    if (jumpTouch >= 0 && pl.onGround) {
        pl.vel.y = 6.05f * settings.jumpForce;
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
            swingT = swingDur; swingHit = false; cooldown = toolCooldown(0); tapFire = false;
            play(SFX_SWING, 0.45f, rng.range(0.92f, 1.08f));
        } else if (tk == 1) {
            fireShotgun(); cooldown = toolCooldown(1); recoilT = recoilDur = 0.3f; tapFire = false;
        } else if (tk == 2) {
            fireRocket(); cooldown = toolCooldown(2); recoilT = recoilDur = 0.45f; tapFire = false;
        } else {
            sculptorTick();
            cooldown = 0.045f * settings.cooldownMul; tapFire = false;
            if (fireTouch >= 0) drillOn = true;
            else tapFire = false;
        }
    }
    if (tk == 3 && !(fireTouch >= 0 && state == ST_PLAY)) tapFire = false;
    audioSetLoop(0, drillOn ? 0.85f : 0.f);
}

void GameBase::hammerImpact() {
    Vec3 eye = eyePos();
    Vec3 fwd = dirFromAngles(player.yaw, player.pitch);
    RayHit h = world.raycast(eye / VOXEL, fwd, 3.4f / VOXEL, true);
    if (!h.hit) return;
    Vec3 c(h.x + 0.5f + h.nx * 0.45f, h.y + 0.5f + h.ny * 0.45f, h.z + 0.5f + h.nz * 0.45f);
    const float pw = settings.hammerPower;
    uint8_t hitMat = world.get(h.x, h.y, h.z);
    CarveStat st = carve(c, 3.2f * (0.65f + 0.35f * pw), 0.32f, 34, 3.6f * pw, true);
    if (st.total > 0) {
        if (hitMat == M_METAL || hitMat == M_STEEL_DARK) play(SFX_METAL_HIT, 0.85f, rng.range(0.94f, 1.06f));
        else play(SFX_HAMMER_HIT, 0.9f, rng.range(0.92f, 1.08f));
        spawnSmoke(c * VOXEL, 3, 0.22f, 0.8f, 0.12f, 0.24f, 0.9f, 0.45f);
        shake = std::max(shake, 0.16f * pw);
        vibrate(18);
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
        const float pw = settings.shotgunPower;
        CarveStat st = carve(c, 1.05f * (0.65f + 0.35f * pw), 0.35f, 5, 2.6f * pw, true);
        totalDestroyed += st.total;
        if (st.total > 0) spawnSmoke(c * VOXEL, 1, 0.08f, 0.5f, 0.07f, 0.15f, 0.6f, 0.5f);
    }
    play(SFX_SHOTGUN, 0.95f, rng.range(0.94f, 1.05f));
    spawnSmoke(eye + fwd * 0.8f, 3, 0.06f, 0.5f, 0.06f, 0.14f, 0.7f, 0.62f);
    shake = std::max(shake, 0.22f);
    vibrate(30);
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
    vibrate(25);
}

void GameBase::sculptorTick() {
    Vec3 eye = eyePos();
    Vec3 fwd = dirFromAngles(player.yaw, player.pitch);
    RayHit h = world.raycast(eye / VOXEL, fwd, 9.5f / VOXEL, true);
    if (!h.hit) return;
    Vec3 c(h.x + 0.5f + h.nx * 0.25f, h.y + 0.5f + h.ny * 0.25f, h.z + 0.5f + h.nz * 0.25f);
    const float pw = settings.sculptorPower;
    CarveStat st = carve(c, 1.35f * (0.7f + 0.3f * pw), 0.25f, 7, 2.0f * pw, true);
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
