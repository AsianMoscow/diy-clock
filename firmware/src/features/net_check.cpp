#include "app/app.h"
#include "core/diagnostics.h"
#include "core/inet_state.h"
#include "core/notifications.h"
#include "features/net_check.h"

NetWin nw;

bool fetchNet(bool force, bool reportErrors) {
    if (WiFi.status() != WL_CONNECTED) {
        strlcpy(nw.err, "Нет Wi-Fi", sizeof(nw.err));
        return false;
    }
    if (!memAvailable(4096, MO_NET)) {
        strlcpy(nw.err, "Мало памяти", sizeof(nw.err));
        return false;
    }
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(force ? (reportErrors ? NET_FORCE_TIMEOUT_MS : NET_AUTO_TIMEOUT_MS) : HTTP_TIMEOUT_MS);
    http.useHTTP10(true);
    if (!http.begin(client, SERVER_HOST, SERVER_PORT, force ? "/api/v1/net?force=1" : "/api/v1/net")) {
        strlcpy(nw.err, "Неверный адрес", sizeof(nw.err));
        if (reportErrors) notifyAdd(NT_NETCHECK);
        return false;
    }
    http.setUserAgent("DIYClock/" FW_FULL);
    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        if (code == 404) strlcpy(nw.err, "Сервер старый: обновите его", sizeof(nw.err));
        else if (code < 0) strlcpy(nw.err, "Сервер недоступен", sizeof(nw.err));
        else snprintf(nw.err, sizeof(nw.err), tr("Ошибка сервера: HTTP %d"), code);
        http.end();
        if (reportErrors) notifyAdd(NT_NETCHECK);
        return false;
    }
    JsonDocument filter;
    for (const char* k : {"state", "ok", "age"}) filter[k] = true;
    filter["host"]["uptime"] = true;
    filter["host"]["load"] = true;
    for (const char* k : {"name", "ok", "ms", "err"}) filter["checks"][0][k] = true;
    JsonDocument doc;
    DeserializationError e = deserializeJson(doc, http.getStream(),
                                             DeserializationOption::Filter(filter));
    http.end();
    if (e) {
        strlcpy(nw.err, "Ошибка ответа сервера", sizeof(nw.err));
        if (reportErrors) notifyAdd(NT_NETCHECK);
        return false;
    }
    const NetLevel inetLevel = parseNetLevel(doc["state"] | "");
    nw.level = inetLevel;
    nw.okCnt = doc["ok"] | 0;
    nw.age = doc["age"].isNull() ? -1L : doc["age"].as<long>();
    nw.fetchedAt = millis();
    nw.uptime = doc["host"]["uptime"].isNull() ? -1L : doc["host"]["uptime"].as<long>();
    nw.load = doc["host"]["load"] | -1.0f;
    nw.info = false;
    nw.count = 0;
    for (JsonVariantConst c : doc["checks"].as<JsonArrayConst>()) {
        if (nw.count >= NET_MAX) break;
        NetCheck& k = nw.checks[nw.count++];
        strlcpy(k.name, c["name"] | "?", sizeof(k.name));
        k.ok = c["ok"] | false;
        k.ms = c["ms"].isNull() ? -1 : c["ms"].as<int>();
        strlcpy(k.err, c["err"] | "", sizeof(k.err));
    }
    // Свой хост: часы сами стучат на SERVER_HOST:SERVER_PORT (как их видит домашняя сеть).
    // Ответ /api/v1/net уже пришёл с сервера; здесь отдельный запрос к /api/v1/status.
    if (nw.count < NET_MAX) {
        NetCheck& k = nw.checks[nw.count++];
        strlcpy(k.name, "Свой хост", sizeof(k.name));
        k.ok = false;
        k.ms = -1;
        k.err[0] = '\0';
        WiFiClient c2;
        HTTPClient h2;
        h2.setTimeout(HTTP_TIMEOUT_MS);
        h2.useHTTP10(true);
        if (h2.begin(c2, SERVER_HOST, SERVER_PORT, "/api/v1/status")) {
            h2.setUserAgent("DIYClock/" FW_FULL);
            unsigned long t0 = millis();
            int code = h2.GET();
            int dt = (int)(millis() - t0);
            if (code == HTTP_CODE_OK) {
                k.ok = true;
                k.ms = dt;
                nw.okCnt++;
            } else if (code < 0) {
                strlcpy(k.err, "недоступен", sizeof(k.err));
            } else {
                snprintf(k.err, sizeof(k.err), "HTTP %d", code);
            }
            h2.end();
        } else {
            strlcpy(k.err, "Неверный адрес", sizeof(k.err));
        }
        if (!k.ok && nw.level == NL_OK) nw.level = NL_PARTIAL;
    }
    // итог на главном экране — сразу свежий, не дожидаясь следующего опроса
    netSum.level = nw.level;
    netSum.ok = nw.okCnt;
    netSum.total = nw.count;
    nw.err[0] = '\0';
    inetStateReport(inetLevel);
    return true;
}

