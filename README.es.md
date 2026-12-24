[English](README.md) · [Русский](README.ru.md) · **Español**

# Reloj DIY con ESP8266

Reloj de escritorio con pantalla táctil de 480×320. En la pantalla principal se
ven la hora, el tiempo y las lecturas de los sensores de interior. Al tocar una
tarjeta se abren los detalles: por ejemplo, el pronóstico por horas del tiempo o
el cálculo de reserva y el código QR de pago del saldo del proveedor.

![Pantalla principal, menú, temporizador y calculadora](assets/previews/preview.png)

El reloj funciona con un Wemos D1 mini (ESP8266). Un servidor Python independiente
reúne los datos de internet; se puede ejecutar en un ordenador de la red local o
en un VPS.

## Componentes del dispositivo

![Arquitectura del dispositivo Reloj DIY](assets/diagrams/device-schematic-es.png)

### Hardware

| Componente | Modelo / chip | Función | Interfaz y notas |
| --- | --- | --- | --- |
| Microcontrolador | Wemos D1 mini, ESP8266EX | Ejecuta el firmware, controla la pantalla y habla con el servidor | 160 MHz, 4 MB de flash, ~80 KB de DRAM, Wi-Fi 2,4 GHz, framework Arduino |
| Pantalla | MHS-3.5″ TFT, 480×320, ILI9486 | Salida principal de la interfaz | SPI a 40 MHz; retroiluminación de 5 V y lógica de 3,3 V; también se admiten paneles ST7796 |
| Pantalla táctil | Controlador resistivo XPT2046 | Entrada táctil | SPI a 2,5 MHz, comparte el bus SPI con la pantalla; `TP_IRQ` no se usa |
| Sensor de temperatura y humedad | DHT22 (AM2302) | Clima interior | Línea de datos 1-wire en `D1`; lectura cada 10 s |
| Barómetro | BMP280 | Presión y temperatura interiores | Bus SPI compartido, selección de chip en `D4`; lectura cada 10 s |
| Alimentación | Entrada USB de 5 V | Alimenta la placa | Regulador de 3,3 V integrado; la retroiluminación de la pantalla necesita 5 V |

La pantalla, el controlador táctil y el barómetro comparten un mismo bus SPI. La
lógica del ESP8266 funciona a 3,3 V; la retroiluminación de la pantalla se
alimenta a 5 V.

| Conexión | Pin del D1 mini | GPIO | Notas |
| --- | --- | --- | --- |
| Reloj SPI | D5 | GPIO14 | `SCLK` compartido |
| SPI MISO | D6 | GPIO12 | `MISO` compartido |
| SPI MOSI | D7 | GPIO13 | `MOSI` compartido |
| Selección de chip de pantalla | D8 | GPIO15 | Pin de arranque: debe estar alto al iniciar |
| Datos/comandos de pantalla | D3 | GPIO0 | Pin de arranque: debe estar alto al iniciar |
| Reinicio de pantalla | D0 | GPIO16 | — |
| Selección de chip táctil | D2 | GPIO4 | `TP_IRQ` queda sin conectar |
| Datos del DHT22 | D1 | GPIO5 | 1-wire, se recomienda resistencia pull-up de 10 kΩ |
| Selección de chip del BMP280 | D4 | GPIO2 | Pin de arranque: debe estar alto al iniciar |

Antes de encender, compruebe las [notas de alimentación, pines y niveles de
arranque](ai-agents/FIRMWARE.md) (en ruso). Evite pull-down externos en `D3`,
`D4` y `D8`: se muestrean al arrancar y deben permanecer altos.

### Firmware (PlatformIO / Arduino)

`firmware/src/main.cpp` solo delega en `setup()` y `loop()`. El código está
dividido en módulos con dependencias en un solo sentido:

- `app/` — arranque, entrada, bucle de navegación, tareas periódicas y OTA.
- `core/` — modelo de datos, utilidades de plataforma, sensores, datos del
  servidor, historial, almacenamiento, tema, formato, diagnóstico, salud del
  enlace, notificaciones y estado de internet.
- `ui/` — primitivas de dibujo, widgets, marco de pantalla, desplazamiento,
  dígitos de segmentos, iconos y códigos QR.
- `features/` — pantalla del reloj, menú, calendario, vista del día, saldo,
  cotizaciones, mercados, pérdidas, gráficas de casa, citas, comprobación de red,
  test de velocidad, ajustes, planetas, decoraciones, cuenta atrás de Año Nuevo,
  temporizador, calculadora, notificaciones, logotipo y ventanas emergentes.

La interfaz del reloj está disponible en ruso, inglés y español. El idioma se
elige con los botones `RU / EN / ES` en Ajustes y se guarda en la EEPROM; por
defecto es el ruso. Las traducciones están en `firmware/tools/i18n.tsv` y
`firmware/tools/make_i18n.py` genera la tabla PROGMEM.

Bibliotecas: `TFT_eSPI`, `ArduinoJson`, la biblioteca de sensores DHT para ESPx,
Adafruit BMP280 y una biblioteca de códigos QR. Los entornos de PlatformIO
incluyen `usb`, `ota`, `display_test`, `touch_cal` y varias variantes de tiempos
de pantalla/táctil (`dt_*`).

