// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 AsianMoscow
// Временная диагностика дисплея (тач не используется).
// Сборка и вывод в монитор:
//   pio run -e display_test -t upload && pio device monitor
// В обычной сборке (env:usb / env:ota) этот файл пустой.

#ifdef DISPLAY_TEST

#include <Arduino.h>
#include <SPI.h>
#include <TFT_eSPI.h>

TFT_eSPI tft = TFT_eSPI();

#ifndef LED_BUILTIN
#define LED_BUILTIN 2   // D4 на D1 mini, светится при LOW
#endif

// ---------------------------------------------------------------------
//  Утилиты
// ---------------------------------------------------------------------

// Мигание встроенного светодиода: если мигает, а экран пустой — ESP жив, проблема в дисплее
static void heartbeat() {
    static unsigned long last = 0;
    static bool on = false;
    if (millis() - last > 500) {
        last = millis();
        on = !on;
        digitalWrite(LED_BUILTIN, on ? LOW : HIGH);
    }
}

static void waitMs(unsigned long ms) {
    unsigned long t0 = millis();
    while (millis() - t0 < ms) {
        heartbeat();
        delay(5);
    }
}

static void step(const char* name) {
    Serial.printf("\n=== %s ===\n", name);
}

static void centerText(const char* s, int y, uint8_t font, uint16_t fg, uint16_t bg) {
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(fg, bg);
    tft.drawString(s, tft.width() / 2, y, font);
}

// ---------------------------------------------------------------------
//  Конфигурация и чтение регистров
// ---------------------------------------------------------------------
static void printConfig() {
    Serial.println(F("\n--- TFT_eSPI config (from build_flags) ---"));
#if defined(ILI9486_DRIVER)
    Serial.println(F("Driver: ILI9486"));
#elif defined(ILI9341_DRIVER)
    Serial.println(F("Driver: ILI9341"));
#elif defined(ST7789_DRIVER)
    Serial.println(F("Driver: ST7789"));
#elif defined(ILI9488_DRIVER)
    Serial.println(F("Driver: ILI9488"));
#elif defined(ST7796_DRIVER)
    Serial.println(F("Driver: ST7796"));
#else
    Serial.println(F("Driver: other"));
#endif
#ifdef RPI_DISPLAY_TYPE
    Serial.println(F("Interface: RPi display (16-bit SPI writes, reads not supported)"));
#endif
    Serial.printf("Native size: %d x %d\n", TFT_WIDTH, TFT_HEIGHT);
    Serial.printf("TFT_CS=GPIO%d  TFT_DC=GPIO%d  TFT_RST=%d\n", TFT_CS, TFT_DC, TFT_RST);
#ifdef TOUCH_CS
    Serial.printf("TOUCH_CS=GPIO%d (kept HIGH, touch idle)\n", TOUCH_CS);
#endif
    Serial.printf("SPI write: %lu Hz\n", (unsigned long)SPI_FREQUENCY);
#ifdef SPI_READ_FREQUENCY
    Serial.printf("SPI read:  %lu Hz\n", (unsigned long)SPI_READ_FREQUENCY);
#endif
    Serial.print(F("Fonts:"));
#ifdef LOAD_GLCD
    Serial.print(F(" 1"));
#endif
#ifdef LOAD_FONT2
    Serial.print(F(" 2"));
#endif
#ifdef LOAD_FONT4
    Serial.print(F(" 4"));
#endif
#ifdef LOAD_FONT6
    Serial.print(F(" 6"));
#endif
#ifdef LOAD_FONT7
    Serial.print(F(" 7"));
#endif
    Serial.println();
    Serial.printf("CPU: %u MHz, free heap: %u\n", ESP.getCpuFreqMHz(), ESP.getFreeHeap());
}

