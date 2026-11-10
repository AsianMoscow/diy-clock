#pragma once
// =====================================================================
//  Аварийный режим: часы без домашнего Wi-Fi
// =====================================================================
// Когда домашняя сеть пропала (роутер сменили, сломался, нет питания), часы поднимают свою
// точку доступа DIY-Clock-SOS. Телефоном подключаемся к ней — открывается страница часов:
//   • время берётся с телефона (у часов нет батарейки RTC — без сети после включения
//     время узнать неоткуда);
//   • новая сеть Wi-Fi и адрес сервера — сохраняются в EEPROM, перепрошивать не нужно;
//   • прошивка .bin через браузер (/update), по воздуху тоже работает: espota на 192.168.4.1.
// Часы при этом продолжают показывать время и датчики в комнате и раз в минуту пробуют
// подключиться к домашней сети. Вернулась сеть и к точке никто не подключён — режим
// выключается сам. Включить вручную — «Настройки» → «Режим SOS».
//
// Время переживает перезагрузку (сбой, OTA, кнопка RST): раз в 5 с пишется в RTC-память.
// Пропадёт только при отключении питания.
//
// Подключается в main.cpp до раздела «Настройки»: нужны txt(), calButton(), drawQrBox().
#include <ESP8266WebServer.h>
#include <ESP8266HTTPUpdateServer.h>
#include <DNSServer.h>
#include <sys/time.h>

// Имя точки RESCUE_AP_SSID — в netcfg.h. RESCUE_AP_PASS можно задать в secrets.h (8+ символов),
// иначе пароль — «sos-» и 4 знака из номера чипа (виден на экране часов).

constexpr unsigned long RESCUE_LOST_MS   = 3UL * 60 * 1000;  // столько без Wi-Fi — включаемся
constexpr unsigned long RESCUE_EXIT_MS   = 60UL * 1000;      // сеть вернулась, точка пустая — выключаемся
constexpr unsigned long RESCUE_TRY_MS    = 15UL * 1000;      // попытка подключиться к домашней сети
constexpr unsigned long RESCUE_PERIOD_MS = 60UL * 1000;      // раз в столько пробуем
constexpr unsigned long RESCUE_IDLE_MS   = 2UL * 60 * 1000;  // окно SOS само скрывается (если время есть)

struct Rescue {
    bool on = false;           // точка доступа поднята
    bool manual = false;       // включили сами — сам не выключается
    bool open = false;         // окно SOS на экране
    bool suppress = false;     // вышли вручную без Wi-Fi — не включаться, пока сеть не появится
    bool trying = false;       // идёт попытка подключиться к домашней сети
    bool forceTry = false;     // кнопка «Искать Wi-Fi»
    bool stopReq = false;      // «Выйти» со страницы — выполняется в rescueTick, не в обработчике
    bool drawnTimeOk = false;  // с каким состоянием времени нарисованы кнопки
    uint8_t clients = 0;
    char reason[48] = "";
    char apPass[24] = "";
    char note[64] = "";        // сообщение на экране («Сохранено…»)
    unsigned long lostAt = 0, okSince = 0, cycleAt = 0, restartAt = 0, lastDraw = 0, scanAt = 0;
    ESP8266WebServer* web = nullptr;
    ESP8266HTTPUpdateServer* upd = nullptr;
    DNSServer* dns = nullptr;
} rs;

bool rescueOn() { return rs.on; }

// ---------- Время в RTC-памяти: переживает перезагрузку, но не отключение питания ----------
// Первые 128 байт RTC-памяти пользователя занимает OTA (eboot) — пишем дальше.
constexpr uint32_t RTC_TIME_OFS = 96, RTC_TIME_MAGIC = 0xC10C5050;
struct RtcTime { uint32_t magic, t, check; };

void rtcTimeSave() {
    if (!timeValid()) return;
    RtcTime r{RTC_TIME_MAGIC, (uint32_t)time(nullptr), 0};
    r.check = r.magic ^ r.t ^ 0x5BD1E995;
    ESP.rtcUserMemoryWrite(RTC_TIME_OFS, (uint32_t*)&r, sizeof(r));
}

