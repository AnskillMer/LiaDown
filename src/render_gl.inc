
// ============================ вспомогательное ============================
static GLuint compileShader(GLenum type, const char* src, const char* name) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char buf[2048];
        glGetShaderInfoLog(s, sizeof(buf), nullptr, buf);
        LOGI("shader compile error [%s]: %s", name, buf);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static GLuint linkProgram(const char* vs, const char* fs, const char* name) {
    GLuint v = compileShader(GL_VERTEX_SHADER, vs, name);
    GLuint f = compileShader(GL_FRAGMENT_SHADER, fs, name);
    if (!v || !f) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char buf[2048];
        glGetProgramInfoLog(p, sizeof(buf), nullptr, buf);
        LOGI("program link error [%s]: %s", name, buf);
        glDeleteProgram(p);
        p = 0;
    }
    glDeleteShader(v);
    glDeleteShader(f);
    return p;
}

static const int MAX_SHARED_QUADS = 20480;
static const int MAX_PARTICLES = 2400;

// ============================ Impl ============================
struct Renderer::Impl {
    GLuint chunkProg = 0, depthProg = 0, skyProg = 0, partProg = 0, modelProg = 0, uiProg = 0;
    int cVP = -1, cOrigin = -1, cCamPos = -1, cSunDir = -1, cSunColor = -1, cSkyAmb = -1, cGndAmb = -1,
        cFogColor = -1, cFogDens = -1, cAlpha = -1, cLightVP = -1, cShadow = -1, cShadowTexel = -1, cShadowOn = -1;
    int cShadowSoft = -1, cAoStr = -1, cEmis = -1, cSpec = -1, cPost = -1, cGamma = -1;
    int dLightVP = -1, dOrigin = -1;
    int sInvVP = -1, sCamPos = -1, sSunDir = -1, sTime = -1, sFogColor = -1, sZenith = -1;
    int sClouds = -1, sCloudOct = -1, sPost = -1, sGamma = -1;
    int pVP = -1, pCamPos = -1, pSunDir = -1, pSunColor = -1, pSkyAmb = -1, pGndAmb = -1, pFogColor = -1,
        pFogDens = -1, pLightVP = -1, pShadow = -1, pShadowTexel = -1, pShadowOn = -1;
    int pShadowSoft = -1, pEmis = -1, pPost = -1, pGamma = -1;
    int mVP = -1, mModel = -1, mCamPos = -1, mSunDir = -1, mSunColor = -1, mSkyAmb = -1, mGndAmb = -1,
        mFogColor = -1, mFogDens = -1, mLightVP = -1, mShadow = -1, mShadowTexel = -1, mShadowOn = -1, mDim = -1, mAmbScale = -1;
    int mSpec = -1, mShadowSoft = -1, mPost = -1, mGamma = -1;
    int uScreen = -1, uTex = -1;

    // постобработка последнего renderScene (для моделей вида от первого лица)
    float post[4] = {1.05f, 1.0f, 1.05f, 1.08f};
    float gamma = 2.2f;
    float curShadowSoft = 1.2f;

    GLuint quadIbo = 0;
    GLuint emptyVao = 0;
    GLuint skyVao = 0;

    GLuint shadowFbo = 0, shadowTex = 0;
    bool shadowDirty = true;
    Mat4 lightVP;
    int lightVPForSize = -1;

    // частицы
    GLuint partVao = 0, partVbo = 0, cubeVbo = 0, cubeIbo = 0;
    int partCap = 0;
    std::vector<float> partData;

    // UI
    GLuint fontTex = 0, uiVao = 0, uiVbo = 0, uiIbo = 0;
    int uiCapV = 0, uiCapI = 0;

    // окружение
    Vec3 sunDir;
    Vec3 fogColorLin;
};

Renderer::Renderer() { impl = new Impl(); }
Renderer::~Renderer() { delete impl; }

static Vec3 normalized3(float x, float y, float z) { return normalize(Vec3(x, y, z)); }

