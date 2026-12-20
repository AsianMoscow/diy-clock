#include "app/app.h"

CalcState clc;

void calcFmt(double v, char* out, size_t n) {
    if (fabs(v) >= 1e12 || (v != 0 && fabs(v) < 1e-9)) snprintf(out, n, "%.6g", v);
    else {
        snprintf(out, n, "%.10f", v);
        char* dot = strchr(out, '.');                  // убрать хвостовые нули
        if (dot) {
            char* e = out + strlen(out) - 1;
            while (e > dot && *e == '0') *e-- = '\0';
            if (e == dot) *e = '\0';
        }
    }
    for (char* p = out; *p; p++) if (*p == '.') *p = ',';
    if (!strcmp(out, "-0")) strlcpy(out, "0", n);
}

double calcEntryVal() {
    char b[20];
    strlcpy(b, clc.entry, sizeof(b));
    for (char* p = b; *p; p++) if (*p == ',') *p = '.';
    return atof(b);
}

const char* calcOpText(char op) {
    switch (op) { case '+': return "+"; case '-': return "−"; case '*': return "·"; case '/': return ":"; }
    return "";
}

void drawCalcDisplay() {
    const char* shown = clc.err ? "Ошибка" : clc.entry;
    char b[24];
    strlcpy(b, shown, sizeof(b));
    if (!clc.err && b[0] == '-') {                     // настоящий минус вместо дефиса
        char t[24];
        snprintf(t, sizeof(t), "−%s", b + 1);
        strlcpy(b, t, sizeof(b));
    }
    txt(clc.expr, W - 28, CALC_DISP_Y + 4, F_S, C_TEXT2, C_CARD, TR_DATUM, W - 56);
    useFont(F_T);
    FontId f = tft.textWidth(b) > W - 56 ? F_M : F_T;
    txt(b, W - 28, CALC_DISP_Y + 26, f, clc.err ? C_BAD : C_TEXT, C_CARD, TR_DATUM, W - 56);
}

void drawCalcKey(int i, bool pressed) {
    int r = i / CALC_COLS, c = i % CALC_COLS;
    const char* k = CALC_KEYS[r][c];
    bool opk = c >= 3, eq = !strcmp(k, "=");
    uint16_t bg = eq ? C_ACCENT : (opk ? C_BTN : C_CARD);
    calButton(CALC_GX + c * (CALC_BW + CALC_GAP), CALC_GY + r * (CALC_BH + CALC_GAP), CALC_BW, CALC_BH, k,
              pressed ? lerp565(bg, C_TEXT, 80) : bg,
              eq ? C_BG : (c == 4 && r < 2 ? C_BAD : opk ? C_ACCENT : C_TEXT), F_M);
}

void drawCalc(bool full) {
    if (!full) return;
    drawChrome();
    panel(CALC_GX, CALC_DISP_Y - 4, W - 2 * CALC_GX, CALC_DISP_H + 8);
    for (int i = 0; i < CALC_ROWS * CALC_COLS; i++) drawCalcKey(i, false);
    drawCalcDisplay();
}

void calcApply() {                                     // acc (op) entry
    double v = calcEntryVal();
    switch (clc.op) {
        case '+': clc.acc += v; break;
        case '-': clc.acc -= v; break;
        case '*': clc.acc *= v; break;
        case '/':
            if (v == 0) { clc.err = true; return; }
            clc.acc /= v;
            break;
        default: clc.acc = v; break;
    }
}

void calcKey(const char* k) {
    if (clc.err && strcmp(k, "C")) return;             // после ошибки — только C
    if (!strcmp(k, "C")) {
        clc = CalcState();
    } else if (isdigit((unsigned char)k[0])) {
        if (clc.fresh) { strlcpy(clc.entry, "0", sizeof(clc.entry)); clc.fresh = false; }
        for (const char* p = k; *p; p++) {
            if (strlen(clc.entry) >= 14) break;
            if (!strcmp(clc.entry, "0")) clc.entry[0] = '\0';
            if (!clc.entry[0] && *p == '0' && p[1]) continue;  // «00» в начале — один ноль
            strncat(clc.entry, p, 1);
        }
        if (!clc.entry[0]) strlcpy(clc.entry, "0", sizeof(clc.entry));
    } else if (!strcmp(k, ",")) {
        if (clc.fresh) { strlcpy(clc.entry, "0", sizeof(clc.entry)); clc.fresh = false; }
        if (!strchr(clc.entry, ',')) strlcat(clc.entry, ",", sizeof(clc.entry));
    } else if (!strcmp(k, "←")) {
        if (!clc.fresh) {
            size_t n = strlen(clc.entry);
            if (n > 1 && !(n == 2 && clc.entry[0] == '-')) clc.entry[n - 1] = '\0';
            else strlcpy(clc.entry, "0", sizeof(clc.entry));
        }
    } else if (!strcmp(k, "%")) {                      // 200 + 10% = 220; без операции — /100
        double v = calcEntryVal();
        v = (clc.op == '+' || clc.op == '-') ? clc.acc * v / 100 : v / 100;
        calcFmt(v, clc.entry, sizeof(clc.entry));
        clc.fresh = true;
    } else if (!strcmp(k, "=")) {
        if (!clc.op) return;
        char a[20], b[20];
        calcFmt(clc.acc, a, sizeof(a));
        strlcpy(b, clc.entry, sizeof(b));
        calcApply();
        snprintf(clc.expr, sizeof(clc.expr), "%s %s %s =", a, calcOpText(clc.op), b);
        if (!clc.err) calcFmt(clc.acc, clc.entry, sizeof(clc.entry));
        clc.op = 0;
        clc.fresh = true;
    } else {                                           // операция
        char op = !strcmp(k, "+") ? '+' : !strcmp(k, "−") ? '-' : !strcmp(k, "·") ? '*' : '/';
        if (!clc.fresh || !clc.op) calcApply();        // цепочка: 2 + 3 + → 5 +
        if (clc.err) { drawCalcDisplay(); return; }
        clc.op = op;
        clc.fresh = true;
        char a[20];
        calcFmt(clc.acc, a, sizeof(a));
        snprintf(clc.expr, sizeof(clc.expr), "%s %s", a, calcOpText(op));
        strlcpy(clc.entry, a, sizeof(clc.entry));
    }
    drawCalcDisplay();
}

int calcIndex(int x, int y) {
    x -= CALC_GX;
    y -= CALC_GY;
    const int dx = CALC_BW + CALC_GAP, dy = CALC_BH + CALC_GAP;
    if (x < 0 || y < 0 || x / dx >= CALC_COLS || y / dy >= CALC_ROWS) return -1;
    if (x % dx >= CALC_BW || y % dy >= CALC_BH) return -1;
    return (y / dy) * CALC_COLS + x / dx;
}

void calcTap(int x, int y) {
    int i = calcIndex(x, y);
    if (i >= 0) calcKey(CALC_KEYS[i / CALC_COLS][i % CALC_COLS]);
}



const char* const CALC_KEYS[CALC_ROWS][CALC_COLS] = {
    {"7", "8", "9", ":", "C"},
    {"4", "5", "6", "·", "←"},
    {"1", "2", "3", "−", "%"},
    {"0", ",", "00", "+", "="},
};
