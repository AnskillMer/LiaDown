// LiaDown — общие типы: математика, события ввода, интерфейс платформы.
#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <cstdarg>
#include <vector>
#include <string>
#include <algorithm>

static const float PI_F = 3.14159265358979323846f;

// Глобальный лог (реализуется платформой: logcat на Android, stderr на десктопе).
void LOGI(const char* fmt, ...);

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float saturatef(float v) { return clampf(v, 0.f, 1.f); }
inline float smoothstepf(float a, float b, float x) {
    float t = saturatef((x - a) / (b - a));
    return t * t * (3.f - 2.f * t);
}
inline float radf(float deg) { return deg * (PI_F / 180.f); }

struct Vec2 {
    float x = 0, y = 0;
    Vec2() {}
    Vec2(float x_, float y_) : x(x_), y(y_) {}
    Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }
};

inline float length(const Vec2& v) { return std::sqrt(v.x * v.x + v.y * v.y); }

struct Vec3 {
    float x = 0, y = 0, z = 0;
    Vec3() {}
    explicit Vec3(float s) : x(s), y(s), z(s) {}
    Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
    Vec3 operator*(const Vec3& o) const { return {x * o.x, y * o.y, z * o.z}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
};
inline float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float length(const Vec3& v) { return std::sqrt(dot(v, v)); }
inline Vec3 normalize(const Vec3& v) {
    float l = length(v);
    return l > 1e-8f ? v / l : Vec3(0, 0, 0);
}
inline Vec3 lerpv(const Vec3& a, const Vec3& b, float t) { return a + (b - a) * t; }
inline float dist(const Vec3& a, const Vec3& b) { return length(a - b); }

// Матрица 4x4, column-major (как в OpenGL).
struct Mat4 {
    float m[16];
    Mat4() { std::memset(m, 0, sizeof(m)); }
    static Mat4 identity() {
        Mat4 r; r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.f; return r;
    }
};
inline Mat4 operator*(const Mat4& a, const Mat4& b) {
    Mat4 r;
    for (int c = 0; c < 4; c++)
        for (int rw = 0; rw < 4; rw++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a.m[k * 4 + rw] * b.m[c * 4 + k];
            r.m[c * 4 + rw] = s;
        }
    return r;
}
inline Vec3 transformPoint(const Mat4& a, const Vec3& v) {
    return {
        a.m[0] * v.x + a.m[4] * v.y + a.m[8] * v.z + a.m[12],
        a.m[1] * v.x + a.m[5] * v.y + a.m[9] * v.z + a.m[13],
        a.m[2] * v.x + a.m[6] * v.y + a.m[10] * v.z + a.m[14],
    };
}
inline Vec3 transformDir(const Mat4& a, const Vec3& v) {
    return {
        a.m[0] * v.x + a.m[4] * v.y + a.m[8] * v.z,
        a.m[1] * v.x + a.m[5] * v.y + a.m[9] * v.z,
        a.m[2] * v.x + a.m[6] * v.y + a.m[10] * v.z,
    };
}
inline Mat4 matTranslate(const Vec3& t) {
    Mat4 r = Mat4::identity();
    r.m[12] = t.x; r.m[13] = t.y; r.m[14] = t.z;
    return r;
}
inline Mat4 matScale(const Vec3& s) {
    Mat4 r = Mat4::identity();
    r.m[0] = s.x; r.m[5] = s.y; r.m[10] = s.z;
    return r;
}
inline Mat4 matRotX(float a) {
    Mat4 r = Mat4::identity();
    float c = std::cos(a), s = std::sin(a);
    r.m[5] = c; r.m[6] = s; r.m[9] = -s; r.m[10] = c;
    return r;
}
inline Mat4 matRotY(float a) {
    Mat4 r = Mat4::identity();
    float c = std::cos(a), s = std::sin(a);
    r.m[0] = c; r.m[2] = -s; r.m[8] = s; r.m[10] = c;
    return r;
}
inline Mat4 matRotZ(float a) {
    Mat4 r = Mat4::identity();
    float c = std::cos(a), s = std::sin(a);
    r.m[0] = c; r.m[1] = s; r.m[4] = -s; r.m[5] = c;
    return r;
}
inline Mat4 matPerspective(float fovyRad, float aspect, float zn, float zf) {
    Mat4 r;
    float f = 1.f / std::tan(fovyRad * 0.5f);
    r.m[0] = f / aspect;
    r.m[5] = f;
    r.m[10] = (zf + zn) / (zn - zf);
    r.m[11] = -1.f;
    r.m[14] = (2.f * zf * zn) / (zn - zf);
    return r;
}
inline Mat4 matOrtho(float l, float r_, float b, float t, float n, float f) {
    Mat4 r = Mat4::identity();
    r.m[0] = 2.f / (r_ - l);
    r.m[5] = 2.f / (t - b);
    r.m[10] = -2.f / (f - n);
    r.m[12] = -(r_ + l) / (r_ - l);
    r.m[13] = -(t + b) / (t - b);
    r.m[14] = -(f + n) / (f - n);
    return r;
}
inline Mat4 matLookAt(const Vec3& eye, const Vec3& center, const Vec3& up) {
    Vec3 f = normalize(center - eye);
    Vec3 s = normalize(cross(f, up));
    Vec3 u = cross(s, f);
    Mat4 r = Mat4::identity();
    r.m[0] = s.x; r.m[4] = s.y; r.m[8] = s.z;
    r.m[1] = u.x; r.m[5] = u.y; r.m[9] = u.z;
    r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z;
    r.m[12] = -dot(s, eye);
    r.m[13] = -dot(u, eye);
    r.m[14] = dot(f, eye);
    return r;
}

// Быстрый детерминированный ГПСЧ.
struct Rng {
    uint32_t s = 0x9e3779b9u;
    void seed(uint32_t v) { s = v ? v : 0x9e3779b9u; }
    uint32_t next() {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return s;
    }
    float f() { return (next() & 0xffffff) / 16777216.f; }
    float range(float a, float b) { return a + (b - a) * f(); }
    int irange(int a, int b) { return a + (int)(next() % (uint32_t)(b - a + 1)); }
};

inline uint32_t hash3(int x, int y, int z) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)z * 2147483647u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

// События касаний (координаты в пикселях поверхности).
struct TouchEvent {
    enum Type { DOWN = 0, MOVE = 1, UP = 2, CANCEL = 3, BACK = 4 } type;
    int id = 0;
    float x = 0, y = 0;
};

class Platform {
public:
    virtual ~Platform() {}
    virtual bool asset(const char* name, std::vector<uint8_t>& out) = 0;
    virtual void log(const char* fmt, ...) = 0;
    virtual double time() = 0;                         // монотонные секунды
    virtual void poll(std::vector<TouchEvent>& out) {} // забрать накопленные события
    virtual bool beginFrame(int& w, int& h) { return false; } // готов ли кадр (контекст/поверхность)
    virtual void endFrame() {}                         // swap buffers
    virtual void idle() {}                             // короткий сон, когда кадр ещё не готов
    virtual void vibrate(int ms) {}
    virtual void finish() {}                           // попросить платформу завершить игру
    virtual bool shouldQuit() { return false; }
    virtual bool loadData(const char* name, void* out, size_t n) { return false; }
    virtual bool saveData(const char* name, const void* data, size_t n) { return false; }
    virtual bool audioStart() { return false; }        // запустить аудиобекенд, тянущий audioMix()
    virtual void immersive() {}
};
