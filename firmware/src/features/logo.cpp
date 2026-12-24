#include "app/app.h"

LogoState logo;

float clockRad(float deg) { return (deg - 90) * PI / 180; }

void logoArc(int a0, int a1, uint16_t c) {
    int s = (a0 + 180) % 360, e = (a1 + 180) % 360;
    if (s < e) {
        tft.drawSmoothArc(LOGO_X, LOGO_Y, LOGO_R, LOGO_R - 6, s, e, c, C_BG, true);
    } else {
        tft.drawSmoothArc(LOGO_X, LOGO_Y, LOGO_R, LOGO_R - 6, s, 360, c, C_BG, true);
        if (e > 0) tft.drawSmoothArc(LOGO_X, LOGO_Y, LOGO_R, LOGO_R - 6, 0, e, c, C_BG, true);
    }
}

void handTip(float a, float len, float& x, float& y) {
    x = LOGO_X + cosf(clockRad(a)) * len;
    y = LOGO_Y + sinf(clockRad(a)) * len;
}

void logoHands(float hA, float mA) {
    float x, y;
    if (logo.drawnH >= 0) {
        handTip(logo.drawnH, 28, x, y);
        tft.drawWideLine(LOGO_X, LOGO_Y, x, y, 6, C_BG, C_BG);
        handTip(logo.drawnM, 44, x, y);
        tft.drawWideLine(LOGO_X, LOGO_Y, x, y, 4, C_BG, C_BG);
    }
    handTip(hA, 28, x, y);
    tft.drawWideLine(LOGO_X, LOGO_Y, x, y, 6, C_TEXT, C_BG);
    handTip(mA, 44, x, y);
    tft.drawWideLine(LOGO_X, LOGO_Y, x, y, 4, C_TEXT, C_BG);
    tft.fillSmoothCircle(LOGO_X, LOGO_Y, 6, C_ACCENT, C_BG);
    logo.drawnH = hA;
    logo.drawnM = mA;
}

void logoBegin() {
    tft.fillScreen(C_BG);
    for (int k = 0; k < 3; k++) logoArc(k * 120 + 6, (k + 1) * 120 - 6, C_LINE);
    for (int i = 0; i < 12; i++) {
        bool major = (i % 3 == 0);
        tft.fillSmoothCircle(LOGO_X + cosf(clockRad(i * 30)) * 54, LOGO_Y + sinf(clockRad(i * 30)) * 54,
                             major ? 3 : 2, major ? C_TEXT : C_TEXT2, C_BG);
    }
    txt("DIY Часы", CX, 200, F_T, C_ACCENT, C_BG, TC_DATUM);

    char v[64];
    snprintf(v, sizeof(v), tr("версия %s"), FW_FULL);   // на dev — с суффиксом -dev, на main — чистый X.Y.Z
    tft.fillSmoothRoundRect(CX - 108, 278, 216, 34, 16, C_CARD, C_BG);
    txt(v, CX, 283, F_S, C_TEXT2, C_CARD, TC_DATUM);

    logo.drawnH = logo.drawnM = -1;
    logo.stage = 0;
    logo.shown = true;
    logoHands(logo.hourA, logo.minA);
}

void logoStage(uint8_t stage, const char* msg) {
    for (int k = logo.stage; k < stage && k < 3; k++) logoArc(k * 120 + 6, (k + 1) * 120 - 6, C_ACCENT);
    logo.stage = stage;
    txt(msg, CX, 244, F_S, C_TEXT2, C_BG, TC_DATUM, 420);
}

void logoTick() {
    if (!logo.shown || millis() - logo.lastFrame < 33) return;
    logo.lastFrame = millis();
    logo.minA = fmodf(logo.minA + 9, 360);
    logo.hourA = fmodf(logo.hourA + 0.75f, 360);
    logoHands(logo.hourA, logo.minA);
}

void logoFinish() {
    if (!logo.shown) return;
    time_t now = time(nullptr);
    struct tm* t = localtime(&now);
    float targetM = (t->tm_min + t->tm_sec / 60.0f) * 6;
    float targetH = (t->tm_hour % 12 + t->tm_min / 60.0f) * 30;
    float m0 = logo.minA, h0 = logo.hourA;
    float dm = fmodf(targetM - m0 + 720, 360) + 360;  // минутная делает ещё круг
    float dh = fmodf(targetH - h0 + 720, 360);

    const float D = 900;
    unsigned long t0 = millis();
    while (true) {
        float p = (millis() - t0) / D;
        if (p > 1) p = 1;
        float e = 1 - powf(1 - p, 3);  // плавное торможение
        logoHands(fmodf(h0 + dh * e, 360), fmodf(m0 + dm * e, 360));
        if (p >= 1) break;
        pause(16);
    }
    pause(600);
    logo.shown = false;
}

