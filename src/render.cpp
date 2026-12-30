#include "render.h"
#include <GLES3/gl3.h>
#include <cstddef>

// ============================ GLSL (ES 3.00) ============================
static const char* kChunkVS = R"GLSL(#version 300 es
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec4 aColor;
layout(location=3) in float aAo;
uniform mat4 uViewProj;
uniform vec3 uOrigin;
out vec3 vWorld; out vec3 vNormal; out vec3 vColor; out float vAo; out float vEmis;
void main(){
    vec3 w = uOrigin + aPos * 0.125;
    vWorld = w; vNormal = aNormal; vColor = aColor.rgb; vAo = aAo; vEmis = aColor.a;
    gl_Position = uViewProj * vec4(w, 1.0);
}
)GLSL";

static const char* kChunkFS = R"GLSL(#version 300 es
precision highp float;
precision highp sampler2D;
in vec3 vWorld; in vec3 vNormal; in vec3 vColor; in float vAo; in float vEmis;
uniform vec3 uCamPos; uniform vec3 uSunDir; uniform vec3 uSunColor;
uniform vec3 uSkyAmb; uniform vec3 uGndAmb; uniform vec3 uFogColor; uniform float uFogDensity;
uniform float uAlpha; uniform mat4 uLightVP; uniform sampler2D uShadow;
uniform float uShadowTexel; uniform float uShadowOn;
out vec4 oColor;
float shadowAt(vec3 w, vec3 n){
    if (uShadowOn < 0.5) return 1.0;
    vec4 lp = uLightVP * vec4(w + n * 0.04, 1.0);
    vec3 p = lp.xyz / lp.w * 0.5 + 0.5;
    if (p.x < 0.003 || p.x > 0.997 || p.y < 0.003 || p.y > 0.997 || p.z > 0.999) return 1.0;
    float ndl = max(dot(n, uSunDir), 0.0);
    float bias = 0.0011 + 0.0022 * (1.0 - ndl);
    float s = 0.0;
    for (int j = -1; j <= 1; j++)
        for (int i = -1; i <= 1; i++) {
            float d = texture(uShadow, p.xy + vec2(float(i), float(j)) * uShadowTexel).r;
            s += (p.z - bias > d) ? 0.0 : 1.0;
        }
    return s / 9.0;
}
vec3 tonemap(vec3 c){ c = max(c, 0.0); return (c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14); }
void main(){
    vec3 n = normalize(vNormal);
    vec3 base = vColor * vColor; // sRGB-байты -> приблизительно линейное пространство (gamma 2.0)
    vec3 col;
    if (vEmis > 0.01) {
        // светящиеся материалы (цели, лампы, неон, взрывчатка)
        col = base * (0.55 + vEmis * 2.3);
        col *= mix(0.82, 1.0, vAo);
    } else {
        float sh = shadowAt(vWorld, n);
        float ndl = max(dot(n, uSunDir), 0.0);
        vec3 amb = mix(uGndAmb, uSkyAmb, 0.5 + 0.5 * n.y) * vAo;
        col = base * (amb + uSunColor * ndl * sh * mix(0.78, 1.0, vAo));
    }
    float dist = length(vWorld - uCamPos);
    float f = 1.0 - exp(-dist * uFogDensity);
    col = mix(col, uFogColor, f);
    oColor = vec4(pow(tonemap(col), vec3(1.0 / 2.2)), uAlpha);
}
)GLSL";

static const char* kDepthVS = R"GLSL(#version 300 es
layout(location=0) in vec3 aPos;
uniform mat4 uLightVP;
uniform vec3 uOrigin;
void main(){ gl_Position = uLightVP * vec4(uOrigin + aPos * 0.125, 1.0); }
)GLSL";

static const char* kDepthFS = R"GLSL(#version 300 es
precision mediump float;
void main(){ }
)GLSL";

static const char* kSkyVS = R"GLSL(#version 300 es
out vec2 vNdc;
void main(){
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    vNdc = p * 2.0 - 1.0;
    gl_Position = vec4(vNdc, 1.0, 1.0);
}
)GLSL";

