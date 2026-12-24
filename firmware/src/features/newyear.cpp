#include "app/app.h"
extern const NyOrnament NY_ORN[11];
extern const uint16_t NY_COLORS[6];
extern const NyFlake NY_FLAKES[13];
extern const Gift GIFTS[4];
extern const uint16_t FW_COLORS[7];

SegDigit fsDigs[6];

Snow snow[SNOW_N];

Rocket rockets[FW_ROCKETS];

Spark sparks[FW_SPARKS];

SegDigit nyDigs[4];

uint16_t nyBg(int y) { return lerp565(NY_TOP, NY_BOTTOM, constrain(y, 0, H - 1) * 256 / (H - 1)); }

void nyRect(int x, int y, int w, int h) {   // восстановить фон-градиент в прямоугольнике
    for (int yy = y; yy < y + h; yy++) tft.drawFastHLine(x, yy, w, nyBg(yy));
}

void nyText(const char* s, int x, int y, FontId f, uint16_t c, uint8_t datum ) {
    useFont(f);
    txt(s, x, y, f, c, nyBg(y + tft.fontHeight() / 2), datum, 0, false);
}

void drawStar(int cx, int cy, int ro, int ri, uint16_t c) {
    float px[10], py[10];
    for (int i = 0; i < 10; i++) {
        float a = -PI / 2 + i * PI / 5;
        int r = (i % 2) ? ri : ro;
        px[i] = cx + cosf(a) * r;
        py[i] = cy + sinf(a) * r;
    }
    for (int i = 0; i < 10; i++) {
        int j = (i + 1) % 10;
        tft.fillTriangle(cx, cy, px[i], py[i], px[j], py[j], c);
    }
}

void drawFlake(const NyFlake& f, uint16_t c) {
    tft.drawLine(f.x - f.s, f.y, f.x + f.s, f.y, c);
    tft.drawLine(f.x, f.y - f.s, f.x, f.y + f.s, c);
    tft.drawLine(f.x - f.s * 2 / 3, f.y - f.s * 2 / 3, f.x + f.s * 2 / 3, f.y + f.s * 2 / 3, c);
    tft.drawLine(f.x - f.s * 2 / 3, f.y + f.s * 2 / 3, f.x + f.s * 2 / 3, f.y - f.s * 2 / 3, c);
}

void drawTree() {
    const uint16_t dark = RGB(18, 100, 48), light = RGB(40, 150, 70);
    struct Tier { int apex, base, hw; } tiers[] = {{46, 112, 42}, {80, 176, 62}, {126, 244, 84}};
    tft.fillEllipse(NY_TREE_X, 288, 96, 16, NY_SNOW);                  // сугроб
    tft.fillRect(NY_TREE_X - 10, 238, 20, 40, RGB(110, 70, 30));        // ствол
    for (auto& t : tiers) {
        tft.fillTriangle(NY_TREE_X, t.apex, NY_TREE_X - t.hw, t.base, NY_TREE_X + t.hw, t.base, dark);
        tft.fillTriangle(NY_TREE_X, t.apex + 6, NY_TREE_X - t.hw / 3, t.base - 4, NY_TREE_X + t.hw - 8, t.base - 4, light);
    }
    drawStar(NY_TREE_X, 36, 15, 6, NY_GOLD);
}

void nyCountdown(time_t now, long& days, long& secs, int& year, float& progress, bool& celebrate) {
    struct tm t = *localtime(&now);
    year = t.tm_year + 1900 + 1;
    celebrate = (t.tm_mon == 0 && t.tm_mday == 1);
    struct tm a = {}, b = {};
    a.tm_year = t.tm_year;
    a.tm_mday = 1;
    b.tm_year = t.tm_year + 1;
    b.tm_mday = 1;
    a.tm_isdst = b.tm_isdst = -1;
    time_t start = mktime(&a), target = mktime(&b);
    long diff = (long)(target - now);
    days = diff / 86400;
    secs = diff % 86400;
    progress = (float)(now - start) / (float)(target - start);
}

