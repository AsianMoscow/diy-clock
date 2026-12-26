#include "app/app.h"
#include "core/diagnostics.h"
#include "core/notifications.h"

uint8_t speedTab = 0;             // 0 — «Быстрый», 1 — «Speedtest»

OoklaState ookla;

SpeedState sp;

GaugeAnim ga;

GaugeGeo geo = GEO_FAST;

bool speedHttp(const char* path, bool start, char* err, size_t errN, JsonDocument& doc,
               bool ookla) {
    if (WiFi.status() != WL_CONNECTED) {
        strlcpy(err, "Нет Wi-Fi", errN);
        return false;
    }
    if (!memAvailable(3072, MO_SPEED)) {
        strlcpy(err, "Мало памяти", errN);
        return false;
    }
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(SPEED_HTTP_MS);
    client.setTimeout(SPEED_HTTP_MS);
    http.useHTTP10(true);
    http.setReuse(false);
    if (!http.begin(client, SERVER_HOST, SERVER_PORT, path)) {
        strlcpy(err, "Неверный адрес", errN);
        return false;
    }
    service();
    http.setUserAgent("DIYClock/" FW_FULL);
    int code;
    if (start) {
        http.addHeader("Content-Type", "application/json");
        code = http.POST((uint8_t*)"{}", 2);
    } else {
        code = http.GET();
    }
    if (code != HTTP_CODE_OK) {
        if (code == 404 || code == 405) strlcpy(err, "Сервер старый: обновите его", errN);
        else if (code < 0) strlcpy(err, "Сервер недоступен", errN);
        else snprintf(err, errN, tr("Ошибка сервера: HTTP %d"), code);
        http.end();
        return false;
    }
    JsonDocument filter;
    if (ookla) {
        for (const char* k : {"running", "done", "phase", "ping", "jitter", "dl", "ul",
                              "loss", "server", "isp", "err"})
            filter[k] = true;
    } else {
        for (const char* k : {"running", "done", "cur", "avg", "mb", "sec", "err"})
            filter[k] = true;
    }
    DeserializationError e = deserializeJson(doc, http.getStream(),
                                             DeserializationOption::Filter(filter));
    http.end();
    return !e;
}

bool speedRequest(bool start) {
    static int fails = 0;
    JsonDocument doc;
    char err[80];
    if (!speedHttp("/api/v1/speed", start, err, sizeof(err), doc, false)) {
        if (!start && ++fails < SPEED_MAX_FAILS) return false;
        fails = 0;
        strlcpy(sp.err, err, sizeof(sp.err));
        notifyAdd(NT_SPEED);
        sp.running = false;
        sp.done = true;
        return false;
    }
    fails = 0;
    sp.running = doc["running"] | false;
    sp.done = doc["done"] | false;
    sp.cur = doc["cur"] | 0.0f;
    sp.avg = doc["avg"] | 0.0f;
    sp.mb = doc["mb"] | 0.0f;
    sp.sec = doc["sec"] | 0.0f;
    strlcpy(sp.err, doc["err"] | "", sizeof(sp.err));
    return true;
}

bool ooklaRequest(bool start) {
    static int fails = 0;
    JsonDocument doc;
    char err[80];
    if (!speedHttp("/api/v1/ookla", start, err, sizeof(err), doc, true)) {
        if (!start && ++fails < SPEED_MAX_FAILS) return false;
        fails = 0;
        strlcpy(ookla.err, err, sizeof(ookla.err));
        notifyAdd(NT_SPEED);
        ookla.running = false;
        ookla.done = true;
        return false;
    }
    fails = 0;
    ookla.running = doc["running"] | false;
    ookla.done = doc["done"] | false;
    strlcpy(ookla.phase, doc["phase"] | "", sizeof(ookla.phase));
    ookla.ping = doc["ping"].isNull() ? -1.0f : doc["ping"].as<float>();
    ookla.jitter = doc["jitter"].isNull() ? -1.0f : doc["jitter"].as<float>();
    ookla.dl = doc["dl"].isNull() ? -1.0f : doc["dl"].as<float>();
    ookla.ul = doc["ul"].isNull() ? -1.0f : doc["ul"].as<float>();
    ookla.loss = doc["loss"].isNull() ? -1.0f : doc["loss"].as<float>();
    strlcpy(ookla.server, doc["server"] | "", sizeof(ookla.server));
    strlcpy(ookla.isp, doc["isp"] | "", sizeof(ookla.isp));
    strlcpy(ookla.err, doc["err"] | "", sizeof(ookla.err));
    return true;
}