static const char* kSkyFS = R"GLSL(#version 300 es
precision highp float;
in vec2 vNdc;
uniform mat4 uInvViewProj; uniform vec3 uCamPos; uniform vec3 uSunDir; uniform float uTime;
uniform vec3 uFogColor; uniform vec3 uZenith;
out vec4 oColor;
float hash(vec2 p){ return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float noise(vec2 p){ vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y); }
float fbm(vec2 p){ float s = 0.0, a = 0.5; for (int i = 0; i < 4; i++){ s += a * noise(p); p = p * 2.03 + vec2(13.1, 7.7); a *= 0.5; } return s; }
vec3 tonemap(vec3 c){ c = max(c, 0.0); return (c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14); }
void main(){
    vec4 wp = uInvViewProj * vec4(vNdc, 1.0, 1.0);
    vec3 dir = normalize(wp.xyz / wp.w - uCamPos);
    float h = dir.y;
    vec3 col;
    if (h >= 0.0) col = mix(uFogColor, uZenith, pow(clamp(h, 0.0, 1.0), 0.48));
    else col = mix(uFogColor, uFogColor * 0.45, clamp(-h * 3.0, 0.0, 1.0));
    if (h > 0.01) {
        vec2 cp = dir.xz / (h + 0.14) * 1.25 + vec2(uTime * 0.005, uTime * 0.002);
        float c = fbm(cp);
        float cov = smoothstep(0.50, 0.80, c) * smoothstep(0.0, 0.16, h);
        vec3 cloudCol = mix(vec3(0.80, 0.77, 0.72), vec3(0.42, 0.45, 0.55), smoothstep(0.52, 0.88, c));
        float sundot = max(dot(dir, uSunDir), 0.0);
        cloudCol += vec3(1.0, 0.80, 0.55) * pow(sundot, 8.0) * 0.7;
        col = mix(col, cloudCol, cov * 0.72);
    }
    float sd = max(dot(dir, uSunDir), 0.0);
    col += vec3(1.0, 0.85, 0.60) * (pow(sd, 1500.0) * 22.0 + pow(sd, 48.0) * 0.40 + pow(sd, 5.0) * 0.10);
    oColor = vec4(pow(tonemap(col), vec3(1.0 / 2.2)), 1.0);
}
)GLSL";

static const char* kPartVS = R"GLSL(#version 300 es
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec3 iPos;
layout(location=3) in float iSize;
layout(location=4) in vec4 iColor;
layout(location=5) in vec4 iQuat;
layout(location=6) in float iEmis;
uniform mat4 uViewProj;
out vec3 vWorld; out vec3 vNormal; out vec4 vColor; out float vEmis;
vec3 qrot(vec4 q, vec3 v){ return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
void main(){
    vec3 wp = iPos + qrot(iQuat, aPos) * iSize;
    vWorld = wp; vNormal = qrot(iQuat, aNormal); vColor = iColor; vEmis = iEmis;
    gl_Position = uViewProj * vec4(wp, 1.0);
}
)GLSL";

