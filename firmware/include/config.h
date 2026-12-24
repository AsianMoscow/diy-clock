// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 AsianMoscow
#pragma once
#include "secrets.h"   // WIFI_SSID, WIFI_PASS, SERVER_HOST — см. secrets.example.h

// Личные переключатели для проверок (NY_FESTIVE_TEST, DECOR_TEST, …) — в include/local.h.
// Его нет в git, поэтому git pull на него не ругается. Образец — local.example.h.
#if __has_include("local.h")
#include "local.h"
#endif

// --- Сервер ---
#define SERVER_PORT  8080
#define API_PATH     "/api/v1/clock"

// --- Время ---
#define TZ_INFO      "MSK-3"
#define NTP_PRIMARY  SERVER_HOST      // NTP на роутере, работает без интернета
#define NTP_FALLBACK "pool.ntp.org"

#define OTA_HOSTNAME "ESP8266-Clock-Display"

// --- Тайминги ---
constexpr unsigned long FETCH_INTERVAL_MS  = 60UL * 1000;  // сервер отдаёт из кэша — можно часто
constexpr unsigned long FETCH_RETRY_MS     = 15UL * 1000;
constexpr unsigned long HTTP_TIMEOUT_MS    = 3000;
constexpr unsigned long SCREEN_TIMEOUT_MS  = 60UL * 1000;  // возврат на главный экран без касаний
constexpr unsigned long COUNTDOWN_MS       = 3UL * 1000;   // последние секунды — отсчёт в правом нижнем углу
constexpr unsigned long DAY_VIEW_TIMEOUT_MS = 90UL * 1000; // карточка дня в календаре: время на чтение
constexpr unsigned long AGE_REDRAW_MS      = 30UL * 1000;  // обновление подписей "Xm ago"
constexpr unsigned long NET_AUTO_FIRST_MS   = 20UL * 1000;  // первая фоновая проверка сети после старта
constexpr unsigned long NET_AUTO_CHECK_MS   = 5UL * 60 * 1000;  // автоматическая проверка Internet checker
constexpr unsigned long NET_AUTO_TIMEOUT_MS = 12UL * 1000;  // таймаут фоновой проверки force=1

// --- Когда данные считаются устаревшими, сек ---
constexpr long STALE_BALANCE_SEC = 3L * 3600;
constexpr long STALE_WEATHER_SEC = 2L * 3600;
constexpr long STALE_RATES_SEC   = 4L * 86400;   // ЦБ не публикует курсы в выходные
constexpr long STALE_MARKETS_SEC = 1L * 3600;
constexpr long STALE_LOSSES_SEC  = 2L * 86400;

// --- Датчик в комнате DHT22 ---
#define DHT_PIN 5                                          // D1
constexpr unsigned long DHT_INTERVAL_MS   = 10UL * 1000;   // DHT22 нельзя опрашивать чаще 2 с
constexpr unsigned long STALE_INDOOR_MS   = 60UL * 1000;

// --- Графики: часы раз в 30 минут отправляют показания на сервер (история до 35 суток) ---
constexpr unsigned long SENSORS_POST_MS    = 30UL * 60 * 1000;
constexpr unsigned long SENSORS_RETRY_MS   = 60UL * 1000;          // повтор после ошибки
constexpr unsigned long HISTORY_REFRESH_MS = 5UL * 60 * 1000;  // обновлять график, пока он открыт
constexpr float INDOOR_TEMP_OFFSET = 0.0f;   // поправка, если датчик подогревается от платы, напр. -1.5

// --- Барометр BMP280 ---
// SPI (по умолчанию): 6-контактный модуль сидит на общей шине с дисплеем, CSB -> D4.
// I2C: для 4-контактных модулей, SDA -> D4, SCL -> D1; DHT22 тогда перенести на D0 (DHT_PIN 16),
//      а RESET дисплея — на RST платы (TFT_RST=-1 в platformio.ini).
#define BMP_USE_SPI 1
#define BMP_CS_PIN  2          // D4 (SPI)
#define BMP_SDA_PIN 2          // D4 (I2C)
#define BMP_SCL_PIN 5          // D1 (I2C)
constexpr unsigned long BMP_INTERVAL_MS = 10UL * 1000;
constexpr uint32_t PRESSURE_SAMPLE_SEC  = 600;   // шаг истории давления для прогноза
constexpr float ALTITUDE_M = 30.0f;              // высота над уровнем моря, м (для прогноза)