void gaugePoint(float v, int r, int& x, int& y) {
    float a = (G_A0 + G_SWEEP * constrain(v, 0.0f, G_MAX) / G_MAX) * DEG_TO_RAD;
    x = geo.cx - (int)lroundf(r * sinf(a));
    y = geo.cy + (int)lroundf(r * cosf(a));
}

void drawNeedle(float v, uint16_t c) {
    float a = (G_A0 + G_SWEEP * constrain(v, 0.0f, G_MAX) / G_MAX) * DEG_TO_RAD;
    float s = sinf(a), co = cosf(a);
    int tx = geo.cx - (int)lroundf(geo.nl * s), ty = geo.cy + (int)lroundf(geo.nl * co);
    int bx = (int)lroundf(6 * co), by = (int)lroundf(6 * s);                    // поперёк стрелки у оси
    int rx = geo.cx + (int)lroundf(14 * s), ry = geo.cy - (int)lroundf(14 * co);  // хвостик за осью
    tft.fillTriangle(tx, ty, geo.cx + bx, geo.cy + by, geo.cx - bx, geo.cy - by, c);
    tft.fillTriangle(rx, ry, geo.cx + bx, geo.cy + by, geo.cx - bx, geo.cy - by, c);
}

uint16_t speedColor(float v) {              // чем быстрее, тем «зеленее»
    if (v < 10) return C_BAD;
    if (v < 40) return C_WARN;
    return C_GOOD;
}

int gaugeTextY() { return geo.cy + geo.r * 27 / 100; }

int gaugeUnitY() { return geo.cy + geo.r * 62 / 100; }

void drawGaugeUnit(const char* unit) {
    txt(unit, geo.cx, gaugeUnitY(), F_S, C_TEXT2, C_BG, TC_DATUM, geo.r * 2 - 20);
}

void drawGaugeFace(const char* unit) {
    tft.drawSmoothArc(geo.cx, geo.cy, geo.r, geo.ir, G_A0, G_A0 + G_SWEEP, C_LINE, C_BG, true);
    for (int i = 0; i <= 20; i++) {                 // риски: каждые 5 Мбит/с, крупные — каждые 10
        float v = G_MAX * i / 20;
        int x0, y0, x1, y1;
        gaugePoint(v, geo.ir - ((i % 2) ? 8 : 12), x0, y0);
        gaugePoint(v, geo.ir - 3, x1, y1);
        tft.drawWideLine(x0, y0, x1, y1, (i % 2) ? 1.5f : 2.5f, (i % 2) ? C_DIM : C_TEXT2, C_BG);
    }
    for (int v = 0; v <= 100; v += 20) {            // подписи снаружи дуги
        int x, y;
        gaugePoint(v, geo.lab, x, y);
        char b[8];
        snprintf(b, sizeof(b), "%d", v);
        useFont(F_S);
        txt(b, x, y - tft.fontHeight() / 2, F_S, C_TEXT2, C_BG, TC_DATUM);
    }
    drawGaugeUnit(unit);
    ga.arcEnd = G_A0;
    ga.arcColor = 0;
    ga.drawnNeedle = -1;
    ga.drawnText[0] = '\0';
}

void gaugeAnimate(float target) {
    ga.shown += (target - ga.shown) * 0.12f;          // пружинка без перелёта
    if (fabsf(target - ga.shown) < 0.05f) ga.shown = target;
    if (fabsf(ga.shown - ga.drawnNeedle) < 0.05f) return;

    int end = G_A0 + (int)lroundf(G_SWEEP * constrain(ga.shown, 0.0f, G_MAX) / G_MAX);
    uint16_t col = speedColor(ga.shown);
    if (end < ga.arcEnd) tft.drawSmoothArc(geo.cx, geo.cy, geo.r, geo.ir, end, ga.arcEnd, C_LINE, C_BG, false);
    if (col != ga.arcColor && end > G_A0) {           // цвет сменился — перекрасить всю закрашенную часть
        tft.drawSmoothArc(geo.cx, geo.cy, geo.r, geo.ir, G_A0, end, col, C_BG, false);
    } else if (end > ga.arcEnd) {
        tft.drawSmoothArc(geo.cx, geo.cy, geo.r, geo.ir, ga.arcEnd, end, col, C_BG, false);
    }
    ga.arcEnd = end;
    ga.arcColor = col;

    if (ga.drawnNeedle >= 0) drawNeedle(ga.drawnNeedle, C_BG);   // стереть старую стрелку

    char t[16];
    fmtNum(t, sizeof(t), ga.shown, ga.shown < 100 ? 1 : 0);
    if (strcmp(t, ga.drawnText)) {
        strlcpy(ga.drawnText, t, sizeof(ga.drawnText));
        txt(t, geo.cx, gaugeTextY(), F_T, C_TEXT, C_BG, TC_DATUM, geo.r + 8);
    }
    drawNeedle(ga.shown, C_OBS);
    tft.fillSmoothCircle(geo.cx, geo.cy, 10, C_TEXT2, C_BG);
    tft.fillSmoothCircle(geo.cx, geo.cy, 4, C_BG, C_TEXT2);
    ga.drawnNeedle = ga.shown;
}

