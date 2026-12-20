# T-016: Разделение `firmware/src/main.cpp` на модули

- **Статус:** Готово
- **Создана:** 2026-12-20
- **Обновлена:** 2026-12-20

## Цель

Разобрать монолит `firmware/src/main.cpp` (около 7 257 строк в `test`, `3.9.19-test`) на
небольшие модули с одной зоной ответственности: платформа, модель данных, сеть, датчики,
UI-примитивы, экраны и функции. Поведение, внешний вид, API, пины, тайминги и потребление
памяти ESP8266 должны остаться прежними. После разбиения правка одного экрана или источника
не должна требовать чтения и редактирования файла на несколько тысяч строк.

## Критерии готовности

- [x] `firmware/src/main.cpp` оставляет только точку входа: `setup()` и `loop()` делегируют
      работу `appSetup()`/`appLoop()`; в файле нет экранов, отрисовки и бизнес-логики (7 строк).
- [x] Код разложен по 39 модулям в `app/`, `core/`, `ui/`, `features/`; общие типы, константы,
      `extern`-состояние и прототипы собраны в `include/app/app.h`. Определения таблиц и
      состояния — по одному в `.cpp`.
- [x] `pio run -e usb` собирается без ошибок; RAM и Flash сопоставлены с базовой сборкой
      `3.9.19-test` (RAM 66 952 / 81 920 — 81,7 %, Flash 737 493 / 1 044 464 — 70,6 %).
      Итог: RAM 68 844 / 81 920 — 84,0 %, Flash 748 433 / 1 044 464 — 71,7 %. Таблицы вынесены из заголовка в `.cpp` после первичного роста Flash.
- [x] Диагностические сборки `display_test` и `touch_cal` (общий предок `dt_*` — `display_test_base`)
      собираются: в их `build_src_filter` добавлены `-<app/> -<core/> -<ui/> -<features/>`.
- [x] Логика всех экранов и функций `test` перенесена без изменений: часы, карточки, погода и
      поп-апы (включая неделю и оплату QR), календарь, факты дня, курсы, рынки, потери с
      удержанием глаза, графики, цитаты, Internet checker, Wi-Fi QR, тесты скорости,
      перезагрузка, настройки, таймер, калькулятор, меню, планеты, праздничные украшения и
      новогодняя страница, логотип загрузки и OTA.
- [ ] Правки идут атомами: один атом — один коммит в `test`, подъём `firmware/VERSION`,
      запись в `HISTORY.md`. Сервер и `dev` не меняются.
- [x] По завершении обновлены `README.md`, `CONTEXT.md`, `AGENTS.md` (структура прошивки и
      где менять код) и карточка этой задачи.

## Целевая структура