int festiveMode() {          // 0 — обычный отсчёт, 1 — «31 декабря», 2 — «1 января»
#if HOLIDAY_DEBUG
    if (holidayDbg) return holidayDbg >= DEC_COUNT ? holidayDbg - DEC_COUNT + 1 : 0;
#endif
#if NY_FESTIVE_TEST
    return NY_FESTIVE_TEST;
#else
    time_t now = time(nullptr);
    struct tm t = *localtime(&now);
    if (t.tm_mon == 11 && t.tm_mday == 31) return 1;
    if (t.tm_mon == 0 && t.tm_mday == 1) return 2;
    return 0;
#endif
}

bool festiveFree(int x, int y) {
    if (x < 0 || x >= W || y < 0 || y >= H) return false;
    if (x < FS_TEXT_X1 && y >= FS_TEXT_Y) return false;                 // текст и отсчёт
    if (y >= 300) return false;                                         // точки навигации
    if (x >= MENU_BTN_X - 4 && x <= MENU_BTN_X + MENU_BTN_W + 4 && y >= MENU_BTN_Y - 4) return false;   // кнопка меню
    // ёлка: три яруса-треугольника и звезда
    struct Tier { int apex, base, hw; } tiers[] = {{46, 112, 42}, {80, 176, 62}, {126, 244, 84}};
    for (auto& t : tiers)
        if (y >= t.apex && y <= t.base && abs(x - NY_TREE_X) <= t.hw * (y - t.apex) / (t.base - t.apex) + 2) return false;
    if (abs(x - NY_TREE_X) <= 18 && y >= 18 && y <= 54) return false;  // звезда
    if (abs(x - NY_TREE_X) <= 12 && y >= 236) return false;            // ствол
    long dx = x - NY_TREE_X, dy = y - 288;                              // сугроб
    if (dx * dx * 18 * 18 + dy * dy * 98 * 98 <= 98L * 98 * 18 * 18) return false;
    for (const auto& g : GIFTS)
        if (x >= g.x - 4 && x <= g.x + g.w + 4 && y >= GIFT_Y - g.h - 10 && y <= GIFT_Y) return false;
    return true;
}

void drawGift(const Gift& g) {
    int y = GIFT_Y - g.h;
    tft.fillRoundRect(g.x, y, g.w, g.h, 3, g.box);
    tft.fillRect(g.x + g.w / 2 - 2, y, 4, g.h, g.ribbon);              // лента вертикально
    tft.fillRect(g.x, y + g.h / 2 - 2, g.w, 4, g.ribbon);              // и горизонтально
    tft.fillTriangle(g.x + g.w / 2, y, g.x + g.w / 2 - 8, y - 7, g.x + g.w / 2 - 6, y + 1, g.ribbon);   // бант
    tft.fillTriangle(g.x + g.w / 2, y, g.x + g.w / 2 + 8, y - 7, g.x + g.w / 2 + 6, y + 1, g.ribbon);
    tft.fillCircle(g.x + g.w / 2, y, 2, g.ribbon);
}

void dotErase(int x, int y, int s) {
    for (int yy = y; yy < y + s; yy++)
        for (int xx = x; xx < x + s; xx++)
            if (festiveFree(xx, yy)) tft.drawPixel(xx, yy, nyBg(yy));
}

void dotDraw(int x, int y, int s, uint16_t c) {
    for (int yy = y; yy < y + s; yy++)
        for (int xx = x; xx < x + s; xx++)
            if (festiveFree(xx, yy)) tft.drawPixel(xx, yy, c);
}

void launchRocket(Rocket& r) {
    r.x = random(40, 280);
    r.y = FS_TEXT_Y - 4;
    r.vy = -(2.6f + random(0, 100) / 100.0f);
    r.burstY = random(36, 96);
    r.col = FW_COLORS[random(7)];
    r.px = r.py = -1;
    r.on = true;
}

void burst(const Rocket& r) {
    int n = 0;
    uint16_t col2 = FW_COLORS[random(7)];   // второй цвет — пёстрый салют
    for (auto& s : sparks) {
        if (s.on) continue;
        float a = random(0, 628) / 100.0f, v = 1.3f + random(0, 190) / 100.0f;
        s.x = r.x;
        s.y = r.y;
        s.vx = cosf(a) * v;
        s.vy = sinf(a) * v;
        s.max = s.life = 30 + random(0, 18);
        s.col = (n % 3) ? r.col : col2;
        s.px = s.py = -1;
        s.on = true;
        if (++n >= 32) break;
    }
}

