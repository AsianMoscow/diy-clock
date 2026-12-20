#include "app/app.h"

uint8_t themeIdx = 0;

Theme theme = THEMES[0];

void applyTheme(uint8_t i) {
    themeIdx = i < THEME_COUNT ? i : 0;
    theme = THEMES[themeIdx];
#if !CARDS_FILLED
    theme.card = theme.bg;                 // карточки — только контуром на фоне
#endif
}



const Theme THEMES[] = {
    // name            light  bg               card             line             text             text2            dim              cloud            accent           good             bad              warn             holiday          obs              btn              seg (цифры часов)
    {"Графит",         true , HEX565(0xEDF2F7), HEX565(0xFFFFFF), HEX565(0xB6CADA), HEX565(0x182536), HEX565(0x52647A), HEX565(0x62758A), HEX565(0x57748C), HEX565(0x007F83), HEX565(0x087D55), HEX565(0xC43D49), HEX565(0xB56800), HEX565(0xC43D49), HEX565(0xA74819), HEX565(0xDCE8F1), HEX565(SEG_COLOR)},
};