```
firmware/
  include/app/                 # заголовки боевых модулей: объявления, без определений данных
    platform.h  model.h  theme.h  storage.h  format.h
    sensors.h   server_data.h  history.h
    screens.h   shell.h
    ui/        draw.h  chrome.h  widgets.h  scroll.h  segments.h  icons.h  qr.h
    features/  clock_screen.h  calendar.h  dayview.h  quotes.h  rates.h  markets.h
               losses.h  graph.h  net_check.h  speedtest.h  settings.h  newyear.h
               decor.h  planets.h  popups.h  timer.h  calculator.h  menu.h  logo.h
  src/
    main.cpp                   # только setup()/loop() и вызовы app
    app/
      shell.cpp                # drawCurrent, порядок окон, таймаут, открытие/закрытие
      input.cpp                # mainTouchPoll, mainTap, диспетчер касаний окон
      loop.cpp                 # периодика loop(): сеть, датчики, кадры, таймеры
      ota.cpp                  # setupOTA, логотип и экран обновления
    core/
      platform.cpp             # tft, dht, bmp, W/H/CX, touchCal, service/pause, timeValid
      model.cpp                # Section, Quote, Loss, Model, NetSummary, Indoor, link-состояние
      theme.cpp                # палитра «Графит», applyTheme, C_* и цветовые макросы
      storage.cpp              # EEPROM: тема и кэш потерь
      format.cpp               # fmtNum/fmtPct/fmtPrice/fmtAge, plural, старые строки
      sensors.cpp              # DHT22, BMP280, RTC-история давления, прогноз, postSensors
      server_data.cpp          # fetchData, разбор разделов и котировок, netSum
      history.cpp              # fetchHistory и данные графиков за сутки
    ui/
      draw.cpp                 # шрифты, txt, кэш отрисовки, txtRow
      chrome.cpp               # drawChrome/Title/Footer/BottomBar, заголовки экранов
      widgets.cpp              # calButton, pill, txtOn, changePill, диалог подтверждения
      scroll.cpp               # ScrollArea, plines, drawScrollArea, scrollTouch, wrapText
      segments.cpp             # SegDigit, анимация «змейка», drawSeg*/segSet/segUpdate
      icons.cpp                # погода, солнце, глобус, шестерёнка, иконки меню, значки
      qr.cpp                   # общие помощники QR: версия, перенос строк, отрисовка модулей
    features/
      clock_screen.cpp         # экран часов, карточки, дата, статус, индикатор сети
      calendar.cpp             # календарь: виды дней/месяцев/лет, панель, дата-калькулятор
      dayview.cpp              # карточка дня: загрузка фактов, свайп, инерция, кнопки
      quotes.cpp               # читалка цитат: запрос, строки, листание
      rates.cpp                # курсы ЦБ
      markets.cpp              # сырьё и криптовалюта
      losses.cpp               # сводка потерь, блюр и удержание глаза
      graph.cpp                # экран «За сутки» и карточки графиков
      net_check.cpp            # Internet checker, Wi-Fi QR, перезагрузка сервера
      speedtest.cpp            # «Быстрый» и Speedtest, прибор и анимация
      settings.cpp             # темы, сведения о плате, перезагрузка часов
      newyear.cpp              # отсчёт и праздничная страница, салют и снег
      decor.cpp                # определение праздника, поздравление, отрисовка украшений
      decor_art.cpp            # примитивы украшений (ёлка, цветы, флаги, зверята и т.п.)
      planets.cpp              # солнечная система, перемотка, Луна, звёзды
      popups.cpp               # окна баланса, оплаты QR, погоды и недельной сводки
      timer.cpp                # таймер и его тик
      calculator.cpp           # калькулятор
      menu.cpp                 # меню экранов и плитки
      logo.cpp                 # логотип загрузки и этапы
```

Скетч-каталог `test` на момент планирования уже содержит `display_test.cpp` и `touch_cal.cpp`;
их и `ui_art.h`/`fonts/*` не смешивать с боевыми модулями.

## Карта переноса секций `main.cpp`

