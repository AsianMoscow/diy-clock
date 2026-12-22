// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 AsianMoscow
// Общие объявления модулей прошивки (T-016). Определения — в firmware/src/{app,core,ui,features}.
#pragma once
#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <ArduinoOTA.h>
#include <ArduinoJson.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#include <DHTesp.h>
#include <Adafruit_BMP280.h>
#include <Wire.h>
#include <stddef.h>
#include <time.h>
#include <qrcode.h>
#include <EEPROM.h>

#include "config.h"
#include "fonts/font_s.h"
#include "fonts/font_m.h"
#include "fonts/font_t.h"
#include "build_info.h"
#include "holidays.h"
#include "ui_art.h"

constexpr int W = 480;
constexpr int H = 320;
constexpr int CX = W / 2;

extern TFT_eSPI tft;
extern DHTesp dht;
#if BMP_USE_SPI
extern Adafruit_BMP280 bmp;
#else
extern Adafruit_BMP280 bmp;
#endif
extern uint16_t touchCal[5];

#define RGB(r, g, b) (uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))
#define GREY5(r5) (uint16_t)(((r5) << 11) | (((((r5) * 63 + 15) / 31)) << 5) | (r5))
#define HEX565(x) RGB(((x) >> 16) & 0xFF, ((x) >> 8) & 0xFF, (x) & 0xFF)
#define RGBHEX(x) RGB(((x) >> 16) & 0xFF, ((x) >> 8) & 0xFF, (x) & 0xFF)
#define C_BG      (theme.bg)
#define C_CARD    (theme.card)
#define C_LINE    (theme.line)       // разделители и контуры
#define C_TEXT    (theme.text)
#define C_TEXT2   (theme.text2)      // вторичный текст
#define C_DIM     (theme.dim)        // устаревшие данные
#define C_CLOUD   (theme.cloud)
#define C_ACCENT  (theme.accent)
#define C_GOOD    (theme.good)
#define C_BAD     (theme.bad)
#define C_WARN    (theme.warn)
#define C_HOLIDAY (theme.holiday)    // государственные праздники и выходные
#define C_OBS     (theme.obs)        // церковные, народные, памятные даты
#define C_BTN     (theme.btn)

struct Section {
    bool ok = false;   // последняя попытка сервера обновить источник удалась
    long age = -1;     // возраст данных на сервере в момент запроса, сек
    bool has = false;  // данные вообще есть
    uint32_t at = 0;   // когда данные были свежими (unix), по нему считается возраст
};

struct Quote {
    bool has = false;
    float val = 0, chg = 0, pct = 0;
};

struct Loss {
    long total = 0, inc = 0;
};

enum WeatherIcon : uint8_t { W_UNKNOWN, W_SUN, W_MOON, W_CLOUD, W_FOG, W_RAIN, W_SNOW, W_STORM };

struct Model {
    Section balanceS;  float balance = 0; bool low = false;
    Section weatherS;  int temp = 0; WeatherIcon icon = W_UNKNOWN; char desc[48] = ""; char rise[6] = "", set[6] = "";
    Section ratesS;    Quote usd, eur, cny, eurUsd, usdCny;
    Section commS;     Quote brent, wti, gas, heating;
    Section cryptoS;   Quote btc, eth, sol, ton;
    Section lossesS;   long day = 0; Loss personnel, tanks, apv, artillery, uav;
};

enum NetLevel : uint8_t { NL_UNKNOWN, NL_OK, NL_PARTIAL, NL_DOWN };

struct NetSummary {
    NetLevel level = NL_UNKNOWN;
    uint8_t ok = 0, total = 0;
};

struct Indoor {
    bool everOk = false;
    bool lastOk = false;
    float t = 0, h = 0;
    unsigned long at = 0;     // millis() последнего удачного чтения
    uint32_t version = 0;
};

struct Baro {
    bool present = false;   // датчик найден при старте
    bool ok = false;        // последнее чтение удачное
    float hpa = 0;          // давление на месте установки, гПа
    uint32_t version = 0;
};

constexpr int HIST_N = 144;                // сутки с шагом 10 минут

constexpr uint32_t HIST_MAGIC = 0xBA20C10D;

constexpr uint32_t RTC_OFFSET = 32;

struct PressureHistory {
    uint32_t magic;
    uint32_t lastEpoch;     // время последнего отсчёта
    uint16_t count;
    uint16_t head;          // индекс последнего отсчёта
    uint16_t v[HIST_N];     // (гПа - 800) * 50
    uint32_t crc;
};

enum Forecast : uint8_t { FC_NOBARO, FC_COLLECT, FC_STORM, FC_RAIN, FC_WORSE, FC_STEADY, FC_BETTER, FC_CLEAR };

struct Theme {
    const char* name;
    bool light;
    uint16_t bg, card, line, text, text2, dim, cloud, accent, good, bad, warn, holiday, obs, btn, seg;
};

extern const Theme THEMES[];

constexpr int THEME_COUNT = 1;

enum FontId : uint8_t { F_NONE, F_S, F_M, F_T };

struct DrawCacheEntry { int16_t x, y; uint32_t h; };

constexpr int DRAW_CACHE_N = 48;

enum Screen : uint8_t { S_CLOCK, S_TIMER, S_NEWYEAR, S_PLANETS, S_GRAPH, S_RATES, S_MARKETS, S_LOSSES, S_CALC, S_COUNT };

