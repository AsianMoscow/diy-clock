#pragma once
// Сеть Wi-Fi и адрес сервера, которые можно сменить без перепрошивки.
// По умолчанию — из secrets.h. Аварийный режим (rescue.h) сохраняет свои значения в EEPROM,
// и дальше весь код берёт WIFI_SSID / WIFI_PASS / SERVER_HOST отсюда.
// Подключается в main.cpp сразу после config.h, до первого использования этих имён.
#include <EEPROM.h>

static const char NETCFG_DEF_SSID[] = WIFI_SSID;
static const char NETCFG_DEF_PASS[] = WIFI_PASS;
static const char NETCFG_DEF_HOST[] = SERVER_HOST;     // clock.blackcamel.ru или IP

#ifndef RESCUE_AP_SSID
#define RESCUE_AP_SSID "DIY-Clock-SOS"   // точка доступа аварийного режима (rescue.h)
#endif

constexpr int EE_NET_ADDR = 128;          // тема — байты 0..1, кэш потерь — 16..~70
constexpr uint8_t EE_NET_MAGIC = 0x6E;

struct NetCfg {
    uint8_t magic;
    char ssid[33];
    char pass[65];
    char host[40];
};
static_assert(EE_NET_ADDR + sizeof(NetCfg) <= 320, "NetCfg не влезает в EEPROM (EE_SIZE)");

NetCfg netCfg;
bool netCfgCustom = false;                // true — действуют значения из EEPROM, а не из secrets.h

void netCfgDefaults() {
    memset(&netCfg, 0, sizeof(netCfg));
    strlcpy(netCfg.ssid, NETCFG_DEF_SSID, sizeof(netCfg.ssid));
    strlcpy(netCfg.pass, NETCFG_DEF_PASS, sizeof(netCfg.pass));
    strlcpy(netCfg.host, NETCFG_DEF_HOST, sizeof(netCfg.host));
    netCfgCustom = false;
}

// Вызывать после EEPROM.begin() (его делает loadTheme)
void loadNetCfg() {
    NetCfg c;
    EEPROM.get(EE_NET_ADDR, c);
    const bool ok = c.magic == EE_NET_MAGIC && c.ssid[0] && c.host[0] &&
                    memchr(c.ssid, 0, sizeof(c.ssid)) && memchr(c.pass, 0, sizeof(c.pass)) &&
                    memchr(c.host, 0, sizeof(c.host));
    if (ok) {
        netCfg = c;
        netCfgCustom = true;
    } else {
        netCfgDefaults();
    }
}

void saveNetCfg(const char* ssid, const char* pass, const char* host) {
    NetCfg c;
    memset(&c, 0, sizeof(c));
    c.magic = EE_NET_MAGIC;
    strlcpy(c.ssid, ssid, sizeof(c.ssid));
    strlcpy(c.pass, pass, sizeof(c.pass));
    strlcpy(c.host, host, sizeof(c.host));
    EEPROM.put(EE_NET_ADDR, c);
    EEPROM.commit();
    netCfg = c;
    netCfgCustom = true;
}

void resetNetCfg() {                      // вернуться к значениям из прошивки
    NetCfg c;
    memset(&c, 0, sizeof(c));
    EEPROM.put(EE_NET_ADDR, c);
    EEPROM.commit();
    netCfgDefaults();
}

#undef WIFI_SSID
#undef WIFI_PASS
#undef SERVER_HOST
#define WIFI_SSID   (netCfg.ssid)
#define WIFI_PASS   (netCfg.pass)
#define SERVER_HOST (netCfg.host)
