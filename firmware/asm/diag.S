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

/* void diag_print_mem(void) — строка в UART собственным выводом */
    .section .text.diag_print, "ax", @progbits
    .align 4
    .literal_position
    .literal .Lused, diag_used_dram
    .literal .Lfree, diag_free_dram
    .literal .Lputs, hal_uart_puts
    .literal .Lfmtu, fmt_u32
    .literal .Lp1, diag_p1
    .literal .Lp2, diag_p2
    .literal .Lnl, diag_nl
    .global diag_print_mem
diag_print_mem:
    addi    a1, a1, -48
    s32i    a0, a1, 0
    call0   diag_used_dram
    s32i    a2, a1, 4
    call0   diag_free_dram
    s32i    a2, a1, 8
    l32r    a2, .Lp1
    call0   hal_uart_puts
    addi    a2, a1, 16
    l32i    a3, a1, 4
    call0   fmt_u32
    addi    a2, a1, 16
    call0   hal_uart_puts
    l32r    a2, .Lp2
    call0   hal_uart_puts
    addi    a2, a1, 16
    l32i    a3, a1, 8
    call0   fmt_u32
    addi    a2, a1, 16
    call0   hal_uart_puts
    l32r    a2, .Lnl
    call0   hal_uart_puts
    l32i    a0, a1, 0
    addi    a1, a1, 48
    ret.n

    .section .rodata.diag, "a", @progbits
diag_p1:
    .asciz "RAM static used="
diag_p2:
    .asciz " free="
diag_nl:
    .asciz "\n"
