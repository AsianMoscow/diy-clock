#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
"""Генерирует схему устройства для README на английском, русском и испанском.

Требуется Pillow и шрифты DejaVu Sans. Запуск из корня репозитория:
    python3 tools/make_device_diagram.py
Результат: assets/diagrams/device-schematic-en.png, -ru.png и -es.png.
"""

from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
OUT_DIR = ROOT / "assets" / "diagrams"
FONT_DIR = Path("/usr/share/fonts/truetype/dejavu")

TEXT_STRINGS = {
    "en": {
        "title": "DIY Clock — Device Architecture",
        "subtitle": "Hardware, firmware, Python server and OTA pipeline",
        "device_title": "Clock device — Wemos D1 mini (ESP8266)",
        "network_title": "Wi-Fi, server and OTA",
        "usb_title": "USB power",
        "usb_body": ["5 V input", "3.3 V regulator"],
        "mcu_title": "Wemos D1 mini",
        "mcu_body": ["ESP8266EX · 160 MHz", "4 MB flash · 80 KB DRAM", "2.4 GHz Wi-Fi · Arduino"],
        "spi_title": "Shared SPI bus",
        "spi_body": "D5 SCLK · D6 MISO · D7 MOSI",
        "dht_title": "DHT22",
        "dht_body": ["Temperature + humidity", "1-wire · D1 (GPIO5)", "Polled every 10 s"],
        "display_title": "TFT display 3.5\"",
        "display_body": ["MHS-3.5\" · 480×320", "ILI9486 · SPI 40 MHz", "5 V backlight · 3.3 V logic", "CS D8 · DC D3 · RST D0"],
        "touch_title": "Touch XPT2046",
        "touch_body": ["Resistive · SPI 2.5 MHz", "TP_CS D2 · TP_IRQ n/c"],
        "bmp_title": "BMP280 barometer",
        "bmp_body": ["Pressure + temperature", "SPI (shared) · CSB D4", "Polled every 10 s"],
        "wifi_title": "Wi-Fi 2.4 GHz",
        "wifi_body": ["Home LAN"],
        "sources_title": "Internet sources",
        "sources_body": ["billing · Open-Meteo · CBR", "markets · crypto · Wikipedia"],
        "server_title": "Python server :8080",
        "server_body": ["aiohttp · background updates", "cache + history.json (35 days)", "REST API /api/v1/*", "week.py :8098 (weekly)"],
        "browser_title": "Browser / status",
        "browser_body": ["HTTPS :443 · Caddy", "proxy → 127.0.0.1:8080"],
        "github_title": "GitHub",
        "github_body": ["Actions CI · webhook", "dev — build", "main — release"],
        "build_title": "Webhook + build",
        "build_body": ["hook_server.py :8099", "build-firmware.sh", "dev/main → artifacts", "dev/main → OTA directory"],
        "relay_title": "OTA relay · RPi",
        "relay_body": ["Raspberry Pi · timer 1 min", "pulls /ota/latest + firmware", "espota.py → clock :8266"],
        "lbl_http": ["HTTP JSON :8080", "clock + sensors"],
        "lbl_https": "HTTPS",
        "lbl_hook": "webhook",
        "lbl_ota_pull": "OTA pull",
        "lbl_espota": "OTA over Wi-Fi · espota :8266",
        "lbl_spi": "SPI",
        "lbl_dht": "D1 · 1-wire",
        "lbl_bmp": "D4 · CSB",
        "lbl_usb": "5 V",
        "footer": "Sensors polled every 10 s  ·  clock summary fetched every 60 s  ·  sensor history uploaded every 30 min",
    },
    "ru": {
        "title": "DIY-часы — схема устройства",
        "subtitle": "Железо, прошивка, Python-сервер и OTA-конвейер",
        "device_title": "Часы — Wemos D1 mini (ESP8266)",
        "network_title": "Wi-Fi, сервер и OTA",
        "usb_title": "Питание USB",
        "usb_body": ["Вход 5 В", "Стабилизатор 3,3 В"],
        "mcu_title": "Wemos D1 mini",
        "mcu_body": ["ESP8266EX · 160 МГц", "4 МБ flash · 80 КБ DRAM", "Wi-Fi 2,4 ГГц · Arduino"],
        "spi_title": "Общая шина SPI",
        "spi_body": "D5 SCLK · D6 MISO · D7 MOSI",
        "dht_title": "DHT22",
        "dht_body": ["Температура и влажность", "1-wire · D1 (GPIO5)", "Опрос раз в 10 с"],
        "display_title": "TFT-дисплей 3.5\"",
        "display_body": ["MHS-3.5\" · 480×320", "ILI9486 · SPI 40 МГц", "Подсветка 5 В, логика 3,3 В", "CS D8 · DC D3 · RST D0"],
        "touch_title": "Тач XPT2046",
        "touch_body": ["Резистивный · SPI 2,5 МГц", "TP_CS D2 · TP_IRQ не нужен"],
        "bmp_title": "Барометр BMP280",
        "bmp_body": ["Давление и температура", "SPI (общая) · CSB D4", "Опрос раз в 10 с"],
        "wifi_title": "Wi-Fi 2,4 ГГц",
        "wifi_body": ["Домашняя сеть"],
        "sources_title": "Интернет-источники",
        "sources_body": ["биллинг · Open-Meteo · ЦБ", "рынки · крипта · Википедия"],
        "server_title": "Python-сервер :8080",
        "server_body": ["aiohttp · фон. обновление", "кэш + history.json (35 сут.)", "REST API /api/v1/*", "week.py :8098 (неделя)"],
        "browser_title": "Браузер / статус",
        "browser_body": ["HTTPS :443 · Caddy", "прокси → 127.0.0.1:8080"],
        "github_title": "GitHub",
        "github_body": ["Actions CI · webhook", "dev — сборка", "main — релиз"],
        "build_title": "Webhook и сборка",
        "build_body": ["hook_server.py :8099", "build-firmware.sh", "dev/main → артефакты", "dev/main → OTA-каталог"],
        "relay_title": "OTA-релей · RPi",
        "relay_body": ["Raspberry Pi · таймер 1 мин", "берёт /ota/latest и firmware", "espota.py → часы :8266"],
        "lbl_http": ["HTTP JSON :8080", "сводка + датчики"],
        "lbl_https": "HTTPS",
        "lbl_hook": "webhook",
        "lbl_ota_pull": "OTA pull",
        "lbl_espota": "OTA по Wi-Fi · espota :8266",
        "lbl_spi": "SPI",
        "lbl_dht": "D1 · 1-wire",
        "lbl_bmp": "D4 · CSB",
        "lbl_usb": "5 В",
        "footer": "Датчики опрашиваются раз в 10 с  ·  сводка часов — раз в 60 с  ·  история датчиков — раз в 30 мин",
    },
    "es": {
        "title": "Reloj DIY — Arquitectura del dispositivo",
        "subtitle": "Hardware, firmware, servidor Python y canal OTA",
        "device_title": "Reloj — Wemos D1 mini (ESP8266)",
        "network_title": "Wi-Fi, servidor y OTA",
        "usb_title": "Alimentación USB",
        "usb_body": ["Entrada 5 V", "Regulador 3,3 V"],
        "mcu_title": "Wemos D1 mini",
        "mcu_body": ["ESP8266EX · 160 MHz", "4 MB flash · 80 KB DRAM", "Wi-Fi 2,4 GHz · Arduino"],
        "spi_title": "Bus SPI compartido",
        "spi_body": "D5 SCLK · D6 MISO · D7 MOSI",
        "dht_title": "DHT22",
        "dht_body": ["Temperatura y humedad", "1-wire · D1 (GPIO5)", "Lectura cada 10 s"],
        "display_title": "Pantalla TFT 3.5\"",
        "display_body": ["MHS-3.5\" · 480×320", "ILI9486 · SPI 40 MHz", "Luz 5 V · lógica 3,3 V", "CS D8 · DC D3 · RST D0"],
        "touch_title": "Táctil XPT2046",
        "touch_body": ["Resistiva · SPI 2,5 MHz", "TP_CS D2 · TP_IRQ sin uso"],
        "bmp_title": "Barómetro BMP280",
        "bmp_body": ["Presión y temperatura", "SPI (compartido) · CSB D4", "Lectura cada 10 s"],
        "wifi_title": "Wi-Fi 2,4 GHz",
        "wifi_body": ["Red doméstica"],
        "sources_title": "Fuentes de internet",
        "sources_body": ["facturación · Open-Meteo", "Banco Central · mercados", "cripto · Wikipedia"],
        "server_title": "Servidor Python :8080",
        "server_body": ["aiohttp · refresco en fondo", "caché + history.json (35 días)", "REST API /api/v1/*", "week.py :8098 (semanal)"],
        "browser_title": "Navegador / estado",
        "browser_body": ["HTTPS :443 · Caddy", "proxy → 127.0.0.1:8080"],
        "github_title": "GitHub",
        "github_body": ["Actions CI · webhook", "dev — build", "main — release"],
        "build_title": "Webhook y build",
        "build_body": ["hook_server.py :8099", "build-firmware.sh", "dev/main → artefactos", "dev/main → directorio OTA"],
        "relay_title": "Relé OTA · RPi",
        "relay_body": ["Raspberry Pi · temporizador 1 min", "baja /ota/latest y firmware", "espota.py → reloj :8266"],
        "lbl_http": ["HTTP JSON :8080", "datos y sensores"],
        "lbl_https": "HTTPS",
        "lbl_hook": "webhook",
        "lbl_ota_pull": "descarga OTA",
        "lbl_espota": "OTA por Wi-Fi · espota :8266",
        "lbl_spi": "SPI",
        "lbl_dht": "D1 · 1-wire",
        "lbl_bmp": "D4 · CSB",
        "lbl_usb": "5 V",
        "footer": "Sensores cada 10 s  ·  resumen del reloj cada 60 s  ·  historial de sensores cada 30 min",
    },
}

