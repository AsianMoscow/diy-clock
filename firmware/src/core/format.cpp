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
    if (age < 0) snprintf(buf, n, "%s", tr("нет данных"));
    else if (age < 60) snprintf(buf, n, "%s", tr("только что"));
    else if (age < 3600) snprintf(buf, n, tr("%ld мин назад"), age / 60);
    else if (age < 86400) snprintf(buf, n, tr("%ld ч назад"), age / 3600);
    else snprintf(buf, n, tr("%ld дн назад"), age / 86400);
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
    const char* why = !linkOk ? tr(linkErr) : (!s.ok ? tr("ошибка источника") : tr("данные устарели"));
    snprintf(out, n, "%s, %s", why, ag);
}

const char* plural(int n, const char* one, const char* few, const char* many) {
    const char* res;
    if (langIdx == LANG_RU) {
        int k = abs(n) % 100;
        if (k >= 11 && k <= 19) res = many;
        else switch (k % 10) {
            case 1: res = one; break;
            case 2: case 3: case 4: res = few; break;
            default: res = many; break;
        }
    } else {
        res = abs(n) == 1 ? one : many;
    }
    return tr(res);
}

// --- Названия дней и месяцев на трёх языках ---
static const char* const DAY_RU[7] = {"воскресенье", "понедельник", "вторник", "среда",
                                      "четверг", "пятница", "суббота"};
static const char* const DAY_EN[7] = {"Sunday", "Monday", "Tuesday", "Wednesday",
                                      "Thursday", "Friday", "Saturday"};
static const char* const DAY_ES[7] = {"domingo", "lunes", "martes", "miércoles",
                                      "jueves", "viernes", "sábado"};

static const char* const MGEN_RU[12] = {"января", "февраля", "марта", "апреля", "мая", "июня", "июля",
                                        "августа", "сентября", "октября", "ноября", "декабря"};
static const char* const MGEN_EN[12] = {"January", "February", "March", "April", "May", "June", "July",
                                        "August", "September", "October", "November", "December"};
static const char* const MGEN_ES[12] = {"enero", "febrero", "marzo", "abril", "mayo", "junio", "julio",
                                        "agosto", "septiembre", "octubre", "noviembre", "diciembre"};

static const char* const MSHORT_RU[12] = {"янв", "фев", "мар", "апр", "мая", "июн", "июл",
                                          "авг", "сен", "окт", "ноя", "дек"};
static const char* const MSHORT_EN[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul",
                                          "Aug", "Sep", "Oct", "Nov", "Dec"};
static const char* const MSHORT_ES[12] = {"ene", "feb", "mar", "abr", "may", "jun", "jul",
                                          "ago", "sep", "oct", "nov", "dic"};

static const char* const MSNOM_RU[12] = {"Янв", "Фев", "Мар", "Апр", "Май", "Июн", "Июл",
                                         "Авг", "Сен", "Окт", "Ноя", "Дек"};
static const char* const MSNOM_EN[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul",
                                         "Aug", "Sep", "Oct", "Nov", "Dec"};
static const char* const MSNOM_ES[12] = {"Ene", "Feb", "Mar", "Abr", "May", "Jun", "Jul",
                                         "Ago", "Sep", "Oct", "Nov", "Dic"};

static const char* const MNOM_RU[12] = {"Январь", "Февраль", "Март", "Апрель", "Май", "Июнь", "Июль",
                                        "Август", "Сентябрь", "Октябрь", "Ноябрь", "Декабрь"};
static const char* const MNOM_EN[12] = {"January", "February", "March", "April", "May", "June", "July",
                                        "August", "September", "October", "November", "December"};
static const char* const MNOM_ES[12] = {"Enero", "Febrero", "Marzo", "Abril", "Mayo", "Junio", "Julio",
                                        "Agosto", "Septiembre", "Octubre", "Noviembre", "Diciembre"};

static const char* const CAL_RU[7] = {"Пн", "Вт", "Ср", "Чт", "Пт", "Сб", "Вс"};
static const char* const CAL_EN[7] = {"Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"};
static const char* const CAL_ES[7] = {"Lu", "Ma", "Mi", "Ju", "Vi", "Sá", "Do"};

const char* dayNames[7];
const char* monthsGen[12];
const char* monthsShort[12];
const char* monthsShortNom[12];
const char* monthsNom[12];
const char* calDays[7];

void applyLanguageNames() {
    const char* const* d = langIdx == LANG_EN ? DAY_EN : (langIdx == LANG_ES ? DAY_ES : DAY_RU);
    const char* const* mg = langIdx == LANG_EN ? MGEN_EN : (langIdx == LANG_ES ? MGEN_ES : MGEN_RU);
    const char* const* ms = langIdx == LANG_EN ? MSHORT_EN : (langIdx == LANG_ES ? MSHORT_ES : MSHORT_RU);
    const char* const* msn = langIdx == LANG_EN ? MSNOM_EN : (langIdx == LANG_ES ? MSNOM_ES : MSNOM_RU);
    const char* const* mn = langIdx == LANG_EN ? MNOM_EN : (langIdx == LANG_ES ? MNOM_ES : MNOM_RU);
    const char* const* cd = langIdx == LANG_EN ? CAL_EN : (langIdx == LANG_ES ? CAL_ES : CAL_RU);
    for (int i = 0; i < 7; i++) {
        dayNames[i] = d[i];
        calDays[i] = cd[i];
    }
    for (int i = 0; i < 12; i++) {
        monthsGen[i] = mg[i];
        monthsShort[i] = ms[i];
        monthsShortNom[i] = msn[i];
        monthsNom[i] = mn[i];
    }
}