void netAutoCheckTick(bool& netDone) {
    static bool started = false;
    static unsigned long nextAt = 0;
    unsigned long now = millis();
    if (!started) {
        started = true;
        nextAt = now + NET_AUTO_FIRST_MS;
        return;
    }
    if ((long)(now - nextAt) < 0) return;
    if (netDone || otaActive || dv.open || nw.open || nw.busy || sp.running || ookla.running) return;
    nextAt = now + NET_AUTO_CHECK_MS;
    if (WiFi.status() != WL_CONNECTED) return;
    netDone = true;
    fetchNet(true, false);
}

void fmtUptime(long s, char* out, size_t n) {
    long d = s / 86400, h = s % 86400 / 3600, m = s % 3600 / 60;
    if (d) snprintf(out, n, tr("%ld дн %ld ч"), d, h);
    else if (h) snprintf(out, n, tr("%ld ч %ld мин"), h, m);
    else snprintf(out, n, tr("%ld мин"), m);
}

void drawNetHeader() {
    char a[80], up[80];
    a[0] = up[0] = '\0';
    if (!nw.err[0] && nw.age >= 0) {
        char ag[32];
        fmtAge(nw.age + (long)((millis() - nw.fetchedAt) / 1000), ag, sizeof(ag));
        snprintf(a, sizeof(a), tr("%d из %d · %s"), nw.okCnt, nw.count, ag);
    }
    if (!nw.err[0] && nw.uptime >= 0) {
        char u[32];
        fmtUptime(nw.uptime + (long)((millis() - nw.fetchedAt) / 1000), u, sizeof(u));
        snprintf(up, sizeof(up), tr("сервер: %s"), u);
    }
    drawGlobe(30, 26, 13, netColor(nw.err[0] ? NL_UNKNOWN : nw.level), C_BG);
    txt(a, W - 16, 4, F_S, netColor(nw.level), C_BG, TR_DATUM, 300);
    txt(up, W - 16, 25, F_S, C_TEXT2, C_BG, TR_DATUM, 300);
}

