#pragma once

namespace ClockActions {
constexpr int timerX = 418, timerW = 56;
constexpr int globeW(bool running) { return running ? 32 : 36; }
constexpr int bellW(bool running) { return running ? 32 : 40; }
constexpr int globeX(bool running) { return running ? 384 : 438; }
constexpr int bellX(bool running) { return running ? 350 : 394; }
constexpr int network = 1, bell = 2, timer = 7;
constexpr int hit(int x, int y, bool running) {
    if (y >= 56) return -1;
    if (running && x >= timerX - 1) return timer;
    int bx = bellX(running);
    int globeHit = globeX(running) - 1;
    if (x >= bx - 4 && x < globeHit) return bell;
    return x >= globeHit && (!running || x < timerX - 1) ? network : -1;
}
static_assert(hit(350, 20, true) == bell && hit(384, 20, true) == network &&
              hit(418, 20, true) == timer, "Касания при работающем таймере");
static_assert(hit(394, 20, false) == bell && hit(438, 20, false) == network &&
              hit(474, 20, false) == network && hit(438, 56, false) == -1,
              "Касания без таймера");
}