bool Renderer::init() {
    Impl& I = *impl;
    I.chunkProg = linkProgram(kChunkVS, kChunkFS, "chunk");
    I.depthProg = linkProgram(kDepthVS, kDepthFS, "depth");
    I.skyProg = linkProgram(kSkyVS, kSkyFS, "sky");
    I.partProg = linkProgram(kPartVS, kPartFS, "particles");
    I.modelProg = linkProgram(kModelVS, kModelFS, "model");
    I.uiProg = linkProgram(kUiVS, kUiFS, "ui");
    if (!I.chunkProg || !I.depthProg || !I.skyProg || !I.partProg || !I.modelProg || !I.uiProg) {
        LOGI("Renderer: не удалось скомпилировать шейдеры");
        return false;
    }
    auto U = [](GLuint p, const char* n) { return glGetUniformLocation(p, n); };
    I.cVP = U(I.chunkProg, "uViewProj"); I.cOrigin = U(I.chunkProg, "uOrigin"); I.cCamPos = U(I.chunkProg, "uCamPos");
    I.cSunDir = U(I.chunkProg, "uSunDir"); I.cSunColor = U(I.chunkProg, "uSunColor"); I.cSkyAmb = U(I.chunkProg, "uSkyAmb");
    I.cGndAmb = U(I.chunkProg, "uGndAmb"); I.cFogColor = U(I.chunkProg, "uFogColor"); I.cFogDens = U(I.chunkProg, "uFogDensity");
    I.cAlpha = U(I.chunkProg, "uAlpha"); I.cLightVP = U(I.chunkProg, "uLightVP"); I.cShadow = U(I.chunkProg, "uShadow");
    I.cShadowTexel = U(I.chunkProg, "uShadowTexel"); I.cShadowOn = U(I.chunkProg, "uShadowOn");
    I.cShadowSoft = U(I.chunkProg, "uShadowSoft"); I.cAoStr = U(I.chunkProg, "uAoStr"); I.cEmis = U(I.chunkProg, "uEmis");
    I.cSpec = U(I.chunkProg, "uSpec"); I.cPost = U(I.chunkProg, "uPost"); I.cGamma = U(I.chunkProg, "uGamma");
    I.dLightVP = U(I.depthProg, "uLightVP"); I.dOrigin = U(I.depthProg, "uOrigin");
    I.sInvVP = U(I.skyProg, "uInvViewProj"); I.sCamPos = U(I.skyProg, "uCamPos"); I.sSunDir = U(I.skyProg, "uSunDir");
    I.sTime = U(I.skyProg, "uTime"); I.sFogColor = U(I.skyProg, "uFogColor"); I.sZenith = U(I.skyProg, "uZenith");
    I.sClouds = U(I.skyProg, "uClouds"); I.sCloudOct = U(I.skyProg, "uCloudOct");
    I.sPost = U(I.skyProg, "uPost"); I.sGamma = U(I.skyProg, "uGamma");
    I.pVP = U(I.partProg, "uViewProj"); I.pCamPos = U(I.partProg, "uCamPos"); I.pSunDir = U(I.partProg, "uSunDir");
    I.pSunColor = U(I.partProg, "uSunColor"); I.pSkyAmb = U(I.partProg, "uSkyAmb"); I.pGndAmb = U(I.partProg, "uGndAmb");
    I.pFogColor = U(I.partProg, "uFogColor"); I.pFogDens = U(I.partProg, "uFogDensity"); I.pLightVP = U(I.partProg, "uLightVP");
    I.pShadow = U(I.partProg, "uShadow"); I.pShadowTexel = U(I.partProg, "uShadowTexel"); I.pShadowOn = U(I.partProg, "uShadowOn");
    I.pShadowSoft = U(I.partProg, "uShadowSoft"); I.pEmis = U(I.partProg, "uEmis"); I.pPost = U(I.partProg, "uPost"); I.pGamma = U(I.partProg, "uGamma");
    I.mVP = U(I.modelProg, "uMVP"); I.mModel = U(I.modelProg, "uModel"); I.mCamPos = U(I.modelProg, "uCamPos");
    I.mSunDir = U(I.modelProg, "uSunDir"); I.mSunColor = U(I.modelProg, "uSunColor"); I.mSkyAmb = U(I.modelProg, "uSkyAmb");
    I.mGndAmb = U(I.modelProg, "uGndAmb"); I.mFogColor = U(I.modelProg, "uFogColor"); I.mFogDens = U(I.modelProg, "uFogDensity");
    I.mLightVP = U(I.modelProg, "uLightVP"); I.mShadow = U(I.modelProg, "uShadow"); I.mShadowTexel = U(I.modelProg, "uShadowTexel");
    I.mShadowOn = U(I.modelProg, "uShadowOn"); I.mDim = U(I.modelProg, "uDim"); I.mAmbScale = U(I.modelProg, "uAmbScale");
    I.mSpec = U(I.modelProg, "uSpec"); I.mShadowSoft = U(I.modelProg, "uShadowSoft"); I.mPost = U(I.modelProg, "uPost"); I.mGamma = U(I.modelProg, "uGamma");
    I.uScreen = U(I.uiProg, "uScreen"); I.uTex = U(I.uiProg, "uTex");

    // общий индексный буфер для квадов
    {
        std::vector<uint32_t> idx(MAX_SHARED_QUADS * 6);
        for (int q = 0; q < MAX_SHARED_QUADS; q++) {
            uint32_t b = q * 4;
            idx[q * 6 + 0] = b; idx[q * 6 + 1] = b + 1; idx[q * 6 + 2] = b + 2;
            idx[q * 6 + 3] = b; idx[q * 6 + 4] = b + 2; idx[q * 6 + 5] = b + 3;
        }
        glGenBuffers(1, &I.quadIbo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, I.quadIbo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * 4, idx.data(), GL_STATIC_DRAW);
    }
    glGenVertexArrays(1, &I.emptyVao);
    glGenVertexArrays(1, &I.skyVao);

    // частицы: куб
    {
        const float P = 0.5f;
        float cube[] = {
            // +X
            P,-P,-P, 1,0,0,  P,P,-P, 1,0,0,  P,P,P, 1,0,0,  P,-P,P, 1,0,0,
            // -X
            -P,-P,P, -1,0,0,  -P,P,P, -1,0,0,  -P,P,-P, -1,0,0,  -P,-P,-P, -1,0,0,
            // +Y
            -P,P,-P, 0,1,0,  -P,P,P, 0,1,0,  P,P,P, 0,1,0,  P,P,-P, 0,1,0,
            // -Y
            -P,-P,P, 0,-1,0,  -P,-P,-P, 0,-1,0,  P,-P,-P, 0,-1,0,  P,-P,P, 0,-1,0,
            // +Z
            -P,-P,P, 0,0,1,  P,-P,P, 0,0,1,  P,P,P, 0,0,1,  -P,P,P, 0,0,1,
            // -Z
            P,-P,-P, 0,0,-1,  -P,-P,-P, 0,0,-1,  -P,P,-P, 0,0,-1,  P,P,-P, 0,0,-1,
        };
        uint16_t ci[36];
        for (int f = 0; f < 6; f++) {
            uint16_t b = f * 4;
            ci[f * 6 + 0] = b; ci[f * 6 + 1] = b + 1; ci[f * 6 + 2] = b + 2;
            ci[f * 6 + 3] = b; ci[f * 6 + 4] = b + 2; ci[f * 6 + 5] = b + 3;
        }
        glGenBuffers(1, &I.cubeVbo);
        glBindBuffer(GL_ARRAY_BUFFER, I.cubeVbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(cube), cube, GL_STATIC_DRAW);
        glGenBuffers(1, &I.cubeIbo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, I.cubeIbo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(ci), ci, GL_STATIC_DRAW);

        glGenVertexArrays(1, &I.partVao);
        glBindVertexArray(I.partVao);
        glBindBuffer(GL_ARRAY_BUFFER, I.cubeVbo);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, (void*)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 24, (void*)12);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, I.cubeIbo);
        glGenBuffers(1, &I.partVbo);
        glBindBuffer(GL_ARRAY_BUFFER, I.partVbo);
        I.partCap = MAX_PARTICLES;
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)I.partCap * 13 * 4, nullptr, GL_DYNAMIC_DRAW);
        const int stride = 13 * 4;
        glEnableVertexAttribArray(2); glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, stride, (void*)0); glVertexAttribDivisor(2, 1);
        glEnableVertexAttribArray(3); glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, stride, (void*)(3 * 4)); glVertexAttribDivisor(3, 1);
        glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, stride, (void*)(4 * 4)); glVertexAttribDivisor(4, 1);
        glEnableVertexAttribArray(5); glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, stride, (void*)(8 * 4)); glVertexAttribDivisor(5, 1);
        glEnableVertexAttribArray(6); glVertexAttribPointer(6, 1, GL_FLOAT, GL_FALSE, stride, (void*)(12 * 4)); glVertexAttribDivisor(6, 1);
        glBindVertexArray(0);
    }

    // UI
    {
        glGenVertexArrays(1, &I.uiVao);
        glBindVertexArray(I.uiVao);
        glGenBuffers(1, &I.uiVbo);
        glGenBuffers(1, &I.uiIbo);
        I.uiCapV = 4096; I.uiCapI = 8192;
        glBindBuffer(GL_ARRAY_BUFFER, I.uiVbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)I.uiCapV * sizeof(UiVert), nullptr, GL_DYNAMIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, I.uiIbo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)I.uiCapI * 4, nullptr, GL_DYNAMIC_DRAW);
        const int stride = sizeof(UiVert);
        glEnableVertexAttribArray(0); glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(UiVert, x));
        glEnableVertexAttribArray(1); glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(UiVert, u));
        glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, stride, (void*)offsetof(UiVert, r));
        glEnableVertexAttribArray(3); glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(UiVert, mode));
        glBindVertexArray(0);
    }

    I.sunDir = normalized3(0.42f, 0.80f, 0.36f);
    I.fogColorLin = Vec3(0.50f, 0.45f, 0.40f);
    I.shadowDirty = true;
    glReady = true;
    return true;
}