static const char* kPartFS = R"GLSL(#version 300 es
precision highp float;
precision highp sampler2D;
in vec3 vWorld; in vec3 vNormal; in vec4 vColor; in float vEmis;
uniform vec3 uCamPos; uniform vec3 uSunDir; uniform vec3 uSunColor;
uniform vec3 uSkyAmb; uniform vec3 uGndAmb; uniform vec3 uFogColor; uniform float uFogDensity;
uniform mat4 uLightVP; uniform sampler2D uShadow; uniform float uShadowTexel; uniform float uShadowOn;
out vec4 oColor;
vec3 tonemap(vec3 c){ c = max(c, 0.0); return (c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14); }
void main(){
    vec3 n = normalize(vNormal);
    vec3 col;
    if (vEmis > 0.01) {
        col = vColor.rgb * (0.8 + vEmis * 2.4);
    } else {
        float sh = 1.0;
        if (uShadowOn > 0.5) {
            vec4 lp = uLightVP * vec4(vWorld + n * 0.03, 1.0);
            vec3 p = lp.xyz / lp.w * 0.5 + 0.5;
            if (p.x > 0.003 && p.x < 0.997 && p.y > 0.003 && p.y < 0.997 && p.z < 0.999) {
                float s = 0.0;
                for (int j = -1; j <= 1; j++)
                    for (int i = -1; i <= 1; i++)
                        s += (p.z - 0.002 > texture(uShadow, p.xy + vec2(float(i), float(j)) * uShadowTexel).r) ? 0.0 : 1.0;
                sh = s / 9.0;
            }
        }
        float ndl = max(dot(n, uSunDir), 0.0);
        vec3 amb = mix(uGndAmb, uSkyAmb, 0.5 + 0.5 * n.y);
        col = vColor.rgb * (amb + uSunColor * ndl * sh);
    }
    float dist = length(vWorld - uCamPos);
    col = mix(col, uFogColor, 1.0 - exp(-dist * uFogDensity));
    oColor = vec4(pow(tonemap(col), vec3(1.0 / 2.2)), vColor.a);
}
)GLSL";

static const char* kModelVS = R"GLSL(#version 300 es
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec4 aColor;
uniform mat4 uMVP;
uniform mat4 uModel;
out vec3 vWorld; out vec3 vNormal; out vec4 vColor;
void main(){
    vec4 w = uModel * vec4(aPos, 1.0);
    vWorld = w.xyz; vNormal = mat3(uModel) * aNormal; vColor = aColor;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)GLSL";

static const char* kModelFS = R"GLSL(#version 300 es
precision highp float;
precision highp sampler2D;
in vec3 vWorld; in vec3 vNormal; in vec4 vColor;
uniform vec3 uCamPos; uniform vec3 uSunDir; uniform vec3 uSunColor;
uniform vec3 uSkyAmb; uniform vec3 uGndAmb; uniform vec3 uFogColor; uniform float uFogDensity;
uniform mat4 uLightVP; uniform sampler2D uShadow; uniform float uShadowTexel; uniform float uShadowOn;
uniform float uDim; uniform float uAmbScale;
out vec4 oColor;
vec3 tonemap(vec3 c){ c = max(c, 0.0); return (c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14); }
void main(){
    vec3 n = normalize(vNormal);
    float sh = 1.0;
    if (uShadowOn > 0.5) {
        vec4 lp = uLightVP * vec4(vWorld + n * 0.04, 1.0);
        vec3 p = lp.xyz / lp.w * 0.5 + 0.5;
        if (p.x > 0.003 && p.x < 0.997 && p.y > 0.003 && p.y < 0.997 && p.z < 0.999) {
            float s = 0.0;
            for (int j = -1; j <= 1; j++)
                for (int i = -1; i <= 1; i++)
                    s += (p.z - 0.002 > texture(uShadow, p.xy + vec2(float(i), float(j)) * uShadowTexel).r) ? 0.0 : 1.0;
            sh = s / 9.0;
        }
    }
    float ndl = max(dot(n, uSunDir), 0.0);
    vec3 amb = mix(uGndAmb, uSkyAmb, 0.5 + 0.5 * n.y) * uAmbScale;
    // мягкий блик, чтобы металл читался
    float spec = pow(max(dot(reflect(-uSunDir, n), normalize(uCamPos - vWorld)), 0.0), 32.0) * 0.35 * sh * uAmbScale;
    vec3 col = vColor.rgb * (amb + uSunColor * ndl * sh * uDim) + uSunColor * spec * uDim;
    float dist = length(vWorld - uCamPos);
    col = mix(col, uFogColor, 1.0 - exp(-dist * uFogDensity));
    oColor = vec4(pow(tonemap(col), vec3(1.0 / 2.2)), 1.0);
}
)GLSL";

