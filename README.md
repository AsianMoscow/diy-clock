**English** · [Русский](README.ru.md) · [Español](README.es.md)

# DIY Clock on ESP8266

A desktop clock with a 480×320 touchscreen. The main screen shows the time,
weather and indoor sensor readings. Tap a card to open details: for example,
hourly forecast for weather, or the balance forecast and a payment QR code for
the provider balance.

![Main screen, menu, timer and calculator](assets/previews/preview.png)

The clock runs on a Wemos D1 mini (ESP8266). A separate Python server collects
data from the internet; it can run on a computer in a home network or on a VPS.

## Device components

![DIY Clock device architecture](assets/diagrams/device-schematic-en.png)

### Hardware

| Component | Model / chip | Purpose | Interface and notes |
| --- | --- | --- | --- |
| Microcontroller | Wemos D1 mini, ESP8266EX | Runs the firmware, drives the display and talks to the server | 160 MHz, 4 MB flash, ~80 KB DRAM, 2.4 GHz Wi-Fi, Arduino framework |
| Display | MHS-3.5″ TFT, 480×320, ILI9486 | Main UI output | SPI at 40 MHz; 5 V backlight and 3.3 V logic; ST7796 panels are also supported |
| Touchscreen | XPT2046 resistive controller | Touch input | SPI at 2.5 MHz, shares the SPI bus with the display; `TP_IRQ` is not used |
| Temperature / humidity sensor | DHT22 (AM2302) | Indoor climate | 1-wire data line on `D1`; polled every 10 s |
| Barometer | BMP280 | Indoor pressure and temperature | Shared SPI bus, chip select on `D4`; polled every 10 s |
| Power | USB 5 V input | Powers the board | On-board 3.3 V regulator; the display backlight needs 5 V |

The display, touch controller and barometer share one SPI bus. The ESP8266 uses
3.3 V logic; the display backlight is powered from 5 V.

| Connection | D1 mini pin | GPIO | Notes |
| --- | --- | --- | --- |
| SPI clock | D5 | GPIO14 | Shared `SCLK` |
| SPI MISO | D6 | GPIO12 | Shared `MISO` |
| SPI MOSI | D7 | GPIO13 | Shared `MOSI` |
| Display chip select | D8 | GPIO15 | Boot strapping pin: keep high at boot |
| Display data/command | D3 | GPIO0 | Boot strapping pin: keep high at boot |
| Display reset | D0 | GPIO16 | — |
| Touch chip select | D2 | GPIO4 | `TP_IRQ` is left unconnected |
| DHT22 data | D1 | GPIO5 | 1-wire, 10 kΩ pull-up recommended |
| BMP280 chip select | D4 | GPIO2 | Boot strapping pin: keep high at boot |

Before powering up, check the [power, pinout and boot-level notes](ai-agents/FIRMWARE.md)
(in Russian). Avoid external pull-downs on `D3`, `D4` and `D8`: they are sampled
at boot and must stay high.

### Firmware (PlatformIO / Arduino)

`firmware/src/main.cpp` only delegates to `setup()` and `loop()`. The code is
split into modules with a one-way dependency direction:

- `app/` — startup shell, input, navigation loop, periodic jobs and OTA.
- `core/` — data model, platform helpers, sensors, server data, history,
  storage, theme, formatting, diagnostics, link health, notifications and
  internet state.
- `ui/` — drawing primitives, widgets, screen chrome, scrolling, segment
  digits, icons and QR codes.
- `features/` — clock screen, menu, calendar, day view, balance, rates, markets,
  losses, home graphs, quotes, network check, speed test, settings, planets,
  decorations, New Year countdown, timer, calculator, notifications, logo and
  popups.

The clock interface is available in Russian, English and Spanish. The language
is selected with the `RU / EN / ES` buttons in Settings and saved in EEPROM;
Russian is the default. UI translations live in `firmware/tools/i18n.tsv` and
are compiled into a PROGMEM lookup table by `firmware/tools/make_i18n.py`.

Libraries: `TFT_eSPI`, `ArduinoJson`, DHT sensor library for ESPx, Adafruit
BMP280 and a QR code library. PlatformIO environments include `usb`, `ota`,
`display_test`, `touch_cal` and several display/touch timing variants (`dt_*`).

