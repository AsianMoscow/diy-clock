#include "app/app.h"

void garlandWire(uint16_t c) {                         // провисающий провод между крючками
    float span = (float)(XG_X1 - XG_X0) / XG_SPANS;
    for (int s = 0; s < XG_SPANS; s++) {
        int px = XG_X0 + (int)(span * s), py = 1;
        for (int k = 1; k <= 12; k++) {
            float tt = k / 12.0f;
            int x = XG_X0 + (int)(span * (s + tt)), y = 1 + (int)(XG_SAG * sinf(PI * tt));
            tft.drawLine(px, py, x, y, c);
            px = x;
            py = y;
        }
    }
}

void garlandPos(int i, int& x, int& y) {
    float span = (float)(XG_X1 - XG_X0) / XG_SPANS;
    int s = i / XG_PER_SPAN, k = i % XG_PER_SPAN;
    float tt = (k + 1) / (float)(XG_PER_SPAN + 1);
    x = XG_X0 + (int)(span * (s + tt));
    y = 1 + (int)(XG_SAG * sinf(PI * tt)) + 4;
}

void hangThread(int x, int top, int len) { tft.drawFastVLine(x, top, len, RGB(200, 170, 90)); }

void xmasBulb(int i, uint16_t c) {
    int x, y;
    garlandPos(i, x, y);
    tft.fillRect(x - 1, y - 4, 3, 2, RGB(150, 150, 150));
    tft.fillSmoothCircle(x, y, 3, c, C_BG);
}

void xmasBall(int cx, int cy, int r, uint16_t c) {
    tft.fillRect(cx - 3, cy - r - 4, 7, 5, RGB(210, 180, 90));
    tft.fillSmoothCircle(cx, cy, r, c, C_BG);
    tft.fillSmoothCircle(cx - r / 3, cy - r / 3, max(2, r / 4), lerp565(c, 0xFFFF, 170), c);
}

void smallFlower(int x, int y, uint16_t petal) {
    for (int k = 0; k < 5; k++) {
        float a = k * 2 * PI / 5;
        tft.fillSmoothCircle(x + cosf(a) * 3, y + sinf(a) * 3, 2, petal, C_BG);
    }
    tft.fillSmoothCircle(x, y, 2, RGB(255, 210, 60), petal);
}

void tulip(int x, int bloomY, int stemLen, uint16_t c) {
    tft.drawWideLine(x, bloomY + 6, x, bloomY + stemLen, 3, RGB(60, 150, 70), C_BG);           // стебель
    tft.fillTriangle(x, bloomY + stemLen - 8, x - 10, bloomY + 18, x - 2, bloomY + stemLen - 14, RGB(60, 150, 70));   // лист
    tft.fillTriangle(x, bloomY + stemLen - 18, x + 10, bloomY + 26, x + 2, bloomY + stemLen - 22, RGB(60, 150, 70));
    tft.fillSmoothCircle(x, bloomY + 4, 9, c, C_BG);                                            // бутон
    tft.fillTriangle(x - 9, bloomY + 4, x - 7, bloomY - 9, x - 1, bloomY + 2, c);                // лепестки-зубчики
    tft.fillTriangle(x - 4, bloomY + 2, x, bloomY - 11, x + 4, bloomY + 2, c);
    tft.fillTriangle(x + 9, bloomY + 4, x + 7, bloomY - 9, x + 1, bloomY + 2, c);
    tft.drawLine(x - 3, bloomY - 2, x - 3, bloomY + 9, lerp565(c, 0, 90));                      // объём
}

void bunting(const uint16_t* cols, int n) {
    garlandWire(RGB(150, 150, 150));
    const int cnt = 15;
    float step = (float)(XG_X1 - XG_X0 - 16) / (cnt - 1);
    for (int i = 0; i < cnt; i++) {
        int x = XG_X0 + 8 + (int)(step * i);
        float tt = fmodf((x - XG_X0) / ((float)(XG_X1 - XG_X0) / XG_SPANS), 1.0f);
        int y = 1 + (int)(XG_SAG * sinf(PI * tt));
        tft.fillTriangle(x - 7, y, x + 7, y, x, y + 10, cols[i % n]);
    }
}

void wavingFlag(int poleX, int top, const uint16_t* stripes, int n, float phase) {
    const int fw = 34, fh = 22;
    tft.fillRect(poleX + 1, top - 3, fw + 1, fh + 7, C_BG);               // стереть прошлое положение
    tft.drawWideLine(poleX, top - 4, poleX, top + 70, 2.5f, RGB(170, 140, 90), C_BG);   // древко
    tft.fillSmoothCircle(poleX, top - 5, 2, RGB(230, 200, 90), C_BG);
    for (int c = 0; c < fw; c++) {
        int off = (int)lroundf(sinf(phase + c * 0.28f) * 2.2f * c / fw);
        for (int k = 0; k < n; k++) {
            int y0 = top + off + k * fh / n, y1 = top + off + (k + 1) * fh / n;
            tft.drawFastVLine(poleX + 2 + c, y0, y1 - y0, stripes[k]);
        }
    }
}

void balloon(int cx, int cy, uint16_t c) {
    tft.fillRect(cx - 14, cy - 18, 29, 60, C_BG);                              // стереть прошлое
    tft.fillEllipse(cx, cy, 11, 14, c);
    tft.fillSmoothCircle(cx - 4, cy - 6, 3, lerp565(c, 0xFFFF, 160), c);       // блик
    tft.fillTriangle(cx, cy + 13, cx - 3, cy + 18, cx + 3, cy + 18, c);        // узелок
    int px = cx, py = cy + 18;
    for (int k = 1; k <= 8; k++) {                                             // ниточка волной
        int x = cx + (int)(sinf(k * 0.9f) * 2), y = cy + 18 + k * 3;
        tft.drawLine(px, py, x, y, RGB(200, 200, 200));
        px = x;
        py = y;
    }
}