static const char* kUiVS = R"GLSL(#version 300 es
layout(location=0) in vec2 aPos;
layout(location=1) in vec2 aUv;
layout(location=2) in vec4 aColor;
layout(location=3) in vec4 aParam;
uniform vec2 uScreen;
out vec2 vUv; out vec4 vColor; out vec4 vParam;
void main(){
    vUv = aUv; vColor = aColor; vParam = aParam;
    gl_Position = vec4(aPos.x / uScreen.x * 2.0 - 1.0, 1.0 - aPos.y / uScreen.y * 2.0, 0.0, 1.0);
}
)GLSL";

static const char* kUiFS = R"GLSL(#version 300 es
precision highp float;
uniform sampler2D uTex;
in vec2 vUv; in vec4 vColor; in vec4 vParam;
out vec4 oColor;
void main(){
    float a = 1.0;
    if (vParam.x < 0.5) {
        float r = vParam.y;
        vec2 q = abs(vUv) - (vParam.zw - vec2(r));
        float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
        a = 1.0 - smoothstep(-0.6, 0.6, d);
    } else {
        a = texture(uTex, vUv).r;
    }
    float alpha = vColor.a * a;
    if (alpha < 0.004) discard;
    oColor = vec4(vColor.rgb, alpha);
}
)GLSL";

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
static const int MAX_PARTICLES = 1400;

