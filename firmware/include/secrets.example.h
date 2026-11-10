#pragma once
// Скопируйте этот файл в secrets.h и впишите свои значения.
// secrets.h не коммитится (см. .gitignore).

#define WIFI_SSID   "NoHopeNetwork"
#define WIFI_PASS   "********"
#define SERVER_HOST "clock.blackcamel.ru"   // сервер часов на хостинге (порт 777 — в config.h)
#define API_TOKEN   "впишите-токен"        // покажет установщик сервера, он же в /etc/diy-clock/server.conf

// Необязательно: пароль для OTA (тогда в platformio.ini раскомментируйте upload_flags)
// #define OTA_PASSWORD "change-me"

// Необязательно: другая сеть для QR-кода в окне Internet checker (например, гостевая).
// Без этих строк QR ведёт в WIFI_SSID / WIFI_PASS.
// #define QR_WIFI_SSID "Гости"
// #define QR_WIFI_PASS "пароль-для-гостей"

// Необязательно: другой порт сервера (по умолчанию 777)
// #define SERVER_PORT 777

// Необязательно: аварийный режим (точка Wi-Fi часов, когда домашней сети нет — см. include/rescue.h).
// Без этих строк сеть DIY-Clock-SOS, пароль «sos-xxxx» показывается на экране часов.
// #define RESCUE_AP_SSID "DIY-Clock-SOS"
// #define RESCUE_AP_PASS "свой-пароль-8+"
