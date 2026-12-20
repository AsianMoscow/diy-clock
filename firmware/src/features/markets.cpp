#include "app/app.h"

void drawMarketCard(int x, int y, const MarketRow* rows, bool full, bool dim) {
    const int w = 224, rowH = 48, top = y + 10;
    if (full) {
        panel(x, y, w, 202);
        for (int i = 0; i < 4; i++) {
            int ry = top + i * rowH;
            if (i) tft.drawFastHLine(x + 12, ry - 2, w - 24, C_LINE);
            tft.fillRoundRect(x + 13, ry + 4, 6, 14, 3, rows[i].dot);
            txt(rows[i].name, x + 28, ry, F_S, C_TEXT2, C_CARD);
        }
    }
    for (int i = 0; i < 4; i++) {
        int ry = top + i * rowH;
        const Quote& q = *rows[i].q;
        char v[24] = "—";
        if (q.has) fmtPrice(v, sizeof(v), q.val);
        txtOn(v, x + 12, ry + 18, 116, 27, F_M, dim ? C_DIM : C_TEXT);
        changePill(x + w - 12, ry + 18, q, dim, 84);
    }
}

void drawMarkets(bool full) {
    static uint32_t ver = 0;
    static unsigned long lastAge = 0;
    const MarketRow comm[4] = {
        {"Нефть Brent", RGB(255, 170, 60), &M.brent}, {"Нефть WTI", RGB(255, 120, 60), &M.wti},
        {"Газ", RGB(80, 170, 255), &M.gas}, {"Мазут", RGB(200, 120, 255), &M.heating},
    };
    const MarketRow cryp[4] = {
        {"Bitcoin", RGB(247, 147, 26), &M.btc}, {"Ethereum", RGB(130, 140, 255), &M.eth},
        {"Solana", RGB(20, 241, 149), &M.sol}, {"Toncoin", RGB(0, 152, 234), &M.ton},
    };
    if (full) {
        drawChrome();
        drawScreenHeader("Рынки", "в долларах США");
        txt("Сырьё", 24, 52, F_S, C_ACCENT);
        txt("Криптовалюта", 256, 52, F_S, C_ACCENT);
    }
    if (!needsUpdate(full, ver, lastAge)) return;

    bool cs = isStale(M.commS, STALE_MARKETS_SEC);
    bool ks = isStale(M.cryptoS, STALE_MARKETS_SEC);
    drawMarketCard(12, 78, comm, full, cs);
    drawMarketCard(244, 78, cryp, full, ks);

    const Section& worst = cs ? M.commS
                         : ks ? M.cryptoS
                         : (ageNow(M.commS) > ageNow(M.cryptoS) ? M.commS : M.cryptoS);
    drawFooter(worst, STALE_MARKETS_SEC);
}

