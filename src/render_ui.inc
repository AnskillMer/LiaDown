
// ============================ шрифт и UI ============================
bool Renderer::loadFont(const std::vector<uint8_t>& data) {
    if (data.size() < 28 || std::memcmp(data.data(), "LDF1", 4) != 0) return false;
    const uint8_t* p = data.data();
    size_t off = 4;
    auto rd32 = [&]() { uint32_t v; std::memcpy(&v, p + off, 4); off += 4; return v; };
    auto rd16 = [&]() { int16_t v; std::memcpy(&v, p + off, 2); off += 2; return v; };
    auto rdf = [&]() { float v; std::memcpy(&v, p + off, 4); off += 4; return v; };
    fontAtlasW = (int)rd32(); fontAtlasH = (int)rd32();
    uint32_t count = rd32();
    fontPx = (int)rd32();
    fontLineH = rdf(); fontAscent = rdf();
    glyphs.clear();
    for (uint32_t i = 0; i < count && off + 28 <= data.size(); i++) {
        Glyph g;
        g.cp = rd32(); g.x = rd16(); g.y = rd16(); g.w = rd16(); g.h = rd16();
        g.adv = rdf(); g.ox = rdf(); g.oy = rdf();
        glyphs.push_back(g);
    }
    size_t need = (size_t)fontAtlasW * fontAtlasH;
    if (off + need > data.size()) return false;
    if (!impl->fontTex) {
        glGenTextures(1, &impl->fontTex);
        glBindTexture(GL_TEXTURE_2D, impl->fontTex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glBindTexture(GL_TEXTURE_2D, impl->fontTex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, fontAtlasW, fontAtlasH, 0, GL_RED, GL_UNSIGNED_BYTE, p + off);
    LOGI("Renderer: шрифт загружен, глифов=%d, атлас %dx%d, px=%d", (int)glyphs.size(), fontAtlasW, fontAtlasH, fontPx);
    return true;
}

const Renderer::Glyph* Renderer::findGlyph(uint32_t cp) const {
    // глифы отсортированы по коду
    size_t lo = 0, hi = glyphs.size();
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (glyphs[mid].cp < cp) lo = mid + 1;
        else hi = mid;
    }
    if (lo < glyphs.size() && glyphs[lo].cp == cp) return &glyphs[lo];
    return nullptr;
}

struct UiBatch {
    std::vector<UiVert> v;
    std::vector<uint32_t> i;
};
static UiBatch gUi;

void Renderer::beginUI(int dw, int dh) {
    designW = dw; designH = dh;
    gUi.v.clear();
    gUi.i.clear();
}

void Renderer::uiRect(float x, float y, float w, float h, uint32_t rgba, float radius) {
    if (gUi.v.size() + 4 > 60000) return;
    float hw = w * 0.5f, hh = h * 0.5f, cx = x + hw, cy = y + hh;
    uint8_t r = (rgba >> 24) & 255, g = (rgba >> 16) & 255, b = (rgba >> 8) & 255, a = rgba & 255;
    UiVert v;
    v.r = r; v.g = g; v.b = b; v.a = a;
    v.mode = 0.f; v.p0 = radius; v.hw = hw; v.hh = hh;
    const float lx[4] = {-hw, hw, hw, -hw};
    const float ly[4] = {-hh, -hh, hh, hh};
    uint32_t base = (uint32_t)gUi.v.size();
    for (int k = 0; k < 4; k++) {
        UiVert q = v;
        q.x = cx + lx[k]; q.y = cy + ly[k];
        q.u = lx[k]; q.vv = ly[k];
        gUi.v.push_back(q);
    }
    uint32_t idx[6] = {base, base + 1, base + 2, base, base + 2, base + 3};
    gUi.i.insert(gUi.i.end(), idx, idx + 6);
}

void Renderer::uiRectGrad(float x, float y, float w, float h, uint32_t top, uint32_t bottom) {
    if (gUi.v.size() + 4 > 60000) return;
    float hw = w * 0.5f, hh = h * 0.5f, cx = x + hw, cy = y + hh;
    auto mk = [&](float px, float py, float lx, float ly, uint32_t c) {
        UiVert q;
        q.x = px; q.y = py; q.u = lx; q.vv = ly;
        q.r = (c >> 24) & 255; q.g = (c >> 16) & 255; q.b = (c >> 8) & 255; q.a = c & 255;
        q.mode = 0.f; q.p0 = 0.f; q.hw = hw; q.hh = hh;
        gUi.v.push_back(q);
    };
    uint32_t base = (uint32_t)gUi.v.size();
    mk(x, y, -hw, -hh, top);
    mk(x + w, y, hw, -hh, top);
    mk(x + w, y + h, hw, hh, bottom);
    mk(x, y + h, -hw, hh, bottom);
    uint32_t idx[6] = {base, base + 1, base + 2, base, base + 2, base + 3};
    gUi.i.insert(gUi.i.end(), idx, idx + 6);
}

// Горизонтальный градиент: left — цвет у левого края, right — у правого.
void Renderer::uiRectGradH(float x, float y, float w, float h, uint32_t left, uint32_t right) {
    if (gUi.v.size() + 4 > 60000) return;
    float hw = w * 0.5f, hh = h * 0.5f;
    auto mk = [&](float px, float py, float lx, float ly, uint32_t c) {
        UiVert q;
        q.x = px; q.y = py; q.u = lx; q.vv = ly;
        q.r = (c >> 24) & 255; q.g = (c >> 16) & 255; q.b = (c >> 8) & 255; q.a = c & 255;
        q.mode = 0.f; q.p0 = 0.f; q.hw = hw; q.hh = hh;
        gUi.v.push_back(q);
    };
    uint32_t base = (uint32_t)gUi.v.size();
    mk(x, y, -hw, -hh, left);
    mk(x + w, y, hw, -hh, right);
    mk(x + w, y + h, hw, hh, right);
    mk(x, y + h, -hw, hh, left);
    uint32_t idx[6] = {base, base + 1, base + 2, base, base + 2, base + 3};
    gUi.i.insert(gUi.i.end(), idx, idx + 6);
}

static uint32_t utf8Next(const char*& s) {
    const unsigned char* p = (const unsigned char*)s;
    uint32_t cp;
    if (p[0] < 0x80) { cp = p[0]; s += 1; }
    else if ((p[0] & 0xE0) == 0xC0 && p[1]) { cp = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F); s += 2; }
    else if ((p[0] & 0xF0) == 0xE0 && p[1] && p[2]) { cp = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); s += 3; }
    else if ((p[0] & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) {
        cp = ((p[0] & 0x07) << 18) | ((p[1] & 0x3F) << 12) | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F); s += 4;
    } else { cp = '?'; s += 1; }
    return cp;
}

