
// ------------------------------- кнопки и отрисовка UI -------------------------------
GameBase::Rect GameBase::menuRect(int i) const {
    const float x = 104.f;
    switch (i) {
        case 0: return Rect{x, 286.f, 520.f, 88.f};  // песочница
        case 1: return Rect{x, 386.f, 520.f, 88.f};  // миссия
        case 2: return Rect{x, 486.f, 430.f, 68.f};  // настройки
        default: return Rect{x, 566.f, 300.f, 58.f}; // выход
    }
}
int GameBase::pauseCount() const { return mode == 2 ? 5 : 4; }
GameBase::Rect GameBase::pauseRect(int i) const {
    float cx = r.designW * 0.5f;
    return Rect{cx - 250.f, 196.f + i * 84.f, 500.f, 70.f};
}
GameBase::Rect GameBase::resultRect(int i) const {
    float cx = r.designW * 0.5f;
    return Rect{cx - 250.f + i * 270.f, 548.f, 230.f, 72.f};
}

// ------------------------- геометрия экрана настроек -------------------------
// Панель 960×636 по центру: заголовок, 6 вкладок-разделов, список из 7 строк
// (у каждой название, «–» / значение / «+»), полоса прокрутки и нижний ряд кнопок.
GameBase::Rect GameBase::setPanel() const {
    const float pw = 960.f, ph = 636.f;
    return Rect{r.designW * 0.5f - pw * 0.5f, (r.designH - ph) * 0.5f, pw, ph};
}
GameBase::Rect GameBase::setTabRect(int i) const {
    Rect P = setPanel();
    const float gap = 8.f, tw = (P.w - 64.f - gap * 5.f) / 6.f;
    return Rect{P.x + 32.f + i * (tw + gap), P.y + 86.f, tw, 46.f};
}
GameBase::Rect GameBase::setListRect() const {
    Rect P = setPanel();
    return Rect{P.x + 20.f, P.y + 148.f, P.w - 40.f, SET_VISIBLE * SET_ROW_H};
}
GameBase::Rect GameBase::setRowRect(int slot) const {
    Rect P = setPanel();
    return Rect{P.x + 28.f, P.y + 148.f + slot * SET_ROW_H, P.w - 76.f, 52.f};
}
GameBase::Rect GameBase::setPlusRect(int slot) const {
    Rect rr = setRowRect(slot);
    return Rect{rr.x + rr.w - 56.f, rr.y + 4.f, 48.f, 44.f};
}
GameBase::Rect GameBase::setValueRect(int slot) const {
    Rect pr = setPlusRect(slot);
    return Rect{pr.x - 6.f - 250.f, pr.y, 250.f, 44.f};
}
GameBase::Rect GameBase::setMinusRect(int slot) const {
    Rect vr = setValueRect(slot);
    return Rect{vr.x - 6.f - 48.f, vr.y, 48.f, 44.f};
}
GameBase::Rect GameBase::setScrollUpRect() const {
    Rect P = setPanel();
    return Rect{P.x + P.w - 32.f - 260.f - 140.f, P.y + 580.f, 60.f, 46.f};
}
GameBase::Rect GameBase::setScrollDownRect() const {
    Rect P = setPanel();
    return Rect{P.x + P.w - 32.f - 260.f - 72.f, P.y + 580.f, 60.f, 46.f};
}
GameBase::Rect GameBase::setResetRect() const {
    Rect P = setPanel();
    return Rect{P.x + 32.f, P.y + 580.f, 230.f, 46.f};
}
GameBase::Rect GameBase::setCloseRect() const {
    Rect P = setPanel();
    return Rect{P.x + P.w - 32.f - 260.f, P.y + 580.f, 260.f, 46.f};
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
        for (int i = 0; i < cfg::S_COUNT; i++) add(B_TAB0 + i, setTabRect(i));
        int b, e; cfg::sectionRange(setTab, b, e);
        int n = e - b;
        int row = std::max(0, std::min(std::max(0, n - SET_VISIBLE), (int)std::lround(setScroll)));
        for (int slot = 0; slot < SET_VISIBLE; slot++) {
            int li = row + slot;
            if (li >= n) break;
            int idx = b + li;
            const cfg::ParamDef& d = cfg::kParams[idx];
            if (d.type == cfg::PT_BOOL || d.type == cfg::PT_ENUM) {
                // переключатель: вся строка значения — одна кнопка «плюс»
                add(B_PARAM_BASE + idx * 2 + 1, setValueRect(slot));
            } else {
                add(B_PARAM_BASE + idx * 2 + 0, setMinusRect(slot));
                add(B_PARAM_BASE + idx * 2 + 1, setPlusRect(slot));
            }
        }
        add(B_SET_UP, setScrollUpRect()); add(B_SET_DOWN, setScrollDownRect());
        add(B_SET_RESET, setResetRect()); add(B_SET_CLOSE, setCloseRect());
        return;
    }
    if (state == ST_MENU) {
        add(B_PLAY, menuRect(0)); add(B_MISSION, menuRect(1)); add(B_SETTINGS, menuRect(2)); add(B_EXIT, menuRect(3));
    } else if (state == ST_PLAY) {
        Vec2 fp = fireBtnPos(), jp = jumpBtnPos(), pp = pauseBtnPos();
        float fr = 92.f * settings.fireBtnSize;
        add(B_FIRE, Rect{fp.x - fr, fp.y - fr, fr * 2.f, fr * 2.f}, true);
        add(B_JUMP, Rect{jp.x - 66.f, jp.y - 66.f, 132.f, 132.f}, true);
        add(B_PAUSE, Rect{pp.x - 40.f, pp.y - 40.f, 80.f, 80.f}, true);
        for (int i = 0; i < 4; i++) add(B_TOOL0 + i, toolPill(i));
    } else if (state == ST_PAUSE) {
        int n = pauseCount();
        for (int i = 0; i < n; i++) {
            int id;
            if (mode == 2) id = (i == 0) ? B_RESUME : (i == 1 ? B_RESTART : (i == 2 ? B_SB_RESET : (i == 3 ? B_SETTINGS : B_TOMENU)));
            else id = (i == 0) ? B_RESUME : (i == 1 ? B_RESTART : (i == 2 ? B_SETTINGS : B_TOMENU));
            add(id, pauseRect(i));
        }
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

    // основной режим — песочница; миссия с таймером и целями — отдельной кнопкой
    drawButton(menuRect(0), "ПЕСОЧНИЦА", COL_ACCENT, RGBA(20, 12, 6), 38, 16);
    r.uiText(menuRect(0).x + menuRect(0).w - 22.f, menuRect(0).y + 60.f, 17, RGBA(20, 12, 6), "без таймера и целей", 2);
    drawButton(menuRect(1), "МИССИЯ: ЛИКВИДАЦИЯ", RGBA(28, 36, 52), COL_WHITE, 34, 16);
    r.uiRect(menuRect(1).x, menuRect(1).y, 6, menuRect(1).h, COL_ACCENT2, 3);
    r.uiText(menuRect(1).x + menuRect(1).w - 22.f, menuRect(1).y + 62.f, 17, COL_DIM, "3 цели · таймер", 2);
    drawButton(menuRect(2), "НАСТРОЙКИ", RGBA(28, 34, 46), COL_WHITE, 28, 14);
    r.uiText(menuRect(2).x + menuRect(2).w + 18.f, menuRect(2).y + 22.f, 18, COL_DIM, "86 параметров в 6 разделах");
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
