#include "app/app.h"
#include "features/planets.h"
#include "features/planet_art.h"
#include "core/diagnostics.h"

namespace Planets {
namespace {
constexpr uint16_t space = RGB(6,12,28), panelColor = RGB(17,30,54);
constexpr uint16_t white = RGB(237,246,255), dim = RGB(154,183,214), ice = RGB(99,228,238);
constexpr int top = 48, skyH = 180, strip = top + skyH, pw = 192, ph = 144;
constexpr int back = 8, count = 8;
static_assert(sizeof(atlas) == (480 * skyH + count * pw * ph) / 2, "atlas size");

struct Orbit { float initial, rate; int rx, radius; };
// Средние долготы J2000 и угловая скорость в градусах за сутки.
constexpr Orbit orbits[] = {
    {252.25f,4.09233f,56,5}, {181.98f,1.60213f,76,7},
    {100.46f,.98561f,97,8}, {355.45f,.52403f,118,6},
    {34.40f,.08309f,144,13}, {49.94f,.03346f,172,11},
    {313.23f,.01173f,198,9}, {304.88f,.00598f,222,9}
};
// Имя, диаметр, средняя дистанция, вращение, год, температура, спутники, факт.
const char cards[][224] PROGMEM = {
    "Меркурий|4 879 км|57,9 млн км|58,6 сут|88 сут|167 °C|0|За два года здесь проходят одни солнечные сутки.",
    "Венера|12 104 км|108 млн км|243 сут|225 сут|464 °C|0|Оборот вокруг оси длится дольше года.",
    "Земля|12 742 км|150 млн км|23 ч 56 мин|365,26 сут|15 °C|1|Океаны покрывают 71 % поверхности Земли.",
    "Марс|6 779 км|228 млн км|24 ч 37 мин|687 сут|−65 °C|2|Вулкан Олимп поднимается на 22 км.",
    "Юпитер|139 820 км|779 млн км|9 ч 56 мин|11,86 года|−110 °C|115|Большое красное пятно — гигантский вихрь.",
    "Сатурн|116 460 км|1,43 млрд км|10 ч 42 мин|29,46 года|−140 °C|293|Кольца состоят в основном из частиц льда.",
    "Уран|50 724 км|2,87 млрд км|17 ч 14 мин|84 года|−195 °C|29|Ось Урана наклонена на 98° — он лежит на боку.",
    "Нептун|49 244 км|4,50 млрд км|16 ч 6 мин|165 лет|−200 °C|16|Скорость ветра достигает 2 000 км/ч."
};
const char labels[][28] PROGMEM = {"Диаметр","От Солнца","Вращение","Год","Температура","Спутники"};

struct Point { int16_t x, y; };
Point pos[count], moon, star;
int selected = -1, day;
uint32_t started, lastFrame;
uint8_t pulse;
bool intro;

uint16_t pixel(int image, int x, int y) {
    int offset = image ? W*skyH + (image-1)*pw*ph + y*pw : y*W;
    uint8_t pair = pgm_read_byte(atlas + (offset+x)/2);
    int index = x & 1 ? pair & 15 : pair >> 4;
    return pgm_read_word(&palettes[image][index]);
}

// Одна и та же текстура для портрета, миниатюры и тела на орбите.
void sphere(uint16_t* row, int x, int y, int width, int i, int cx, int cy, int r) {
    int scale = i == 5 ? 43 : 67;
    int sy = 72 + (y-cy)*scale/r;
    if (sy < 0 || sy >= ph) return;
    int half = 96*r/scale;
    for (int p = max(x,cx-half); p < min(x+width,cx+half+1); ++p) {
        int sx = 96 + (p-cx)*scale/r;
        if (sx < 0 || sx >= pw) continue;
        uint16_t c = pixel(i+1,sx,sy);
        if (c) row[p-x] = c;
    }
}

void sun(uint16_t* row, int x, int y, int w) {
    int dy = y-138;
    if (abs(dy) > 18) return;
    for (int p = max(x,222); p < min(x+w,259); ++p) {
        int dx = p-240, d = dx*dx + dy*dy;
        if (d < 144) row[p-x] = lerp565(RGB(255,255,186), RGB(255,149,20), d*7/4);
        else if (d < 324) row[p-x] = lerp565(row[p-x],RGB(255,133,26),(324-d)*(170+pulse)/180);
    }
}

// Собираем только затронутый прямоугольник, включая пересечения орбит и планет.
void region(int left, int first, int width, int height, int zoom = 67) {
    uint16_t row[96] = {};
    int right = min(W,left+width), bottom = min(strip,first+height);
    for (int x = max(0,left); x < right; x += 96) {
        int w = min(96,right-x);
        int y0 = max(top,first);
        if (bottom <= y0) return;
        tft.startWrite();
        tft.setAddrWindow(x,y0,w,bottom-y0);
        for (int y = y0; y < bottom; ++y) {
            if (selected < 0) {
                for (int j = 0; j < w; ++j) row[j] = pixel(0,x+j,y-top);
                sun(row,x,y,w);
                for (int i = 0; i < count; ++i)
                    sphere(row,x,y,w,i,pos[i].x,pos[i].y,orbits[i].radius);
                if (!intro && abs(y-moon.y) <= 2)
                    for (int j = max(x,moon.x-2); j <= min(x+w-1,moon.x+2); ++j)
                        if (sq(j-moon.x)+sq(y-moon.y) <= 4) row[j-x] = white;
            } else {
                for (int j = 0; j < w; ++j) row[j] = space;
                sphere(row,x,y,w,selected,108,122,selected == 5 ? zoom*43/67 : zoom);
            }
            tft.pushColors(row,w,true);
        }
        tft.endWrite();
        yield();
    }
}

void navigation() {
    tft.fillRect(0,strip,W,56,space);
    for (int i = 0; i < count; ++i) {
        int x = 30 + 60*i;
        uint16_t bg = i == selected ? RGB(32,73,100) : panelColor;
        tft.fillRoundRect(x-26,233,52,46,12,bg);
        uint16_t row[50];
        for (int y = 239; y <= 273; ++y) {
            for (auto& c : row) c = bg;
            sphere(row,x-25,y,50,i,x,256,i == 5 ? 11 : 16);
            tft.setAddrWindow(x-25,y,50,1);
            tft.pushColors(row,50,true);
        }
        if (selected == i) tft.fillRoundRect(x-12,275,24,3,1,ice);
    }
}

void footer() {
    tft.fillRoundRect(6,286,40,28,10,panelColor);
    for (int x : {18,28}) for (int y : {292,302}) tft.fillRoundRect(x,y,6,6,2,ice);
    txt("К часам",240,287,F_S,dim,space,TC_DATUM);
}

void card(int index) {
    selected = index;
    tft.fillRect(0,0,W,strip,space);
    tft.fillRoundRect(8,5,111,38,12,panelColor);
    tft.drawWideLine(22,24,30,16,3,ice,panelColor);
    tft.drawWideLine(22,24,30,32,3,ice,panelColor);
    char data[sizeof(cards[0])], label[28];
    strcpy_P(data,cards[index]);
    char* cursor = data;
    txt(strsep(&cursor,"|"),240,4,F_T,white,space,TC_DATUM);
    txt("Орбиты",40,12,F_S,ice,panelColor);
    snprintf(label,sizeof(label),"0%d / 08",index+1);
    txt(label,462,13,F_S,ice,space,TR_DATUM);
    for (int j = 0; j < 6; ++j) {
        strcpy_P(label,labels[j]);
        txt(label,214,50+j*24,F_S,dim,space);
        txt(strsep(&cursor,"|"),464,50+j*24,F_S,white,space,TR_DATUM);
    }
    txt(cursor,240,201,F_S,ice,space,TC_DATUM);
    navigation();
    region(12,50,192,144,34);
    started = millis();
    intro = true;
}

void map(bool full) {
    time_t now = time(nullptr);
    tm date = *localtime(&now);
    uint32_t elapsed = millis()-started;
    float k = intro ? min(1.f,elapsed/2400.f) : 1.f;
    float days = (now-946728000L)/86400.f - 120*(1-k)*(1-k)*(1-k);
    Point old[count];
    for (int i = 0; i < count; ++i) {
        old[i] = pos[i];
        const Orbit& o = orbits[i];
        float a = fmodf(o.initial + days*o.rate,360.f)*DEG_TO_RAD;
        pos[i].x = 240 + lroundf(o.rx*cosf(a));
        pos[i].y = 138 - lroundf(lroundf(o.rx*.35f)*sinf(a));
    }
    Point prev = moon;
    moon.x = pos[2].x + lroundf(14*cosf((elapsed%6000)*.0010472f));
    moon.y = pos[2].y + lroundf(11*sinf((elapsed%6000)*.0010472f));
    intro = k < 1;
    pulse = 40 + 39*sinf((elapsed%3000)*.0020944f);
    if (full || day != date.tm_yday) {
        day = date.tm_yday;
        tft.fillRect(0,0,W,top,space);
        tft.fillRoundRect(14,14,4,22,2,ice);
        txt("Солнечная система",29,4,F_T,white,space);
        char d[16];
        strftime(d,sizeof(d),"%d.%m.%Y",&date);
        txt(d,463,14,F_S,dim,space,TR_DATUM);
        region(0,top,W,skyH);
        return;
    }
    for (int i = 0; i < count; ++i) {
        if (old[i].x == pos[i].x && old[i].y == pos[i].y) continue;
        int r = i == 5 ? 25 : orbits[i].radius + 2;
        for (Point p : {old[i],pos[i]}) region(p.x-r,p.y-r,2*r+1,2*r+1);
    }
    region(222,120,37,37);
    if (!intro) {
        for (Point p : {prev,moon}) region(p.x-2,p.y-2,5,5);
        if (star.y) region(star.x,star.y,1,1);
        int n = elapsed/320 % 8;
        star.x = 12 + (n*137)%456;
        star.y = 57 + (n*71)%158;
        if (elapsed%320 < 160 && hit(star.x,star.y) < 0 && abs(star.x-240)>20)
            tft.drawPixel(star.x,star.y,white);
    }
}
} // namespace

void leave() {
    selected = -1;
}

void draw(bool full) {
    if (full) {
        DiagScope diag("FW-08", "planets-full");
        tft.fillScreen(space);
        footer();
        if (selected >= 0) return card(selected);
        navigation();
        started = millis();
        intro = true;
        map(true);
        return;
    }
    uint32_t now = millis();
    if (now-lastFrame < (intro ? 40u : 80u)) return;
    if (selected >= 0 && !intro) return;
    lastFrame = now;
    uint32_t budget = intro ? 40000u : 80000u;
    uint32_t start = micros();
    if (selected < 0) map(false);
    else if (intro) {
        float k = min(1.f,(now-started)/280.f);
        region(12,50,192,144,67-lroundf(33*(1-k)*(1-k)));
        intro = k < 1;
    }
    static uint32_t frames = 0, maxUs = 0, totalUs = 0, slow = 0;
    uint32_t elapsed = micros() - start;
    ++frames;
    totalUs += elapsed;
    if (elapsed > maxUs) maxUs = elapsed;
    if (elapsed > budget) ++slow;
    if (frames >= 40) {
        Serial.printf("[DIAG] id=FW-08 op=planets-frames n=%u avg_us=%u max_us=%u over_budget=%u\n",
                      (unsigned)frames, (unsigned)(totalUs / frames), (unsigned)maxUs, (unsigned)slow);
        frames = maxUs = totalUs = slow = 0;
    }
}

int hit(int x, int y) {
    if (x < 0 || x >= W) return -1;
    if (y >= strip && y < 284) return x/60;
    if (selected >= 0) return y < top && x < 128 ? back : -1;
    if (y < top || y >= strip) return -1;
    int best = -1, distance = 24*24;
    for (int i = 0; i < count; ++i) {
        int d = sq(x-pos[i].x)+sq(y-pos[i].y);
        if (d <= distance) { best = i; distance = d; }
    }
    return best;
}

void tap(int x, int y) {
    int key = hit(x,y);
    if (key == back) {
        selected = -1;
        intro = false;
        map(true);
        navigation();
    } else if (key >= 0 && key != selected) card(key);
}
} // namespace Planets
