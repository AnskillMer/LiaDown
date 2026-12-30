// ------------------------------- ввод -------------------------------
void GameBase::handleEvents(std::vector<TouchEvent>& events) {
    for (const TouchEvent& e : events) {
        if (e.type == TouchEvent::BACK) {
            if (settingsOpen) { settingsOpen = false; saveSettings(); applySettings(); }
            else if (state == ST_PLAY) { state = ST_PAUSE; clearTouches(); }
            else if (state == ST_PAUSE) { state = ST_PLAY; clearTouches(); }
            else if (state == ST_RESULT) { state = ST_MENU; mode = 0; clearTouches(); }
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
    setDragTouch = -1;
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
        case B_PLAY: startGame(2); break;      // песочница
        case B_MISSION: startGame(1); break;   // миссия
        case B_SETTINGS:
            settingsOpen = true; setScroll = 0.f; setScrollVis = 0.f; setDragTouch = -1;
            applySettings(); audioPlay(SFX_CLICK, 0.6f); break;
        case B_EXIT: plat.finish(); break;
        case B_RESUME: state = ST_PLAY; audioPlay(SFX_CLICK, 0.6f); break;
        case B_RESTART: startGame(mode); break;
        case B_SB_RESET: {
            // перегенерация мира без выхода в меню
            resetWorld();
            curTool = std::max(0, std::min(3, (int)std::lround(settings.startTool)));
            state = ST_PLAY; clearTouches();
            play(SFX_CRUMBLE, 0.7f);
            break;
        }
        case B_TOMENU: state = ST_MENU; mode = 0; settingsOpen = false; clearTouches(); audioPlay(SFX_CLICK, 0.6f); break;
        case B_AGAIN: startGame(mode); break;
        case B_PAUSE: state = ST_PAUSE; clearTouches(); audioPlay(SFX_CLICK, 0.6f); break;
        case B_SET_UP: setScroll = clampf(setScroll - 4.f, 0.f, setMaxScroll()); audioPlay(SFX_CLICK, 0.5f); break;
        case B_SET_DOWN: setScroll = clampf(setScroll + 4.f, 0.f, setMaxScroll()); audioPlay(SFX_CLICK, 0.5f); break;
        case B_SET_RESET: {
            // сброс текущего раздела к значениям по умолчанию
            cfg::Settings def;
            if (setTab == cfg::S_GRAPHICS) {
                cfg::applyPreset(settings, 2);
            } else {
                int b, e; cfg::sectionRange(setTab, b, e);
                for (int i = b; i < e; i++) cfg::val(settings, cfg::kParams[i]) = cfg::val(def, cfg::kParams[i]);
            }
            applySettings(); saveSettings(); audioPlay(SFX_CLICK, 0.6f);
            break;
        }
        case B_SET_CLOSE:
            settingsOpen = false; saveSettings(); applySettings(); audioPlay(SFX_CLICK, 0.6f);
            break;
        default:
            if (id >= B_PARAM_BASE) {
                int k = id - B_PARAM_BASE;
                adjustParam(k / 2, (k % 2 == 0) ? -1 : 1);
            }
            break;
    }
}

void GameBase::onDown(int id, Vec2 p) {
    // кнопки интерфейса
    int b = hitButton(p);
    if (b) {
        if (settingsOpen && b >= B_TAB0 && b <= B_TAB5) {
            setTab = b - B_TAB0;
            setScroll = 0.f; setScrollVis = 0.f; setDragTouch = -1;
            audioPlay(SFX_CLICK, 0.6f);
            return;
        }
        if (state == ST_PLAY && !settingsOpen) {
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
    if (settingsOpen) {
        // перетаскивание списка параметров для прокрутки
        Rect lr = setListRect();
        if (p.x >= lr.x && p.x <= lr.x + lr.w && p.y >= lr.y && p.y <= lr.y + lr.h && setDragTouch < 0) {
            setDragTouch = id; setDragY = p.y; setDragScroll0 = setScroll;
        }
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
    if (settingsOpen) {
        if (id == setDragTouch) {
            float dy = p.y - setDragY;
            setScroll = clampf(setDragScroll0 - dy / SET_ROW_H, 0.f, setMaxScroll());
        }
        return;
    }
    if (id == fireTouch) return;
    if (id == jumpTouch) return;
    for (Touch& t : touches) {
        if (t.id != id) continue;
        Vec2 d = p - t.pos;
        if (t.role == 1) {
            Vec2 v = (p - joyOrigin) * (1.f / (JOY_R * settings.joySize));
            float l = std::sqrt(v.x * v.x + v.y * v.y);
            if (l > 1.f) v = v * (1.f / l);
            joy = v;
        } else if (t.role == 2) {
            // чувствительность обзора, раздельная по осям, инверсия и плавность — из настроек
            float k = 0.0034f * settings.sens * clampf(1.f + (0.35f - settings.lookSmooth) * 0.4f, 0.7f, 1.2f);
            float sx = settings.invertX > 0.5f ? -1.f : 1.f;
            float sy = settings.invertY > 0.5f ? 1.f : -1.f;
            player.yaw += d.x * k * sx;
            player.pitch += d.y * k * settings.sensY * sy;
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
    if (id == setDragTouch) { setDragTouch = -1; return; }
    if (settingsOpen) return;
    if (id == fireTouch) { fireTouch = -1; return; }
    if (id == jumpTouch) { jumpTouch = -1; return; }
    for (size_t i = 0; i < touches.size(); i++) {
        Touch& t = touches[i];
        if (t.id != id) continue;
        if (t.role == 1) {
            joyId = -1; joyActive = false; joy = Vec2(0, 0);
        } else if (t.role == 2) {
            if (!cancel && !t.moved && (playTime - t.time) < 0.3f && settings.tapFire > 0.5f) {
                // короткий тап по зоне обзора — удар/выстрел
                if (cooldown <= 0.f) {
                    if (curTool == 0) { swingT = swingDur; swingHit = false; cooldown = toolCooldown(0); play(SFX_SWING, 0.45f); }
                    else if (curTool == 1) { fireShotgun(); cooldown = toolCooldown(1); recoilT = recoilDur = 0.3f; }
                    else if (curTool == 2) { fireRocket(); cooldown = toolCooldown(2); recoilT = recoilDur = 0.45f; }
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

    // плавная прокрутка списка настроек
    setScrollVis += (setScroll - setScrollVis) * std::min(1.f, dt * 16.f);
    if (std::fabs(setScroll - setScrollVis) < 0.002f) setScrollVis = setScroll;

    // ветер окружения меняется при смене состояния (меню/игра/пауза)
    int amb = settingsOpen || state == ST_PAUSE || state == ST_RESULT ? 2 : (state == ST_MENU ? 1 : 0);
    if (amb != ambState) { ambState = amb; applySettings(); }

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
        } else if (mode == 2 && missionLimit > 0.f) {
            // песочница с включённым таймером: по истечении времени — экран итогов
            missionTime += dt;
            if (missionTime >= missionLimit) {
                resultWin = true;
                state = ST_RESULT;
                resultTime = missionTime;
                finalScore = score;
                play(SFX_WIN, 0.85f);
                clearTouches();
            }
        }
        Vec2 move = joyActive ? joy : Vec2(0, 0);
        // мёртвая зона джойстика из настроек
        float dz = clampf(settings.deadzone, 0.01f, 0.6f);
        if (length(move) < dz) move = Vec2(0, 0);
        else {
            float l = length(move);
            float m2 = (l - dz) / (1.f - dz);
            move = move * (m2 / l);
        }
        // инверсия Y: джойстик вверх (отрицательный y экрана) → вперёд
        updatePlayer(dt, Vec2(move.x, -move.y));
        if (sculptorTap > 0) {
            sculptorTap -= dt;
            if (cooldown <= 0.f) { sculptorTick(); cooldown = 0.06f * settings.cooldownMul; }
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
    fp.aspect = (float)r.screenW / (float)std::max(1, r.screenH);
    fp.time = menuTime;
    fp.shadows = settings.shadows > 0.5f && r.shadowsAvailable && r.shadowSize > 0;
    // все параметры графики — из настроек (раздел «Графика»)
    fp.fogDensity = settings.fogDensity;
    fp.farDist = settings.drawDist;
    fp.sunScale = settings.sunIntensity;
    fp.ambient = settings.ambient;
    fp.aoStrength = settings.aoStrength;
    fp.emisBoost = settings.emissive;
    fp.specular = settings.specular;
    fp.shadowSoft = settings.shadowSoft;
    fp.gamma = settings.gamma;
    fp.exposure = settings.exposure;
    fp.brightness = settings.brightness;
    fp.contrast = settings.contrast;
    fp.saturation = settings.saturation;
    fp.clouds = settings.clouds;
    fp.cloudOct = settings.cloudQuality < 0.5f ? 2.f : (settings.cloudQuality < 1.5f ? 4.f : 6.f);
    fp.glassAlpha = settings.glassAlpha;
    fp.particleShadow = settings.debrisShadows > 0.5f;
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
    if (shake > 0.001f && settings.shakeAmount > 0.001f) {
        float s = shake * shake * settings.shakeAmount;
        sh = Vec3(std::sin(menuTime * 71.f) * 0.5f + std::sin(menuTime * 113.f + 1.3f) * 0.5f,
                  std::sin(menuTime * 89.f + 0.7f) * 0.6f + std::sin(menuTime * 131.f) * 0.4f,
                  std::sin(menuTime * 97.f + 2.1f) * 0.5f) * s * 0.09f;
    }
    float yaw = player.yaw + sh.x * 0.35f, pitch = clampf(player.pitch + sh.y * 0.35f, -1.5f, 1.5f);
    v.eye = eyePos() + Vec3(sh.x, sh.y, sh.z) * 0.6f;
    v.fwd = dirFromAngles(yaw, pitch);
    v.right = rightFromYaw(yaw);
    v.fov = radf(settings.fov);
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
