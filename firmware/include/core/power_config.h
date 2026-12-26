#pragma once

// RX/GPIO3: детектор внешнего питания; до подключения проверить уровни мультиметром.
constexpr int POWER_DETECT_PIN = 3;
constexpr unsigned long POWER_DEBOUNCE_MS = 3000;
constexpr unsigned long POWER_SAMPLE_MS = 1000;
// Калибровка приблизительная: напряжение на A0 при analogRead == 1023 и делитель АКБ.
constexpr float POWER_ADC_FULL_SCALE_V = 3.2f;
constexpr float POWER_BATTERY_DIVIDER = (100.0f + 330.0f) / 330.0f;
constexpr float POWER_EMPTY_V = 3.0f;
constexpr float POWER_FULL_V = 4.2f;