enum Decor : uint8_t {
    DEC_NONE, DEC_XMAS, DEC_MAR8, DEC_MAY1, DEC_MAY9, DEC_RUSSIA, DEC_UKRAINE,
    // шуточные праздники (calend.ru, «Необычные праздники»)
    DEC_SNOWMAN, DEC_HUGS, DEC_NONET, DEC_BRICKS, DEC_GROUNDHOG, DEC_BATTERY, DEC_CATS, DEC_PI,
    DEC_LAUGH, DEC_STARWARS, DEC_TOWEL, DEC_LADYBUG, DEC_SELFIE, DEC_UFO, DEC_CHOCO, DEC_EMOJI,
    DEC_TRAFFIC,
    DEC_LEFTY, DEC_TELNYASHKA, DEC_LAZY, DEC_DOG, DEC_BEARD, DEC_GLASS, DEC_PIRATE, DEC_SMILE, DEC_EGG,
    DEC_TIE, DEC_TEDDY, DEC_PUMPKIN, DEC_COFFEE, DEC_BLACKCAT, DEC_DEDMOROZ, DEC_RECORD, DEC_SHOPPING,
    DEC_NINJA, DEC_SLEEP, DEC_MITTEN, DEC_PAPERFLAKE,
    DEC_COUNT
};

constexpr uint8_t HDBG_COUNT = DEC_COUNT + 2;   // + «31 декабря» и «1 января»

extern const char* dayNames[];
extern const char* monthsGen[];
extern const char* monthsShort[];
extern const char* monthsShortNom[];
extern const char* monthsNom[];
extern const char* calDays[];

constexpr int FOOTER_Y = 286;

constexpr int DBG_BTN_X = 56, DBG_BTN_Y = 284, DBG_BTN_W = 104, DBG_BTN_H = 30;   // кнопка DEBUG (HOLIDAY_DEBUG), правее меню

constexpr int SET_BTN_X = W - 46, SET_BTN_Y = 284, SET_BTN_W = 40, SET_BTN_H = 30;   // касание: угол 56x48

constexpr int MENU_BTN_X = 6, MENU_BTN_Y = 286, MENU_BTN_W = 40, MENU_BTN_H = 28;   // кнопка меню слева снизу

constexpr int MENU_CORNER = 56, MENU_TAP_Y = 284;   // зона касания кнопки меню: левый нижний угол

constexpr int HOME_TAP_Y = 288;   // нижняя полоса: касание правее меню возвращает на главный экран

struct SegDigit {
    int16_t x = 0, y = 0, w = 0, h = 0, t = 0;  // положение, размер, толщина сегмента
    uint16_t stagger = 0, dur = 0;              // задержка между сегментами и длительность, мс
    uint16_t on = 0, off = 0;                   // цвет горящего и погасшего сегмента
    uint8_t to = 0;                             // целевая маска сегментов
    uint8_t settled = 0x7F;                     // какие сегменты уже в конечном состоянии
    unsigned long start = 0;
    bool anim = false;
};

extern const uint8_t SEG_MASK[10];

extern const uint8_t SNAKE[7];  // порядок "змейки": a b g e d c f

constexpr int CLOCK_Y = 17, COLON_X = 202, DATE_Y = 118;

constexpr int CARD_Y = 156;

constexpr int CARD_H = 124;

constexpr int CARD_W = 148;

constexpr int CARD_X[3] = {12, 166, 320};

constexpr int CARD_PAD = 12;

constexpr int CARD_IN = CARD_W - 2 * CARD_PAD;   // ширина содержимого

constexpr int CARD_LBL = 8, CARD_VAL = 30, CARD_L2 = 68, CARD_L3 = 92;   // строки карточки

enum SkyMetric : uint8_t { SKY_WIND = W_STORM + 1, SKY_HUM, SKY_PRESS };

constexpr int QUOTE_ICON_X = 10, QUOTE_ICON_Y = 10;   // касание в углу 56x56 открывает цитаты

constexpr int EE_SIZE = 128, EE_MAGIC_ADDR = 0, EE_THEME_ADDR = 1;

constexpr uint8_t EE_MAGIC = 0xC7;

constexpr int EE_LOSS_ADDR = 16;

constexpr uint8_t EE_LOSS_MAGIC = 0x5A;

struct LossCache {
    uint8_t magic;
    uint32_t at;
    long day;
    Loss l[5];
};

enum MenuIcon : uint8_t { MI_CLOCK, MI_TIMER, MI_HOLIDAY, MI_PLANETS, MI_RATES, MI_MARKETS, MI_LOSSES, MI_CALC, MI_SETTINGS };

enum DetailIcon : uint8_t { DI_PEOPLE, DI_TANK, DI_APV, DI_GUN, DI_UAV, DI_DATE, DI_HIDDEN, DI_WALLET, DI_PAID };

constexpr int NET_BTN_X = W - 50, NET_BTN_Y = 8, NET_BTN_W = 44, NET_BTN_H = 36;   // касание: правый верхний угол 56x56

enum CalView : uint8_t { CV_DAYS, CV_MONTHS, CV_YEARS };   // как в Google: дни → месяцы → годы

struct CalState {
    CalView view = CV_DAYS;
    int year = 2000, month = 1;   // показываемый месяц (1..12)
    int sel = 0;                  // выбранный день в показываемом месяце, 0 — не выбран
    int drawnDay = -1;
    bool calc = false;            // открыт калькулятор дат
};

struct ScrollArea {
    int x = 0, y0 = 0, y1 = 0, right = 0;   // right — правый край, у него полоса прокрутки
    uint16_t bg = 0;
    bool center = false;                    // короткий текст — по центру по вертикали
    int scroll = 0;                         // первая видимая строка
};

constexpr int CAL_COLW = 34, CAL_ROWH = 38;

constexpr int CAL_X0 = 8;

constexpr int CAL_GW = 7 * CAL_COLW;

constexpr int CAL_HDR_Y = 8, CAL_HDR_H = 36;

constexpr int CAL_BTN_W = 36;

constexpr int CAL_WD_Y = 52, CAL_GRID_Y = 80;

constexpr int PNL_X = CAL_X0 + CAL_GW + 8, PNL_Y = 8;

constexpr int PNL_W = W - 8 - PNL_X, PNL_H = H - 16;

constexpr int PNL_PAD = 12, PNL_IN = PNL_W - 2 * PNL_PAD;