void stGeorgeRibbon() {                                // георгиевская лента над цифрами
    const uint16_t orange = RGB(240, 140, 20), black = RGB(20, 20, 20);
    const int y0 = 1;
    for (int k = 0; k < 5; k++)
        tft.fillRect(XG_X0, y0 + k * 2, XG_X1 - XG_X0, 2, (k % 2) ? black : orange);
    tft.drawFastHLine(XG_X0, y0 + 10, XG_X1 - XG_X0, orange);
}

void carnation(int x, int bloomY, int stemLen) {
    tft.drawWideLine(x, bloomY + 6, x - 2, bloomY + stemLen, 2.5f, RGB(60, 140, 70), C_BG);
    tft.fillTriangle(x - 1, bloomY + 30, x - 11, bloomY + 22, x - 2, bloomY + 36, RGB(60, 140, 70));
    tft.fillSmoothCircle(x, bloomY, 9, RGB(200, 20, 40), C_BG);
    for (int k = 0; k < 8; k++) {                      // рваные края лепестков
        float a = k * PI / 4;
        tft.fillSmoothCircle(x + cosf(a) * 8, bloomY + sinf(a) * 7 - 2, 3, RGB(230, 40, 60), C_BG);
    }
    tft.fillTriangle(x - 4, bloomY + 8, x + 4, bloomY + 8, x, bloomY + 16, RGB(60, 140, 70));   // чашечка
}

void confettiStrip(bool all) {                           // разноцветные квадратики на проводке
    for (int i = 0; i < XG_BULBS; i++) {
        if (!all && random(3)) continue;
        int x, y;
        garlandPos(i, x, y);
        tft.fillRect(x - 3, y - 3, 6, 6, CONFETTI[random(7)]);
    }
}

void iconClear(int cx) { tft.fillRect(cx - 26, FUN_Y - 48, 53, 100, C_BG); }

void snowman(int cx) {
    const uint16_t w = RGB(240, 245, 255);
    tft.fillSmoothCircle(cx, FUN_Y + 26, 15, w, C_BG);
    tft.fillSmoothCircle(cx, FUN_Y + 2, 11, w, C_BG);
    tft.fillSmoothCircle(cx, FUN_Y - 16, 8, w, C_BG);
    tft.fillRect(cx - 7, FUN_Y - 30, 14, 9, RGB(30, 30, 30));               // шляпа
    tft.fillRect(cx - 10, FUN_Y - 22, 20, 2, RGB(30, 30, 30));
    tft.fillCircle(cx - 3, FUN_Y - 18, 1, 0);
    tft.fillCircle(cx + 3, FUN_Y - 18, 1, 0);
    tft.fillTriangle(cx, FUN_Y - 15, cx + 9, FUN_Y - 13, cx, FUN_Y - 12, RGB(255, 140, 30));   // морковка
    for (int k = 0; k < 3; k++) tft.fillCircle(cx, FUN_Y - 3 + k * 6, 1, RGB(30, 30, 30));
    tft.fillRect(cx - 10, FUN_Y - 9, 20, 3, RGB(220, 40, 60));             // шарф
}

void heart(int cx, int cy, int r, uint16_t c) {
    tft.fillSmoothCircle(cx - r / 2, cy - r / 4, r / 2 + 1, c, C_BG);
    tft.fillSmoothCircle(cx + r / 2, cy - r / 4, r / 2 + 1, c, C_BG);
    tft.fillTriangle(cx - r, cy, cx + r, cy, cx, cy + r, c);
}

void noInternet(int cx) {
    drawGlobe(cx, FUN_Y, 16, C_TEXT2, C_BG);
    tft.drawSmoothCircle(cx, FUN_Y, 21, RGB(230, 50, 50), C_BG);
    tft.drawSmoothCircle(cx, FUN_Y, 20, RGB(230, 50, 50), C_BG);
    tft.drawWideLine(cx - 14, FUN_Y - 14, cx + 14, FUN_Y + 14, 3, RGB(230, 50, 50), C_BG);
}

void toyBrick(int x, int y, int w, uint16_t c) {         // кубик конструктора с пупырышками
    for (int k = 0; k < w / 10; k++) tft.fillRoundRect(x + 3 + k * 10, y - 4, 6, 5, 1, c);
    tft.fillRoundRect(x, y, w, 14, 2, c);
    tft.drawFastHLine(x + 1, y + 13, w - 2, lerp565(c, 0, 80));
}

void groundhog(int cx) {
    const uint16_t fur = RGB(150, 100, 60), belly = RGB(200, 160, 110);
    tft.fillEllipse(cx, FUN_Y + 18, 14, 20, fur);
    tft.fillEllipse(cx, FUN_Y + 22, 8, 13, belly);
    tft.fillSmoothCircle(cx, FUN_Y - 8, 11, fur, C_BG);
    tft.fillSmoothCircle(cx - 8, FUN_Y - 17, 3, fur, C_BG);
    tft.fillSmoothCircle(cx + 8, FUN_Y - 17, 3, fur, C_BG);
    tft.fillCircle(cx - 4, FUN_Y - 10, 2, 0);
    tft.fillCircle(cx + 4, FUN_Y - 10, 2, 0);
    tft.fillCircle(cx, FUN_Y - 5, 2, RGB(60, 30, 20));
    tft.fillRect(cx - 2, FUN_Y - 2, 4, 4, 0xFFFF);                         // зубы
    tft.fillEllipse(cx, FUN_Y + 40, 22, 5, RGB(90, 60, 40));                 // норка
}

