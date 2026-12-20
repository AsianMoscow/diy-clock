#include "app/app.h"

SolarState ss;

int ssRy(int rx) { return (int)(rx * SS_TILT + 0.5f); }

float planetLon(int i, float days) {           // градусы
    float l = PLANETS[i].l0 + PLANETS[i].n * days;
    l = fmodf(l, 360.0f);
    return l < 0 ? l + 360 : l;
}

void planetXY(int i, float days, int& x, int& y) {
    float a = planetLon(i, days) * DEG_TO_RAD;
    x = SS_CX + (int)lroundf(PLANETS[i].rx * cosf(a));
    y = SS_CY - (int)lroundf(ssRy(PLANETS[i].rx) * sinf(a));
}

float daysJ2000() { return (time(nullptr) - 946728000L) / 86400.0f; }

uint16_t starColor(uint8_t b) { return RGB(b, b, min(255, b + 30)); }

void drawOrbit(int i) {
    tft.drawEllipse(SS_CX, SS_CY, PLANETS[i].rx, ssRy(PLANETS[i].rx), i == 2 ? RGB(36, 102, 122) : RGB(35, 44, 69));
}

void drawSunCore() {
    tft.fillSmoothCircle(SS_CX, SS_CY, SS_SUN_R, RGB(255, 200, 60), SPACE);
    tft.fillSmoothCircle(SS_CX - 3, SS_CY - 3, 5, RGB(255, 235, 150), RGB(255, 200, 60));
}

void drawCorona() {
    static const uint8_t PULSE[] = {0, 12, 24, 36, 44, 36, 24, 12};
    int p = PULSE[ss.sunPhase % 8];
    for (int k = 1; k <= 3; k++) {                       // до радиуса 19 — Меркурий не задевает
        int r = SS_SUN_R + 2 * k + 1;
        uint16_t c = lerp565(SPACE, RGB(255, 150, 30), (60 + p) * (4 - k) / 3);
        tft.drawSmoothArc(SS_CX, SS_CY, r, r - 2, 0, 360, c, SPACE, false);
    }
}

void drawSun() {
    drawCorona();
    drawSunCore();
}

void drawPlanet(int i, int x, int y) {
    const PlanetDef& p = PLANETS[i];
    if (i == 5) tft.drawEllipse(x, y, p.r + 6, 3, RGB(200, 180, 120));          // кольца Сатурна
    tft.fillSmoothCircle(x, y, p.r, p.c, SPACE);
    tft.fillSmoothCircle(x - p.r / 3, y - p.r / 3, max(1, int(p.r / 3)), lerp565(p.c, 0xFFFF, 98), p.c);
    if (i == 4) {                                                                 // полосы Юпитера
        tft.drawFastHLine(x - 8, y - 3, 17, RGB(180, 120, 80));
        tft.drawFastHLine(x - 9, y + 2, 19, RGB(190, 130, 90));
        tft.fillCircle(x + 3, y + 4, 2, RGB(200, 90, 60));                        // Большое красное пятно
    }
    if (i == 2) tft.drawPixel(x - 1, y - 2, RGB(120, 220, 120));                  // материк :)
    if (i == 5) tft.drawFastHLine(x - p.r - 6, y, 2 * p.r + 13, RGB(200, 180, 120));
}

void ssRestore(int x, int y, int r, int skip ) {
    const int x0 = x - r - 1, y0 = y - r - 1, n = 2 * r + 3;
    tft.setViewport(x0, y0, n, n, false);
    tft.fillRect(x0, y0, n, n, SPACE);
    for (int i = 0; i < SS_STARS; i++)
        if (ss.sx[i] >= x0 && ss.sx[i] < x0 + n && ss.sy[i] >= y0 && ss.sy[i] < y0 + n)
            tft.drawPixel(ss.sx[i], ss.sy[i], starColor(ss.sb[i]));
    for (int i = 0; i < PLN; i++) drawOrbit(i);
    if (abs(x - SS_CX) < r + 24 && abs(y - SS_CY) < r + 24) drawSun();
    for (int i = 0; i < PLN; i++)
        if (i != skip) drawPlanet(i, ss.px[i], ss.py[i]);
    tft.resetViewport();
}

