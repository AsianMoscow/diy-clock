#pragma once

namespace HomeGraph {
constexpr int tabX = 138, pitch = 112;
constexpr int hit(int x, int y) {
    return y >= 280 ? 3 : y < 50 && x >= tabX - 3 && x < tabX + 3 * pitch - 3
        ? (x - tabX + 3) / pitch : -1;
}
void open();
bool tap(int x, int y);
}