static void readRegisters() {
    step("Read registers (needs SDO/MISO connected)");
    uint8_t pwr    = tft.readcommand8(0x0A);
    uint8_t madctl = tft.readcommand8(0x0B);
    uint8_t pixfmt = tft.readcommand8(0x0C);
    uint8_t diag   = tft.readcommand8(0x0F);
    uint8_t id1 = tft.readcommand8(0xD3, 1);
    uint8_t id2 = tft.readcommand8(0xD3, 2);
    uint8_t id3 = tft.readcommand8(0xD3, 3);

    Serial.printf("Power mode   0x0A: 0x%02X  (after init usually 0x9C)\n", pwr);
    Serial.printf("MADCTL       0x0B: 0x%02X\n", madctl);
    Serial.printf("Pixel format 0x0C: 0x%02X  (16-bit = 0x05)\n", pixfmt);
    Serial.printf("Self diag    0x0F: 0x%02X\n", diag);
    Serial.printf("ID4          0xD3: %02X %02X %02X  (ILI9341 = 00 93 41)\n", id1, id2, id3);

    bool allZero = !(pwr | madctl | pixfmt | diag | id1 | id2 | id3);
    bool allFF = (pwr & madctl & pixfmt & diag & id1 & id2 & id3) == 0xFF;
    if (allZero || allFF) {
        Serial.println(F("-> Reading does not work: SDO not connected or MISO line busy."));
        Serial.println(F("   Not critical: drawing does not need reads. Check the screen tests."));
    } else if (id2 == 0x93 && id3 == 0x41) {
        Serial.println(F("-> ILI9341 confirmed."));
    } else {
        Serial.println(F("-> Reads work, but ID is not ILI9341: maybe another driver (ST7789?)."));
    }
}

// ---------------------------------------------------------------------
//  Тесты на экране
// ---------------------------------------------------------------------

// Цвет экрана должен совпадать с надписью. Красный вместо синего => нужен TFT_RGB_ORDER.
// Чёрный выглядит белым => нужна инверсия (TFT_INVERSION_ON/OFF).
static void testFills() {
    step("Fills: screen color must match the word");
    struct Fill { const char* name; uint16_t bg, fg; };
    const Fill fills[] = {
        {"RED", TFT_RED, TFT_WHITE},     {"GREEN", TFT_GREEN, TFT_BLACK},
        {"BLUE", TFT_BLUE, TFT_WHITE},   {"WHITE", TFT_WHITE, TFT_BLACK},
        {"BLACK", TFT_BLACK, TFT_WHITE},
    };
    for (const Fill& f : fills) {
        unsigned long t0 = micros();
        tft.fillScreen(f.bg);
        unsigned long dt = micros() - t0;
        centerText(f.name, tft.height() / 2, 4, f.fg, f.bg);
        Serial.printf("%-5s  fill %lu ms\n", f.name, dt / 1000);
        waitMs(1500);
    }
}

// Цветные полосы и градиент: пропавший канал или полосы => плохой контакт MOSI/SCK или высокая частота SPI
static void testColorBars() {
    step("Color bars + gradients");
    tft.fillScreen(TFT_BLACK);
    const uint16_t bars[] = {TFT_WHITE, TFT_YELLOW, TFT_CYAN, TFT_GREEN,
                             TFT_MAGENTA, TFT_RED, TFT_BLUE, TFT_BLACK};
    int w = tft.width() / 8;
    for (int i = 0; i < 8; i++) tft.fillRect(i * w, 0, w, 120, bars[i]);

    // Градиенты R, G, B, серый
    for (int x = 0; x < tft.width(); x++) {
        uint8_t v = x * 255 / (tft.width() - 1);
        tft.drawFastVLine(x, 120, 30, tft.color565(v, 0, 0));
        tft.drawFastVLine(x, 150, 30, tft.color565(0, v, 0));
        tft.drawFastVLine(x, 180, 30, tft.color565(0, 0, v));
        tft.drawFastVLine(x, 210, 30, tft.color565(v, v, v));
    }
    Serial.println(F("Expect: smooth gradients, no stripes or missing colors"));
    waitMs(3000);
}

// Рамка по краю и метки в углах для всех поворотов.
// Рамка обрезана или мусорная полоса у края => неверные TFT_WIDTH/TFT_HEIGHT или драйвер.
static void testGeometry() {
    step("Geometry: frame on every edge, corner marks");
    for (uint8_t r = 0; r < 4; r++) {
        tft.setRotation(r);
        int w = tft.width(), h = tft.height();
        tft.fillScreen(TFT_BLACK);
        tft.drawRect(0, 0, w, h, TFT_WHITE);
        tft.drawRect(3, 3, w - 6, h - 6, TFT_RED);
        tft.fillRect(6, 6, 14, 14, TFT_RED);              // левый верхний
        tft.fillRect(w - 20, 6, 14, 14, TFT_GREEN);       // правый верхний
        tft.fillRect(6, h - 20, 14, 14, TFT_BLUE);        // левый нижний
        tft.fillRect(w - 20, h - 20, 14, 14, TFT_YELLOW); // правый нижний
        centerText("TOP", 30, 2, TFT_WHITE, TFT_BLACK);

        char buf[32];
        snprintf(buf, sizeof(buf), "ROT %d  %dx%d", r, w, h);
        centerText(buf, h / 2, 4, TFT_WHITE, TFT_BLACK);
        centerText("TL red  TR green", h / 2 + 30, 2, TFT_LIGHTGREY, TFT_BLACK);
        centerText("BL blue  BR yellow", h / 2 + 48, 2, TFT_LIGHTGREY, TFT_BLACK);

        Serial.printf("Rotation %d: %d x %d (clock firmware uses rotation 1)\n", r, w, h);
        waitMs(2500);
    }
    tft.setRotation(1);
}