void drawMoon() {
    if (!ss.drawn) return;
    const int ex = ss.px[2], ey = ss.py[2];
    int x = ex + (int)lroundf(MOON_RX * cosf(ss.moonA)), y = ey - (int)lroundf(MOON_RY * sinf(ss.moonA));
    if (x == ss.mx && y == ss.my) return;
    if (ss.mx > -100) ssRestore(ss.mx, ss.my, 2);
    tft.fillSmoothCircle(x, y, 2, RGB(215, 215, 215), SPACE);
    ss.mx = x;
    ss.my = y;
}

void drawSolarStatic() {
    tft.fillScreen(SPACE);
    for (int i = 0; i < SS_STARS; i++) tft.drawPixel(ss.sx[i], ss.sy[i], starColor(ss.sb[i]));
    txt("Солнечная система", 20, 8, F_T, RGB(235, 240, 255), SPACE);
    time_t now = time(nullptr);
    struct tm* t = localtime(&now);
    char d[40];
    snprintf(d, sizeof(d), "%d %s %d", t->tm_mday, monthsGen[t->tm_mon], t->tm_year + 1900);
    txt(d, W - 20, 18, F_S, RGB(150, 160, 190), SPACE, TR_DATUM);
    drawBottomBar();
}

bool ssBoxFree(int x0, int y0, int w, int h) {             // прямоугольник подписи никого не задевает
    if (x0 < 16 || x0 + w > W - 16 || y0 < 46 || y0 + h > 280) return false;
    if (x0 < SS_CX + 22 && x0 + w > SS_CX - 22 && y0 < SS_CY + 22 && y0 + h > SS_CY - 22) return false;
    for (int i = 0; i < PLN; i++) {
        int r = PLANETS[i].r + (i == 5 ? 7 : 2);
        if (x0 < ss.px[i] + r && x0 + w > ss.px[i] - r && y0 < ss.py[i] + r && y0 + h > ss.py[i] - r) return false;
    }
    return true;
}

void drawSolarLabels() {
    // подписи — только после перемотки; у Земли — «мы здесь», место выбираем свободное
    const char* lab = "мы здесь";
    useFont(F_S);
    const int w = tft.textWidth(lab), h = 23, ex = ss.px[2], ey = ss.py[2];
    const int cand[][2] = {{ex + 12, ey - 36}, {ex - 12 - w, ey - 36}, {ex + 12, ey + 14},
                           {ex - 12 - w, ey + 14}, {ex - w / 2, ey - 40}, {ex - w / 2, ey + 16}};
    int k = 0;
    for (int i = 0; i < 6; i++)
        if (ssBoxFree(cand[i][0], cand[i][1], w, h)) { k = i; break; }
    txt(lab, cand[k][0], cand[k][1], F_S, RGB(120, 180, 255), SPACE, TL_DATUM, 0, false);
    txt("не в масштабе · вид с севера", CX, FOOTER_Y, F_S, RGB(150, 160, 190), SPACE, TC_DATUM, 0, false);
}

