#pragma once

namespace ClockActions {
constexpr int globeX = 350, globeW = 36, timerX = 390, timerW = 84;
constexpr int network = 1, timer = 7;
constexpr int hit(int x, int y, bool running) {
    return y >= 56 ? -1 :
           running && x >= timerX - 2 ? timer :
           x >= (running ? globeX - 4 : 424) ? network : -1;
}
}
