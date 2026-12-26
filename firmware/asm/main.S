/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (C) 2026 AsianMoscow */
/* Временная точка входа ассемблерной прошивки (этап A02).
   Реальный старт, векторы и SDK появятся в A03. */
    .section .text.app_entry, "ax", @progbits
    .global app_entry
    .type app_entry, @function
app_entry:
    j app_entry