// ============================ Impl ============================
struct Renderer::Impl {
    GLuint chunkProg = 0, depthProg = 0, skyProg = 0, partProg = 0, modelProg = 0, uiProg = 0;
    int cVP = -1, cOrigin = -1, cCamPos = -1, cSunDir = -1, cSunColor = -1, cSkyAmb = -1, cGndAmb = -1,
        cFogColor = -1, cFogDens = -1, cAlpha = -1, cLightVP = -1, cShadow = -1, cShadowTexel = -1, cShadowOn = -1;
    int dLightVP = -1, dOrigin = -1;
    int sInvVP = -1, sCamPos = -1, sSunDir = -1, sTime = -1, sFogColor = -1, sZenith = -1;
    int pVP = -1, pCamPos = -1, pSunDir = -1, pSunColor = -1, pSkyAmb = -1, pGndAmb = -1, pFogColor = -1,
        pFogDens = -1, pLightVP = -1, pShadow = -1, pShadowTexel = -1, pShadowOn = -1;
    int mVP = -1, mModel = -1, mCamPos = -1, mSunDir = -1, mSunColor = -1, mSkyAmb = -1, mGndAmb = -1,
        mFogColor = -1, mFogDens = -1, mLightVP = -1, mShadow = -1, mShadowTexel = -1, mShadowOn = -1, mDim = -1, mAmbScale = -1;
    int uScreen = -1, uTex = -1;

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
    I.dLightVP = U(I.depthProg, "uLightVP"); I.dOrigin = U(I.depthProg, "uOrigin");
    I.sInvVP = U(I.skyProg, "uInvViewProj"); I.sCamPos = U(I.skyProg, "uCamPos"); I.sSunDir = U(I.skyProg, "uSunDir");
    I.sTime = U(I.skyProg, "uTime"); I.sFogColor = U(I.skyProg, "uFogColor"); I.sZenith = U(I.skyProg, "uZenith");
    I.pVP = U(I.partProg, "uViewProj"); I.pCamPos = U(I.partProg, "uCamPos"); I.pSunDir = U(I.partProg, "uSunDir");
    I.pSunColor = U(I.partProg, "uSunColor"); I.pSkyAmb = U(I.partProg, "uSkyAmb"); I.pGndAmb = U(I.partProg, "uGndAmb");
    I.pFogColor = U(I.partProg, "uFogColor"); I.pFogDens = U(I.partProg, "uFogDensity"); I.pLightVP = U(I.partProg, "uLightVP");
    I.pShadow = U(I.partProg, "uShadow"); I.pShadowTexel = U(I.partProg, "uShadowTexel"); I.pShadowOn = U(I.partProg, "uShadowOn");
    I.mVP = U(I.modelProg, "uMVP"); I.mModel = U(I.modelProg, "uModel"); I.mCamPos = U(I.modelProg, "uCamPos");
    I.mSunDir = U(I.modelProg, "uSunDir"); I.mSunColor = U(I.modelProg, "uSunColor"); I.mSkyAmb = U(I.modelProg, "uSkyAmb");
    I.mGndAmb = U(I.modelProg, "uGndAmb"); I.mFogColor = U(I.modelProg, "uFogColor"); I.mFogDens = U(I.modelProg, "uFogDensity");
    I.mLightVP = U(I.modelProg, "uLightVP"); I.mShadow = U(I.modelProg, "uShadow"); I.mShadowTexel = U(I.modelProg, "uShadowTexel");
    I.mShadowOn = U(I.modelProg, "uShadowOn"); I.mDim = U(I.modelProg, "uDim"); I.mAmbScale = U(I.modelProg, "uAmbScale");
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

void Renderer::renderScene(World& world, const FrameParams& fp, const std::vector<Particle>& parts) {
    Impl& I = *impl;
    if (!glReady) return;
    lastDrawQuads = 0;
    lastDrawCalls = 0;

    const float yawN = 0.f;
    (void)yawN;
    const Vec3 target = fp.camPos + fp.camFwd;
    Mat4 view = matLookAt(fp.camPos, target, fp.camUp);
    Mat4 proj = matPerspective(fp.fovY, (float)screenW / (float)screenH, 0.04f, 140.f);
    Mat4 vp = proj * view;
    Frustum fr;
    fr.fromVP(vp);

    const Vec3 sunColor(2.7f * fp.sunScale, 2.45f * fp.sunScale, 2.05f * fp.sunScale);
    const Vec3 skyAmb(0.34f, 0.44f, 0.60f);
    const Vec3 gndAmb(0.23f, 0.20f, 0.18f);
    const bool shadowOn = fp.shadows && I.shadowFbo != 0 && shadowSize > 0;

    // ---------- теневой проход (только при изменении мира) ----------
    if (shadowOn && I.shadowDirty) {
        glBindFramebuffer(GL_FRAMEBUFFER, I.shadowFbo);
        glViewport(0, 0, shadowSize, shadowSize);
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glDepthFunc(GL_LESS);
        glDisable(GL_BLEND);
        glDisable(GL_CULL_FACE);
        glClear(GL_DEPTH_BUFFER_BIT);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(2.0f, 4.0f);
        glUseProgram(I.depthProg);
        glUniformMatrix4fv(I.dLightVP, 1, GL_FALSE, I.lightVP.m);
        for (int cy = 0; cy < CHY; cy++)
            for (int cz = 0; cz < CHZ; cz++)
                for (int cx = 0; cx < CHX; cx++) {
                    int ci = (cy * CHZ + cz) * CHX + cx;
                    if (ci >= (int)chunkGpu.size()) continue;
                    const ChunkGpu& g = chunkGpu[ci];
                    if (g.quads <= 0 || !g.vao) continue;
                    glUniform3f(I.dOrigin, cx * CH * VOXEL, cy * CH * VOXEL, cz * CH * VOXEL);
                    glBindVertexArray(g.vao);
                    int q = std::min(g.quads, MAX_SHARED_QUADS);
                    glDrawElements(GL_TRIANGLES, q * 6, GL_UNSIGNED_INT, nullptr);
                    lastDrawCalls++;
                }
        glDisable(GL_POLYGON_OFFSET_FILL);
        glBindVertexArray(0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        I.shadowDirty = false;
    }

    // ---------- основной проход ----------
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, screenW, screenH);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // ---- небо ----
    {
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
        glUseProgram(I.skyProg);
        Mat4 invVP = invertMat4(vp);
        glUniformMatrix4fv(I.sInvVP, 1, GL_FALSE, invVP.m);
        glUniform3f(I.sCamPos, fp.camPos.x, fp.camPos.y, fp.camPos.z);
        glUniform3f(I.sSunDir, I.sunDir.x, I.sunDir.y, I.sunDir.z);
        glUniform1f(I.sTime, fp.time);
        glUniform3f(I.sFogColor, I.fogColorLin.x, I.fogColorLin.y, I.fogColorLin.z);
        glUniform3f(I.sZenith, 0.085f, 0.24f, 0.60f);
        glBindVertexArray(I.skyVao);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        lastDrawCalls++;
    }

    // ---- непрозрачные чанки ----
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glUseProgram(I.chunkProg);
    glUniformMatrix4fv(I.cVP, 1, GL_FALSE, vp.m);
    glUniformMatrix4fv(I.cLightVP, 1, GL_FALSE, I.lightVP.m);
    glUniform3f(I.cCamPos, fp.camPos.x, fp.camPos.y, fp.camPos.z);
    glUniform3f(I.cSunDir, I.sunDir.x, I.sunDir.y, I.sunDir.z);
    glUniform3f(I.cSunColor, sunColor.x, sunColor.y, sunColor.z);
    glUniform3f(I.cSkyAmb, skyAmb.x, skyAmb.y, skyAmb.z);
    glUniform3f(I.cGndAmb, gndAmb.x, gndAmb.y, gndAmb.z);
    glUniform3f(I.cFogColor, I.fogColorLin.x, I.fogColorLin.y, I.fogColorLin.z);
    glUniform1f(I.cFogDens, fp.fogDensity);
    glUniform1f(I.cAlpha, 1.f);
    glUniform1f(I.cShadowTexel, shadowSize > 0 ? 1.f / shadowSize : 0.f);
    glUniform1f(I.cShadowOn, shadowOn ? 1.f : 0.f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, I.shadowTex);
    glUniform1i(I.cShadow, 0);

    int drawnChunks = 0;
    std::vector<int> glassList;
    glassList.reserve(64);
    for (int cy = 0; cy < CHY; cy++)
        for (int cz = 0; cz < CHZ; cz++)
            for (int cx = 0; cx < CHX; cx++) {
                int ci = (cy * CHZ + cz) * CHX + cx;
                if (ci >= (int)chunkGpu.size()) continue;
                const ChunkGpu& g = chunkGpu[ci];
                if (g.quadsG > 0) glassList.push_back(ci);
                if (g.quads <= 0 || !g.vao) continue;
                Vec3 center((cx + 0.5f) * CH * VOXEL, (cy + 0.5f) * CH * VOXEL, (cz + 0.5f) * CH * VOXEL);
                if (!fr.sphere(center, 1.45f)) continue;
                glUniform3f(I.cOrigin, cx * CH * VOXEL, cy * CH * VOXEL, cz * CH * VOXEL);
                glBindVertexArray(g.vao);
                int q = std::min(g.quads, MAX_SHARED_QUADS);
                glDrawElements(GL_TRIANGLES, q * 6, GL_UNSIGNED_INT, nullptr);
                lastDrawQuads += q;
                lastDrawCalls++;
                drawnChunks++;
            }

    // ---- частицы (после непрозрачного, до стекла — стекло прозрачное) ----
    int nParts = (int)std::min((size_t)parts.size(), (size_t)I.partCap);
    if (nParts > 0) {
        I.partData.resize((size_t)nParts * 13);
        for (int i = 0; i < nParts; i++) {
            const Particle& p = parts[i];
            float* d = &I.partData[i * 13];
            d[0] = p.pos.x; d[1] = p.pos.y; d[2] = p.pos.z; d[3] = p.size;
            d[4] = p.r; d[5] = p.g; d[6] = p.b; d[7] = p.a;
            d[8] = p.qx; d[9] = p.qy; d[10] = p.qz; d[11] = p.qw;
            d[12] = p.emis;
        }
        glUseProgram(I.partProg);
        glUniformMatrix4fv(I.pVP, 1, GL_FALSE, vp.m);
        glUniformMatrix4fv(I.pLightVP, 1, GL_FALSE, I.lightVP.m);
        glUniform3f(I.pCamPos, fp.camPos.x, fp.camPos.y, fp.camPos.z);
        glUniform3f(I.pSunDir, I.sunDir.x, I.sunDir.y, I.sunDir.z);
        glUniform3f(I.pSunColor, sunColor.x, sunColor.y, sunColor.z);
        glUniform3f(I.pSkyAmb, skyAmb.x, skyAmb.y, skyAmb.z);
        glUniform3f(I.pGndAmb, gndAmb.x, gndAmb.y, gndAmb.z);
        glUniform3f(I.pFogColor, I.fogColorLin.x, I.fogColorLin.y, I.fogColorLin.z);
        glUniform1f(I.pFogDens, fp.fogDensity);
        glUniform1f(I.pShadowTexel, shadowSize > 0 ? 1.f / shadowSize : 0.f);
        glUniform1f(I.pShadowOn, shadowOn ? 1.f : 0.f);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, I.shadowTex);
        glUniform1i(I.pShadow, 0);
        glDisable(GL_CULL_FACE);
        glBindVertexArray(I.partVao);
        glBindBuffer(GL_ARRAY_BUFFER, I.partVbo);
        glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)(I.partData.size() * 4), I.partData.data());
        glDrawElementsInstanced(GL_TRIANGLES, 36, GL_UNSIGNED_SHORT, nullptr, nParts);
        lastDrawCalls++;
        glEnable(GL_CULL_FACE);
    }

    // ---- стекло ----
    if (!glassList.empty()) {
        glUseProgram(I.chunkProg);
        glUniformMatrix4fv(I.cVP, 1, GL_FALSE, vp.m);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glUniform1f(I.cAlpha, 0.42f);
        for (int ci : glassList) {
            const ChunkGpu& g = chunkGpu[ci];
            if (g.quadsG <= 0 || !g.vaoG) continue;
            int cx = ci % CHX, cz = (ci / CHX) % CHZ, cy = ci / (CHX * CHZ);
            Vec3 center((cx + 0.5f) * CH * VOXEL, (cy + 0.5f) * CH * VOXEL, (cz + 0.5f) * CH * VOXEL);
            if (!fr.sphere(center, 1.45f)) continue;
            glUniform3f(I.cOrigin, cx * CH * VOXEL, cy * CH * VOXEL, cz * CH * VOXEL);
            glBindVertexArray(g.vaoG);
            int q = std::min(g.quadsG, MAX_SHARED_QUADS);
            glDrawElements(GL_TRIANGLES, q * 6, GL_UNSIGNED_INT, nullptr);
            lastDrawQuads += q;
            lastDrawCalls++;
        }
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }
    glBindVertexArray(0);
}