void Renderer::shutdown() {
    glReady = false;
}

void Renderer::resize(int w, int h, int ds) {
    screenW = std::max(1, w);
    screenH = std::max(1, h);
    designH = 720;
    designW = std::max(640, (int)std::lround(720.0 * screenW / screenH));
    (void)ds;
}

void Renderer::setShadowMapSize(int size) {
    Impl& I = *impl;
    if (size == shadowSize && (size == 0 || (I.shadowFbo != 0))) return;
    shadowSize = size;
    if (I.shadowFbo) { glDeleteFramebuffers(1, &I.shadowFbo); I.shadowFbo = 0; }
    if (I.shadowTex) { glDeleteTextures(1, &I.shadowTex); I.shadowTex = 0; }
    shadowsAvailable = size > 0;
    if (size <= 0) return;
    glGenTextures(1, &I.shadowTex);
    glBindTexture(GL_TEXTURE_2D, I.shadowTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, size, size, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &I.shadowFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, I.shadowFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, I.shadowTex, 0);
    glDrawBuffers(0, nullptr);
    glReadBuffer(GL_NONE);
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        LOGI("shadow FBO incomplete: 0x%x", status);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &I.shadowFbo); I.shadowFbo = 0;
        glDeleteTextures(1, &I.shadowTex); I.shadowTex = 0;
        shadowsAvailable = false;
        shadowSize = 0;
        return;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    // матрица света (мир статичен, солнце неподвижно)
    const Vec3 center(VOX_W * VOXEL * 0.5f, 2.4f, VOX_D * VOXEL * 0.5f);
    Vec3 eye = center + I.sunDir * 45.f;
    Mat4 lv = matLookAt(eye, center, Vec3(0, 1, 0));
    Mat4 lp = matOrtho(-17.5f, 17.5f, -17.5f, 17.5f, 10.f, 85.f);
    I.lightVP = lp * lv;
    I.shadowDirty = true;
}

