#include "app/app.h"
#include "core/storage.h"

bool eeOpened() { return EEPROM.length() != 0; }

bool eeOpen() {
    if (eeOpened()) return EEPROM.getConstDataPtr() != nullptr;
    EEPROM.begin(EE_SIZE);
    if (!eeOpened() || EEPROM.length() < EE_SIZE || !EEPROM.getConstDataPtr()) {
        eeEnd();
        return false;
    }
    return true;
}

void eeEnd() {
    if (eeOpened()) EEPROM.end();
}

bool eeCommit() {
    if (!eeOpened()) return false;
    if (!EEPROM.commit()) return false;
    eeEnd();
    return true;
}

bool eeReadBlock(int addr, void* out, size_t len) {
    if (addr < 0 || !out || (size_t)addr + len > EE_SIZE) return false;
    if (!eeOpen()) return false;
    memcpy(out, EEPROM.getConstDataPtr() + addr, len);
    eeEnd();
    return true;
}

bool eeWriteBlock(int addr, const void* data, size_t len) {
    if (addr < 0 || !data || (size_t)addr + len > EE_SIZE) return false;
    if (!eeOpen()) return false;
    memcpy(EEPROM.getDataPtr() + addr, data, len);
    return eeCommit();
}

void loadTheme() {
    uint8_t b[3] = {0, 0, 0};
    if (eeReadBlock(0, b, sizeof(b)) && b[EE_MAGIC_ADDR] == EE_MAGIC)
        applyTheme(b[EE_THEME_ADDR]);
    else
        applyTheme(0);
}

void saveTheme() {
    const uint8_t b[3] = {EE_MAGIC, (uint8_t)themeIdx, (uint8_t)langIdx};
    eeWriteBlock(0, b, sizeof(b));
}

void saveLossCache() {
    LossCache c;
    if (!eeReadBlock(EE_LOSS_ADDR, &c, sizeof(c))) return;
    if (c.magic == EE_LOSS_MAGIC && c.day == M.day && c.l[0].total == M.personnel.total &&
        c.l[0].inc == M.personnel.inc) return;
    c.magic = EE_LOSS_MAGIC;
    c.at = M.lossesS.at;
    c.day = M.day;
    c.l[0] = M.personnel;
    c.l[1] = M.tanks;
    c.l[2] = M.apv;
    c.l[3] = M.artillery;
    c.l[4] = M.uav;
    eeWriteBlock(EE_LOSS_ADDR, &c, sizeof(c));
}

void loadLossCache() {
    LossCache c;
    if (!eeReadBlock(EE_LOSS_ADDR, &c, sizeof(c))) return;
    if (c.magic != EE_LOSS_MAGIC || c.day <= 0) return;
    M.lossesS.has = true;
    M.lossesS.ok = false;
    M.lossesS.at = c.at;
    M.day = c.day;
    M.personnel = c.l[0];
    M.tanks = c.l[1];
    M.apv = c.l[2];
    M.artillery = c.l[3];
    M.uav = c.l[4];
}
