#include "app/app.h"

void drawWrench(int cx, int cy, float deg, int len, uint16_t c, uint16_t bg, bool outline) {
    float a = deg * DEG_TO_RAD, ux = cosf(a), uy = sinf(a), vx = -uy, vy = ux;
    float hx = len / 2.0f;
    float x0 = cx - ux * hx, y0 = cy - uy * hx, x1 = cx + ux * hx, y1 = cy + uy * hx;
    if (outline) {                                   // зазор от нижнего ключа — «лежит сверху»
        tft.drawWideLine(x0, y0, x1, y1, 22, bg, bg);
        tft.fillSmoothCircle(x1, y1, 24, bg, bg);
        tft.fillSmoothCircle(x0, y0, 20, bg, bg);
    }
    tft.drawWideLine(x0, y0, x1, y1, 13, c, bg);     // ручка
    // рожок: диск и вырез-зев наружу
    tft.fillSmoothCircle(x1, y1, 19, c, bg);
    float jx = x1 + ux * 4, jy = y1 + uy * 4;
    tft.fillSmoothCircle(jx, jy, 7, bg, c);
    tft.fillTriangle(jx + vx * 7, jy + vy * 7, jx - vx * 7, jy - vy * 7, jx + ux * 22 + vx * 7, jy + uy * 22 + vy * 7, bg);
    tft.fillTriangle(jx - vx * 7, jy - vy * 7, jx + ux * 22 + vx * 7, jy + uy * 22 + vy * 7, jx + ux * 22 - vx * 7, jy + uy * 22 - vy * 7, bg);
    // накидное кольцо
    tft.fillSmoothCircle(x0, y0, 15, c, bg);
    tft.fillSmoothCircle(x0, y0, 7, bg, c);
}

void drawUpdateLogo(int cx, int cy) {
    drawWrench(cx, cy, 225, 132, C_TEXT2, C_BG, false);   // рожки сверху, кольца снизу
    drawWrench(cx, cy, 315, 132, C_ACCENT, C_BG, true);
}

void setupOTA() {
    ArduinoOTA.setHostname(OTA_HOSTNAME);
#ifdef OTA_PASSWORD
    ArduinoOTA.setPassword(OTA_PASSWORD);
#endif

    ArduinoOTA.onStart([]() {
        otaActive = true;
        if (dv.open) freeDayView();               // больше свободной памяти под прошивку
        tft.fillScreen(C_BG);
        tft.drawSmoothArc(CX, 108, 80, 77, 0, 360, C_LINE, C_BG, false);
        drawUpdateLogo(CX, 108);
        txt("Обновление прошивки…", CX, 200, F_M, C_TEXT, C_BG, TC_DATUM);
        tft.fillRoundRect(UPD_BAR_X, UPD_BAR_Y, UPD_BAR_W, UPD_BAR_H, UPD_BAR_H / 2, C_CARD);
    });
    ArduinoOTA.onEnd([]() {
        tft.fillRoundRect(UPD_BAR_X, UPD_BAR_Y, UPD_BAR_W, UPD_BAR_H, UPD_BAR_H / 2, C_GOOD);
        tft.fillRect(0, 196, W, 40, C_BG);
        txt("Готово, перезагрузка…", CX, 200, F_M, C_GOOD, C_BG, TC_DATUM);
    });
    ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
        int w = (int)((uint32_t)progress * UPD_BAR_W / total);
        if (w >= UPD_BAR_H) tft.fillRoundRect(UPD_BAR_X, UPD_BAR_Y, w, UPD_BAR_H, UPD_BAR_H / 2, C_ACCENT);
        char pct[8];
        snprintf(pct, sizeof(pct), "%u%%", (unsigned)(progress * 100UL / total));
        txt(pct, CX, 274, F_S, C_ACCENT, C_BG, TC_DATUM, 72);
    });
    ArduinoOTA.onError([](ota_error_t) {
        otaActive = false;
        drawCurrent(true);
    });

    ArduinoOTA.begin();
}