void drawSpeedTabs() {
    calButton(S_TAB1_X, S_TAB_Y, S_TAB1_W, S_TAB_H, "Быстрый",
              speedTab == 0 ? C_ACCENT : C_BTN, speedTab == 0 ? C_BG : C_TEXT, F_S);
    calButton(S_TAB2_X, S_TAB_Y, S_TAB2_W, S_TAB_H, "Speedtest",
              speedTab == 1 ? C_ACCENT : C_BTN, speedTab == 1 ? C_BG : C_TEXT, F_S);
}

const char* ooklaPhaseText() {
    if (!strcmp(ookla.phase, "ping")) return "Пинг…";
    if (!strcmp(ookla.phase, "download")) return "Загрузка…";
    if (!strcmp(ookla.phase, "upload")) return "Отдача…";
    if (!strcmp(ookla.phase, "done")) return "Готово";
    return "Подключаюсь…";
}

void drawSpeedStatus() {
    char b[96] = "";
    const char* err = speedTab ? ookla.err : sp.err;
    if (err[0]) {
        snprintf(b, sizeof(b), "%s", err);
    } else if (!(speedTab ? (ookla.running || ookla.done) : (sp.running || sp.done))) {
        snprintf(b, sizeof(b), tr("Нажмите «Старт»"));
    } else if (speedTab == 0) {
        if (sp.running) snprintf(b, sizeof(b), tr("Качаю… %.0f МБ"), sp.mb);
        else if (sp.done) {
            char a[16], t[16];
            fmtNum(a, sizeof(a), sp.mb, 0);
            fmtNum(t, sizeof(t), sp.sec, 1);
            snprintf(b, sizeof(b), tr("%s МБ за %s с"), a, t);
        }
    } else if (ookla.running || ookla.done) {
        snprintf(b, sizeof(b), "%s", ooklaPhaseText());
    }
    txt(b, W - 16, 14, F_S, err[0] ? C_WARN : C_TEXT2, C_BG, TR_DATUM, W - 16 - (S_TAB2_X + S_TAB2_W) - 8);
}

void drawSpeedButtons() {
    bool run = speedTab ? ookla.running : sp.running;
    bool was = speedTab ? ookla.done : sp.done;
    calButton(16, N_BTN_Y, S_BACK_W, N_BTN_H, "← К сети", C_BTN, C_TEXT, F_S);
    if (run) calButton(S_AGAIN_X, N_BTN_Y, S_CLOSE_X - 8 - S_AGAIN_X, N_BTN_H, "Идёт тест…", C_BTN, C_TEXT2, F_S);
    else calButton(S_AGAIN_X, N_BTN_Y, S_CLOSE_X - 8 - S_AGAIN_X, N_BTN_H, was ? "Ещё раз" : "▶ Старт",
                   was ? C_BTN : C_GOOD, was ? C_TEXT : C_BG, F_S);
    calButton(S_CLOSE_X, N_BTN_Y, W - 16 - S_CLOSE_X, N_BTN_H, "Закрыть", C_ACCENT, C_BG, F_S);
}

void ooklaRow(int i, const char* label, const char* val, bool active) {
    int y = O_ROW_Y + i * O_ROW_H;
    useFont(F_S);
    label = tr(label);
    int lw = tft.textWidth(label);
    txt(label, O_PX, y, F_S, active ? C_ACCENT : C_TEXT2, C_BG);
    // значение справа; длинное (сервер, провайдер) обрезаем, чтобы не наехало на подпись
    char v[64];
    strlcpy(v, val, sizeof(v));
    int maxW = O_PW - lw - 10;
    while (v[0] && tft.textWidth(v) > maxW) {
        int l = strlen(v) - 1;
        while (l > 0 && (v[l] & 0xC0) == 0x80) l--;
        v[l] = '\0';
    }
    txt(v, O_PX + O_PW, y, F_S, active ? C_ACCENT : C_TEXT, C_BG, TR_DATUM, maxW);
}

