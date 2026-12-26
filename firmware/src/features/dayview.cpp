#include "app/app.h"
#include "core/binary_loader.h"
#include "core/binary_source.h"
#include "core/blob_data.h"
#include "core/diagnostics.h"

DvSwipe dsw;

DayView dv;

uint8_t dvHeight(uint8_t k) {
    switch (k) {
        case DK_HEAD: return 40;      // заголовок раздела с отступом сверху
        case DK_GAP:  return 10;
        case DK_NOTE: return 30;
        default:      return 34;      // F_M, высота 33
    }
}

FontId dvFont(uint8_t k) { return (k == DK_HEAD || k == DK_NOTE) ? F_S : F_M; }

void dvAddLine(int off, int len, uint8_t kind) {
    if (dv.count >= DV_LINES) return;
    dv.lines[dv.count++] = {(uint16_t)off, (uint8_t)min(len, 255), kind};
}

void dvCopy(const DvLine& l, char* out, size_t n) {
    size_t k = min((size_t)l.len, n - 1);
    memcpy(out, dv.buf + l.off, k);
    out[k] = '\0';
}

int dvWidth(int off, int len) {
    char tmp[260];
    int k = min(len, 259);
    memcpy(tmp, dv.buf + off, k);
    tmp[k] = '\0';
    return tmp[0] ? tft.textWidth(tmp) : 0;
}

void dvWrap(int off, int len, uint8_t kind1, uint8_t kindN) {
    useFont(dvFont(kind1));
    const int end = off + len;
    int ls = off;                     // начало текущей строки
    bool first = true;
    while (ls < end) {
        while (ls < end && dv.buf[ls] == ' ') ls++;
        if (ls >= end) break;
        int le = ls, p = ls;          // le — конец того, что уже влезло
        while (p < end) {
            int we = p;
            while (we < end && dv.buf[we] != ' ') we++;
            if (le > ls && dvWidth(ls, we - ls) > DV_TEXT_W) break;
            le = we;
            p = we;
            while (p < end && dv.buf[p] == ' ') p++;
            if (le - ls > 200) break;
        }
        if (le == ls) le = min(end, ls + 60);   // слово длиннее строки — режем как есть
        dvAddLine(ls, le - ls, first ? kind1 : kindN);
        first = false;
        ls = le;
    }
}

void dvPara(const char* s, uint8_t kind1, uint8_t kindN ) {
    s = tr(s);
    int len = strlen(s);
    if (!len || dv.used + len + 1 > DV_BUF) return;
    int off = dv.used;
    memcpy(dv.buf + off, s, len);
    dv.used += len + 1;
    dv.buf[off + len] = '\n';
    dvWrap(off, len, kind1, kindN == 255 ? kind1 : kindN);
}

bool dvIsYearItem(const char* p, const char* end) {   // «1961 — …»
    const char* q = p;
    while (q < end && isdigit((unsigned char)*q)) q++;
    return q > p && q - p <= 4 && end - q > 4 && !strncmp(q, " — ", 5);
}

class DaySink : public binproto::SectionSink {
 public:
  int start=0;
  uint16_t total=0, next_offset=0;
  bool got_chunk=false;
  char error[40]={};

  void reset() override { total=0; next_offset=0; got_chunk=false; error[0]='\0'; }
  bool fail(const char* msg) { if (!error[0]) strlcpy(error,msg,sizeof(error)); return false; }
  bool accept(const binproto::FrameInfo& frame) override {
    if (frame.header.type != binproto::FT_BLOB_CHUNK) return fail("Ошибка ответа сервера");
    binproto::BlobChunkPayload chunk{};
    if (!binproto::parse_blob_chunk(binproto::PayloadView(frame.payload,frame.header.payload_len),chunk))
      return fail("Ошибка ответа сервера");
    if (!got_chunk) {
      if (chunk.offset != 0) return fail("Ошибка ответа сервера");
      total=chunk.total;
      got_chunk=true;
    } else if (chunk.total != total) {
      return fail("Ошибка ответа сервера");
    }
    if (chunk.offset != next_offset) return fail("Ошибка ответа сервера");
    int dest=start + (int)chunk.offset;
    int cap=DV_BUF-1-dest;
    if (cap > 0) {
      int n=chunk.length < cap ? chunk.length : cap;
      memcpy(dv.buf+dest,chunk.data,(size_t)n);
    }
    next_offset = chunk.offset + chunk.length;
    return true;
  }
  bool commit() override {
    if (!got_chunk) return fail("Ошибка ответа сервера");
    if (next_offset != total) return fail("Ошибка ответа сервера");
    int end=start+(int)total;
    if (end > DV_BUF-1) end=DV_BUF-1;
    dv.used=end;
    return true;
  }
  void discard() override { got_chunk=false; total=0; next_offset=0; }
  bool hasData() const override { return start < dv.used; }
};

