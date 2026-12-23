#pragma once

#include "app/app.h"

// Состояние Internet checker на часах: журнал переходов и текущий уровень для экрана уведомлений.
struct InetStatus {
    NetLevel level = NL_UNKNOWN;
    unsigned long checkedMs = 0;
};

void inetStateBegin();
void inetStateReport(NetLevel level);
const InetStatus& inetStateNow();
