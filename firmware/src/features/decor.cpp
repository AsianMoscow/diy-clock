#include "app/app.h"
extern const FunDay FUN_DAYS[39];

uint8_t holidayDbg = 0;

int nthWeekday(int year, int month, int nth, int wday) {
    struct tm t = {};
    t.tm_year = year - 1900;
    t.tm_mon = month - 1;
    t.tm_mday = 1;
    t.tm_hour = 12;
    mktime(&t);                                       // заполнит tm_wday для 1-го числа
    return 1 + (wday - t.tm_wday + 7) % 7 + (nth - 1) * 7;
}

Decor decorToday() {
#if HOLIDAY_DEBUG
    if (holidayDbg) return holidayDbg < DEC_COUNT ? (Decor)holidayDbg : DEC_NONE;
#endif
#if DECOR_TEST
    return (Decor)DECOR_TEST;
#else
    time_t now = time(nullptr);
    struct tm t = *localtime(&now);
    int m = t.tm_mon + 1, d = t.tm_mday;
    if ((DECOR_ENABLED & 1) && (((XMAS_DATES & 1) && m == 1 && d == 7) || ((XMAS_DATES & 2) && m == 12 && d == 25)))
        return DEC_XMAS;
    if ((DECOR_ENABLED & 2) && m == 3 && d == 8) return DEC_MAR8;
    if ((DECOR_ENABLED & 4) && m == 5 && d == 1) return DEC_MAY1;
    if ((DECOR_ENABLED & 8) && m == 5 && d == 9) return DEC_MAY9;
    if ((DECOR_ENABLED & 16) && m == 6 && d == 12) return DEC_RUSSIA;
    if ((DECOR_ENABLED & 32) && m == 8 && d == 24) return DEC_UKRAINE;
    if (DECOR_ENABLED & 64)
        for (const auto& f : FUN_DAYS) {
            if (f.m != m) continue;
            int day = f.d ? f.d : nthWeekday(t.tm_year + 1900, m, f.nth, f.wday) + f.off;
            if (day == d) return f.dec;
        }
    return DEC_NONE;
#endif
}

const char* decorGreeting(Decor d) {
    switch (d) {
        case DEC_XMAS:    return "· С Рождеством Христовым! ·";
        case DEC_MAR8:    return "· С 8 Марта! ·";
        case DEC_MAY1:    return "· Мир! Труд! Май! ·";
        case DEC_MAY9:    return "· С Днём Победы! ·";
        case DEC_RUSSIA:  return "· С Днём России! ·";
        case DEC_UKRAINE: return "· С Днём независимости Украины! ·";
        case DEC_SNOWMAN:   return "· Всемирный день снеговика! ·";
        case DEC_HUGS:      return "· День объятий — обнимитесь! ·";
        case DEC_NONET:     return "· День без интернета. Держитесь! ·";
        case DEC_BRICKS:    return "· Международный день ЛЕГО ·";
        case DEC_GROUNDHOG: return "· День сурка. Опять? ·";
        case DEC_BATTERY:   return "· День батарейки — подзарядитесь! ·";
        case DEC_CATS:      return "· День кошек! Мяу! ·";
        case DEC_PI:        return "· День числа Пи: 3,14159… ·";
        case DEC_LAUGH:     return "· С Днём смеха! ·";
        case DEC_STARWARS:  return "· С Днём Звёздных войн! ·";
        case DEC_TOWEL:     return "· День полотенца. Не забудьте его! ·";
        case DEC_LADYBUG:   return "· День божьих коровок ·";
        case DEC_SELFIE:    return "· День селфи — улыбочку! ·";
        case DEC_UFO:       return "· Всемирный день НЛО. Они рядом ·";
        case DEC_CHOCO:     return "· Всемирный день шоколада ·";
        case DEC_EMOJI:     return "· Всемирный день эмоджи ·";
        case DEC_TRAFFIC:   return "· Международный день светофора ·";
        case DEC_LEFTY:     return "· Международный день левшей ·";
        case DEC_TELNYASHKA:return "· С днём рождения, тельняшка! ·";
        case DEC_LAZY:      return "· Всемирный день лени. Не вставайте ·";
        case DEC_DOG:       return "· День благодарности собаке ·";
        case DEC_BEARD:     return "· Всемирный день бороды ·";
        case DEC_GLASS:     return "· День гранёного стакана ·";
        case DEC_PIRATE:    return "· День смайлика и пиратов. Йо-хо-хо! ·";
        case DEC_SMILE:     return "· Всемирный день улыбки :-) ·";
        case DEC_EGG:       return "· Всемирный день яйца ·";
        case DEC_TIE:       return "· День галстука и конфет ·";
        case DEC_TEDDY:     return "· День плюшевого мишки ·";
        case DEC_PUMPKIN:   return "· Тыквенный спас ·";
        case DEC_COFFEE:    return "· День гадания на кофейной гуще ·";
        case DEC_BLACKCAT:  return "· День чёрных котов ·";
        case DEC_DEDMOROZ:  return "· С днём рождения, Дед Мороз! ·";
        case DEC_RECORD:    return "· Всемирный день рекордов ·";
        case DEC_SHOPPING:  return "· Чёрная пятница. Держите кошелёк ·";
        case DEC_NINJA:     return "· День ниндзя ·";
        case DEC_SLEEP:     return "· День любителей поспать. Zzz… ·";
        case DEC_MITTEN:    return "· День варежки ·";
        case DEC_PAPERFLAKE:return "· День снежинок из бумаги ·";
        default:          return "";
    }
}

