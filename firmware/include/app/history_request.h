#pragma once

// Один буфер hist24. Читать только первые points после успешного запроса.
constexpr int HISTORY_DAY_HOURS = 24;
constexpr int HISTORY_DAY_POINTS = 48;      // шаг 30 минут

bool requestHistory(int hours, int points);
bool historyMatches(int hours, int points);
