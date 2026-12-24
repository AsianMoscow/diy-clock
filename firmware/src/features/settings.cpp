#include "app/app.h"
#include "core/diagnostics.h"

SetWin st;

void drawThemeSwatch(int i) {
    const Theme& t = THEMES[i];
    int x = 16 + i * (ST_SW_W + ST_SW_GAP), y = ST_SW_Y;
    tft.fillRoundRect(x - 3, y - 3, ST_SW_W + 6, ST_SW_H + 6, 9, i == themeIdx ? C_ACCENT : C_BG);   // рамка выбранной
    tft.fillRoundRect(x, y, ST_SW_W, ST_SW_H, 7, t.bg);
    tft.fillRoundRect(x + 6, y + 6, ST_SW_W - 12, 12, 4, t.card);          // «карточка»
    tft.fillRect(x + 10, y + 10, 18, 4, t.text);                          // «текст»
    tft.fillSmoothCircle(x + 14, y + 29, 5, t.accent, t.bg);              // акцент, хорошо, плохо
    tft.fillSmoothCircle(x + 26, y + 29, 5, t.good, t.bg);
    tft.fillSmoothCircle(x + 38, y + 29, 5, t.bad, t.bg);
    if (!t.light) tft.drawRoundRect(x, y, ST_SW_W, ST_SW_H, 7, C_LINE);  // тёмные образцы не сливались с фоном
}

void infoCell(int col, int row, const char* label, const char* val) {
    label = tr(label);
    val = tr(val);
    int x = 16 + col * (ST_COL_W + 16), y = ST_INFO_Y + row * ST_INFO_H;
    txt(label, x, y, F_S, C_TEXT2, C_BG);
    useFont(F_S);
    txt(val, x + ST_COL_W, y, F_S, col == 1 && row == 3 ? C_ACCENT : C_TEXT,
        C_BG, TR_DATUM, ST_COL_W - tft.textWidth(label) - 4);
}

void drawSettingsInfo() {
    char b[48];
    snprintf(b, sizeof(b), tr("%u КБ"), (unsigned)(ESP.getFreeHeap() / 1024));
    infoCell(0, 0, "Свободно RAM", b);
    snprintf(b, sizeof(b), tr("%u КБ"), (unsigned)(ESP.getMaxFreeBlockSize() / 1024));
    infoCell(0, 1, "Макс. блок", b);
    snprintf(b, sizeof(b), tr("%u %%"), (unsigned)ESP.getHeapFragmentation());
    infoCell(0, 2, "Фрагментация", b);
    snprintf(b, sizeof(b), tr("%u КБ/%u"), (unsigned)(diagNow().minFree / 1024),
             (unsigned)(diagNow().minStack > 9999 ? 9999 : diagNow().minStack));
    infoCell(0, 3, "RAM/стек", b);
    snprintf(b, sizeof(b), tr("%u МГц"), (unsigned)ESP.getCpuFreqMHz());
    infoCell(0, 4, "Процессор", b);

    if (WiFi.status() == WL_CONNECTED) snprintf(b, sizeof(b), tr("%d дБм"), (int)WiFi.RSSI());
    else strlcpy(b, tr("нет связи"), sizeof(b));
    infoCell(1, 0, "Wi-Fi", b);
    infoCell(1, 1, "IP", WiFi.localIP().toString().c_str());
    char up[32];
    fmtUptime((long)(millis() / 1000), up, sizeof(up));
    infoCell(1, 2, "Работают", up);
    infoCell(1, 3, "Прошивка", FW_FULL);
    static const char* const RST[] = {"питание", "сторож (аппар.)", "сбой", "сторож (прогр.)",
                                      "перезагрузка", "сон", "кнопка RST"};
    uint32_t r = ESP.getResetInfoPtr()->reason;
    infoCell(1, 4, "Старт", r < 7 ? RST[r] : "?");
}

void drawSettingsButtons() {
    calButton(16, N_BTN_Y, ST_CLOSE_X - 8 - 16, N_BTN_H, "Перезагрузить часы", C_BTN, C_BAD, F_S);
    calButton(ST_CLOSE_X, N_BTN_Y, W - 16 - ST_CLOSE_X, N_BTN_H, "Закрыть", C_ACCENT, C_BG, F_S);
}

void drawLanguageButtons() {
    static const char* const L[] = {"RU", "EN", "ES"};
    for (int i = 0; i < LANG_COUNT; i++) {
        bool sel = (int)langIdx == i;
        calButton(ST_LANG_X + i * (ST_LANG_W + ST_LANG_GAP), ST_LANG_Y, ST_LANG_W, ST_LANG_H, L[i],
                  sel ? C_ACCENT : C_BTN, sel ? C_BG : C_TEXT, F_S);
    }
}

void drawSettings(bool full) {
    if (full) {
        tft.fillScreen(C_BG);
        drawMenuItemIcon(MI_SETTINGS, 30, 24, C_BG);
        txt("Настройки", 54, 10, F_M, C_TEXT);
        drawLanguageButtons();
        char b[64];
        snprintf(b, sizeof(b), tr("Тема: %s"), tr(THEMES[themeIdx].name));
        txt(b, 16, 45, F_S, C_TEXT2, C_BG);
        tft.drawFastVLine(CX, ST_INFO_Y, 5 * ST_INFO_H - 4, C_LINE);
        for (int i = 0; i < THEME_COUNT; i++) drawThemeSwatch(i);
        drawSettingsInfo();
        drawSettingsButtons();
        if (st.confirm) drawConfirmDialog("Перезагрузить часы?", "Экран погаснет", "на несколько секунд.");
        st.lastInfo = millis();
    } else if (!st.confirm && millis() - st.lastInfo > 2000) {   // RAM, Wi-Fi, время работы — живые
        st.lastInfo = millis();
        drawSettingsInfo();
    }
}

void openSettings() {
    st.open = true;
    st.confirm = false;
    drawCurrent(true);
}

void closeSettings() {
    st.open = false;
    current = homeScreen();
    drawCurrent(true);
}

void settingsTouch(int x, int y) {
    if (st.confirm) {                         // диалог: «Перезагрузить» или что угодно — отмена
        st.confirm = false;
        if (dialogOkHit(x, y)) {
            tft.fillScreen(C_BG);
            txt("Перезагружаюсь…", CX, H / 2 - 12, F_M, C_TEXT, C_BG, TC_DATUM);
            pause(300);
            ESP.restart();
        }
        drawCurrent(true);
        return;
    }
    int li = langIndexAt(x, y);
    if (li >= 0) {                            // переключатель языка
        if (li != (int)langIdx) {
            setLanguage((Lang)li);
            saveLanguage();
            drawCurrent(true);
        }
        return;
    }
    if (y >= ST_SW_Y - 6 && y < ST_SW_Y + ST_SW_H + 6) {   // образцы тем
        int i = (x - 16 + ST_SW_GAP / 2) / (ST_SW_W + ST_SW_GAP);
        if (x >= 14 && i >= 0 && i < THEME_COUNT && i != themeIdx) {
            applyTheme(i);
            saveTheme();
            drawCurrent(true);
        }
        return;
    }
    if (y < N_BTN_Y - 6) return;
    if (x >= ST_CLOSE_X) return closeSettings();
    st.confirm = true;
    drawConfirmDialog("Перезагрузить часы?", "Экран погаснет", "на несколько секунд.");
}