DaySink& daySink() { static DaySink sink; return sink; }
binproto::SectionLoader& dayLoader() { static binproto::SectionLoader loader; return loader; }

bool dvFetch(int m, int d) {
  dv.err[0]='\0';
  if (WiFi.status()!=WL_CONNECTED) { strlcpy(dv.err,"Нет Wi-Fi",sizeof(dv.err)); return false; }
  char path[48];
  snprintf(path,sizeof(path),"/api/v2/day?m=%d&d=%d",m,d);
  DaySink& sink=daySink();
  sink.start=dv.used;
  binproto::SectionLoader& loader=dayLoader();
  binproto::HttpFrameSource& source=binproto::httpSource();
  binproto::TransportStatus st=loader.start(source,sink,path,15000);
  while (st==binproto::TS_OK) st=loader.pump();
  if (st != binproto::TS_END) {
    if (sink.error[0]) {
      strlcpy(dv.err,sink.error,sizeof(dv.err));
    } else if (st==binproto::TS_HTTP_STATUS) {
      int code=source.httpStatus();
      if (code==404) strlcpy(dv.err,"Обновите сервер",sizeof(dv.err));
      else if (code<0) strlcpy(dv.err,"Сервер недоступен",sizeof(dv.err));
      else snprintf(dv.err,sizeof(dv.err),tr("Ошибка сервера: HTTP %d"),code);
    } else if (st==binproto::TS_NETWORK || st==binproto::TS_TIMEOUT || st==binproto::TS_BUSY) {
      strlcpy(dv.err,"Сервер недоступен",sizeof(dv.err));
    } else if (st==binproto::TS_ARGUMENT) {
      strlcpy(dv.err,"Неверный адрес",sizeof(dv.err));
    } else {
      strlcpy(dv.err,"Ошибка ответа сервера",sizeof(dv.err));
    }
    return false;
  }
  const int start=dv.used;  // не используется: оставлено для парсинга ниже
  (void)start;
  int p=sink.start; const int end=dv.used;
  while (p<end) {
    int e=p; while (e<end && dv.buf[e]!='\n') e++;
    int len=e-p; if (len && dv.buf[e-1]=='\r') len--;
    if (len>0) {
      const char* s0=dv.buf+p;
      if (*s0=='!') {
        int k=min(len-1,(int)sizeof(dv.err)-1);
        memcpy(dv.err,s0+1,(size_t)k); dv.err[k]='\0';
      } else if (len>2 && s0[0]=='#' && s0[1]==' ') {
        dvWrap(p+2,len-2,DK_HEAD,DK_HEAD);
      } else {
        if (dv.count && dv.lines[dv.count-1].kind!=DK_HEAD) dvAddLine(p,0,DK_GAP);
        dvWrap(p,len,dvIsYearItem(s0,s0+len)?DK_YEAR:DK_TEXT,DK_TEXT);
      }
    }
    p=e+1;
  }
  return !dv.err[0];
}

