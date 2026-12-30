// LiaDown — платформа Android: NativeActivity (без Java-кода) + EGL/OpenGL ES 3.0 + AAudio.
// Поток рендера крутит общий игровой цикл runGame(); колбэки жизненного цикла и ввод
// приходят из UI-потока и общаются с ним через мьютекс/условие.
#include "common.h"
#include "game.h"
#include "audio.h"

#include <android/native_activity.h>
#include <android/native_window.h>
#include <android/input.h>
#include <android/keycodes.h>
#include <android/asset_manager.h>
#include <android/log.h>
#include <android/looper.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <aaudio/AAudio.h>
#include <jni.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>

int runGame(Platform& plat);

void LOGI(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    __android_log_vprint(ANDROID_LOG_INFO, "LiaDown", fmt, ap);
    va_end(ap);
}

#ifndef EGL_OPENGL_ES3_BIT
#define EGL_OPENGL_ES3_BIT 0x00000040
#endif

// ============================ JNI-помощники (UI-поток) ============================
static JNIEnv* getEnv(ANativeActivity* a, bool& attached) {
    attached = false;
    if (!a || !a->vm) return nullptr;
    JNIEnv* env = a->env;
    if (env) return env;
    if (a->vm->GetEnv((void**)&env, JNI_VERSION_1_6) == JNI_OK && env) return env;
    if (a->vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return nullptr;
    attached = true;
    return env;
}

// Полноэкранный «immersion»: скрыть системные панели + не гасить экран. Вызывать из UI-потока.
static void applyImmersive(ANativeActivity* a) {
    if (!a || !a->clazz) return;
    bool attached = false;
    JNIEnv* env = getEnv(a, attached);
    if (!env) return;
    jclass actCls = env->GetObjectClass(a->clazz);
    if (actCls) {
        jmethodID getWindow = env->GetMethodID(actCls, "getWindow", "()Landroid/view/Window;");
        jobject win = getWindow ? env->CallObjectMethod(a->clazz, getWindow) : nullptr;
        if (win) {
            jclass winCls = env->GetObjectClass(win);
            if (winCls) {
                // FLAG_KEEP_SCREEN_ON = 0x00000080
                jmethodID addFlags = env->GetMethodID(winCls, "addFlags", "(I)V");
                if (addFlags) env->CallVoidMethod(win, addFlags, (jint)0x00000080);
                jmethodID getDecor = env->GetMethodID(winCls, "getDecorView", "()Landroid/view/View;");
                jobject decor = getDecor ? env->CallObjectMethod(win, getDecor) : nullptr;
                if (decor) {
                    jclass viewCls = env->GetObjectClass(decor);
                    if (viewCls) {
                        jmethodID setVis = env->GetMethodID(viewCls, "setSystemUiVisibility", "(I)V");
                        if (setVis) {
                            const jint flags = 0x00000002 /*HIDE_NAVIGATION*/ | 0x00000004 /*FULLSCREEN*/ |
                                               0x00000100 /*LAYOUT_STABLE*/ | 0x00000200 /*LAYOUT_HIDE_NAVIGATION*/ |
                                               0x00000400 /*LAYOUT_FULLSCREEN*/ | 0x00001000 /*IMMERSIVE_STICKY*/;
                            env->CallVoidMethod(decor, setVis, flags);
                        }
                        env->DeleteLocalRef(viewCls);
                    }
                    env->DeleteLocalRef(decor);
                }
                env->DeleteLocalRef(winCls);
            }
            env->DeleteLocalRef(win);
        }
        env->DeleteLocalRef(actCls);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (attached) a->vm->DetachCurrentThread();
}

// ============================ платформа ============================
struct AndroidPlatform : Platform {
    ANativeActivity* act = nullptr;
    AAssetManager* mgr = nullptr;
    std::string dataDir;

    pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t cv;
    pthread_t thread;
    bool threadStarted = false, threadDone = false;

    ANativeWindow* window = nullptr;
    int winW = 0, winH = 0;
    bool paused = true;
    bool quit = false;
    bool needRelease = false;

    // EGL — используется только потоком рендера
    EGLDisplay dpy = EGL_NO_DISPLAY;
    EGLSurface surf = EGL_NO_SURFACE;
    EGLContext ctx = EGL_NO_CONTEXT;
    EGLConfig cfg = nullptr;

    std::vector<TouchEvent> pending;

    // ввод: отдельный поток с ALooper, к которому привязана AInputQueue (см. onInputQueueCreated)
    ALooper* inputLooper = nullptr; // под mu
    AInputQueue* looperQueue = nullptr; // под mu
    pthread_t inputThread;
    bool inputRunning = false, inputStarted = false;

    // вибрация (JNI)
    jobject vibrator = nullptr;
    jclass vibEffectCls = nullptr;
    jmethodID mkVibEffect = nullptr;
    jmethodID mVibrate = nullptr;
    bool vibTried = false;

    // звук (AAudio)
    AAudioStream* stream = nullptr;
    pthread_t audioThread;
    bool audioRunning = false, audioStarted = false;
    int sampleRate = 48000;

    AndroidPlatform() {
        pthread_condattr_t ca;
        pthread_condattr_init(&ca);
        pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
        pthread_cond_init(&cv, &ca);
        pthread_condattr_destroy(&ca);
    }

    // ---------------- Platform: ассеты, файлы, время ----------------
    bool asset(const char* name, std::vector<uint8_t>& out) override {
        if (!mgr) return false;
        AAsset* a = AAssetManager_open(mgr, name, AASSET_MODE_BUFFER);
        if (!a) { LOGI("Android: ассет не найден: %s", name); return false; }
        off_t len = AAsset_getLength(a);
        if (len <= 0) { AAsset_close(a); return false; }
        out.resize((size_t)len);
        int rd = AAsset_read(a, out.data(), (size_t)len);
        AAsset_close(a);
        if (rd != (int)len) { out.clear(); return false; }
        LOGI("Android: загружен ассет %s (%d байт)", name, (int)len);
        return true;
    }
    void log(const char* fmt, ...) override {
        va_list ap; va_start(ap, fmt);
        __android_log_vprint(ANDROID_LOG_INFO, "LiaDown", fmt, ap);
        va_end(ap);
    }
    double time() override {
        timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
    }
    bool loadData(const char* name, void* out, size_t n) override {
        std::string path = dataDir + "/" + name;
        FILE* f = fopen(path.c_str(), "rb");
        if (!f) return false;
        size_t rd = fread(out, 1, n, f);
        fclose(f);
        return rd == n;
    }
    bool saveData(const char* name, const void* data, size_t n) override {
        if (dataDir.empty()) return false;
        std::string path = dataDir + "/" + name;
        FILE* f = fopen(path.c_str(), "wb");
        if (!f) return false;
        size_t wr = fwrite(data, 1, n, f);
        fclose(f);
        return wr == n;
    }

    // ---------------- Platform: события ----------------
    void poll(std::vector<TouchEvent>& out) override {
        pthread_mutex_lock(&mu);
        for (const TouchEvent& e : pending) out.push_back(e);
        pending.clear();
        pthread_mutex_unlock(&mu);
    }

    void pushEvent(const TouchEvent& e) {
        pthread_mutex_lock(&mu);
        if (pending.size() < 256) pending.push_back(e);
        pthread_mutex_unlock(&mu);
    }

    // ---------------- Platform: кадр ----------------
    bool beginFrame(int& w, int& h) override {
        pthread_mutex_lock(&mu);
        releaseSurfaceIfNeededLocked();
        if (!window || paused || quit) {
            pthread_mutex_unlock(&mu);
            return false;
        }
        if (surf == EGL_NO_SURFACE && !createSurfaceLocked()) {
            pthread_mutex_unlock(&mu);
            return false;
        }
        w = winW;
        h = winH;
        pthread_mutex_unlock(&mu);
        return true;
    }
    void endFrame() override {
        if (dpy != EGL_NO_DISPLAY && surf != EGL_NO_SURFACE) eglSwapBuffers(dpy, surf);
        pthread_mutex_lock(&mu);
        releaseSurfaceIfNeededLocked();
        pthread_mutex_unlock(&mu);
    }
    void idle() override {
        pthread_mutex_lock(&mu);
        releaseSurfaceIfNeededLocked();
        if (!window || paused) {
            timespec ts;
            clock_gettime(CLOCK_MONOTONIC, &ts);
            ts.tv_nsec += 6 * 1000000;
            if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
            pthread_cond_timedwait(&cv, &mu, &ts);
        }
        pthread_mutex_unlock(&mu);
    }
    bool shouldQuit() override {
        return __atomic_load_n(&quit, __ATOMIC_ACQUIRE);
    }
    void finish() override {
        quit = true;
        if (act) ANativeActivity_finish(act);
    }
    void immersive() override {
        // вызывается из потока рендера: применяем на UI-потоке через onWindowFocusChanged/onResume
    }

    // ---------------- EGL (поток рендера) ----------------
    bool initEGL() {
        dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        EGLint maj = 0, min = 0;
        if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &maj, &min)) {
            LOGI("Android: eglInitialize failed (%x)", eglGetError());
            dpy = EGL_NO_DISPLAY;
            return false;
        }
        const EGLint cfgAttr[] = {
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
            EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
            EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
            EGL_DEPTH_SIZE, 24,
            EGL_NONE
        };
        EGLint num = 0;
        if (!eglChooseConfig(dpy, cfgAttr, &cfg, 1, &num) || num < 1) {
            LOGI("Android: eglChooseConfig failed (%x)", eglGetError());
            return false;
        }
        const EGLint ctxAttr[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
        ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttr);
        if (ctx == EGL_NO_CONTEXT) {
            LOGI("Android: eglCreateContext failed (%x)", eglGetError());
            return false;
        }
        LOGI("Android: EGL %d.%d, контекст ES 3 создан", (int)maj, (int)min);
        return true;
    }

    // под mu
    bool createSurfaceLocked() {
        if (dpy == EGL_NO_DISPLAY || ctx == EGL_NO_CONTEXT || !window) return false;
        EGLint fmt = 0;
        eglGetConfigAttrib(dpy, cfg, EGL_NATIVE_VISUAL_ID, &fmt);
        ANativeWindow_setBuffersGeometry(window, winW, winH, fmt);
        EGLSurface s = eglCreateWindowSurface(dpy, cfg, window, nullptr);
        if (s == EGL_NO_SURFACE) {
            LOGI("Android: eglCreateWindowSurface failed (%x)", eglGetError());
            return false;
        }
        if (!eglMakeCurrent(dpy, s, s, ctx)) {
            LOGI("Android: eglMakeCurrent failed (%x)", eglGetError());
            eglDestroySurface(dpy, s);
            return false;
        }
        surf = s;
        eglSwapInterval(dpy, 1);
        LOGI("Android: поверхность %dx%d готова", winW, winH);
        return true;
    }

    // под mu
    void releaseSurfaceIfNeededLocked() {
        if (!needRelease) return;
        if (surf != EGL_NO_SURFACE && dpy != EGL_NO_DISPLAY) {
            eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            eglDestroySurface(dpy, surf);
            surf = EGL_NO_SURFACE;
        }
        needRelease = false;
        pthread_cond_broadcast(&cv);
    }

    // ---------------- вибрация ----------------
    void vibrate(int ms) override {
        if (!act || !act->clazz || ms <= 0) return;
        bool attached = false;
        JNIEnv* env = getEnv(act, attached);
        if (!env) return;
        if (!vibTried) {
            vibTried = true;
            jclass ctxCls = env->GetObjectClass(act->clazz);
            if (ctxCls) {
                jmethodID getSys = env->GetMethodID(ctxCls, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;");
                if (getSys) {
                    jstring nm = env->NewStringUTF("vibrator");
                    jobject v = env->CallObjectMethod(act->clazz, getSys, nm);
                    if (nm) env->DeleteLocalRef(nm);
                    if (v) {
                        jclass vCls = env->GetObjectClass(v);
                        mVibrate = vCls ? env->GetMethodID(vCls, "vibrate", "(Landroid/os/VibrationEffect;)V") : nullptr;
                        vibEffectCls = env->FindClass("android/os/VibrationEffect");
                        if (vibEffectCls) mkVibEffect = env->GetStaticMethodID(vibEffectCls, "createOneShot", "(JI)Landroid/os/VibrationEffect;");
                        vibrator = env->NewGlobalRef(v);
                        if (vCls) env->DeleteLocalRef(vCls);
                        env->DeleteLocalRef(v);
                    }
                }
                env->DeleteLocalRef(ctxCls);
            }
            if (env->ExceptionCheck()) env->ExceptionClear();
        }
        if (vibrator && mVibrate && mkVibEffect && vibEffectCls) {
            jobject eff = env->CallStaticObjectMethod(vibEffectCls, mkVibEffect, (jlong)ms, (jint)(-1));
            if (eff) {
                env->CallVoidMethod(vibrator, mVibrate, eff);
                env->DeleteLocalRef(eff);
            }
            if (env->ExceptionCheck()) env->ExceptionClear();
        }
        if (attached) act->vm->DetachCurrentThread();
    }

    // ---------------- звук (AAudio) ----------------
    static void* audioThreadFn(void* arg) {
        AndroidPlatform* p = (AndroidPlatform*)arg;
        const int CH = 2, FR = 480; // 10 мс при 48 кГц
        std::vector<float> buf((size_t)CH * FR);
        while (__atomic_load_n(&p->audioRunning, __ATOMIC_ACQUIRE)) {
            audioMix(buf.data(), FR, CH, p->sampleRate);
            int off = 0;
            while (off < FR && __atomic_load_n(&p->audioRunning, __ATOMIC_ACQUIRE)) {
                int32_t wr = AAudioStream_write(p->stream, buf.data() + (size_t)off * CH, FR - off, 200000000LL);
                if (wr < 0) {
                    if (wr == AAUDIO_ERROR_DISCONNECTED) break;
                    usleep(2000);
                    break;
                }
                off += wr;
            }
        }
        return nullptr;
    }
    bool audioStart() override {
        if (audioStarted) return true;
        audioStarted = true;
        AAudioStreamBuilder* b = nullptr;
        if (AAudio_createStreamBuilder(&b) != AAUDIO_OK || !b) { LOGI("AAudio: нет билдера"); return false; }
        AAudioStreamBuilder_setDirection(b, AAUDIO_DIRECTION_OUTPUT);
        AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        AAudioStreamBuilder_setSharingMode(b, AAUDIO_SHARING_MODE_SHARED);
        AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_FLOAT);
        AAudioStreamBuilder_setChannelCount(b, 2);
        AAudioStreamBuilder_setSampleRate(b, 48000);
        AAudioStream* s = nullptr;
        aaudio_result_t res = AAudioStreamBuilder_openStream(b, &s);
        AAudioStreamBuilder_delete(b);
        if (res != AAUDIO_OK || !s) { LOGI("AAudio: openStream failed (%d)", (int)res); return false; }
        int sr = AAudioStream_getSampleRate(s);
        if (sr > 8000 && sr < 192000) sampleRate = sr;
        if (AAudioStream_requestStart(s) != AAUDIO_OK) {
            LOGI("AAudio: requestStart failed");
            AAudioStream_close(s);
            return false;
        }
        stream = s;
        __atomic_store_n(&audioRunning, true, __ATOMIC_RELEASE);
        if (pthread_create(&audioThread, nullptr, audioThreadFn, this) != 0) {
            __atomic_store_n(&audioRunning, false, __ATOMIC_RELEASE);
            return false;
        }
        LOGI("AAudio: запущен, %d Гц, стерео", sampleRate);
        return true;
    }
    void stopAudio() {
        __atomic_store_n(&audioRunning, false, __ATOMIC_RELEASE);
        if (stream) AAudioStream_requestStop(stream);
        if (stream) pthread_join(audioThread, nullptr);
        if (stream) { AAudioStream_close(stream); stream = nullptr; }
    }
};