// Шрифты, которые использует прошивка часов. Если строки нет => шрифт не включён в build_flags.
static void testFonts() {
    step("Fonts used by the clock firmware");
    tft.fillScreen(TFT_BLACK);
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.drawString("Font 1 (GLCD) 0123456789", 10, 10, 1);
    tft.drawString("Font 2: BALANCE, RUB +1.23%", 10, 30, 2);
    tft.drawString("Font 4: 12345.67", 10, 55, 4);
    tft.setTextColor(TFT_GREEN, TFT_BLACK);
    tft.drawString("12:34:56", 10, 100, 7);
    tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
    tft.drawString("^ font 7 (7-segment)", 10, 160, 2);
    Serial.println(F("Expect 4 lines: font 1, 2, 4 and big 7-segment digits"));
    waitMs(3500);
}

// Скорость заливки: идеал = пиксели * 16 бит / частота SPI.
// Если на 40 МГц артефакты, а тут всё ровно на 27 МГц — длинные провода, снизьте SPI_FREQUENCY.
static void testSpeed() {
    step("SPI speed");
    const int N = 10;
    unsigned long t0 = millis();
    for (int i = 0; i < N; i++) {
        tft.fillScreen(i % 2 ? TFT_NAVY : TFT_MAROON);
        heartbeat();
    }
    unsigned long avg = (millis() - t0) / N;
    tft.fillScreen(TFT_BLACK);

    char buf[40];
    snprintf(buf, sizeof(buf), "Full fill: %lu ms", avg);
    centerText(buf, 100, 4, TFT_WHITE, TFT_BLACK);
    snprintf(buf, sizeof(buf), "SPI %lu MHz, ideal ~%lu ms",
             (unsigned long)(SPI_FREQUENCY / 1000000UL),
             (unsigned long)((uint64_t)tft.width() * tft.height() * 16 * 1000 / SPI_FREQUENCY));
    centerText(buf, 135, 2, TFT_LIGHTGREY, TFT_BLACK);
    Serial.printf("Average full fill: %lu ms\n", avg);
    waitMs(2500);
}

// Обновление текста с паддингом, как в часах: не должно мерцать и оставлять мусор
static void testTextUpdate() {
    step("Text update (like the clock), 6 s");
    tft.fillScreen(TFT_BLACK);
    centerText("Live update", 20, 4, TFT_CYAN, TFT_BLACK);
    int pad = tft.textWidth("88:88:88", 7) + 4;

    unsigned long t0 = millis();
    while (millis() - t0 < 6000) {
        unsigned long s = millis() / 1000;
        char tb[12];
        snprintf(tb, sizeof(tb), "%02lu:%02lu:%02lu", (s / 3600) % 24, (s / 60) % 60, s % 60);
        tft.setTextDatum(TC_DATUM);
        tft.setTextColor(TFT_GREEN, TFT_BLACK);
        tft.setTextPadding(pad);
        tft.drawString(tb, tft.width() / 2, 80, 7);

        char hb[32];
        snprintf(hb, sizeof(hb), "heap %u  ms %lu", ESP.getFreeHeap(), millis() % 100000);
        tft.setTextPadding(300);
        tft.setTextColor(TFT_WHITE, TFT_BLACK);
        tft.drawString(hb, tft.width() / 2, 160, 2);
        tft.setTextPadding(0);

        waitMs(50);
    }
}

// ---------------------------------------------------------------------
void setup() {
    pinMode(LED_BUILTIN, OUTPUT);
    Serial.begin(74880);
    delay(300);
    Serial.println(F("\n\n##### DISPLAY TEST #####"));
    printConfig();

    tft.init();
    tft.setRotation(1);
    Serial.println(F("tft.init() done"));

    readRegisters();
}

void loop() {
    static int cycle = 0;
    Serial.printf("\n########## Cycle %d ##########\n", ++cycle);
    testFills();
    testColorBars();
    testGeometry();
    testFonts();
    testSpeed();
    testTextUpdate();
}

#endif  // DISPLAY_TEST