float Renderer::textWidth(const char* text, float size) const {
    float s = size / (float)fontPx, w = 0;
    const char* p = text;
    while (*p) {
        uint32_t cp = utf8Next(p);
        const Glyph* g = findGlyph(cp);
        if (g) w += g->adv * s;
        else w += fontPx * 0.3f * s;
    }
    return w;
}

void Renderer::uiText(float x, float y, float size, uint32_t rgba, const char* text, int align) {
    if (gUi.v.size() + 4 > 58000) return;
    const float s = size / (float)fontPx;
    float pen = x;
    if (align == 1) pen = x - textWidth(text, size) * 0.5f;
    else if (align == 2) pen = x - textWidth(text, size);
    const float invW = 1.f / (float)fontAtlasW, invH = 1.f / (float)fontAtlasH;
    const char* p = text;
    while (*p) {
        uint32_t cp = utf8Next(p);
        const Glyph* g = findGlyph(cp);
        if (!g) { pen += fontPx * 0.3f * s; continue; }
        if (g->w > 0 && g->h > 0) {
            float gx = pen + g->ox * s, gy = y + g->oy * s;
            float gw = g->w * s, gh = g->h * s;
            float u0 = g->x * invW, v0 = g->y * invH, u1 = (g->x + g->w) * invW, v1 = (g->y + g->h) * invH;
            uint32_t base = (uint32_t)gUi.v.size();
            UiVert q;
            q.r = (rgba >> 24) & 255; q.g = (rgba >> 16) & 255; q.b = (rgba >> 8) & 255; q.a = rgba & 255;
            q.mode = 1.f; q.p0 = 0.f; q.hw = 0.f; q.hh = 0.f;
            q.x = gx; q.y = gy; q.u = u0; q.vv = v0; gUi.v.push_back(q);
            q.x = gx + gw; q.y = gy; q.u = u1; q.vv = v0; gUi.v.push_back(q);
            q.x = gx + gw; q.y = gy + gh; q.u = u1; q.vv = v1; gUi.v.push_back(q);
            q.x = gx; q.y = gy + gh; q.u = u0; q.vv = v1; gUi.v.push_back(q);
            uint32_t idx[6] = {base, base + 1, base + 2, base, base + 2, base + 3};
            gUi.i.insert(gUi.i.end(), idx, idx + 6);
        }
        pen += g->adv * s;
    }
}

void Renderer::uiFlush() {
    Impl& I = *impl;
    if (gUi.v.empty() || !I.uiProg) return;
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glUseProgram(I.uiProg);
    glUniform2f(I.uScreen, (float)designW, (float)designH);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, I.fontTex);
    glUniform1i(I.uTex, 0);
    glBindVertexArray(I.uiVao);
    glBindBuffer(GL_ARRAY_BUFFER, I.uiVbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(gUi.v.size() * sizeof(UiVert)), gUi.v.data(), GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, I.uiIbo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(gUi.i.size() * 4), gUi.i.data(), GL_DYNAMIC_DRAW);
    glDrawElements(GL_TRIANGLES, (GLsizei)gUi.i.size(), GL_UNSIGNED_INT, nullptr);
    lastDrawCalls++;
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    gUi.v.clear();
    gUi.i.clear();
}