void battery(int cx, int level, uint16_t c) {            // 0..4 делений, заряжается
    tft.fillRect(cx - 6, FUN_Y - 30, 12, 5, C_TEXT2);
    tft.drawRoundRect(cx - 13, FUN_Y - 25, 26, 56, 4, C_TEXT2);
    tft.drawRoundRect(cx - 12, FUN_Y - 24, 24, 54, 3, C_TEXT2);
    for (int k = 0; k < 4; k++)
        tft.fillRect(cx - 9, FUN_Y + 18 - k * 12, 18, 10, k < level ? c : C_BG);
}

void catFace(int cx, bool blink, uint16_t fur , uint16_t eye ) {
    tft.fillTriangle(cx - 15, FUN_Y - 4, cx - 12, FUN_Y - 24, cx - 2, FUN_Y - 12, fur);
    tft.fillTriangle(cx + 15, FUN_Y - 4, cx + 12, FUN_Y - 24, cx + 2, FUN_Y - 12, fur);
    tft.fillSmoothCircle(cx, FUN_Y, 16, fur, C_BG);
    tft.fillRect(cx - 11, FUN_Y - 7, 22, 7, fur);                             // стереть прошлые глаза
    if (blink) {
        tft.drawFastHLine(cx - 9, FUN_Y - 4, 6, lerp565(fur, 0, 160));
        tft.drawFastHLine(cx + 3, FUN_Y - 4, 6, lerp565(fur, 0, 160));
    } else {
        tft.fillEllipse(cx - 6, FUN_Y - 4, 3, 4, eye);
        tft.fillEllipse(cx + 6, FUN_Y - 4, 3, 4, eye);
        tft.fillRect(cx - 6, FUN_Y - 7, 1, 6, 0);       // зрачки
        tft.fillRect(cx + 6, FUN_Y - 7, 1, 6, 0);
    }
    tft.fillTriangle(cx - 3, FUN_Y + 3, cx + 3, FUN_Y + 3, cx, FUN_Y + 6, RGB(255, 120, 150));
    for (int k = -1; k <= 1; k++) {                                           // усы
        tft.drawLine(cx - 6, FUN_Y + 6, cx - 22, FUN_Y + 3 + k * 4, C_TEXT2);
        tft.drawLine(cx + 6, FUN_Y + 6, cx + 22, FUN_Y + 3 + k * 4, C_TEXT2);
    }
}

void piSign(int cx, uint16_t c) {
    tft.drawWideLine(cx - 16, FUN_Y - 14, cx + 16, FUN_Y - 16, 4, c, C_BG);
    tft.drawWideLine(cx - 7, FUN_Y - 14, cx - 9, FUN_Y + 14, 4, c, C_BG);
    tft.drawWideLine(cx + 7, FUN_Y - 15, cx + 9, FUN_Y + 10, 4, c, C_BG);
    tft.drawWideLine(cx + 9, FUN_Y + 10, cx + 14, FUN_Y + 14, 4, c, C_BG);
    txt("3,14", cx, FUN_Y + 24, F_S, C_TEXT2, C_BG, TC_DATUM);
}

void smiley(int cx, int cy, int r, int eyes) {          // eyes: 0 — глаза, 1 — подмигивает, 2 — сердечки
    const uint16_t y = RGB(255, 210, 40), k = RGB(60, 40, 10);
    tft.fillSmoothCircle(cx, cy, r, y, C_BG);
    if (eyes == 2) {
        heart(cx - r / 3, cy - r / 4, r / 4, RGB(230, 30, 60));
        heart(cx + r / 3, cy - r / 4, r / 4, RGB(230, 30, 60));
    } else {
        tft.fillEllipse(cx - r / 3, cy - r / 4, 2, 4, k);
        if (eyes == 1) tft.drawWideLine(cx + r / 3 - 4, cy - r / 4, cx + r / 3 + 4, cy - r / 4, 2, k, y);
        else tft.fillEllipse(cx + r / 3, cy - r / 4, 2, 4, k);
    }
    tft.drawSmoothArc(cx, cy, r * 6 / 10, r * 6 / 10 - 3, 300, 359, k, y, true);   // улыбка: низ дуги
    tft.drawSmoothArc(cx, cy, r * 6 / 10, r * 6 / 10 - 3, 1, 60, k, y, true);
}

void lightSaber(int x0, int y0, int x1, int y1, uint16_t c, bool bright) {
    tft.drawWideLine(x0, y0, x1, y1, 9, lerp565(C_BG, c, bright ? 110 : 70), C_BG);   // свечение
    tft.drawWideLine(x0, y0, x1, y1, 4, lerp565(c, 0xFFFF, bright ? 150 : 90), C_BG); // клинок
    int hx = x0 + (x0 - x1) / 6, hy = y0 + (y0 - y1) / 6;                             // рукоять
    tft.drawWideLine(x0, y0, hx, hy, 6, RGB(170, 170, 180), C_BG);
}

