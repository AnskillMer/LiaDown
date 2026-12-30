// Общий игровой цикл для всех платформ.
#include "common.h"
#include "game.h"

int runGame(Platform& plat) {
    Game* game = new Game(plat);
    game->init();
    std::vector<TouchEvent> events;
    events.reserve(32);
    double last = plat.time();
    while (!plat.shouldQuit()) {
        events.clear();
        plat.poll(events);
        int w = 0, h = 0;
        if (!plat.beginFrame(w, h)) {
            plat.idle();
            last = plat.time();
            continue;
        }
        double now = plat.time();
        float dt = (float)(now - last);
        last = now;
        if (dt < 0.f) dt = 0.f;
        if (dt > 0.1f) dt = 0.1f;
        game->tick(dt, events, w, h);
        plat.endFrame();
    }
    delete game;
    return 0;
}
