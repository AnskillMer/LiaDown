// Десктопный харнесс для отладки: EGL pbuffer + скриптовый ввод + скриншоты (PPM).
// Запуск: liadown_desktop <script.txt> [outDir]
// Команды скрипта (координаты — в design-пикселях 1280x720):
//   wait N                 — пропустить N кадров
//   down id x y / move id x y / up id x y — касание (id 0..9)
//   tap x y                — короткое касание (down+up в одном кадре)
//   hold id x y / release id x y — нажать и позже отпустить
//   back                   — системная кнопка «Назад»
//   shot name              — сохранить кадр в <outDir>/name.ppm
//   quit                   — выйти
// Переменные окружения: LD_W, LD_H (размер кадра), LD_ASSETS (папка ассетов),
//   LD_DATA (папка настроек), LD_DT (фиксированный шаг), LD_STAY=1 (не выходить после скрипта).
#include "common.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <cstdarg>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <sstream>
#include <unistd.h>
#include <sys/stat.h>

int runGame(Platform& plat);

void LOGI(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "[ld] ");
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}

#ifndef EGL_OPENGL_ES3_BIT
#define EGL_OPENGL_ES3_BIT 0x00000040
#endif

class DesktopPlatform : public Platform {
public:
    EGLDisplay dpy = EGL_NO_DISPLAY;
    EGLContext ctx = EGL_NO_CONTEXT;
    EGLSurface surf = EGL_NO_SURFACE;
    int w = 1280, h = 720;
    double simTime = 0, fixedDt = 1.0 / 60.0;
    std::vector<TouchEvent> queue;
    std::deque<std::string> cmds;
    int waitFrames = 0;
    bool quitFlag = false, scriptDone = false, stay = false;
    std::string outDir = ".", assetDir = "assets", dataDir = "/tmp/opencode/liadown_data";
    std::string pendingShot;
    int shotsSaved = 0;

