#include "app/app.h"

MenuEntry menuItems[9];   // состав не меняется под пальцем на границе суток

int menuCount;

bool menuOpen = false;   // открыто меню экранов (рисуется поверх текущего экрана)

void drawMenuButton() {
    tft.fillRoundRect(MENU_BTN_X, MENU_BTN_Y, MENU_BTN_W, MENU_BTN_H, 10, C_BTN);
    const int cx = MENU_BTN_X + MENU_BTN_W / 2, cy = MENU_BTN_Y + MENU_BTN_H / 2;
    for (int k = 0; k < 4; k++)
        tft.fillRoundRect(cx - 9 + k % 2 * 11, cy - 9 + k / 2 * 11, 7, 7, 2, k == 1 ? C_ACCENT : C_TEXT);
}

int menuEntries(MenuEntry* out) {
    int n = 0;
    out[n++] = {S_CLOCK, MI_CLOCK, "Часы"};
    out[n++] = {S_TIMER, MI_TIMER, "Таймер"};
    if (festiveMode()) out[n++] = {S_NEWYEAR, MI_HOLIDAY, "Праздник"};   // только в праздник
    out[n++] = {S_PLANETS, MI_PLANETS, "Планеты"};
    out[n++] = {S_RATES, MI_RATES, "Курсы"};
    out[n++] = {S_MARKETS, MI_MARKETS, "Рынки"};
    out[n++] = {S_LOSSES, MI_LOSSES, "Потери"};
    out[n++] = {S_CALC, MI_CALC, "Калькулятор"};
    out[n++] = {S_COUNT, MI_SETTINGS, "Настройки"};
    return n;
}

void menuTile(int i, int n, int& x, int& y, int& w, int& h) {
    const int edges[] = {10, 112, 218, 354, 478};
    int cols = n == 9 ? 3 : 4, col = i % cols;
    x = n == 9 ? 10 + col * 156 : edges[col];
    w = n == 9 ? 148 : edges[col + 1] - x - 8;
    h = n == 9 ? 74 : 111;
    y = (n == 9 ? 44 : 48) + i / cols * (h + (n == 9 ? 5 : 8));
}

int menuIndex(int x, int y) {
    for (int i = 0; i < menuCount; i++) {
        int tx, ty, w, h;
        menuTile(i, menuCount, tx, ty, w, h);
        if (x >= tx && x < tx + w && y >= ty && y < ty + h) return i;
    }
    return y >= 282 ? 9 : -1;
}

void drawMenuTile(int i, bool pressed) {
    int x, y, w, h;
    menuTile(i, menuCount, x, y, w, h);
    const MenuEntry& item = menuItems[i];
    bool active = item.target == current;
    uint16_t bg = lerp565(C_CARD, C_ACCENT, pressed ? 82 : active ? 28 : 0);
    tft.fillSmoothRoundRect(x, y, w, h, 16, bg, C_BG);
    if (active || pressed || C_CARD == C_BG)
        tft.drawSmoothRoundRect(x, y, 16, 14, w, h, active || pressed ? C_ACCENT : C_LINE, C_BG);
    drawMenuItemIcon(item.icon, x + w / 2, y + (menuCount == 9 ? 25 : 40), bg);
    txt(item.label, x + w / 2, y + (menuCount == 9 ? 46 : 70), F_S,
        active ? C_ACCENT : C_TEXT, bg, TC_DATUM, 0, false);
}

void drawMenu() {
    tft.fillScreen(C_BG);
    drawTitle("Меню");
    for (int i = 0; i < menuCount; i++) drawMenuTile(i, false);
    calButton(CX - 80, 282, 160, 34, "← Назад", C_BTN, C_TEXT, F_S);
}

void openMenu() {
    lossUnlocked = false;
    menuCount = menuEntries(menuItems);
    menuOpen = true;
    drawCurrent(true);
}

void closeMenu() {
    menuOpen = false;
    drawCurrent(true);
}

void menuTouch(int x, int y) {
    int i = menuIndex(x, y);
    if (i < 0) return;
    if (i == 9) return closeMenu();
    menuOpen = false;
    if (menuItems[i].target == S_COUNT) return openSettings();
    current = menuItems[i].target;
    drawCurrent(true);
}