Frecuencia de trabajo: los sensores se leen cada 10 s, el resumen del reloj se
consulta cada 60 s y el historial de sensores se envía cada 30 minutos. La zona
horaria predeterminada es `MSK-3`; NTP usa primero el host del servidor y
`pool.ntp.org` como alternativa. Tras el primer flasheo por USB, la calibración
`TOUCH_CALIBRATION` se puede obtener con el entorno `touch_cal` y guardar en
`firmware/include/config.h`.

### Servidor Python

`server/server.py` es un servicio `aiohttp` que actualiza en segundo plano las
fuentes de internet y mantiene los datos en caché para el reloj:

- saldo del proveedor y datos de pago;
- tiempo y pronóstico por horas de Open-Meteo;
- tipos de cambio del Banco Central de Rusia, materias primas y criptomonedas;
- pérdidas, efemérides de Wikipedia y citas;
- comprobaciones de disponibilidad de internet, tests de velocidad y peticiones
  de reinicio del router;
- historial de los sensores interiores en `history.json` durante hasta 35 días.

`server/week.py` es un proceso independiente en el puerto 8098 que genera
resúmenes semanales. La configuración se lee de `server/server.conf`; la
plantilla es [server/server.conf.example](server/server.conf.example). `BILL_LOGIN`
y `BILL_PASSWORD` son obligatorios, mientras que `HOST`, `PORT`, coordenadas,
umbral de saldo bajo, comprobaciones de red, token de reinicio, ajustes de test
de velocidad y otras opciones son opcionales.

### Despliegue y canal OTA

El directorio `deploy/` contiene unidades systemd, el proxy inverso HTTPS de
Caddy (`:443 → 127.0.0.1:8080`), el servidor de webhook de GitHub
(`hook_server.py` en el puerto 8099), el script de compilación del firmware y el
script del relé OTA. En la instalación de referencia, un push a `dev` inicia una
compilación en el VPS; una Raspberry Pi de la red doméstica consulta el directorio
OTA y flashea el reloj por Wi-Fi con `espota.py` en el puerto 8266. Los resultados
de compilación se registran en [BUILD.md](BUILD.md). El proxy HTTPS protege el
acceso desde el navegador, pero el reloj se comunica con la API por HTTP sin TLS,
así que restrinja el puerto del servidor a una red de confianza.

## Funciones

| Pantalla | Capacidades |
| --- | --- |
| Clima | Temperatura, humedad y presión interiores, [gráficas de casa](ai-agents/SCREENS.md), tiempo y pronóstico por horas |
| Calendario | Selector de fecha, festivos, efemérides del día e intervalo entre fechas |
| Finanzas | Saldo del proveedor, código QR de pago, tipos de cambio, criptomonedas y materias primas |
| Resúmenes | Estadísticas de pérdidas y evolución semanal si el servicio de resúmenes está configurado |
| Herramientas | Temporizador con tiempo restante en la pantalla principal, calculadora, comprobación de red y código QR de Wi-Fi |
| Extras | Citas, Sistema Solar, decoraciones festivas y cuenta atrás de Año Nuevo |

### Galería Graphite

| Saldo | Tiempo |
| --- | --- |
| ![Saldo y reserva mensual](assets/previews/preview_balance.png) | ![Pronóstico por horas](assets/previews/preview_forecast.png) |
| Calendario y resúmenes | Evolución semanal |
| ![Tema Graphite claro](assets/previews/preview_graphite.png) | ![Resumen semanal](assets/previews/preview_week.png) |

Las capturas muestran datos de demostración. [Todas las vistas previas](assets/previews/) ·
[Descripción de pantallas](ai-agents/SCREENS.md) (en ruso)

## Inicio rápido

Necesita Python 3 con `venv` y `pip`, [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html)
y un cable USB con transferencia de datos. Ejecute cada bloque desde la raíz del
repositorio salvo que se indique lo contrario.

### 1. Inicie el servidor

En Linux:

```sh
cd server
./install.sh
```

El instalador crea un entorno virtual y `server.conf` a partir de la plantilla.
Edite `server.conf`: ponga en `HOST` la IP local del servidor, deje `PORT=8080` e
indique `BILL_LOGIN` y `BILL_PASSWORD` del proveedor de facturación compatible.
Ajuste `LAT` y `LON` para el pronóstico de su ciudad. Después ejecute:

```sh
./run.sh
```

Compruebe la API desde otra máquina de la red (sustituya la dirección):

```sh
curl -fsS http://192.168.1.50:8080/api/v1/status
```

### 2. Configure y flashee el reloj

```sh
cd firmware
cp -n include/secrets.example.h include/secrets.h
```

Defina `WIFI_SSID`, `WIFI_PASS` y `SERVER_HOST` en `include/secrets.h`.
`SERVER_HOST` es `"192.168.1.50"`, sin protocolo ni puerto. Si cambió el puerto,
actualice `SERVER_PORT` en [config.h](firmware/include/config.h). Nunca suba
`secrets.h` ni `server.conf` al repositorio.

