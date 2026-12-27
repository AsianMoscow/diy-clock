// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 AsianMoscow
#include "app/app.h"
#include "core/i18n_table.h"

Lang langIdx = LANG_RU;

static uint32_t trHash(const char* s) {
    uint32_t h = 2166136261u;
    while (*s) h = (h ^ (uint8_t)*s++) * 16777619u;
    return h;
}

// Переводы лежат во флеше (PROGMEM). Одновременно в коде может понадобиться
// несколько строк (аргументы snprintf и т.п.), поэтому используем кольцо буферов.
static constexpr int TR_SLOTS = 4;
static constexpr int TR_BUF_LEN = 192;
static char trBuf[TR_SLOTS][TR_BUF_LEN];
static uint8_t trNext = 0;

const char* tr(const char* ru) {
    if (!ru || !*ru || langIdx == LANG_RU) return ru;
    uint32_t h = trHash(ru);
    int lo = 0, hi = I18N_COUNT - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        uint32_t mh = pgm_read_dword(&I18N_TABLE[mid].h);
        if (h == mh) {
            const char* p = langIdx == LANG_EN
                ? (const char*)pgm_read_ptr(&I18N_TABLE[mid].en)
                : (const char*)pgm_read_ptr(&I18N_TABLE[mid].es);
            if (!p) return ru;
            char* out = trBuf[trNext];
            trNext = (trNext + 1) % TR_SLOTS;
            int i = 0;
            for (; i < TR_BUF_LEN - 1; i++) {
                char c = (char)pgm_read_byte(p + i);
                out[i] = c;
                if (!c) return out;
            }
            out[TR_BUF_LEN - 1] = 0;
            return out;
        }
        if (h < mh) hi = mid - 1;
        else lo = mid + 1;
    }
    return ru;
}

void setLanguage(Lang l) {
    if ((uint8_t)l >= LANG_COUNT) l = LANG_RU;
    langIdx = l;
    applyLanguageNames();
}

void loadLanguage() {
    uint8_t v = EEPROM.read(EE_MAGIC_ADDR) == EE_MAGIC ? EEPROM.read(EE_LANG_ADDR) : 0;
    if (v >= LANG_COUNT) v = 0;
    setLanguage((Lang)v);
}

void saveLanguage() {
    EEPROM.begin(EE_SIZE);
    EEPROM.write(EE_MAGIC_ADDR, EE_MAGIC);
    EEPROM.write(EE_THEME_ADDR, themeIdx);
    EEPROM.write(EE_LANG_ADDR, (uint8_t)langIdx);
    EEPROM.commit();
}
