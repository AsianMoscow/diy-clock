#include "app/app.h"

#include <stdlib.h>
#include "core/binary_loader.h"
#include "core/binary_source.h"
#include "core/blob_data.h"
#include "core/diagnostics.h"
#include "core/notifications.h"

QuoteState qs;

constexpr size_t QUOTE_STAGE_TEXT = 912;
constexpr size_t QUOTE_STAGE_AUTHOR = 80;

class QuoteSink : public binproto::SectionSink {
 public:
  binproto::QuoteMetaPayload meta{};
  bool got_meta=false, got_blob=false;
  uint16_t next_offset=0, staged_len=0;
  char* staged_text=nullptr;
  char* staged_author=nullptr;
  char error[40]={};

  void reset() override {
    release();
    got_meta=got_blob=false;
    next_offset=staged_len=0;
    char* buf=(char*)malloc(QUOTE_STAGE_TEXT + QUOTE_STAGE_AUTHOR);
    staged_text=buf;
    staged_author=buf ? buf + QUOTE_STAGE_TEXT : nullptr;
    if (staged_text) staged_text[0]='\0';
    if (staged_author) staged_author[0]='\0';
    error[0]='\0';
  }
  bool fail(const char* msg) {
    if (!error[0]) strlcpy(error, msg, sizeof(error));
    return false;
  }
  bool accept(const binproto::FrameInfo& frame) override {
    binproto::PayloadView view(frame.payload, frame.header.payload_len);
    if (!got_meta) {
      if (frame.header.type != binproto::FT_QUOTE_META) return fail("Ошибка ответа сервера");
      if (!binproto::parse_quote_meta(view, meta)) return fail("Ошибка ответа сервера");
      if (!staged_author) return fail("Мало памяти");
      got_meta=true;
      if (meta.author_len >= QUOTE_STAGE_AUTHOR) return fail("Ошибка ответа сервера");
      if (meta.author_len) memcpy(staged_author, meta.author, meta.author_len);
      staged_author[meta.author_len]='\0';
      return true;
    }
    if (frame.header.type != binproto::FT_BLOB_CHUNK) return fail("Ошибка ответа сервера");
    if (meta.count == 0) return fail("Ошибка ответа сервера");
    binproto::BlobChunkPayload chunk{};
    if (!binproto::parse_blob_chunk(view, chunk)) return fail("Ошибка ответа сервера");
    if (chunk.total != meta.text_len) return fail("Ошибка ответа сервера");
    if (!got_blob && chunk.offset != 0) return fail("Ошибка ответа сервера");
    if (chunk.offset != next_offset) return fail("Ошибка ответа сервера");
    if (!staged_text) return fail("Мало памяти");
    got_blob=true;
    for (uint16_t i=0; i<chunk.length;) {
      uint8_t c=chunk.data[i];
      uint16_t need=1;
      if ((c & 0xE0)==0xC0) need=2;
      else if ((c & 0xF0)==0xE0) need=3;
      else if ((c & 0xF8)==0xF0) need=4;
      if (i+need > chunk.length) break;
      if (staged_len+need < QUOTE_STAGE_TEXT) {
        memcpy(staged_text+staged_len, chunk.data+i, need);
        staged_len += need;
      }
      i += need;
    }
    next_offset = chunk.offset + chunk.length;
    return true;
  }
  bool commit() override {
    if (!got_meta) return fail("Ошибка ответа сервера");
    if (meta.text_len > 0) {
      if (!got_blob || next_offset != meta.text_len) return fail("Ошибка ответа сервера");
    } else if (next_offset != 0) {
      return fail("Ошибка ответа сервера");
    }
    if (!staged_text || !staged_author) return fail("Мало памяти");
    staged_text[staged_len]='\0';
    qs.count=(int)meta.count;
    qs.i=(int)meta.index;
    strlcpy(qs.text, staged_text, sizeof(qs.text));
    strlcpy(qs.author, staged_author, sizeof(qs.author));
    qs.err[0]='\0';
    return true;
  }
  void discard() override { release(); got_blob=false; next_offset=0; }
  ~QuoteSink() override { release(); }
  bool hasData() const override { return qs.text[0] != '\0' || qs.count > 0; }

 private:
  void release() {
    if (staged_text) free(staged_text);
    staged_text=nullptr;
    staged_author=nullptr;
  }
};

QuoteSink& quoteSink() { static QuoteSink sink; return sink; }
binproto::SectionLoader& quoteLoader() { return binproto::httpLoader(); }

bool fetchQuote(bool rnd, int idx) {
  if (WiFi.status()!=WL_CONNECTED) { strlcpy(qs.err,"Нет Wi-Fi",sizeof(qs.err)); return false; }
  if (!memAvailable(1024)) { strlcpy(qs.err,"Мало памяти",sizeof(qs.err)); return false; }
  char path[48];
  if (rnd) snprintf(path,sizeof(path),"/api/v2/quote?random=1");
  else snprintf(path,sizeof(path),"/api/v2/quote?i=%d",idx);
  QuoteSink& sink=quoteSink();
  binproto::SectionLoader& loader=quoteLoader();
  binproto::HttpFrameSource& source=binproto::httpSource();
  binproto::TransportStatus st=loader.start(source,sink,path,HTTP_TIMEOUT_MS);
  while (st==binproto::TS_OK) st=loader.pump();
  if (st==binproto::TS_END) return true;
  if (sink.error[0]) {
    strlcpy(qs.err,sink.error,sizeof(qs.err));
  } else if (st==binproto::TS_HTTP_STATUS) {
    int code=source.httpStatus();
    if (code>0) snprintf(qs.err,sizeof(qs.err),tr("Ошибка сервера: HTTP %d"),code);
    else strlcpy(qs.err,"Сервер недоступен",sizeof(qs.err));
  } else if (st==binproto::TS_ARGUMENT) {
    strlcpy(qs.err,"Неверный адрес",sizeof(qs.err));
  } else if (st==binproto::TS_NETWORK || st==binproto::TS_TIMEOUT || st==binproto::TS_BUSY) {
    strlcpy(qs.err,"Сервер недоступен",sizeof(qs.err));
  } else {
    strlcpy(qs.err,"Ошибка ответа сервера",sizeof(qs.err));
  }
  notifyAdd(NT_QUOTES);
  return false;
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