void towel(int cx) {
    tft.drawWideLine(cx - 16, FUN_Y - 38, cx + 16, FUN_Y - 38, 3, RGB(170, 170, 180), C_BG);   // крючок-штанга
    tft.fillRoundRect(cx - 15, FUN_Y - 38, 30, 70, 3, RGB(60, 140, 255));
    for (int k = 0; k < 3; k++) tft.fillRect(cx - 15, FUN_Y + 6 + k * 7, 30, 3, RGB(255, 255, 255));
    for (int k = 0; k < 5; k++) tft.drawFastVLine(cx - 12 + k * 6, FUN_Y + 32, 4, RGB(60, 140, 255));   // бахрома
}

void ladybug(int cx, int cy, int r) {
    tft.fillSmoothCircle(cx, cy - r + 2, r / 2, RGB(30, 30, 30), C_BG);       // голова
    tft.drawLine(cx - 2, cy - r - 2, cx - 6, cy - r - 8, RGB(30, 30, 30));
    tft.drawLine(cx + 2, cy - r - 2, cx + 6, cy - r - 8, RGB(30, 30, 30));
    tft.fillSmoothCircle(cx, cy, r, RGB(220, 30, 40), C_BG);
    tft.drawFastVLine(cx, cy - r + 2, 2 * r - 3, RGB(30, 30, 30));
    const int8_t spots[][2] = {{-5, -4}, {5, -4}, {-6, 4}, {6, 4}, {-2, 8}, {2, -9}};
    for (auto& sp : spots) tft.fillCircle(cx + sp[0] * r / 12, cy + sp[1] * r / 12, max(2, r / 6), RGB(30, 30, 30));
}

void camera(int cx, bool flash) {
    iconClear(cx);                                                            // убрать прошлую вспышку
    tft.fillRoundRect(cx - 18, FUN_Y - 12, 36, 26, 4, RGB(70, 70, 80));
    tft.fillRoundRect(cx - 8, FUN_Y - 17, 14, 6, 2, RGB(70, 70, 80));
    tft.fillSmoothCircle(cx, FUN_Y + 1, 9, RGB(30, 30, 40), RGB(70, 70, 80));
    tft.fillSmoothCircle(cx, FUN_Y + 1, 5, RGB(80, 120, 200), RGB(30, 30, 40));
    tft.fillRect(cx + 10, FUN_Y - 9, 5, 3, flash ? 0xFFFF : RGB(120, 120, 120));
    if (flash) for (int k = 0; k < 6; k++) {                                  // вспышка
        float a = -PI / 2 + k * PI / 6 - PI / 4;
        tft.drawLine(cx + 13 + cosf(a) * 6, FUN_Y - 8 + sinf(a) * 6, cx + 13 + cosf(a) * 12, FUN_Y - 8 + sinf(a) * 12, 0xFFFF);
    }
}

void ufo(int cx, int dy, int light) {
    iconClear(cx);
    int cy = FUN_Y - 14 + dy;
    tft.fillTriangle(cx, cy + 4, cx - 18, cy + 50, cx + 18, cy + 50, lerp565(C_BG, RGB(255, 240, 150), 60));   // луч
    tft.fillSmoothCircle(cx, cy - 4, 8, RGB(150, 220, 255), C_BG);            // купол
    tft.fillEllipse(cx, cy + 2, 22, 7, RGB(170, 170, 190));                   // тарелка
    for (int k = 0; k < 5; k++)
        tft.fillCircle(cx - 14 + k * 7, cy + 3, 2, (k == light) ? RGB(255, 230, 60) : RGB(90, 90, 110));
}

void chocolate(int cx) {
    tft.fillRoundRect(cx - 16, FUN_Y - 30, 32, 62, 2, RGB(100, 55, 30));
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 2; c++)
            tft.drawRoundRect(cx - 14 + c * 14, FUN_Y - 28 + r * 13, 13, 12, 2, RGB(70, 35, 18));
    tft.fillRect(cx - 17, FUN_Y + 22, 34, 12, RGB(200, 30, 40));              // обёртка
    tft.fillRect(cx - 17, FUN_Y + 20, 34, 2, RGB(210, 210, 220));             // фольга
}

void trafficLight(int cx, int phase) {                   // 0 — красный, 1 — жёлтый, 2 — зелёный
    tft.fillRoundRect(cx - 12, FUN_Y - 34, 24, 70, 6, RGB(40, 40, 45));
    tft.drawFastVLine(cx, FUN_Y + 36, 16, RGB(120, 120, 130));
    const uint16_t on[] = {RGB(255, 40, 40), RGB(255, 200, 30), RGB(40, 220, 90)};
    for (int k = 0; k < 3; k++)
        tft.fillSmoothCircle(cx, FUN_Y - 22 + k * 22, 8, k == phase ? on[k] : lerp565(RGB(40, 40, 45), on[k], 50), RGB(40, 40, 45));
}

void pencil(int cx) {
    tft.fillRect(cx - 5, FUN_Y - 26, 10, 44, RGB(255, 200, 40));
    tft.drawFastVLine(cx - 2, FUN_Y - 26, 44, RGB(230, 170, 20));
    tft.drawFastVLine(cx + 2, FUN_Y - 26, 44, RGB(230, 170, 20));
    tft.fillRoundRect(cx - 5, FUN_Y - 38, 10, 8, 2, RGB(255, 140, 160));      // ластик
    tft.fillRect(cx - 5, FUN_Y - 31, 10, 5, RGB(180, 180, 190));              // обойма
    tft.fillTriangle(cx - 5, FUN_Y + 18, cx + 5, FUN_Y + 18, cx, FUN_Y + 32, RGB(230, 190, 140));
    tft.fillTriangle(cx - 2, FUN_Y + 27, cx + 2, FUN_Y + 27, cx, FUN_Y + 32, RGB(40, 40, 40));
}