Runtime schedule: sensors are polled every 10 s, the clock summary is fetched
every 60 s, and sensor history is uploaded every 30 minutes. The default time
zone is `MSK-3`; NTP uses the server host first and `pool.ntp.org` as fallback.
After the first USB flash, `TOUCH_CALIBRATION` can be calibrated with the
`touch_cal` environment and stored in `firmware/include/config.h`.

### Python server

`server/server.py` is an `aiohttp` service that runs background updates of
internet sources and keeps the data cached for the clock:

- provider balance and payment details;
- weather and hourly forecast from Open-Meteo;
- currency rates from the Central Bank of Russia, commodities and crypto;
- losses, Wikipedia “day in history” facts and quotes;
- internet availability checks, speed tests and router reboot requests;
- indoor sensor history in `history.json` for up to 35 days.

`server/week.py` is a separate process on port 8098 that builds weekly
summaries. Settings are read from `server/server.conf`; the template is
[server/server.conf.example](server/server.conf.example). `BILL_LOGIN` and
`BILL_PASSWORD` are required, while `HOST`, `PORT`, coordinates, low-balance
threshold, network checks, reboot token, speed-test settings and other options
are optional.

### Deployment and OTA pipeline

The `deploy/` directory contains systemd units, a Caddy HTTPS reverse proxy
(`:443 → 127.0.0.1:8080`), the GitHub webhook server (`hook_server.py` on port
8099), the firmware build script and the OTA relay script. In the reference
setup, a push to `dev` triggers a build on the VPS; a Raspberry Pi in the home
network polls the OTA directory and flashes the clock over Wi-Fi with
`espota.py` on port 8266. Build results are recorded in [BUILD.md](BUILD.md).
The HTTPS proxy protects browser access, but the clock itself talks to the API
over plain HTTP without TLS, so restrict the server port to a trusted network.

## Features

| Screen | Capabilities |
| --- | --- |
| Climate | Indoor temperature, humidity and pressure, [home graphs](ai-agents/SCREENS.md), weather and hourly forecast |
| Calendar | Date picker, holidays, facts of the day, interval between dates |
| Finance | Provider balance, payment QR code, exchange rates, cryptocurrencies and commodities |
| Summaries | Loss statistics and weekly dynamics when the summary service is configured |
| Tools | Timer with remaining time on the main screen, calculator, network availability check, Wi-Fi QR code |
| Extras | Quotes, Solar System, holiday decorations and New Year countdown |

### Graphite gallery

| Balance | Weather |
| --- | --- |
| ![Balance and monthly reserve](assets/previews/preview_balance.png) | ![Hourly forecast](assets/previews/preview_forecast.png) |
| Calendar and summaries | Weekly dynamics |
| ![Light Graphite theme](assets/previews/preview_graphite.png) | ![Weekly summary](assets/previews/preview_week.png) |

The screenshots show demo data. [All previews](assets/previews/) ·
[Screen descriptions](ai-agents/SCREENS.md) (in Russian)

## Quick start

You need Python 3 with `venv` and `pip`, [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html)
and a data-capable USB cable. Run each block from the repository root unless
noted otherwise.

### 1. Start the server

On Linux:

```sh
cd server
./install.sh
```

The installer creates a virtual environment and `server.conf` from the
template. Edit `server.conf`: set `HOST` to the local IP address of the server,
keep `PORT=8080`, and provide `BILL_LOGIN` and `BILL_PASSWORD` for the supported
billing provider. Set `LAT` and `LON` for your city's forecast. Then run:

```sh
./run.sh
```

Check the API from another machine on the network (replace the address):

```sh
curl -fsS http://192.168.1.50:8080/api/v1/status
```

### 2. Configure and flash the clock

```sh
cd firmware
cp -n include/secrets.example.h include/secrets.h
```

Set `WIFI_SSID`, `WIFI_PASS` and `SERVER_HOST` in `include/secrets.h`.
`SERVER_HOST` is `"192.168.1.50"` without protocol or port. If you changed the
port, update `SERVER_PORT` in [config.h](firmware/include/config.h). Never
commit `secrets.h` or `server.conf`.