W, H = 1800, 1150
BG = "#0B1220"
PANEL = "#111A2E"
CARD = "#17233B"
BORDER = "#2A3B5C"
TEXT = "#E8EEF9"
MUTED = "#9FB0CC"
CYAN = "#4CC9F0"
GREEN = "#4ADE80"
AMBER = "#FBBF24"
VIOLET = "#A78BFA"


def font(name, size):
    return ImageFont.truetype(str(FONT_DIR / name), size)


F_TITLE = font("DejaVuSans-Bold.ttf", 42)
F_SUBTITLE = font("DejaVuSans.ttf", 20)
F_PANEL = font("DejaVuSans-Bold.ttf", 24)
F_TITLE_BOX = font("DejaVuSans-Bold.ttf", 18)
F_BODY = font("DejaVuSans.ttf", 14)
F_LABEL = font("DejaVuSans-Bold.ttf", 12)
F_TINY = font("DejaVuSans.ttf", 12)
F_FOOTER = font("DejaVuSans.ttf", 15)


def rounded(draw, box, fill=CARD, outline=BORDER, radius=18, width=2):
    draw.rounded_rectangle(box, radius=radius, fill=fill, outline=outline, width=width)


def text_block(draw, box, title, lines, title_color=TEXT, body_color=MUTED, pad_top=18, line_h=21):
    cx = (box[0] + box[2]) / 2
    y = box[1] + pad_top
    tw = draw.textlength(title, font=F_TITLE_BOX)
    draw.text((cx - tw / 2, y), title, font=F_TITLE_BOX, fill=title_color)
    y += 28
    for line in lines:
        lw = draw.textlength(line, font=F_BODY)
        draw.text((cx - lw / 2, y), line, font=F_BODY, fill=body_color)
        y += line_h


