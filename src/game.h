#pragma once
#include "common.h"

class Game {
public:
    explicit Game(Platform& plat);
    ~Game();
    void init();
    // Обрабатывает ввод, обновляет состояние и рисует кадр. w,h — размер поверхности в пикселях.
    void tick(float dt, std::vector<TouchEvent>& events, int w, int h);
private:
    struct Impl;
    Impl* impl;
};