Connect the board over USB and run the first touch calibration from `firmware/`:

```sh
pio run -e touch_cal -t upload
pio device monitor
```

Touch the on-screen markers, copy `TOUCH_CALIBRATION` from the monitor into
`include/config.h`, close the monitor and flash the main firmware:

```sh
pio run -e usb -t upload
```

### 3. Verify the connection

After the first exchange, the device appears in `clients` of
`/api/v1/status`. If the clock joins Wi-Fi but screens stay empty, check the
server address, TCP port 8080 and source states in `sources`. Diagnostic builds
are described in [FIRMWARE.md](ai-agents/FIRMWARE.md) (in Russian).

## Data flow and API

```mermaid
flowchart LR
    S[Internet sources] --> B[Python / aiohttp]
    B --> C[Cache and history]
    C --> B
    B -->|JSON over HTTP| E[ESP8266]
    D[DHT22 and BMP280] --> E
    E -->|Readings every 30 min| B
    E --> T[Touchscreen]
```

The server refreshes sources in the background. The clock receives a compact
summary from the cache and requests details for individual screens. Sensor
history is kept in `history.json` for up to 35 days.

| Request | Result |
| --- | --- |
| `GET /api/v1/clock` | Main-screen summary (compact `GET /api/v2/clock` is also available) |
| `GET /api/v1/status` | Server version, sources and clients |
| `POST /api/v1/sensors` | Accept temperature, humidity and pressure |
| `GET /api/v1/history?hours=24&points=144` | Graph data: day, week (`hours=168&points=84`), month (`720&120`) |
| `GET /api/v1/forecast` | Hourly forecast |
| `GET /api/v1/day?m=10&d=13` | Facts for the selected day |
| `GET /api/v1/quote` | Quote of the day |
| `GET /api/v1/net` | Internet checker state and checks |
| `GET|POST /api/v1/speed`, `GET|POST /api/v1/ookla` | Connection speed tests |
| `POST /api/v1/reboot` | Router reboot request (requires token) |
| `GET /api/balance` | Legacy balance endpoint |

[All API routes](server/server.py) · [Server setup](ai-agents/SERVER.md) (in Russian).
Weekly summaries are served by [week.py](server/week.py) on port 8098.

## Project structure

```text
firmware/
├── include/       settings, headers and fonts
├── src/
│   ├── main.cpp   setup() and loop() entry points
│   ├── app/       startup, navigation, input and OTA
│   ├── core/      data, network, sensors and storage
│   ├── ui/        text, widgets and shared drawing
│   └── features/  screens and their behavior
└── tools/         resource and version generation
server/            Python server and weekly summary service
deploy/            services, webhook, build and OTA delivery
deploy/windows/    PowerShell scripts for publishing and release
assets/previews/   screen images and animations
assets/diagrams/   generated device schematics (EN / RU)
tools/             helper scripts, including the diagram generator
ai-agents/         topic guides, tasks and history (Russian)
```

## Build, updates and releases

From `firmware/`, run `pio run -e usb` to build without flashing. After the
first USB flash, update over Wi-Fi: check `upload_port` in
[platformio.ini](firmware/platformio.ini) and run `pio run -e ota -t upload`
from a network that can reach the device.

In the [reference infrastructure](ai-agents/VPS.md), a push to `dev` triggers
the webhook: the VPS builds the firmware, and a Raspberry Pi in the home network
fetches it and delivers it to the clock. For your own installation, configure
this channel separately.

The working branch is `dev`; the release branch is `main`. The version is
stored in [firmware/VERSION](firmware/VERSION). On `dev` (and other non-`main`
branches) a `-dev` suffix is added; on `main` the clean version is used.
[GitHub Actions](.github/workflows/ci.yml) checks the server and builds the
firmware on every push. On `main`, after a successful build, CI also creates a
tag and GitHub release.

Documentation: [Architecture](ai-agents/ARCHITECTURE.md) ·
[Development](ai-agents/DEVELOPMENT.md) · [UI design](ai-agents/DESIGN.md) ·
[History](ai-agents/HISTORY.md) (all in Russian)

## License

[GNU GPL v3.0 only](LICENSE) · © 2026 AsianMoscow