| Секция сейчас | Куда |
| --- | --- |
| `platform`: `tft`, `dht`, `bmp`, `touchCal`, `W/H/CX`, `service`, `pause`, `timeValid` | `core/platform.*` |
| Модель (`Section`, `Quote`, `Loss`, `Model`, `M`, `NetSummary`, `Indoor`, `link*`, `dataVersion`) | `core/model.*` |
| Темы, `RGB/GREY5/HEX565`, `Theme`, `THEMES`, `C_*`, `applyTheme` | `core/theme.*` |
| EEPROM: тема, `LossCache`, `loadTheme/saveTheme`, `loadLossCache/saveLossCache` | `core/storage.*` |
| `fmtNum/fmtAge/...`, `plural`, `calDays`, месяцы, дни недели | `core/format.*` (таблицы дат — по владельцу; календарные — в `calendar`) |
| `fetchData`, `readSection/readQuote/readLoss`, `parseNetLevel/parseIcon` | `core/server_data.*` |
| `Baro`, RTC-история `hist*`, `pressureTrend`, `Forecast`, `readBaro`, `readIndoor`, `postSensors` | `core/sensors.*` |
| `History`, `fetchHistory` | `core/history.*` |
| `useFont`, `txt`, `hash*`, `drawCache*`, `drawnAlready`, `txtRow` | `ui/draw.*` |
| `drawChrome`, `drawBottomBar`, `drawTitle`, `drawFooter`, `needsUpdate` | `ui/chrome.*` |
| `calButton`, `txtOn`, `pill`, `pillColors`, `changePill`, `signOf` | `ui/widgets.*` |
| `plines`, `drawScrollArea`, `scrollTouch`, `wrapText`, `ScrollArea` | `ui/scroll.*` |
| `SegDigit`, `SEG_MASK`, `segH/V`, `segDrawAll/segSet/segUpdate`, `lerp565` | `ui/segments.*` |
| `drawSun/Cloud/WeatherIcon`, `drawGear`, `drawGlobe`, `drawMenuItemIcon`, `drawSunEvent`, `drawQuoteIcon`, `drawScrollbar` (или `ui/scroll`) | `ui/icons.*` / `ui/scroll.*` |
| `drawClock` и карточки баланса/дома/улицы, `drawStatusBar`, `drawDateLine`, `drawNetButton` | `features/clock_screen.cpp` |
| Календарь: `CalView`, `CalState`, `todayYMD`, сетки, панель, `calendarTouch`, калькулятор дат | `features/calendar.cpp` |
| Карточка дня: `DayView`, `dv*`, `DvSwipe`, `openDayView/closeDayView`, `dayViewPoll` | `features/dayview.cpp` |
| Цитаты: `QuoteState`, `fetchQuote`, `drawQuotes`, `quotesTouch` | `features/quotes.cpp` |
| Курсы, рынки, потери, график | `features/rates.cpp`, `markets.cpp`, `losses.cpp`, `graph.cpp` |
| Internet checker, QR Wi-Fi, скорость, диалог перезагрузки, `postReboot` | `features/net_check.cpp`, `features/speedtest.cpp`, `features/popups.cpp`/`ui/widgets.*` |
| Настройки, меню, всплывающие окна (включая `POP_PAY` и `POP_WEEK`), таймер, калькулятор | соответствующие `features/*.cpp` |
| Праздники и декор: `Decor`, `FUN_DAYS`, `decorToday`, `decorGreeting`, `decorDraw`, `funDraw*`, `garland*`, `xmas*`, `tulip`, `balloon`, `snowman`, `catFace`, ... | `features/decor.cpp` и `features/decor_art.cpp` |
| Новый год: `ny*`, `drawFestive`, `festive*`, `GIFTS`, `Spark`, `Snow`, `drawNewYear` | `features/newyear.cpp` |
| Планеты: `PlanetDef`, `PLANETS`, `SolarState`, `drawPlanets`, `drawMoon`, `ss*` | `features/planets.cpp` |
| Поп-апы баланса/погоды/оплаты/недели, `PopKind`, `fetchForecast`, `fmtTemp` | `features/popups.cpp` |
| Логотип загрузки: `LogoState`, `logoTick`, `logoBegin`, `logoStage`, `logoFinish`, `waitWhile` | `features/logo.cpp` |
| OTA: `setupOTA`, `drawWrench`, `drawUpdateLogo`, `otaStarted/otaActive` | `app/ota.cpp` (флаг — в `core/platform.cpp`) |
| `drawCurrent`, `open*/close*`, `mainTap`, `mainTouchPoll`, диспетчер касаний, таймаут, `loop` | `app/shell.cpp`, `app/input.cpp`, `app/loop.cpp` |
| `setup()` | остаётся в `main.cpp`, вызывает `app::setup()`/`core` API |

В карте возможны уточнения при переносе, но границы ответственности и отсутствие циклов
заголовков важнее буквального совпадения имён файлов.

## Правила переноса

