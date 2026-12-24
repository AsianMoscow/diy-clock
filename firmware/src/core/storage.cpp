#include "app/app.h"

void loadTheme() {
    EEPROM.begin(EE_SIZE);
    applyTheme(EEPROM.read(EE_MAGIC_ADDR) == EE_MAGIC ? EEPROM.read(EE_THEME_ADDR) : 0);
}

void saveTheme() {
    EEPROM.begin(EE_SIZE);
    EEPROM.write(EE_MAGIC_ADDR, EE_MAGIC);
    EEPROM.write(EE_THEME_ADDR, themeIdx);
    EEPROM.write(EE_LANG_ADDR, (uint8_t)langIdx);
    EEPROM.commit();
}

void saveLossCache() {
    LossCache c;
    EEPROM.get(EE_LOSS_ADDR, c);
    if (c.magic == EE_LOSS_MAGIC && c.day == M.day && c.l[0].total == M.personnel.total &&
        c.l[0].inc == M.personnel.inc) return;                 // то же самое — флеш не трогаем
    c.magic = EE_LOSS_MAGIC;
    c.at = M.lossesS.at;
    c.day = M.day;
    c.l[0] = M.personnel;
    c.l[1] = M.tanks;
    c.l[2] = M.apv;
    c.l[3] = M.artillery;
    c.l[4] = M.uav;
    EEPROM.put(EE_LOSS_ADDR, c);
    EEPROM.commit();
}

void loadLossCache() {
    LossCache c;
    EEPROM.get(EE_LOSS_ADDR, c);
    if (c.magic != EE_LOSS_MAGIC || c.day <= 0) return;
    M.lossesS.has = true;
    M.lossesS.ok = false;                    // пока сервер не подтвердит — «устарели»
    M.lossesS.at = c.at;
    M.day = c.day;
    M.personnel = c.l[0];
    M.tanks = c.l[1];
    M.apv = c.l[2];
    M.artillery = c.l[3];
    M.uav = c.l[4];
}

