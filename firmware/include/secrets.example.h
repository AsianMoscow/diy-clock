// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 AsianMoscow
#pragma once
// Скопируйте этот файл в secrets.h и впишите свои значения.
// secrets.h не коммитится (см. .gitignore).

#define WIFI_SSID   "NoHopeNetwork"
#define WIFI_PASS   "********"
#define SERVER_HOST "192.168.10.10"

// Необязательно: пароль для OTA (тогда в platformio.ini раскомментируйте upload_flags)
// #define OTA_PASSWORD "change-me"

// Необязательно: другая сеть для QR-кода в окне Internet checker (например, гостевая).
// Без этих строк QR ведёт в WIFI_SSID / WIFI_PASS.
// #define QR_WIFI_SSID "Гости"
// #define QR_WIFI_PASS "пароль-для-гостей"

// Необязательно: перезагрузка роутера с часов. Тот же токен — REBOOT_TOKEN в server.conf.
// #define REBOOT_TOKEN "k7Qx2mP9vLr4Tz8w"