// ============================ колбэки жизненного цикла ============================
static void cbWindowCreated(ANativeActivity* a, ANativeWindow* w) {
    AndroidPlatform* p = (AndroidPlatform*)a->instance;
    if (!p) return;
    pthread_mutex_lock(&p->mu);
    if (p->surf != EGL_NO_SURFACE) p->needRelease = true; // старая поверхность от прошлого окна
    p->window = w;
    p->winW = ANativeWindow_getWidth(w);
    p->winH = ANativeWindow_getHeight(w);
    LOGI("Android: окно создано %dx%d", p->winW, p->winH);
    pthread_cond_broadcast(&p->cv);
    pthread_mutex_unlock(&p->mu);
}
static void cbWindowResized(ANativeActivity* a, ANativeWindow* w) {
    AndroidPlatform* p = (AndroidPlatform*)a->instance;
    if (!p) return;
    pthread_mutex_lock(&p->mu);
    int nw = ANativeWindow_getWidth(w), nh = ANativeWindow_getHeight(w);
    if (nw != p->winW || nh != p->winH) {
        p->winW = nw; p->winH = nh;
        p->window = w;
        p->needRelease = true; // пересоздать EGL-поверхность под новый размер
        LOGI("Android: окно изменено %dx%d", nw, nh);
        pthread_cond_broadcast(&p->cv);
    }
    pthread_mutex_unlock(&p->mu);
}
static void cbWindowDestroyed(ANativeActivity* a, ANativeWindow* w) {
    (void)w;
    AndroidPlatform* p = (AndroidPlatform*)a->instance;
    if (!p) return;
    pthread_mutex_lock(&p->mu);
    p->window = nullptr;
    p->winW = p->winH = 0;
    p->needRelease = true;
    pthread_cond_broadcast(&p->cv);
    // ждём, пока поток рендера отпустит EGL-поверхность (окно вот-вот станет невалидным)
    while (p->needRelease && !p->threadDone) pthread_cond_wait(&p->cv, &p->mu);
    pthread_mutex_unlock(&p->mu);
}
static void cbPause(ANativeActivity* a) {
    AndroidPlatform* p = (AndroidPlatform*)a->instance;
    if (!p) return;
    pthread_mutex_lock(&p->mu);
    p->paused = true;
    pthread_mutex_unlock(&p->mu);
}
static void cbResume(ANativeActivity* a) {
    AndroidPlatform* p = (AndroidPlatform*)a->instance;
    if (!p) return;
    pthread_mutex_lock(&p->mu);
    p->paused = false;
    pthread_cond_broadcast(&p->cv);
    pthread_mutex_unlock(&p->mu);
    applyImmersive(a);
}
static void cbFocus(ANativeActivity* a, int hasFocus) {
    if (hasFocus) applyImmersive(a);
}
static void cbStart(ANativeActivity* a) { (void)a; }
static void cbStop(ANativeActivity* a) { (void)a; }
static void cbConfigChanged(ANativeActivity* a) { (void)a; }
static void cbLowMemory(ANativeActivity* a) { (void)a; }
static void* cbSaveState(ANativeActivity* a, size_t* outLen) { (void)a; if (outLen) *outLen = 0; return nullptr; }