constexpr int PNL_BTN_Y = PNL_Y + PNL_H - 50, PNL_BTN_H = 38;

constexpr int PNL_HOL_Y = PNL_Y + 108;         // начало блока праздника в панели

constexpr int CALC_S = 40;                     // пиктограмма калькулятора дат в углу панели

constexpr int CALC_X = PNL_X + PNL_W - PNL_PAD - CALC_S + 4, CALC_Y = PNL_Y + 10;

constexpr int YEAR_MIN = 1970, YEAR_MAX = 2099;

constexpr int PNL_FACTS_Y = PNL_BTN_Y - PNL_BTN_H - 6;   // кнопка «Факты дня» над нижними

struct HolidayEntry { const Holiday* h; uint8_t countries; };

struct PLine { char t[72]; uint16_t c; uint8_t h; FontId f; };

constexpr int PL_MAX = 32;

constexpr int PL_TEXT_W = PNL_IN - 18;   // справа место под стрелки и полосу прокрутки

constexpr int MG_W = CAL_GW / 3, MG_H = 56, MG_Y = 56;

constexpr int CC_X = 50, CC_Y = 30, CC_W = W - 100, CC_H = H - 60;

enum DvKind : uint8_t { DK_HEAD, DK_TEXT, DK_TEXT2, DK_HOL, DK_OBS, DK_YEAR, DK_GAP, DK_NOTE };

struct DvLine { uint16_t off; uint8_t len; uint8_t kind; };

constexpr int DV_BUF = 6144;          // текст дня (сервер отдаёт до ~4,6 КБ) + наши праздники

constexpr int DV_LINES = 260;

constexpr int DV_X = 16, DV_Y0 = 58, DV_Y1 = 266, DV_RIGHT = W - 6;

constexpr int DV_TEXT_W = DV_RIGHT - 18 - DV_X;      // справа — полоса прокрутки

constexpr int DV_BTN_Y = 272, DV_BTN_H = 42;

struct DayView {
    bool open = false;
    char* buf = nullptr;              // malloc при открытии, free при закрытии
    int used = 0;
    DvLine* lines = nullptr;
    int count = 0;
    int scroll = 0;                   // первая видимая строка
    bool loaded = false;              // факты с сервера получены
    char err[48] = "";
};

constexpr int DV_ROW_W = DV_RIGHT - 9 - DV_X;   // ширина строки — до полосы прокрутки

constexpr int DV_SRC_W = 110;         // место справа под «Википедия» / «загрузка…»

struct DvSwipe {
    bool down = false, dragged = false;
    bool ignore = false;              // палец сдвинулся с кнопки
    int x0 = 0, y0 = 0, lastY = 0;
    int acc = 0;                      // накопленный сдвиг пальца, ещё не превращённый в строки
    unsigned long lastSeen = 0, lastMove = 0;
    float vel = 0;                    // px/мс, для инерции
    unsigned long flingT = 0;
};

constexpr int DV_DRAG_START = 10;     // px — с какого сдвига касание считается свайпом

constexpr unsigned long DV_RELEASE_MS = 90;   // столько без касания — палец убран

struct CurrencyCard { const char* name; const char* code; const char* sym; uint16_t color; const Quote* q; };

struct MarketRow { const char* name; uint16_t dot; const Quote* q; };

constexpr int EYE_X = CX, EYE_Y = 130, EYE_R = 36;

constexpr unsigned long EYE_HOLD_MS = 3000;

struct QuoteState {
    bool open = false;
    int i = 0, count = 0;
    char text[912] = "";           // сервер ограничивает цитату 900 байтами + '\0'
    char author[80] = "";
    char err[48] = "";
};

constexpr int Q_CARD_X = 16, Q_CARD_Y = 52, Q_CARD_W = W - 32, Q_CARD_H = 202;

constexpr int Q_TEXT_X = Q_CARD_X + 18, Q_TEXT_W = Q_CARD_W - 36 - 18;

constexpr int Q_TEXT_Y0 = Q_CARD_Y + 14, Q_TEXT_Y1 = Q_CARD_Y + Q_CARD_H - 38;

constexpr int Q_BTN_Y = 264, Q_BTN_H = 40;

constexpr int NET_MAX = 8;

constexpr unsigned long NET_FORCE_TIMEOUT_MS = 20000;   // ручная проверка идёт несколько секунд

struct NetCheck {
    char name[64];
    bool ok;
    int ms;          // -1 — нет замера
    char err[48];
};

struct NetWin {
    bool open = false;
    bool busy = false;
    bool qr = false;               // вместо списка показан QR-код Wi-Fi
    bool speed = false;            // вместо списка — тест скорости со стрелкой
    bool confirm = false;          // открыт диалог «Перезагрузить сервер?»
    long uptime = -1;              // аптайм роутера в момент запроса, сек
    float load = -1;
    int count = 0;
    NetLevel level = NL_UNKNOWN;
    int okCnt = 0;
    long age = -1;                 // возраст результатов на сервере в момент запроса, сек
    unsigned long fetchedAt = 0;
    char err[120] = "";
    bool info = false;             // err — не ошибка, а сообщение (перезагрузка пошла)
    NetCheck checks[NET_MAX];
};

constexpr int N_CARD_X = 16, N_CARD_Y = 48, N_CARD_W = W - 32, N_CARD_H = 210;   // 8 строк по 24 px

constexpr int N_BTN_Y = 264, N_BTN_H = 40;

constexpr int N_CHECK_W = 110;

constexpr int N_QR_X = 16 + N_CHECK_W + 8, N_QR_W = 40;

constexpr int N_SP_X = N_QR_X + N_QR_W + 8, N_SP_W = 94;

constexpr int N_RB_X = N_SP_X + N_SP_W + 8, N_RB_W = 84;

constexpr int N_CLOSE_X = N_RB_X + N_RB_W + 8;   // до правого края (W - 16)