void festiveInitParticles() {
    for (auto& s : sparks) s.on = false;
    for (auto& r : rockets) r.on = false;
    for (auto& f : snow) {
        f.x = random(0, W);
        f.y = random(0, H);
        f.vy = 0.4f + random(0, 70) / 100.0f;
        f.drift = random(-30, 31) / 100.0f;
        f.s = random(0, 3) ? 2 : 3;
        f.px = f.py = -1;
    }
}

void festiveFrame() {
    static unsigned long nextRocket = 0;
    // ракеты: взлетают со следом и взрываются на своей высоте
    if (millis() >= nextRocket) {
        for (auto& r : rockets)
            if (!r.on) {
                launchRocket(r);
                break;
            }
        nextRocket = millis() + random(400, 1100);
    }
    for (auto& r : rockets) {
        if (!r.on) continue;
        if (r.px >= 0) dotErase(r.px, r.py, 2);
        r.y += r.vy;
        if (r.y <= r.burstY) {
            r.on = false;
            burst(r);
            continue;
        }
        r.px = (int)r.x;
        r.py = (int)r.y;
        dotDraw(r.px, r.py, 2, RGB(255, 230, 180));
    }
    // искры: летят, тормозят, падают и гаснут к цвету неба
    for (auto& s : sparks) {
        if (!s.on) continue;
        if (s.px >= 0) dotErase(s.px, s.py, s.sz);
        if (!s.life--) {
            s.on = false;
            continue;
        }
        s.vx *= 0.97f;
        s.vy = s.vy * 0.97f + 0.05f;
        s.x += s.vx;
        s.y += s.vy;
        s.px = (int)s.x;
        s.py = (int)s.y;
        int k = s.life * 256 / s.max;
        s.sz = k > 150 ? 3 : 2;                      // свежие искры крупнее
        uint16_t c = lerp565(nyBg(s.py), (k > 200 && random(3) == 0) ? 0xFFFF : s.col, k);   // искорки мерцают
        dotDraw(s.px, s.py, s.sz, c);
    }
    // снег: падает с покачиванием, за текстом и ёлкой «прячется»
    for (auto& f : snow) {
        if (f.px >= 0) dotErase(f.px, f.py, f.s);
        f.y += f.vy;
        f.x += f.drift + sinf((f.y + f.x) * 0.05f) * 0.3f;
        if (f.y >= H || f.x < 0 || f.x >= W) {
            f.y = 0;
            f.x = random(0, W);
        }
        f.px = (int)f.x;
        f.py = (int)f.y;
        dotDraw(f.px, f.py, f.s, NY_SNOW);
    }
}

void festiveDigits(const char* s, int x, int y, int w, int h, int t, int gap, bool full) {
    int n = strlen(s);
    uint16_t off = lerp565(nyBg(y + h / 2), NY_GOLD, 36);
    for (int i = 0, d = 0; i < n && d < 6; i++) {
        if (s[i] == ':') {
            if (full) {
                tft.fillRect(x, y + h * 3 / 10 - t / 2, t, t, NY_GOLD);
                tft.fillRect(x, y + h * 7 / 10 - t / 2, t, t, NY_GOLD);
            }
            x += t + gap;
            continue;
        }
        SegDigit& g = fsDigs[d++];
        uint8_t m = SEG_MASK[s[i] - '0'];
        if (full) {
            g.x = x;
            g.y = y;
            g.w = w;
            g.h = h;
            g.t = t;
            g.stagger = 25;
            g.dur = 110;
            g.on = NY_GOLD;
            g.off = off;
            segDrawAll(g, m);
        } else {
            segSet(g, m);
        }
        segUpdate(g);
        x += w + gap;
    }
}

