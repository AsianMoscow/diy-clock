#include "app/app.h"

CalState cal;

int getDaysInMonth(int month, int year) {
    if (month == 1) return ((year % 4 == 0 && year % 100 != 0) || (year % 400 == 0)) ? 29 : 28;
    if (month == 3 || month == 5 || month == 8 || month == 10) return 30;
    return 31;
}

int yearBlock(int y) { return YEAR_MIN + ((y - YEAR_MIN) / 12) * 12; }   // первый год плитки из 12

void todayYMD(int& y, int& m, int& d) {
    time_t now = time(nullptr);
    struct tm* t = localtime(&now);
    y = t->tm_year + 1900;
    m = t->tm_mon + 1;
    d = t->tm_mday;
}

long dayIndex(int y, int m, int d) {
    struct tm x = {};
    x.tm_year = y - 1900;
    x.tm_mon = m - 1;
    x.tm_mday = d;
    x.tm_hour = 12;
    return (long)(mktime(&x) / 86400);
}

int weekdayOf(int y, int m, int d) {   // 0 — воскресенье
    struct tm x = {};
    x.tm_year = y - 1900;
    x.tm_mon = m - 1;
    x.tm_mday = d;
    x.tm_hour = 12;
    mktime(&x);
    return x.tm_wday;
}

int firstCol(int y, int m) { return (weekdayOf(y, m, 1) + 6) % 7; }   // 0 — понедельник

void calendarToday() {
    int y, m, d;
    todayYMD(y, m, d);
    cal.view = CV_DAYS;
    cal.year = y;
    cal.month = m;
    cal.sel = d;
    sa.scroll = 0;
}

int holidayEntries(int y, int m, int d, HolidayEntry* out, int max) {
    const Holiday* hs[6];
    int n = holidaysOn(y, m, d, hs, 6), k = 0;
    bool used[6] = {};
    for (int i = 0; i < n && k < max; i++) {
        if (used[i]) continue;
        out[k] = {hs[i], hs[i]->country};
        for (int j = i + 1; j < n; j++) {
            if (!used[j] && hs[i]->kind == hs[j]->kind && !strcmp(hs[i]->name, hs[j]->name) &&
                !strcmp(hs[i]->about, hs[j]->about)) {
                out[k].countries |= hs[j]->country;
                used[j] = true;
            }
        }
        k++;
    }
    return k;
}

const char* countryName(uint8_t c) {
    return c == (HC_RU | HC_UA) ? "Россия и Украина" : (c == HC_RU ? "Россия" : "Украина");
}

void drawCalHeader() {
    calButton(CAL_X0, CAL_HDR_Y, CAL_BTN_W, CAL_HDR_H, "◀", C_BTN, C_TEXT, F_S);
    calButton(CAL_X0 + CAL_GW - CAL_BTN_W, CAL_HDR_Y, CAL_BTN_W, CAL_HDR_H, "▶", C_BTN, C_TEXT, F_S);
    char title[32];
    if (cal.view == CV_DAYS) snprintf(title, sizeof(title), "%s %d", monthsNom[cal.month - 1], cal.year);
    else if (cal.view == CV_MONTHS) snprintf(title, sizeof(title), "%d", cal.year);
    else snprintf(title, sizeof(title), "%d – %d", yearBlock(cal.year), min(yearBlock(cal.year) + 11, YEAR_MAX));
    // заголовок — тоже кнопка: дни → месяцы → годы → дни
    calButton(CAL_X0 + CAL_BTN_W + 4, CAL_HDR_Y, CAL_GW - 2 * CAL_BTN_W - 8, CAL_HDR_H, title, C_CARD, C_ACCENT, F_S);
}