// ============================ модели Sculta ============================
bool Renderer::loadModels(const std::vector<uint8_t>& data) {
    if (data.size() < 8 || std::memcmp(data.data(), "LMD1", 4) != 0) return false;
    const uint8_t* p = data.data();
    size_t off = 4;
    auto rd32 = [&]() { uint32_t v; std::memcpy(&v, p + off, 4); off += 4; return v; };
    uint32_t count = rd32();
    for (uint32_t mi = 0; mi < count; mi++) {
        if (off + 32 > data.size()) break;
        Model m;
        char name[25];
        std::memcpy(name, p + off, 24); name[24] = 0; off += 24;
        m.name = name;
        uint32_t vc = rd32(), ic = rd32();
        size_t vbytes = (size_t)vc * 24, ibytes = (size_t)ic * 4;
        if (off + vbytes + ibytes > data.size()) break;
        glGenVertexArrays(1, &m.vao);
        glBindVertexArray(m.vao);
        glGenBuffers(1, &m.vbo);
        glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)vbytes, p + off, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, (void*)0);
        glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_BYTE, GL_TRUE, 24, (void*)12);
        glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, 24, (void*)16);
        off += vbytes;
        glGenBuffers(1, &m.ibo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)ibytes, p + off, GL_STATIC_DRAW);
        off += ibytes;
        glBindVertexArray(0);
        m.icount = (int)ic;
        models.push_back(m);
    }
    LOGI("Renderer: загружено моделей Sculta: %d", (int)models.size());
    return !models.empty();
}