void drawNetBody() {
    // Карточка стирается, только если меняется её раскладка (число строк, ошибка/список);
    // иначе после «Проверить» строки обновляются поверх старых — без мигания
    const bool list = !(nw.err[0] || nw.count == 0);
    if (!drawnAlready(N_CARD_X, N_CARD_Y, hashMix(list, list ? nw.count : 0)) || !list)
        panel(N_CARD_X, N_CARD_Y, N_CARD_W, N_CARD_H);
    if (!list) {
        const char* msg = nw.err[0] ? nw.err : "Проверок ещё не было — нажмите «Проверить».";
        sa.x = N_CARD_X + 18;
        sa.right = N_CARD_X + N_CARD_W - 4;
        sa.y0 = N_CARD_Y + 14;
        sa.y1 = N_CARD_Y + N_CARD_H - 14;
        sa.bg = C_CARD;
        sa.center = true;
        sa.scroll = 0;
        plCount = 0;
        plWrap(msg, nw.info ? C_TEXT : (nw.err[0] ? C_WARN : C_TEXT2), F_M, N_CARD_W - 54, 33);
        drawScrollArea();
        return;
    }
    const int top = N_CARD_Y + 6, avail = N_CARD_H - 12;
    const int rowH = min(36, avail / nw.count);
    int y = top + (avail - rowH * nw.count) / 2;
    useFont(F_S);
    const int th = tft.fontHeight();
    for (int i = 0; i < nw.count; i++, y += rowH) {
        const NetCheck& k = nw.checks[i];
        int cy = y + rowH / 2;
        if (i && rowH >= 28) tft.drawFastHLine(N_CARD_X + 14, y, N_CARD_W - 28, C_LINE);
        tft.fillSmoothCircle(N_CARD_X + 22, cy, 6, k.ok ? C_GOOD : C_BAD, C_CARD);
        char right[48];
        if (k.ok && k.ms >= 0) snprintf(right, sizeof(right), tr("%d мс"), k.ms);
        else if (k.ok) strlcpy(right, tr("есть"), sizeof(right));
        else strlcpy(right, k.err[0] ? tr(k.err) : tr("нет ответа"), sizeof(right));
        const int rightX = N_CARD_X + N_CARD_W - 16;
        useFont(F_S);
        int rw = tft.textWidth(right);
        int maxW = N_CARD_W - 16 - rw - 16 - 40;
        // правое значение с запасом слева, чтобы стереть прежнее, более длинное
        txt(right, rightX, cy - th / 2, F_S, k.ok ? C_TEXT2 : C_BAD, C_CARD, TR_DATUM,
            rightX - (N_CARD_X + 40) - maxW);
        // название обрезаем, чтобы не наехало на значение справа
        char nm[64];
        strlcpy(nm, k.name, sizeof(nm));
        while (nm[0] && tft.textWidth(nm) > maxW) {
            int l = strlen(nm) - 1;
            while (l > 0 && (nm[l] & 0xC0) == 0x80) l--;   // не резать UTF-8 посередине символа
            nm[l] = '\0';
        }
        txt(nm, N_CARD_X + 40, cy - th / 2, F_S, C_TEXT, C_CARD, TL_DATUM, maxW);
    }
}

void drawNetButtons() {
    calButton(16, N_BTN_Y, N_CHECK_W, N_BTN_H, nw.busy ? "Проверка" : "Проверить",
              C_BTN, nw.busy ? C_TEXT2 : C_TEXT, F_S);
    calButton(N_QR_X, N_BTN_Y, N_QR_W, N_BTN_H, "QR", C_BTN, C_TEXT, F_S);
    calButton(N_SP_X, N_BTN_Y, N_SP_W, N_BTN_H, "Скорость", C_BTN, C_TEXT, F_S);
    calButton(N_RB_X, N_BTN_Y, N_RB_W, N_BTN_H, "Рестарт", C_BTN, C_BAD, F_S);
    calButton(N_CLOSE_X, N_BTN_Y, W - 16 - N_CLOSE_X, N_BTN_H, "Закрыть", C_ACCENT, C_BG, F_S);
}

void drawRebootDialog() {
    drawConfirmDialog("Перезагрузить сервер?", "Интернет и часы пропадут", "примерно на 1–2 минуты.");
}

bool postReboot() {
    if (!REBOOT_TOKEN[0]) {
        strlcpy(nw.err, "Перезагрузка не настроена: задайте REBOOT_TOKEN в secrets.h и server.conf", sizeof(nw.err));
        return false;
    }
    if (WiFi.status() != WL_CONNECTED) {
        strlcpy(nw.err, "Нет Wi-Fi", sizeof(nw.err));
        return false;
    }
    if (!memAvailable(1024, MO_NET)) {
        strlcpy(nw.err, "Мало памяти", sizeof(nw.err));
        return false;
    }
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(HTTP_TIMEOUT_MS);
    if (!http.begin(client, SERVER_HOST, SERVER_PORT, "/api/v1/reboot")) {
        strlcpy(nw.err, "Неверный адрес", sizeof(nw.err));
        return false;
    }
    http.setUserAgent("DIYClock/" FW_FULL);
    http.addHeader("X-Token", REBOOT_TOKEN);
    http.addHeader("Content-Type", "application/json");
    int code = http.POST("{}");
    http.end();
    if (code == HTTP_CODE_OK) {
        strlcpy(nw.err, "Сервер перезагружается. Связь вернётся через 1–2 минуты.", sizeof(nw.err));
        nw.info = true;
        return true;
    }
    if (code == 403) strlcpy(nw.err, "Сервер отказал: проверьте REBOOT_TOKEN", sizeof(nw.err));
    else if (code == 404) strlcpy(nw.err, "Сервер старый: обновите его", sizeof(nw.err));
    else if (code < 0) strlcpy(nw.err, "Сервер недоступен", sizeof(nw.err));
    else snprintf(nw.err, sizeof(nw.err), tr("Ошибка сервера: HTTP %d"), code);
    return false;
}