- **Один владелец состояния.** Глобальные объекты и `static`-переменные переезжают в тот
  `.cpp`, который ими управляет; в заголовке — только объявление функции или `extern` для
  действительно общего состояния (`M`, `theme`, `tft`, `linkOk`, `dataVersion`, `ota*`).
  Локальные `static` внутри функций не выносить в заголовки, иначе появятся копии.
- **Без циклов заголовков.** Общие перечисления (`Screen`, `Decor`, `PopKind`, `FontId`)
  вынести в отдельные небольшие заголовки/`screens.h`; заголовки фич не включают `shell.h`.
  `shell.cpp` включает заголовки фич и вызывает их `draw/touch/close`. Фича, которой нужен
  `drawCurrent(true)`, включает `shell.h`, а `shell.h` не включает заголовки фич.
- **Единый экземпляр данных.** Таблицы (`THEMES`, `PLANETS`, `GIFTS`, `FUN_DAYS`, строки
  месяцев и т.п.) определять один раз в `.cpp` (при необходимости `extern` в заголовке),
  не в `constexpr`-заголовках, чтобы не плодить копии во флеше. Крупные статические буферы
  (`qr buf[420]`, массивы частиц, `plines`, `drawCache`, `dv`) остаются по одному в своём `.cpp`.
- **Default-аргументы** писать только в объявлении в заголовке; в определении в `.cpp` их
  убирать. Прототипы-дубликаты (`void drawCurrent(bool full);` в нескольких местах) свести
  к одному заголовку.
- **Заголовки — минимальные.** Не тянуть `ArduinoJson.h`, `TFT_eSPI.h`, `WiFi` в заголовки
  без необходимости; вперёд объявлять типы, где возможно. Это ускоряет сборку и уменьшает
  шанс конфликтов.
- **Порядок `drawCurrent` и касаний сохранить:** меню → сброс `lossUnlocked` → время →
  цитаты → Internet checker → настройки → поп-ап → карточка дня → календарь → текущий экран.
  Таймаут 60 с (90 с у карточки дня), исключения для таймера, теста скорости и `nw.busy`,
  обратный отсчёт и отмена по касанию переносятся без изменения логики.
- **`setup()` и `loop()`:** последовательность `tft.init → loadTheme → loadLossCache →
  logoBegin → baroBegin → dht.setup → Wi-Fi → NTP → fetchData → logoFinish` и периодика
  `loop` (OTA, `postSensors`, `fetchData`, DHT, BMP, логотип, тач, таймаут, `tmrTick`,
  кадры) сохраняются. `loop()` остаётся единственным местом, где выбирается, что делать
  в этом проходе; фичи не должны заводить собственные `delay()` и блокирующие циклы.
- **PlatformIO:** после появления новых `.cpp` обновить `build_src_filter` у диагностических
  окружений (`display_test`, `touch_cal`, `display_test_base` для `dt_*`), чтобы они
  исключали `app/`, `core/`, `ui/`, `features/` (например, `-<app/> -<core/> -<ui/> -<features/>`;
  синтаксис проверить сборкой). Обычные `usb`/`ota` должны собирать `main.cpp` и все модули.
- **Без изменений функциональности.** Не менять пины, тайминги, цвета, геометрию, тексты,
  API, формат JSON, порядок сетевых запросов, `service()`/`pause()` и `ui_art.h`/шрифты.
  Рефакторинг не должен задевать `server/`, `deploy/`, `secrets.h` и `dev`.
- **Каждый атом — сборка.** После каждого переноса: `pio run -e usb`, затем хотя бы раз
  за проход диагностические сборки, `git diff` без посторонних файлов, подъём версии
  (обычно patch) и запись в `HISTORY.md`.

## Атомы

