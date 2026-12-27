#include "app/app.h"

#include <stdlib.h>
#include "app/history_request.h"
#include "core/binary_loader.h"
#include "core/binary_source.h"
#include "core/diagnostics.h"
#include "core/history_data.h"
#include "core/notifications.h"

History hist24;

namespace {

class HistorySink : public binproto::SectionSink {
 public:
  int hours = 0;
  int points = 0;
  char error[40] = "";
  bool silent = false;

  void reset() override {
    release();
    got_meta_ = false;
    next_index_ = 0;
    meta_ = binproto::HistoryMetaPayload();
    error[0] = '\0';
    silent = false;
    int16_t* buf = reinterpret_cast<int16_t*>(
        malloc(sizeof(int16_t) * 2 * HIST_POINTS));
    staged_t_ = buf;
    staged_p_ = buf ? buf + HIST_POINTS : nullptr;
  }

  bool accept(const binproto::FrameInfo& frame) override {
    binproto::PayloadView view(frame.payload, frame.header.payload_len);
    if (!got_meta_) {
      if (frame.header.type != binproto::FT_HISTORY_META) {
        fail("Ошибка ответа сервера");
        return false;
      }
      if (!binproto::parse_history_meta(view, meta_)) {
        fail("Ошибка ответа сервера");
        return false;
      }
      if (!meta_.end || meta_.points != (uint16_t)points ||
          meta_.fields_mask != (binproto::HISTORY_FIELD_T | binproto::HISTORY_FIELD_P)) {
        fail("Неверные данные");
        return false;
      }
      const uint32_t step_min = (uint32_t)hours * 60u / (uint32_t)points;
      const uint32_t expected = (step_min > 0 ? step_min : 1u) * 60u;
      if (meta_.step != expected) {
        fail("Период недоступен", true);
        return false;
      }
      got_meta_ = true;
      next_index_ = 0;
      return true;
    }
    if (frame.header.type != binproto::FT_HISTORY_POINTS) {
      fail("Ошибка ответа сервера");
      return false;
    }
    binproto::HistoryPointsPayload ph;
    if (!binproto::parse_history_points(view, 2, ph)) {
      fail("Неверные данные");
      return false;
    }
    if (ph.start_index != next_index_ ||
        (uint32_t)next_index_ + ph.count > (uint32_t)points) {
      fail("Неверные данные");
      return false;
    }
    if (!staged_t_ || !staged_p_) {
      fail("Мало памяти");
      return false;
    }
    for (uint16_t i = 0; i < ph.count; ++i) {
      int16_t t = NO_VAL, p = NO_VAL;
      if (!binproto::history_points_i16(view, i, 0, t) ||
          !binproto::history_points_i16(view, i, 1, p)) {
        fail("Неверные данные");
        return false;
      }
      staged_t_[next_index_ + i] = t;
      staged_p_[next_index_ + i] = p;
    }
    next_index_ += ph.count;
    return true;
  }

  bool commit() override {
    if (!got_meta_ || next_index_ != (uint16_t)points) {
      fail("Неверные данные");
      return false;
    }
    if (!staged_t_ || !staged_p_) {
      fail("Мало памяти");
      return false;
    }
    for (int i = 0; i < points; ++i) {
      hist24.t[i] = staged_t_[i];
      hist24.p[i] = staged_p_[i];
    }
    hist24.end = meta_.end;
    hist24.step = meta_.step;
    hist24.hours = hours;
    hist24.points = points;
    hist24.ok = true;
    hist24.fetchedAt = millis();
    hist24.err[0] = '\0';
    return true;
  }

  void discard() override {
    release();
    got_meta_ = false;
    next_index_ = 0;
  }

  ~HistorySink() override { release(); }

  bool hasData() const override { return hist24.ok; }

 private:
  void release() {
    if (staged_t_) free(staged_t_);
    staged_t_ = nullptr;
    staged_p_ = nullptr;
  }

  void fail(const char* msg, bool quiet = false) {
    strlcpy(error, msg, sizeof(error));
    silent = quiet;
  }

  bool got_meta_ = false;
  uint16_t next_index_ = 0;
  binproto::HistoryMetaPayload meta_;
  int16_t* staged_t_ = nullptr;
  int16_t* staged_p_ = nullptr;
};

HistorySink& historySink() {
  static HistorySink sink;
  return sink;
}

binproto::SectionLoader& historyLoader() {
  return binproto::httpLoader();
}

}  // namespace

bool fetchHistory() {
  const bool ok = requestHistory(HISTORY_DAY_HOURS, HISTORY_DAY_POINTS);
  if (ok) histRestoreFromServer();
  return ok;
}

bool historyMatches(int hours, int points) {
  return hist24.ok && hist24.hours == hours && hist24.points == points;
}

bool requestHistory(int hours, int points) {
  if (points < 2 || points > HIST_POINTS) return false;
  strlcpy(hist24.err, "Ошибка запроса", sizeof(hist24.err));
  if (WiFi.status() != WL_CONNECTED) {
    strlcpy(hist24.err, "Нет Wi-Fi", sizeof(hist24.err));
    return false;
  }
  if (!memAvailable(1024)) {
    strlcpy(hist24.err, "Мало памяти", sizeof(hist24.err));
    return false;
  }
  HistorySink& sink = historySink();
  sink.hours = hours;
  sink.points = points;
  char path[64];
  snprintf(path, sizeof(path), "/api/v2/history?hours=%d&points=%d&fields=t,p", hours, points);
  binproto::HttpFrameSource& source = binproto::httpSource();
  binproto::SectionLoader& loader = historyLoader();
  binproto::TransportStatus st =
      loader.start(source, sink, path, HTTP_TIMEOUT_MS + 2000);
  while (st == binproto::TS_OK) st = loader.pump();
  if (st == binproto::TS_END) return true;

  if (sink.error[0] != '\0') {
    strlcpy(hist24.err, sink.error, sizeof(hist24.err));
    if (!sink.silent) notifyAdd(NT_HISTORY);
    return false;
  }
  if (st == binproto::TS_HTTP_STATUS) {
    int code = source.httpStatus();
    if (code > 0) {
      snprintf(hist24.err, sizeof(hist24.err), tr("Ошибка сервера: HTTP %d"), code);
    } else {
      strlcpy(hist24.err, "Сервер недоступен", sizeof(hist24.err));
    }
    notifyAdd(NT_HISTORY);
    return false;
  }
  if (st == binproto::TS_ARGUMENT) {
    strlcpy(hist24.err, "Ошибка запроса", sizeof(hist24.err));
    notifyAdd(NT_HISTORY);
    return false;
  }
  if (st == binproto::TS_NETWORK || st == binproto::TS_TIMEOUT ||
      st == binproto::TS_BUSY) {
    strlcpy(hist24.err, "Сервер недоступен", sizeof(hist24.err));
    notifyAdd(NT_HISTORY);
    return false;
  }
  strlcpy(hist24.err, "Ошибка ответа сервера", sizeof(hist24.err));
  notifyAdd(NT_HISTORY);
  return false;
}
