// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 AsianMoscow
#include "app/app.h"
#include "core/binary_loader.h"
#include "core/binary_source.h"
#include "core/clock_data.h"
#include "core/diagnostics.h"
#include "core/link_health.h"

NetLevel parseNetLevel(const char* s) {
  if (!s) return NL_UNKNOWN;
  if (strcmp(s, "ok") == 0) return NL_OK;
  if (strcmp(s, "partial") == 0) return NL_PARTIAL;
  if (strcmp(s, "down") == 0) return NL_DOWN;
  return NL_UNKNOWN;
}

WeatherIcon parseIcon(const char* s) {
  if (!s) return W_UNKNOWN;
  if (strcmp(s, "sun") == 0) return W_SUN;
  if (strcmp(s, "moon") == 0) return W_MOON;
  if (strcmp(s, "fog") == 0) return W_FOG;
  if (strcmp(s, "cloud") == 0) return W_CLOUD;
  if (strcmp(s, "rain") == 0) return W_RAIN;
  if (strcmp(s, "snow") == 0) return W_SNOW;
  if (strcmp(s, "storm") == 0) return W_STORM;
  return W_UNKNOWN;
}

namespace {

struct ClockSink : binproto::SectionSink {
  binproto::ClockPayload payload;
  bool received = false;
  bool has_data = false;

  void reset() override {
    received = false;
  }

  bool accept(const binproto::FrameInfo& frame) override {
    if (frame.header.type != binproto::FT_CLOCK || frame.header.seq != 0)
      return false;
    binproto::PayloadView view(frame.payload, frame.header.payload_len);
    if (!binproto::parse_clock(view, payload)) return false;
    received = true;
    return true;
  }

  bool commit() override {
    if (!received) return false;
    has_data = true;
    return true;
  }

  void discard() override {}

  bool hasData() const override { return has_data; }
};

void copy_time(uint16_t minutes, char* out, size_t cap) {
  if (!out || cap == 0) return;
  if (minutes == binproto::NO_TIME_U16 || minutes >= 24 * 60) {
    out[0] = '\0';
    return;
  }
  snprintf(out, cap, "%02u:%02u", (unsigned)(minutes / 60),
           (unsigned)(minutes % 60));
}

bool apply_section(const binproto::ClockSection& src, Section& dst) {
  dst.ok = src.ok;
  dst.age = src.age;
  if (!src.has) {
    dst.ok = false;
    dst.has = false;
    return false;
  }
  dst.has = true;
  dst.at = timeValid()
               ? (uint32_t)(time(nullptr) - (src.age > 0 ? src.age : 0))
               : 0;
  return true;
}

void apply_quote(const binproto::ClockQuote& src, Quote& dst) {
  dst.has = src.has;
  if (!src.has) return;
  dst.val = src.val;
  dst.chg = src.chg;
  dst.pct = src.pct;
}

void apply_clock(const binproto::ClockPayload& p) {
  if (apply_section(p.balance, M.balanceS)) {
    M.balance = p.balance_val / 10000.0f;
    M.low = p.balance.low;
  }
  if (apply_section(p.weather, M.weatherS)) {
    M.temp = p.temp == binproto::NO_VAL_I16 ? 0 : p.temp;
    M.icon = p.icon <= (uint8_t)W_STORM ? (WeatherIcon)p.icon : W_UNKNOWN;
    strlcpy(M.desc, p.desc, sizeof(M.desc));
    copy_time(p.rise, M.rise, sizeof(M.rise));
    copy_time(p.set, M.set, sizeof(M.set));
  }
  if (apply_section(p.rates, M.ratesS)) {
    apply_quote(p.usd, M.usd);
    apply_quote(p.eur, M.eur);
    apply_quote(p.cny, M.cny);
    apply_quote(p.eur_usd, M.eurUsd);
    apply_quote(p.usd_cny, M.usdCny);
  }
  if (apply_section(p.commodities, M.commS)) {
    apply_quote(p.brent, M.brent);
    apply_quote(p.wti, M.wti);
    apply_quote(p.gas, M.gas);
    apply_quote(p.heating, M.heating);
  }
  if (apply_section(p.crypto, M.cryptoS)) {
    apply_quote(p.btc, M.btc);
    apply_quote(p.eth, M.eth);
    apply_quote(p.sol, M.sol);
    apply_quote(p.ton, M.ton);
  }
  if (apply_section(p.losses, M.lossesS)) {
    M.day = p.losses_day;
    M.personnel = {p.loss_total[0], p.loss_inc[0]};
    M.tanks = {p.loss_total[1], p.loss_inc[1]};
    M.apv = {p.loss_total[2], p.loss_inc[2]};
    M.artillery = {p.loss_total[3], p.loss_inc[3]};
    M.uav = {p.loss_total[4], p.loss_inc[4]};
    saveLossCache();
  }
  switch (p.net_state) {
    case 1: netSum.level = NL_OK; break;
    case 2: netSum.level = NL_PARTIAL; break;
    case 3: netSum.level = NL_DOWN; break;
    default: netSum.level = NL_UNKNOWN; break;
  }
  netSum.ok = p.net_ok;
  netSum.total = p.net_total;
}

}  // namespace

bool fetchData() {
  DiagScope diag("FW-03", "fetch");
  diagSample("сеть: старт");
  if (WiFi.status() != WL_CONNECTED) {
    strlcpy(linkErr, "Нет Wi-Fi", sizeof(linkErr));
    linkHealthReport(false, LF_WIFI);
    return false;
  }
  if (!memAvailable(1024)) {
    strlcpy(linkErr, "Мало памяти", sizeof(linkErr));
    diagSample("сеть: память");
    linkHealthReport(false, LF_MEMORY);
    return false;
  }

  static binproto::HttpFrameSource source;
  static ClockSink sink;
  static binproto::SectionLoader loader;

  binproto::TransportStatus st =
      loader.start(source, sink, "/api/v2/clock", HTTP_TIMEOUT_MS);
  while (st == binproto::TS_OK) st = loader.pump();

  if (st == binproto::TS_END) {
    apply_clock(sink.payload);
    linkErr[0] = '\0';
    diagSample("сеть: готово");
    linkHealthReport(true, LF_NONE);
    return true;
  }

  LinkFault fault = LF_SERVER;
  if (st == binproto::TS_HTTP_STATUS) {
    int code = source.httpStatus();
    if (code > 0) {
      snprintf(linkErr, sizeof(linkErr), "HTTP %d", code);
      fault = LF_HTTP;
    } else {
      strlcpy(linkErr, "Сервер недоступен", sizeof(linkErr));
    }
  } else if (st == binproto::TS_ARGUMENT) {
    strlcpy(linkErr, "Неверный адрес", sizeof(linkErr));
  } else if (st == binproto::TS_NETWORK || st == binproto::TS_TIMEOUT ||
             st == binproto::TS_BUSY) {
    strlcpy(linkErr, "Сервер недоступен", sizeof(linkErr));
  } else {
    strlcpy(linkErr, "Ошибка данных", sizeof(linkErr));
    fault = LF_JSON;
  }
  diagSample("сеть: ошибка");
  linkHealthReport(false, fault);
  return false;
}