Conecte la placa por USB y realice la primera calibración táctil desde `firmware/`:

```sh
pio run -e touch_cal -t upload
pio device monitor
```

Toque las marcas en pantalla, copie `TOUCH_CALIBRATION` del monitor en
`include/config.h`, cierre el monitor y flashee el firmware principal:

```sh
pio run -e usb -t upload
```

### 3. Compruebe la conexión

Tras el primer intercambio, el dispositivo aparece en `clients` de
`/api/v1/status`. Si el reloj se conecta al Wi-Fi pero las pantallas siguen
vacías, revise la dirección del servidor, el puerto TCP 8080 y el estado de las
fuentes en `sources`. Las compilaciones de diagnóstico se describen en
[FIRMWARE.md](ai-agents/FIRMWARE.md) (en ruso).

## Flujo de datos y API

```mermaid
flowchart LR
    S[Fuentes de internet] --> B[Python / aiohttp]
    B --> C[Caché e historial]
    C --> B
    B -->|JSON por HTTP| E[ESP8266]
    D[DHT22 y BMP280] --> E
    E -->|Lecturas cada 30 min| B
    E --> T[Pantalla táctil]
```

El servidor actualiza las fuentes en segundo plano. El reloj recibe un resumen
compacto de la caché y solicita los detalles de cada pantalla. El historial de
sensores se guarda en `history.json` durante hasta 35 días.

| Petición | Resultado |
| --- | --- |
| `GET /api/v1/clock` | Resumen de la pantalla principal (también existe `GET /api/v2/clock` compacto) |
| `GET /api/v1/status` | Versión del servidor, fuentes y clientes |
| `POST /api/v1/sensors` | Recepción de temperatura, humedad y presión |
| `GET /api/v1/history?hours=24&points=144` | Datos de gráficas: día, semana (`hours=168&points=84`), mes (`720&120`) |
| `GET /api/v1/forecast` | Pronóstico por horas |
| `GET /api/v1/day?m=10&d=13` | Efemérides del día seleccionado |
| `GET /api/v1/quote` | Cita del día |
| `GET /api/v1/net` | Estado y comprobaciones del Internet checker |
| `GET|POST /api/v1/speed`, `GET|POST /api/v1/ookla` | Tests de velocidad de conexión |
| `POST /api/v1/reboot` | Petición de reinicio del router (requiere token) |
| `GET /api/balance` | Ruta heredada de saldo |

[Todas las rutas de la API](server/server.py) · [Configuración del servidor](ai-agents/SERVER.md) (en ruso).
Los resúmenes semanales los sirve [week.py](server/week.py) en el puerto 8098.

## Estructura del proyecto

```text
firmware/
├── include/       ajustes, cabeceras y fuentes
├── src/
│   ├── main.cpp   puntos de entrada setup() y loop()
│   ├── app/       arranque, navegación, entrada y OTA
│   ├── core/      datos, red, sensores y almacenamiento
│   ├── ui/        texto, widgets y dibujo compartido
│   └── features/  pantallas y su comportamiento
└── tools/         generación de recursos y versión
server/            servidor Python y servicio de resúmenes semanales
deploy/            servicios, webhook, compilación y entrega OTA
deploy/windows/    scripts PowerShell de publicación y release
assets/previews/   imágenes y animaciones de pantallas
assets/diagrams/   esquemas del dispositivo generados (EN / RU / ES)
tools/             scripts auxiliares, incluido el generador del esquema
ai-agents/         guías temáticas, tareas e historial (en ruso)
```

## Compilación, actualizaciones y releases

Desde `firmware/`, ejecute `pio run -e usb` para compilar sin flashear. Tras el
primer flasheo por USB, actualice por Wi-Fi: compruebe `upload_port` en
[platformio.ini](firmware/platformio.ini) y ejecute `pio run -e ota -t upload`
desde una red que tenga acceso al dispositivo.

En la [infraestructura de referencia](ai-agents/VPS.md), un push a `dev` activa el
webhook: el VPS compila el firmware y una Raspberry Pi en la red doméstica lo
descarga y lo entrega al reloj. Para su propia instalación, configure este canal
por separado.

La rama de trabajo es `dev`; la rama de release es `main`. La versión se guarda
en [firmware/VERSION](firmware/VERSION). En `dev` (y otras ramas distintas de
`main`) se añade el sufijo `-dev`; en `main` se usa la versión limpia.
[GitHub Actions](.github/workflows/ci.yml) comprueba el servidor y compila el
firmware en cada push. En `main`, tras una compilación correcta, CI también crea
la etiqueta y la release de GitHub.

Documentación: [Arquitectura](ai-agents/ARCHITECTURE.md) ·
[Desarrollo](ai-agents/DEVELOPMENT.md) · [Diseño de interfaz](ai-agents/DESIGN.md) ·
[Historial](ai-agents/HISTORY.md) (en ruso)

## Licencia

[GNU GPL v3.0 only](LICENSE) · © 2026 AsianMoscow
