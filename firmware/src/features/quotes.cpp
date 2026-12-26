#include "app/app.h"
#include "core/diagnostics.h"
#include "core/notifications.h"

QuoteState qs;

bool fetchQuote(bool rnd, int idx) {
    if (WiFi.status() != WL_CONNECTED) {
        strlcpy(qs.err, "Нет Wi-Fi", sizeof(qs.err));
        return false;
    }
    if (!memAvailable(3072, MO_QUOTES)) {
        strlcpy(qs.err, "Мало памяти", sizeof(qs.err));
        return false;
    }
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(HTTP_TIMEOUT_MS);
    http.useHTTP10(true);
    char path[48];
    if (rnd) snprintf(path, sizeof(path), "/api/v1/quote?random=1");
    else snprintf(path, sizeof(path), "/api/v1/quote?i=%d", idx);
    if (!http.begin(client, SERVER_HOST, SERVER_PORT, path)) {
        strlcpy(qs.err, "Неверный адрес", sizeof(qs.err));
        notifyAdd(NT_QUOTES);
        return false;
    }
    http.setUserAgent("DIYClock/" FW_FULL);
    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        if (code < 0) strlcpy(qs.err, "Сервер недоступен", sizeof(qs.err));
        else snprintf(qs.err, sizeof(qs.err), tr("Ошибка сервера: HTTP %d"), code);
        http.end();
        notifyAdd(NT_QUOTES);
        return false;
    }
    JsonDocument filter;
    filter["count"] = true;
    filter["i"] = true;
    filter["text"] = true;
    filter["author"] = true;
    JsonDocument doc;
    DeserializationError e = deserializeJson(doc, http.getStream(),
                                             DeserializationOption::Filter(filter));
    http.end();
    if (e) {
        strlcpy(qs.err, "Ошибка ответа сервера", sizeof(qs.err));
        notifyAdd(NT_QUOTES);
        return false;
    }
    qs.count = doc["count"] | 0;
    qs.i = doc["i"] | 0;
    strlcpy(qs.text, doc["text"] | "", sizeof(qs.text));
    strlcpy(qs.author, doc["author"] | "", sizeof(qs.author));
    qs.err[0] = '\0';
    return true;
}

void buildQuoteLines(FontId f, uint8_t lh) {
    plCount = 0;
    const char* p = qs.text;
    while (*p) {
        const char* nl = strchr(p, '\n');
        int len = nl ? (int)(nl - p) : (int)strlen(p);
        char para[160];
        snprintf(para, sizeof(para), "%.*s", len, p);
        if (para[0]) plWrap(para, C_TEXT, f, Q_TEXT_W, lh);
        else plAdd("", C_TEXT, lh / 2, f);
        p += len;
        if (*p == '\n') p++;
    }
}

void drawQuoteBody() {
    sa.x = Q_TEXT_X;
    sa.right = Q_CARD_X + Q_CARD_W - 4;
    sa.y0 = Q_TEXT_Y0;
    sa.y1 = Q_TEXT_Y1;
    sa.bg = C_CARD;
    sa.center = true;

    if (qs.err[0]) {
        plCount = 0;
        plWrap(qs.err, C_WARN, F_M, Q_TEXT_W, 33);
    } else if (!qs.count) {
        plCount = 0;
        plWrap("Цитат пока нет — добавьте их в файл quotes.txt рядом с server.py.", C_TEXT2, F_M, Q_TEXT_W, 33);
    } else {
        buildQuoteLines(F_M, 33);                        // крупно, если влезает
        if (plHeight() > Q_TEXT_Y1 - Q_TEXT_Y0) buildQuoteLines(F_S, 24);   // иначе мельче
    }
    drawScrollArea();

    char a[100] = "";
    if (!qs.err[0] && qs.count && qs.author[0]) snprintf(a, sizeof(a), "— %s", qs.author);
    txt(a, Q_CARD_X + Q_CARD_W - 18, Q_CARD_Y + Q_CARD_H - 30, F_S, C_ACCENT, C_CARD, TR_DATUM, Q_CARD_W - 36);
    char cnt[24] = "";
    if (qs.count && !qs.err[0]) snprintf(cnt, sizeof(cnt), "%d / %d", qs.i + 1, qs.count);
    txt(cnt, W - 16, 18, F_S, C_TEXT2, C_BG, TR_DATUM, 110);
}

void drawQuotes() {
    tft.fillScreen(C_BG);
    drawQuoteIcon(16, 12, C_ACCENT, C_BG);
    txt("Цитаты", 54, 8, F_T, C_TEXT);
    panel(Q_CARD_X, Q_CARD_Y, Q_CARD_W, Q_CARD_H);
    drawQuoteBody();
    calButton(16, Q_BTN_Y, 64, Q_BTN_H, "◀", C_BTN, C_TEXT, F_S);
    calButton(88, Q_BTN_Y, 150, Q_BTN_H, "Случайная", C_BTN, C_TEXT, F_S);
    calButton(246, Q_BTN_Y, 64, Q_BTN_H, "▶", C_BTN, C_TEXT, F_S);
    calButton(318, Q_BTN_Y, W - 16 - 318, Q_BTN_H, "Закрыть", C_ACCENT, C_BG, F_S);
}

void openQuotes() {
    qs.open = true;
    sa.scroll = 0;
    fetchQuote(true, 0);
    drawCurrent(true);
}

void closeQuotes() {
    qs.open = false;
    current = homeScreen();
    drawCurrent(true);
}

void quotesTouch(int x, int y) {
    if (y >= Q_BTN_Y - 6) {
        if (x >= 318) return closeQuotes();
        if (x < 84 && qs.count) fetchQuote(false, (qs.i - 1 + qs.count) % qs.count);
        else if (x >= 242 && x < 314 && qs.count) fetchQuote(false, (qs.i + 1) % qs.count);
        else if (x >= 84 && x < 242) fetchQuote(true, 0);
        else if (!qs.count) fetchQuote(true, 0);   // сервер был недоступен — пробуем снова
        sa.scroll = 0;
        drawQuoteBody();
        return;
    }
    scrollTouch(y);
}

