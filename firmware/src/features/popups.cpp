#include "app/app.h"
#include "core/diagnostics.h"
#include "core/notifications.h"
#include "core/binary_loader.h"
#include "core/binary_source.h"
#include "core/forecast_data.h"
#include "core/week_data.h"

bool weekReady = false;

WeekDay weekDays[7];

ForecastData fcd;

PopKind pop = POP_NONE;

int16_t jInt(JsonVariantConst v) { return v.isNull() ? NO_VAL : (int16_t)(v.as<int>()); }

float jFloat(JsonVariantConst v) { return v.isNull() ? -1 : v.as<float>(); }

namespace {

class ForecastSink : public binproto::SectionSink {
 public:
  binproto::ForecastPayload payload;
  bool received = false;

  void reset() override { received = false; }

  bool accept(const binproto::FrameInfo& frame) override {
    if (frame.header.type != binproto::FT_FORECAST || frame.header.seq != 0)
      return false;
    binproto::PayloadView view(frame.payload, frame.header.payload_len);
    received = binproto::parse_forecast(view, payload);
    return received;
  }

  bool commit() override { return received; }
  void discard() override { received = false; }
  bool hasData() const override { return received; }
};

ForecastSink& forecastSink() {
  static ForecastSink sink;
  return sink;
}

binproto::SectionLoader& forecastLoader() {
  static binproto::SectionLoader loader;
  return loader;
}

int16_t forecastInt(int16_t value) {
  return value == binproto::NO_VAL_I16 ? NO_VAL : value;
}

float forecastFloat(int16_t value) {
  return value == binproto::NO_VAL_I16 ? -1.0f : (float)value / 10.0f;
}

WeatherIcon forecastIcon(uint8_t code) {
  return code <= (uint8_t)W_STORM ? (WeatherIcon)code : W_UNKNOWN;
}

void forecastTime(uint16_t minutes, char* out, size_t size) {
  if (minutes == binproto::NO_TIME_U16 || minutes >= 1440) {
    out[0] = '\0';
    return;
  }
  snprintf(out, size, "%02u:%02u", (unsigned)(minutes / 60), (unsigned)(minutes % 60));
}

void applyForecast(const binproto::ForecastPayload& p) {
  fcd.temp = forecastInt(p.temp);
  fcd.feels = forecastInt(p.feels);
  fcd.hum = forecastInt(p.hum);
  fcd.tmax = forecastInt(p.tmax);
  fcd.tmin = forecastInt(p.tmin);
  fcd.pop = forecastInt(p.pop);
  fcd.press = forecastInt(p.press);
  fcd.wind = forecastFloat(p.wind);
  fcd.gust = forecastFloat(p.gust);
  fcd.uv = forecastFloat(p.uv);
  fcd.psum = forecastFloat(p.psum);
  fcd.daylen = (long)p.daylen;
  fcd.icon = forecastIcon(p.icon);
  strlcpy(fcd.wdir, p.wdir, sizeof(fcd.wdir));
  strlcpy(fcd.desc, p.desc, sizeof(fcd.desc));
  forecastTime(p.rise, fcd.rise, sizeof(fcd.rise));
  forecastTime(p.set, fcd.set, sizeof(fcd.set));
  for (int i = 0; i < 8; i++) {
    fcd.hours[i].h[0] = '\0';
    fcd.hours[i].t = NO_VAL;
    fcd.hours[i].p = NO_VAL;
    fcd.hours[i].i = W_UNKNOWN;
  }
  fcd.nh = p.hours_count <= binproto::FORECAST_HOURS_MAX ? p.hours_count : 0;
  for (int i = 0; i < fcd.nh; i++) {
    forecastTime(p.hours[i].time, fcd.hours[i].h, sizeof(fcd.hours[i].h));
    fcd.hours[i].t = forecastInt(p.hours[i].temp);
    fcd.hours[i].p = forecastInt(p.hours[i].pop);
    fcd.hours[i].i = forecastIcon(p.hours[i].icon);
  }
}

}  // namespace