// true — время восстановлено (после сбоя, OTA или кнопки RST)
bool rtcTimeRestore() {
    if (ESP.getResetInfoPtr()->reason == REASON_DEFAULT_RST) return false;   // включили питание — в памяти мусор
    RtcTime r;
    if (!ESP.rtcUserMemoryRead(RTC_TIME_OFS, (uint32_t*)&r, sizeof(r))) return false;
    if (r.magic != RTC_TIME_MAGIC || r.check != (r.magic ^ r.t ^ 0x5BD1E995) || r.t < 1600000000) return false;
    timeval tv{(time_t)r.t + 3, 0};           // +3 с — примерно столько занимает перезагрузка
    settimeofday(&tv, nullptr);
    return true;
}

void timeKeepTick() {
    static unsigned long last = 0;
    if (millis() - last >= 5000) {
        last = millis();
        rtcTimeSave();
    }
}

// ---------- Веб-страница ----------
static const char RESCUE_PAGE[] PROGMEM = R"HTML(<!doctype html><html lang=ru><head><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1"><title>Часы — SOS</title><style>
body{font:16px/1.4 system-ui,sans-serif;background:#14161a;color:#e8e8e8;margin:0;padding:16px;max-width:520px}
h1{font-size:22px;color:#ffb020;margin:0 0 12px}h2{font-size:17px;margin:22px 0 8px}
.card{background:#1f2228;border-radius:12px;padding:12px 14px;margin-bottom:12px}
.row{display:flex;justify-content:space-between;gap:12px;padding:3px 0}.row span:first-child{color:#9aa}
.ok{color:#5c5}.bad{color:#f66}label{display:block;color:#9aa;margin:10px 0 4px}
input{width:100%;box-sizing:border-box;font-size:17px;padding:10px;border-radius:8px;border:1px solid #444;background:#111;color:#eee}
button{font-size:16px;padding:11px 14px;border:0;border-radius:8px;background:#3a7bd5;color:#fff;margin:10px 8px 0 0}
button.sec{background:#3a3f48}button.warn{background:#8a3a3a}#msg{margin-top:10px;color:#ffb020}
a{color:#7ab0ff}small{color:#889}</style></head><body>
<h1>Часы: аварийный режим</h1>
<div class=card>
<div class=row><span>Причина</span><span id=why>…</span></div>
<div class=row><span>Время на часах</span><span id=tm>…</span></div>
<div class=row><span>Домашний Wi-Fi</span><span id=sta>…</span></div>
<div class=row><span>Сеть</span><span id=cur>…</span></div>
<div class=row><span>Сервер</span><span id=hostcur>…</span></div>
<div class=row><span>Прошивка</span><span id=fw>…</span></div>
<button onclick=setTime()>Время с телефона</button></div>
<h2>Новая сеть и сервер</h2><div class=card>
<label>Сеть Wi-Fi</label><input id=ssid list=nets autocomplete=off><datalist id=nets></datalist>
<button class=sec onclick=scan()>Найти сети</button> <small id=scanst></small>
<label>Пароль <small>(пусто — оставить прежний для той же сети)</small></label><input id=pass type=password>
<label>Сервер часов (домен или IP)</label><input id=host inputmode=url autocapitalize=off>
<button onclick=save()>Сохранить и перезагрузить</button><div id=msg></div></div>
<h2>Ещё</h2><div class=card>
<a href=/update>Прошить .bin через браузер</a><br><small>Или по воздуху с ПК: upload_port = 192.168.4.1</small><br>
<button class=sec onclick="post('/exit','Аварийный режим выключен, точка доступа закроется.')">Выйти из режима</button>
<button class=warn onclick="if(confirm('Вернуть сеть и сервер из прошивки?'))post('/reset','Сброшено, часы перезагружаются.')">Сеть из прошивки</button>
</div><script>
const $=i=>document.getElementById(i);let sent=false,filled=false;
async function upd(){try{const s=await(await fetch('/status')).json();
$('why').textContent=s.reason||'—';$('fw').textContent=s.fw;
$('sta').textContent=s.sta?'подключено, '+s.ip:(s.trying?'подключаюсь…':'нет связи');$('sta').className=s.sta?'ok':'bad';
$('cur').textContent=s.ssid+(s.custom?' (задана здесь)':' (из прошивки)');$('hostcur').textContent=s.host;
const d=s.time_ok?Math.round(Date.now()/1000-s.time):0;
$('tm').textContent=s.time_ok?new Date(s.time*1000).toLocaleTimeString('ru-RU')+(Math.abs(d)>60?' (расходится на '+d+' с)':''):'неизвестно';
$('tm').className=s.time_ok&&Math.abs(d)<=60?'ok':'bad';
if(!s.time_ok&&!sent){sent=true;setTime();}
if(!filled){filled=true;$('ssid').value=s.ssid;$('host').value=s.host;}
}catch(e){$('sta').textContent='часы не отвечают…';$('sta').className='bad';}}
async function setTime(){await fetch('/time',{method:'POST',body:new URLSearchParams({t:Math.floor(Date.now()/1000)})});upd();}
async function scan(){$('scanst').textContent='ищу…';for(let i=0;i<20;i++){
const r=await(await fetch('/scan'+(i?'':'?fresh=1'))).json();
if(!r.busy){const l=$('nets');l.innerHTML='';r.nets.forEach(n=>{const o=document.createElement('option');o.value=n.s;o.label=n.r+' дБм';l.appendChild(o);});
$('scanst').textContent='найдено: '+r.nets.length;return;}
await new Promise(f=>setTimeout(f,1000));}$('scanst').textContent='не получилось';}
async function post(u,m,b){$('msg').textContent='…';try{const r=await fetch(u,{method:'POST',body:b});
$('msg').textContent=r.ok?m:await r.text();}catch(e){$('msg').textContent=m;}}
function save(){post('/save','Сохранено. Часы перезагружаются и подключатся к «'+$('ssid').value+'».',
new URLSearchParams({ssid:$('ssid').value,pass:$('pass').value,host:$('host').value}));}
upd();setInterval(upd,3000);
</script></body></html>)HTML";

void jsonStr(String& o, const char* s) {
    o += '"';
    for (; *s; s++) {
        uint8_t c = *s;
        if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
        else if (c < 0x20) { char b[8]; snprintf(b, sizeof(b), "\\u%04x", c); o += b; }
        else o += (char)c;
    }
    o += '"';
}

bool hostValid(const char* h) {
    size_t n = strlen(h);
    if (!n || n >= sizeof(netCfg.host)) return false;
    for (; *h; h++)
        if (!isalnum((uint8_t)*h) && *h != '.' && *h != '-') return false;
    return true;
}

void rescueRoutes() {
    ESP8266WebServer& w = *rs.web;
    w.on("/", HTTP_GET, [] { rs.web->send_P(200, "text/html; charset=utf-8", RESCUE_PAGE); });
    w.on("/status", HTTP_GET, [] {
        String o = "{\"fw\":";
        jsonStr(o, FW_FULL);
        o += ",\"reason\":";   jsonStr(o, rs.reason);
        o += ",\"ssid\":";     jsonStr(o, netCfg.ssid);
        o += ",\"host\":";     jsonStr(o, netCfg.host);
        o += ",\"custom\":";   o += netCfgCustom ? "true" : "false";
        o += ",\"sta\":";      o += WiFi.status() == WL_CONNECTED ? "true" : "false";
        o += ",\"trying\":";   o += rs.trying ? "true" : "false";
        o += ",\"ip\":";       jsonStr(o, WiFi.localIP().toString().c_str());
        o += ",\"time_ok\":";  o += timeValid() ? "true" : "false";
        o += ",\"time\":";     o += String((uint32_t)time(nullptr));
        o += "}";
        rs.web->send(200, "application/json", o);
    });
    w.on("/time", HTTP_POST, [] {
        uint32_t t = strtoul(rs.web->arg("t").c_str(), nullptr, 10);
        if (t < 1600000000UL) return rs.web->send(400, "text/plain; charset=utf-8", "Неверное время");
        timeval tv{(time_t)t, 0};
        settimeofday(&tv, nullptr);
        rtcTimeSave();
        strlcpy(rs.note, "Время взято с телефона", sizeof(rs.note));
        rs.web->send(200, "text/plain", "ok");
    });
    w.on("/scan", HTTP_GET, [] {
        int n = WiFi.scanComplete();
        bool stale = millis() - rs.scanAt > 20000UL;
        if (n == WIFI_SCAN_RUNNING) return rs.web->send(200, "application/json", "{\"busy\":true}");
        if (n < 0 || (rs.web->hasArg("fresh") && stale)) {
            rs.scanAt = millis();
            WiFi.scanNetworks(true, false);           // асинхронно — loop() не встаёт
            return rs.web->send(200, "application/json", "{\"busy\":true}");
        }
        String o = "{\"busy\":false,\"nets\":[";
        bool first = true;
        for (int i = 0; i < n; i++) {
            String s = WiFi.SSID(i);
            if (!s.length()) continue;
            bool dup = false;                             // одна сеть на нескольких точках — один раз
            for (int j = 0; j < i && !dup; j++) dup = WiFi.SSID(j) == s;
            if (dup) continue;
            if (!first) o += ',';
            first = false;
            o += "{\"s\":";
            jsonStr(o, s.c_str());
            o += ",\"r\":";
            o += String(WiFi.RSSI(i));
            o += '}';
        }
        o += "]}";
        rs.web->send(200, "application/json", o);
    });
    w.on("/save", HTTP_POST, [] {
        String ssid = rs.web->arg("ssid"), pass = rs.web->arg("pass"), host = rs.web->arg("host");
        ssid.trim();
        host.trim();
        if (!ssid.length() || ssid.length() > 32)
            return rs.web->send(400, "text/plain; charset=utf-8", "Имя сети: от 1 до 32 байт");
        if (!pass.length() && ssid == netCfg.ssid) pass = netCfg.pass;   // та же сеть — пароль прежний
        if (pass.length() && (pass.length() < 8 || pass.length() > 64))
            return rs.web->send(400, "text/plain; charset=utf-8", "Пароль: от 8 до 64 символов (или пусто для открытой сети)");
        if (!host.length()) host = netCfg.host;
        if (!hostValid(host.c_str()))
            return rs.web->send(400, "text/plain; charset=utf-8", "Неверный адрес сервера");
        saveNetCfg(ssid.c_str(), pass.c_str(), host.c_str());
        rtcTimeSave();
        strlcpy(rs.note, "Сохранено, перезагрузка…", sizeof(rs.note));
        rs.restartAt = millis() + 1500;
        rs.web->send(200, "text/plain", "ok");
    });
    w.on("/reset", HTTP_POST, [] {
        resetNetCfg();
        rtcTimeSave();
        strlcpy(rs.note, "Сброшено, перезагрузка…", sizeof(rs.note));
        rs.restartAt = millis() + 1500;
        rs.web->send(200, "text/plain", "ok");
    });
    w.on("/exit", HTTP_POST, [] {
        rs.stopReq = true;
        rs.web->send(200, "text/plain", "ok");
    });
    // Всё остальное — на главную: телефон сам откроет страницу («требуется вход в сеть»)
    w.onNotFound([] {
        rs.web->sendHeader("Location", "http://192.168.4.1/", true);
        rs.web->send(302, "text/plain", "");
    });
}

// ---------- Вход и выход ----------
void rescueStart(bool manual, const char* reason) {
    if (rs.on) {
        if (manual) rs.manual = true;
        return;
    }
#ifdef RESCUE_AP_PASS
    strlcpy(rs.apPass, RESCUE_AP_PASS, sizeof(rs.apPass));
#else
    snprintf(rs.apPass, sizeof(rs.apPass), "sos-%04x", (unsigned)(ESP.getChipId() & 0xFFFF));
#endif
    strlcpy(rs.reason, reason, sizeof(rs.reason));
    rs.note[0] = '\0';
    const bool sta = WiFi.status() == WL_CONNECTED;
    WiFi.setAutoReconnect(false);                 // попытки — по своему расписанию, иначе точка «скачет»
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
    WiFi.softAP(RESCUE_AP_SSID, rs.apPass, sta ? WiFi.channel() : 1);
    if (!sta) WiFi.disconnect();                  // не сканировать эфир постоянно: точка стоит на одном канале

    rs.dns = new DNSServer();
    rs.dns->setErrorReplyCode(DNSReplyCode::NoError);
    rs.dns->start(53, "*", WiFi.softAPIP());
    rs.web = new ESP8266WebServer(80);
    rs.upd = new ESP8266HTTPUpdateServer();
    rs.upd->setup(rs.web, "/update");
    rescueRoutes();
    rs.web->begin();

    rs.on = true;
    rs.manual = manual;
    rs.trying = false;
    rs.forceTry = false;
    rs.stopReq = false;
    rs.cycleAt = millis();
    rs.okSince = 0;
    rs.open = manual || !timeValid();             // без времени часы бесполезны — сразу окно SOS
    Serial.printf("SOS: точка %s, пароль %s (%s)\n", RESCUE_AP_SSID, rs.apPass, reason);
}

void rescueStop() {
    if (!rs.on) return;
    rs.web->stop();
    rs.dns->stop();
    delete rs.upd;
    delete rs.web;
    delete rs.dns;
    rs.upd = nullptr;
    rs.web = nullptr;
    rs.dns = nullptr;
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    if (WiFi.status() != WL_CONNECTED) WiFi.begin(netCfg.ssid, netCfg.pass);
    rs.on = rs.manual = rs.open = rs.trying = false;
    rs.lostAt = 0;
    Serial.println("SOS: выключен");
}

// Из service(): страница и DNS отвечают, даже пока часы чего-то ждут
void rescueService() {
    if (!rs.on) return;
    rs.dns->processNextRequest();
    rs.web->handleClient();
}

// Каждый проход loop(). true — надо перерисовать экран (режим включился или выключился).
bool rescueTick() {
    timeKeepTick();
    const bool sta = WiFi.status() == WL_CONNECTED;

    if (!rs.on) {
        if (sta) {
            rs.lostAt = 0;
            rs.suppress = false;
            return false;
        }
        if (!rs.lostAt) rs.lostAt = millis();
        if (!rs.suppress && millis() - rs.lostAt >= RESCUE_LOST_MS) {
            char why[48];
            snprintf(why, sizeof(why), "Нет Wi-Fi «%.24s»", netCfg.ssid);
            rescueStart(false, why);
            return true;
        }
        return false;
    }

    if (rs.restartAt && (long)(millis() - rs.restartAt) >= 0) {
        tft.fillScreen(C_BG);
        txt(rs.note, CX, H / 2 - 12, F_M, C_TEXT, C_BG, TC_DATUM);
        delay(300);
        ESP.restart();
    }
    if (rs.stopReq) {
        rs.stopReq = false;
        if (!sta && timeValid()) rs.suppress = true;   // без времени пусть потом включится снова
        rescueStop();
        return true;
    }

    rs.clients = WiFi.softAPgetStationNum();

    // Попытки подключиться к домашней сети: TRY_MS из каждых PERIOD_MS. Пока кто-то сидит на
    // точке, не пробуем — поиск сети уводит радио с канала, и телефон отваливается.
    if (sta) {
        rs.trying = false;
    } else if (rs.trying) {
        if (millis() - rs.cycleAt >= RESCUE_TRY_MS) {
            rs.trying = false;
            WiFi.disconnect();
        }
    } else if (rs.forceTry || (rs.clients == 0 && millis() - rs.cycleAt >= RESCUE_PERIOD_MS)) {
        rs.forceTry = false;
        rs.trying = true;
        rs.cycleAt = millis();
        WiFi.begin(netCfg.ssid, netCfg.pass);
    }

    // Сеть вернулась и точка никому не нужна — выключаемся (если не включали вручную)
    if (sta && !rs.manual && rs.clients == 0) {
        if (!rs.okSince) rs.okSince = millis();
        if (millis() - rs.okSince >= RESCUE_EXIT_MS) {
            rescueStop();
            return true;
        }
    } else {
        rs.okSince = 0;
    }
    return false;
}

// ---------- Окно SOS на экране ----------
constexpr int RS_QR_X = 16, RS_QR_Y = 72, RS_QR_BOX = 176;
constexpr int RS_TX = RS_QR_X + RS_QR_BOX + 20, RS_TW = W - 16 - RS_TX;
constexpr int RS_B1_X = 16, RS_B1_W = 150;           // «Искать Wi-Fi»
constexpr int RS_B2_X = RS_B1_X + RS_B1_W + 8, RS_B2_W = 140;   // «Выйти»
constexpr int RS_B3_X = RS_B2_X + RS_B2_W + 8;       // «Скрыть» — до правого края

void drawRescueStatus() {
    char b[96];
    if (rs.note[0]) {
        txt(rs.note, RS_TX, 206, F_S, C_ACCENT, C_BG, TL_DATUM, RS_TW);
    } else if (timeValid()) {
        time_t now = time(nullptr);
        struct tm* t = localtime(&now);
        snprintf(b, sizeof(b), "Время %02d:%02d:%02d", t->tm_hour, t->tm_min, t->tm_sec);
        txt(b, RS_TX, 206, F_S, C_TEXT, C_BG, TL_DATUM, RS_TW);
    } else {
        txt("Нет времени — см. шаг 2", RS_TX, 206, F_S, C_WARN, C_BG, TL_DATUM, RS_TW);
    }
    uint16_t c = C_WARN;
    if (WiFi.status() == WL_CONNECTED) {
        strlcpy(b, "Wi-Fi: подключено", sizeof(b));
        c = C_GOOD;
    } else if (rs.trying) {
        strlcpy(b, "Wi-Fi: подключаюсь…", sizeof(b));
    } else if (rs.clients) {
        snprintf(b, sizeof(b), "На точке: %u · Wi-Fi ждёт", rs.clients);
    } else {
        long left = (long)(RESCUE_PERIOD_MS - (millis() - rs.cycleAt)) / 1000;
        snprintf(b, sizeof(b), "Wi-Fi нет, повтор: %ld с", left < 0 ? 0 : left);
    }
    txt(b, RS_TX, 230, F_S, c, C_BG, TL_DATUM, RS_TW);
}

void drawRescueButtons() {
    const bool t = timeValid();
    calButton(RS_B1_X, N_BTN_Y, RS_B1_W, N_BTN_H, "Искать Wi-Fi", C_BTN, C_TEXT, F_S);
    calButton(RS_B2_X, N_BTN_Y, RS_B2_W, N_BTN_H, "Выйти", C_BTN, t ? C_BAD : C_DIM, F_S);
    calButton(RS_B3_X, N_BTN_Y, W - 16 - RS_B3_X, N_BTN_H, "Скрыть", t ? C_ACCENT : C_BTN, t ? C_BG : C_DIM, F_S);
    rs.drawnTimeOk = t;
}

void drawRescue(bool full) {
    if (!full && rs.drawnTimeOk != timeValid()) full = true;   // время появилось — кнопки стали доступны
    if (full) {
        tft.fillScreen(C_BG);
        txt("Аварийный режим", 16, 10, F_M, C_WARN);
        txt(rs.reason, 16, 44, F_S, C_TEXT2, C_BG, TL_DATUM, W - 32);

        char qr[96], ss[48], pw[48];
        qrEscape(ss, sizeof(ss), RESCUE_AP_SSID);
        qrEscape(pw, sizeof(pw), rs.apPass);
        snprintf(qr, sizeof(qr), "WIFI:T:WPA;S:%s;P:%s;;", ss, pw);
        drawQrBox(qr, RS_QR_X, RS_QR_Y, RS_QR_BOX);

        txt("1. Подключитесь к сети", RS_TX, 72, F_S, C_TEXT2);
        txt(RESCUE_AP_SSID, RS_TX, 94, F_M, C_TEXT);
        char p[40];
        snprintf(p, sizeof(p), "пароль %s", rs.apPass);
        txt(p, RS_TX, 126, F_S, C_TEXT);
        txt("2. Откройте в браузере", RS_TX, 152, F_S, C_TEXT2);
        txt("192.168.4.1", RS_TX, 174, F_M, C_ACCENT);
        drawRescueButtons();
    }
    if (full || millis() - rs.lastDraw >= 1000) {
        rs.lastDraw = millis();
        drawRescueStatus();
    }
}

void rescueHide() {
    rs.open = false;
    current = homeScreen();
    drawCurrent(true);
}

// Касание в окне SOS (окно открыто)
void rescueTouch(int x, int y) {
    if (y < N_BTN_Y - 6) return;
    if (x < RS_B2_X - 4) {                         // «Искать Wi-Fi»
        rs.forceTry = WiFi.status() != WL_CONNECTED;
        rs.trying = false;
        rs.note[0] = '\0';
        drawRescueStatus();
        return;
    }
    if (!timeValid()) return;                      // без времени уходить с экрана некуда
    if (x < RS_B3_X - 4) {                         // «Выйти»
        rs.stopReq = true;
        return;
    }
    rescueHide();
}