static int32_t cbInput(ANativeActivity* a, AInputEvent* ev);

// Поток ввода: ALooper + привязанная AInputQueue; все события складываются в pending под mu.
static int inputLooperCb(int fd, int events, void* data) {
    (void)fd; (void)events;
    AndroidPlatform* p = (AndroidPlatform*)data;
    AInputEvent* ev = nullptr;
    while (AInputQueue_getEvent(p->looperQueue, &ev) >= 0) {
        if (AInputQueue_preDispatchEvent(p->looperQueue, ev)) continue;
        int32_t handled = cbInput(p->act, ev);
        AInputQueue_finishEvent(p->looperQueue, ev, handled);
    }
    return 1; // остаёмся в looper
}

static void* inputThreadMain(void* arg) {
    AndroidPlatform* p = (AndroidPlatform*)arg;
    ALooper* looper = ALooper_prepare(ALOOPER_PREPARE_ALLOW_NON_CALLBACKS);
    pthread_mutex_lock(&p->mu);
    p->inputLooper = looper;
    bool run = p->inputRunning;
    AInputQueue* q = p->looperQueue;
    pthread_mutex_unlock(&p->mu);
    if (run && q) AInputQueue_attachLooper(q, looper, ALOOPER_POLL_CALLBACK, inputLooperCb, p);
    while (__atomic_load_n(&p->inputRunning, __ATOMIC_ACQUIRE)) {
        ALooper_pollOnce(-1, nullptr, nullptr, nullptr);
    }
    if (q) AInputQueue_detachLooper(q);
    pthread_mutex_lock(&p->mu);
    p->inputLooper = nullptr;
    pthread_mutex_unlock(&p->mu);
    return nullptr;
}