void fmtOpt(char* out, size_t n, float v, int dec, const char* unit) {
    if (v < 0) {
        strlcpy(out, "—", n);
        return;
    }
    char t[16];
    fmtNum(t, sizeof(t), v, dec);
    snprintf(out, n, "%s %s", t, tr(unit));
}

void drawOoklaTable() {
    char b[32];
    bool ph = !strcmp(ookla.phase, "ping"), pd = !strcmp(ookla.phase, "download"), pu = !strcmp(ookla.phase, "upload");
    fmtOpt(b, sizeof(b), ookla.ping, 1, "мс");     ooklaRow(0, "Пинг", b, ph);
    fmtOpt(b, sizeof(b), ookla.jitter, 1, "мс");   ooklaRow(1, "Джиттер", b, ph);
    fmtOpt(b, sizeof(b), ookla.dl, 1, "Мбит/с");   ooklaRow(2, "Загрузка", b, pd);
    fmtOpt(b, sizeof(b), ookla.ul, 1, "Мбит/с");   ooklaRow(3, "Отдача", b, pu);
    fmtOpt(b, sizeof(b), ookla.loss, 1, "%");      ooklaRow(4, "Потери", b, false);
    ooklaRow(5, "Сервер", ookla.server[0] ? ookla.server : "—", false);
    ooklaRow(6, "Провайдер", ookla.isp[0] ? ookla.isp : "—", false);
}

float ooklaGaugeValue() {
    if (!strcmp(ookla.phase, "upload")) return max(0.0f, ookla.ul);
    if (!strcmp(ookla.phase, "download") || !strcmp(ookla.phase, "done")) return max(0.0f, ookla.dl);
    return 0;
}

const char* ooklaUnit() {
    if (!strcmp(ookla.phase, "upload")) return "отдача, Мбит/с";
    if (!strcmp(ookla.phase, "download") || !strcmp(ookla.phase, "done")) return "загрузка, Мбит/с";
    return "Мбит/с";
}

void drawSpeedScreen() {
    tft.fillScreen(C_BG);
    geo = speedTab ? GEO_OOKLA : GEO_FAST;
    drawSpeedTabs();
    drawGaugeFace(speedTab ? ooklaUnit() : "Мбит/с");
    if (speedTab) drawOoklaTable();
    drawSpeedStatus();
    drawSpeedButtons();
}

void speedFrame() {
    if (speedTab == 0) {
        bool was = sp.running;
        if (sp.running && millis() - sp.lastPoll >= SPEED_POLL_MS) {
            sp.lastPoll = millis();
            speedRequest(false);
            drawSpeedStatus();
            if (was != sp.running) drawSpeedButtons();
        }
        gaugeAnimate(sp.running ? sp.cur : sp.avg);
    } else {
        bool was = ookla.running;
        if (ookla.running && millis() - ookla.lastPoll >= SPEED_POLL_MS) {
            char before[12];
            strlcpy(before, ookla.phase, sizeof(before));
            ookla.lastPoll = millis();
            ooklaRequest(false);
            drawSpeedStatus();
            drawOoklaTable();
            if (strcmp(before, ookla.phase)) {           // новая фаза: подпись и стрелка с нуля для отдачи
                drawGaugeUnit(ooklaUnit());
                if (!strcmp(ookla.phase, "upload")) ga.shown = 0;
            }
            if (was != ookla.running) drawSpeedButtons();
        }
        gaugeAnimate(ooklaGaugeValue());
    }
}

void speedStart() {
    // Сразу показать, что кнопка сработала, — запрос к серверу идёт следом
    txt("Запуск…", W - 16, 14, F_S, C_TEXT2, C_BG, TR_DATUM, W - 16 - (S_TAB2_X + S_TAB2_W) - 8);
    if (speedTab == 0) {
        sp.err[0] = '\0';
        sp.cur = sp.avg = sp.mb = sp.sec = 0;
        sp.running = true;
        sp.done = false;
        speedRequest(true);
        sp.lastPoll = millis();
    } else {
        ookla = OoklaState();
        ookla.running = true;
        ooklaRequest(true);
        ookla.lastPoll = millis();
        drawOoklaTable();
        drawGaugeUnit(ooklaUnit());
    }
    drawSpeedStatus();
    drawSpeedButtons();
}

void speedTabSelect(uint8_t tab) {
    speedTab = tab;
    ga.shown = 0;
    drawCurrent(true);
}

