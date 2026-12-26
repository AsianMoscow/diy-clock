#pragma once
#include <Arduino.h>

namespace Power {
void begin();
void tick();
bool onBattery();
unsigned percent();
unsigned long outageMinutes();
}