void drawDaysGrid() {
    int ty, tm_, td;
    todayYMD(ty, tm_, td);

    for (int i = 0; i < 7; i++) {
        txt(calDays[i], CAL_X0 + i * CAL_COLW + CAL_COLW / 2, CAL_WD_Y, F_S, i >= 5 ? C_HOLIDAY : C_TEXT2,
            C_BG, TC_DATUM, 0, false);
    }
    tft.drawFastHLine(CAL_X0, CAL_GRID_Y - 6, CAL_GW, C_LINE);

    int col = firstCol(cal.year, cal.month), row = 0;
    int days = getDaysInMonth(cal.month - 1, cal.year);
    for (int d = 1; d <= days; d++) {
        int cx = CAL_X0 + col * CAL_COLW + CAL_COLW / 2;
        int y = CAL_GRID_Y + row * CAL_ROWH;
        int kind = holidayKindOn(cal.year, cal.month, d);
        bool hol = kind >= 0;
        uint16_t hc = kind == HK_PUBLIC ? C_HOLIDAY : C_OBS;
        bool today = (cal.year == ty && cal.month == tm_ && d == td);
        bool sel = (d == cal.sel);

        uint16_t fg = today ? C_BG : hol ? hc : (col >= 5 ? C_HOLIDAY : C_TEXT);
        uint16_t bg = today ? C_ACCENT : col >= 5 ? lerp565(C_CARD, C_HOLIDAY, 22) : C_CARD;
        tft.fillSmoothRoundRect(cx - 15, y + 1, 30, 30, 9, bg, C_BG);
        if (sel && !today) {                           // выбранная дата — рамка
            tft.drawRoundRect(cx - 16, y - 1, 32, 34, 8, C_ACCENT);
            tft.drawRoundRect(cx - 15, y, 30, 32, 7, C_ACCENT);
        }
        char ds[4];
        snprintf(ds, sizeof(ds), "%d", d);
        txt(ds, cx, y + 4, F_S, fg, bg, TC_DATUM, 0, false);
        if (hol) tft.fillCircle(cx, y + 35, 2, hc);   // точка под праздником

        if (++col > 6) {
            col = 0;
            row++;
        }
    }
}

void dayFrame(int d, uint16_t c) {
    int col = firstCol(cal.year, cal.month) + d - 1;
    int cx = CAL_X0 + (col % 7) * CAL_COLW + CAL_COLW / 2, y = CAL_GRID_Y + (col / 7) * CAL_ROWH;
    tft.drawRoundRect(cx - 16, y - 1, 32, 34, 8, c);
    tft.drawRoundRect(cx - 15, y, 30, 32, 7, c);
}

bool isToday(int y, int m, int d) {
    int ty, tm_, td;
    todayYMD(ty, tm_, td);
    return y == ty && m == tm_ && d == td;
}

void periodTile(int x, int y, const char* label, bool cur, bool shown) {
    uint16_t bg = cur ? C_ACCENT : C_CARD;
    tft.fillSmoothRoundRect(x + 3, y, MG_W - 6, MG_H, 12, bg, C_BG);
    if (shown && !cur)
        tft.drawSmoothRoundRect(x + 3, y, 12, 10, MG_W - 6, MG_H, C_ACCENT, C_BG);
    txt(label, x + MG_W / 2, y + 11, F_M, cur ? C_BG : C_TEXT, bg, TC_DATUM, 0, false);
}

void drawMonthsGrid() {
    int ty, tm_, td;
    todayYMD(ty, tm_, td);
    for (int i = 0; i < 12; i++) {
        int x = CAL_X0 + (i % 3) * MG_W, y = MG_Y + (i / 3) * (MG_H + 4);
        bool cur = (cal.year == ty && i + 1 == tm_);
        bool shown = (i + 1 == cal.month);
        periodTile(x, y, monthsShortNom[i], cur, shown);
    }
}

void drawYearsGrid() {
    int ty, tm_, td;
    todayYMD(ty, tm_, td);
    const int b = yearBlock(cal.year);
    for (int i = 0; i < 12 && b + i <= YEAR_MAX; i++) {
        int yr = b + i, x = CAL_X0 + (i % 3) * MG_W, y = MG_Y + (i / 3) * (MG_H + 4);
        bool cur = yr == ty, shown = yr == cal.year;
        char ys[6];
        snprintf(ys, sizeof(ys), "%d", yr);
        periodTile(x, y, ys, cur, shown);
    }
}