void telnyashka(int cx) {
    const uint16_t b = RGB(20, 40, 140), w = RGB(245, 245, 250);
    for (int y = FUN_Y - 20; y < FUN_Y + 26; y++) {
        uint16_t c = ((y - FUN_Y) / 3) % 2 ? b : w;
        tft.drawFastHLine(cx - 14, y, 29, c);                                  // корпус
        if (y < FUN_Y - 4) tft.drawFastHLine(cx - 25, y, 11, c), tft.drawFastHLine(cx + 15, y, 11, c);   // рукава
    }
    tft.fillSmoothCircle(cx, FUN_Y - 21, 6, C_BG, w);                          // ворот
}

void sleepyMoon(int cx, int step) {
    iconClear(cx);
    tft.fillSmoothCircle(cx - 4, FUN_Y + 8, 16, RGB(255, 220, 90), C_BG);
    tft.fillSmoothCircle(cx + 4, FUN_Y + 2, 14, C_BG, RGB(255, 220, 90));      // серп
    const char* z[] = {"z", "Z", "Z"};
    for (int k = 0; k < 3; k++) {
        int dy = (step + k * 3) % 9;                                           // «Z» всплывают
        txt(z[k], cx + 2 + k * 7, FUN_Y - 14 - k * 10 - dy, F_S, C_TEXT2, C_BG);
    }
}

void dogFace(int cx, bool tongue) {
    const uint16_t fur = RGB(220, 180, 120), ear = RGB(140, 90, 50);
    tft.fillEllipse(cx - 15, FUN_Y + 2, 6, 14, ear);
    tft.fillEllipse(cx + 15, FUN_Y + 2, 6, 14, ear);
    tft.fillSmoothCircle(cx, FUN_Y, 14, fur, C_BG);
    tft.fillEllipse(cx, FUN_Y + 7, 8, 6, RGB(240, 220, 190));
    tft.fillCircle(cx - 5, FUN_Y - 4, 2, 0);
    tft.fillCircle(cx + 5, FUN_Y - 4, 2, 0);
    tft.fillEllipse(cx, FUN_Y + 3, 4, 3, RGB(30, 20, 20));
    tft.fillRect(cx - 3, FUN_Y + 12, 7, 8, C_BG);
    if (tongue) tft.fillRoundRect(cx - 3, FUN_Y + 11, 7, 8, 3, RGB(240, 100, 120));
}

void beardFace(int cx) {
    const uint16_t hair = RGB(120, 70, 30);
    tft.fillSmoothCircle(cx, FUN_Y - 8, 13, SKIN, C_BG);
    tft.fillEllipse(cx, FUN_Y + 8, 15, 16, hair);                              // борода
    tft.fillEllipse(cx, FUN_Y - 1, 9, 3, hair);                                 // усы
    tft.fillSmoothCircle(cx, FUN_Y - 17, 10, hair, C_BG);                      // макушка
    tft.fillRect(cx - 10, FUN_Y - 17, 20, 6, SKIN);
    tft.fillCircle(cx - 5, FUN_Y - 10, 2, 0);
    tft.fillCircle(cx + 5, FUN_Y - 10, 2, 0);
}

void facetedGlass(int cx) {
    const uint16_t edge = RGB(200, 220, 230);
    tft.fillTriangle(cx - 14, FUN_Y - 26, cx + 14, FUN_Y - 26, cx - 11, FUN_Y + 26, lerp565(C_BG, edge, 50));
    tft.fillTriangle(cx + 14, FUN_Y - 26, cx + 11, FUN_Y + 26, cx - 11, FUN_Y + 26, lerp565(C_BG, edge, 50));
    tft.fillTriangle(cx - 13, FUN_Y - 8, cx + 13, FUN_Y - 8, cx - 11, FUN_Y + 24, RGB(190, 110, 30));   // чай
    tft.fillTriangle(cx + 13, FUN_Y - 8, cx + 11, FUN_Y + 24, cx - 11, FUN_Y + 24, RGB(190, 110, 30));
    for (int k = -2; k <= 2; k++) tft.drawLine(cx + k * 6, FUN_Y - 26, cx + k * 5, FUN_Y + 26, edge);   // грани
    tft.drawFastHLine(cx - 14, FUN_Y - 26, 29, edge);
    tft.fillRect(cx - 12, FUN_Y + 24, 25, 4, edge);
}

void pirateFace(int cx) {
    smiley(cx, FUN_Y + 4, 17, 0);
    tft.fillSmoothCircle(cx + 6, FUN_Y, 5, RGB(20, 20, 20), RGB(255, 210, 40));                     // повязка
    tft.drawLine(cx - 16, FUN_Y - 8, cx + 16, FUN_Y + 2, RGB(20, 20, 20));
    tft.fillRect(cx - 17, FUN_Y - 16, 34, 7, RGB(200, 30, 40));                                     // бандана
    tft.fillTriangle(cx + 15, FUN_Y - 14, cx + 24, FUN_Y - 6, cx + 22, FUN_Y - 16, RGB(200, 30, 40));
}

void friedEgg(int cx) {
    const uint16_t w = RGB(250, 250, 245);
    tft.fillSmoothCircle(cx - 6, FUN_Y + 2, 13, w, C_BG);
    tft.fillSmoothCircle(cx + 8, FUN_Y - 4, 11, w, C_BG);
    tft.fillSmoothCircle(cx + 4, FUN_Y + 10, 10, w, C_BG);
    tft.fillSmoothCircle(cx + 1, FUN_Y + 1, 8, RGB(255, 180, 20), w);
    tft.fillSmoothCircle(cx - 2, FUN_Y - 2, 2, RGB(255, 240, 180), RGB(255, 180, 20));
}