void drawPlanets(bool full) {
    unsigned long now = millis();
    if (full) {
        randomSeed(12345);                        // звёзды на тех же местах при каждом открытии
        for (int i = 0; i < SS_STARS; i++) {
            ss.sx[i] = random(4, W - 4);
            ss.sy[i] = random(44, 300);
            ss.sb[i] = random(60, 230);
        }
        randomSeed(micros());
        drawSolarStatic();
        ss.t0 = now;
        ss.intro = true;
        ss.drawn = false;
        ss.mx = ss.my = -100;
        ss.lastFrame = 0;
    }
    const float today = daysJ2000();

    if (ss.intro) {                               // перемотка: планеты догоняют сегодняшний день
        if (now - ss.lastFrame < 40) return;
        ss.lastFrame = now;
        float k = min(1.0f, (now - ss.t0) / (float)SS_INTRO_MS);
        float e = 1 - (1 - k) * (1 - k) * (1 - k);          // плавное торможение в конце
        float days = today - SS_INTRO_DAYS * (1 - e);
        if (!ss.drawn) {                              // первый кадр — вся сцена
            for (int i = 0; i < PLN; i++) {
                int x, y;
                planetXY(i, days, x, y);
                ss.px[i] = x;
                ss.py[i] = y;
            }
            for (int i = 0; i < PLN; i++) drawOrbit(i);
            drawSun();
            for (int i = 0; i < PLN; i++) drawPlanet(i, ss.px[i], ss.py[i]);
            ss.drawn = true;
        } else {
            for (int i = 0; i < PLN; i++) {
                int x, y;
                planetXY(i, days, x, y);
                if (x == ss.px[i] && y == ss.py[i]) continue;          // стоит на месте — не трогаем
                int ox = ss.px[i], oy = ss.py[i];
                ss.px[i] = x;
                ss.py[i] = y;
                ssRestore(ox, oy, PLANETS[i].r + (i == 5 ? 6 : 0), i); // старое место — только фон
                drawPlanet(i, x, y);
            }
        }
        if (k >= 1) {
            ss.intro = false;
            drawSolarLabels();
        }
        return;
    }

    if (now - ss.lastFrame >= 60) {               // Луна
        ss.lastFrame = now;
        ss.moonA += 0.09f;
        if (ss.moonA > 2 * PI) ss.moonA -= 2 * PI;
        drawMoon();
    }
    if (now - ss.lastSun >= 140) {                // корона Солнца
        ss.lastSun = now;
        ss.sunPhase++;
        drawCorona();
    }
    if (now - ss.lastTwinkle >= 90) {             // звёзды
        ss.lastTwinkle = now;
        int i = random(SS_STARS);
        int x = ss.sx[i], y = ss.sy[i];
        bool nearBody = abs(x - SS_CX) < 24 && abs(y - SS_CY) < 24;
        for (int p = 0; p < PLN && !nearBody; p++)
            nearBody = abs(x - ss.px[p]) <= PLANETS[p].r + 7 && abs(y - ss.py[p]) <= PLANETS[p].r + 3;
        if (!nearBody && y > 40 && y < 282) {
            ss.sb[i] = ss.sb[i] > 150 ? random(40, 110) : random(170, 255);
            tft.drawPixel(x, y, starColor(ss.sb[i]));
        }
    }
    // полночь — позиции чуть сдвинулись: перерисовать целиком
    static int lastDay = -1;
    time_t t = time(nullptr);
    int dom = localtime(&t)->tm_mday;
    if (lastDay != dom) {
        if (lastDay != -1) drawPlanets(true);
        lastDay = dom;
    }
}



const uint16_t SPACE = RGB(3, 5, 18);


const PlanetDef PLANETS[] = {
    {"Меркурий", 252.25f, 4.09233f, 48, 3, RGB(180, 170, 160)},
    {"Венера",   181.98f, 1.60213f, 69, 5, RGB(240, 200, 120)},
    {"Земля",    100.46f, 0.98561f, 91, 5, RGB(70, 150, 255)},
    {"Марс",     355.45f, 0.52403f, 114, 4, RGB(230, 90, 50)},
    {"Юпитер",    34.40f, 0.08309f, 140, 10, RGB(220, 170, 120)},
    {"Сатурн",    49.94f, 0.03346f, 168, 8, RGB(230, 205, 140)},
    {"Уран",     313.23f, 0.01173f, 194, 6, RGB(140, 220, 230)},
    {"Нептун",   304.88f, 0.00598f, 218, 6, RGB(80, 110, 240)},
};