def arrow(draw, p1, p2, color=MUTED, width=3, head=12):
    x1, y1 = p1
    x2, y2 = p2
    draw.line((x1, y1, x2, y2), fill=color, width=width)
    dx, dy = x2 - x1, y2 - y1
    length = max((dx * dx + dy * dy) ** 0.5, 1)
    ux, uy = dx / length, dy / length
    px, py = -uy, ux
    a = (x2 - ux * head + px * head * 0.5, y2 - uy * head + py * head * 0.5)
    b = (x2 - ux * head - px * head * 0.5, y2 - uy * head - py * head * 0.5)
    draw.polygon([(x2, y2), a, b], fill=color)


def poly_arrow(draw, points, color=MUTED, width=3, head=12):
    for i in range(len(points) - 2):
        draw.line((*points[i], *points[i + 1]), fill=color, width=width)
    arrow(draw, points[-2], points[-1], color=color, width=width, head=head)


def label(draw, x, y, lines, color=TEXT, center=True, font_obj=F_LABEL, line_h=17):
    if isinstance(lines, str):
        lines = [lines]
    yy = y
    for line in lines:
        lw = draw.textlength(line, font=font_obj)
        if center:
            draw.text((x - lw / 2, yy), line, font=font_obj, fill=color)
        else:
            draw.text((x, yy), line, font=font_obj, fill=color)
        yy += line_h