constexpr int QR_BOX = 228;                      // белый квадрат с кодом, px

constexpr int QR_X = 16, QR_Y = 30;

struct GaugeGeo { int cx, cy, r, ir, nl, lab; };

constexpr GaugeGeo GEO_FAST = {CX, 168, 112, 100, 84, 128};

constexpr GaugeGeo GEO_OOKLA = {124, 166, 92, 82, 66, 106};

constexpr int G_A0 = 60, G_SWEEP = 240;           // углы TFT_eSPI: 0° — низ, по часовой; дуга 60°…300°

constexpr float G_MAX = 100.0f;                   // Мбит/с на конце шкалы

constexpr unsigned long SPEED_POLL_MS = 1000;      // реже — меньше рывков стрелки и нагрузки на роутер

constexpr unsigned long SPEED_HTTP_MS = 2500;      // короткий таймаут: часы не «висят», сбой опроса не страшен

constexpr int SPEED_MAX_FAILS = 5;                 // столько неудачных опросов подряд — тест считаем прерванным

constexpr int S_BACK_W = 120, S_AGAIN_X = 16 + S_BACK_W + 8, S_CLOSE_X = 318;

constexpr int S_TAB_Y = 6, S_TAB_H = 34, S_TAB1_X = 16, S_TAB1_W = 104, S_TAB2_X = 126, S_TAB2_W = 118;

constexpr int O_PX = 238, O_PW = W - 16 - O_PX;   // таблица Speedtest справа от прибора

constexpr int O_ROW_Y = 54, O_ROW_H = 29;

struct GaugeAnim {
    float shown = 0;              // где стрелка сейчас (плавно догоняет цель)
    float drawnNeedle = -1;       // значение, с которым стрелка нарисована
    int arcEnd = G_A0;            // докуда закрашена дуга
    uint16_t arcColor = 0;
    char drawnText[16] = "";
};

struct SpeedState {
    bool running = false, done = false;
    float cur = 0, avg = 0, mb = 0, sec = 0;
    char err[80] = "";
    unsigned long lastPoll = 0;
};

struct OoklaState {
    bool running = false, done = false;
    char phase[12] = "";          // start / ping / download / upload / done
    float ping = -1, jitter = -1, dl = -1, ul = -1, loss = -1;
    char server[64] = "";
    char isp[48] = "";
    char err[80] = "";
    unsigned long lastPoll = 0;
};

constexpr int D_X = 50, D_Y = 64, D_W = W - 100, D_H = 180;

constexpr int D_BTN_Y = D_Y + D_H - 58, D_BTN_H = 42;

constexpr int D_CANCEL_X = D_X + 18, D_OK_X = D_X + D_W / 2 + 6, D_BTN_W = D_W / 2 - 24;

struct SetWin {
    bool open = false;
    bool confirm = false;             // диалог «Перезагрузить часы?»
    unsigned long lastInfo = 0;
};

constexpr int ST_SW_Y = 70, ST_SW_W = 52, ST_SW_H = 42, ST_SW_GAP = 4;    // образцы тем

constexpr int ST_INFO_Y = 124, ST_INFO_H = 26, ST_COL_W = 216;            // таблица состояния

constexpr int ST_CLOSE_X = 318;

constexpr int DIG_W = 56, DIG_H = 100, DIG_T = 11;   // праздничный счётчик

constexpr uint16_t NY_TOP = RGB(9, 18, 45), NY_BOTTOM = RGB(22, 69, 84);

constexpr uint16_t NY_GOLD = RGB(255, 200, 60), NY_SNOW = RGB(235, 240, 255);

constexpr uint16_t NY_TEXT = 0xFFFF, NY_TEXT2 = GREY5(20), NY_DIM = GREY5(11);

constexpr int NY_TREE_X = 390;

struct NyOrnament { int16_t x, y; uint8_t r; };

extern const NyOrnament NY_ORN[];

extern const uint16_t NY_COLORS[];

struct NyFlake { int16_t x, y; uint8_t s; };

extern const NyFlake NY_FLAKES[];

struct FunDay { uint8_t m, d; Decor dec; uint8_t nth, wday; int8_t off; };

extern const FunDay FUN_DAYS[];

constexpr int XG_X0 = 58, XG_X1 = 422, XG_SPANS = 6;

constexpr int XG_SAG = 5, XG_PER_SPAN = 3;

constexpr int XG_BULBS = XG_SPANS * XG_PER_SPAN;

constexpr int DEC_LX = 28, DEC_RX = 452;              // оси левого и правого украшения

constexpr int FUN_Y = 96;                                // центр иконок по вертикали

extern const uint16_t CONFETTI[];

extern const uint16_t SKIN;

constexpr int FS_TEXT_Y = 140;                  // текст и цифры — левая нижняя часть

constexpr int FS_TEXT_X1 = 300;

constexpr int GIFT_Y = 290;                     // низ подарков (на сугробе)

struct Gift { int16_t x, w, h; uint16_t box, ribbon; };

extern const Gift GIFTS[];

constexpr int FW_SPARKS = 72, FW_ROCKETS = 3;

struct Spark { float x, y, vx, vy; int16_t px, py; uint8_t life, max, sz; uint16_t col; bool on; };

struct Rocket { float x, y, vy; int16_t px, py; int16_t burstY; uint16_t col; bool on; };

extern const uint16_t FW_COLORS[];

constexpr int SNOW_N = 36;

struct Snow { float x, y, vy, drift; int16_t px, py; uint8_t s; };

constexpr int HIST_POINTS = 144;               // по 10 минут за 24 часа

constexpr int16_t NO_VAL = INT16_MIN;

struct History {
    int16_t t[HIST_POINTS], p[HIST_POINTS];    // значение * 10
    uint32_t end = 0, step = 600;              // правая граница (unix) и шаг точки, с
    int hours = 0, points = 0;                 // параметры загруженного периода
    bool ok = false;
    unsigned long fetchedAt = 0;
    char err[40] = "";
};