void drawCalcIcon() {
    const int x = CALC_X, y = CALC_Y, s = CALC_S;
    tft.fillRoundRect(x, y, s, s, 9, C_BTN);
    drawDetail(DI_DATE, x + s / 2, y + s / 2, C_ACCENT, C_BTN);
}

void ymdDiff(int y1, int m1, int d1, int y2, int m2, int d2, int& yy, int& mm, int& dd) {
    int months = (y2 - y1) * 12 + (m2 - m1);
    if (d2 < d1) months--;
    if (months < 0) months = 0;
    int ay = y1 + (m1 - 1 + months) / 12, am = (m1 - 1 + months) % 12 + 1;
    int ad = min(d1, getDaysInMonth(am - 1, ay));
    dd = (int)(dayIndex(y2, m2, d2) - dayIndex(ay, am, ad));
    yy = months / 12;
    mm = months % 12;
}

void appendPart(char* out, size_t n, int v, const char* one, const char* few, const char* many) {
    if (!v) return;
    char b[32];
    snprintf(b, sizeof(b), "%s%d %s", out[0] ? " " : "", v, plural(v, one, few, many));
    strlcat(out, b, n);
}

void drawCalcDialog() {
    int ty, tm_, td;
    todayYMD(ty, tm_, td);
    const long diff = dayIndex(cal.year, cal.month, cal.sel) - dayIndex(ty, tm_, td);
    const long n = labs(diff);
    const int cx = CC_X + CC_W / 2;

    tft.fillScreen(C_BG);
    panel(CC_X, CC_Y, CC_W, CC_H);
    drawDetail(DI_DATE, CC_X + 36, CC_Y + 38, C_ACCENT, C_CARD);

    char b[64];
    snprintf(b, sizeof(b), "%d %s %d", cal.sel, monthsGen[cal.month - 1], cal.year);
    txt(b, cx, CC_Y + 14, F_M, C_TEXT, C_CARD, TC_DATUM);
    txt(dayNames[weekdayOf(cal.year, cal.month, cal.sel)], cx, CC_Y + 48, F_S, C_TEXT2, C_CARD, TC_DATUM);
    tft.fillRoundRect(CC_X + 16, CC_Y + 78, CC_W - 32, 72, 12, C_BTN);

    if (diff == 0) {
        txt("Это сегодня", cx, CC_Y + 95, F_T, C_ACCENT, C_BTN, TC_DATUM);
    } else {
        txt(diff > 0 ? "Осталось" : "Прошло", cx, CC_Y + 82, F_S, C_TEXT2, C_BTN, TC_DATUM);
        snprintf(b, sizeof(b), "%ld %s", n, plural(n, "день", "дня", "дней"));
        txt(b, cx, CC_Y + 105, F_T, C_ACCENT, C_BTN, TC_DATUM);

        // те же дни по-человечески: годы, месяцы, дни
        int yy, mm, dd;
        if (diff > 0) ymdDiff(ty, tm_, td, cal.year, cal.month, cal.sel, yy, mm, dd);
        else ymdDiff(cal.year, cal.month, cal.sel, ty, tm_, td, yy, mm, dd);
        int line = CC_Y + 154;
        if (yy || mm) {
            char p[64] = "";
            appendPart(p, sizeof(p), yy, "год", "года", "лет");
            appendPart(p, sizeof(p), mm, "месяц", "месяца", "месяцев");
            appendPart(p, sizeof(p), dd, "день", "дня", "дней");
            txt(p, cx, line, F_S, C_TEXT, C_CARD, TC_DATUM);
            line += 24;
        }
        if (n >= 7) {
            char p[64] = "";
            appendPart(p, sizeof(p), (int)(n / 7), "неделя", "недели", "недель");
            if (n % 7) {
                strlcat(p, tr(" и"), sizeof(p));
                appendPart(p, sizeof(p), (int)(n % 7), "день", "дня", "дней");
            }
            txt(p, cx, line, F_S, C_TEXT, C_CARD, TC_DATUM);
            line += 24;
        }
        // будние дни (пн–пт) после начальной даты до конечной включительно
        int sy = diff > 0 ? ty : cal.year, sm = diff > 0 ? tm_ : cal.month, sd = diff > 0 ? td : cal.sel;
        int w0 = weekdayOf(sy, sm, sd);
        long work = n / 7 * 5;
        for (int r = 1; r <= n % 7; r++) {
            int wd = (w0 + r) % 7;
            if (wd != 0 && wd != 6) work++;
        }
        snprintf(b, sizeof(b), tr("будних %ld, выходных %ld"), work, n - work);
        txt(b, cx, line, F_S, C_TEXT2, C_CARD, TC_DATUM);
    }
    txt("коснитесь, чтобы закрыть", cx, CC_Y + CC_H - 28, F_S, C_DIM, C_CARD, TC_DATUM);
}

