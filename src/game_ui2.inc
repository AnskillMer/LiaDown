
void GameBase::drawSettings() {
    const int W = r.designW, H = r.designH;
    r.uiRect(0, 0, (float)W, (float)H, RGBA(4, 6, 10, 196));
    Rect P = setPanel();
    r.uiRect(P.x + 6.f, P.y + 12.f, P.w, P.h, RGBA(0, 0, 0, 90), 26.f);
    r.uiRect(P.x, P.y, P.w, P.h, RGBA(15, 18, 27, 244), 24.f);
    r.uiRect(P.x, P.y, P.w, 8.f, COL_ACCENT, 4.f);
    r.uiText(P.x + 32.f, P.y + 18.f, 36, COL_WHITE, "НАСТРОЙКИ");
    char buf[96];
    std::snprintf(buf, sizeof(buf), "%d параметров · %d разделов", cfg::PARAM_COUNT, (int)cfg::S_COUNT);
    r.uiText(P.x + P.w - 32.f, P.y + 32.f, 19, COL_DIM, buf, 2);

    // ---- вкладки разделов ----
    for (int i = 0; i < cfg::S_COUNT; i++) {
        Rect t = setTabRect(i);
        int b, e; cfg::sectionRange(i, b, e);
        bool active = (i == setTab);
        r.uiRect(t.x, t.y, t.w, t.h, active ? COL_ACCENT : COL_CARD, 12.f);
        r.uiText(t.x + t.w * 0.5f, t.y + 3.f, 17, active ? RGBA(20, 12, 6) : COL_WHITE, cfg::kSectionNames[i], 1);
        std::snprintf(buf, sizeof(buf), "%d", e - b);
        r.uiText(t.x + t.w * 0.5f, t.y + 25.f, 14, active ? RGBA(60, 38, 16) : COL_DIM, buf, 1);
    }

    // ---- список параметров раздела ----
    int b, e; cfg::sectionRange(setTab, b, e);
    int n = e - b;
    int maxRow = std::max(0, n - SET_VISIBLE);
    int row = std::max(0, std::min(maxRow, (int)std::lround(setScroll)));
    Rect list = setListRect();
    // фон области списка, чтобы строки не «висели» в воздухе
    r.uiRect(list.x + 4.f, list.y - 2.f, list.w - 8.f, list.h + 4.f, RGBA(9, 12, 19, 150), 16.f);

    for (int slot = 0; slot < SET_VISIBLE; slot++) {
        int li = row + slot;
        if (li >= n) break;
        int idx = b + li;
        const cfg::ParamDef& d = cfg::kParams[idx];
        float v = cfg::val(settings, d);
        Rect rr = setRowRect(slot);
        // строка «Качество графики» (пресет) выделена тёплым оттенком
        bool isPreset = (idx == 0);
        r.uiRect(rr.x, rr.y, rr.w, rr.h, isPreset ? RGBA(42, 35, 28, 230) : COL_ROW, 12.f);
        r.uiText(rr.x + 18.f, rr.y + 13.f, 22, COL_WHITE, d.label);

        Rect mr = setMinusRect(slot), vr = setValueRect(slot), pr = setPlusRect(slot);
        formatParam(d, v, buf, sizeof(buf));
        if (d.type == cfg::PT_BOOL || d.type == cfg::PT_ENUM) {
            bool on = d.type == cfg::PT_BOOL ? (v > 0.5f) : true;
            uint32_t bg = (d.type == cfg::PT_BOOL) ? (on ? COL_ACCENT : RGBA(48, 56, 72)) : RGBA(34, 42, 60);
            uint32_t fg = (d.type == cfg::PT_BOOL) ? (on ? RGBA(20, 12, 6) : COL_DIM) : (d.type == cfg::PT_ENUM && idx == 0 ? COL_ACCENT : COL_WHITE);
            r.uiRect(vr.x, vr.y, vr.w, vr.h, bg, 12.f);
            r.uiText(vr.x + vr.w * 0.5f, vr.y + 10.f, 23, fg, buf, 1);
        } else {
            drawButton(mr, "–", RGBA(34, 42, 60), COL_WHITE, 28, 12);
            r.uiRect(vr.x, vr.y, vr.w, vr.h, RGBA(12, 16, 24, 235), 12.f);
            r.uiText(vr.x + vr.w * 0.5f, vr.y + 10.f, 23, isPreset ? COL_ACCENT : COL_WHITE, buf, 1);
            drawButton(pr, "+", RGBA(34, 42, 60), COL_WHITE, 28, 12);
        }
    }

    // ---- полоса прокрутки ----
    if (n > SET_VISIBLE) {
        float tx = P.x + P.w - 30.f, ty = P.y + 148.f + 8.f, tw = 8.f, th = SET_VISIBLE * SET_ROW_H - 16.f;
        r.uiRect(tx, ty, tw, th, RGBA(40, 48, 64, 160), 4.f);
        float thumbH = std::max(36.f, th * (float)SET_VISIBLE / (float)n);
        float k = (float)row / (float)std::max(1, maxRow);
        r.uiRect(tx - 2.f, ty + (th - thumbH) * k, tw + 4.f, thumbH, COL_ACCENT, 5.f);
    }

    // ---- нижний ряд: сброс раздела, позиция в списке, прокрутка, готово ----
    drawButton(setResetRect(), "СБРОС", RGBA(30, 36, 50), COL_WHITE, 22, 12);
    if (n > 0) std::snprintf(buf, sizeof(buf), "%d–%d из %d", row + 1, std::min(n, row + SET_VISIBLE), n);
    else buf[0] = '\0';
    r.uiText(P.x + 395.f, P.y + 591.f, 19, COL_DIM, buf, 1);
    drawButton(setScrollUpRect(), "↑", row > 0 ? RGBA(30, 36, 50) : RGBA(22, 26, 36), row > 0 ? COL_WHITE : RGBA(110, 118, 134), 26, 12);
    drawButton(setScrollDownRect(), "↓", row < maxRow ? RGBA(30, 36, 50) : RGBA(22, 26, 36), row < maxRow ? COL_WHITE : RGBA(110, 118, 134), 26, 12);
    drawButton(setCloseRect(), "ГОТОВО", COL_ACCENT, RGBA(20, 12, 6), 26, 14);

    r.uiText(P.x + P.w * 0.5f, P.y + P.h + 12.f, 17, COL_DIM, "Тяни список для прокрутки · «–» / «+» меняют значение · «СБРОС» возвращает раздел к умолчаниям", 1);
}