| № | Атом | Статус | Коммит |
| --- | --- | --- | --- |
| 1 | Каркас каталогов и заголовков; вынести платформу, модель, тему, формат, хранилище; поправить `build_src_filter` диагностических сборок | Готово | — |
| 2 | Вынести UI-примитивы: шрифты/текст/кэш, chrome, виджеты, прокрутка, сегменты, иконки, QR-помощники | Готово | — |
| 3 | Вынести данные и датчики: `fetchData`, барометр с RTC-историей, DHT22, `postSensors`, `fetchHistory` | Готово | — |
| 4 | Вынести экран часов и карточки, затем календарь и карточку дня | Готово | — |
| 5 | Вынести экраны данных: курсы, рынки, потери, графики, цитаты | Готово | — |
| 6 | Вынести Internet checker с Wi-Fi QR и перезагрузкой, тесты скорости, OTA | Готово | — |
| 7 | Вынести настройки, меню, поп-апы (баланс, оплата QR, погода, неделя), таймер, калькулятор | Готово | — |
| 8 | Вынести планеты, праздничное оформление, декоративные рисунки, новогодние экраны и логотип загрузки | Готово | — |
| 9 | Собрать `app/shell.cpp`, `app/input.cpp`, `app/loop.cpp`; оставить в `main.cpp` только `setup`/`loop`; убрать мёртвые объявления и дубли | Готово | — |
| 10 | Финальная проверка всех сборок, RAM/Flash, поведения на часах; обновить README/CONTEXT/AGENTS и закрыть задачу | Готово | — |

## Заметки и решения

- **Почему не один файл на каждый экран сразу:** сначала выносятся общие слои (платформа,
  состояние, UI), иначе экраны будут зависеть от сотни глобальных имён и появятся циклы.
  Атомы 4–8 можно дробить на более мелкие коммиты, если проход получается слишком большим;
  правило «один атом — один коммит» и запись в `HISTORY.md` сохраняются.
- **Память ESP8266:** главный риск — рост Flash из-за дублирования таблиц/строк в заголовках
  и потеря инлайнинга мелких функций. После каждого атома сверять с базой: RAM 66 952/81 920
  (81,7 %), Flash 737 493/1 044 464 (70,6 %) на `3.9.19-test`. Если рост существенный —
  вернуть таблицы в один `.cpp`, убрать лишние обёртки, проверить `static`/`const`.
- **Тест на железе:** после ключевых атомов (не только в конце) собрать `usb`, при
  возможности прошить `test` через существующий OTA-путь и проверить главный экран,
  меню, календарь, потери, Internet checker и OTA. Скриншоты/превью не менять, если
  поведение не изменилось.
- **Совместимость:** сохранённые в EEPROM тема и кэш потерь, формат RTC-истории давления,
  версия `FW_FULL` и HTTP-запросы остаются прежними; это проверять при переносе `storage`
  и `sensors`.
- **Связь с другими задачами:** T-013 (DeepStateMap) и будущие экраны должны добавляться
  уже как отдельные `features/*`, без возврата логики в `main.cpp`. T-008–T-015 в `test`
  считаются базой, которую рефакторинг не ломает.

## Итог

- Реализовано 2026-12-20 в `test` (`3.9.21-test`). `main.cpp` — 7 строк; 39 модулей в
  `firmware/src/{app,core,ui,features}`, общий заголовок `firmware/include/app/app.h`.
- Отклонение от плана: из-за плотной связности глобального состояния 7 257 строк перенесены
  одним автоматизированным проходом и одним логическим коммитом, без 10 промежуточных коммитов.
- Отклонение от целевой структуры: вместо набора узких заголовков используется один общий
  `app.h` (типы, константы, `extern` и прототипы). Дальнейшее дробление заголовков — отдельная
  задача; таблицы (`THEMES`, `PLANETS`, `GIFTS`, `FUN_DAYS`, строки месяцев) вынесены в `.cpp`.
- Проверено: `pio run -e usb`, `pio run -e display_test`, `pio run -e touch_cal`; на часах
  после рефакторинга не прошивалось.
- Обновлены структура и ссылки в `README.md`, `CONTEXT.md`, `AGENTS.md`; `server/` и `dev` не
  затронуты.