void drawDayDetails(bool partial ) {
    const int x = PNL_X + PNL_PAD;
    int ty, tm_, td;
    todayYMD(ty, tm_, td);

    char dn[4];
    snprintf(dn, sizeof(dn), "%d", cal.sel);
    txt(dn, x, PNL_Y + 10, F_T, C_ACCENT, C_CARD, TL_DATUM, 40);
    char year[8];
    snprintf(year, sizeof(year), "%d", cal.year);
    txt(monthsGen[cal.month - 1], x + 42, PNL_Y + 6, F_S, C_TEXT, C_CARD, TL_DATUM, CALC_X - x - 42);
    txt(year, x + 42, PNL_Y + 29, F_S, C_TEXT2, C_CARD, TL_DATUM, CALC_X - x - 42);
    txt(dayNames[weekdayOf(cal.year, cal.month, cal.sel)], x, PNL_Y + 52, F_S, C_TEXT, C_CARD,
        TL_DATUM, PNL_IN);

    long diff = dayIndex(cal.year, cal.month, cal.sel) - dayIndex(ty, tm_, td);
    char rel[48];
    if (diff == 0) strcpy(rel, "сегодня");
    else if (diff == 1) strcpy(rel, "завтра");
    else if (diff == -1) strcpy(rel, "вчера");
    else if (diff > 0) snprintf(rel, sizeof(rel), tr("через %ld %s"), diff, plural(diff, "день", "дня", "дней"));
    else snprintf(rel, sizeof(rel), tr("%ld %s назад"), -diff, plural(-diff, "день", "дня", "дней"));
    txt(rel, x, PNL_Y + 75, F_S, diff == 0 ? C_ACCENT : C_TEXT2, C_CARD, TL_DATUM, PNL_IN);
    if (!partial) {
        drawCalcIcon();
        tft.drawFastHLine(x, PNL_Y + 101, PNL_IN, C_LINE);
    }

    HolidayEntry e[4];
    int n = holidayEntries(cal.year, cal.month, cal.sel, e, 4);
    plCount = 0;
    if (!n) plAdd("Праздников нет", C_DIM);
    for (int i = 0; i < n; i++) {
        if (i) plAdd("", C_CARD, 10);                       // отступ между праздниками
        plAdd(countryName(e[i].countries), e[i].h->kind == HK_PUBLIC ? C_HOLIDAY : C_OBS);
        plWrap(e[i].h->name, C_TEXT);
        plWrap(e[i].h->about, C_TEXT2);
    }
    sa.x = PNL_X + PNL_PAD;
    sa.right = PNL_X + PNL_W;
    sa.bg = C_CARD;
    sa.center = false;
    sa.y0 = PNL_HOL_Y;
    sa.y1 = PNL_FACTS_Y - 6;
    sa.scroll = partial ? 0 : sa.scroll;
    drawScrollArea();
    if (!partial) calButton(x, PNL_FACTS_Y, PNL_IN, PNL_BTN_H, "Факты дня  →", C_BTN, C_ACCENT, F_S);
}