void GameBase::drawHud() {
    const float W = (float)r.designW, H = (float)r.designH;
    const bool playing = (state == ST_PLAY);
    char buf[128];

    // ---- прицел ----
    if (state != ST_RESULT && settings.crosshair > 0.5f) {
        float cx = W * 0.5f, cy = H * 0.5f;
        bool full = settings.crosshair > 1.5f;
        // полный прицел подсвечивает воксель под наведением, простой — нейтральный
        Vec3 eye = eyePos(), fwd = dirFromAngles(player.yaw, player.pitch);
        RayHit ah = world.raycast(eye / VOXEL, fwd, 40.f / VOXEL, true);
        uint32_t cc = (full && ah.hit) ? COL_ACCENT : RGBA(255, 255, 255, 210);
        float gap = 7.f, len = full ? 9.f : 6.f, th = 2.6f;
        r.uiRect(cx - gap - len, cy - th * 0.5f, len, th, cc, 1.3f);
        r.uiRect(cx + gap, cy - th * 0.5f, len, th, cc, 1.3f);
        r.uiRect(cx - th * 0.5f, cy - gap - len, th, len, cc, 1.3f);
        r.uiRect(cx - th * 0.5f, cy + gap, th, len, cc, 1.3f);
        if (full) r.uiRect(cx - 2.f, cy - 2.f, 4.f, 4.f, cc, 2.f);
        if (full && ah.hit && playing && settings.showMaterial > 0.5f) {
            const MatDef& md = matDef(world.get(ah.x, ah.y, ah.z));
            std::snprintf(buf, sizeof(buf), "%s · %.1f м", md.name, ah.t * VOXEL);
            r.uiText(cx, cy + 34.f, 17, withAlpha(COL_WHITE, 190), buf, 1);
        }
    }

    // ---- счёт (панели можно скрыть или сделать прозрачнее в разделе «Интерфейс») ----
    const int panelA = pa(settings, 214);
    const int smallA = pa(settings, 150);
    if (settings.showScore > 0.5f) {
        r.uiRect(22.f, 20.f, 300.f, 96.f, withAlpha(COL_PANEL, panelA), 18.f);
        r.uiRect(22.f, 20.f, 8.f, 96.f, COL_ACCENT, 4.f);
        r.uiText(46.f, 30.f, 18, COL_DIM, "ОЧКИ");
        std::snprintf(buf, sizeof(buf), "%d", score);
        r.uiText(46.f, 52.f, 46, COL_WHITE, buf);
    }
    if (settings.showDestroyed > 0.5f) {
        float y = settings.showScore > 0.5f ? 124.f : 20.f;
        std::snprintf(buf, sizeof(buf), "Разрушено вокселей: %d", destroyedCount);
        r.uiRect(22.f, y, 300.f, 34.f, RGBA(10, 13, 20, smallA), 12.f);
        r.uiText(38.f, y + 7.f, 18, COL_DIM, buf);
    }

    // ---- миссия: таймер и прогресс по целям ----
    if (mode == 1) {
        float pw = 420.f, px = W * 0.5f - pw * 0.5f, py = 18.f;
        r.uiRect(px, py, pw, 118.f, withAlpha(COL_PANEL, panelA), 18.f);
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
        for (int i = 0; i < 3; i++) {
            const Target& t = targets[i];
            float bx = px + 22.f + i * 128.f, by = py + 92.f, bw = 116.f;
            float frac = t.total > 0 ? (float)t.remaining / (float)t.total : 0.f;
            r.uiRect(bx, by, bw, 16.f, RGBA(40, 46, 60), 8.f);
            if (!t.destroyed) r.uiRect(bx, by, std::max(4.f, bw * frac), 16.f, COL_RED, 8.f);
            else r.uiText(bx + bw * 0.5f, by - 2.f, 16, COL_GREEN, "УНИЧТОЖЕНО", 1);
        }
    }

    // ---- песочница: плашка режима и счётчик разрушенного ----
    if (mode == 2 && playing && settings.sandboxHud > 0.5f) {
        bool timerOn = missionLimit > 0.f;
        float pw = 420.f, ph = timerOn ? 104.f : 74.f;
        float px = W * 0.5f - pw * 0.5f, py = 18.f;
        r.uiRect(px, py, pw, ph, withAlpha(COL_PANEL, panelA), 18.f);
        r.uiRect(px, py, 8.f, ph, COL_ACCENT2, 4.f);
        r.uiText(px + pw * 0.5f, py + 10.f, 19, COL_ACCENT2, "РЕЖИМ ПЕСОЧНИЦЫ", 1);
        std::snprintf(buf, sizeof(buf), "Разрушено вокселей: %d", destroyedCount);
        r.uiText(px + pw * 0.5f, py + 36.f, 21, COL_WHITE, buf, 1);
        if (timerOn) {
            float tleft = std::max(0.f, missionLimit - missionTime);
            int mm = (int)(tleft / 60.f), ss = (int)tleft % 60;
            std::snprintf(buf, sizeof(buf), "до конца: %02d:%02d", mm, ss);
            r.uiText(px + pw * 0.5f, py + 68.f, 20, tleft < 30.f ? COL_RED : COL_ACCENT, buf, 1);
        }
    }

    // ---- fps и кнопка паузы ----
    Vec2 pp = pauseBtnPos();
    r.uiRect(pp.x - 40.f, pp.y - 40.f, 80.f, 80.f, withAlpha(COL_PANEL, panelA), 40.f);
    r.uiRect(pp.x - 11.f, pp.y - 16.f, 8.f, 32.f, COL_WHITE, 2.f);
    r.uiRect(pp.x + 3.f, pp.y - 16.f, 8.f, 32.f, COL_WHITE, 2.f);
    if (settings.showFps > 0.5f) {
        std::snprintf(buf, sizeof(buf), "%.0f FPS", fps);
        r.uiText(pp.x - 54.f, pp.y - 12.f, 19, withAlpha(COL_WHITE, 170), buf, 2);
    }

    if (playing) {
        // ---- джойстик ----
        if (joyActive) {
            float R = JOY_R * settings.joySize;
            float bx = joyOrigin.x, by = joyOrigin.y;
            r.uiRect(bx - R, by - R, R * 2.f, R * 2.f, RGBA(255, 255, 255, 26), R);
            r.uiRect(bx - R + 6.f, by - R + 6.f, R * 2.f - 12.f, R * 2.f - 12.f, RGBA(12, 15, 22, 70), R - 6.f);
            float kx = bx + joy.x * R * 0.72f, ky = by + joy.y * R * 0.72f;
            float js = R / JOY_R;
            r.uiRect(kx - 42.f * js, ky - 42.f * js, 84.f * js, 84.f * js, RGBA(255, 255, 255, 60), 42.f * js);
            r.uiRect(kx - 30.f * js, ky - 30.f * js, 60.f * js, 60.f * js, withAlpha(COL_ACCENT, 235), 30.f * js);
        }

        // ---- кнопка «ОГОНЬ» (размер регулируется настройкой) ----
        Vec2 fp = fireBtnPos();
        bool fireDown = fireTouch >= 0;
        float fs = settings.fireBtnSize;
        int fireA = (int)clampf(170.f * settings.panelAlpha / 0.85f, 90.f, 235.f);
        r.uiRect(fp.x - 88.f * fs, fp.y - 88.f * fs, 176.f * fs, 176.f * fs, fireDown ? withAlpha(COL_ACCENT, 150) : RGBA(255, 255, 255, 26), 88.f * fs);
        r.uiRect(fp.x - 74.f * fs, fp.y - 74.f * fs, 148.f * fs, 148.f * fs, fireDown ? COL_ACCENT : RGBA(16, 20, 30, fireA), 74.f * fs);
        r.uiText(fp.x, fp.y - 14.f, 25, fireDown ? RGBA(24, 14, 6) : COL_WHITE, "ОГОНЬ", 1);

        // ---- кнопка «ПРЫЖОК» ----
        Vec2 jp = jumpBtnPos();
        bool jumpDown = jumpTouch >= 0;
        r.uiRect(jp.x - 62.f, jp.y - 62.f, 124.f, 124.f, jumpDown ? withAlpha(COL_ACCENT2, 150) : RGBA(255, 255, 255, 26), 62.f);
        r.uiRect(jp.x - 52.f, jp.y - 52.f, 104.f, 104.f, jumpDown ? COL_ACCENT2 : RGBA(16, 20, 30, 190), 52.f);
        r.uiText(jp.x, jp.y - 11.f, 22, jumpDown ? RGBA(8, 20, 28) : COL_WHITE, "ВВЕРХ", 1);

        // ---- панель инструментов ----
        for (int i = 0; i < 4; i++) {
            Rect rc = toolPill(i);
            bool sel = (i == curTool);
            r.uiRect(rc.x, rc.y + 4.f, rc.w, rc.h, RGBA(0, 0, 0, 80), 16.f);
            r.uiRect(rc.x, rc.y, rc.w, rc.h, sel ? COL_ACCENT : RGBA(16, 20, 30, 200), 16.f);
            r.uiText(rc.x + rc.w * 0.5f, rc.y + rc.h * 0.5f - 15.f, 25, sel ? RGBA(22, 12, 4) : COL_WHITE, kToolNames[i], 1);
            // полоска перезарядки (длительность с учётом «Скорости перезарядки»)
            if (sel && cooldown > 0 && curTool != 3) {
                float cd = toolCooldown(curTool);
                float k = clampf(cooldown / cd, 0.f, 1.f);
                r.uiRect(rc.x + 12.f, rc.y + rc.h - 9.f, (rc.w - 24.f) * (1.f - k), 4.f, RGBA(22, 12, 4, 200), 2.f);
            }
        }

        // ---- всплывающие очки ----
        if (popupT > 0 && settings.popups > 0.5f) {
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
        if (hintT > 0 && settings.showHints > 0.5f) {
            float a = clampf(hintT / 2.f, 0.f, 1.f);
            const char* hint = mode == 2
                ? "Песочница: разрушай что угодно · Слева — движение · Справа — обзор · «ОГОНЬ» — инструмент"
                : "Слева — движение · Справа — обзор · Тап справа или «ОГОНЬ» — применить инструмент";
            const float hs = mode == 2 ? 20.f : 22.f;
            float tw = r.textWidth(hint, hs);
            r.uiRect(W * 0.5f - tw * 0.5f - 24.f, H - 250.f, tw + 48.f, 44.f, withAlpha(RGBA(10, 13, 20, 190), (int)(170 * a)), 14.f);
            r.uiText(W * 0.5f, H - 240.f, hs, withAlpha(COL_WHITE, (int)(235 * a)), hint, 1);
        }
    }
}

void GameBase::drawPause() {
    const int W = r.designW, H = r.designH;
    r.uiRect(0, 0, (float)W, (float)H, RGBA(4, 6, 10, 170));
    float cx = W * 0.5f, px = cx - 310.f, py = 90.f, pw = 620.f;
    int n = pauseCount();
    float ph = 196.f + (n - 1) * 84.f + 70.f + 30.f - py;
    r.uiRect(px, py, pw, ph, COL_PANEL, 26.f);
    r.uiRect(px, py, pw, 8.f, mode == 2 ? COL_ACCENT2 : COL_ACCENT, 4.f);
    r.uiText(cx, py + 28.f, 48, COL_WHITE, "ПАУЗА", 1);
    if (mode == 2) {
        drawButton(pauseRect(0), "ПРОДОЛЖИТЬ", COL_ACCENT, RGBA(20, 12, 6), 32, 16);
        drawButton(pauseRect(1), "ЗАНОВО", RGBA(30, 38, 54), COL_WHITE, 30, 16);
        drawButton(pauseRect(2), "СБРОС МИРА", COL_ACCENT2, RGBA(8, 20, 28), 30, 16);
        drawButton(pauseRect(3), "НАСТРОЙКИ", RGBA(30, 38, 54), COL_WHITE, 30, 16);
        drawButton(pauseRect(4), "В МЕНЮ", RGBA(24, 30, 42), COL_DIM, 28, 16);
    } else {
        drawButton(pauseRect(0), "ПРОДОЛЖИТЬ", COL_ACCENT, RGBA(20, 12, 6), 32, 16);
        drawButton(pauseRect(1), "ЗАНОВО", RGBA(30, 38, 54), COL_WHITE, 30, 16);
        drawButton(pauseRect(2), "НАСТРОЙКИ", RGBA(30, 38, 54), COL_WHITE, 30, 16);
        drawButton(pauseRect(3), "В МЕНЮ", RGBA(24, 30, 42), COL_DIM, 28, 16);
    }
    (void)H;
}

void GameBase::drawResult() {
    const int W = r.designW, H = r.designH;
    r.uiRect(0, 0, (float)W, (float)H, RGBA(4, 6, 10, 180));
    float cx = W * 0.5f, px = cx - 390.f, py = 170.f, pw = 780.f, ph = 480.f;
    r.uiRect(px, py, pw, ph, COL_PANEL, 28.f);
    const bool sandbox = (mode == 2);
    uint32_t accent = sandbox ? COL_ACCENT2 : (resultWin ? COL_GREEN : COL_RED);
    r.uiRect(px, py, pw, 8.f, accent, 4.f);
    const char* title = sandbox ? "СВОБОДНАЯ ИГРА" : (resultWin ? "ЦЕЛЬ УНИЧТОЖЕНА!" : "ВРЕМЯ ВЫШЛО");
    r.uiText(cx, py + 34.f, sandbox ? 50.f : 56.f, sandbox ? COL_ACCENT2 : accent, title, 1);
    r.uiText(cx, py + 112.f, 24, COL_DIM, sandbox ? "Песочница · время вышло" : "Операция «Ликвидация»", 1);

    char buf[64];
    if (settings.resultDetails > 0.5f) {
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
    } else {
        // краткий итог: только счёт крупно
        r.uiText(cx, py + 176.f, 20, COL_DIM, "ИТОГОВЫЙ СЧЁТ", 1);
        std::snprintf(buf, sizeof(buf), "%d", finalScore);
        r.uiText(cx, py + 206.f, 72, COL_ACCENT, buf, 1);
    }
    drawButton(resultRect(0), "ЕЩЁ РАЗ", COL_ACCENT, RGBA(20, 12, 6), 30, 16);
    drawButton(resultRect(1), "В МЕНЮ", RGBA(30, 38, 54), COL_WHITE, 28, 16);
    (void)H;
}
