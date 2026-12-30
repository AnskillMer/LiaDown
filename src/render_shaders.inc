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
uniform float uShadowTexel; uniform float uShadowOn; uniform float uShadowSoft;
uniform float uAoStr; uniform float uEmis; uniform float uSpec;
uniform vec4 uPost; uniform float uGamma;
out vec4 oColor;
float shadowAt(vec3 w, vec3 n){
    if (uShadowOn < 0.5) return 1.0;
    vec4 lp = uLightVP * vec4(w + n * 0.04, 1.0);
    vec3 p = lp.xyz / lp.w * 0.5 + 0.5;
    if (p.x < 0.003 || p.x > 0.997 || p.y < 0.003 || p.y > 0.997 || p.z > 0.999) return 1.0;
    float ndl = max(dot(n, uSunDir), 0.0);
    float bias = 0.0011 + 0.0022 * (1.0 - ndl);
    float soft = clamp((uShadowSoft - 0.8) / 1.6, 0.0, 1.0);
    float s = 0.0, ws = 0.0;
    for (int j = -1; j <= 1; j++)
        for (int i = -1; i <= 1; i++) {
            float wt = (i == 0 && j == 0) ? 1.0 : mix(1.0, 0.5, soft);
            float d = texture(uShadow, p.xy + vec2(float(i), float(j)) * uShadowTexel * uShadowSoft).r;
            s += ((p.z - bias > d) ? 0.0 : 1.0) * wt;
            ws += wt;
        }
    return s / ws;
}
vec3 tonemap(vec3 c){ c = max(c, 0.0); return (c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14); }
vec3 post(vec3 c){
    c = tonemap(c * uPost.x) * uPost.y;
    c = max((c - 0.5) * uPost.z + 0.5, 0.0);
    float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
    c = max(mix(vec3(l), c, uPost.w), 0.0);
    return pow(c, vec3(1.0 / uGamma));
}
void main(){
    vec3 n = normalize(vNormal);
    vec3 V = normalize(uCamPos - vWorld);
    vec3 base = vColor * vColor; // sRGB-байты -> приблизительно линейное пространство (gamma 2.0)
    float ao = mix(1.0, vAo, uAoStr);
    vec3 col;
    if (vEmis > 0.01) {
        // светящиеся материалы (цели, лампы, неон, взрывчатка)
        col = base * (0.55 + vEmis * 2.3) * uEmis;
        col *= mix(0.82, 1.0, ao);
    } else {
        float sh = shadowAt(vWorld, n);
        float ndl = max(dot(n, uSunDir), 0.0);
        vec3 amb = mix(uGndAmb, uSkyAmb, 0.5 + 0.5 * n.y) * ao;
        vec3 H = normalize(V + uSunDir);
        float sp = pow(max(dot(n, H), 0.0), 48.0) * uSpec * sh * ndl;
        col = base * (amb + uSunColor * ndl * sh * mix(0.78, 1.0, ao)) + uSunColor * sp * 0.22;
    }
    float dist = length(vWorld - uCamPos);
    float f = 1.0 - exp(-dist * uFogDensity);
    col = mix(col, uFogColor, f);
    oColor = vec4(post(col), uAlpha);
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
uniform float uClouds; uniform float uCloudOct;
uniform vec4 uPost; uniform float uGamma;
out vec4 oColor;
float hash(vec2 p){ return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float noise(vec2 p){ vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y); }
float fbm(vec2 p){
    float s = 0.0, a = 0.5;
    for (int i = 0; i < 6; i++){
        if (float(i) >= uCloudOct) break;
        s += a * noise(p); p = p * 2.03 + vec2(13.1, 7.7); a *= 0.5;
    }
    return s;
}
vec3 tonemap(vec3 c){ c = max(c, 0.0); return (c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14); }
void main(){
    vec4 wp = uInvViewProj * vec4(vNdc, 1.0, 1.0);
    vec3 dir = normalize(wp.xyz / wp.w - uCamPos);
    float h = dir.y;
    vec3 col;
    if (h >= 0.0) col = mix(uFogColor, uZenith, pow(clamp(h, 0.0, 1.0), 0.48));
    else col = mix(uFogColor, uFogColor * 0.45, clamp(-h * 3.0, 0.0, 1.0));
    if (h > 0.01 && uClouds > 0.01) {
        vec2 cp = dir.xz / (h + 0.14) * 1.25 + vec2(uTime * 0.005, uTime * 0.002);
        float c = fbm(cp);
        float thr = mix(0.78, 0.42, clamp(uClouds, 0.0, 1.0));
        float cov = smoothstep(thr, thr + 0.26, c) * smoothstep(0.0, 0.16, h) * smoothstep(0.0, 0.15, uClouds);
        vec3 cloudCol = mix(vec3(0.80, 0.77, 0.72), vec3(0.42, 0.45, 0.55), smoothstep(0.52, 0.88, c));
        float sundot = max(dot(dir, uSunDir), 0.0);
        cloudCol += vec3(1.0, 0.80, 0.55) * pow(sundot, 8.0) * 0.7;
        col = mix(col, cloudCol, cov * 0.78);
    }
    float sd = max(dot(dir, uSunDir), 0.0);
    col += vec3(1.0, 0.85, 0.60) * (pow(sd, 1300.0) * 22.0 + pow(sd, 48.0) * 0.40 + pow(sd, 5.0) * 0.10);
    col = tonemap(col * uPost.x) * uPost.y;
    col = max((col - 0.5) * uPost.z + 0.5, 0.0);
    float l = dot(col, vec3(0.2126, 0.7152, 0.0722));
    col = max(mix(vec3(l), col, uPost.w), 0.0);
    oColor = vec4(pow(col, vec3(1.0 / uGamma)), 1.0);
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
uniform mat4 uLightVP; uniform sampler2D uShadow; uniform float uShadowTexel; uniform float uShadowOn; uniform float uShadowSoft;
uniform float uEmis; uniform vec4 uPost; uniform float uGamma;
out vec4 oColor;
vec3 tonemap(vec3 c){ c = max(c, 0.0); return (c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14); }
vec3 post(vec3 c){
    c = tonemap(c * uPost.x) * uPost.y;
    c = max((c - 0.5) * uPost.z + 0.5, 0.0);
    float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
    c = max(mix(vec3(l), c, uPost.w), 0.0);
    return pow(c, vec3(1.0 / uGamma));
}
void main(){
    vec3 n = normalize(vNormal);
    vec3 col;
    if (vEmis > 0.01) {
        col = vColor.rgb * (0.8 + vEmis * 2.4) * mix(1.0, uEmis, 0.6);
    } else {
        float sh = 1.0;
        if (uShadowOn > 0.5) {
            vec4 lp = uLightVP * vec4(vWorld + n * 0.03, 1.0);
            vec3 p = lp.xyz / lp.w * 0.5 + 0.5;
            if (p.x > 0.003 && p.x < 0.997 && p.y > 0.003 && p.y < 0.997 && p.z < 0.999) {
                float s = 0.0;
                for (int j = -1; j <= 1; j++)
                    for (int i = -1; i <= 1; i++)
                        s += (p.z - 0.002 > texture(uShadow, p.xy + vec2(float(i), float(j)) * uShadowTexel * uShadowSoft).r) ? 0.0 : 1.0;
                sh = s / 9.0;
            }
        }
        float ndl = max(dot(n, uSunDir), 0.0);
        vec3 amb = mix(uGndAmb, uSkyAmb, 0.5 + 0.5 * n.y);
        col = vColor.rgb * (amb + uSunColor * ndl * sh);
    }
    float dist = length(vWorld - uCamPos);
    col = mix(col, uFogColor, 1.0 - exp(-dist * uFogDensity));
    oColor = vec4(post(col), vColor.a);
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
uniform float uDim; uniform float uAmbScale; uniform float uSpec; uniform float uShadowSoft;
uniform vec4 uPost; uniform float uGamma;
out vec4 oColor;
vec3 tonemap(vec3 c){ c = max(c, 0.0); return (c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14); }
vec3 post(vec3 c){
    c = tonemap(c * uPost.x) * uPost.y;
    c = max((c - 0.5) * uPost.z + 0.5, 0.0);
    float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
    c = max(mix(vec3(l), c, uPost.w), 0.0);
    return pow(c, vec3(1.0 / uGamma));
}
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
                    s += (p.z - 0.002 > texture(uShadow, p.xy + vec2(float(i), float(j)) * uShadowTexel * uShadowSoft).r) ? 0.0 : 1.0;
            sh = s / 9.0;
        }
    }
    float ndl = max(dot(n, uSunDir), 0.0);
    vec3 V = normalize(uCamPos - vWorld);
    vec3 amb = mix(uGndAmb, uSkyAmb, 0.5 + 0.5 * n.y) * uAmbScale;
    // блик, чтобы металл читался
    vec3 H = normalize(V + uSunDir);
    float spec = (pow(max(dot(reflect(-uSunDir, n), V), 0.0), 32.0) * 0.35 + pow(max(dot(n, H), 0.0), 64.0) * 0.25) * sh * uAmbScale * uSpec;
    vec3 col = vColor.rgb * (amb + uSunColor * ndl * sh * uDim) + uSunColor * spec * uDim;
    float dist = length(vWorld - uCamPos);
    col = mix(col, uFogColor, 1.0 - exp(-dist * uFogDensity));
    oColor = vec4(post(col), 1.0);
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