// --- Баланс ---
constexpr float DAILY_CHARGE_RUB = 29.35f;       // списание каждый день около полуночи
constexpr uint16_t WEEK_PORT = 8098;             // отдельная служба недельных сводок
constexpr int BALANCE_WARN_DAYS = 7;             // жёлтый, если хватит на столько дней или меньше
constexpr int BALANCE_BAD_DAYS  = 3;             // красный
// Страница входа в кабинет провайдера для QR-кода «Пополнить» на часах.
constexpr char BILL_PAY_URL[] = "https://bill.annex.pro/login/?next=/";

// --- Оформление ---
// 1 — карточки с заливкой (как в Windows 11), 0 — только контур на чёрном фоне.
// Если на тёмной заливке всё равно заметна рябь (особенность TN-матрицы), поставьте 0.
#define CARDS_FILLED 1

// --- Цифры часов ---
#define SEG_COLOR   0x182536   // цвет цифр HH:MM в теме «Графит» (RGB)
#define CLOCK_ANIM  1          // 1 — плавное появление, 0 — мгновенно

// --- Калибровка тача: замените строкой из env:touch_cal ---
// Последнее число — флаги ориентации: 1 — поменять оси X/Y, 2 — отразить X, 4 — отразить Y.
// Если касания путают верх и низ — прибавьте или вычтите 4 (7 <-> 3), лево и право — 2.
#define TOUCH_CALIBRATION { 450, 3400, 350, 3400, 3 }

// --- QR-код для подключения к Wi-Fi (окно Internet checker → «QR») ---
// По умолчанию — сеть, к которой подключены сами часы (secrets.h). Для гостевой сети задайте
// в secrets.h QR_WIFI_SSID и QR_WIFI_PASS (пустой пароль — открытая сеть).
#ifndef QR_WIFI_SSID
#define QR_WIFI_SSID WIFI_SSID
#define QR_WIFI_PASS WIFI_PASS
#endif
#ifndef QR_SHOW_PASS
#define QR_SHOW_PASS 0   // 1 — пароль виден текстом рядом с кодом, 0 — только код
#endif

// --- Перезагрузка роутера из окна Internet checker ---
// Токен должен совпадать с REBOOT_TOKEN в server.conf; задаётся в secrets.h.
#ifndef REBOOT_TOKEN
#define REBOOT_TOKEN ""
#endif

// --- Праздничная страница «Сегодня Новый год!» (салют, ёлка, подарки, снег) ---
// Показывается вместо обратного отсчёта 31 декабря и 1 января.
// Для проверки в любой день: 1 — как 31 декабря (отсчёт до полуночи), 2 — как 1 января.
// После проверки верните 0!
#ifndef NY_FESTIVE_TEST
#define NY_FESTIVE_TEST 0
#endif
// 1 — в эти два дня часы сами возвращаются на праздничную страницу (вместо главного экрана)
#ifndef NY_FESTIVE_AUTO
#define NY_FESTIVE_AUTO 1
#endif

// --- Праздничные украшения главного экрана ---
// Рождество (гирлянда, шар, звезда), 8 Марта (цветы, тюльпаны), 1 Мая (флажки, шарики),
// 9 Мая (георгиевская лента, звезда, гвоздика), 12 июня — День России (триколор),
// 24 августа — День независимости Украины (сине-жёлтые флаги). Поздравление — в строке состояния.
// Какие праздники украшать (сложить): 1 Рождество, 2 — 8 Марта, 4 — 1 Мая, 8 — 9 Мая,
// 16 — День России, 32 — День независимости Украины, 64 — шуточные праздники
// (38 штук: снеговик, кошки, число Пи, НЛО, тельняшка, Дед Мороз, варежка…). 127 — все.
#ifndef DECOR_ENABLED
#define DECOR_ENABLED 127
#endif
// Рождество: 1 — 7 января (православное), 2 — 25 декабря, 3 — оба дня
#ifndef XMAS_DATES
#define XMAS_DATES 1
#endif
// Проверка в любой день (лучше задавать в local.h): 0 — по календарю, 1 — Рождество,
// 2 — 8 Марта, 3 — 1 Мая, 4 — 9 Мая, 5 — День России, 6 — День независимости Украины
#ifndef DECOR_TEST
#define DECOR_TEST 0
#endif
// Отладка праздников (лучше в local.h): 1 — на главном экране касание строки состояния внизу
// листает подряд: по календарю → Рождество → 8 Марта → 1 Мая → 9 Мая → День России →
// День независимости Украины → 31 декабря → 1 января → снова по календарю.
#ifndef HOLIDAY_DEBUG
#define HOLIDAY_DEBUG 0
#endif