struct ChartStyle {
    const char* title;
    const char* sub;
    const char* unit;      // после значения: "°" или " мм"
    uint16_t color;
    int minSpan;           // минимальный размах шкалы, в десятых
    int roundTo;           // шкала округляется до (в десятых)
};

extern const uint16_t SPACE;   // тёмно-синий «космос»

struct PlanetDef {
    const char* name;
    float l0, n;              // средняя долгота на J2000, градусы; скорость, градусы в сутки
    uint8_t rx;               // полуось орбиты на экране (по горизонтали)
    uint8_t r;                // радиус кружка
    uint16_t c;
};

extern const PlanetDef PLANETS[];

constexpr int PLN = 8;

constexpr int SS_CX = 240, SS_CY = 176;

constexpr float SS_TILT = 0.48f;              // сплющенность эллипсов — «взгляд сбоку сверху»

constexpr int SS_SUN_R = 12;

constexpr int SS_STARS = 70;

constexpr unsigned long SS_INTRO_MS = 2800;

constexpr float SS_INTRO_DAYS = 120;

struct SolarState {
    int16_t px[PLN], py[PLN];                  // где нарисованы планеты
    bool drawn = false;
    int16_t sx[SS_STARS], sy[SS_STARS];
    uint8_t sb[SS_STARS];                     // яркость звезды
    unsigned long t0 = 0, lastFrame = 0, lastTwinkle = 0, lastSun = 0;
    bool intro = false;
    float moonA = 0;
    int16_t mx = -100, my = -100;
    uint8_t sunPhase = 0;
};

constexpr int MOON_RX = 12, MOON_RY = 9;

enum PopKind : uint8_t { POP_NONE, POP_BALANCE, POP_PAY, POP_WEATHER, POP_WEEK };

struct ForecastHour { char h[6]; int16_t t, p; WeatherIcon i; };

struct ForecastData {
    bool ok = false;
    char err[48] = "";
    int16_t temp = NO_VAL, feels = NO_VAL, hum = NO_VAL, tmax = NO_VAL, tmin = NO_VAL, pop = NO_VAL, press = NO_VAL;
    float wind = -1, gust = -1, uv = -1, psum = -1;
    long daylen = 0;
    char wdir[8] = "", desc[48] = "", rise[6] = "", set[6] = "";
    WeatherIcon icon = W_UNKNOWN;
    ForecastHour hours[8];
    int nh = 0;
};

constexpr int PAY_BTN_X = 338, PAY_BTN_Y = 6, PAY_BTN_W = 130, PAY_BTN_H = 38;

struct WeekDay {
    int32_t count;
    int16_t temp;
    WeatherIcon icon;
    char label[6];
};

struct TimerState {
    long setSec = 0;               // заданное время
    long remain = 0;               // осталось (на паузе)
    bool running = false, done = false;
    unsigned long endMs = 0;
    long shown = -1;               // что сейчас нарисовано
};

constexpr long TMR_MAX = 24L * 3600;

constexpr int TMR_DIG_Y = 106;

constexpr int TMR_PLUS_Y = 66, TMR_MINUS_Y = 160, TMR_PM_W = 108, TMR_PM_H = 34;

constexpr int TMR_BTN_Y = 220, TMR_BTN_H = 46;

constexpr int TMR_CX[] = {110, CX, 370};

struct CalcState {
    char entry[20] = "0";          // вводимое число
    double acc = 0;                // накопленный результат
    char op = 0;                   // ожидающая операция
    bool fresh = true;             // следующая цифра начинает новое число
    bool err = false;
    char expr[48] = "";            // строка над табло: «12 + »
};

constexpr int CALC_DISP_Y = 10, CALC_DISP_H = 64;   // без заголовка — табло крупнее

constexpr int CALC_GX = 10, CALC_GY = 84, CALC_COLS = 5, CALC_ROWS = 4, CALC_GAP = 5;

constexpr int CALC_BW = (W - 2 * CALC_GX - (CALC_COLS - 1) * CALC_GAP) / CALC_COLS;

constexpr int CALC_BH = 46;

extern const char* const CALC_KEYS[CALC_ROWS][CALC_COLS];

struct MenuEntry { Screen target; uint8_t icon; const char* label; };   // target == S_COUNT → «Настройки»

constexpr int LOGO_X = CX, LOGO_Y = 112, LOGO_R = 70;

struct LogoState {
    float hourA = 300, minA = 60;     // углы стрелок, градусы от 12 часов
    float drawnH = -1, drawnM = -1;   // что сейчас нарисовано (для стирания)
    uint8_t stage = 0;
    unsigned long lastFrame = 0;
    bool shown = false;
};

constexpr int UPD_BAR_X = 90, UPD_BAR_Y = 252, UPD_BAR_W = W - 180, UPD_BAR_H = 10;

constexpr int CD_X = W - 20, CD_Y = H - 20, CD_R = 15;

constexpr int TAP_SLOP = 18;                      // px — дрожание пальца при касании

constexpr unsigned long TOUCH_RELEASE_MS = 90;    // столько без касания — палец убран

struct MainTouch {
    bool down = false, hold = false, done = false;
    int x0 = 0, y0 = 0, key = -1;
    uint32_t frame = 0;
    unsigned long lastSeen = 0;
};

