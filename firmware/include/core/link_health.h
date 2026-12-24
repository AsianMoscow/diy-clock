#pragma once

#include <Arduino.h>

// Причина сбоя основного запроса данных.
enum LinkFault : uint8_t {
    LF_NONE = 0,
    LF_WIFI,
    LF_SERVER,
    LF_HTTP,
    LF_JSON,
    LF_MEMORY,
};

// События для центра уведомлений: подтверждённый сбой и восстановление.
enum LinkEventKind : uint8_t {
    LE_NONE = 0,
    LE_DOWN,
    LE_UP,
};

constexpr uint8_t LINK_FAIL_LIMIT = 3;

struct LinkEvent {
    LinkEventKind kind;
    LinkFault fault;
    uint32_t durationSec;   // для LE_UP — длительность сбоя
};

void linkHealthBegin();
void linkHealthTick();
void linkHealthReport(bool ok, LinkFault fault);
bool linkHealthOk();
LinkFault linkHealthFault();
uint8_t linkHealthFails();
uint32_t linkHealthDownDurationSec();
bool linkHealthPollEvent(LinkEvent& out);
const char* linkFaultTitle(LinkFault fault);
