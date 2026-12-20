#include "app/app.h"

void fmtNum(char* out, size_t n, double v, int dec, bool sign ) {
    char fmt[8], raw[32];
    snprintf(fmt, sizeof(fmt), "%%.%df", dec);
    snprintf(raw, sizeof(raw), fmt, fabs(v));

    char* dot = strchr(raw, '.');
    int intLen = dot ? (int)(dot - raw) : (int)strlen(raw);
    bool zero = (strspn(raw, "0.") == strlen(raw));

    size_t j = 0;
    auto put = [&](char c) { if (j + 1 < n) out[j++] = c; };
    if (v < 0 && !zero) put('-');
    else if (sign && v > 0 && !zero) put('+');
    for (int i = 0; i < intLen; i++) {
        if (i > 0 && (intLen - i) % 3 == 0) put(' ');
        put(raw[i]);
    }
    if (dot) {
        put(',');
        for (const char* p = dot + 1; *p; p++) put(*p);
    }
    out[j] = '\0';
}

void fmtPct(char* out, size_t n, float p) {
    char b[16];
    fmtNum(b, sizeof(b), p, 2, true);
    snprintf(out, n, "%s%%", b);
}

void fmtPrice(char* out, size_t n, float v) {
    fmtNum(out, n, v, v >= 10000 ? 0 : (v >= 1000 ? 1 : (v >= 10 ? 2 : 3)));
}

void fmtAge(long age, char* buf, size_t n) {
    if (age < 0) snprintf(buf, n, "нет данных");
    else if (age < 60) snprintf(buf, n, "только что");
    else if (age < 3600) snprintf(buf, n, "%ld мин назад", age / 60);
    else if (age < 86400) snprintf(buf, n, "%ld ч назад", age / 3600);
    else snprintf(buf, n, "%ld дн назад", age / 86400);
}

uint16_t pctColor(float p) {
    if (p > 0.005f) return C_GOOD;
    if (p < -0.005f) return C_BAD;
    return C_TEXT2;
}

void staleLine(char* out, size_t n, const Section& s, long limit) {
    if (!isStale(s, limit)) {
        out[0] = '\0';
        return;
    }
    char ag[32];
    fmtAge(ageNow(s), ag, sizeof(ag));
    const char* why = !linkOk ? linkErr : (!s.ok ? "ошибка источника" : "данные устарели");
    snprintf(out, n, "%s, %s", why, ag);
}

const char* plural(int n, const char* one, const char* few, const char* many) {
    n = abs(n) % 100;
    if (n >= 11 && n <= 19) return many;
    switch (n % 10) {
        case 1: return one;
        case 2: case 3: case 4: return few;
        default: return many;
    }
}



const char* dayNames[] = {"воскресенье", "понедельник", "вторник", "среда",
                          "четверг", "пятница", "суббота"};

const char* monthsGen[] = {"января", "февраля", "марта", "апреля", "мая", "июня", "июля",
                           "августа", "сентября", "октября", "ноября", "декабря"};

const char* monthsShort[] = {"янв", "фев", "мар", "апр", "мая", "июн", "июл",
                             "авг", "сен", "окт", "ноя", "дек"};

const char* monthsShortNom[] = {"Янв", "Фев", "Мар", "Апр", "Май", "Июн", "Июл",
                                "Авг", "Сен", "Окт", "Ноя", "Дек"};

const char* monthsNom[] = {"Январь", "Февраль", "Март", "Апрель", "Май", "Июнь", "Июль",
                           "Август", "Сентябрь", "Октябрь", "Ноябрь", "Декабрь"};

const char* calDays[] = {"Пн", "Вт", "Ср", "Чт", "Пт", "Сб", "Вс"};
