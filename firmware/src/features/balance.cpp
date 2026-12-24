#include "app/app.h"
#include "features/balance.h"

namespace Balance {
namespace {
constexpr int fee = int(DAILY_CHARGE_RUB * 100 + 0.5f);
static_assert(fee > 0, "Invalid daily charge");
constexpr int actionX = 174, actionY = 266, actionW = 294, actionH = 44;
uint32_t started;
uint16_t ink;
int filled, target;

struct Account {
    bool has = M.balanceS.has;
    bool stale = !has || !M.balanceS.ok || isStale(M.balanceS, STALE_BALANCE_SEC);
    int cents = has ? lroundf(M.balance * 100) : 0;
    int days = cents > 0 ? cents / fee : 0;
    int topUp = cents < fee * 30 ? (fee * 30LL - cents + 99) / 100 : 0;
    uint16_t color = stale ? C_DIM : days <= BALANCE_BAD_DAYS ? C_BAD :
                     days <= BALANCE_WARN_DAYS ? C_WARN : C_GOOD;
};

void money(char* out, size_t size, float amount, int decimals = 2) {
    char n[28];
    fmtNum(n, sizeof(n), amount, decimals);
    snprintf(out, size, "%s ₽", n);
}

FontId fit(const char* value, int width) {
    useFont(F_T);
    if (tft.textWidth(value) <= width) return F_T;
    useFont(F_M);
    return tft.textWidth(value) <= width ? F_M : F_S;
}

void segment(int i, uint16_t color) {
    // У TFT_eSPI начало отсчёта внизу; первый день начинается на 12 часах.
    int a = (180 + i * 12) % 360;
    tft.drawSmoothArc(91, 120, 61, 52, a + 1, a + 11, color, C_CARD);
}

void accountPanel(const Account& a) {
    panel(12, 50, 456, 140);
    filled = target = 0;
    if (!a.has) {
        drawDetail(DI_WALLET, 88, 120, C_DIM, C_CARD);
        txt("Данных пока нет", 152, 87, F_M, C_TEXT, C_CARD);
        txt("Проверьте счёт в кабинете", 152, 126, F_S, C_TEXT2, C_CARD);
        return;
    }
    for (int i = 0; i < 30; ++i) segment(i, C_LINE);
    char b[96];
    snprintf(b, sizeof(b), "%d", a.days);
    txt(b, 91, 88, fit(b, 90), a.color, C_CARD, TC_DATUM);
    txt(plural(a.days, "день", "дня", "дней"), 91, 128, F_S, C_TEXT2, C_CARD, TC_DATUM);
    drawDetail(DI_WALLET, 190, 81, a.color, C_CARD);
    const char* status = !M.balanceS.ok ? "Кабинет недоступен" : a.stale ? "Данные устарели" :
                         a.days <= BALANCE_BAD_DAYS ? "Пора пополнить" :
                         a.days <= BALANCE_WARN_DAYS ? "Мало средств" : "На счёте";
    txt(status, 216, 69, F_S, a.color, C_CARD);
    money(b, sizeof(b), M.balance);
    txt(b, 176, 98, fit(b, 278), a.stale ? C_DIM : C_TEXT, C_CARD);
    strlcpy(b, a.stale ? "Последний баланс" : "Запас на 30 дней", sizeof(b));
    if (!a.stale && timeValid() && a.days < 3650) {
        time_t now = time(nullptr);
        tm due = *localtime(&now);
        due.tm_mday += a.days;
        due.tm_hour = 12;
        if (mktime(&due) != time_t(-1))
            snprintf(b, sizeof(b), tr("Оплата %02d.%02d, %s"), due.tm_mday, due.tm_mon + 1, dayNames[due.tm_wday]);
    }
    txt(b, 176, 147, F_S, C_TEXT2, C_CARD);
    ink = a.color;
    target = min(a.days, 30);
}

void paymentPanel(const Account& a) {
    constexpr int box = 208;
    uint8_t ver = qrVersionFor(strlen(BILL_PAY_URL));
    static uint8_t buf[420];
    QRCode qr;
    if (ver && qrcode_getBufferSize(ver) <= sizeof(buf) &&
        qrcode_initText(&qr, buf, ver, ECC_MEDIUM, BILL_PAY_URL) == 0) {
        // Четыре свободных модуля с каждой стороны, в том числе в тёмной теме.
        int scale = box / (qr.size + 8);
        int pad = (box - qr.size * scale) / 2;
        tft.fillRoundRect(12, 50, box, box, 12, 0xffff);
        for (int y = 0; y < qr.size; ++y)
            for (int x = 0; x < qr.size; ++x)
                if (qrcode_getModule(&qr, x, y))
                    tft.fillRect(12 + pad + x * scale, 50 + pad + y * scale, scale, scale, 0);
    } else {
        txt("QR недоступен", 116, 140, F_S, C_WARN, C_BG, TC_DATUM);
    }
    panel(228, 50, 240, 104);
    txt("До запаса на 30 дней", 348, 64, F_S, C_TEXT2, C_CARD, TC_DATUM);
    char b[40];
    if (a.stale) strlcpy(b, "—", sizeof(b));
    else money(b, sizeof(b), a.topUp, 0);
    txt(b, 348, 96, fit(b, 218), a.stale ? C_DIM : C_ACCENT, C_CARD, TC_DATUM);
    txt(a.stale ? "Уточните баланс" : "Сканируйте код", 348, 166, F_S, C_TEXT, C_BG, TC_DATUM);
    txt("Вход и оплата", 348, 199, F_S, C_TEXT2, C_BG, TC_DATUM);
    txt("на телефоне", 348, 224, F_S, C_TEXT2, C_BG, TC_DATUM);
}
}

void drawSummary() {
    Account a;
    const int x = CARD_X[0] + CARD_PAD;
    char b[36] = "—";
    if (a.has) money(b, sizeof(b), roundf(M.balance), 0);
    useFont(F_M);
    txt(b, x, CARD_Y + 5, tft.textWidth(b) <= CARD_IN ? F_M : F_S,
        a.color == C_GOOD ? C_TEXT : a.color, C_CARD, TL_DATUM, CARD_IN);
    int width = CARD_IN * min(a.days, 30) / 30;
    if (!drawnAlready(CARD_X[0] + 1, CARD_Y + 1, (uint32_t(a.color) << 8) | width)) {
        tft.fillRoundRect(x, CARD_Y + 42, CARD_IN, 5, 2, C_LINE);
        if (width) tft.fillRoundRect(x, CARD_Y + 42, width, 5, 2, a.color);
    }
}

bool actionHit(int x, int y) {
    return x >= actionX && x < actionX + actionW && y >= actionY && y < actionY + actionH;
}

void draw(bool payment) {
    Account a;
    tft.fillScreen(C_BG);
    drawTitle(payment ? "Пополнение" : "Баланс");
    char b[64];
    if (a.has) {
        char age[32];
        fmtAge(ageNow(M.balanceS), age, sizeof(age));
        snprintf(b, sizeof(b), tr("Обновлено %s"), age);
        txt(b, 464, 14, F_S, C_TEXT2, C_BG, TR_DATUM);
    }
    if (payment) paymentPanel(a);
    else {
        accountPanel(a);
        for (int i = 0; i < 2; ++i) {
            int x = 12 + i * 232;
            panel(x, 198, 224, 60);
            txt(i ? "За 30 дней" : "В сутки", x + 112, 200, F_S, C_TEXT2, C_CARD, TC_DATUM);
            money(b, sizeof(b), DAILY_CHARGE_RUB * (i ? 30 : 1));
            txt(b, x + 112, 222, F_M, C_TEXT, C_CARD, TC_DATUM);
        }
    }
    if (!payment && !a.stale && a.topUp) {
        char amount[36];
        money(amount, sizeof(amount), a.topUp, 0);
        snprintf(b, sizeof(b), tr("Пополнить на %s"), amount);
    } else strlcpy(b, payment ? "К балансу" : "Пополнить", sizeof(b));
    calButton(12, actionY, 154, actionH, "Закрыть", C_BTN, C_TEXT, F_S);
    calButton(actionX, actionY, actionW, actionH, b, C_ACCENT, C_BG, F_S);
    started = millis();
}

void tick() {
    if (filled >= target) return;
    int ready = min(target, int((millis() - started) / 16) + 1);
    while (filled < ready) segment(filled++, ink);
}
}