void drawMonthHolidays() {
    const int x = PNL_X + PNL_PAD;
    txt("Праздники", x, PNL_Y + 10, F_T, C_TEXT, C_CARD);
    char sub[40];
    snprintf(sub, sizeof(sub), "%s %d", monthsNom[cal.month - 1], cal.year);
    txt(sub, x, PNL_Y + 50, F_S, C_TEXT2, C_CARD);
    tft.drawFastHLine(x, PNL_Y + 80, PNL_IN, C_LINE);

    plCount = 0;
    int days = getDaysInMonth(cal.month - 1, cal.year);
    for (int d = 1; d <= days; d++) {
        HolidayEntry e[4];
        int n = holidayEntries(cal.year, cal.month, d, e, 4);
        for (int i = 0; i < n; i++) {
            if (plCount) plAdd("", C_CARD, 8);
            char head[64];
            snprintf(head, sizeof(head), "%d %s · %s", d, monthsShort[cal.month - 1],
                     e[i].countries == (HC_RU | HC_UA) ? "РФ и Украина" : countryName(e[i].countries));
            plWrap(head, e[i].h->kind == HK_PUBLIC ? C_HOLIDAY : C_OBS);
            plWrap(e[i].h->name, C_TEXT);
        }
    }
    if (!plCount) plAdd("в этом месяце нет", C_DIM);
    sa.x = PNL_X + PNL_PAD;
    sa.right = PNL_X + PNL_W;
    sa.bg = C_CARD;
    sa.center = false;
    sa.y0 = PNL_Y + 90;
    sa.y1 = PNL_BTN_Y - 6;
    drawScrollArea();
}

void drawCalPanel() {
    panel(PNL_X, PNL_Y, PNL_W, PNL_H);
    if (cal.view != CV_DAYS) {
        const bool months = cal.view == CV_MONTHS;
        const int mid = PNL_X + PNL_W / 2;
        drawDetail(DI_DATE, mid, 54, C_ACCENT, C_CARD);
        txt("Выберите", mid, 82, F_M, C_TEXT, C_CARD, TC_DATUM);
        txt(months ? "месяц" : "год", mid, 114, F_T, C_ACCENT, C_CARD, TC_DATUM);
        txt(months ? "Нажмите на год" : "Стрелки листают", mid, 178, F_S, C_TEXT2, C_CARD, TC_DATUM);
        txt(months ? "для выбора года" : "по 12 лет", mid, 202, F_S, C_TEXT2, C_CARD, TC_DATUM);
    } else if (cal.sel) {
        drawDayDetails();
    } else {
        drawMonthHolidays();
    }
    const int bw = (PNL_IN - 8) / 2;
    calButton(PNL_X + PNL_PAD, PNL_BTN_Y, bw, PNL_BTN_H, "Сегодня", C_BTN, C_TEXT, F_S);
    calButton(PNL_X + PNL_PAD + bw + 8, PNL_BTN_Y, bw, PNL_BTN_H, "Закрыть", C_ACCENT, C_BG, F_S);
}

void drawCalendar(struct tm* t, bool full) {
    if (!full && t->tm_mday == cal.drawnDay) return;   // сама по себе — только в полночь
    cal.drawnDay = t->tm_mday;
    tft.fillScreen(C_BG);
    drawCalHeader();
    if (cal.view == CV_DAYS) drawDaysGrid();
    else if (cal.view == CV_MONTHS) drawMonthsGrid();
    else drawYearsGrid();
    drawCalPanel();
    if (cal.calc) drawCalcDialog();
}

void openCalendar() {
    calOpen = true;
    cal.calc = false;
    calendarToday();
    drawCurrent(true);
}

void closeCalendar() {
    calOpen = false;
    cal.calc = false;
    current = homeScreen();
    drawCurrent(true);
}

