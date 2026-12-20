#include "app/app.h"

size_t qrEscape(char* out, size_t n, const char* s) {
    size_t k = 0;
    for (; *s && k + 2 < n; s++) {
        if (strchr("\\;,:\"", *s)) out[k++] = '\\';
        out[k++] = *s;
    }
    out[k] = '\0';
    return k;
}

void buildWifiQrText(char* out, size_t n) {
    char ss[80], pw[140];
    qrEscape(ss, sizeof(ss), QR_WIFI_SSID);
    qrEscape(pw, sizeof(pw), QR_WIFI_PASS);
    if (pw[0]) snprintf(out, n, "WIFI:T:WPA;S:%s;P:%s;;", ss, pw);
    else snprintf(out, n, "WIFI:T:nopass;S:%s;;", ss);
}

uint8_t qrVersionFor(size_t len) {
    static const uint8_t capM[] = {14, 26, 42, 62, 84, 106, 122, 152, 180, 213};
    for (uint8_t v = 1; v <= sizeof(capM); v++)
        if (len <= capM[v - 1]) return v;
    return 0;
}

int wrapChars(const char* s, int maxW, char out[][128], int maxLines, FontId f) {
    useFont(f);
    int n = 0;
    while (*s && n < maxLines) {
        int len = 0, fit = 0;
        char buf[128];
        while (s[len] && len < 120) {
            int cl = 1;
            while ((s[len + cl] & 0xC0) == 0x80) cl++;
            memcpy(buf, s, len + cl);
            buf[len + cl] = '\0';
            if (fit && tft.textWidth(buf) > maxW) break;
            len += cl;
            fit = len;
        }
        snprintf(out[n++], 128, "%.*s", fit, s);
        s += fit;
    }
    if (*s && n > 0 && strlen(out[n - 1]) + 4 < 128) strcat(out[n - 1], "…");
    return n;
}

void drawWifiQr() {
    tft.fillScreen(C_BG);
    char text[240];
    buildWifiQrText(text, sizeof(text));
    uint8_t ver = qrVersionFor(strlen(text));

    const int tx = QR_X + QR_BOX + 20;           // текст справа от кода
    txt("Wi-Fi", tx, 30, F_T, C_TEXT);
    if (!ver) {
        txt("Слишком длинное имя", tx, 76, F_S, C_WARN);
        txt("или пароль сети", tx, 100, F_S, C_WARN);
    } else {
        QRCode qr;
        static uint8_t buf[420];                 // хватает до версии 10 (qrcode_getBufferSize(10) = 407)
        qrcode_initText(&qr, buf, ver, ECC_MEDIUM, text);
        const int quiet = 2;                     // белая рамка, модулей
        int scale = QR_BOX / (qr.size + 2 * quiet);
        int side = scale * (qr.size + 2 * quiet);
        int ox = QR_X + (QR_BOX - side) / 2, oy = QR_Y + (QR_BOX - side) / 2;
        tft.fillRoundRect(QR_X, QR_Y, QR_BOX, QR_BOX, 10, 0xFFFF);   // всегда чёрным по белому
        for (int y = 0; y < qr.size; y++)
            for (int x = 0; x < qr.size; x++)
                if (qrcode_getModule(&qr, x, y))
                    tft.fillRect(ox + (x + quiet) * scale, oy + (y + quiet) * scale, scale, scale, 0x0000);
    }

    // имя сети и пароль — переносим, если длинные
    const int tw = W - 16 - tx;
    char lines[4][128];
    int y = 76;
    txt("Сеть", tx, y, F_S, C_TEXT2);
    y += 24;
    int n = wrapChars(QR_WIFI_SSID, tw, lines, 2, F_M);
    for (int i = 0; i < n; i++, y += 30) txt(lines[i], tx, y, F_M, C_TEXT);
#if QR_SHOW_PASS
    if (QR_WIFI_PASS[0]) {
        y += 8;
        txt("Пароль", tx, y, F_S, C_TEXT2);
        y += 24;
        n = wrapChars(QR_WIFI_PASS, tw, lines, min(3, (N_BTN_Y - 10 - y) / 30), F_M);
        for (int i = 0; i < n; i++, y += 30) txt(lines[i], tx, y, F_M, C_TEXT);
    }
#endif
    if (y <= 206) {                               // подсказка, если осталось место
        txt("Наведите камеру", tx, 214, F_S, C_TEXT2);
        txt("телефона на код", tx, 236, F_S, C_TEXT2);
    }

    calButton(16, N_BTN_Y, N_CLOSE_X - 8 - 16, N_BTN_H, "← К сети", C_BTN, C_TEXT, F_S);
    calButton(N_CLOSE_X, N_BTN_Y, W - 16 - N_CLOSE_X, N_BTN_H, "Закрыть", C_ACCENT, C_BG, F_S);
}