void Renderer::uploadDirtyChunks(World& world) {
    Impl& I = *impl;
    if ((int)chunkGpu.size() != NCHUNKS) chunkGpu.assign(NCHUNKS, ChunkGpu());
    for (int i = 0; i < NCHUNKS; i++) {
        Chunk& c = world.chunks[i];
        if (c.dirty) continue; // CPU-меш ещё не перестроен
        ChunkGpu& g = chunkGpu[i];
        if (c.version == g.version) continue;
        auto setupVao = [&](GLuint& vao, GLuint& vbo, const std::vector<VoxVert>& v, int& quads) {
            if (v.empty()) { quads = 0; return; }
            if (!vao) {
                glGenVertexArrays(1, &vao);
                glBindVertexArray(vao);
                glGenBuffers(1, &vbo);
                glBindBuffer(GL_ARRAY_BUFFER, vbo);
                glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_SHORT, GL_FALSE, 16, (void*)0);
                glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_BYTE, GL_FALSE, 16, (void*)6);
                glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, 16, (void*)10);
                glEnableVertexAttribArray(3); glVertexAttribPointer(3, 1, GL_UNSIGNED_BYTE, GL_TRUE, 16, (void*)9);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, I.quadIbo);
                glBindVertexArray(0);
            }
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(v.size() * sizeof(VoxVert)), v.data(), GL_STATIC_DRAW);
            quads = (int)(v.size() / 4);
        };
        setupVao(g.vao, g.vbo, c.opaque, g.quads);
        setupVao(g.vaoG, g.vboG, c.glass, g.quadsG);
        g.version = c.version;
        I.shadowDirty = true;
    }
}