// Общие изменяемые объекты (определены в своих .cpp)
extern Model M;
extern NetSummary netSum;
extern Indoor indoor;
extern bool linkOk;
extern char linkErr[48];
extern unsigned long lastSuccess;
extern unsigned long lastFetchAttempt;
extern unsigned long nextFetchDelay;
extern uint32_t dataVersion;
extern bool otaStarted;
extern bool otaActive;
extern Baro baro;
extern PressureHistory hist;
extern Theme theme;
extern uint8_t themeIdx;
extern FontId curFont;
extern DrawCacheEntry drawCache[DRAW_CACHE_N];
extern int drawCacheN;
extern bool calOpen;
extern Screen current;
extern uint8_t holidayDbg;
extern bool menuOpen;
extern CalState cal;
extern ScrollArea sa;
extern PLine plines[PL_MAX];
extern int plCount;
extern DayView dv;
extern DvSwipe dsw;
extern bool lossUnlocked;
extern unsigned long eyeHoldT0;
extern QuoteState qs;
extern NetWin nw;
extern GaugeGeo geo;
extern GaugeAnim ga;
extern SpeedState sp;
extern OoklaState ookla;
extern uint8_t speedTab;
extern SetWin st;
extern SegDigit nyDigs[4];
extern Spark sparks[FW_SPARKS];
extern Rocket rockets[FW_ROCKETS];
extern Snow snow[SNOW_N];
extern SegDigit fsDigs[6];
extern History hist24;
extern SolarState ss;
extern PopKind pop;
extern ForecastData fcd;
extern WeekDay weekDays[7];
extern bool weekReady;
extern TimerState tmr;
extern CalcState clc;
extern int menuCount;
extern MenuEntry menuItems[9];   // состав не меняется под пальцем на границе суток;
extern uint32_t fullDraws;
extern LogoState logo;
extern MainTouch mt;

NetLevel parseNetLevel(const char* s);
void service();
void pause(unsigned long ms);
long ageNow(const Section& s);
bool isStale(const Section& s, long limitSec);
bool indoorFresh();
bool readSection(JsonVariantConst v, Section& s);
void readQuote(JsonVariantConst v, Quote& q);
void readLoss(JsonVariantConst v, Loss& l);
WeatherIcon parseIcon(const char* s);
bool fetchData();
uint32_t histCrc();
void histLoad();
void histSave();
void histPush(float hpa, uint32_t epoch);
void histRestoreFromServer();
float histAt(int back);
bool pressureTrend(float& d3h);
void baroBegin();
void readBaro();
Forecast pressureForecast();
void readIndoor();
void useFont(FontId f);
void txt(const char* s, int x, int y, FontId f, uint16_t fg, uint16_t bg = C_BG,
         uint8_t datum = TL_DATUM, int pad = 0, bool fill = true);
uint32_t hashStr(const char* s, uint32_t h = 2166136261u);
uint32_t hashMix(uint32_t h, uint32_t v);
void drawCacheReset();
bool drawnAlready(int x, int y, uint32_t h);
void txtRow(const char* t, int x, int y, int w, int rowY, int rowH, FontId f, uint16_t fg, uint16_t bg);
void drawScrollbar(int bx, int y0, int track, int bw, int thumbY, int thumb, uint16_t bg);
void fmtNum(char* out, size_t n, double v, int dec, bool sign = false);
void fmtPct(char* out, size_t n, float p);
void fmtPrice(char* out, size_t n, float v);
void fmtAge(long age, char* buf, size_t n);
uint16_t pctColor(float p);
void staleLine(char* out, size_t n, const Section& s, long limit);
void drawBottomBar();
void drawChrome();
void panel(int x, int y, int w, int h);
void drawTitle(const char* s);
void drawFooter(const Section& s, long limit);
bool needsUpdate(bool full, uint32_t& ver, unsigned long& last);
const char* weatherText(WeatherIcon ic);
uint16_t lerp565(uint16_t a, uint16_t b, int k);
void segH(int x0, int x1, int cy, int hw, uint16_t c);
void segV(int cx, int y0, int y1, int hw, uint16_t c);
void drawSeg(const SegDigit& d, int s, uint16_t c);
void segDrawAll(SegDigit& d, uint8_t mask);
void segSet(SegDigit& d, uint8_t mask);
void segUpdate(SegDigit& d);
void drawMask(int x, int y, int w, int h, const uint8_t* src, const uint16_t* palette);
void drawWeatherIcon(int cx, int cy, uint8_t ic, bool dim, uint16_t bg);
void drawDigit(int x, int y, int d, bool big, uint16_t fg);
void drawTime(struct tm* t, bool full);
const char* plural(int n, const char* one, const char* few, const char* many);
int balanceDays();
void drawSunEvent(int x, int y, bool up, uint16_t c, uint16_t bg);
void drawBalanceCard();
void drawIndoorCard();
void drawForecastLine(Forecast fc);
void drawOutdoorCard();
void drawStatusBar();
void drawDebugButton();
void drawDateLine(struct tm* t);
void drawQuoteIcon(int x, int y, uint16_t c, uint16_t bg);
void applyTheme(uint8_t i);
void loadTheme();
void saveTheme();
void saveLossCache();
void loadLossCache();
void drawGear(int cx, int cy, int r, uint16_t c, uint16_t bg);
void drawMenuButton();
void drawMenuItemIcon(uint8_t icon, int cx, int cy, uint16_t bg);
void drawDetail(DetailIcon icon, int cx, int cy, uint16_t accent, uint16_t bg);
void drawGlobe(int cx, int cy, int r, uint16_t c, uint16_t bg);
uint16_t netColor(NetLevel lv);
void drawNetButton();
void drawClock(struct tm* t, bool full);
int getDaysInMonth(int month, int year);
int yearBlock(int y);
void todayYMD(int& y, int& m, int& d);
long dayIndex(int y, int m, int d);
int weekdayOf(int y, int m, int d);
int firstCol(int y, int m);
void calendarToday();
int wrapText(const char* s, int maxW, char out[][128], int maxLines, FontId f = F_S);
int holidayEntries(int y, int m, int d, HolidayEntry* out, int max);
const char* countryName(uint8_t c);
void plAdd(const char* t, uint16_t c, uint8_t h = 22, FontId f = F_S);
void plWrap(const char* s, uint16_t c, FontId f = F_S, int w = PL_TEXT_W, uint8_t h = 22);
int plHeight();
int plMaxScroll();
void drawScrollArea();
bool scrollTouch(int y);
void calButton(int x, int y, int w, int h, const char* label, uint16_t bg, uint16_t fg, FontId f = F_M);
void drawCalHeader();
void drawDaysGrid();
void dayFrame(int d, uint16_t c);
bool isToday(int y, int m, int d);
void periodTile(int x, int y, const char* label, bool cur, bool shown);
void drawMonthsGrid();
void drawYearsGrid();
void drawCalcIcon();
void ymdDiff(int y1, int m1, int d1, int y2, int m2, int d2, int& yy, int& mm, int& dd);
void appendPart(char* out, size_t n, int v, const char* one, const char* few, const char* many);
void drawCalcDialog();
void drawDayDetails(bool partial = false);
void drawMonthHolidays();
void drawCalPanel();
void drawCalendar(struct tm* t, bool full);
void openCalendar();
void closeCalendar();
void calShift(int months);
uint8_t dvHeight(uint8_t k);
FontId dvFont(uint8_t k);
void dvAddLine(int off, int len, uint8_t kind);
void dvCopy(const DvLine& l, char* out, size_t n);
int dvWidth(int off, int len);
void dvWrap(int off, int len, uint8_t kind1, uint8_t kindN);
void dvPara(const char* s, uint8_t kind1, uint8_t kindN = 255);
bool dvIsYearItem(const char* p, const char* end);
bool dvFetch(int m, int d);
void dvBuild();
int dvMaxScroll();
void drawDvLine(const DvLine& l, int y);
void drawDvText();
void drawDvHeader(bool loading = false);
void drawDvButtons();
void drawDayView();
void dvLoad(bool first = false);
void openDayView();
void freeDayView();
void closeDayView();
void dvShiftDay(int delta);
void dayViewTap(int x, int y);
bool dvScrollBy(int px);
bool dayViewPoll();
int periodIndex(int x, int y);
void calendarTouch(int x, int y);
void txtOn(const char* s, int x, int y, int w, int h, FontId f, uint16_t fg, uint16_t bg = C_CARD,
           uint8_t datum = TL_DATUM);
