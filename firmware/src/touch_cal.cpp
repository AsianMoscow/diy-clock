// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 AsianMoscow
// Калибровка тача (XPT2046) в той же ориентации, что и прошивка часов.
//   pio run -e touch_cal -t upload && pio device monitor
// Результат — строку TOUCH_CALIBRATION — вставьте в include/config.h.
// В обычной сборке этот файл пустой.

#ifdef TOUCH_CAL

#include <Arduino.h>
#include <SPI.h>
#include <TFT_eSPI.h>

TFT_eSPI tft = TFT_eSPI();
uint16_t cal[5];

void setup() {
    Serial.begin(74880);
    delay(300);

    tft.init();
    tft.setRotation(1);  // как в прошивке часов
    tft.fillScreen(TFT_BLACK);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.drawString("Touch calibration", tft.width() / 2, tft.height() / 2 - 20, 4);
    tft.drawString("Press the arrow tips in the corners, stylus is best",
                   tft.width() / 2, tft.height() / 2 + 15, 2);
    delay(2500);

    tft.fillScreen(TFT_BLACK);
    tft.calibrateTouch(cal, TFT_MAGENTA, TFT_BLACK, 15);
    tft.setTouch(cal);

    char line[64];
    snprintf(line, sizeof(line), "#define TOUCH_CALIBRATION { %u, %u, %u, %u, %u }",
             cal[0], cal[1], cal[2], cal[3], cal[4]);
    Serial.println(F("\n--- Copy this line into include/config.h ---"));
    Serial.println(line);

    tft.fillScreen(TFT_BLACK);
    tft.setTextColor(TFT_GREEN, TFT_BLACK);
    tft.drawString("Done! Draw to check accuracy", tft.width() / 2, 20, 4);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.drawString(line, tft.width() / 2, tft.height() - 20, 2);

    // Метки для проверки точности
    tft.drawCircle(30, 60, 10, TFT_YELLOW);
    tft.drawCircle(tft.width() - 30, 60, 10, TFT_YELLOW);
    tft.drawCircle(30, tft.height() - 50, 10, TFT_YELLOW);
    tft.drawCircle(tft.width() - 30, tft.height() - 50, 10, TFT_YELLOW);
    tft.drawCircle(tft.width() / 2, tft.height() / 2, 10, TFT_YELLOW);
}

void loop() {
    uint16_t x, y;
    if (tft.getTouch(&x, &y)) {
        tft.fillCircle(x, y, 3, TFT_GREEN);
        Serial.printf("x=%u y=%u\n", x, y);
    }
    delay(10);
}

#endif  // TOUCH_CAL