const char* decorName(uint8_t i) {          // для отладки праздников
    static const char* const N[] = {"по календарю", "Рождество", "8 Марта", "1 Мая", "9 Мая", "День России",
        "Украина", "снеговик", "объятия", "без интернета", "ЛЕГО", "сурок", "батарейка", "кошки", "число Пи",
        "смех", "Звёздные войны", "полотенце", "божьи коровки", "селфи", "НЛО", "шоколад", "эмоджи", "светофор",
        "левши", "тельняшка", "лень", "собака", "борода", "гранёный стакан", "пираты", "улыбка", "яйцо",
        "галстук", "мишка", "тыква", "кофе", "чёрный кот", "Дед Мороз", "рекорды", "чёрная пятница",
        "ниндзя", "поспать", "варежка", "бумажные снежинки"};
    if (i < DEC_COUNT) return N[i];
    return i == DEC_COUNT ? "31 декабря" : "1 января";
}

void decorDraw(Decor d, bool full) {
    static unsigned long lastTick = 0;
    static float phase = 0;
    static int step = 0;
    unsigned long period = (d == DEC_XMAS || d == DEC_MAR8) ? 500UL : (d >= DEC_SNOWMAN ? 300UL : 120UL);
    bool tick = millis() - lastTick >= period;
    if (full) lastTick = 0, tick = true;
    if (tick) step++;
    if (d >= DEC_SNOWMAN) {
        funDraw(d, full, tick, step);
        if (tick) lastTick = millis();
        return;
    }

    switch (d) {
    case DEC_XMAS: {
        if (full) {
            garlandWire(RGB(40, 110, 60));
            hangThread(DEC_LX, 46, 36);
            xmasBall(DEC_LX, 96, 11, RGB(220, 40, 60));
            hangThread(DEC_RX, 46, 30);
        }
        if (tick) {
            for (int i = 0; i < XG_BULBS; i++) {
                if (!full && random(3)) continue;
                uint16_t c = NY_COLORS[random(6)];
                xmasBulb(i, random(4) ? c : lerp565(C_BG, c, 70));
            }
            drawStar(DEC_RX, 94, 14, 6, random(2) ? RGB(255, 200, 60) : RGB(255, 240, 160));
        }
        break;
    }
    case DEC_MAR8: {
        static const uint16_t petals[] = {RGB(255, 120, 170), RGB(255, 60, 90), RGB(255, 255, 255), RGB(255, 170, 210)};
        if (full) {
            garlandWire(RGB(70, 150, 80));
            tulip(DEC_LX, 72, 70, RGB(235, 40, 70));
            tulip(DEC_RX, 72, 70, RGB(255, 140, 190));
            smallFlower(18, 304, RGB(255, 210, 60));                       // мимоза в углах
            smallFlower(30, 298, RGB(255, 210, 60));
            smallFlower(42, 307, RGB(255, 230, 90));
        }
        if (tick)
            for (int i = 0; i < XG_BULBS; i++) {
                if (!full && random(3)) continue;
                int x, y;
                garlandPos(i, x, y);
                smallFlower(x, y, petals[random(4)]);
            }
        break;
    }
    case DEC_MAY1: {
        static const uint16_t flags[] = {RGB(230, 40, 50), RGB(255, 200, 40), RGB(60, 170, 80), RGB(60, 140, 255)};
        if (full) bunting(flags, 4);
        if (tick) {
            phase += 0.35f;
            balloon(DEC_LX, 84 + (int)(sinf(phase) * 3), RGB(230, 40, 50));
            balloon(DEC_RX, 84 + (int)(sinf(phase + 1.7f) * 3), RGB(60, 140, 255));
        }
        break;
    }
    case DEC_MAY9: {
        if (full) {
            stGeorgeRibbon();
            carnation(DEC_RX, 74, 70);
            const uint16_t orange = RGB(240, 140, 20), black = RGB(20, 20, 20);   // бантики-ленточки в углах
            for (int k = 0; k < 5; k++) tft.fillRect(8, 296 + k * 3, 40, 3, (k % 2) ? black : orange);
        }
        if (tick) {                                              // звезда с золотой каймой «дышит»
            phase += 0.25f;
            int g = 160 + (int)(sinf(phase) * 60);
            drawStar(DEC_LX, 92, 17, 7, RGB(255, g, 40));
            drawStar(DEC_LX, 92, 14, 6, RGB(210, 20, 30));
        }
        break;
    }
    case DEC_RUSSIA: {
        static const uint16_t tri[] = {RGB(255, 255, 255), RGB(0, 70, 190), RGB(220, 30, 40)};
        if (full) bunting(tri, 3);
        if (tick) {
            phase += 0.45f;
            wavingFlag(14, 58, tri, 3, phase);
            wavingFlag(DEC_RX - 20, 58, tri, 3, phase + 1.3f);
        }
        break;
    }
    case DEC_UKRAINE: {
        static const uint16_t ua[] = {RGB(0, 90, 190), RGB(255, 213, 0)};
        if (full) bunting(ua, 2);
        if (tick) {
            phase += 0.45f;
            wavingFlag(14, 58, ua, 2, phase);
            wavingFlag(DEC_RX - 20, 58, ua, 2, phase + 1.3f);
        }
        break;
    }
    default: break;
    }
    if (tick) lastTick = millis();
}