int Renderer::modelId(const char* name) const {
    for (size_t i = 0; i < models.size(); i++)
        if (models[i].name == name) return (int)i;
    return -1;
}

void Renderer::drawViewmodel(int modelId, const Mat4& mvp, const Mat4& modelView, const Vec3& sunView, float dim) {
    Impl& I = *impl;
    if (modelId < 0 || modelId >= (int)models.size()) return;
    const Model& m = models[modelId];
    glUseProgram(I.modelProg);
    glUniformMatrix4fv(I.mVP, 1, GL_FALSE, mvp.m);
    glUniformMatrix4fv(I.mModel, 1, GL_FALSE, modelView.m);
    glUniform3f(I.mCamPos, 0.f, 0.f, 0.f);
    glUniform3f(I.mSunDir, sunView.x, sunView.y, sunView.z);
    glUniform3f(I.mSunColor, 1.9f, 1.75f, 1.5f);
    glUniform3f(I.mSkyAmb, 0.42f, 0.50f, 0.62f);
    glUniform3f(I.mGndAmb, 0.34f, 0.30f, 0.27f);
    glUniform3f(I.mFogColor, 0, 0, 0);
    glUniform1f(I.mFogDens, 0.f);
    glUniform1f(I.mShadowOn, 0.f);
    glUniform1f(I.mShadowTexel, 0.f);
    glUniform1f(I.mDim, dim);
    glUniform1f(I.mAmbScale, 1.25f);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(m.vao);
    glDrawElements(GL_TRIANGLES, m.icount, GL_UNSIGNED_INT, nullptr);
    lastDrawCalls++;
    glEnable(GL_CULL_FACE);
    glBindVertexArray(0);
}