void necktie(int cx) {
    const uint16_t c = RGB(200, 30, 50), st = RGB(250, 200, 60);
    tft.fillRect(cx - 9, FUN_Y - 34, 18, 6, RGB(240, 240, 245));                // воротник
    tft.fillTriangle(cx - 6, FUN_Y - 28, cx + 6, FUN_Y - 28, cx, FUN_Y - 20, c); // узел
    tft.fillTriangle(cx, FUN_Y - 22, cx - 10, FUN_Y + 22, cx + 10, FUN_Y + 22, c);
    tft.fillTriangle(cx - 10, FUN_Y + 22, cx + 10, FUN_Y + 22, cx, FUN_Y + 32, c);
    for (int k = 0; k < 4; k++) tft.drawLine(cx - 8, FUN_Y - 6 + k * 9, cx + 8, FUN_Y - 12 + k * 9, st);
}

void candy(int cx) {
    const uint16_t c = RGB(240, 60, 120);
    tft.fillTriangle(cx - 12, FUN_Y, cx - 26, FUN_Y - 10, cx - 26, FUN_Y + 10, RGB(255, 170, 200));
    tft.fillTriangle(cx + 12, FUN_Y, cx + 26, FUN_Y - 10, cx + 26, FUN_Y + 10, RGB(255, 170, 200));
    tft.fillEllipse(cx, FUN_Y, 15, 11, c);
    for (int k = -1; k <= 1; k++) tft.drawWideLine(cx - 6 + k * 8, FUN_Y + 9, cx + 2 + k * 8, FUN_Y - 9, 2, 0xFFFF, c);
}

void teddy(int cx) {
    const uint16_t fur = RGB(170, 110, 60), m = RGB(230, 190, 140);
    tft.fillSmoothCircle(cx - 12, FUN_Y - 12, 6, fur, C_BG);
    tft.fillSmoothCircle(cx + 12, FUN_Y - 12, 6, fur, C_BG);
    tft.fillSmoothCircle(cx, FUN_Y, 15, fur, C_BG);
    tft.fillSmoothCircle(cx - 12, FUN_Y - 12, 3, m, fur);
    tft.fillSmoothCircle(cx + 12, FUN_Y - 12, 3, m, fur);
    tft.fillEllipse(cx, FUN_Y + 6, 7, 6, m);
    tft.fillCircle(cx - 5, FUN_Y - 3, 2, 0);
    tft.fillCircle(cx + 5, FUN_Y - 3, 2, 0);
    tft.fillEllipse(cx, FUN_Y + 3, 3, 2, RGB(40, 25, 20));
    heart(cx, FUN_Y + 28, 7, RGB(230, 50, 80));
}

void pumpkin(int cx) {
    const uint16_t o = RGB(240, 130, 20), d = RGB(200, 95, 10);
    tft.fillEllipse(cx - 9, FUN_Y + 6, 11, 17, d);
    tft.fillEllipse(cx + 9, FUN_Y + 6, 11, 17, d);
    tft.fillEllipse(cx, FUN_Y + 6, 11, 18, o);
    tft.fillRect(cx - 2, FUN_Y - 18, 5, 8, RGB(80, 120, 40));                   // хвостик
    tft.fillEllipse(cx + 8, FUN_Y - 14, 6, 3, RGB(70, 150, 60));               // листик
}

void coffeeCup(int cx, int step) {
    tft.fillRect(cx - 18, FUN_Y - 40, 37, 30, C_BG);                          // пар — заново
    for (int k = -1; k <= 1; k++) {
        int px = cx + k * 7, py = FUN_Y - 12;
        for (int j = 1; j <= 8; j++) {
            int x = cx + k * 7 + (int)(sinf((j + step) * 0.8f) * 2), y = FUN_Y - 12 - j * 3;
            tft.drawLine(px, py, x, y, C_TEXT2);
            px = x;
            py = y;
        }
    }
    tft.fillEllipse(cx, FUN_Y + 26, 22, 4, RGB(230, 230, 235));                // блюдце
    tft.fillRoundRect(cx - 15, FUN_Y - 8, 30, 32, 8, RGB(245, 245, 250));      // чашка
    tft.drawSmoothCircle(cx + 17, FUN_Y + 6, 6, RGB(245, 245, 250), C_BG);     // ручка
    tft.drawSmoothCircle(cx + 17, FUN_Y + 6, 5, RGB(245, 245, 250), C_BG);
    tft.fillEllipse(cx, FUN_Y - 6, 13, 3, RGB(90, 50, 20));                    // кофе
}

void dedMoroz(int cx) {
    tft.fillSmoothCircle(cx, FUN_Y - 4, 11, SKIN, C_BG);
    tft.fillTriangle(cx - 13, FUN_Y - 10, cx + 13, FUN_Y - 10, cx + 4, FUN_Y - 36, RGB(210, 30, 40));   // шапка
    tft.fillRoundRect(cx - 14, FUN_Y - 13, 28, 6, 3, 0xFFFF);
    tft.fillSmoothCircle(cx + 5, FUN_Y - 36, 4, 0xFFFF, C_BG);
    for (int k = 0; k < 5; k++) tft.fillSmoothCircle(cx - 10 + k * 5, FUN_Y + 10 + (k % 2) * 4, 7, 0xFFFF, C_BG);   // борода
    tft.fillSmoothCircle(cx, FUN_Y + 22, 6, 0xFFFF, C_BG);
    tft.fillEllipse(cx - 4, FUN_Y + 2, 5, 2, 0xFFFF);                          // усы
    tft.fillEllipse(cx + 4, FUN_Y + 2, 5, 2, 0xFFFF);
    tft.fillCircle(cx - 4, FUN_Y - 6, 1, 0);
    tft.fillCircle(cx + 4, FUN_Y - 6, 1, 0);
    tft.fillCircle(cx, FUN_Y - 2, 2, RGB(240, 120, 120));
}