    bool initEGL() {
        dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        EGLint maj = 0, min = 0;
        if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &maj, &min)) {
            LOGI("eglInitialize failed");
            return false;
        }
        EGLint cfgAttr[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
                            EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
                            EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8, EGL_NONE};
        EGLConfig cfg;
        EGLint n = 0;
        if (!eglChooseConfig(dpy, cfgAttr, &cfg, 1, &n) || n < 1) {
            LOGI("eglChooseConfig failed (no ES3 pbuffer config)");
            return false;
        }
        EGLint pb[] = {EGL_WIDTH, w, EGL_HEIGHT, h, EGL_NONE};
        surf = eglCreatePbufferSurface(dpy, cfg, pb);
        if (surf == EGL_NO_SURFACE) { LOGI("eglCreatePbufferSurface failed: %x", eglGetError()); return false; }
        eglBindAPI(EGL_OPENGL_ES_API);
        EGLint ca[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
        ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ca);
        if (ctx == EGL_NO_CONTEXT) { LOGI("eglCreateContext failed: %x", eglGetError()); return false; }
        if (!eglMakeCurrent(dpy, surf, surf, ctx)) { LOGI("eglMakeCurrent failed: %x", eglGetError()); return false; }
        LOGI("EGL %d.%d, GL: %s | %s", maj, min, (const char*)glGetString(GL_VERSION), (const char*)glGetString(GL_RENDERER));
        return true;
    }

    void loadScript(const std::string& path) {
        std::ifstream f(path);
        if (!f) { LOGI("cannot open script %s", path.c_str()); return; }
        std::string line;
        while (std::getline(f, line)) {
            size_t p = line.find('#');
            if (p != std::string::npos) line = line.substr(0, p);
            size_t a = line.find_first_not_of(" \t\r\n");
            if (a == std::string::npos) continue;
            size_t b = line.find_last_not_of(" \t\r\n");
            cmds.push_back(line.substr(a, b - a + 1));
        }
    }

    Vec2 toPix(float x, float y) const {
        float s = (float)h / 720.f;
        return Vec2(x * s, y * s);
    }

    bool asset(const char* name, std::vector<uint8_t>& out) override {
        std::string path = assetDir + "/" + name;
        FILE* f = fopen(path.c_str(), "rb");
        if (!f) return false;
        fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
        out.assign((size_t)std::max(0L, sz), 0);
        if (sz > 0) { size_t rd = fread(out.data(), 1, out.size(), f); (void)rd; }
        fclose(f);
        return true;
    }
    void log(const char* fmt, ...) override {
        va_list ap; va_start(ap, fmt); fprintf(stderr, "[ld] "); vfprintf(stderr, fmt, ap); fputc('\n', stderr); va_end(ap);
    }
    double time() override { return simTime; }
    bool beginFrame(int& ow, int& oh) override {
        if (quitFlag) return false;
        ow = w; oh = h;
        return true;
    }
    void endFrame() override {
        if (!pendingShot.empty()) { saveShot(pendingShot); pendingShot.clear(); }
        glFinish();
        simTime += fixedDt;
        if (scriptDone && pendingShot.empty() && !stay) quitFlag = true;
    }
    bool shouldQuit() override { return quitFlag; }
    void finish() override { quitFlag = true; }
    void vibrate(int ms) override { (void)ms; }
    void immersive() override {}
    bool audioStart() override { return false; }
    bool loadData(const char* name, void* out, size_t n) override {
        std::string path = dataDir + "/" + name;
        FILE* f = fopen(path.c_str(), "rb");
        if (!f) return false;
        size_t rd = fread(out, 1, n, f);
        fclose(f);
        return rd == n;
    }
    bool saveData(const char* name, const void* data, size_t n) override {
        mkdir(dataDir.c_str(), 0755);
        std::string path = dataDir + "/" + name;
        FILE* f = fopen(path.c_str(), "wb");
        if (!f) return false;
        size_t wr = fwrite(data, 1, n, f);
        fclose(f);
        return wr == n;
    }

    void poll(std::vector<TouchEvent>& out) override {
        for (const TouchEvent& e : queue) out.push_back(e);
        queue.clear();
        if (quitFlag) return;
        if (waitFrames > 0) { waitFrames--; return; }
        while (!cmds.empty() && !quitFlag) {
            std::string line = cmds.front();
            cmds.pop_front();
            std::istringstream ss(line);
            std::string cmd;
            ss >> cmd;
            if (cmd == "wait") {
                int n = 1; ss >> n;
                waitFrames = n;
                if (waitFrames > 0) return;
            } else if (cmd == "down" || cmd == "move" || cmd == "up") {
                int id = 0; float x = 0, y = 0;
                ss >> id >> x >> y;
                TouchEvent e;
                e.type = cmd == "down" ? TouchEvent::DOWN : (cmd == "move" ? TouchEvent::MOVE : TouchEvent::UP);
                e.id = id;
                Vec2 p = toPix(x, y);
                e.x = p.x; e.y = p.y;
                out.push_back(e);
            } else if (cmd == "tap") {
                float x = 0, y = 0; ss >> x >> y;
                Vec2 p = toPix(x, y);
                TouchEvent d; d.type = TouchEvent::DOWN; d.id = 0; d.x = p.x; d.y = p.y; out.push_back(d);
                TouchEvent u; u.type = TouchEvent::UP; u.id = 0; u.x = p.x; u.y = p.y; out.push_back(u);
            } else if (cmd == "hold") {
                int id = 0; float x = 0, y = 0; ss >> id >> x >> y;
                Vec2 p = toPix(x, y);
                TouchEvent d; d.type = TouchEvent::DOWN; d.id = id; d.x = p.x; d.y = p.y; out.push_back(d);
            } else if (cmd == "release") {
                int id = 0; float x = 0, y = 0; ss >> id >> x >> y;
                Vec2 p = toPix(x, y);
                TouchEvent u; u.type = TouchEvent::UP; u.id = id; u.x = p.x; u.y = p.y; out.push_back(u);
            } else if (cmd == "back") {
                TouchEvent e; e.type = TouchEvent::BACK; out.push_back(e);
            } else if (cmd == "shot") {
                std::string name = "shot"; ss >> name;
                pendingShot = name;
                break; // кадр снимется в конце этого кадра, следующие команды — со следующего
            } else if (cmd == "quit") {
                cmds.clear();
                break;
            } else {
                LOGI("script: unknown command '%s'", line.c_str());
            }
        }
        if (cmds.empty() && !scriptDone) {
            scriptDone = true;
            LOGI("script finished (%d shots)", shotsSaved);
        }
    }

    void saveShot(const std::string& name) {
        std::vector<uint8_t> px((size_t)w * h * 4);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        GLenum err = glGetError();
        if (err != GL_NO_ERROR) LOGI("glReadPixels error %x", err);
        std::string path = outDir + "/" + name;
        if (path.size() < 4 || path.substr(path.size() - 4) != ".ppm") path += ".ppm";
        FILE* f = fopen(path.c_str(), "wb");
        if (!f) { LOGI("cannot write %s", path.c_str()); return; }
        fprintf(f, "P6\n%d %d\n255\n", w, h);
        std::vector<uint8_t> row((size_t)w * 3);
        for (int y = h - 1; y >= 0; y--) {
            const uint8_t* src = &px[(size_t)y * w * 4];
            for (int x = 0; x < w; x++) {
                row[x * 3] = src[x * 4]; row[x * 3 + 1] = src[x * 4 + 1]; row[x * 3 + 2] = src[x * 4 + 2];
            }
            fwrite(row.data(), 1, row.size(), f);
        }
        fclose(f);
        shotsSaved++;
        LOGI("shot saved: %s", path.c_str());
    }
};

int main(int argc, char** argv) {
    DesktopPlatform plat;
    if (const char* s = getenv("LD_W")) plat.w = std::max(64, atoi(s));
    if (const char* s = getenv("LD_H")) plat.h = std::max(64, atoi(s));
    if (const char* s = getenv("LD_DT")) plat.fixedDt = atof(s);
    if (const char* s = getenv("LD_ASSETS")) plat.assetDir = s;
    if (const char* s = getenv("LD_DATA")) plat.dataDir = s;
    if (const char* s = getenv("LD_STAY")) plat.stay = atoi(s) != 0;
    if (argc >= 2) plat.loadScript(argv[1]);
    if (argc >= 3) plat.outDir = argv[2];
    mkdir(plat.dataDir.c_str(), 0755);
    if (!plat.initEGL()) return 1;
    return runGame(plat);
}