bool fetchForecast() {
  fcd.ok = false;
  fcd.err[0] = '\0';
  if (WiFi.status() != WL_CONNECTED) {
    strlcpy(fcd.err, "Нет Wi-Fi", sizeof(fcd.err));
    return false;
  }
  if (!memAvailable(1024)) {
    strlcpy(fcd.err, "Мало памяти", sizeof(fcd.err));
    return false;
  }

  binproto::HttpFrameSource& source = binproto::httpSource();
  ForecastSink& sink = forecastSink();
  binproto::SectionLoader& loader = forecastLoader();
  binproto::TransportStatus st = loader.start(source, sink, "/api/v2/forecast", HTTP_TIMEOUT_MS);
  while (st == binproto::TS_OK) st = loader.pump();
  if (st == binproto::TS_END) {
    applyForecast(sink.payload);
    fcd.err[0] = '\0';
    fcd.ok = true;
    return true;
  }

  if (st == binproto::TS_HTTP_STATUS) {
    int code = source.httpStatus();
    if (code == 404)
      strlcpy(fcd.err, "Прогноза пока нет", sizeof(fcd.err));
    else if (code > 0)
      snprintf(fcd.err, sizeof(fcd.err), tr("Ошибка сервера: HTTP %d"), code);
    else
      strlcpy(fcd.err, "Сервер недоступен", sizeof(fcd.err));
  } else if (st == binproto::TS_NETWORK || st == binproto::TS_TIMEOUT || st == binproto::TS_BUSY) {
    strlcpy(fcd.err, "Сервер недоступен", sizeof(fcd.err));
  } else if (st == binproto::TS_ARGUMENT) {
    strlcpy(fcd.err, "Неверный адрес", sizeof(fcd.err));
  } else {
    strlcpy(fcd.err, "Ошибка ответа сервера", sizeof(fcd.err));
  }
  notifyAdd(NT_FORECAST);
  return false;
}

void fmtTemp(char* out, size_t n, int16_t t) {
    if (t == NO_VAL) strlcpy(out, "—", n);
    else snprintf(out, n, "%s%d°", t > 0 ? "+" : (t < 0 ? "−" : ""), abs(t));
}

void weatherMetric(int x, int y, uint8_t icon, const char* value, const char* note) {
    panel(x, y, 126, 72);
    drawWeatherIcon(x + 24, y + 25, icon, false, C_CARD);
    useFont(F_M);
    bool compact = tft.textWidth(value) > 72;
    txt(value, x + 81, y + (compact ? 12 : 7), compact ? F_S : F_M, C_TEXT, C_CARD, TC_DATUM);
    txt(note, x + 63, y + 44, F_S, C_TEXT2, C_CARD, TC_DATUM);
}

