#include "app/app.h"
#include "core/diagnostics.h"
#include "core/inet_state.h"
#include "core/link_health.h"
#include "core/notifications.h"
#include "core/power.h"
#include "app/history_request.h"
#include "features/net_check.h"
#include "features/notifications_screen.h"

void appSetup() {
    Serial.begin(74880);
    Serial.printf("\nDIY Clock %s (git %s, %s)\n", FW_FULL, FW_GIT, FW_DATE);
    diagBegin();
    diagStage("старт");
    Power::begin();

#if BMP_USE_SPI
    pinMode(BMP_CS_PIN, OUTPUT);       // BMP280 не должен слушать обмен с дисплеем
    digitalWrite(BMP_CS_PIN, HIGH);
#endif
    tft.init();
    tft.setRotation(1);
    tft.setTouch(touchCal);
    diagStage("дисплей");
    loadTheme();          // тема из EEPROM
    loadLanguage();       // язык интерфейса из EEPROM
    loadLossCache();      // последние потери — сразу, не дожидаясь сервера
    diagStage("EEPROM и настройки");
    notifyBegin();
    inetStateBegin();
    logoBegin();
    baroBegin();

    dht.setup(DHT_PIN, DHTesp::DHT22);
    diagStage("датчики");

    logoStage(0, "Подключение к Wi-Fi…");
    WiFi.mode(WIFI_STA);
    WiFi.persistent(false);
    WiFi.setSleepMode(WIFI_NONE_SLEEP);   // без засыпания радио: приглашение OTA не теряется
    WiFi.setAutoReconnect(true);
    WiFi.hostname(OTA_HOSTNAME);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    waitWhile([] { return WiFi.status() != WL_CONNECTED; }, 20000UL);
    diagStage("Wi-Fi");

    configTime(TZ_INFO, NTP_PRIMARY, NTP_FALLBACK);
    logoStage(1, WiFi.status() == WL_CONNECTED ? "Синхронизация времени…" : "Нет Wi-Fi, ждём время…");
    waitWhile([] { return !timeValid(); }, 15000UL);
    diagStage("время");

    logoStage(2, "Загружаю данные…");
    readIndoor();
    readBaro();
    linkHealthBegin();
    bool ok = fetchData();
    diagStage("данные сервера");
    linkOk = linkHealthOk();
    if (ok) lastSuccess = millis();
    lastFetchAttempt = millis();
    nextFetchDelay = ok ? FETCH_INTERVAL_MS : FETCH_RETRY_MS;
    dataVersion++;

    logoStage(3, linkOk ? "Готово" : linkErr);
    if (timeValid()) {
        logoFinish();
        current = homeScreen();
        drawCurrent(true);
        diagStage("главный экран");
    }
}