void drawFestive(bool full) {
    static unsigned long lastFrame = 0, lastTwinkle = 0;
    static int shownMode = -1;
    int mode = festiveMode();
    time_t now = time(nullptr);
    struct tm t = *localtime(&now);
    int year = t.tm_year + 1900 + (mode == 1 ? 1 : 0);
#if NY_FESTIVE_TEST == 2
    year = t.tm_year + 1900 + 1;                // в тесте «1 января» — показать наступающий год
#endif

    if (full || mode != shownMode) {
        shownMode = mode;
        nyRect(0, 0, W, H);
        drawTree();
        for (const auto& g : GIFTS) drawGift(g);
        drawBottomBar();
        festiveInitParticles();
#if HOLIDAY_DEBUG
        drawDebugButton();
        {
            char dl[48];
            snprintf(dl, sizeof(dl), "%d/%d: %s", holidayDbg, HDBG_COUNT - 1, decorName(holidayDbg));
            nyText(dl, DBG_BTN_X + DBG_BTN_W + 8, 286, F_S, NY_TEXT2);
        }
#endif
        if (mode == 1) {
            nyText("Сегодня", 16, FS_TEXT_Y + 4, F_M, NY_TEXT2);
            nyText("Новый год!", 16, FS_TEXT_Y + 30, F_T, NY_GOLD);
        } else {
            nyText("С Новым годом!", 16, FS_TEXT_Y + 4, F_T, NY_GOLD);
            nyText("Счастья, тепла и удачи!", 16, 262, F_S, NY_TEXT);
        }
        lastFrame = 0;
    }

    // отсчёт до полуночи (31-го) или номер года (1-го) — золотыми сегментами
    if (mode == 1) {
        long left = 86400L - (t.tm_hour * 3600L + t.tm_min * 60L + t.tm_sec);
        if (left >= 86400L) left = 0;
        char hms[12];
        snprintf(hms, sizeof(hms), "%02ld:%02ld:%02ld", left / 3600, (left / 60) % 60, left % 60);
        festiveDigits(hms, 16, 214, 30, 56, 7, 6, full || lastFrame == 0);
    } else {
        char y[8];
        snprintf(y, sizeof(y), "%d", year);
        festiveDigits(y, 16, 184, 44, 70, 9, 12, full || lastFrame == 0);
    }

    // анимация салюта и снега ~33 кадра в секунду
    if (millis() - lastFrame >= 30) {
        lastFrame = millis();
        festiveFrame();
    }
    // гирлянда на ёлке и звезда
    if (full || millis() - lastTwinkle > 450) {
        lastTwinkle = millis();
        for (const auto& o : NY_ORN) {
            if (!full && random(3)) continue;
            tft.fillCircle(o.x, o.y, o.r, NY_COLORS[random(6)]);
        }
        drawStar(NY_TREE_X, 36, 15, 6, random(2) ? NY_GOLD : RGB(255, 240, 160));
    }
}

Screen homeScreen() {
#if NY_FESTIVE_AUTO
    if (festiveMode()) return S_NEWYEAR;
#endif
    return S_CLOCK;
}

