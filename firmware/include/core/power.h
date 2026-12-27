#pragma once
#include <Arduino.h>

namespace Power {
void begin();
void tick();
bool onBattery();
bool known();
uint32_t changedAt();
unsigned long outageMinutes();
}