void appLoop() {
    Power::tick();
    static unsigned long lastInteraction = 0;
    static unsigned long lastDht = 0;
    static unsigned long lastBaro = 0;

    if (!otaStarted && WiFi.status() == WL_CONNECTED) {
        setupOTA();
        otaStarted = true;
    }
    service();
    if (otaActive) return;
    PowerLog::tick();
    linkHealthTick();

    // Диагностика памяти: минимум и фрагментация без лишнего шума в Serial.
    static unsigned long lastDiag = 0;
    if (millis() - lastDiag >= 10000UL) {
        lastDiag = millis();
        diagSample("цикл");
    }

    // Сеть — не больше одного запроса за проход loop(), между ними успевает OTA.
    bool netDone = false;

    // Показания для графиков — сразу после старта и далее раз в 30 минут;
    // при ошибке или отсутствии Wi-Fi повтор без шквала запросов
    static unsigned long lastPost = 0;
    static unsigned long nextPostDelay = SENSORS_POST_MS;
    static bool postDue = true;
    if (!dv.open && timeValid() && WiFi.status() == WL_CONNECTED &&
        (postDue || millis() - lastPost >= nextPostDelay)) {
        const bool firstPost = postDue;
        postDue = false;
        lastPost = millis();
        nextPostDelay = postSensors() ? SENSORS_POST_MS : SENSORS_RETRY_MS;
        if (firstPost) diagStage("первые показания датчиков");
        netDone = true;
    }

    // История датчиков больше не задерживает первый экран: грузим в фоне по одному запросу.
    static bool bootHistory = true;
    static bool historyAttempted = false;
    static uint8_t historyFails = 0;
    static uint32_t historyRetryAt = 0;
    if (bootHistory && historyMatches(HISTORY_DAY_HOURS, HISTORY_DAY_POINTS))
        bootHistory = false;
    if (!netDone && bootHistory && timeValid() && !logo.shown && !dv.open &&
        WiFi.status() == WL_CONNECTED && (int32_t)(millis() - historyRetryAt) >= 0) {
        if (!historyAttempted) diagStage("до фоновой истории");
        historyAttempted = true;
        const bool ok = fetchHistory();
        diagStage("фоновая история датчиков");
        if (ok) {
            bootHistory = false;
            historyFails = 0;
        } else {
            static const uint16_t retry[] = {2000, 5000, 15000, 60000};
            const uint8_t idx = historyFails < 4 ? historyFails : 3;
            if (historyFails < 255) ++historyFails;
            historyRetryAt = millis() + retry[idx];
            Serial.printf("History: %s, повтор через %u мс\n", hist24.err, retry[idx]);
        }
        netDone = true;
    }

    // Автоматическая проверка Internet checker раз в 5 минут (force=1)
    netAutoCheckTick(netDone);

    // Опрос сервера
    if (!netDone && !dv.open && millis() - lastFetchAttempt >= nextFetchDelay) {
        lastFetchAttempt = millis();
        bool ok = fetchData();
        linkOk = linkHealthOk();
        if (ok) lastSuccess = millis();
        nextFetchDelay = ok ? FETCH_INTERVAL_MS : FETCH_RETRY_MS;
        dataVersion++;
    }
    LinkEvent lev;
    while (linkHealthPollEvent(lev)) notifyLinkEvent(lev);

    // Датчик в комнате
    if (millis() - lastDht >= DHT_INTERVAL_MS) {
        lastDht = millis();
        readIndoor();
    }

    // Барометр
    if (millis() - lastBaro >= BMP_INTERVAL_MS) {
        lastBaro = millis();
        readBaro();
    }

    // Пока нет времени — логотип с анимацией
    if (!timeValid()) {
        if (!logo.shown) {
            logoBegin();
            logoStage(1, "Синхронизация времени…");
        }
        logoTick();
        return;
    }
    if (logo.shown) {
        logoFinish();
        current = homeScreen();
        drawCurrent(true);
    }

    static bool countdownShown = false;
    if (dv.open) {                            // карточка дня: свайпы, своя обработка касаний
        if (dayViewPoll()) {
            lastInteraction = millis();
            if (countdownShown) {             // убрать значок отсчёта поверх кнопки «Закрыть»
                countdownShown = false;
                tft.fillRect(CD_X - CD_R - 4, CD_Y - CD_R - 4, 2 * CD_R + 8, 2 * CD_R + 8, C_BG);
                if (dv.open) drawDvButtons();
            }
        }
    } else if (mainTouchPoll(countdownShown)) lastInteraction = millis();

    // Возврат на главный экран через SCREEN_TIMEOUT_MS без касаний; последние COUNTDOWN_MS —
    // обратный отсчёт в правом нижнем углу. Пока идёт тест скорости или проверка — не уходим.
    bool away = overlayOpen() || current != homeScreen();
    if (away && (sp.running || ookla.running || nw.busy || tmr.running || tmr.done)) lastInteraction = millis();   // таймер идёт — не уходим
    unsigned long idleFor = millis() - lastInteraction;
    const unsigned long idleLimit = (dv.open || notificationsOpen()) ? DAY_VIEW_TIMEOUT_MS : SCREEN_TIMEOUT_MS;   // читать — дольше
    if (away && idleFor <= idleLimit && idleFor + COUNTDOWN_MS > idleLimit) {
        static unsigned long lastCd = 0;
        if (!countdownShown || millis() - lastCd >= 100) {
            lastCd = millis();
            countdownShown = true;
            drawCountdown(idleLimit - idleFor);
        }
    }
    if (away && idleFor > idleLimit) {
        countdownShown = false;
        if (pop) closePopup();
        else if (notificationsOpen()) closeNotifications();
        else if (qs.open) closeQuotes();
        else if (nw.open) closeNet();
        else if (st.open) closeSettings();
        else if (menuOpen) closeMenu();
        else if (calOpen) {
            if (dv.open) freeDayView();
            closeCalendar();
        } else {
            current = homeScreen();       // на праздники — праздничная страница
            drawCurrent(true);
        }
    }

    tmrTick();                                // таймер считает и на других экранах

    // Кадры экрана — по таймеру, без delay(): loop() крутится свободно и не задерживает OTA
    static unsigned long lastFrame = 0;
    if (millis() - lastFrame >= 15UL) {
        lastFrame = millis();
        drawCurrent(false);
    }
}

