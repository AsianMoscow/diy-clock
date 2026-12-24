#include "app/app.h"

int plCount = 0;

PLine plines[PL_MAX];

ScrollArea sa;

void drawScrollbar(int bx, int y0, int track, int bw, int thumbY, int thumb, uint16_t bg) {
    (void)bg;
    thumbY = constrain(thumbY, y0, y0 + track - thumb);
    if (thumbY > y0) tft.fillRect(bx, y0, bw, thumbY - y0, C_LINE);
    tft.fillRect(bx, thumbY, bw, thumb, C_ACCENT);
    if (thumbY + thumb < y0 + track) tft.fillRect(bx, thumbY + thumb, bw, y0 + track - thumbY - thumb, C_LINE);
}

int wrapText(const char* s, int maxW, char out[][96], int maxLines, FontId f ) {
    s = tr(s);
    useFont(f);
    int n = 0;
    char line[96] = "";
    const char* p = s;
    while (*p && n < maxLines) {
        const char* sp = strchr(p, ' ');
        int wl = sp ? (int)(sp - p) : (int)strlen(p);
        char cand[96];
        if (line[0]) snprintf(cand, sizeof(cand), "%s %.*s", line, wl, p);
        else snprintf(cand, sizeof(cand), "%.*s", wl, p);
        if (!line[0] || tft.textWidth(cand) <= maxW) {
            strlcpy(line, cand, sizeof(line));
            p += wl;
            while (*p == ' ') p++;
        } else {
            strlcpy(out[n++], line, 96);
            line[0] = '\0';
        }
    }
    if (line[0] && n < maxLines) strlcpy(out[n++], line, 96);
    if (*p && n > 0 && strlen(out[n - 1]) + 4 < 96) strcat(out[n - 1], "…");
    return n;
}

void plAdd(const char* t, uint16_t c, uint8_t h , FontId f ) {
    if (plCount >= PL_MAX) return;
    strlcpy(plines[plCount].t, t, sizeof(plines[0].t));
    plines[plCount].c = c;
    plines[plCount].h = h;
    plines[plCount].f = f;
    plCount++;
}

void plWrap(const char* s, uint16_t c, FontId f , int w , uint8_t h ) {
    char lines[8][96];
    int n = wrapText(s, w, lines, 8, f);
    for (int i = 0; i < n; i++) plAdd(lines[i], c, h, f);
}

int plHeight() {
    int h = 0;
    for (int i = 0; i < plCount; i++) h += plines[i].h;
    return h;
}

int plMaxScroll() {   // первая строка, с которой хвост целиком помещается в окно
    int h = 0, i = plCount;
    while (i > 0 && h + plines[i - 1].h <= sa.y1 - sa.y0) h += plines[--i].h;
    return i;
}

void drawScrollArea() {
    const int x = sa.x, y0 = sa.y0, y1 = sa.y1;
    int maxScroll = plMaxScroll();
    sa.scroll = constrain(sa.scroll, 0, maxScroll);
    const int bx = sa.right - 9;
    const int rowW = bx - 18 - x;            // строки — до колонки стрелок и полосы прокрутки

    // Каждая строка рисуется вместе с фоном поверх старой — без предварительного стирания
    int y = y0, i = sa.scroll;
    if (sa.center && maxScroll == 0) {
        int top = y0 + (y1 - y0 - plHeight()) / 2;
        if (top > y) tft.fillRect(x, y, rowW, top - y, sa.bg);
        y = top;
    }
    for (; i < plCount && y + plines[i].h <= y1; i++) {
        txtRow(plines[i].t, x, y, rowW, y, plines[i].h, plines[i].f, plines[i].c, sa.bg);
        y += plines[i].h;
    }
    if (y < y1) tft.fillRect(x, y, rowW, y1 - y, sa.bg);
    bool up = sa.scroll > 0, down = i < plCount;
    if (!up && !down) {                      // всё влезло — колонку стрелок очистить
        tft.fillRect(x + rowW, y0, sa.right - 3 - x - rowW, y1 - y0, sa.bg);
        return;
    }

    // полоса прокрутки и стрелки
    int total = 0, before = 0;
    for (int k = 0; k < plCount; k++) {
        total += plines[k].h;
        if (k < sa.scroll) before += plines[k].h;
    }
    const int track = y1 - y0;
    int thumb = max(14, track * track / total);
    int ty = y0 + (track - thumb) * before / max(1, total - track);
    drawScrollbar(bx, y0, track, 3, ty, thumb, sa.bg);
    txt("↑", bx - 4, y0, F_S, up ? C_ACCENT : C_LINE, sa.bg, TR_DATUM);
    txt("↓", bx - 4, y1 - 22, F_S, down ? C_ACCENT : C_LINE, sa.bg, TR_DATUM);
}

bool scrollTouch(int y) {
    if (y < sa.y0 - 6 || y >= sa.y1 + 4 || plMaxScroll() == 0) return false;
    int page = 0, h = 0;
    for (int i = sa.scroll; i < plCount && h + plines[i].h <= sa.y1 - sa.y0; i++) {
        h += plines[i].h;
        page++;
    }
    int step = max(1, page - 1);
    sa.scroll += (y < (sa.y0 + sa.y1) / 2) ? -step : step;
    drawScrollArea();
    return true;
}