void trophy(int cx, bool shine) {
    const uint16_t g = RGB(250, 200, 40), gd = RGB(200, 150, 20);
    tft.drawSmoothCircle(cx - 14, FUN_Y - 12, 6, g, C_BG);                     // ручки
    tft.drawSmoothCircle(cx + 14, FUN_Y - 12, 6, g, C_BG);
    tft.fillSmoothCircle(cx, FUN_Y - 14, 14, g, C_BG);
    tft.fillRect(cx - 15, FUN_Y - 30, 31, 16, C_BG);                           // срез чаши
    tft.fillRect(cx - 14, FUN_Y - 16, 29, 3, gd);
    tft.fillRect(cx - 3, FUN_Y, 6, 12, g);                                     // ножка
    tft.fillRoundRect(cx - 12, FUN_Y + 12, 24, 7, 2, gd);                      // подставка
    tft.fillRoundRect(cx - 15, FUN_Y + 19, 30, 6, 2, g);
    tft.fillSmoothCircle(cx - 6, FUN_Y - 8, 2, shine ? 0xFFFF : g, g);         // блик
}

void shoppingBag(int cx, int cy, uint16_t c, const char* mark) {
    tft.drawSmoothCircle(cx, cy - 12, 7, RGB(200, 200, 200), C_BG);
    tft.fillRoundRect(cx - 14, cy - 12, 28, 30, 3, c);
    txt(mark, cx, cy - 6, F_S, 0xFFFF, c, TC_DATUM);
}

void ninja(int cx) {
    tft.fillSmoothCircle(cx, FUN_Y, 16, RGB(25, 25, 35), C_BG);
    tft.fillRoundRect(cx - 12, FUN_Y - 6, 24, 9, 3, SKIN);                     // прорезь для глаз
    tft.fillRect(cx - 7, FUN_Y - 4, 4, 3, 0);
    tft.fillRect(cx + 3, FUN_Y - 4, 4, 3, 0);
    tft.fillRect(cx - 16, FUN_Y - 14, 32, 4, RGB(210, 30, 40));                // повязка
    tft.fillTriangle(cx + 14, FUN_Y - 13, cx + 25, FUN_Y - 6, cx + 24, FUN_Y - 16, RGB(210, 30, 40));
    tft.fillTriangle(cx + 14, FUN_Y - 12, cx + 22, FUN_Y + 2, cx + 25, FUN_Y - 2, RGB(210, 30, 40));
}

void mitten(int cx, int cy, bool mirror, uint16_t c) {
    int t = mirror ? 1 : -1;
    tft.fillEllipse(cx + t * 10, cy + 2, 5, 8, c);                             // большой палец
    tft.fillRoundRect(cx - 9, cy - 14, 18, 30, 9, c);
    tft.fillRect(cx - 10, cy + 12, 20, 8, 0xFFFF);                             // манжета
    drawFlake({(int16_t)cx, (int16_t)(cy - 2), 4}, 0xFFFF);
}

void paperFlake(int cx, int s, uint16_t c) {
    for (int k = 0; k < 6; k++) {
        float a = k * PI / 3, ca = cosf(a), sa = sinf(a);
        tft.drawWideLine(cx, FUN_Y, cx + ca * s, FUN_Y + sa * s, 2, c, C_BG);
        for (int j = 1; j <= 2; j++) {                                          // веточки
            float bx = cx + ca * s * j / 3, by = FUN_Y + sa * s * j / 3, b = s / 4.0f;
            tft.drawLine(bx, by, bx + cosf(a + 0.7f) * b, by + sinf(a + 0.7f) * b, c);
            tft.drawLine(bx, by, bx + cosf(a - 0.7f) * b, by + sinf(a - 0.7f) * b, c);
        }
    }
    tft.fillSmoothCircle(cx, FUN_Y, 3, c, C_BG);
}

