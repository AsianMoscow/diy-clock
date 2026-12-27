// Host-тесты загрузчика разделов: атомарное применение, отмена и повтор.
#include <stdio.h>
#include <string.h>
#include <vector>

#include "core/binary_loader.h"
#include "core/binary_protocol.h"
#include "core/binary_transport.h"

using namespace binproto;

static int failures = 0;

static void check(bool ok, const char* name) {
  if (!ok) {
    ++failures;
    printf("FAIL: %s\n", name);
  }
}

static FrameInfo make_frame(uint16_t seq, bool last, uint8_t type = FT_CLOCK) {
  static uint8_t payload[4] = {1, 2, 3, 4};
  FrameInfo f;
  f.header.version = VERSION;
  f.header.type = type;
  f.header.flags = last ? FLAG_LAST : 0;
  f.header.seq = seq;
  f.header.revision = 7;
  f.header.payload_len = 2;
  f.header.crc = 0;
  f.payload = payload;
  f.size = HEADER_SIZE + 2;
  return f;
}

struct FakeSource : FrameSource {
  std::vector<TransportStatus> statuses;
  std::vector<FrameInfo> frames;
  TransportStatus begin_status;
  size_t pos;
  size_t frame_pos;
  int begins;
  int closes;

  FakeSource()
      : begin_status(TS_OK), pos(0), frame_pos(0), begins(0), closes(0) {}

  TransportStatus begin(const char* path, uint32_t) override {
    ++begins;
    pos = 0;
    frame_pos = 0;
    if (!path || !path[0]) return TS_ARGUMENT;
    return begin_status;
  }

  TransportStatus next(FrameInfo& out) override {
    if (pos >= statuses.size()) return TS_END;
    TransportStatus st = statuses[pos++];
    if (st == TS_OK) {
      if (frame_pos >= frames.size()) return TS_FRAME;
      out = frames[frame_pos++];
    }
    return st;
  }

  void close() override { ++closes; }
};

struct FakeSink : SectionSink {
    bool hasData() const override { return !data.empty(); }
  std::vector<int> data;
  std::vector<int> pending;
  bool reject_accept;
  bool reject_commit;
  int resets;
  int accepts;
  int commits;
  int discards;

  FakeSink()
      : reject_accept(false), reject_commit(false),
        resets(0), accepts(0), commits(0), discards(0) {}

  void reset() override {
    ++resets;
    pending.clear();
  }

  bool accept(const FrameInfo& fi) override {
    ++accepts;
    if (reject_accept) return false;
    pending.push_back(fi.header.seq);
    return true;
  }

  bool commit() override {
    ++commits;
    if (reject_commit) return false;
    data = pending;
    pending.clear();
    return true;
  }

  void discard() override {
    ++discards;
    pending.clear();
  }
};

static void prepare(FakeSource& src, int count) {
  src.statuses.clear();
  src.frames.clear();
  for (int i = 0; i < count; ++i) {
    src.statuses.push_back(TS_OK);
    src.frames.push_back(make_frame((uint16_t)i, i == count - 1));
  }
  src.statuses.push_back(TS_END);
}

