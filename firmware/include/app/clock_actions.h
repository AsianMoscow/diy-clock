#pragma once

namespace ClockActions {
constexpr int globeX = 350, globeW = 36, timerX = 390, timerW = 84;
constexpr int bellX = 382, bellRunX = 302, bellW = 44;
constexpr int network = 1, bell = 2, timer = 7;
constexpr int hit(int x, int y, bool running) {
    if (y >= 56) return -1;
    if (running && x >= timerX - 2) return timer;
    int bx = running ? bellRunX : bellX;
    int globeHit = running ? globeX - 4 : 424;
    if (x >= bx - 4 && x < globeHit) return bell;
    return x >= globeHit ? network : -1;
}
}