void pill(int x, int y, const char* t, uint16_t fg, uint16_t bg, int clearW, int arrow = 0, bool left = false);
int signOf(float v);
void pillColors(int sign, bool dim, uint16_t& fg, uint16_t& bg);
void changePill(int xr, int y, const Quote& q, bool dim, int clearW = 84);
void drawScreenHeader(const char* title, const char* right);
void drawRates(bool full);
void drawMarketCard(int x, int y, const MarketRow* rows, bool full, bool dim);
void drawMarkets(bool full);
void incPill(int xr, int y, long inc, bool has, bool dim, int clearW);
void drawDayBadge(bool has, long day, bool dim);
void drawEyeBadge();
void drawLossesLocked();
void drawEyeProgress(float p);
bool eyeHit(int x, int y);
void eyeHoldStart();
bool eyeHoldTick();
void eyeHoldCancel();
void drawLosses(bool full);
bool fetchQuote(bool rnd, int idx);
void buildQuoteLines(FontId f, uint8_t lh);
void drawQuoteBody();
void drawQuotes();
void openQuotes();
void closeQuotes();
void quotesTouch(int x, int y);
bool fetchNet(bool force);
void fmtUptime(long s, char* out, size_t n);
void drawNetHeader();
void drawNetBody();
void drawNetButtons();
size_t qrEscape(char* out, size_t n, const char* s);
void buildWifiQrText(char* out, size_t n);
uint8_t qrVersionFor(size_t len);
int wrapChars(const char* s, int maxW, char out[][128], int maxLines, FontId f);
void drawWifiQr();
bool speedHttp(const char* path, bool start, char* err, size_t errN, JsonDocument& doc);
bool speedRequest(bool start);
bool ooklaRequest(bool start);
void gaugePoint(float v, int r, int& x, int& y);
void drawNeedle(float v, uint16_t c);
uint16_t speedColor(float v);
int gaugeTextY();
int gaugeUnitY();
void drawGaugeUnit(const char* unit);
void drawGaugeFace(const char* unit);
void gaugeAnimate(float target);
void drawSpeedTabs();
const char* ooklaPhaseText();
void drawSpeedStatus();
void drawSpeedButtons();
void ooklaRow(int i, const char* label, const char* val, bool active);
void fmtOpt(char* out, size_t n, float v, int dec, const char* unit);
void drawOoklaTable();
float ooklaGaugeValue();
const char* ooklaUnit();
void drawSpeedScreen();
void speedFrame();
void speedStart();
void speedTabSelect(uint8_t tab);
void drawConfirmDialog(const char* title, const char* l1, const char* l2);
bool dialogOkHit(int x, int y);
void drawRebootDialog();
bool postReboot();
void drawNet(bool full);
void netRecheck();
void openNet();
void closeNet();
void netTouch(int x, int y);
void drawThemeSwatch(int i);
void infoCell(int col, int row, const char* label, const char* val);
void drawSettingsInfo();
void drawSettingsButtons();
void drawSettings(bool full);
void openSettings();
void closeSettings();
void settingsTouch(int x, int y);
uint16_t nyBg(int y);
void nyRect(int x, int y, int w, int h);
void nyText(const char* s, int x, int y, FontId f, uint16_t c, uint8_t datum = TL_DATUM);
void drawStar(int cx, int cy, int ro, int ri, uint16_t c);
void drawFlake(const NyFlake& f, uint16_t c);
void drawTree();
int nthWeekday(int year, int month, int nth, int wday);
Decor decorToday();
const char* decorGreeting(Decor d);
const char* decorName(uint8_t i);
void garlandWire(uint16_t c);
void garlandPos(int i, int& x, int& y);
void hangThread(int x, int top, int len);
void xmasBulb(int i, uint16_t c);
void xmasBall(int cx, int cy, int r, uint16_t c);
void smallFlower(int x, int y, uint16_t petal);
void tulip(int x, int bloomY, int stemLen, uint16_t c);
void bunting(const uint16_t* cols, int n);
void wavingFlag(int poleX, int top, const uint16_t* stripes, int n, float phase);
void balloon(int cx, int cy, uint16_t c);
void stGeorgeRibbon();
void carnation(int x, int bloomY, int stemLen);
void confettiStrip(bool all);
void iconClear(int cx);
void snowman(int cx);
void heart(int cx, int cy, int r, uint16_t c);
void noInternet(int cx);
void toyBrick(int x, int y, int w, uint16_t c);
void groundhog(int cx);
void battery(int cx, int level, uint16_t c);
void catFace(int cx, bool blink, uint16_t fur = RGB(240, 150, 60), uint16_t eye = RGB(120, 220, 80));
void piSign(int cx, uint16_t c);
void smiley(int cx, int cy, int r, int eyes);
void lightSaber(int x0, int y0, int x1, int y1, uint16_t c, bool bright);
void towel(int cx);
void ladybug(int cx, int cy, int r);
void camera(int cx, bool flash);
void ufo(int cx, int dy, int light);
void chocolate(int cx);
void trafficLight(int cx, int phase);
void pencil(int cx);
void telnyashka(int cx);
void sleepyMoon(int cx, int step);
void dogFace(int cx, bool tongue);
void beardFace(int cx);
void facetedGlass(int cx);
void pirateFace(int cx);
void friedEgg(int cx);
void necktie(int cx);
void candy(int cx);
void teddy(int cx);
void pumpkin(int cx);
void coffeeCup(int cx, int step);
void dedMoroz(int cx);
void trophy(int cx, bool shine);
void shoppingBag(int cx, int cy, uint16_t c, const char* mark);
void ninja(int cx);
void mitten(int cx, int cy, bool mirror, uint16_t c);
void paperFlake(int cx, int s, uint16_t c);
void funDraw2(Decor d, bool full, bool tick, int step);
void funDraw(Decor d, bool full, bool tick, int step);
void decorDraw(Decor d, bool full);
void nyCountdown(time_t now, long& days, long& secs, int& year, float& progress, bool& celebrate);
int festiveMode();
bool festiveFree(int x, int y);
void drawGift(const Gift& g);
void dotErase(int x, int y, int s);
void dotDraw(int x, int y, int s, uint16_t c);
void launchRocket(Rocket& r);
void burst(const Rocket& r);
void festiveInitParticles();
void festiveFrame();
void festiveDigits(const char* s, int x, int y, int w, int h, int t, int gap, bool full);
void drawFestive(bool full);
Screen homeScreen();
void drawNewYear(bool full);
bool postSensors();
bool fetchHistory();
void drawGraph(bool full);
int ssRy(int rx);
float planetLon(int i, float days);
void planetXY(int i, float days, int& x, int& y);
float daysJ2000();
uint16_t starColor(uint8_t b);
void drawOrbit(int i);
void drawSunCore();
void drawCorona();
void drawSun();
void drawPlanet(int i, int x, int y);
void ssRestore(int x, int y, int r, int skip = -1);
void drawMoon();
void drawSolarStatic();
bool ssBoxFree(int x0, int y0, int w, int h);
void drawSolarLabels();
void drawPlanets(bool full);
int16_t jInt(JsonVariantConst v);
float jFloat(JsonVariantConst v);
bool fetchForecast();
void fmtTemp(char* out, size_t n, int16_t t);
uint16_t balanceLevelColor(int days);
void balanceTile(int x, const char* label, const char* value, DetailIcon icon, uint16_t color);
void drawBalancePopup();
void weatherMetric(int x, int y, uint8_t icon, const char* value, const char* note);
void drawWeatherPopup();
bool fetchWeek();
void drawWeek(bool loading);
void drawPayPopup();
void drawPopup();
void openPopup(PopKind k);
void closePopup();
long tmrLeft();
void drawTimerDigits(bool force, bool visible = true);
void drawTimerKey(int i, bool pressed);
void drawTimerButtons();
void drawTimerStatus();
void drawTimer(bool full);
void tmrTick();
int timerIndex(int x, int y);
void timerTap(int x, int y);
void calcFmt(double v, char* out, size_t n);
double calcEntryVal();
const char* calcOpText(char op);
void drawCalcDisplay();
void drawCalcKey(int i, bool pressed);
void drawCalc(bool full);
void calcApply();
void calcKey(const char* k);
int calcIndex(int x, int y);
void calcTap(int x, int y);
int menuEntries(MenuEntry* out);
void menuTile(int i, int n, int& x, int& y, int& w, int& h);
int menuIndex(int x, int y);
void drawMenuTile(int i, bool pressed);
void drawMenu();
void openMenu();
void closeMenu();
void menuTouch(int x, int y);
void drawCurrent(bool full);
float clockRad(float deg);
void logoArc(int a0, int a1, uint16_t c);
void handTip(float a, float len, float& x, float& y);
void logoHands(float hA, float mA);
void logoBegin();
void logoStage(uint8_t stage, const char* msg);
void logoTick();
void logoFinish();
void drawWrench(int cx, int cy, float deg, int len, uint16_t c, uint16_t bg, bool outline);
void drawUpdateLogo(int cx, int cy);
void drawCountdown(unsigned long leftMs);
void setupOTA();
bool timeValid();
void setup();
bool weekHit(int x, int y);
void mainTap(int tx, int ty);
bool overlayOpen();
int touchKey(int x, int y);
void touchFeedback(bool pressed);
bool mainTouchPoll(bool& countdownShown);
void loop();
template <typename F>
void waitWhile(F cond, unsigned long timeoutMs) {
    unsigned long t0 = millis();
    while (cond() && millis() - t0 < timeoutMs) {
        logoTick();
        service();
    }
}