static void stopInput(AndroidPlatform* p) {
    pthread_mutex_lock(&p->mu);
    bool wasStarted = p->inputStarted;
    __atomic_store_n(&p->inputRunning, false, __ATOMIC_RELEASE);
    ALooper* looper = p->inputLooper;
    p->inputStarted = false;
    pthread_mutex_unlock(&p->mu);
    if (looper) ALooper_wake(looper);
    if (wasStarted) pthread_join(p->inputThread, nullptr);
    pthread_mutex_lock(&p->mu);
    p->looperQueue = nullptr;
    pthread_mutex_unlock(&p->mu);
}

static void cbInputQueueCreated(ANativeActivity* a, AInputQueue* queue) {
    AndroidPlatform* p = (AndroidPlatform*)a->instance;
    if (!p) return;
    stopInput(p); // на всякий случай, если предыдущая очередь не была уничтожена
    pthread_mutex_lock(&p->mu);
    p->looperQueue = queue;
    __atomic_store_n(&p->inputRunning, true, __ATOMIC_RELEASE);
    bool ok = pthread_create(&p->inputThread, nullptr, inputThreadMain, p) == 0;
    p->inputStarted = ok;
    if (!ok) {
        __atomic_store_n(&p->inputRunning, false, __ATOMIC_RELEASE);
        p->looperQueue = nullptr;
    }
    pthread_mutex_unlock(&p->mu);
    if (!ok) LOGI("Android: не удалось запустить поток ввода");
}