const FunDay FUN_DAYS[39] = {
    {1, 18, DEC_SNOWMAN}, {1, 21, DEC_HUGS}, {1, 25, DEC_NONET}, {1, 28, DEC_BRICKS},
    {2, 2, DEC_GROUNDHOG}, {2, 18, DEC_BATTERY}, {3, 1, DEC_CATS}, {3, 14, DEC_PI},
    {4, 1, DEC_LAUGH}, {5, 4, DEC_STARWARS}, {5, 25, DEC_TOWEL}, {6, 13, DEC_LADYBUG},
    {6, 21, DEC_SELFIE}, {7, 2, DEC_UFO}, {7, 11, DEC_CHOCO}, {7, 17, DEC_EMOJI}, {8, 5, DEC_TRAFFIC},
    {8, 8, DEC_CATS}, {8, 13, DEC_LEFTY}, {8, 19, DEC_TELNYASHKA}, {8, 20, DEC_LAZY}, {8, 26, DEC_DOG},
    {9, 0, DEC_BEARD, 1, 6}, {9, 11, DEC_GLASS}, {9, 19, DEC_PIRATE}, {10, 0, DEC_SMILE, 1, 5},
    {10, 0, DEC_EGG, 2, 5}, {10, 18, DEC_TIE}, {10, 27, DEC_TEDDY}, {10, 31, DEC_PUMPKIN},
    {11, 1, DEC_COFFEE}, {11, 17, DEC_BLACKCAT}, {11, 18, DEC_DEDMOROZ}, {11, 0, DEC_RECORD, 3, 4},
    {11, 0, DEC_SHOPPING, 4, 4, 1}, {12, 5, DEC_NINJA}, {12, 7, DEC_SLEEP}, {12, 24, DEC_MITTEN},
    {12, 27, DEC_PAPERFLAKE},
};


const uint16_t CONFETTI[] = {RGB(255, 80, 80), RGB(255, 210, 60), RGB(90, 200, 255), RGB(255, 120, 230),
                             RGB(130, 255, 150), RGB(255, 150, 60), RGB(190, 140, 255)};


const uint16_t SKIN = RGB(250, 205, 165);