void Renderer::drawWorldModel(int modelId, const Mat4& mvp, const Mat4& model, const Vec3& camPos, float fogDensity, float dim) {
    Impl& I = *impl;
    if (modelId < 0 || modelId >= (int)models.size()) return;
    const Model& m = models[modelId];
    glUseProgram(I.modelProg);
    glUniformMatrix4fv(I.mVP, 1, GL_FALSE, mvp.m);
    glUniformMatrix4fv(I.mModel, 1, GL_FALSE, model.m);
    glUniformMatrix4fv(I.mLightVP, 1, GL_FALSE, I.lightVP.m);
    glUniform3f(I.mCamPos, camPos.x, camPos.y, camPos.z);
    glUniform3f(I.mSunDir, I.sunDir.x, I.sunDir.y, I.sunDir.z);
    glUniform3f(I.mSunColor, 2.7f, 2.45f, 2.05f);
    glUniform3f(I.mSkyAmb, 0.34f, 0.44f, 0.60f);
    glUniform3f(I.mGndAmb, 0.23f, 0.20f, 0.18f);
    glUniform3f(I.mFogColor, I.fogColorLin.x, I.fogColorLin.y, I.fogColorLin.z);
    glUniform1f(I.mFogDens, fogDensity);
    glUniform1f(I.mShadowOn, (I.shadowFbo && shadowSize > 0) ? 1.f : 0.f);
    glUniform1f(I.mShadowTexel, shadowSize > 0 ? 1.f / shadowSize : 0.f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, I.shadowTex);
    glUniform1i(I.mShadow, 0);
    glUniform1f(I.mDim, dim);
    glUniform1f(I.mAmbScale, 1.0f);
    glBindVertexArray(m.vao);
    glDrawElements(GL_TRIANGLES, m.icount, GL_UNSIGNED_INT, nullptr);
    lastDrawCalls++;
    glBindVertexArray(0);
}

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