def render(lang):
    s = TEXT_STRINGS[lang]
    img = Image.new("RGB", (W, H), BG)
    d = ImageDraw.Draw(img)

    d.text((60, 36), s["title"], font=F_TITLE, fill=TEXT)
    d.text((62, 94), s["subtitle"], font=F_SUBTITLE, fill=MUTED)

    # Панели
    rounded(d, (50, 150, 820, 1010), fill=PANEL, radius=24)
    rounded(d, (900, 150, 1750, 1010), fill=PANEL, radius=24)
    d.text((80, 168), s["device_title"], font=F_PANEL, fill=TEXT)
    d.text((930, 168), s["network_title"], font=F_PANEL, fill=TEXT)

    # --- Железо часов ---
    usb = (80, 240, 270, 350)
    rounded(d, usb, fill=CARD, outline=AMBER, radius=14)
    text_block(d, usb, s["usb_title"], s["usb_body"], title_color=AMBER)

    mcu = (290, 390, 525, 555)
    rounded(d, mcu, fill="#162B4A", outline=CYAN, radius=16, width=3)
    text_block(d, mcu, s["mcu_title"], s["mcu_body"], title_color=CYAN)

    # Общая шина SPI
    bus_x = 558
    d.line((bus_x, 280, bus_x, 780), fill=VIOLET, width=4)
    d.line((mcu[2], 470, bus_x, 470), fill=VIOLET, width=4)
    label(d, 541, 448, s["lbl_spi"], color=VIOLET)
    for yy in (295, 435, 778):
        d.line((bus_x - 7, yy, bus_x, yy), fill=VIOLET, width=4)

    display = (580, 205, 810, 355)
    rounded(d, display, fill=CARD, outline=VIOLET, radius=14)
    text_block(d, display, s["display_title"], s["display_body"], title_color=VIOLET, pad_top=14)
    d.line((bus_x, 295, display[0], 295), fill=VIOLET, width=3)

    touch = (580, 375, 810, 480)
    rounded(d, touch, fill=CARD, outline=VIOLET, radius=14)
    text_block(d, touch, s["touch_title"], s["touch_body"], title_color=VIOLET)
    d.line((bus_x, 435, touch[0], 435), fill=VIOLET, width=3)

    dht = (80, 750, 305, 885)
    rounded(d, dht, fill=CARD, outline=GREEN, radius=14)
    text_block(d, dht, s["dht_title"], s["dht_body"], title_color=GREEN)

    bmp = (580, 735, 810, 870)
    rounded(d, bmp, fill=CARD, outline=GREEN, radius=14)
    text_block(d, bmp, s["bmp_title"], s["bmp_body"], title_color=GREEN)
    d.line((bus_x, 778, bmp[0], 778), fill=GREEN, width=3)

    # Питание, DHT22 и CSB барометра
    arrow(d, (270, 300), (290, 420), color=AMBER, width=3)
    label(d, 268, 360, s["lbl_usb"], color=AMBER)
    arrow(d, (315, 555), (200, 750), color=GREEN, width=3)
    label(d, 230, 655, s["lbl_dht"], color=GREEN)
    arrow(d, (465, 555), (575, 775), color=GREEN, width=3)
    label(d, 490, 655, s["lbl_bmp"], color=GREEN)

    # Подпись общей шины под MCU
    d.text((300, 588), s["spi_title"], font=F_TITLE_BOX, fill=VIOLET)
    d.text((300, 616), s["spi_body"], font=F_TINY, fill=MUTED)

    # --- Сеть, сервер, OTA ---
    wifi = (930, 440, 1105, 555)
    rounded(d, wifi, fill=CARD, outline=CYAN, radius=14)
    text_block(d, wifi, s["wifi_title"], s["wifi_body"], title_color=CYAN)

    sources = (1140, 200, 1410, 330)
    rounded(d, sources, fill=CARD, outline=AMBER, radius=14)
    text_block(d, sources, s["sources_title"], s["sources_body"], title_color=AMBER)

    server = (1140, 370, 1410, 600)
    rounded(d, server, fill="#162B4A", outline=GREEN, radius=16, width=3)
    text_block(d, server, s["server_title"], s["server_body"], title_color=GREEN)

    browser = (1490, 380, 1730, 520)
    rounded(d, browser, fill=CARD, outline=CYAN, radius=14)
    text_block(d, browser, s["browser_title"], s["browser_body"], title_color=CYAN)

    github = (925, 745, 1105, 885)
    rounded(d, github, fill=CARD, outline=MUTED, radius=14)
    text_block(d, github, s["github_title"], s["github_body"], title_color=TEXT)

    build = (1175, 750, 1405, 905)
    rounded(d, build, fill=CARD, outline=MUTED, radius=14)
    text_block(d, build, s["build_title"], s["build_body"], title_color=TEXT)

    relay = (1465, 750, 1730, 905)
    rounded(d, relay, fill=CARD, outline=VIOLET, radius=14)
    text_block(d, relay, s["relay_title"], s["relay_body"], title_color=VIOLET)

    # Подпись соединения часов с Wi-Fi (в промежутке между панелями)
    arrow(d, (820, 500), (930, 500), color=CYAN, width=3)
    tag = (812, 412, 932, 476)
    rounded(d, tag, fill=BG, outline=BORDER, radius=10, width=1)
    label(d, 872, 425, s["lbl_http"], color=CYAN, line_h=16, font_obj=F_TINY)

    # Wi-Fi ↔ сервер
    arrow(d, (1105, 488), (1140, 488), color=CYAN, width=3)
    arrow(d, (1140, 515), (1105, 515), color=CYAN, width=2)

    # Источники → сервер
    arrow(d, (1275, 330), (1275, 370), color=AMBER, width=3)

    # Браузер ↔ сервер через Caddy
    arrow(d, (1490, 450), (1410, 450), color=CYAN, width=3)
    label(d, 1450, 420, s["lbl_https"], color=CYAN)
    arrow(d, (1410, 490), (1490, 490), color=MUTED, width=2)

    # OTA-цепочка
    arrow(d, (1105, 820), (1175, 820), color=MUTED, width=3)
    label(d, 1140, 730, s["lbl_hook"], color=MUTED)
    arrow(d, (1405, 820), (1465, 820), color=VIOLET, width=3)
    label(d, 1435, 730, s["lbl_ota_pull"], color=VIOLET)
    poly_arrow(d, [(1600, 905), (1600, 955), (820, 955)], color=VIOLET, width=3)
    label(d, 1110, 965, s["lbl_espota"], color=VIOLET)

    # Сноска
    d.line((60, 1035, 1740, 1035), fill=BORDER, width=2)
    fw = d.textlength(s["footer"], font=F_FOOTER)
    d.text(((W - fw) / 2, 1052), s["footer"], font=F_FOOTER, fill=MUTED)

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    out = OUT_DIR / f"device-schematic-{lang}.png"
    img.save(out, optimize=True)
    return out


def main():
    for lang in ("en", "ru", "es"):
        print(render(lang))


if __name__ == "__main__":
    main()