int main() {
  SectionLoader::resetActiveForTest();

  // Обычная загрузка: данные применяются только после commit.
  {
    FakeSource src;
    FakeSink sink;
    sink.data.push_back(99);
    prepare(src, 2);
    SectionLoader loader;
    check(loader.state() == LoadState::Idle, "idle start");
    check(loader.start(src, sink, "/api/v2/clock", 1000) == TS_OK, "start ok");
    check(loader.state() == LoadState::Loading, "loading");
    check(loader.loading() && SectionLoader::anyActive(), "active");
    check(src.begins == 1 && strcmp(loader.path(), "/api/v2/clock") == 0,
          "path/begin");
    check(!loader.hasData(), "no data yet");
    check(loader.pump() == TS_OK, "pump first");
    check(sink.data.size() == 1 && sink.data[0] == 99, "not applied yet");
    check(sink.pending.size() == 1 && sink.pending[0] == 0, "pending first");
    check(loader.framesRead() == 1, "frames count");
    check(loader.pump() == TS_OK, "pump second");
    check(loader.pump() == TS_END, "pump end");
    check(loader.state() == LoadState::Ready, "ready");
    check(loader.hasData(), "has data");
    check(!loader.loading() && !SectionLoader::anyActive(), "inactive");
    check(src.closes == 1, "closed");
    check(sink.commits == 1 && sink.pending.empty(), "committed data");
    check(sink.data.size() == 2 && sink.data[0] == 0 && sink.data[1] == 1,
          "committed values");
    check(loader.pump() == TS_ARGUMENT, "pump after ready");
    check(loader.lastError() == TS_OK, "no error");
  }

  // Повреждение в середине: старые данные остаются, можно повторить.
  {
    FakeSource src;
    FakeSink sink;
    sink.data.push_back(7);
    src.statuses.push_back(TS_OK);
    src.frames.push_back(make_frame(0, false));
    src.statuses.push_back(TS_FRAME);
    SectionLoader loader;
    check(loader.start(src, sink, "/api/v2/clock", 1000) == TS_OK,
          "error start");
    check(loader.pump() == TS_OK, "error first");
    check(loader.pump() == TS_FRAME, "frame error");
    check(loader.state() == LoadState::Error, "error state");
    check(loader.hasData(), "old data kept");
    check(sink.data.size() == 1 && sink.data[0] == 7, "old committed");
    check(sink.pending.empty(), "pending discarded");
    check(loader.lastError() == TS_FRAME, "last error frame");
    check(loader.canRetry(), "retryable frame");
    check(src.closes == 1 && !SectionLoader::anyActive(), "closed after error");

    src.statuses.clear();
    src.frames.clear();
    src.begin_status = TS_OK;
    prepare(src, 1);
    check(loader.retry() == TS_OK, "retry ok");
    check(loader.state() == LoadState::Loading, "retry loading");
    check(loader.pump() == TS_OK, "retry first");
    check(loader.pump() == TS_END, "retry end");
    check(loader.state() == LoadState::Ready, "retry ready");
    check(sink.data.size() == 1 && sink.data[0] == 0, "retry data");
  }

  // Неповторяемая ошибка HTTP не даёт retry.
  {
    FakeSource src;
    FakeSink sink;
    src.statuses.push_back(TS_HTTP_STATUS);
    SectionLoader loader;
    check(loader.start(src, sink, "/api/v2/clock", 1000) == TS_OK,
          "http start");
    check(loader.pump() == TS_HTTP_STATUS, "http error");
    check(loader.state() == LoadState::Error, "http state");
    check(!loader.hasData(), "no data");
    check(!loader.canRetry(), "not retryable");
    check(loader.retry() == TS_ARGUMENT, "retry rejected");
  }

  // Отмена во время загрузки: старые данные целы, повтор запрещён.
  {
    FakeSource src;
    FakeSink sink;
    sink.data.push_back(11);
    src.statuses.push_back(TS_OK);
    src.frames.push_back(make_frame(0, false));
    SectionLoader loader;
    check(loader.start(src, sink, "/api/v2/week", 1000) == TS_OK,
          "cancel start");
    check(loader.pump() == TS_OK, "cancel first");
    loader.cancel();
    check(loader.state() == LoadState::Ready, "cancel ready old");
    check(loader.hasData(), "cancel has data");
    check(loader.lastError() == TS_OK && !loader.canRetry(), "cancel flags");
    check(sink.data.size() == 1 && sink.data[0] == 11, "cancel old data");
    check(sink.pending.empty(), "cancel pending");
    check(src.closes == 1 && !SectionLoader::anyActive(), "cancel closed");
    check(loader.retry() == TS_ARGUMENT, "retry after cancel");
    loader.cancel();
    check(loader.state() == LoadState::Ready, "cancel idle no-op");
  }

  // Отмена без прежних данных возвращает Idle.
  {
    FakeSource src;
    FakeSink sink;
    src.statuses.push_back(TS_OK);
    src.frames.push_back(make_frame(0, false));
    SectionLoader loader;
    check(loader.start(src, sink, "/api/v2/week", 1000) == TS_OK,
          "idle cancel start");
    loader.cancel();
    check(loader.state() == LoadState::Idle, "idle cancel state");
    check(!loader.hasData(), "idle cancel no data");
    check(!SectionLoader::anyActive(), "idle cancel inactive");
  }

  // Один активный запрос: второй загрузчик получает TS_BUSY.
  {
    FakeSource a, b;
    FakeSink sa, sb;
    prepare(a, 1);
    prepare(b, 1);
    SectionLoader l1, l2;
    check(l1.start(a, sa, "/api/v2/clock", 1000) == TS_OK, "busy first");
    check(l2.start(b, sb, "/api/v2/forecast", 1000) == TS_BUSY, "busy second");
    check(l2.state() == LoadState::Idle, "busy second idle");
    check(b.begins == 0, "busy second not begun");
    check(l1.pump() == TS_OK, "busy first first");
    check(l1.pump() == TS_END, "busy first finish");
    check(l2.start(b, sb, "/api/v2/forecast", 1000) == TS_OK, "busy free");
    check(l2.pump() == TS_OK, "busy second first");
    check(l2.pump() == TS_END, "busy second finish");
  }

  // Ошибка подключения: можно повторить.
  {
    FakeSource src;
    FakeSink sink;
    src.begin_status = TS_NETWORK;
    SectionLoader loader;
    check(loader.start(src, sink, "/api/v2/history", 1000) == TS_NETWORK,
          "begin error");
    check(loader.state() == LoadState::Error, "begin error state");
    check(loader.canRetry() && !SectionLoader::anyActive(), "begin error retry");
    check(src.closes == 1 && sink.discards >= 1, "begin cleaned");
    prepare(src, 1);
    src.begin_status = TS_OK;
    check(loader.retry() == TS_OK, "begin retry");
    check(loader.pump() == TS_OK, "begin retry first");
    check(loader.pump() == TS_END, "begin retry end");
    check(loader.state() == LoadState::Ready, "begin retry ready");
  }

  // Отказ accept/commit и пустой путь.
  {
    FakeSource src;
    FakeSink sink;
    prepare(src, 1);
    sink.reject_accept = true;
    SectionLoader loader;
    check(loader.start(src, sink, "/api/v2/week", 1000) == TS_OK,
          "accept start");
    check(loader.pump() == TS_FRAME, "accept rejected");
    check(loader.state() == LoadState::Error && loader.canRetry(),
          "accept error");

    src.begin_status = TS_OK;
    sink.reject_accept = false;
    sink.reject_commit = true;
    prepare(src, 1);
    check(loader.retry() == TS_OK, "commit retry");
    check(loader.pump() == TS_OK, "commit first");
    check(loader.pump() == TS_STREAM, "commit rejected");
    check(loader.state() == LoadState::Error && loader.canRetry(),
          "commit error");

    FakeSource empty;
    FakeSink s2;
    SectionLoader l2;
    check(l2.start(empty, s2, "", 1000) == TS_ARGUMENT, "empty path");
    check(l2.start(empty, s2, nullptr, 1000) == TS_ARGUMENT, "null path");
    char long_path[LOADER_PATH_MAX + 2];
    memset(long_path, 'a', sizeof(long_path));
    long_path[sizeof(long_path) - 1] = '\0';
    check(l2.start(empty, s2, long_path, 1000) == TS_ARGUMENT, "long path");
    check(l2.pump() == TS_ARGUMENT, "idle pump");
  }

  // Деструктор отменяет активную загрузку.
  {
    FakeSource src;
    FakeSink sink;
    prepare(src, 2);
    {
      SectionLoader loader;
      check(loader.start(src, sink, "/api/v2/clock", 1000) == TS_OK,
            "dtor start");
      check(loader.pump() == TS_OK, "dtor first");
      check(SectionLoader::anyActive(), "dtor active");
    }
    check(!SectionLoader::anyActive(), "dtor inactive");
    check(src.closes >= 1 && sink.pending.empty(), "dtor cleaned");
  }

  check(strcmp(load_state_name(LoadState::Ready), "ready") == 0 ||
            load_state_name(LoadState::Ready)[0] != '\0',
        "state name");

  if (failures == 0) {
    printf("binary_loader host tests: OK\n");
  } else {
    printf("binary_loader host tests: %d failures\n", failures);
  }
  return failures == 0 ? 0 : 1;
}