void drawNet(bool full) {
    static unsigned long lastHdr = 0;
    if (nw.qr) {
        if (full) drawWifiQr();
        return;
    }
    if (nw.speed) {
        if (full) drawSpeedScreen();
        speedFrame();
        return;
    }
    if (full) {
        tft.fillScreen(C_BG);
        txt("Сеть", 54, 10, F_M, C_TEXT);
        drawNetHeader();
        drawNetBody();
        drawNetButtons();
        if (nw.confirm) drawRebootDialog();
        lastHdr = millis();
    } else if (!nw.confirm && millis() - lastHdr > AGE_REDRAW_MS) {   // «N мин назад» идёт само
        lastHdr = millis();
        drawNetHeader();
    }
}

void netRecheck() {
    nw.busy = true;
    drawNetButtons();
    fetchNet(true);
    nw.busy = false;
    drawNetHeader();
    drawNetBody();
    drawNetButtons();
}

void openNet() {
    nw.open = true;
    nw.qr = false;
    nw.speed = false;
    nw.confirm = false;
    fetchNet(false);
    drawCurrent(true);
}

void closeNet() {
    nw.open = false;
    current = homeScreen();
    drawCurrent(true);
}

void netTouch(int x, int y) {
    if (nw.speed) {                                // скорость: вкладки сверху; Назад / Ещё раз / Закрыть
        if (y < S_TAB_Y + S_TAB_H + 6) {
            if (x < S_TAB2_X - 3 && speedTab != 0) speedTabSelect(0);
            else if (x >= S_TAB2_X - 3 && x < S_TAB2_X + S_TAB2_W + 6 && speedTab != 1) speedTabSelect(1);
            return;
        }
        if (y < N_BTN_Y - 6) return;
        if (x >= S_CLOSE_X) return closeNet();
        if (x >= S_AGAIN_X - 4) {
            bool run = speedTab ? ookla.running : sp.running;
            if (!run) {
                ga.shown = 0;
                speedStart();
            }
            return;
        }
        nw.speed = false;
        drawCurrent(true);
        return;
    }
    if (nw.qr) {                                   // в окне QR: «Закрыть» или назад к списку
        if (y >= N_BTN_Y - 6 && x >= N_CLOSE_X) return closeNet();
        nw.qr = false;
        drawCurrent(true);
        return;
    }
    if (nw.confirm) {                              // диалог: «Перезагрузить» или что угодно — отмена
        nw.confirm = false;
        if (dialogOkHit(x, y)) {
            postReboot();
            nw.count = 0;                          // список устарел — вместо него сообщение
        }
        drawCurrent(true);
        return;
    }
    if (y < N_BTN_Y - 6) return;
    if (x >= N_CLOSE_X) return closeNet();
    if (x >= N_RB_X - 4) {
        nw.confirm = true;
        drawRebootDialog();
        return;
    }
    if (x >= N_SP_X - 4) {
        nw.speed = true;                           // открыли «Скорость» — тест запускается кнопкой «Старт»
        ga.shown = 0;
        drawCurrent(true);
        return;
    }
    if (x >= N_QR_X - 4) {
        nw.qr = true;
        drawCurrent(true);
        return;
    }
    netRecheck();
}

