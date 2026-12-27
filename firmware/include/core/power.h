#pragma once
#include <Arduino.h>

namespace Power {
void begin();
void tick();
bool onBattery();
bool known();
unsigned long outageMinutes();
}