void dvBuild() {
    dv.used = dv.count = dv.scroll = 0;
    dv.err[0] = '\0';
    HolidayEntry e[4];
    int n = holidayEntries(cal.year, cal.month, cal.sel, e, 4);
    if (n) {
        dvPara("Праздники", DK_HEAD);
        for (int i = 0; i < n; i++) {
            if (i) dvAddLine(0, 0, DK_GAP);
            char head[96];
            snprintf(head, sizeof(head), "%s · %s", tr(e[i].h->name), tr(countryName(e[i].countries)));
            dvPara(head, e[i].h->kind == HK_PUBLIC ? DK_HOL : DK_OBS);
            if (e[i].h->about && e[i].h->about[0]) dvPara(e[i].h->about, DK_TEXT2);
        }
    }
    dv.loaded = dvFetch(cal.month, cal.sel);
    if (!dv.loaded) {
        char note[96];
        snprintf(note, sizeof(note), tr("Факты дня недоступны: %s"), tr(dv.err));
        if (dv.count) dvAddLine(0, 0, DK_GAP);
        dvPara(note, DK_NOTE);
    }
    dvAddLine(0, 0, DK_GAP);          // запас снизу: последняя строка не прилипает к кнопкам
    dvAddLine(0, 0, DK_GAP);
}

int dvMaxScroll() {
    int h = 0, i = dv.count;
    while (i > 0 && h + dvHeight(dv.lines[i - 1].kind) <= DV_Y1 - DV_Y0) h += dvHeight(dv.lines[--i].kind);
    return i;
}

void drawDvLine(const DvLine& l, int y) {
    const int h = dvHeight(l.kind);
    if (l.kind == DK_GAP || !l.len) {
        tft.fillRect(DV_X, y, DV_ROW_W, h, C_BG);
        return;
    }
    char t[260];
    dvCopy(l, t, sizeof(t));
    switch (l.kind) {
        case DK_HEAD:  txtRow(t, DV_X, y + 12, DV_ROW_W, y, h, F_S, C_ACCENT, C_BG); break;
        case DK_NOTE:  txtRow(t, DV_X, y + 2, DV_ROW_W, y, h, F_S, C_WARN, C_BG); break;
        case DK_TEXT2: txtRow(t, DV_X, y, DV_ROW_W, y, h, F_M, C_TEXT2, C_BG); break;
        case DK_HOL:   txtRow(t, DV_X, y, DV_ROW_W, y, h, F_M, C_HOLIDAY, C_BG); break;
        case DK_OBS:   txtRow(t, DV_X, y, DV_ROW_W, y, h, F_M, C_OBS, C_BG); break;
        case DK_YEAR: {                                  // год — акцентом, остальное обычным
            char* dash = strstr(t, " — ");
            if (dash) {
                *dash = '\0';
                useFont(F_M);
                int w = tft.textWidth(t);
                txtRow(t, DV_X, y, w, y, h, F_M, C_ACCENT, C_BG);
                *dash = ' ';
                txtRow(dash, DV_X + w, y, DV_ROW_W - w, y, h, F_M, C_TEXT, C_BG);
                break;
            }
            [[fallthrough]];
        }
        default:       txtRow(t, DV_X, y, DV_ROW_W, y, h, F_M, C_TEXT, C_BG); break;
    }
}

void drawDvText() {
    int maxScroll = dvMaxScroll();
    dv.scroll = constrain(dv.scroll, 0, maxScroll);
    // Строки рисуются поверх старых вместе с фоном — окно заранее не стирается, листание без мигания
    int y = DV_Y0, i = dv.scroll;
    for (; i < dv.count && y + dvHeight(dv.lines[i].kind) <= DV_Y1; i++) {
        drawDvLine(dv.lines[i], y);
        y += dvHeight(dv.lines[i].kind);
    }
    if (y < DV_Y1 + 2) tft.fillRect(DV_X, y, DV_ROW_W, DV_Y1 + 2 - y, C_BG);   // хвост окна
    bool up = dv.scroll > 0, down = i < dv.count;
    if (!up && !down) {                                   // всё влезло — полосу прокрутки убрать
        tft.fillRect(DV_RIGHT - 5, DV_Y0, 4, DV_Y1 - DV_Y0, C_BG);
        return;
    }
    int total = 0, before = 0;
    for (int k = 0; k < dv.count; k++) {
        total += dvHeight(dv.lines[k].kind);
        if (k < dv.scroll) before += dvHeight(dv.lines[k].kind);
    }
    const int bx = DV_RIGHT - 5, track = DV_Y1 - DV_Y0;
    int thumb = max(18, track * track / max(1, total));
    int ty = DV_Y0 + (track - thumb) * before / max(1, total - track);
    drawScrollbar(bx, DV_Y0, track, 4, ty, thumb, C_BG);
}