void drawNewYear(bool full) {
    if (festiveMode()) return drawFestive(full);
    static unsigned long lastSec = 0, lastTwinkle = 0;
    static long shownDays = -1;
    static bool shownCelebrate = false;

    time_t now = time(nullptr);
    long days, secs;
    int year;
    float progress;
    bool celebrate;
    nyCountdown(now, days, secs, year, progress, celebrate);

    char num[8];
    if (celebrate) snprintf(num, sizeof(num), "%d", year - 1);
    else snprintf(num, sizeof(num), "%ld", days);
    int nd = strlen(num);

    // полностью перерисовываем при входе и раз в сутки (новое число дней, подпись, прогресс года)
    if (full || celebrate != shownCelebrate || days != shownDays) {
        shownCelebrate = celebrate;
        nyRect(0, 0, W, H);
        drawTree();
        for (const auto& f : NY_FLAKES) drawFlake(f, NY_SNOW);
        drawBottomBar();

        nyText(celebrate ? "С Новым годом!" : "До Нового года", 24, 12, F_T, celebrate ? NY_GOLD : NY_TEXT);
        uint16_t off = lerp565(nyBg(100), NY_GOLD, 40);
        for (int i = 0; i < nd; i++) {
            SegDigit& d = nyDigs[i];
            d.x = 24 + i * 68;
            d.y = 54;
            d.w = DIG_W;
            d.h = DIG_H;
            d.t = DIG_T;
            d.stagger = 35;
            d.dur = 140;
            d.on = NY_GOLD;
            d.off = off;
            segDrawAll(d, SEG_MASK[num[i] - '0']);
        }
        if (celebrate) {
            nyText("Счастья, тепла и удачи!", 24, 172, F_M, NY_TEXT);
        } else {
            nyText(plural(days, "день", "дня", "дней"), 24 + nd * 68, 54 + DIG_H - 33, F_M, NY_GOLD);
            nyText("и ещё", 24, 166, F_S, RGB(200, 200, 230));
        }
        // прогресс года
        char pr[48];
        snprintf(pr, sizeof(pr), tr("%d год прошёл на %d%%"), year - 1, (int)(progress * 100));
        nyText(celebrate ? "Новый год наступил!" : pr, 24, 236, F_S, RGB(200, 200, 230));
        const int bw = 260;
        tft.fillRoundRect(24, 262, bw, 12, 6, lerp565(nyBg(268), NY_TEXT, 50));
        int fw = max(12, (int)(bw * (celebrate ? 1.0f : progress)));
        for (int x = 0; x < fw; x++) {   // полоса: золото -> красный
            uint16_t c = lerp565(NY_GOLD, RGB(255, 70, 90), x * 256 / bw);
            tft.drawFastVLine(24 + x, 263, 10, c);
        }
        tft.drawRoundRect(24, 262, bw, 12, 6, nyBg(268));   // скруглить края
        shownDays = days;
        lastSec = 0;
    }

    // Обратный отсчёт часов, минут и секунд
    if (!celebrate && millis() - lastSec >= 250) {
        static long shownSecs = -1;
        if (secs != shownSecs || lastSec == 0) {
            shownSecs = secs;
            char hms[16];
            snprintf(hms, sizeof(hms), "%02ld:%02ld:%02ld", secs / 3600, (secs / 60) % 60, secs % 60);
            nyRect(20, 186, 220, 40);
            nyText(hms, 24, 186, F_T, NY_TEXT);
        }
        lastSec = millis();
    }


    // Мерцание игрушек и снежинок
    if (full || millis() - lastTwinkle > 450) {
        lastTwinkle = millis();
        for (const auto& o : NY_ORN) {
            if (!full && random(3)) continue;
            uint16_t c = NY_COLORS[random(6)];
            tft.fillCircle(o.x, o.y, o.r, c);
        }
        for (const auto& f : NY_FLAKES) {
            if (random(4)) continue;
            drawFlake(f, random(2) ? NY_SNOW : lerp565(nyBg(f.y), NY_SNOW, 110));
        }
        // звезда переливается
        drawStar(NY_TREE_X, 36, 15, 6, random(2) ? NY_GOLD : RGB(255, 240, 160));
    }
}



const NyOrnament NY_ORN[11] = {
    {378, 96, 4}, {402, 104, 4}, {364, 146, 5}, {392, 154, 4}, {416, 160, 5},
    {350, 200, 5}, {378, 212, 4}, {404, 206, 5}, {430, 222, 4}, {362, 232, 4}, {398, 236, 5},
};


const uint16_t NY_COLORS[6] = {RGB(255, 70, 70), RGB(255, 200, 60), RGB(80, 170, 255),
                              RGB(255, 120, 200), RGB(250, 250, 250), RGB(120, 255, 140)};


const NyFlake NY_FLAKES[13] = {
    {290, 22, 4}, {290, 70, 3}, {312, 30, 5}, {462, 34, 4}, {458, 120, 3}, {320, 150, 4},
    {270, 180, 3}, {292, 210, 4}, {250, 226, 3}, {470, 250, 4}, {300, 270, 3}, {20, 296, 3}, {150, 300, 4},
};


const Gift GIFTS[4] = {
    {318, 34, 28, RGB(220, 40, 60), RGB(255, 210, 80)},
    {356, 24, 20, RGB(60, 140, 255), RGB(255, 255, 255)},
    {414, 30, 34, RGB(150, 70, 220), RGB(120, 255, 160)},
    {450, 22, 18, RGB(255, 170, 40), RGB(220, 40, 60)},
};


const uint16_t FW_COLORS[7] = {RGB(255, 80, 80), RGB(255, 210, 70), RGB(90, 200, 255), RGB(255, 120, 230),
                              RGB(130, 255, 150), RGB(255, 255, 255), RGB(255, 150, 60)};