void drawWeatherPopup() {
    tft.fillScreen(C_BG);
    if (!fcd.ok) {
        panel(12, 72, 456, 176);
        drawWeatherIcon(CX, 110, fcd.err[0] ? W_UNKNOWN : W_CLOUD, false, C_CARD);
        txt("Прогноз погоды", CX, 138, F_T, C_TEXT, C_CARD, TC_DATUM);
        txt(fcd.err[0] ? fcd.err : "Загружаю…", CX, 194, F_S, fcd.err[0] ? C_WARN : C_TEXT2, C_CARD, TC_DATUM);
        return;
    }
    panel(12, 8, 188, 152);
    drawWeatherIcon(46, 37, fcd.icon, false, C_CARD);
    char b[64], t[16], u[16];
    fmtTemp(t, sizeof(t), fcd.temp);
    txt(t, 78, 16, F_T, C_TEXT, C_CARD);
    useFont(F_S);
    const char* fdesc = tr(fcd.desc);
    const char* desc = fdesc[0] && tft.textWidth(fdesc) <= 168 ? fdesc : weatherText(fcd.icon);
    txt(desc, 106, 58, F_S, C_ACCENT, C_CARD, TC_DATUM);
    fmtTemp(t, sizeof(t), fcd.feels);
    snprintf(b, sizeof(b), tr("Ощущается %s"), t);
    txt(b, 106, 83, F_S, C_TEXT2, C_CARD, TC_DATUM);
    tft.drawFastHLine(24, 111, 164, C_LINE);
    fmtTemp(t, sizeof(t), fcd.tmin);
    fmtTemp(u, sizeof(u), fcd.tmax);
    snprintf(b, sizeof(b), "↓ %s   ↑ %s", t, u);
    txt(b, 106, 122, F_S, C_TEXT, C_CARD, TC_DATUM);

    strlcpy(t, "—", sizeof(t));
    if (fcd.wind >= 0) fmtNum(t, sizeof(t), fcd.wind, 1);
    snprintf(b, sizeof(b), tr("%s м/с"), t);
    char gust[32];
    strlcpy(gust, fcd.wdir, sizeof(gust));
    if (fcd.gust >= 0) {
        fmtNum(u, sizeof(u), fcd.gust, 0);
        snprintf(gust, sizeof(gust), tr("%s ↑ %s м/с"), fcd.wdir, u);
    }
    weatherMetric(208, 8, SKY_WIND, b, gust);
    strlcpy(t, "—", sizeof(t));
    if (fcd.hum != NO_VAL) snprintf(t, sizeof(t), "%d%%", fcd.hum);
    weatherMetric(342, 8, SKY_HUM, t, "Влажность");
    strlcpy(t, "—", sizeof(t));
    if (fcd.press != NO_VAL) snprintf(t, sizeof(t), "%d", fcd.press);
    weatherMetric(208, 88, SKY_PRESS, t, "мм рт. ст.");
    strlcpy(t, "—", sizeof(t));
    if (fcd.pop != NO_VAL) snprintf(t, sizeof(t), "%d%%", fcd.pop);
    strlcpy(b, "Осадки", sizeof(b));
    if (fcd.psum >= 0) {
        fmtNum(u, sizeof(u), fcd.psum, 1);
        snprintf(b, sizeof(b), tr("%s мм"), u);
    }
    weatherMetric(342, 88, W_RAIN, t, b);

    panel(12, 168, 456, 110);
    if (!fcd.nh) txt("Нет почасового прогноза", CX, 211, F_S, C_DIM, C_CARD, TC_DATUM);
    for (int i = 0; i < fcd.nh; ++i) {
        const ForecastHour& h = fcd.hours[i];
        int cx = CX + (2 * i + 1 - fcd.nh) * 28;
        txt(h.h, cx, 172, F_S, C_TEXT2, C_CARD, TC_DATUM);
        drawWeatherIcon(cx, 212, h.i, false, C_CARD);
        fmtTemp(t, sizeof(t), h.t);
        txt(t, cx, 230, F_S, C_TEXT, C_CARD, TC_DATUM);
        if (h.p != NO_VAL) {
            snprintf(t, sizeof(t), "%d%%", h.p);
            txt(t, cx, 252, F_S, h.p >= 10 ? C_ACCENT : C_DIM, C_CARD, TC_DATUM);
        }
    }
    drawSunEvent(14, 288, true, C_WARN, C_BG);
    drawSunEvent(108, 288, false, C_OBS, C_BG);
    txt(fcd.rise[0] ? fcd.rise : "—", 44, 288, F_S, C_TEXT, C_BG);
    txt(fcd.set[0] ? fcd.set : "—", 138, 288, F_S, C_TEXT, C_BG);
    if (fcd.daylen > 0) {
        snprintf(b, sizeof(b), tr("День %ld ч %02ld мин"), fcd.daylen / 3600, fcd.daylen % 3600 / 60);
        txt(b, 210, 288, F_S, C_TEXT2, C_BG);
    }
    if (fcd.uv >= 0) {
        fmtNum(t, sizeof(t), fcd.uv, 1);
        snprintf(b, sizeof(b), tr("УФ %s"), t);
        txt(b, 466, 288, F_S, C_WARN, C_BG, TR_DATUM);
    }
}

namespace {
class WeekSink : public binproto::SectionSink {
 public:
  binproto::WeekPayload payload;
  bool received = false;
  void reset() override { received = false; }
  bool accept(const binproto::FrameInfo& frame) override {
    if (frame.header.type != binproto::FT_WEEK || frame.header.seq != 0) return false;
    binproto::PayloadView view(frame.payload, frame.header.payload_len);
    received = binproto::parse_week(view, payload);
    return received;
  }
  bool commit() override {
    if (!received) return false;
    for (int i = 0; i < 7; ++i) {
      const binproto::WeekRowPayload& row = payload.rows[i];
      WeekDay& day = weekDays[i];
      snprintf(day.label, sizeof(day.label), "%02u.%02u",
               (unsigned)row.month, (unsigned)row.day);
      int32_t count = row.count;
      if (count < 0 || count > 99999) count = -1;
      day.count = count;
      day.temp = row.temp == binproto::NO_VAL_I16 ? NO_VAL : row.temp;
      day.icon = row.icon <= (uint8_t)W_STORM ? (WeatherIcon)row.icon : W_UNKNOWN;
    }
    return true;
  }
  void discard() override { received = false; }
  bool hasData() const override { return received; }
};
WeekSink& weekSink() {
  static WeekSink sink;
  return sink;
}
binproto::SectionLoader& weekLoader() {
  static binproto::SectionLoader loader;
  return loader;
}
}  // namespace

