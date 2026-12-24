// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 AsianMoscow
// Локализация интерфейса часов: русский (по умолчанию), английский, испанский.
#pragma once
#include <stdint.h>

enum Lang : uint8_t { LANG_RU = 0, LANG_EN = 1, LANG_ES = 2, LANG_COUNT = 3 };

extern Lang langIdx;

// Переводит русскую строку-ключ на текущий язык. Для LANG_RU и неизвестных
// строк возвращает исходный указатель.
const char* tr(const char* ru);

void setLanguage(Lang l);
void loadLanguage();
void saveLanguage();
void applyLanguageNames();