void drawDvHeader(bool loading ) {
    char dn[32];
    snprintf(dn, sizeof(dn), "%d %s", cal.sel, monthsGen[cal.month - 1]);
    tft.fillRect(0, 0, W, DV_Y0 - 6, C_BG);
    drawTitle(dn);
    int w = tft.textWidth(dn);
    char sub[40];
    snprintf(sub, sizeof(sub), "%s, %d", dayNames[weekdayOf(cal.year, cal.month, cal.sel)], cal.year);
    const int sx = 30 + w + 12;
    useFont(F_S);
    if (tft.textWidth(sub) > W - 16 - DV_SRC_W - sx)
        snprintf(sub, sizeof(sub), "%s, %d", calDays[(firstCol(cal.year, cal.month) + cal.sel - 1) % 7], cal.year);
    txt(sub, sx, 15, F_S, C_TEXT2);
    txt(loading ? "загрузка…" : (dv.loaded ? "Википедия" : ""), W - 16, 15, F_S, loading ? C_TEXT2 : C_DIM,
        C_BG, TR_DATUM, DV_SRC_W);
    tft.drawFastHLine(DV_X, DV_Y0 - 6, W - 2 * DV_X, C_LINE);
}

void drawDvButtons() {
    calButton(16, DV_BTN_Y, 72, DV_BTN_H, "◀", C_BTN, C_TEXT, F_S);
    calButton(96, DV_BTN_Y, 72, DV_BTN_H, "▶", C_BTN, C_TEXT, F_S);
    calButton(W - 16 - 150, DV_BTN_Y, 150, DV_BTN_H, "← Календарь", C_ACCENT, C_BG, F_S);
}

void drawDayView() {
    tft.fillScreen(C_BG);
    drawDvHeader();
    drawDvText();
    drawDvButtons();
}

void dvLoad(bool first ) {
    dv.loaded = false;
    if (first) {
        tft.fillScreen(C_BG);
        drawDvHeader(true);
        txt("Загружаю…", CX, (DV_Y0 + DV_Y1) / 2 - 12, F_M, C_TEXT2, C_BG, TC_DATUM);
        drawDvButtons();
    } else {
        drawDvHeader(true);
    }
    dvBuild();
    if (first) {
        tft.fillRect(0, DV_Y0 - 4, W, DV_Y1 - DV_Y0 + 6, C_BG);   // убрать «Загружаю…»
    }
    drawDvHeader();
    drawDvText();
}

void openDayView() {
    if (!cal.sel) return;
    if (!dv.buf) {                    // один блок: меньше риск фрагментации heap
        const size_t need = DV_BUF + sizeof(DvLine) * DV_LINES;
        if (!memAvailable(need)) return;
        dv.buf = (char*)malloc(need);
        if (!dv.buf) return;          // памяти не хватило — остаёмся в календаре
        dv.lines = (DvLine*)(dv.buf + DV_BUF);
    }
    dv.open = true;
    dsw = DvSwipe();
    dvLoad(true);
}

void freeDayView() {
    dv.open = false;
    free(dv.buf);                     // lines указывает внутрь того же блока
    dv.buf = nullptr;
    dv.lines = nullptr;
    dv.count = dv.used = 0;
}

void closeDayView() {                 // назад в календарь
    freeDayView();
    sa.scroll = 0;
    drawCurrent(true);
}

void dvShiftDay(int delta) {
    int y = cal.year, m = cal.month, d = cal.sel + delta;
    if (d < 1) {
        if (--m < 1) { m = 12; y--; }
        d = getDaysInMonth(m - 1, y);
    } else if (d > getDaysInMonth(m - 1, y)) {
        d = 1;
        if (++m > 12) { m = 1; y++; }
    }
    if (y < 1970 || y > 2099) return;
    cal.year = y;
    cal.month = m;
    cal.sel = d;
    dvLoad();
}

