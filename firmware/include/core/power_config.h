#pragma once

// Показания АЦП после внешнего делителя входных 5 В. Между порогами — гистерезис.
constexpr int POWER_OFF_RAW = 512;
constexpr int POWER_ON_RAW = 672;
constexpr unsigned POWER_SAMPLE_MS = 100;
constexpr unsigned POWER_OFF_MS = 3000;
constexpr unsigned POWER_ON_MS = 1000;