bool fetchWeek() {
  if (WiFi.status() != WL_CONNECTED) return false;
  if (!memAvailable(1024)) return false;
  binproto::HttpFrameSource& source = binproto::httpSource();
  binproto::SectionLoader& loader = weekLoader();
  WeekSink& sink = weekSink();
  binproto::TransportStatus st = loader.start(source, sink, "/api/v2/week", HTTP_TIMEOUT_MS);
  while (st == binproto::TS_OK) st = loader.pump();
  if (st == binproto::TS_END) return true;
  notifyAdd(NT_WEEK);
  return false;
}

void drawWeek(bool loading) {
    tft.fillScreen(C_BG);
    calButton(10, 7, 42, 38, "◀", C_BTN, C_TEXT);
    txt("Личный состав", 64, 5, F_T, C_TEXT);
    txt("Все направления", 464, 14, F_S, C_TEXT2, C_BG, TR_DATUM);
    if (loading || !weekReady) {
        txt(loading ? "Загружаю…" : "Сводка недоступна", CX, 142, F_M, C_TEXT2, C_BG, TC_DATUM);
        return;
    }
    int total = 0, peak = 1, known = 0;
    for (const WeekDay& d : weekDays) {
        if (d.count < 0) continue;
        total += d.count;
        if (d.count > peak) peak = d.count;
        ++known;
    }
    char b[48], n[20];
    panel(12, 52, 456, 228);
    if (known == 7) {
        fmtNum(n, sizeof(n), total, 0);
        snprintf(b, sizeof(b), tr("За неделю  %s"), n);
        txt(b, 28, 60, F_S, C_TEXT, C_CARD);
        fmtNum(n, sizeof(n), (total + 3) / 7, 0);
        snprintf(b, sizeof(b), tr("В среднем  %s"), n);
        txt(b, 452, 60, F_S, C_TEXT, C_CARD, TR_DATUM);
    } else {
        snprintf(b, sizeof(b), tr("Данные за %d из 7 дней"), known);
        txt(b, CX, 60, F_S, C_WARN, C_CARD, TC_DATUM);
    }
    tft.drawFastHLine(24, 187, 432, C_LINE);
    for (int i = 0; i < 7; ++i) {
        const WeekDay& d = weekDays[i];
        int x = 48 + 64 * i;
        int h = d.count > 0 ? 2 + 72 * d.count / peak : 0;
        if (h) tft.fillRoundRect(x - 16, 187 - h, 32, h, min(7, h / 2), C_ACCENT);
        if (d.count < 0) strlcpy(b, "—", sizeof(b));
        else snprintf(b, sizeof(b), "%ld", (long)d.count);
        txt(b, x, 161 - h, F_S, C_TEXT, C_CARD, TC_DATUM);
        txt(d.label, x, 190, F_S, C_TEXT2, C_CARD, TC_DATUM);
        if (d.icon != W_UNKNOWN) drawWeatherIcon(x, 232, d.icon, false, C_CARD);
        fmtTemp(b, sizeof(b), d.temp);
        txt(b, x, 251, F_S, C_TEXT, C_CARD, TC_DATUM);
    }
    txt("Погода · Донецкая область", CX, 288, F_S, C_TEXT2, C_BG, TC_DATUM);
}

void drawPopup() {
    if (pop == POP_WEEK) return drawWeek(false);
    else if (pop == POP_WEATHER) drawWeatherPopup();
}

void openPopup(PopKind k) {
    pop = k;
    if (k == POP_WEEK) {
        drawWeek(true);
        weekReady = fetchWeek();
    }
    if (k == POP_WEATHER) {
        fcd.ok = false;
        fcd.err[0] = '\0';
        drawWeatherPopup();                 // рамка и «Загружаю…», пока идёт запрос
        fetchForecast();
    }
    drawCurrent(true);
}

void closePopup() {
    pop = POP_NONE;
    current = homeScreen();
    drawCurrent(true);
}