void funDraw2(Decor d, bool full, bool tick, int step) {
    const int L = DEC_LX, R = DEC_RX;
    switch (d) {
    case DEC_LEFTY:      if (full) { pencil(L); pencil(R); } break;
    case DEC_TELNYASHKA: if (full) { telnyashka(L); telnyashka(R); } break;
    case DEC_LAZY:
    case DEC_SLEEP:      if (tick) { sleepyMoon(L, step); sleepyMoon(R, step + 4); } break;
    case DEC_DOG:        if (tick) { dogFace(L, step % 4 < 2); dogFace(R, step % 4 >= 2); } break;
    case DEC_BEARD:      if (full) { beardFace(L); beardFace(R); } break;
    case DEC_GLASS:      if (full) { facetedGlass(L); facetedGlass(R); } break;
    case DEC_PIRATE:
        if (full) pirateFace(R);
        if (tick) smiley(L, FUN_Y, 18, step % 5 == 0);
        break;
    case DEC_SMILE:      if (tick) { smiley(L, FUN_Y, 18, step % 6 == 0); smiley(R, FUN_Y, 18, step % 6 == 3); } break;
    case DEC_EGG:        if (full) { friedEgg(L); friedEgg(R); } break;
    case DEC_TIE:        if (full) { necktie(L); candy(R); } break;
    case DEC_TEDDY:      if (full) { teddy(L); teddy(R); } break;
    case DEC_PUMPKIN:    if (full) { pumpkin(L); pumpkin(R); } break;
    case DEC_COFFEE:     if (tick) { coffeeCup(L, step); coffeeCup(R, step + 3); } break;
    case DEC_BLACKCAT:
        if (tick) {
            catFace(L, step % 7 == 0, RGB(30, 30, 35), RGB(250, 210, 40));
            catFace(R, step % 9 == 3, RGB(30, 30, 35), RGB(250, 210, 40));
        }
        break;
    case DEC_DEDMOROZ:   if (full) { dedMoroz(L); dedMoroz(R); } break;
    case DEC_RECORD:     if (tick) { trophy(L, step % 4 == 0); trophy(R, step % 4 == 2); } break;
    case DEC_SHOPPING:
        if (full) {
            shoppingBag(L - 6, FUN_Y + 10, RGB(30, 30, 30), "%");
            shoppingBag(L + 10, FUN_Y - 14, RGB(240, 120, 20), "%");
            shoppingBag(R, FUN_Y, RGB(30, 30, 30), "-50");
        }
        break;
    case DEC_NINJA:      if (full) { ninja(L); ninja(R); } break;
    case DEC_MITTEN:
        if (full) {
            mitten(L, FUN_Y, false, RGB(210, 30, 40));
            mitten(R, FUN_Y, true, RGB(210, 30, 40));
        }
        break;
    case DEC_PAPERFLAKE:
        if (tick) {
            uint16_t c = (step % 2) ? 0xFFFF : RGB(190, 220, 255);
            paperFlake(L, 20, c);
            paperFlake(R, 20, (step % 2) ? RGB(190, 220, 255) : 0xFFFF);
        }
        break;
    default: break;
    }
}

void funDraw(Decor d, bool full, bool tick, int step) {
    if (full) garlandWire(RGB(120, 120, 130));
    if (tick) confettiStrip(full);
    const int L = DEC_LX, R = DEC_RX;
    switch (d) {
    case DEC_SNOWMAN:   if (full) { snowman(L); snowman(R); } break;
    case DEC_HUGS:
        if (tick) {
            int r = 12 + (step % 2) * 2;                                         // сердечки «бьются»
            iconClear(L); iconClear(R);
            heart(L, FUN_Y, r, RGB(230, 40, 80));
            heart(R, FUN_Y, r, RGB(255, 120, 170));
        }
        break;
    case DEC_NONET:     if (full) { noInternet(L); noInternet(R); } break;
    case DEC_BRICKS:
        if (full) {
            toyBrick(L - 20, FUN_Y + 14, 40, RGB(220, 40, 40));
            toyBrick(L - 14, FUN_Y - 4, 30, RGB(40, 120, 230));
            toyBrick(L - 10, FUN_Y - 22, 20, RGB(255, 200, 30));
            toyBrick(R - 20, FUN_Y + 14, 40, RGB(60, 180, 70));
            toyBrick(R - 20, FUN_Y - 4, 30, RGB(255, 200, 30));
            toyBrick(R - 4, FUN_Y - 4, 20, RGB(220, 40, 40));
        }
        break;
    case DEC_GROUNDHOG: if (full) { groundhog(L); groundhog(R); } break;
    case DEC_BATTERY:
        if (tick) {
            battery(L, step % 5, RGB(80, 220, 90));
            battery(R, (step + 2) % 5, RGB(80, 220, 90));
        }
        break;
    case DEC_CATS:
        if (tick) {
            catFace(L, step % 7 == 0);
            catFace(R, step % 9 == 3);
        }
        break;
    case DEC_PI:        if (full) { piSign(L, C_ACCENT); piSign(R, C_ACCENT); } break;
    case DEC_LAUGH:
    case DEC_EMOJI:
        if (tick) {
            smiley(L, FUN_Y, 18, d == DEC_EMOJI ? 2 : (step % 4 == 0));
            smiley(R, FUN_Y, 18, d == DEC_EMOJI ? (step % 4 == 2) : (step % 5 == 1));
        }
        break;
    case DEC_STARWARS:
        if (tick) {
            bool b = random(3) != 0;                                             // мечи потрескивают
            lightSaber(L - 12, FUN_Y + 44, L + 14, FUN_Y - 44, RGB(60, 140, 255), b);
            lightSaber(R + 12, FUN_Y + 44, R - 14, FUN_Y - 44, RGB(255, 50, 50), !b);
        }
        break;
    case DEC_TOWEL:     if (full) { towel(L); towel(R); } break;
    case DEC_LADYBUG:
        if (full) {
            ladybug(L, FUN_Y - 8, 14);
            ladybug(R + 4, FUN_Y + 18, 10);
            ladybug(R - 8, FUN_Y - 16, 8);
        }
        break;
    case DEC_SELFIE:
        if (tick) {
            camera(L, step % 6 == 0);
            camera(R, step % 6 == 3);
        }
        break;
    case DEC_UFO:
        if (tick) {
            ufo(L, (int)(sinf(step * 0.5f) * 4), step % 5);
            ufo(R, (int)(sinf(step * 0.5f + 2) * 4), (step + 2) % 5);
        }
        break;
    case DEC_CHOCO:     if (full) { chocolate(L); chocolate(R); } break;
    case DEC_TRAFFIC:
        if (tick) {
            int p = (step / 4) % 3;
            trafficLight(L, p);
            trafficLight(R, 2 - p);
        }
        break;
    default: funDraw2(d, full, tick, step); break;
    }
}