void dayViewTap(int x, int y) {
    if (y >= DV_BTN_Y - 6) {
        if (x >= W - 16 - 150 - 6) closeDayView();
        else if (x < 92) dvShiftDay(-1);
        else if (x < 176) dvShiftDay(1);
        return;
    }
    if (y < DV_Y0 - 10) return;
    int maxScroll = dvMaxScroll();
    if (!maxScroll) return;
    int page = 0, h = 0;              // строк на экране
    for (int i = dv.scroll; i < dv.count && h + dvHeight(dv.lines[i].kind) <= DV_Y1 - DV_Y0; i++) {
        h += dvHeight(dv.lines[i].kind);
        page++;
    }
    int step = max(1, page - 1);      // одна строка остаётся для связности
    int ns = constrain(dv.scroll + ((y < (DV_Y0 + DV_Y1) / 2) ? -step : step), 0, maxScroll);
    if (ns == dv.scroll) return;
    dv.scroll = ns;
    drawDvText();
}

bool dvScrollBy(int px) {
    dsw.acc += px;
    int maxScroll = dvMaxScroll(), s0 = dv.scroll;
    while (dsw.acc < 0 && dv.scroll < maxScroll) {          // палец вверх — к новым строкам
        int h = dvHeight(dv.lines[dv.scroll].kind);
        if (-dsw.acc < h) break;
        dsw.acc += h;
        dv.scroll++;
    }
    while (dsw.acc > 0 && dv.scroll > 0) {                  // палец вниз — к прежним
        int h = dvHeight(dv.lines[dv.scroll - 1].kind);
        if (dsw.acc < h) break;
        dsw.acc -= h;
        dv.scroll--;
    }
    if ((dv.scroll == 0 && dsw.acc > 0) || (dv.scroll == maxScroll && dsw.acc < 0)) dsw.acc = 0;   // упёрлись
    if (dv.scroll == s0) return false;
    drawDvText();
    return true;
}

bool dayViewPoll() {
    uint16_t x = 0, y = 0;
    bool t = tft.getTouch(&x, &y);
    unsigned long now = millis();
    if (t) {
        dsw.lastSeen = now;
        if (!dsw.down) {                                    // палец коснулся
            dsw = DvSwipe();
            dsw.down = true;
            dsw.x0 = x;
            dsw.y0 = dsw.lastY = y;
            dsw.lastSeen = dsw.lastMove = now;
            return true;
        }
        if (dsw.y0 >= DV_BTN_Y - 6 && (abs(int(x) - dsw.x0) > 18 || abs(int(y) - dsw.y0) > 18))
            dsw.ignore = true;
        if (dsw.ignore) return true;
        if (!dsw.dragged && dsw.y0 >= DV_Y0 - 10 && dsw.y0 < DV_BTN_Y - 6 && abs((int)y - dsw.y0) > DV_DRAG_START) {
            dsw.dragged = true;
            dsw.lastY = y;
            dsw.lastMove = now;
        }
        if (dsw.dragged && y != dsw.lastY) {
            int dy = (int)y - dsw.lastY;
            unsigned long dt = max(1UL, now - dsw.lastMove);
            dsw.vel = dsw.vel * 0.4f + 0.6f * (float)dy / dt;      // сглаженная скорость пальца
            dsw.lastY = y;
            dsw.lastMove = now;
            dvScrollBy(dy);
        }
        return true;
    }
    if (dsw.down && now - dsw.lastSeen > DV_RELEASE_MS) {    // палец убран
        dsw.down = false;
        if (dsw.ignore) {
            dsw.ignore = false;
        } else if (!dsw.dragged) {
            dayViewTap(dsw.x0, dsw.y0);
        } else if (now - dsw.lastMove < 120 && fabsf(dsw.vel) > 0.25f) {
            dsw.flingT = now;                               // бросок — докрутить по инерции
        } else {
            dsw.vel = 0;
        }
        return true;
    }
    if (!dsw.down && dsw.flingT && dv.open) {               // инерция: скорость гаснет
        unsigned long dt = now - dsw.flingT;
        if (dt < 16) return false;
        dsw.flingT = now;
        dsw.vel *= powf(0.94f, dt / 16.0f);
        int px = (int)(dsw.vel * dt);
        if (fabsf(dsw.vel) < 0.05f || (px && !dvScrollBy(px) && dsw.acc == 0)) {
            dsw.flingT = 0;
            dsw.vel = 0;
            dsw.acc = 0;
        }
        return true;
    }
    return false;
}

