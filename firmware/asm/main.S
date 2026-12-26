/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (C) 2026 AsianMoscow */
/* Этап A03: минимальный старт ассемблерной прошивки ESP8266.
   - временный стек в области ROM BSS (как в Arduino core);
   - обнуление .bss;
   - отключение WDT до появления полноценного таймера (A08);
   - инициализация UART0 на 74880 и приветствие через ROM ets_printf.
   Полноценный SDK-старт и пользовательский цикл появятся на этапах A08-A10. */

    .equ UART_DIV_74880, 0x42C

    .section .DebugExceptionVector.text, "ax", @progbits
    .global _DebugExceptionVector
_DebugExceptionVector:
    j exception_halt

    .section .NMIExceptionVector.text, "ax", @progbits
    .global _NMIExceptionVector
_NMIExceptionVector:
    j exception_halt

    .section .KernelExceptionVector.text, "ax", @progbits
    .global _KernelExceptionVector
_KernelExceptionVector:
    j exception_halt

    .section .UserExceptionVector.text, "ax", @progbits
    .global _UserExceptionVector
_UserExceptionVector:
    j exception_halt

    .section .DoubleExceptionVector.text, "ax", @progbits
    .global _DoubleExceptionVector
_DoubleExceptionVector:
    j exception_halt

    .section .text.app_entry, "ax", @progbits
    .align 4
    .literal_position
    .literal .Lbss_start, _bss_start
    .literal .Lbss_end, _bss_end
    .literal .Lboot_msg, boot_msg
    .literal .Lfw_full, fw_full_str
    .literal .Lexc_msg, exc_msg
    .literal .Ldiag_mem, diag_print_mem
    .global app_entry
    .type app_entry, @function
app_entry:
    /* Временный стек в ROM BSS: 0x3FFFE000..0x3FFFEB30. */
    movi    a1, 0x3fffeb30

    /* Обнуляем .bss (eboot загружает только инициализированные сегменты). */
    l32r    a2, .Lbss_start
    l32r    a3, .Lbss_end
.Lbss_loop:
    bgeu    a2, a3, .Lbss_done
    s32i.n  a4, a2, 0
    addi.n  a2, a2, 4
    j       .Lbss_loop
.Lbss_done:

    /* До появления драйвера таймеров WDT выключен (A08 включит и будет кормить). */
    call0   ets_wdt_disable

    /* UART0: 74880 бод, как в исходной прошивке. */
    movi.n  a2, 0
    movi    a3, UART_DIV_74880
    call0   rom_uart_div_modify

    l32r    a3, .Lfw_full
    l32r    a2, .Lboot_msg
    call0   ets_printf
    l32r    a0, .Ldiag_mem
    callx0  a0

.Lidle:
    j       .Lidle
    .size app_entry, .-app_entry

exception_halt:
    movi.n  a2, 0
    movi    a3, UART_DIV_74880
    call0   rom_uart_div_modify
    l32r    a2, .Lexc_msg
    call0   ets_printf
.Lexc_loop:
    j       .Lexc_loop

    .section .rodata.app_entry, "a"
boot_msg:
    .asciz "DIY Clock %s asm boot OK (T-056)\n"
exc_msg:
    .asciz "DIY Clock: exception, halted\n"