static void cbInputQueueDestroyed(ANativeActivity* a, AInputQueue* queue) {
    (void)queue;
    AndroidPlatform* p = (AndroidPlatform*)a->instance;
    if (!p) return;
    stopInput(p);
}

static int32_t cbInput(ANativeActivity* a, AInputEvent* ev) {
    AndroidPlatform* p = (AndroidPlatform*)a->instance;
    if (!p) return 0;
    const int32_t type = AInputEvent_getType(ev);
    if (type == AINPUT_EVENT_TYPE_KEY) {
        const int32_t kc = AKeyEvent_getKeyCode(ev);
        const int32_t act = AKeyEvent_getAction(ev);
        if (kc == AKEYCODE_BACK) {
            if (act == AKEY_EVENT_ACTION_DOWN && AKeyEvent_getRepeatCount(ev) == 0) {
                TouchEvent e; e.type = TouchEvent::BACK;
                p->pushEvent(e);
            }
            return 1; // поглощаем всегда: «Назад» — игровая кнопка (пауза/меню)
        }
        return 0;
    }
    if (type == AINPUT_EVENT_TYPE_MOTION) {
        const int32_t action = AMotionEvent_getAction(ev);
        const int32_t masked = action & AMOTION_EVENT_ACTION_MASK;
        const size_t idx = (size_t)((action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT);
        const size_t n = AMotionEvent_getPointerCount(ev);
        auto make = [&](TouchEvent::Type tp, size_t i) {
            TouchEvent e;
            e.type = tp;
            e.id = (int)AMotionEvent_getPointerId(ev, i);
            e.x = AMotionEvent_getX(ev, i);
            e.y = AMotionEvent_getY(ev, i);
            p->pushEvent(e);
        };
        switch (masked) {
            case AMOTION_EVENT_ACTION_DOWN:
            case AMOTION_EVENT_ACTION_POINTER_DOWN:
                if (idx < n) make(TouchEvent::DOWN, idx);
                break;
            case AMOTION_EVENT_ACTION_UP:
            case AMOTION_EVENT_ACTION_POINTER_UP:
                if (idx < n) make(TouchEvent::UP, idx);
                break;
            case AMOTION_EVENT_ACTION_MOVE:
                for (size_t i = 0; i < n; i++) make(TouchEvent::MOVE, i);
                break;
            case AMOTION_EVENT_ACTION_CANCEL:
                for (size_t i = 0; i < n; i++) make(TouchEvent::CANCEL, i);
                break;
            default:
                // ACTION_OUTSIDE и пр. игнорируем
                break;
        }
        return 1;
    }
    return 0;
}

static void cbDestroy(ANativeActivity* a) {
    AndroidPlatform* p = (AndroidPlatform*)a->instance;
    if (!p) return;
    pthread_mutex_lock(&p->mu);
    p->quit = true;
    p->needRelease = true;
    pthread_cond_broadcast(&p->cv);
    pthread_mutex_unlock(&p->mu);
    if (p->threadStarted) pthread_join(p->thread, nullptr);
    stopInput(p);
    p->stopAudio();
    // освобождаем JNI-ссылки
    bool attached = false;
    JNIEnv* env = getEnv(a, attached);
    if (env) {
        if (p->vibrator) env->DeleteGlobalRef(p->vibrator);
        if (p->vibEffectCls) env->DeleteGlobalRef(p->vibEffectCls);
        if (attached) a->vm->DetachCurrentThread();
    }
    a->instance = nullptr;
    delete p;
}

// ============================ поток рендера ============================
static void* renderThreadMain(void* arg) {
    AndroidPlatform* p = (AndroidPlatform*)arg;
    // ждём первую поверхность: без неё нельзя сделать GL-контекст текущим
    pthread_mutex_lock(&p->mu);
    while (!p->quit && !(p->window && !p->paused)) pthread_cond_wait(&p->cv, &p->mu);
    bool ok = !p->quit && p->window;
    pthread_mutex_unlock(&p->mu);

    if (ok && p->initEGL()) {
        pthread_mutex_lock(&p->mu);
        bool surfOk = false;
        if (p->window && !p->paused) {
            p->needRelease = false;
            surfOk = p->createSurfaceLocked();
        }
        pthread_mutex_unlock(&p->mu);
        if (surfOk) runGame(*p);
        else LOGI("Android: не удалось создать EGL-поверхность при старте");
    } else if (ok) {
        LOGI("Android: EGL не инициализирован");
    }

    // чистим EGL (после runGame контекст уже не нужен)
    if (p->dpy != EGL_NO_DISPLAY) {
        if (p->surf != EGL_NO_SURFACE) {
            eglMakeCurrent(p->dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            eglDestroySurface(p->dpy, p->surf);
            p->surf = EGL_NO_SURFACE;
        }
        if (p->ctx != EGL_NO_CONTEXT) eglDestroyContext(p->dpy, p->ctx);
        eglTerminate(p->dpy);
        p->dpy = EGL_NO_DISPLAY;
    }
    pthread_mutex_lock(&p->mu);
    p->threadDone = true;
    p->needRelease = false;
    pthread_cond_broadcast(&p->cv);
    pthread_mutex_unlock(&p->mu);
    return nullptr;
}

// ============================ точка входа NativeActivity ============================
extern "C" void ANativeActivity_onCreate(ANativeActivity* activity, void* savedState, size_t savedStateSize) {
    (void)savedState; (void)savedStateSize;
    AndroidPlatform* p = new AndroidPlatform();
    p->act = activity;
    p->mgr = activity->assetManager;
    if (activity->internalDataPath) p->dataDir = activity->internalDataPath;
    activity->instance = p;

    // WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON (0x80) | FLAG_FULLSCREEN (0x400):
    // в NDK нет именованных констант AWINDOW_FLAG_*, поэтому задаём численно.
    ANativeActivity_setWindowFlags(activity, 0x00000080u | 0x00000400u, 0);

    if (activity->callbacks) {
        activity->callbacks->onNativeWindowCreated = cbWindowCreated;
        activity->callbacks->onNativeWindowResized = cbWindowResized;
        activity->callbacks->onNativeWindowDestroyed = cbWindowDestroyed;
        activity->callbacks->onPause = cbPause;
        activity->callbacks->onResume = cbResume;
        activity->callbacks->onWindowFocusChanged = cbFocus;
        activity->callbacks->onStart = cbStart;
        activity->callbacks->onStop = cbStop;
        activity->callbacks->onConfigurationChanged = cbConfigChanged;
        activity->callbacks->onContentRectChanged = nullptr;
        activity->callbacks->onLowMemory = cbLowMemory;
        activity->callbacks->onSaveInstanceState = cbSaveState;
        activity->callbacks->onInputQueueCreated = cbInputQueueCreated;
        activity->callbacks->onInputQueueDestroyed = cbInputQueueDestroyed;
        activity->callbacks->onDestroy = cbDestroy;
    }
    p->threadStarted = (pthread_create(&p->thread, nullptr, renderThreadMain, p) == 0);
    if (!p->threadStarted) {
        LOGI("Android: не удалось запустить поток рендера");
        ANativeActivity_finish(activity);
    }
}