namespace {
struct Frustum {
    float p[6][4];
    void fromVP(const Mat4& m) {
        float r0[4] = {m.m[0], m.m[4], m.m[8], m.m[12]};
        float r1[4] = {m.m[1], m.m[5], m.m[9], m.m[13]};
        float r2[4] = {m.m[2], m.m[6], m.m[10], m.m[14]};
        float r3[4] = {m.m[3], m.m[7], m.m[11], m.m[15]};
        for (int i = 0; i < 4; i++) {
            p[0][i] = r3[i] + r0[i];
            p[1][i] = r3[i] - r0[i];
            p[2][i] = r3[i] + r1[i];
            p[3][i] = r3[i] - r1[i];
            p[4][i] = r3[i] + r2[i];
            p[5][i] = r3[i] - r2[i];
        }
    }
    bool sphere(const Vec3& c, float r) const {
        for (int i = 0; i < 6; i++) {
            float d = p[i][0] * c.x + p[i][1] * c.y + p[i][2] * c.z + p[i][3];
            if (d < -r) return false;
        }
        return true;
    }
};

Mat4 invertMat4(const Mat4& in) {
    // общий случай (метод Гаусса по строкам)
    double a[4][8];
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) a[r][c] = in.m[c * 4 + r];
        for (int c = 0; c < 4; c++) a[r][4 + c] = (r == c) ? 1.0 : 0.0;
    }
    for (int col = 0; col < 4; col++) {
        int piv = col;
        for (int r = col + 1; r < 4; r++) if (std::fabs(a[r][col]) > std::fabs(a[piv][col])) piv = r;
        if (piv != col) for (int c = 0; c < 8; c++) std::swap(a[col][c], a[piv][c]);
        double d = a[col][col];
        if (std::fabs(d) < 1e-12) return Mat4::identity();
        for (int c = 0; c < 8; c++) a[col][c] /= d;
        for (int r = 0; r < 4; r++) {
            if (r == col) continue;
            double f = a[r][col];
            if (f == 0.0) continue;
            for (int c = 0; c < 8; c++) a[r][c] -= f * a[col][c];
        }
    }
    Mat4 out;
    for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) out.m[c * 4 + r] = (float)a[r][4 + c];
    return out;
}
} // namespace