void calShift(int months) {
    int m = cal.year * 12 + (cal.month - 1) + months;
    if (m / 12 < YEAR_MIN || m / 12 > YEAR_MAX) return;
    cal.year = m / 12;
    cal.month = m % 12 + 1;
    int ty, tm_, td;
    todayYMD(ty, tm_, td);
    cal.sel = (cal.year == ty && cal.month == tm_) ? td : 0;   // в текущем месяце — сегодня
    sa.scroll = 0;
}

int periodIndex(int x, int y) {
    x -= CAL_X0;
    y -= MG_Y;
    if (x < 0 || x >= 3 * MG_W || y < 0 || y >= 4 * (MG_H + 4)) return -1;
    if (x % MG_W < 3 || x % MG_W >= MG_W - 3 || y % (MG_H + 4) >= MG_H) return -1;
    int i = y / (MG_H + 4) * 3 + x / MG_W;
    return cal.view == CV_YEARS && yearBlock(cal.year) + i > YEAR_MAX ? -1 : i;
}

void calendarTouch(int x, int y) {
    if (cal.calc) {                       // калькулятор дат: любое касание закрывает
        cal.calc = false;
        drawCurrent(true);
        return;
    }
    // Кнопки панели
    if (x >= PNL_X) {
        bool day = cal.view == CV_DAYS && cal.sel;
        if (day && x >= CALC_X - 8 && y < CALC_Y + CALC_S + 8) {
            cal.calc = true;              // пиктограмма калькулятора — сколько дней до даты
            drawCalcDialog();
            return;
        }
        if (day && ((y >= PNL_FACTS_Y - 4 && y < PNL_FACTS_Y + PNL_BTN_H + 2) || y < PNL_Y + 101)) {
            return openDayView();         // кнопка «Факты дня» или шапка с датой — на весь экран
        }
        if (cal.view == CV_DAYS && scrollTouch(y)) return;
        if (y >= PNL_BTN_Y - 4 && y < PNL_BTN_Y + PNL_BTN_H + 4) {
            if (x < PNL_X + PNL_W / 2) calendarToday();
            else return closeCalendar();
            drawCurrent(true);
        }
        return;
    }
    // Шапка: ◀ заголовок ▶
    if (y < CAL_HDR_Y + CAL_HDR_H + 6) {
        int step = cal.view == CV_DAYS ? 1 : (cal.view == CV_MONTHS ? 12 : 144);
        if (x < CAL_X0 + CAL_BTN_W + 4) calShift(-step);
        else if (x > CAL_X0 + CAL_GW - CAL_BTN_W - 4) calShift(step);
        else cal.view = cal.view == CV_DAYS ? CV_MONTHS : (cal.view == CV_MONTHS ? CV_YEARS : CV_DAYS);
        drawCurrent(true);
        return;
    }
    if (cal.view != CV_DAYS) {
        int i = periodIndex(x, y);
        if (i < 0) return;
        if (cal.view == CV_YEARS) {
            cal.year = yearBlock(cal.year) + i;
            cal.view = CV_MONTHS;
        } else {
            cal.month = i + 1;
            cal.view = CV_DAYS;
            calShift(0);
        }
        drawCurrent(true);
        return;
    }
    // Выбор дня
    if (y >= CAL_GRID_Y && x >= CAL_X0 && x < CAL_X0 + CAL_GW) {
        int col = (x - CAL_X0) / CAL_COLW, row = (y - CAL_GRID_Y) / CAL_ROWH;
        int d = row * 7 + col - firstCol(cal.year, cal.month) + 1;
        if (row < 6 && d >= 1 && d <= getDaysInMonth(cal.month - 1, cal.year) && d != cal.sel) {
            int old = cal.sel;
            cal.sel = d;
            sa.scroll = 0;
            if (!old) return drawCurrent(true);           // панель была со списком месяца — целиком
            // Только рамка и тексты панели: сетка и кнопки остаются на месте
            if (!isToday(cal.year, cal.month, old)) dayFrame(old, C_BG);
            if (!isToday(cal.year, cal.month, d)) dayFrame(d, C_ACCENT);
            drawDayDetails(true);
        }
    }
}

