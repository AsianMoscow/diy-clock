/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (C) 2026 AsianMoscow */
/* Этап A06: статическая карта DRAM и базовая диагностика памяти. */

    .section .text.diag, "ax", @progbits
    .align 4
    .literal_position
    .literal .Lbss_end, _bss_end
    .literal .Ldram_end, _dram_end

/* uint32_t diag_used_dram(void) — байты от начала DRAM до конца .bss */
    .global diag_used_dram
diag_used_dram:
    l32r    a3, .Lbss_end
    movi    a2, 0x3ffe8000
    sub     a2, a3, a2
    ret.n

/* uint32_t diag_free_dram(void) — свободная DRAM до резерва ROM BSS/стека */
    .global diag_free_dram
diag_free_dram:
    l32r    a3, .Ldram_end
    l32r    a2, .Lbss_end
    sub     a2, a3, a2
    ret.n

/* void diag_print_mem(void) — строка в UART через ROM ets_printf */
    .section .text.diag_print, "ax", @progbits
    .align 4
    .literal_position
    .literal .Lfmt, diag_fmt
    .literal .Lprintf, ets_printf
    .literal .Lused, diag_used_dram
    .literal .Lfree, diag_free_dram
    .global diag_print_mem
diag_print_mem:
    addi    a1, a1, -16
    s32i    a0, a1, 0
    l32r    a0, .Lused
    callx0  a0
    mov.n   a3, a2
    l32r    a0, .Lfree
    callx0  a0
    mov.n   a4, a2
    l32r    a2, .Lfmt
    l32r    a0, .Lprintf
    callx0  a0
    l32i    a0, a1, 0
    addi    a1, a1, 16
    ret.n

    .section .rodata.diag, "a", @progbits
diag_fmt:
    .asciz "RAM static used=%d free=%d\n"
